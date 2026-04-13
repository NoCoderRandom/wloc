#include "wloc/config.hpp"
#include "wloc/db.hpp"
#include "wloc/path_utils.hpp"
#include "wloc/scanner.hpp"
#include "wloc/search.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct TestFailure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

void expect(bool condition, const std::string& message) {
  if (!condition) {
    throw TestFailure(message);
  }
}

void test_path_normalization() {
  expect(wloc::normalize_path(L"c:/Temp/demo\\") == L"C:\\Temp\\demo", "normalize_path should normalize path syntax");
  expect(wloc::starts_with_path(L"C:\\Temp\\Demo\\File.txt", L"c:\\temp"), "prefix checks should be case-insensitive");
}

void test_trigrams() {
  const auto trigrams = wloc::trigrams_for(L"banana");
  expect(!trigrams.empty(), "banana should generate trigrams");
  expect(std::find(trigrams.begin(), trigrams.end(), wloc::trigram_of(L"ban")) != trigrams.end(),
         "trigram list should contain ban");
}

void test_database_round_trip() {
  const auto base = std::filesystem::temp_directory_path() / "wloc-tests";
  std::filesystem::create_directories(base);
  const auto db_path = base / "roundtrip.db";

  wloc::BuildDatabase database;
  database.records.push_back({L"C:\\Work\\Alpha.txt", L"c:\\work\\alpha.txt"});
  database.records.push_back({L"C:\\Work\\Beta.txt", L"c:\\work\\beta.txt"});
  database.records.push_back({L"D:\\Logs\\Gamma.log", L"d:\\logs\\gamma.log"});
  wloc::write_database_atomic(db_path.wstring(), database);

  auto query = wloc::QueryDatabase::open(db_path.wstring());
  expect(query.valid(), "query database should be valid");
  expect(query.size() == 3, "query database should expose three records");

  const auto matches = wloc::locate_paths(query, L"alpha", true, std::nullopt, std::nullopt);
  expect(matches.size() == 1, "alpha search should return one result");
  expect(matches.front() == L"C:\\Work\\Alpha.txt", "alpha search should return the right path");
}

void test_prefix_and_limit() {
  const auto base = std::filesystem::temp_directory_path() / "wloc-tests";
  std::filesystem::create_directories(base);
  const auto db_path = base / "prefix.db";

  wloc::BuildDatabase database;
  database.records.push_back({L"C:\\Root\\One.txt", L"c:\\root\\one.txt"});
  database.records.push_back({L"C:\\Root\\Two.txt", L"c:\\root\\two.txt"});
  database.records.push_back({L"D:\\Root\\Three.txt", L"d:\\root\\three.txt"});
  wloc::write_database_atomic(db_path.wstring(), database);

  auto query = wloc::QueryDatabase::open(db_path.wstring());
  const auto matches = wloc::locate_paths(query, L".txt", true, std::wstring_view(L"C:\\Root"), 1);
  expect(matches.size() == 1, "limit should cap results");
  expect(matches.front().rfind(L"C:\\Root\\", 0) == 0, "prefix filter should constrain matches");
}

void test_corrupt_database_is_rejected() {
  const auto base = std::filesystem::temp_directory_path() / "wloc-tests";
  std::filesystem::create_directories(base);
  const auto db_path = base / "corrupt.db";

  std::ofstream output(db_path, std::ios::binary | std::ios::trunc);
  output << "bad";
  output.close();

  bool threw = false;
  try {
    (void)wloc::QueryDatabase::open(db_path.wstring());
  } catch (const std::exception&) {
    threw = true;
  }
  expect(threw, "corrupt databases should not open");
}

void test_smart_reuse_skips_unchanged_tree() {
  const auto base = std::filesystem::temp_directory_path() / "wloc-smart-tests";
  if (std::filesystem::exists(base)) {
    std::filesystem::remove_all(base);
  }
  std::filesystem::create_directories(base / "docs");
  std::ofstream(base / "docs" / "alpha.txt") << "alpha";
  std::ofstream(base / "docs" / "beta.txt") << "beta";

  wloc::ScanOptions options;
  options.include_roots = {wloc::canonicalize_root(base.wstring())};
  options.thread_count = 1;

  const auto first = wloc::scan_filesystem(options, nullptr, {});
  expect(first.database.records.size() == 2, "first scan should see both files");
  expect(first.scanned_directories >= 1, "first scan should scan directories");

  const auto db_path = (std::filesystem::temp_directory_path() / "wloc-smart-cache.db").wstring();
  wloc::write_database_atomic(db_path, first.database);
  auto previous_db = wloc::QueryDatabase::open(db_path);

  const auto second = wloc::scan_filesystem(options, &previous_db, first.directory_state);
  expect(second.database.records.size() == 2, "second scan should reuse records");
  expect(second.reused_directories >= 1, "second scan should reuse at least one directory");
  expect(second.reused_records == 2, "second scan should reuse both file records");
}

}  // namespace

int main() {
  const std::vector<std::function<void()>> tests = {
      test_path_normalization,
      test_trigrams,
      test_database_round_trip,
      test_prefix_and_limit,
      test_corrupt_database_is_rejected,
      test_smart_reuse_skips_unchanged_tree,
  };

  try {
    for (const auto& test : tests) {
      test();
    }
    std::cout << "All tests passed\n";
    return 0;
  } catch (const TestFailure& failure) {
    std::cerr << "Test failed: " << failure.what() << "\n";
    return 1;
  } catch (const std::exception& error) {
    std::cerr << "Unexpected error: " << error.what() << "\n";
    return 1;
  }
}
