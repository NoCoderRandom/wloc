#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace wloc {

struct Config {
  std::vector<std::wstring> include_roots;
  std::vector<std::wstring> exclude_roots;
  std::vector<std::wstring> exclude_names;
  bool follow_reparse_points = false;
  std::optional<std::size_t> default_limit;
};

std::wstring default_data_directory();
std::wstring default_database_path();
std::wstring default_config_path();
std::wstring state_path_for_database(const std::wstring& database_path);
Config load_config();
void ensure_parent_directory(const std::wstring& path);

}  // namespace wloc
