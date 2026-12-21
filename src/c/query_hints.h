// Query-shape hints for callers that plan around a query.
#pragma once

namespace luxir {
class Query;
namespace api {
struct Query;
}
}  // namespace luxir

namespace luxir_c {

// Whether running the query on doc ranges in parallel costs about what one run costs:
// terms, phrases, phrase prefixes, match-all and booleans of only those. Walks the
// request tree: the lowered BooleanQuery does not expose its clauses.
bool splitsByDocRange(const luxir::api::Query& wire);

// Whether a whole-index count needs no postings: a single term (its document
// frequency) or a query that matches nothing (nullptr).
bool countsWithoutPostings(const luxir::Query* lowered);

}  // namespace luxir_c
