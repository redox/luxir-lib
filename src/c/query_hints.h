// Query-shape hints for callers that plan around a query.
#pragma once

#include <functional>

namespace luxir {
class Query;
namespace api {
struct Query;
}
}  // namespace luxir

namespace luxir_c {

// Whether doc ranges of the query return the whole query's matches at about the whole
// run's cost: terms, phrases, phrase prefixes, match-all, prefix, wildcard, regex, fuzzy
// and booleans of only those (the multi-term ones repeat their dictionary walk per range:
// expandsTerms). Walks the request tree: the lowered BooleanQuery does not expose its
// clauses.
bool splitsByDocRange(const luxir::api::Query& wire);

// Whether the query walks a term dictionary to find its terms: prefix, wildcard, regex,
// fuzzy, a fuzzy or case-insensitive match, a range over a string field, or a boolean
// holding one. Each search or count repeats that walk, whatever its doc range. lowerLeaf
// lowers a clause that is not a boolean (nullptr: matches nothing).
bool expandsTerms(const luxir::api::Query& wire,
                  const std::function<const luxir::Query*(const luxir::api::Query&)>& lowerLeaf);

// Whether a whole-index count needs no postings: a single term (its document
// frequency) or a query that matches nothing (nullptr).
bool countsWithoutPostings(const luxir::Query* lowered);

}  // namespace luxir_c
