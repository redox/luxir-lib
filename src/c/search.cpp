// luxir_search, luxir_count, luxir_hits_free (implemented by the search task).
#include "internal.h"

using namespace luxir_c;

extern "C" int luxir_search(const luxir_index* index, const luxir_query* query, const luxir_search_options* options,
                            luxir_hits** out) {
  if (out != nullptr) *out = nullptr;
  return guard([&] {
    requireArg(index, "index");
    requireArg(query, "query");
    requireArg(out, "out");
    notImplemented("luxir_search");
    return LUXIR_OK;
  });
}

extern "C" int luxir_count(const luxir_index* index, const luxir_query* query, uint32_t doc_begin, uint32_t doc_end,
                           uint64_t* out) {
  return guard([&] {
    requireArg(index, "index");
    requireArg(query, "query");
    requireArg(out, "out");
    notImplemented("luxir_count");
    return LUXIR_OK;
  });
}

extern "C" void luxir_hits_free(luxir_hits* hits) {
  if (hits == nullptr) return;
}
