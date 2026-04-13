#include "wloc/search.hpp"

#include "wloc/path_utils.hpp"

#include <algorithm>
#include <iterator>

namespace wloc {

namespace {

std::vector<std::uint32_t> intersect_postings(const std::vector<std::vector<std::uint32_t>>& postings) {
  if (postings.empty()) {
    return {};
  }

  std::vector<std::uint32_t> result = postings.front();
  for (std::size_t i = 1; i < postings.size() && !result.empty(); ++i) {
    std::vector<std::uint32_t> next;
    std::set_intersection(result.begin(), result.end(), postings[i].begin(), postings[i].end(),
                          std::back_inserter(next));
    result = std::move(next);
  }
  return result;
}

}  // namespace

std::vector<std::wstring> locate_paths(const QueryDatabase& database, std::wstring_view pattern, bool ignore_case,
                                       std::optional<std::wstring_view> path_prefix,
                                       std::optional<std::size_t> limit) {
  std::vector<std::wstring> matches;
  if (!database.valid()) {
    return matches;
  }

  const std::wstring normalized_pattern =
      ignore_case ? to_lower_ascii_insensitive(pattern) : std::wstring(pattern);
  const std::optional<std::wstring> normalized_prefix =
      path_prefix ? std::optional<std::wstring>(normalize_path(std::wstring(*path_prefix))) : std::nullopt;

  std::vector<std::uint32_t> candidates;
  if (ignore_case && normalized_pattern.size() >= 3) {
    std::vector<std::vector<std::uint32_t>> postings;
    for (std::uint32_t trigram : trigrams_for(normalized_pattern)) {
      auto posting = database.postings_for(trigram);
      if (!posting) {
        return matches;
      }
      postings.push_back(std::move(*posting));
    }
    candidates = intersect_postings(postings);
  } else {
    candidates.resize(database.size());
    for (std::uint32_t i = 0; i < database.size(); ++i) {
      candidates[i] = i;
    }
  }

  for (std::uint32_t index : candidates) {
    const QueryRecord record = database.record(index);
    const std::wstring_view haystack = ignore_case ? record.lowercase_path : record.original_path;
    if (haystack.find(normalized_pattern) == std::wstring_view::npos) {
      continue;
    }
    if (normalized_prefix && !starts_with_path(std::wstring(record.original_path), *normalized_prefix)) {
      continue;
    }
    matches.emplace_back(record.original_path);
    if (limit && matches.size() >= *limit) {
      break;
    }
  }

  return matches;
}

}  // namespace wloc
