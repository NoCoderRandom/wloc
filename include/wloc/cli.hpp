#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace wloc {

struct LocateOptions {
  bool ignore_case = true;
  bool count_only = false;
  bool print0 = false;
  bool verbose = false;
  std::optional<std::size_t> limit;
  std::optional<std::wstring> path_prefix;
  std::wstring pattern;
};

struct UpdateOptions {
  bool all_fixed_drives = true;
  bool verbose = false;
  std::size_t threads = 0;
  std::vector<std::wstring> include_roots;
  std::vector<std::wstring> exclude_roots;
  std::optional<std::wstring> output_path;
};

LocateOptions parse_locate_args(int argc, wchar_t* argv[]);
UpdateOptions parse_update_args(int argc, wchar_t* argv[]);
std::wstring locate_help_text();
std::wstring update_help_text();

}  // namespace wloc
