#include "wloc/config.hpp"

#include "wloc/path_utils.hpp"

#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace wloc {

namespace {

std::wstring getenv_wide(const wchar_t* name) {
  const DWORD required = GetEnvironmentVariableW(name, nullptr, 0);
  if (required == 0) {
    return L"";
  }
  std::wstring value(required, L'\0');
  GetEnvironmentVariableW(name, value.data(), required);
  if (!value.empty() && value.back() == L'\0') {
    value.pop_back();
  }
  return value;
}

std::wstring slurp_file(const std::wstring& path) {
  std::ifstream input(std::filesystem::path(path), std::ios::binary);
  if (!input) {
    return L"";
  }
  std::stringstream buffer;
  buffer << input.rdbuf();
  return wide_from_utf8(buffer.str());
}

std::optional<std::wstring> extract_key_body(const std::wstring& text, std::wstring_view key, wchar_t open,
                                             wchar_t close) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  const std::size_t key_pos = text.find(needle);
  if (key_pos == std::wstring::npos) {
    return std::nullopt;
  }
  const std::size_t open_pos = text.find(open, key_pos);
  if (open_pos == std::wstring::npos) {
    return std::nullopt;
  }
  const std::size_t close_pos = text.find(close, open_pos + 1);
  if (close_pos == std::wstring::npos) {
    return std::nullopt;
  }
  return text.substr(open_pos + 1, close_pos - open_pos - 1);
}

std::vector<std::wstring> parse_string_array(const std::wstring& text, std::wstring_view key, bool normalize) {
  std::vector<std::wstring> values;
  const auto body = extract_key_body(text, key, L'[', L']');
  if (!body) {
    return values;
  }

  bool in_string = false;
  std::wstring current;
  for (wchar_t ch : *body) {
    if (ch == L'"') {
      if (in_string) {
        values.push_back(normalize ? normalize_path(current) : current);
        current.clear();
      }
      in_string = !in_string;
      continue;
    }
    if (in_string) {
      current.push_back(ch);
    }
  }
  return values;
}

std::optional<bool> parse_bool(const std::wstring& text, std::wstring_view key) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  const std::size_t key_pos = text.find(needle);
  if (key_pos == std::wstring::npos) {
    return std::nullopt;
  }
  const std::size_t colon = text.find(L':', key_pos);
  const std::size_t value_pos = text.find_first_not_of(L" \t\r\n", colon + 1);
  if (colon == std::wstring::npos || value_pos == std::wstring::npos) {
    return std::nullopt;
  }
  if (text.compare(value_pos, 4, L"true") == 0) {
    return true;
  }
  if (text.compare(value_pos, 5, L"false") == 0) {
    return false;
  }
  return std::nullopt;
}

std::optional<std::size_t> parse_optional_size(const std::wstring& text, std::wstring_view key) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  const std::size_t key_pos = text.find(needle);
  if (key_pos == std::wstring::npos) {
    return std::nullopt;
  }
  const std::size_t colon = text.find(L':', key_pos);
  const std::size_t value_pos = text.find_first_not_of(L" \t\r\n", colon + 1);
  if (colon == std::wstring::npos || value_pos == std::wstring::npos) {
    return std::nullopt;
  }
  if (text.compare(value_pos, 4, L"null") == 0) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(std::stoull(text.substr(value_pos)));
}

}  // namespace

std::wstring default_data_directory() {
  std::wstring local_app_data = getenv_wide(L"LOCALAPPDATA");
  if (local_app_data.empty()) {
    local_app_data = std::filesystem::temp_directory_path().wstring();
  }
  return normalize_path(local_app_data + L"\\wloc");
}

std::wstring default_database_path() {
  return default_data_directory() + L"\\index.db";
}

std::wstring default_config_path() {
  return default_data_directory() + L"\\config.json";
}

std::wstring state_path_for_database(const std::wstring& database_path) {
  return normalize_path(database_path + L".state");
}

void ensure_parent_directory(const std::wstring& path) {
  const auto parent = std::filesystem::path(path).parent_path();
  if (!parent.empty()) {
    std::filesystem::create_directories(parent);
  }
}

Config load_config() {
  Config config;
  const std::wstring text = slurp_file(default_config_path());
  if (text.empty()) {
    return config;
  }

  config.include_roots = parse_string_array(text, L"include_roots", true);
  config.exclude_roots = parse_string_array(text, L"exclude_roots", true);
  config.exclude_names = parse_string_array(text, L"exclude_names", false);
  if (const auto follow = parse_bool(text, L"follow_reparse_points")) {
    config.follow_reparse_points = *follow;
  }
  config.default_limit = parse_optional_size(text, L"default_limit");
  return config;
}

}  // namespace wloc
