#pragma once

#include "wloc/config.hpp"
#include "wloc/db.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wloc {

struct ScanError {
  std::wstring path;
  std::wstring message;
};

struct ScanOptions {
  std::vector<std::wstring> include_roots;
  std::vector<std::wstring> exclude_roots;
  std::vector<std::wstring> exclude_names;
  bool follow_reparse_points = false;
  bool smart_reuse = true;
  std::size_t thread_count = 0;
  bool verbose = false;
};

struct DirectoryState {
  std::wstring path;
  std::uint64_t last_write_ticks = 0;
};

struct ScanResult {
  BuildDatabase database;
  std::vector<ScanError> errors;
  std::vector<DirectoryState> directory_state;
  std::size_t reused_directories = 0;
  std::size_t reused_records = 0;
  std::size_t scanned_directories = 0;
};

std::vector<DirectoryState> load_scan_state(const std::wstring& path);
void save_scan_state(const std::wstring& path, const std::vector<DirectoryState>& directories);
ScanResult scan_filesystem(const ScanOptions& options, const QueryDatabase* previous_database,
                           const std::vector<DirectoryState>& previous_state);
ScanOptions make_scan_options(const Config& config, const std::vector<std::wstring>& cli_roots,
                              const std::vector<std::wstring>& cli_excludes, std::size_t thread_count,
                              bool use_default_roots, bool verbose);

}  // namespace wloc
