#pragma once

#include "wloc/db.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wloc {

std::vector<std::wstring> locate_paths(const QueryDatabase& database, std::wstring_view pattern,
                                       bool ignore_case, std::optional<std::wstring_view> path_prefix,
                                       std::optional<std::size_t> limit);

}  // namespace wloc
