/* Vector columns and kNN through the C ABI. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fixtures.h"
#include "harness.h"

enum { DIMS = 16 };

/* rid = 1000 + i, title "plain <i>", emb: a unit vector on dimension i % 16 plus small
 * deterministic noise. null_row (>= 0): that row has a null emb and the title "lonely". */
static void build_vectors(size_t n, long null_row, lx_index_fixture* out, float* vectors) {
  uint64_t* rids = calloc(n, sizeof *rids);
  char (*text)[32] = calloc(n, sizeof *text);
  const char** titles = calloc(n, sizeof *titles);
  uint32_t x = 7;
  for (size_t i = 0; i < n; i++) {
    rids[i] = 1000 + i;
    snprintf(text[i], sizeof text[i], (long)i == null_row ? "lonely" : "plain %zu", i);
    titles[i] = text[i];
    for (size_t d = 0; d < DIMS; d++) {
      x = x * 1103515245u + 12345u;
      vectors[i * DIMS + d] = ((float)((x >> 16) & 0x7fff) / 32767.0f - 0.5f) * 0.1f;
    }
    vectors[i * DIMS + i % DIMS] += 1.0f;
  }
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, n));
  lx_columns_add(&cols, lx_col_utf8("title", titles, n));
  lx_col* emb = lx_col_vec_f32("emb", vectors, DIMS, n);
  if (null_row >= 0) lx_col_set_null(emb, (size_t)null_row);
  lx_columns_add(&cols, emb);
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = luxir_builder_new(&schema, &options);
  schema.release(&schema);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  if (b == NULL || luxir_builder_add(b, &batch) != LUXIR_OK || luxir_builder_finish(b, &w.writer, &info) != LUXIR_OK) {
    fprintf(stderr, "build_vectors: %s\n", luxir_last_error_message());
    abort();
  }
  out->schema_json = strdup(info.schema_json);
  out->data = w.data;
  out->size = w.size;
  luxir_builder_free(b);
  free(rids);
  free(text);
  free(titles);
}

static void knn_json(char* out, size_t cap, size_t dim, int k) {
  size_t at = (size_t)snprintf(out, cap, "{\"knn\":{\"field\":\"emb\",\"query\":[");
  for (size_t d = 0; d < DIMS; d++) at += (size_t)snprintf(out + at, cap - at, "%s%s", d ? "," : "", d == dim ? "1" : "0");
  snprintf(out + at, cap - at, "],\"k\":%d}}", k);
}

static luxir_query* knn_query(const lx_index_fixture* f, size_t dim, int k) {
  char json[512];
  knn_json(json, sizeof json, dim, k);
  return luxir_query_prepare(f->schema_json, json, strlen(json));
}

static luxir_search_options top(uint64_t limit) {
  luxir_search_options o = {0};
  o.collect = LUXIR_COLLECT_TOP;
  o.limit = limit;
  return o;
}

static lx_index_fixture big;
static float big_vectors[2000 * DIMS];

static const lx_index_fixture* big_fixture(void) {
  if (big.data == NULL) build_vectors(2000, -1, &big, big_vectors);
  return &big;
}

LX_TEST(test_knn_top_k) {
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(big_fixture(), &r);
  luxir_query* q = knn_query(big_fixture(), 3, 10);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = top(10);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL && hits->scores != NULL);
  LX_CHECK_EQ_INT(hits->count, 10);
  for (uint64_t i = 0; i < hits->count; i++) {
    LX_CHECK((hits->row_keys[i] - 1000) % DIMS == 3);
    if (i > 0) LX_CHECK(hits->scores[i] <= hits->scores[i - 1]);
  }
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_knn_ef_search) {
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(big_fixture(), &r);
  luxir_query* q = knn_query(big_fixture(), 5, 10);
  LX_REQUIRE(index != NULL && q != NULL);
  uint32_t widths[] = {4, 128};
  for (int w = 0; w < 2; w++) {
    luxir_search_options o = top(10);
    o.ef_search = widths[w];
    luxir_hits* hits = NULL;
    LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
    LX_REQUIRE(hits != NULL);
    LX_CHECK_EQ_INT(hits->count, 10);
    if (widths[w] == 128)
      for (uint64_t i = 0; i < hits->count; i++) LX_CHECK((hits->row_keys[i] - 1000) % DIMS == 5);
    luxir_hits_free(hits);
  }
  luxir_query_free(q);
  luxir_index_close(index);
}

static double cosine3(const float* v, size_t dim) {
  double dot = v[dim], norm = 0;
  for (size_t d = 0; d < DIMS; d++) norm += (double)v[d] * v[d];
  return dot / sqrt(norm);
}

LX_TEST(test_knn_small_index_exact) {
  enum { N = 200 };
  static float vectors[N * DIMS];
  lx_index_fixture small;
  build_vectors(N, -1, &small, vectors);
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(&small, &r);
  luxir_query* q = knn_query(&small, 3, 10);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = top(10);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL && hits->count == 10);
  /* Brute force: the ten best cosines, best first. */
  int taken[N] = {0};
  for (int k = 0; k < 10; k++) {
    int best = -1;
    for (int i = 0; i < N; i++)
      if (!taken[i] && (best < 0 || cosine3(vectors + i * DIMS, 3) > cosine3(vectors + best * DIMS, 3))) best = i;
    taken[best] = 1;
    LX_CHECK_EQ_INT(hits->row_keys[k], 1000 + best);
  }
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
  lx_fixture_free(&small);
}

LX_TEST(test_knn_needs_top_limit) {
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(big_fixture(), &r);
  luxir_query* q = knn_query(big_fixture(), 3, 10);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_hits* hits = NULL;
  luxir_search_options doc_order = {0};
  doc_order.collect = LUXIR_COLLECT_DOC_ORDER;
  doc_order.limit = 10;
  LX_CHECK_STATUS(luxir_search(index, q, &doc_order, &hits), LUXIR_E_INVALID_ARGUMENT);
  luxir_search_options unlimited = top(0);
  LX_CHECK_STATUS(luxir_search(index, q, &unlimited, &hits), LUXIR_E_INVALID_ARGUMENT);
  luxir_search_options ranged = top(10);
  ranged.doc_begin = 100;
  ranged.doc_end = 200;
  LX_CHECK_STATUS(luxir_search(index, q, &ranged, &hits), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(hits == NULL);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_knn_null_vector_row) {
  enum { N = 200 };
  static float vectors[N * DIMS];
  lx_index_fixture f;
  build_vectors(N, 7, &f, vectors);
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(&f, &r);
  const char* text = "{\"match\":{\"title\":\"lonely\"}}";
  luxir_query* by_text = luxir_query_prepare(f.schema_json, text, strlen(text));
  luxir_query* by_vector = knn_query(&f, 7, N);
  LX_REQUIRE(index != NULL && by_text != NULL && by_vector != NULL);
  luxir_index_info info;
  LX_CHECK_STATUS(luxir_index_info_get(index, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, N);
  luxir_search_options o = top(10);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, by_text, &o, &hits), LUXIR_OK);
  LX_CHECK(hits != NULL && hits->count == 1 && hits->row_keys[0] == 1007);
  luxir_hits_free(hits);
  luxir_search_options all = top(N);
  LX_CHECK_STATUS(luxir_search(index, by_vector, &all, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL);
  LX_CHECK_EQ_INT(hits->count, N - 1);
  for (uint64_t i = 0; i < hits->count; i++) LX_CHECK(hits->row_keys[i] != 1007);
  luxir_hits_free(hits);
  luxir_query_free(by_text);
  luxir_query_free(by_vector);
  luxir_index_close(index);
  lx_fixture_free(&f);
}
