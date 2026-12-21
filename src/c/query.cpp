// luxir_query_*: a JSON query parsed against a schema (implemented by the search task).
#include "internal.h"

using namespace luxir_c;

extern "C" luxir_query* luxir_query_prepare(const char* schema_json, const char* query_json, size_t length) {
  return guardPtr<luxir_query>([&]() -> luxir_query* {
    requireArg(schema_json, "schema_json");
    requireArg(query_json, "query_json");
    notImplemented("luxir_query_prepare");
  });
}

extern "C" int luxir_query_splits_by_doc_range(const luxir_query* query) {
  return guard([&] {
    requireArg(query, "query");
    notImplemented("luxir_query_splits_by_doc_range");
    return LUXIR_OK;
  });
}

extern "C" int luxir_query_counts_without_postings(const luxir_query* query) {
  return guard([&] {
    requireArg(query, "query");
    notImplemented("luxir_query_counts_without_postings");
    return LUXIR_OK;
  });
}

extern "C" void luxir_query_free(luxir_query* query) {
  if (query == nullptr) return;
}
