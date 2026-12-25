// splitsByDocRange, expandsTerms, countsWithoutPostings (query_hints.h).
#include "query_hints.h"

#include <algorithm>

#include "luxir/api/luxir_types.hpp"
#include "luxir/query/Query.h"

namespace luxir_c {
namespace {

using namespace luxir::api;

// Queries whose terms come from a walk of the term dictionary.
template <class T>
constexpr bool walksDictionary = std::is_same_v<T, PrefixQuery> || std::is_same_v<T, WildcardQuery> ||
                                 std::is_same_v<T, RegexQuery> || std::is_same_v<T, FuzzyQuery>;

template <class F>
bool allClauses(const BooleanQuery& query, const F& test) {
  for (auto list : {query.required, query.optional, query.filter, query.prohibited})
    if (!std::all_of(list.begin(), list.end(), test)) return false;
  return true;
}

}  // namespace

bool splitsByDocRange(const luxir::api::Query& wire) {
  return std::visit(
      [](const auto& arm) -> bool {
        using T = std::decay_t<decltype(arm)>;
        if constexpr (std::is_same_v<T, Match> || std::is_same_v<T, PhraseQuery> ||
                      std::is_same_v<T, MatchPhrasePrefixQuery> || std::is_same_v<T, bool> || walksDictionary<T>) {
          // Term expansion is per segment, not per doc: each split repeats the dictionary
          // walk and divides the match walk.
          return true;
        } else if constexpr (std::is_same_v<T, BooleanQuery>) {
          return allClauses(arm, splitsByDocRange);
        } else {
          return false;
        }
      },
      wire.kind);
}

bool expandsTerms(const luxir::api::Query& wire,
                  const std::function<const luxir::Query*(const luxir::api::Query&)>& lowerLeaf) {
  return std::visit(
      [&](const auto& arm) -> bool {
        using T = std::decay_t<decltype(arm)>;
        if constexpr (walksDictionary<T>) {
          return true;
        } else if constexpr (std::is_same_v<T, Match>) {
          // Several words lower to a boolean of per-word queries: read the flags instead.
          return arm.case_insensitive || arm.fuzziness.has_value();
        } else if constexpr (std::is_same_v<T, BooleanQuery>) {
          return !allClauses(arm, [&](const auto& clause) { return !expandsTerms(clause, lowerLeaf); });
        } else {
          const luxir::Query* lowered = lowerLeaf(wire);
          if (lowered == nullptr) return false;
          switch (lowered->getKind()) {
            case luxir::QueryKind::FUZZY:
            case luxir::QueryKind::AUTOMATON:
            case luxir::QueryKind::PREFIX:
            case luxir::QueryKind::TERM_RANGE:
              return true;
            default:
              return false;
          }
        }
      },
      wire.kind);
}

bool countsWithoutPostings(const luxir::Query* lowered) {
  return lowered == nullptr || lowered->getKind() == luxir::QueryKind::TERM ||
         lowered->getKind() == luxir::QueryKind::NONE;
}

}  // namespace luxir_c
