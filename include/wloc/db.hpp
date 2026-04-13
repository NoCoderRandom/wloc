#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wloc {

struct BuildRecord {
  std::wstring original_path;
  std::wstring lowercase_path;
};

struct BuildDatabase {
  std::vector<BuildRecord> records;
};

struct QueryRecord {
  std::wstring_view original_path;
  std::wstring_view lowercase_path;
};

class QueryDatabase {
 public:
  struct TrigramIndexView {
    std::uint32_t trigram = 0;
    std::uint64_t offset = 0;
    std::uint32_t length = 0;
  };

  QueryDatabase() = default;
  QueryDatabase(const QueryDatabase&) = delete;
  QueryDatabase& operator=(const QueryDatabase&) = delete;
  QueryDatabase(QueryDatabase&& other) noexcept;
  QueryDatabase& operator=(QueryDatabase&& other) noexcept;
  ~QueryDatabase();

  static QueryDatabase open(const std::wstring& path);
  [[nodiscard]] bool valid() const noexcept;
  [[nodiscard]] std::size_t size() const noexcept;
  [[nodiscard]] QueryRecord record(std::size_t index) const;
  [[nodiscard]] std::optional<std::vector<std::uint32_t>> postings_for(std::uint32_t trigram) const;

 private:
  void close() noexcept;
  void parse();

  void* file_handle_ = nullptr;
  void* mapping_handle_ = nullptr;
  const std::byte* base_ = nullptr;
  std::size_t size_ = 0;
  bool valid_ = false;

  std::size_t record_count_ = 0;
  const std::uint64_t* original_offsets_ = nullptr;
  const std::uint64_t* lowercase_offsets_ = nullptr;
  const wchar_t* original_chars_ = nullptr;
  const wchar_t* lowercase_chars_ = nullptr;
  std::size_t trigram_count_ = 0;
  const TrigramIndexView* trigram_entries_ = nullptr;
  const std::uint32_t* trigram_postings_ = nullptr;
};

void write_database_atomic(const std::wstring& path, const BuildDatabase& database);

}  // namespace wloc
