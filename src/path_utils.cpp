#include "wloc/path_utils.hpp"

#include <Windows.h>

#include <algorithm>
#include <cwctype>
#include <set>
#include <stdexcept>

namespace wloc {

std::wstring normalize_path(const std::wstring& path) {
  std::wstring normalized = path;
  std::replace(normalized.begin(), normalized.end(), L'/', L'\\');

  if (normalized.size() >= 2 && normalized[1] == L':') {
    normalized[0] = static_cast<wchar_t>(std::towupper(normalized[0]));
  }

  while (normalized.size() > 3 && !normalized.empty() && normalized.back() == L'\\') {
    normalized.pop_back();
  }

  return normalized;
}

std::wstring canonicalize_root(const std::wstring& path) {
  std::wstring normalized = normalize_path(path);
  if (normalized.size() == 2 && normalized[1] == L':') {
    normalized.push_back(L'\\');
  }
  return normalized;
}

std::wstring to_lower_ascii_insensitive(std::wstring_view value) {
  std::wstring lowered;
  lowered.reserve(value.size());
  for (wchar_t ch : value) {
    lowered.push_back(static_cast<wchar_t>(std::towlower(ch)));
  }
  return lowered;
}

std::string utf8_from_wide(std::wstring_view value) {
  if (value.empty()) {
    return {};
  }
  const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0,
                                         nullptr, nullptr);
  std::string output(length, '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), output.data(), length, nullptr,
                      nullptr);
  return output;
}

std::wstring wide_from_utf8(std::string_view value) {
  if (value.empty()) {
    return {};
  }
  const int length = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
  std::wstring output(length, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), output.data(), length);
  return output;
}

bool starts_with_path(const std::wstring& path, const std::wstring& prefix) {
  const std::wstring normalized_path = to_lower_ascii_insensitive(normalize_path(path));
  const std::wstring normalized_prefix = to_lower_ascii_insensitive(normalize_path(prefix));
  if (normalized_prefix.empty()) {
    return true;
  }
  if (normalized_path.size() < normalized_prefix.size()) {
    return false;
  }
  if (normalized_path.compare(0, normalized_prefix.size(), normalized_prefix) != 0) {
    return false;
  }
  if (normalized_path.size() == normalized_prefix.size()) {
    return true;
  }
  return normalized_prefix.back() == L'\\' || normalized_path[normalized_prefix.size()] == L'\\';
}

std::vector<std::wstring> discover_fixed_ntfs_roots() {
  DWORD required = GetLogicalDriveStringsW(0, nullptr);
  if (required == 0) {
    throw std::runtime_error("failed to enumerate drives");
  }

  std::wstring drives(required, L'\0');
  GetLogicalDriveStringsW(required, drives.data());

  std::vector<std::wstring> roots;
  for (const wchar_t* current = drives.c_str(); *current != L'\0'; current += wcslen(current) + 1) {
    const std::wstring root = current;
    if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) {
      continue;
    }

    wchar_t file_system[MAX_PATH] = {};
    if (!GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, file_system, MAX_PATH)) {
      continue;
    }
    if (_wcsicmp(file_system, L"NTFS") != 0) {
      continue;
    }
    roots.push_back(canonicalize_root(root));
  }
  return roots;
}

std::uint32_t trigram_of(std::wstring_view value) {
  if (value.size() != 3) {
    throw std::runtime_error("trigram must have exactly three code units");
  }
  return (static_cast<std::uint32_t>(value[0]) << 20) ^ (static_cast<std::uint32_t>(value[1]) << 10) ^
         static_cast<std::uint32_t>(value[2]);
}

std::vector<std::uint32_t> trigrams_for(std::wstring_view value) {
  std::set<std::uint32_t> unique;
  for (std::size_t index = 0; index + 3 <= value.size(); ++index) {
    unique.insert(trigram_of(value.substr(index, 3)));
  }
  return {unique.begin(), unique.end()};
}

}  // namespace wloc
