/* A shared library embedding the C archive (capi_dlopen loads it). */
#include <string.h>

#include "../fixtures.h"

/* Builds 500 fixture rows, opens them and counts "round" titles: 50 when it works. */
int capi_ext_run(void) {
  lx_index_fixture f;
  lx_build_fixture(500, &f);
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(&f, &r);
  const char* json = "{\"match\":{\"title\":\"round\"}}";
  luxir_query* q = luxir_query_prepare(f.schema_json, json, strlen(json));
  uint64_t n = 0;
  int rc = index != NULL && q != NULL ? luxir_count(index, q, 0, 0, &n) : -1;
  luxir_query_free(q);
  luxir_index_close(index);
  lx_fixture_free(&f);
  return rc == LUXIR_OK ? (int)n : -1;
}
