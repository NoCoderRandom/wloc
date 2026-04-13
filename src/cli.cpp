#include "wloc/cli.hpp"

#include "wloc/path_utils.hpp"

#include <stdexcept>

namespace wloc {

namespace {

std::wstring require_value(int& index, int argc, wchar_t* argv[]) {
  if (index + 1 >= argc) {
    throw std::runtime_error("missing value for argument");
  }
  ++index;
  return argv[index];
}

bool matches_flag(const wchar_t* value, std::wstring_view short_flag, std::wstring_view long_flag) {
  const std::wstring_view view(value);
  return view == short_flag || view == long_flag;
}

}  // namespace

LocateOptions parse_locate_args(int argc, wchar_t* argv[]) {
  LocateOptions options;

  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    if (matches_flag(argv[i], L"-h", L"--help")) {
      throw std::runtime_error("help");
    }
    if (matches_flag(argv[i], L"-i", L"--ignore-case")) {
      options.ignore_case = true;
      continue;
    }
    if (arg == L"--case-sensitive") {
      options.ignore_case = false;
      continue;
    }
    if (matches_flag(argv[i], L"-c", L"--count")) {
      options.count_only = true;
      continue;
    }
    if (matches_flag(argv[i], L"-0", L"--print0")) {
      options.print0 = true;
      continue;
    }
    if (matches_flag(argv[i], L"-v", L"--verbose")) {
      options.verbose = true;
      continue;
    }
    if (matches_flag(argv[i], L"-l", L"--limit")) {
      options.limit = static_cast<std::size_t>(std::stoull(require_value(i, argc, argv)));
      continue;
    }
    if (matches_flag(argv[i], L"-p", L"--path")) {
      options.path_prefix = normalize_path(require_value(i, argc, argv));
      continue;
    }
    if (!arg.empty() && arg.front() == L'-') {
      throw std::runtime_error("unknown locate flag");
    }
    if (!options.pattern.empty()) {
      throw std::runtime_error("only one search pattern is supported");
    }
    options.pattern = arg;
  }

  if (options.pattern.empty()) {
    throw std::runtime_error("missing search pattern");
  }

  return options;
}

UpdateOptions parse_update_args(int argc, wchar_t* argv[]) {
  UpdateOptions options;

  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    if (matches_flag(argv[i], L"-h", L"--help")) {
      throw std::runtime_error("help");
    }
    if (arg == L"--all-fixed-drives") {
      options.all_fixed_drives = true;
      continue;
    }
    if (arg == L"--root") {
      options.include_roots.push_back(normalize_path(require_value(i, argc, argv)));
      options.all_fixed_drives = false;
      continue;
    }
    if (arg == L"--exclude") {
      options.exclude_roots.push_back(normalize_path(require_value(i, argc, argv)));
      continue;
    }
    if (arg == L"--output") {
      options.output_path = normalize_path(require_value(i, argc, argv));
      continue;
    }
    if (arg == L"--threads") {
      options.threads = static_cast<std::size_t>(std::stoull(require_value(i, argc, argv)));
      continue;
    }
    if (matches_flag(argv[i], L"-v", L"--verbose")) {
      options.verbose = true;
      continue;
    }
    if (!arg.empty() && arg.front() == L'-') {
      throw std::runtime_error("unknown updatedb flag");
    }
    options.include_roots.push_back(normalize_path(arg));
    options.all_fixed_drives = false;
  }

  return options;
}

std::wstring locate_help_text() {
  return L"Usage: wloc [options] <pattern>\n"
         L"  -i, --ignore-case       Case-insensitive search (default)\n"
         L"      --case-sensitive    Exact case-sensitive search\n"
         L"  -c, --count             Print only the number of matches\n"
         L"  -l, --limit <n>         Limit the number of results\n"
         L"  -0, --print0            NUL-terminate each result\n"
         L"  -p, --path <root>       Restrict results to a path prefix\n"
         L"  -v, --verbose           Print extra diagnostics\n"
         L"  -h, --help              Show this help text\n";
}

std::wstring update_help_text() {
  return L"Usage: wupdatedb [options]\n"
         L"      --all-fixed-drives  Index fixed NTFS drives (default)\n"
         L"      --root <path>       Add an include root\n"
         L"      --exclude <path>    Exclude a root or subtree\n"
         L"      --output <file>     Write database to a custom path\n"
         L"      --threads <n>       Use a custom worker count\n"
         L"  -v, --verbose           Print progress messages\n"
         L"  -h, --help              Show this help text\n";
}

}  // namespace wloc
