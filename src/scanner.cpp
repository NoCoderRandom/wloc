#include "wloc/scanner.hpp"

#include "wloc/path_utils.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace wloc {

namespace {

std::wstring long_path(const std::wstring& path) {
  if (path.rfind(L"\\\\?\\", 0) == 0) {
    return path;
  }
  if (path.rfind(L"\\\\", 0) == 0) {
    return L"\\\\?\\UNC\\" + path.substr(2);
  }
  return L"\\\\?\\" + path;
}

struct SharedQueue {
  std::deque<std::wstring> pending;
  std::mutex mutex;
  std::condition_variable cv;
  std::atomic<std::size_t> in_flight{0};
  bool finished = false;
};

struct PreviousSnapshot {
  std::unordered_map<std::wstring, std::uint64_t> directory_ticks;
  const QueryDatabase* database = nullptr;
};

struct ScanContext {
  const ScanOptions& options;
  const PreviousSnapshot& previous;
  SharedQueue& queue;
  BuildDatabase& database;
  std::mutex& database_mutex;
  std::vector<ScanError>& errors;
  std::mutex& errors_mutex;
  std::vector<DirectoryState>& directory_state;
  std::mutex& directory_state_mutex;
  std::atomic<std::size_t>& reused_directories;
  std::atomic<std::size_t>& reused_records;
  std::atomic<std::size_t>& scanned_directories;
};

const std::vector<std::wstring>& builtin_exclude_names() {
  static const std::vector<std::wstring> names = {
      L"pagefile.sys",
      L"swapfile.sys",
      L"hiberfil.sys",
      L"DumpStack.log.tmp",
      L"memory.dmp",
      L"$Recycle.Bin",
      L"System Volume Information",
  };
  return names;
}

bool matches_exclude_name(const std::wstring& name, const std::vector<std::wstring>& exclude_names) {
  const std::wstring lowered = to_lower_ascii_insensitive(name);
  const auto matches = [&](const std::wstring& candidate) {
    return lowered == to_lower_ascii_insensitive(candidate);
  };
  return std::any_of(exclude_names.begin(), exclude_names.end(), matches) ||
         std::any_of(builtin_exclude_names().begin(), builtin_exclude_names().end(), matches);
}

bool is_excluded(const std::wstring& path, const ScanOptions& options) {
  return std::any_of(options.exclude_roots.begin(), options.exclude_roots.end(), [&](const std::wstring& excluded) {
    return starts_with_path(path, excluded);
  });
}

bool should_skip_attributes(DWORD attributes) {
  return (attributes & FILE_ATTRIBUTE_OFFLINE) != 0 || (attributes & FILE_ATTRIBUTE_DEVICE) != 0;
}

void enqueue_directory(SharedQueue& queue, const std::wstring& path) {
  {
    std::lock_guard lock(queue.mutex);
    queue.pending.push_back(path);
    queue.in_flight.fetch_add(1, std::memory_order_relaxed);
  }
  queue.cv.notify_one();
}

std::optional<std::wstring> dequeue_directory(SharedQueue& queue) {
  std::unique_lock lock(queue.mutex);
  queue.cv.wait(lock, [&] { return queue.finished || !queue.pending.empty(); });
  if (queue.pending.empty()) {
    return std::nullopt;
  }
  std::wstring path = std::move(queue.pending.front());
  queue.pending.pop_front();
  return path;
}

void mark_directory_complete(SharedQueue& queue) {
  const std::size_t remaining = queue.in_flight.fetch_sub(1, std::memory_order_relaxed) - 1;
  if (remaining == 0) {
    std::lock_guard lock(queue.mutex);
    queue.finished = true;
    queue.cv.notify_all();
  }
}

void append_error(std::vector<ScanError>& errors, std::mutex& mutex, std::wstring path, std::wstring message) {
  std::lock_guard lock(mutex);
  errors.push_back({std::move(path), std::move(message)});
}

void append_record(BuildDatabase& database, std::mutex& mutex, std::wstring path) {
  BuildRecord record;
  record.original_path = std::move(path);
  record.lowercase_path = to_lower_ascii_insensitive(record.original_path);
  std::lock_guard lock(mutex);
  database.records.push_back(std::move(record));
}

void append_directory_state(std::vector<DirectoryState>& state, std::mutex& mutex, std::wstring path,
                            std::uint64_t ticks) {
  std::lock_guard lock(mutex);
  state.push_back({std::move(path), ticks});
}

std::optional<std::uint64_t> directory_last_write_ticks(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(long_path(path).c_str(), GetFileExInfoStandard, &data)) {
    return std::nullopt;
  }
  ULARGE_INTEGER value{};
  value.LowPart = data.ftLastWriteTime.dwLowDateTime;
  value.HighPart = data.ftLastWriteTime.dwHighDateTime;
  return value.QuadPart;
}

std::size_t append_previous_records_for_prefix(const QueryDatabase& database, BuildDatabase& output,
                                               std::mutex& output_mutex, const std::wstring& directory) {
  const std::wstring prefix = to_lower_ascii_insensitive(normalize_path(directory + L"\\"));
  std::size_t low = 0;
  std::size_t high = database.size();
  while (low < high) {
    const std::size_t mid = low + (high - low) / 2;
    const auto record = database.record(mid);
    if (record.lowercase_path < prefix) {
      low = mid + 1;
    } else {
      high = mid;
    }
  }

  std::size_t reused = 0;
  for (std::size_t index = low; index < database.size(); ++index) {
    const auto record = database.record(index);
    if (!starts_with_path(std::wstring(record.original_path), directory)) {
      if (record.lowercase_path.compare(0, prefix.size(), prefix) != 0) {
        break;
      }
      continue;
    }
    append_record(output, output_mutex, std::wstring(record.original_path));
    ++reused;
  }
  return reused;
}

bool try_reuse_directory(const std::wstring& directory, ScanContext& context) {
  if (!context.options.smart_reuse || context.previous.database == nullptr) {
    return false;
  }
  const auto current_ticks = directory_last_write_ticks(directory);
  if (!current_ticks) {
    return false;
  }

  const auto previous = context.previous.directory_ticks.find(directory);
  if (previous == context.previous.directory_ticks.end() || previous->second != *current_ticks) {
    return false;
  }

  const std::size_t reused =
      append_previous_records_for_prefix(*context.previous.database, context.database, context.database_mutex, directory);
  append_directory_state(context.directory_state, context.directory_state_mutex, directory, *current_ticks);
  context.reused_directories.fetch_add(1, std::memory_order_relaxed);
  context.reused_records.fetch_add(reused, std::memory_order_relaxed);
  return true;
}

void scan_directory(const std::wstring& root, ScanContext& context) {
  if (try_reuse_directory(root, context)) {
    return;
  }

  const auto ticks = directory_last_write_ticks(root).value_or(0);
  append_directory_state(context.directory_state, context.directory_state_mutex, root, ticks);
  context.scanned_directories.fetch_add(1, std::memory_order_relaxed);

  WIN32_FIND_DATAW entry_data{};
  const std::wstring pattern = long_path(root + L"\\*");
  HANDLE handle = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &entry_data, FindExSearchNameMatch, nullptr, 0);
  if (handle == INVALID_HANDLE_VALUE) {
    append_error(context.errors, context.errors_mutex, root, L"failed to enumerate directory");
    return;
  }

  do {
    const std::wstring name = entry_data.cFileName;
    if (name == L"." || name == L"..") {
      continue;
    }
    if (matches_exclude_name(name, context.options.exclude_names)) {
      continue;
    }
    if (should_skip_attributes(entry_data.dwFileAttributes)) {
      continue;
    }

    const std::wstring path = normalize_path(root + L"\\" + name);
    if (is_excluded(path, context.options)) {
      continue;
    }

    const bool is_directory = (entry_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const bool is_reparse = (entry_data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

    if (is_directory) {
      if (is_reparse && !context.options.follow_reparse_points) {
        continue;
      }
      enqueue_directory(context.queue, path);
      continue;
    }

    append_record(context.database, context.database_mutex, path);
  } while (FindNextFileW(handle, &entry_data));

  const DWORD final_error = GetLastError();
  FindClose(handle);
  if (final_error != ERROR_NO_MORE_FILES) {
    append_error(context.errors, context.errors_mutex, root, L"directory enumeration ended unexpectedly");
  }
}

}  // namespace

std::vector<DirectoryState> load_scan_state(const std::wstring& path) {
  std::ifstream input(std::filesystem::path(path), std::ios::binary);
  std::vector<DirectoryState> state;
  if (!input) {
    return state;
  }

  std::string line;
  while (std::getline(input, line)) {
    const std::size_t split = line.find('\t');
    if (split == std::string::npos) {
      continue;
    }
    DirectoryState entry;
    entry.last_write_ticks = std::stoull(line.substr(0, split));
    entry.path = wide_from_utf8(line.substr(split + 1));
    if (!entry.path.empty()) {
      state.push_back(std::move(entry));
    }
  }
  return state;
}

void save_scan_state(const std::wstring& path, const std::vector<DirectoryState>& directories) {
  ensure_parent_directory(path);
  std::ofstream output(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
  if (!output) {
    throw std::runtime_error("failed to write scan state");
  }

  std::vector<DirectoryState> sorted = directories;
  std::sort(sorted.begin(), sorted.end(), [](const DirectoryState& lhs, const DirectoryState& rhs) {
    return lhs.path < rhs.path;
  });
  sorted.erase(std::unique(sorted.begin(), sorted.end(), [](const DirectoryState& lhs, const DirectoryState& rhs) {
                 return lhs.path == rhs.path;
               }),
               sorted.end());

  for (const auto& entry : sorted) {
    output << entry.last_write_ticks << '\t' << utf8_from_wide(entry.path) << '\n';
  }
}

ScanOptions make_scan_options(const Config& config, const std::vector<std::wstring>& cli_roots,
                              const std::vector<std::wstring>& cli_excludes, std::size_t thread_count,
                              bool use_default_roots, bool verbose) {
  ScanOptions options;
  options.exclude_names = config.exclude_names;
  options.follow_reparse_points = config.follow_reparse_points;
  options.thread_count = thread_count;
  options.verbose = verbose;

  if (use_default_roots) {
    options.include_roots = config.include_roots;
    if (options.include_roots.empty()) {
      options.include_roots = discover_fixed_ntfs_roots();
    }
  }
  options.include_roots.insert(options.include_roots.end(), cli_roots.begin(), cli_roots.end());

  options.exclude_roots = config.exclude_roots;
  options.exclude_roots.insert(options.exclude_roots.end(), cli_excludes.begin(), cli_excludes.end());

  for (auto& root : options.include_roots) {
    root = canonicalize_root(root);
  }
  for (auto& root : options.exclude_roots) {
    root = normalize_path(root);
  }

  std::sort(options.include_roots.begin(), options.include_roots.end());
  options.include_roots.erase(std::unique(options.include_roots.begin(), options.include_roots.end()),
                              options.include_roots.end());
  std::sort(options.exclude_roots.begin(), options.exclude_roots.end());
  options.exclude_roots.erase(std::unique(options.exclude_roots.begin(), options.exclude_roots.end()),
                              options.exclude_roots.end());

  return options;
}

ScanResult scan_filesystem(const ScanOptions& options, const QueryDatabase* previous_database,
                           const std::vector<DirectoryState>& previous_state) {
  if (options.include_roots.empty()) {
    throw std::runtime_error("no roots are available for indexing");
  }

  ScanResult result;
  SharedQueue queue;
  std::mutex database_mutex;
  std::mutex errors_mutex;
  std::mutex directory_state_mutex;
  std::atomic<std::size_t> reused_directories{0};
  std::atomic<std::size_t> reused_records{0};
  std::atomic<std::size_t> scanned_directories{0};

  PreviousSnapshot previous_snapshot;
  previous_snapshot.database = previous_database;
  previous_snapshot.directory_ticks.reserve(previous_state.size());
  for (const auto& entry : previous_state) {
    previous_snapshot.directory_ticks.emplace(normalize_path(entry.path), entry.last_write_ticks);
  }

  for (const auto& root : options.include_roots) {
    if (!is_excluded(root, options)) {
      if (options.verbose) {
        std::wcerr << L"Indexing root " << root << L"\n";
      }
      enqueue_directory(queue, root);
    }
  }

  if (queue.in_flight.load(std::memory_order_relaxed) == 0) {
    throw std::runtime_error("all candidate roots were excluded");
  }

  ScanContext context{options,          previous_snapshot, queue,         result.database,    database_mutex,
                      result.errors,    errors_mutex,      result.directory_state, directory_state_mutex,
                      reused_directories, reused_records,  scanned_directories};

  const std::size_t workers = std::max<std::size_t>(
      1, options.thread_count == 0 ? static_cast<std::size_t>(std::thread::hardware_concurrency())
                                   : options.thread_count);
  std::vector<std::thread> pool;
  pool.reserve(workers);

  for (std::size_t i = 0; i < workers; ++i) {
    pool.emplace_back([&] {
      while (true) {
        auto next = dequeue_directory(queue);
        if (!next) {
          return;
        }
        scan_directory(*next, context);
        mark_directory_complete(queue);
      }
    });
  }

  for (auto& worker : pool) {
    worker.join();
  }

  result.reused_directories = reused_directories.load(std::memory_order_relaxed);
  result.reused_records = reused_records.load(std::memory_order_relaxed);
  result.scanned_directories = scanned_directories.load(std::memory_order_relaxed);
  return result;
}

}  // namespace wloc
