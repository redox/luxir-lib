// The C ABI's opaque handles, shared by index.cpp, query.cpp and search.cpp.
#pragma once

#include <memory>
#include <memory_resource>
#include <string>

#include <luxir_lib/luxir.h>

namespace google::protobuf {
class Arena;
}
namespace luxir {
class IndexReader;
class MemPool;
class Query;
class Schema;
namespace api {
struct Query;
}
}  // namespace luxir

struct luxir_index {
  luxir_reader in;
  std::shared_ptr<luxir::IndexReader> reader;
  std::string rowKey, schemaJson, engineVersion;
  uint64_t numDocs = 0;
};

struct luxir_query {
  std::string json;  // what wire's views point into
  std::pmr::monotonic_buffer_resource mr;
  luxir::api::Query* wire = nullptr;
  bool splits = false, counts = false, expands = false, knn = false;
};

namespace luxir_c {

// Lowers wire against schema (and reader, when searching). Returns nullptr for a
// query that matches nothing; throws Error{LUXIR_E_INVALID_QUERY} when it does not
// lower, for instance on a field schema does not have.
luxir::Query* lowerQuery(const luxir::api::Query& wire, luxir::Schema& schema,
                         const std::shared_ptr<luxir::IndexReader>* reader, luxir::MemPool& pool,
                         google::protobuf::Arena& arena);

// wire with a kNN root's IVF effort (ivf.nprobe) set to efSearch: upstream's
// approximate kNN is IVF, and nprobe is its search width. 0, or another query: wire.
luxir::api::Query withSearchWidth(const luxir::api::Query& wire, uint32_t efSearch);

}  // namespace luxir_c
