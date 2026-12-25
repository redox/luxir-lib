// Hit collection over a segment scorer: top-scored (bounded heap) or doc order.
#pragma once

#include <cstdint>
#include <vector>

#include "luxir/query/Query.h"

namespace luxir_c {

struct Hit {
  uint32_t segment;
  int32_t doc;  // in its segment
  float score;
};

// The limit best hits by (score desc, then segment and doc asc) over every collect();
// limit 0 keeps every match. A full heap sets the scorer's minimum competitive score.
class TopCollector {
  uint64_t limit;
  std::vector<Hit> heap;

public:
  explicit TopCollector(uint64_t limit) : limit(limit) {}
  // Docs in [begin, end) of one segment, in segment order.
  void collect(luxir::Query::Scorer& scorer, uint32_t segment, int32_t begin, int32_t end);
  // Sorted best first.
  std::vector<Hit> take();
};

// Appends docs of [begin, end) in doc order until out, which holds fewer, holds limit hits (0: all).
// Returns whether the limit was reached.
bool collectDocOrder(luxir::Query::Scorer& scorer, uint32_t segment, int32_t begin, int32_t end, uint64_t limit,
                     bool scores, std::vector<Hit>& out);

// How many docs of [begin, end) match.
uint64_t countDocs(luxir::Query::Scorer& scorer, int32_t begin, int32_t end);

}  // namespace luxir_c
