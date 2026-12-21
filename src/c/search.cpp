// luxir_search, luxir_count: one lowered query over an open index, no LuxirNode.
#include <omp.h>

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <vector>

#include "bundle.h"
#include "collectors.h"
#include "handles.h"
#include "internal.h"

#include "luxir/query/Query.h"
#include "luxir/query/QueryPrep.h"
#include "luxir/reader/IntColReader.h"
#include "luxir/reader/PostingsReader.h"
#include "luxir/schema/FieldType.h"
#include "luxir/schema/Schema.h"
#include "luxir/search/IndexReader.h"
#include "luxir/util/MemPool.h"
#include "luxir/util/NumericUtils.h"

using namespace luxir_c;

namespace {

[[noreturn]] void invalid(const std::string& message) { throw Error{LUXIR_E_INVALID_ARGUMENT, message}; }

// The global doc range [begin, end) of a request, clamped to the index.
struct DocRange {
  int64_t begin, end;
};

DocRange docRange(luxir::IndexReader& reader, uint32_t begin, uint32_t end) {
  if (end != 0 && begin >= end)
    invalid("doc range [" + std::to_string(begin) + ", " + std::to_string(end) + ") is empty");
  int64_t maxDoc = 0;
  for (auto& segment : reader.segments()) maxDoc += segment.maxDoc();
  int64_t e = end == 0 ? maxDoc : std::min<int64_t>(end, maxDoc);
  return {std::min<int64_t>(begin, e), e};
}

bool wholeIndex(luxir::IndexReader& reader, DocRange range) {
  return range.begin == 0 && range.end == docRange(reader, 0, 0).end;
}

// [begin, end) of range inside one segment.
std::pair<int32_t, int32_t> local(const luxir::IndexReader::Segment& segment, DocRange range) {
  int64_t b = std::clamp<int64_t>(range.begin - segment.base, 0, segment.maxDoc());
  int64_t e = std::clamp<int64_t>(range.end - segment.base, 0, segment.maxDoc());
  return {(int32_t)b, (int32_t)e};
}

// A query lowered against one index for one call, and the weight built for it.
struct Execution {
  luxir::api::Query wire;  // the prepared query with this call's search width
  luxir::MemPool pool;
  google::protobuf::Arena arena;
  luxir::Query* query = nullptr;
  luxir::Query::Context* context = nullptr;
  luxir::Query::Weight* weight = nullptr;
  std::unique_ptr<luxir::Query::Weight::PreparedWeight> prepared;
  std::vector<luxir::DocSet*> domains;

  Execution(const luxir_index& index, const luxir_query& q, int32_t flags, uint32_t efSearch = 0)
      : wire(withSearchWidth(*q.wire, efSearch)) {
    auto schema = index.reader->schema();
    query = lowerQuery(wire, *schema, &index.reader, pool, arena);
    if (query == nullptr) return;
    context = luxir::Query::Context::create(&arena, pool, *index.reader);
    weight = context->createRootWeight(*query, flags);
    if (weight->needsPrepare()) {
      domains.assign(index.reader->segments().size(), nullptr);
      luxir::Query::Weight::PrepareContext prepare(*index.reader, domains, nullptr, nullptr);
      prepared = weight->prepare(prepare);
    }
  }

  luxir::Query::SegmentSource* source() {
    if (prepared) return prepared.get();
    return weight;
  }

  luxir::Query::Scorer* scorer(luxir::IndexReader::Segment& segment) {
    return source() == nullptr ? nullptr : source()->createScorer(pool, segment);
  }
};

// The requested columns, checked against the index schema.
struct ColumnSpec {
  std::string name;
  luxir_column_type type;
  luxir::FieldType::Type fieldType;
};

ColumnSpec columnSpec(luxir::Schema& schema, const char* name) {
  requireArg(name, "column name");
  auto* type = schema.getFieldTypePtr(name);
  if (type == nullptr) invalid(std::string("column ") + name + ": no such field");
  auto t = type->type();
  if (!type->hasColumn() || type->multiValued() || !luxir::FieldType::isNumericColumn(t))
    invalid(std::string("column ") + name + ": not a single-valued numeric column");
  bool real = t == luxir::FieldType::FLOAT || t == luxir::FieldType::DOUBLE;
  return {name, real ? LUXIR_DOUBLE : LUXIR_INT64, t};
}

struct HitsOwner : luxir_hits {
  std::vector<uint64_t> keys;
  std::vector<float> scoreValues;
  std::vector<luxir_column> columnViews;
  std::vector<std::string> names;
  std::vector<std::vector<int64_t>> values;  // doubles stored by bits
  std::vector<std::vector<uint8_t>> present;
};

// Reads column name of every hit into out (and present), in one doc-order pass per segment.
void readColumn(luxir::IndexReader& reader, const std::vector<Hit>& hits, const std::vector<size_t>& order,
                std::string_view name, std::vector<int64_t>& out, std::vector<uint8_t>& present) {
  out.assign(hits.size(), 0);
  present.assign(hits.size(), 0);
  auto guardPool = luxir::MemPool::threadLocalPoolGuard();
  for (size_t at = 0; at < order.size();) {
    uint32_t seg = hits[order[at]].segment;
    size_t end = at;
    while (end < order.size() && hits[order[end]].segment == seg) end++;
    auto& postings = reader.segments()[seg].postingsReader();
    const auto* info = postings.fieldInfo(name);
    if (info != nullptr && info->numberColumn() != nullptr) {
      std::vector<int32_t> docs;
      for (size_t i = at; i < end; i++) docs.push_back(hits[order[i]].doc);
      luxir::IntColReader::getSingleValues(guardPool.pool(), postings, *info, docs,
                                           [&](size_t i, int32_t, int64_t value) {
                                             out[order[at + i]] = value;
                                             present[order[at + i]] = 1;
                                           });
    }
    at = end;
  }
}

luxir_hits* buildHits(luxir::IndexReader& reader, const std::string& rowKey, std::vector<Hit> hits, bool scores,
                      const std::vector<ColumnSpec>& columns) {
  auto owner = std::make_unique<HitsOwner>();
  luxir_hits& h = *owner;
  h = {};
  h.count = hits.size();
  std::vector<size_t> order(hits.size());
  std::iota(order.begin(), order.end(), 0);
  std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    return hits[a].segment != hits[b].segment ? hits[a].segment < hits[b].segment : hits[a].doc < hits[b].doc;
  });
  if (rowKey.empty()) throw Error{LUXIR_E_FORMAT, "index file names no row key column"};
  std::vector<int64_t> keys;
  std::vector<uint8_t> present;
  readColumn(reader, hits, order, rowKey, keys, present);
  owner->keys.resize(hits.size());
  for (size_t i = 0; i < hits.size(); i++) {
    if (!present[i]) throw Error{LUXIR_E_FORMAT, "a hit has no row key"};
    owner->keys[i] = (uint64_t)keys[i];
  }
  h.row_keys = owner->keys.data();
  if (scores) {
    owner->scoreValues.resize(hits.size());
    for (size_t i = 0; i < hits.size(); i++) owner->scoreValues[i] = hits[i].score;
    h.scores = owner->scoreValues.data();
  }
  owner->names.reserve(columns.size());
  owner->values.resize(columns.size());
  owner->present.resize(columns.size());
  for (size_t c = 0; c < columns.size(); c++) {
    auto& values = owner->values[c];
    readColumn(reader, hits, order, columns[c].name, values, owner->present[c]);
    if (columns[c].type == LUXIR_DOUBLE) {
      for (auto& v : values) {
        double d = columns[c].fieldType == luxir::FieldType::FLOAT ? (double)luxir::sortableInt32ToFloat((int32_t)v)
                                                                   : luxir::sortableInt64ToDouble(v);
        std::memcpy(&v, &d, sizeof d);
      }
    }
    owner->names.push_back(columns[c].name);
    bool all = std::all_of(owner->present[c].begin(), owner->present[c].end(), [](uint8_t p) { return p != 0; });
    owner->columnViews.push_back({owner->names.back().c_str(), columns[c].type, values.data(),
                                  all ? nullptr : owner->present[c].data()});
  }
  h.num_columns = columns.size();
  h.columns = owner->columnViews.empty() ? nullptr : owner->columnViews.data();
  return owner.release();
}

}  // namespace

extern "C" int luxir_search(const luxir_index* index, const luxir_query* query, const luxir_search_options* options,
                            luxir_hits** out) {
  if (out != nullptr) *out = nullptr;
  return guard([&] {
    omp_set_num_threads(1);
    requireArg(index, "index");
    requireArg(query, "query");
    requireArg(out, "out");
    luxir_search_options o{};
    if (options != nullptr) o = *options;
    if (o.collect != LUXIR_COLLECT_TOP && o.collect != LUXIR_COLLECT_DOC_ORDER) invalid("options->collect: unknown");
    if (o.num_columns != 0 && o.columns == nullptr) invalid("options->columns is NULL");
    auto& reader = *index->reader;
    auto range = docRange(reader, o.doc_begin, o.doc_end);
    if (query->knn && (o.collect != LUXIR_COLLECT_TOP || o.limit == 0 || !wholeIndex(reader, range)))
      invalid("a kNN query needs LUXIR_COLLECT_TOP, a limit and the whole index");
    std::vector<ColumnSpec> columns;
    auto schema = reader.schema();
    for (size_t i = 0; i < o.num_columns; i++) columns.push_back(columnSpec(*schema, o.columns[i]));
    bool top = o.collect == LUXIR_COLLECT_TOP;
    bool scores = top || o.want_scores != 0;
    int32_t flags = scores ? luxir::Query::NEED_SCORES : 0;
    if (top && o.limit > 0) flags |= luxir::Query::ALLOW_PRUNING;

    ReadSession session;
    Execution run(*index, *query, flags, o.ef_search);
    std::vector<Hit> hits;
    if (run.query != nullptr && range.begin < range.end) {
      // Every match of a constant-scoring query (regex, wildcard, fuzzy, ...) scores the
      // same, so its top K are its first K in doc order, as upstream's own collector
      // reduces them; scoring a walk of every match would give the same hits.
      bool ranked = top && !run.weight->isConstantScoring();
      TopCollector best(o.limit);
      auto segments = reader.segments();
      for (uint32_t s = 0; s < segments.size(); s++) {
        auto [begin, end] = local(segments[s], range);
        if (begin >= end) continue;
        auto* scorer = run.scorer(segments[s]);
        if (scorer == nullptr) continue;
        if (ranked) best.collect(*scorer, s, begin, end);
        else if (collectDocOrder(*scorer, s, begin, end, o.limit, scores, hits)) break;
      }
      if (ranked) hits = best.take();
    }
    *out = buildHits(reader, index->rowKey, std::move(hits), scores, columns);
    return LUXIR_OK;
  });
}

extern "C" int luxir_count(const luxir_index* index, const luxir_query* query, uint32_t doc_begin, uint32_t doc_end,
                           uint64_t* out) {
  return guard([&] {
    omp_set_num_threads(1);
    requireArg(index, "index");
    requireArg(query, "query");
    requireArg(out, "out");
    auto& reader = *index->reader;
    auto range = docRange(reader, doc_begin, doc_end);
    ReadSession session;
    Execution run(*index, *query, 0);
    uint64_t n = 0;
    if (run.query != nullptr && range.begin < range.end) {
      bool whole = wholeIndex(reader, range) && query->counts;
      for (auto& segment : reader.segments()) {
        auto [begin, end] = local(segment, range);
        if (begin >= end) continue;
        if (whole && run.source() != nullptr) {
          if (auto exact = luxir::QueryPrep::supplierCount(run.source()->scorerSupplier(run.pool, segment))) {
            n += (uint64_t)*exact;
            continue;
          }
        }
        auto* scorer = run.scorer(segment);
        if (scorer == nullptr) continue;
        int32_t doc = begin > 0 ? scorer->advance(begin) : scorer->next();
        for (; doc != luxir::PostingsReader::END && doc < end; doc = scorer->next()) n++;
      }
    }
    *out = n;
    return LUXIR_OK;
  });
}

extern "C" void luxir_hits_free(luxir_hits* hits) { delete static_cast<HitsOwner*>(hits); }
