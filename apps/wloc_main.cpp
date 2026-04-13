#include "wloc/cli.hpp"
#include "wloc/config.hpp"
#include "wloc/db.hpp"
#include "wloc/path_utils.hpp"
#include "wloc/search.hpp"

#include <Windows.h>
#include <shellapi.h>

#include <iostream>
#include <memory>
#include <vector>

int main() {
  try {
    int argc = 0;
    LPWSTR* raw_argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (raw_argv == nullptr) {
      throw std::runtime_error("failed to parse command line");
    }
    const auto argv_owner = std::unique_ptr<wchar_t*, decltype(&LocalFree)>(raw_argv, &LocalFree);
    std::vector<wchar_t*> argv(raw_argv, raw_argv + argc);
    auto options = wloc::parse_locate_args(argc, argv.data());
    const wloc::Config config = wloc::load_config();
    if (!options.limit && config.default_limit) {
      options.limit = config.default_limit;
    }

    const auto database = wloc::QueryDatabase::open(wloc::default_database_path());
    const auto matches =
        wloc::locate_paths(database, options.pattern, options.ignore_case, options.path_prefix, options.limit);

    if (options.count_only) {
      std::wcout << matches.size() << L"\n";
      return 0;
    }

    const wchar_t terminator = options.print0 ? L'\0' : L'\n';
    for (const auto& match : matches) {
      std::wcout << match << terminator;
    }
    if (options.verbose) {
      std::wcerr << L"Matched " << matches.size() << L" paths\n";
    }
    return 0;
  } catch (const std::exception& error) {
    const std::string message = error.what();
    if (message == "help") {
      std::wcout << wloc::locate_help_text();
      return 0;
    }
    std::wcerr << L"wloc: " << wloc::wide_from_utf8(message) << L"\n";
    return 1;
  }
}
