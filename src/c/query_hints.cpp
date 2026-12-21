// splitsByDocRange, countsWithoutPostings (query_hints.h).
#include "query_hints.h"

#include "luxir/api/luxir_types.hpp"
#include "luxir/query/Query.h"

namespace luxir_c {

bool splitsByDocRange(const luxir::api::Query& wire) {
  using namespace luxir::api;
  return std::visit(
      [](const auto& arm) -> bool {
        using T = std::decay_t<decltype(arm)>;
        if constexpr (std::is_same_v<T, Match> || std::is_same_v<T, PhraseQuery> ||
                      std::is_same_v<T, MatchPhrasePrefixQuery> || std::is_same_v<T, bool>) {
          return true;
        } else if constexpr (std::is_same_v<T, PrefixQuery> || std::is_same_v<T, WildcardQuery> ||
                             std::is_same_v<T, RegexQuery> || std::is_same_v<T, FuzzyQuery>) {
          // Their term expansion is per segment, not per doc: each split repeats the
          // dictionary scan and divides the match walk.
          return true;
        } else if constexpr (std::is_same_v<T, BooleanQuery>) {
          for (auto list : {arm.required, arm.optional, arm.filter, arm.prohibited})
            for (const auto& clause : list)
              if (!splitsByDocRange(clause)) return false;
          return true;
        } else {
          return false;
        }
      },
      wire.kind);
}

bool countsWithoutPostings(const luxir::Query* lowered) {
  return lowered == nullptr || lowered->getKind() == luxir::QueryKind::TERM ||
         lowered->getKind() == luxir::QueryKind::NONE;
}

}  // namespace luxir_c
