// luxir_query_*: upstream's JSON queries, decoded once and checked against a schema.
#include <omp.h>

#include <memory_resource>

#include "handles.h"
#include "internal.h"
#include "query_hints.h"

#include "luxir/api/build.h"
#include "luxir/query/ParseContext.h"
#include "luxir/query/ProtobufQueryParser.h"
#include "luxir/query/Query.h"
#include "luxir/schema/Schema.h"
#include "luxir/util/MemPool.h"

using namespace luxir_c;

namespace luxir_c {

luxir::Query* lowerQuery(const luxir::api::Query& wire, luxir::Schema& schema,
                         const std::shared_ptr<luxir::IndexReader>* reader, luxir::MemPool& pool,
                         google::protobuf::Arena& arena) {
  try {
    luxir::ParseView view(schema, nullptr, reader, nullptr);
    luxir::ParseContext context(pool, schema, arena, luxir::CoerceContext{}, "query", nullptr, &view);
    return luxir::ProtobufQueryParser(context).parse(wire);
  } catch (const Error&) {
    throw;
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& e) {
    throw Error{LUXIR_E_INVALID_QUERY, std::string("query: ") + e.what()};
  }
}

luxir::api::Query withSearchWidth(const luxir::api::Query& wire, uint32_t efSearch) {
  luxir::api::Query out = wire;  // shallow: views still point into the prepared query
  auto* knn = std::get_if<luxir::api::KnnQuery>(&out.kind);
  if (knn == nullptr || efSearch == 0) return out;
  auto ivf = knn->ivf.value_or(luxir::api::KnnQuery::Ivf{});
  ivf.nprobe = (int32_t)std::min<uint32_t>(efSearch, INT32_MAX);
  knn->ivf = ivf;
  return out;
}

}  // namespace luxir_c

namespace {

std::shared_ptr<luxir::Schema> parseSchema(const char* json) {
  std::pmr::monotonic_buffer_resource mr;
  auto* def = luxir::api::build::allocMessage<luxir::api::SchemaDef>(mr);
  std::string error;
  if (!luxir::api::read_json(*def, luxir::api::build::arenaStr(mr, json), mr, &error))
    throw Error{LUXIR_E_INVALID_QUERY, "schema_json: " + error};
  try {
    return luxir::Schema::fromProto(*def);
  } catch (const std::exception& e) {
    throw Error{LUXIR_E_INVALID_QUERY, std::string("schema_json: ") + e.what()};
  }
}

}  // namespace

extern "C" luxir_query* luxir_query_prepare(const char* schema_json, const char* query_json, size_t length) {
  return guardPtr<luxir_query>([&] {
    omp_set_num_threads(1);
    requireArg(schema_json, "schema_json");
    requireArg(query_json, "query_json");
    auto schema = parseSchema(schema_json);
    auto q = std::make_unique<luxir_query>();
    q->json.assign(query_json, length);
    q->wire = luxir::api::build::allocMessage<luxir::api::Query>(q->mr);
    std::string error;
    if (!luxir::api::read_json(*q->wire, q->json, q->mr, &error)) throw Error{LUXIR_E_INVALID_QUERY, "query: " + error};
    luxir::MemPool pool;
    google::protobuf::Arena arena;
    auto* lowered = lowerQuery(*q->wire, *schema, nullptr, pool, arena);
    q->splits = splitsByDocRange(*q->wire);
    q->expands = expandsTerms(*q->wire, [&](const luxir::api::Query& leaf) -> const luxir::Query* {
      return lowerQuery(leaf, *schema, nullptr, pool, arena);
    });
    q->counts = countsWithoutPostings(lowered);
    q->knn = lowered != nullptr && lowered->getKind() == luxir::QueryKind::KNN;
    return q.release();
  });
}

extern "C" int luxir_query_splits_by_doc_range(const luxir_query* query) {
  return guard([&] {
    requireArg(query, "query");
    return query->splits ? 1 : 0;
  });
}

extern "C" int luxir_query_expands_terms(const luxir_query* query) {
  return guard([&] {
    requireArg(query, "query");
    return query->expands ? 1 : 0;
  });
}

extern "C" int luxir_query_counts_without_postings(const luxir_query* query) {
  return guard([&] {
    requireArg(query, "query");
    return query->counts ? 1 : 0;
  });
}

extern "C" void luxir_query_free(luxir_query* query) { delete query; }
