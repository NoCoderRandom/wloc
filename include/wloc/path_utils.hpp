#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace wloc {

std::wstring normalize_path(const std::wstring& path);
std::wstring canonicalize_root(const std::wstring& path);
std::wstring to_lower_ascii_insensitive(std::wstring_view value);
std::string utf8_from_wide(std::wstring_view value);
std::wstring wide_from_utf8(std::string_view value);
bool starts_with_path(const std::wstring& path, const std::wstring& prefix);
std::vector<std::wstring> discover_fixed_ntfs_roots();
std::uint32_t trigram_of(std::wstring_view value);
std::vector<std::uint32_t> trigrams_for(std::wstring_view value);

}  // namespace wloc
