// TopCollector, collectDocOrder, countDocs (collectors.h).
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

// Calls visit(doc) for each match in [begin, end) until it returns false.
template <class F>
void eachDoc(luxir::Query::Scorer& scorer, int32_t begin, int32_t end, F&& visit) {
  int32_t doc = begin > 0 ? scorer.advance(begin) : scorer.next();
  while (doc != luxir::PostingsReader::END && doc < end && visit(doc)) doc = scorer.next();
}

}  // namespace

void TopCollector::collect(luxir::Query::Scorer& scorer, uint32_t segment, int32_t begin, int32_t end) {
  eachDoc(scorer, begin, end, [&](int32_t doc) {
    Hit hit{segment, doc, scorer.score()};
    if (limit == 0) {
      heap.push_back(hit);
      return true;
    }
    if (heap.size() == limit) {
      if (!before(hit, heap.front())) return true;  // front: the worst kept hit
      std::pop_heap(heap.begin(), heap.end(), before);
      heap.pop_back();
    }
    heap.push_back(hit);
    std::push_heap(heap.begin(), heap.end(), before);
    if (heap.size() == limit) scorer.setMinCompetitiveScore(heap.front().score);
    return true;
  });
}

std::vector<Hit> TopCollector::take() {
  std::sort(heap.begin(), heap.end(), before);
  return std::move(heap);
}

bool collectDocOrder(luxir::Query::Scorer& scorer, uint32_t segment, int32_t begin, int32_t end, uint64_t limit,
                     bool scores, std::vector<Hit>& out) {
  bool full = false;
  eachDoc(scorer, begin, end, [&](int32_t doc) {
    out.push_back({segment, doc, scores ? scorer.score() : 0.0f});
    full = limit != 0 && out.size() == limit;
    return !full;
  });
  return full;
}

uint64_t countDocs(luxir::Query::Scorer& scorer, int32_t begin, int32_t end) {
  uint64_t n = 0;
  eachDoc(scorer, begin, end, [&](int32_t) {
    n++;
    return true;
  });
  return n;
}

}  // namespace luxir_c
