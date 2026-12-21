// TopCollector, collectDocOrder (collectors.h).
#include "collectors.h"

#include <algorithm>

#include "luxir/reader/PostingsReader.h"

namespace luxir_c {
namespace {

// a ranks before b.
bool before(const Hit& a, const Hit& b) {
  if (a.score != b.score) return a.score > b.score;
  if (a.segment != b.segment) return a.segment < b.segment;
  return a.doc < b.doc;
}

int32_t first(luxir::Query::Scorer& scorer, int32_t begin) { return begin > 0 ? scorer.advance(begin) : scorer.next(); }

}  // namespace

void TopCollector::collect(luxir::Query::Scorer& scorer, uint32_t segment, int32_t begin, int32_t end) {
  for (int32_t doc = first(scorer, begin); doc != luxir::PostingsReader::END && doc < end; doc = scorer.next()) {
    Hit hit{segment, doc, scorer.score()};
    if (limit == 0 || heap.size() < limit) {
      heap.push_back(hit);
      if (limit != 0) {
        std::push_heap(heap.begin(), heap.end(), before);  // front: the worst kept hit
        if (heap.size() == limit) scorer.setMinCompetitiveScore(heap.front().score);
      }
      continue;
    }
    if (!before(hit, heap.front())) continue;
    std::pop_heap(heap.begin(), heap.end(), before);
    heap.back() = hit;
    std::push_heap(heap.begin(), heap.end(), before);
    scorer.setMinCompetitiveScore(heap.front().score);
  }
}

std::vector<Hit> TopCollector::take() {
  std::sort(heap.begin(), heap.end(), before);
  return std::move(heap);
}

bool collectDocOrder(luxir::Query::Scorer& scorer, uint32_t segment, int32_t begin, int32_t end, uint64_t limit,
                     bool scores, std::vector<Hit>& out) {
  if (limit != 0 && out.size() >= limit) return true;
  for (int32_t doc = first(scorer, begin); doc != luxir::PostingsReader::END && doc < end; doc = scorer.next()) {
    out.push_back({segment, doc, scores ? scorer.score() : 0.0f});
    if (limit != 0 && out.size() >= limit) return true;
  }
  return false;
}

}  // namespace luxir_c
