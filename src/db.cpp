#include "wloc/db.hpp"

#include "wloc/config.hpp"
#include "wloc/path_utils.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <vector>

namespace wloc {

namespace {

constexpr std::uint64_t kMagic = 0x574C4F4344423031ULL;
constexpr std::uint32_t kVersion = 1;

struct Header {
  std::uint64_t magic = kMagic;
  std::uint32_t version = kVersion;
  std::uint32_t reserved = 0;
  std::uint64_t record_count = 0;
  std::uint64_t original_offsets_offset = 0;
  std::uint64_t original_chars_offset = 0;
  std::uint64_t lowercase_offsets_offset = 0;
  std::uint64_t lowercase_chars_offset = 0;
  std::uint64_t trigram_index_offset = 0;
  std::uint64_t trigram_postings_offset = 0;
  std::uint64_t trigram_count = 0;
  std::uint64_t trigram_postings_count = 0;
};

template <typename T>
void append_buffer(std::vector<std::byte>& buffer, const T* values, std::size_t count) {
  if (count == 0) {
    return;
  }
  const auto* begin = reinterpret_cast<const std::byte*>(values);
  buffer.insert(buffer.end(), begin, begin + sizeof(T) * count);
}

const std::byte* checked_offset(const std::byte* base, std::size_t size, std::uint64_t offset,
                                std::size_t required_bytes) {
  if (offset > size || required_bytes > size || offset + required_bytes > size) {
    throw std::runtime_error("database offsets are invalid");
  }
  return base + offset;
}

std::wstring temp_path_for(const std::wstring& path) {
  return path + L".tmp";
}

}  // namespace

QueryDatabase::QueryDatabase(QueryDatabase&& other) noexcept {
  *this = std::move(other);
}

QueryDatabase& QueryDatabase::operator=(QueryDatabase&& other) noexcept {
  if (this != &other) {
    close();
    file_handle_ = other.file_handle_;
    mapping_handle_ = other.mapping_handle_;
    base_ = other.base_;
    size_ = other.size_;
    valid_ = other.valid_;
    record_count_ = other.record_count_;
    original_offsets_ = other.original_offsets_;
    lowercase_offsets_ = other.lowercase_offsets_;
    original_chars_ = other.original_chars_;
    lowercase_chars_ = other.lowercase_chars_;
    trigram_count_ = other.trigram_count_;
    trigram_entries_ = other.trigram_entries_;
    trigram_postings_ = other.trigram_postings_;

    other.file_handle_ = nullptr;
    other.mapping_handle_ = nullptr;
    other.base_ = nullptr;
    other.size_ = 0;
    other.valid_ = false;
    other.record_count_ = 0;
    other.original_offsets_ = nullptr;
    other.lowercase_offsets_ = nullptr;
    other.original_chars_ = nullptr;
    other.lowercase_chars_ = nullptr;
    other.trigram_count_ = 0;
    other.trigram_entries_ = nullptr;
    other.trigram_postings_ = nullptr;
  }
  return *this;
}

QueryDatabase::~QueryDatabase() {
  close();
}

QueryDatabase QueryDatabase::open(const std::wstring& path) {
  QueryDatabase database;
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("failed to open database");
  }

  LARGE_INTEGER file_size{};
  if (!GetFileSizeEx(file, &file_size) || file_size.QuadPart <= 0) {
    CloseHandle(file);
    throw std::runtime_error("failed to read database size");
  }

  HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
  if (mapping == nullptr) {
    CloseHandle(file);
    throw std::runtime_error("failed to create file mapping");
  }

  void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
  if (view == nullptr) {
    CloseHandle(mapping);
    CloseHandle(file);
    throw std::runtime_error("failed to map database");
  }

  database.file_handle_ = file;
  database.mapping_handle_ = mapping;
  database.base_ = reinterpret_cast<const std::byte*>(view);
  database.size_ = static_cast<std::size_t>(file_size.QuadPart);
  database.parse();
  return database;
}

bool QueryDatabase::valid() const noexcept {
  return valid_;
}

std::size_t QueryDatabase::size() const noexcept {
  return record_count_;
}

QueryRecord QueryDatabase::record(std::size_t index) const {
  if (index >= record_count_) {
    throw std::out_of_range("record index out of range");
  }

  const std::uint64_t original_begin = original_offsets_[index];
  const std::uint64_t original_end = original_offsets_[index + 1];
  const std::uint64_t lowercase_begin = lowercase_offsets_[index];
  const std::uint64_t lowercase_end = lowercase_offsets_[index + 1];

  return QueryRecord{
      std::wstring_view(original_chars_ + original_begin, original_end - original_begin),
      std::wstring_view(lowercase_chars_ + lowercase_begin, lowercase_end - lowercase_begin),
  };
}

std::optional<std::vector<std::uint32_t>> QueryDatabase::postings_for(std::uint32_t trigram) const {
  std::size_t left = 0;
  std::size_t right = trigram_count_;

  while (left < right) {
    const std::size_t mid = left + (right - left) / 2;
    const auto& entry = trigram_entries_[mid];
    if (entry.trigram < trigram) {
      left = mid + 1;
    } else {
      right = mid;
    }
  }

  if (left >= trigram_count_ || trigram_entries_[left].trigram != trigram) {
    return std::nullopt;
  }

  const auto& entry = trigram_entries_[left];
  return std::vector<std::uint32_t>(trigram_postings_ + entry.offset,
                                    trigram_postings_ + entry.offset + entry.length);
}

void QueryDatabase::close() noexcept {
  if (base_ != nullptr) {
    UnmapViewOfFile(base_);
  }
  if (mapping_handle_ != nullptr) {
    CloseHandle(static_cast<HANDLE>(mapping_handle_));
  }
  if (file_handle_ != nullptr) {
    CloseHandle(static_cast<HANDLE>(file_handle_));
  }

  file_handle_ = nullptr;
  mapping_handle_ = nullptr;
  base_ = nullptr;
  size_ = 0;
  valid_ = false;
}

void QueryDatabase::parse() {
  if (size_ < sizeof(Header)) {
    throw std::runtime_error("database file is too small");
  }

  const auto* header = reinterpret_cast<const Header*>(base_);
  if (header->magic != kMagic || header->version != kVersion) {
    throw std::runtime_error("database header is invalid");
  }

  record_count_ = static_cast<std::size_t>(header->record_count);
  original_offsets_ =
      reinterpret_cast<const std::uint64_t*>(checked_offset(base_, size_, header->original_offsets_offset,
                                                            sizeof(std::uint64_t) * (record_count_ + 1)));
  lowercase_offsets_ =
      reinterpret_cast<const std::uint64_t*>(checked_offset(base_, size_, header->lowercase_offsets_offset,
                                                            sizeof(std::uint64_t) * (record_count_ + 1)));

  const std::size_t original_count = static_cast<std::size_t>(original_offsets_[record_count_]);
  const std::size_t lowercase_count = static_cast<std::size_t>(lowercase_offsets_[record_count_]);
  original_chars_ =
      reinterpret_cast<const wchar_t*>(checked_offset(base_, size_, header->original_chars_offset,
                                                      sizeof(wchar_t) * original_count));
  lowercase_chars_ =
      reinterpret_cast<const wchar_t*>(checked_offset(base_, size_, header->lowercase_chars_offset,
                                                      sizeof(wchar_t) * lowercase_count));

  trigram_count_ = static_cast<std::size_t>(header->trigram_count);
  trigram_entries_ =
      reinterpret_cast<const TrigramIndexView*>(checked_offset(base_, size_, header->trigram_index_offset,
                                                               sizeof(TrigramIndexView) * trigram_count_));
  trigram_postings_ = reinterpret_cast<const std::uint32_t*>(
      checked_offset(base_, size_, header->trigram_postings_offset,
                     sizeof(std::uint32_t) * static_cast<std::size_t>(header->trigram_postings_count)));
  valid_ = true;
}

void write_database_atomic(const std::wstring& path, const BuildDatabase& database) {
  ensure_parent_directory(path);

  std::vector<BuildRecord> records = database.records;
  std::sort(records.begin(), records.end(), [](const BuildRecord& lhs, const BuildRecord& rhs) {
    return lhs.lowercase_path < rhs.lowercase_path;
  });

  std::vector<std::uint64_t> original_offsets;
  std::vector<std::uint64_t> lowercase_offsets;
  std::vector<wchar_t> original_chars;
  std::vector<wchar_t> lowercase_chars;
  original_offsets.reserve(records.size() + 1);
  lowercase_offsets.reserve(records.size() + 1);
  original_offsets.push_back(0);
  lowercase_offsets.push_back(0);

  std::map<std::uint32_t, std::vector<std::uint32_t>> trigram_postings;
  for (std::uint32_t index = 0; index < records.size(); ++index) {
    const auto& record = records[index];
    original_chars.insert(original_chars.end(), record.original_path.begin(), record.original_path.end());
    lowercase_chars.insert(lowercase_chars.end(), record.lowercase_path.begin(), record.lowercase_path.end());
    original_offsets.push_back(original_chars.size());
    lowercase_offsets.push_back(lowercase_chars.size());

    for (std::uint32_t trigram : trigrams_for(record.lowercase_path)) {
      auto& postings = trigram_postings[trigram];
      if (postings.empty() || postings.back() != index) {
        postings.push_back(index);
      }
    }
  }

  std::vector<QueryDatabase::TrigramIndexView> trigram_entries;
  std::vector<std::uint32_t> trigram_values;
  trigram_entries.reserve(trigram_postings.size());
  for (const auto& [trigram, postings] : trigram_postings) {
    trigram_entries.push_back({trigram, static_cast<std::uint64_t>(trigram_values.size()),
                               static_cast<std::uint32_t>(postings.size())});
    trigram_values.insert(trigram_values.end(), postings.begin(), postings.end());
  }

  Header header;
  header.record_count = records.size();

  std::vector<std::byte> buffer(sizeof(Header));
  header.original_offsets_offset = buffer.size();
  append_buffer(buffer, original_offsets.data(), original_offsets.size());
  header.original_chars_offset = buffer.size();
  append_buffer(buffer, original_chars.data(), original_chars.size());
  header.lowercase_offsets_offset = buffer.size();
  append_buffer(buffer, lowercase_offsets.data(), lowercase_offsets.size());
  header.lowercase_chars_offset = buffer.size();
  append_buffer(buffer, lowercase_chars.data(), lowercase_chars.size());
  header.trigram_index_offset = buffer.size();
  append_buffer(buffer, trigram_entries.data(), trigram_entries.size());
  header.trigram_postings_offset = buffer.size();
  append_buffer(buffer, trigram_values.data(), trigram_values.size());
  header.trigram_count = trigram_entries.size();
  header.trigram_postings_count = trigram_values.size();

  std::memcpy(buffer.data(), &header, sizeof(header));

  const std::wstring temp_path = temp_path_for(path);
  {
    std::ofstream output(std::filesystem::path(temp_path), std::ios::binary | std::ios::trunc);
    if (!output) {
      throw std::runtime_error("failed to open temporary database for writing");
    }
    output.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
    if (!output) {
      throw std::runtime_error("failed to write database");
    }
  }

  {
    auto validation = QueryDatabase::open(temp_path);
    if (!validation.valid()) {
      std::filesystem::remove(std::filesystem::path(temp_path));
      throw std::runtime_error("database validation failed");
    }
  }

  if (!MoveFileExW(temp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    std::filesystem::remove(std::filesystem::path(temp_path));
    throw std::runtime_error("failed to replace database");
  }
}

}  // namespace wloc
