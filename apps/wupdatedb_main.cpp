#include "wloc/cli.hpp"
#include "wloc/config.hpp"
#include "wloc/db.hpp"
#include "wloc/path_utils.hpp"
#include "wloc/scanner.hpp"

#include <Windows.h>
#include <shellapi.h>

#include <iostream>
#include <memory>
#include <optional>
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
    const auto options = wloc::parse_update_args(argc, argv.data());
    const auto config = wloc::load_config();
    const std::wstring output = options.output_path.value_or(wloc::default_database_path());
    const std::wstring state_path = wloc::state_path_for_database(output);
    const auto scan_options =
        wloc::make_scan_options(config, options.include_roots, options.exclude_roots, options.threads,
                                options.all_fixed_drives, options.verbose);
    const auto previous_state = wloc::load_scan_state(state_path);
    wloc::ScanResult result;
    {
      std::optional<wloc::QueryDatabase> previous_database;
      try {
        previous_database = wloc::QueryDatabase::open(output);
      } catch (const std::exception&) {
      }
      result = wloc::scan_filesystem(scan_options, previous_database ? &*previous_database : nullptr, previous_state);
    }
    wloc::write_database_atomic(output, result.database);
    wloc::save_scan_state(state_path, result.directory_state);

    std::wcout << L"Indexed " << result.database.records.size() << L" files into " << output << L"\n";
    if (options.verbose) {
      std::wcerr << L"Scanned directories: " << result.scanned_directories << L", reused directories: "
                 << result.reused_directories << L", reused records: " << result.reused_records << L"\n";
    }
    if (!result.errors.empty()) {
      std::wcerr << L"Completed with " << result.errors.size() << L" non-fatal errors\n";
      for (const auto& entry : result.errors) {
        std::wcerr << L"  " << entry.path << L": " << entry.message << L"\n";
      }
    }
    return 0;
  } catch (const std::exception& error) {
    const std::string message = error.what();
    if (message == "help") {
      std::wcout << wloc::update_help_text();
      return 0;
    }
    std::wcerr << L"wupdatedb: " << wloc::wide_from_utf8(message) << L"\n";
    return 1;
  }
}
