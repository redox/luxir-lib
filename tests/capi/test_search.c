/* luxir_index_open, luxir_query_prepare, luxir_search, luxir_count over one fixture index. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "fixtures.h"
#include "harness.h"

#define ROUND_QUERY "{\"match\":{\"title\":\"round\"}}"

static luxir_query* prepare(const char* json) {
  return luxir_query_prepare(lx_search_fixture()->schema_json, json, strlen(json));
}

/* Opens the fixture on a fresh reader; the caller closes it. */
static luxir_index* open_index(lx_mem_reader* r) { return lx_open_fixture(lx_search_fixture(), r); }

static luxir_search_options top(uint64_t limit) {
  luxir_search_options o = {0};
  o.collect = LUXIR_COLLECT_TOP;
  o.limit = limit;
  return o;
}

static luxir_search_options doc_order(uint64_t limit) {
  luxir_search_options o = {0};
  o.collect = LUXIR_COLLECT_DOC_ORDER;
  o.limit = limit;
  return o;
}

LX_TEST(test_open_info) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  LX_REQUIRE(index != NULL);
  luxir_index_info info = {0};
  LX_CHECK_STATUS(luxir_index_info_get(index, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 2000);
  LX_CHECK_EQ_INT(info.format_version, 1);
  LX_CHECK(info.engine_version != NULL && strcmp(info.engine_version, luxir_version()) == 0);
  LX_CHECK(info.schema_json != NULL && strstr(info.schema_json, "\"title\"") != NULL);
  luxir_index_close(index);
}

LX_TEST(test_search_top_scored) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = top(5);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL);
  LX_CHECK_EQ_INT(hits->count, 5);
  LX_REQUIRE(hits->scores != NULL);
  for (uint64_t i = 0; i < hits->count; i++) {
    LX_CHECK((hits->row_keys[i] - 1000) % 10 == 0);
    if (i > 0) LX_CHECK(hits->scores[i] <= hits->scores[i - 1]);
  }
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_search_doc_order_first_n) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = doc_order(3);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL && hits->count == 3);
  LX_CHECK_EQ_INT(hits->row_keys[0], 1000);
  LX_CHECK_EQ_INT(hits->row_keys[1], 1010);
  LX_CHECK_EQ_INT(hits->row_keys[2], 1020);
  LX_CHECK(hits->scores == NULL);
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_search_all_unscored) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = doc_order(0);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL);
  LX_CHECK_EQ_INT(hits->count, 200);
  LX_CHECK(hits->scores == NULL);
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_search_doc_range_scores_whole_segment) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options whole = top(0);
  luxir_hits* all = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &whole, &all), LUXIR_OK);
  LX_REQUIRE(all != NULL && all->count == 200);
  luxir_search_options o = top(0);
  o.doc_begin = 100;
  o.doc_end = 300;
  luxir_hits* part = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &part), LUXIR_OK);
  LX_REQUIRE(part != NULL);
  LX_CHECK_EQ_INT(part->count, 20);
  for (uint64_t i = 0; i < part->count; i++) {
    LX_CHECK(part->row_keys[i] >= 1100 && part->row_keys[i] < 1300);
    int found = 0;
    for (uint64_t j = 0; j < all->count; j++)
      if (all->row_keys[j] == part->row_keys[i]) {
        found = 1;
        LX_CHECK(all->scores[j] == part->scores[i]);
      }
    LX_CHECK(found);
  }
  luxir_hits_free(part);
  luxir_hits_free(all);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_search_columns) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  const char* columns[] = {"pos"};
  luxir_search_options o = doc_order(0);
  o.columns = columns;
  o.num_columns = 1;
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_REQUIRE(hits != NULL && hits->num_columns == 1);
  luxir_column* c = &hits->columns[0];
  LX_CHECK(strcmp(c->name, "pos") == 0);
  LX_CHECK_EQ_INT(c->type, LUXIR_INT64);
  LX_CHECK(c->valid == NULL);
  const int64_t* values = c->values;
  for (uint64_t i = 0; i < hits->count; i++) LX_CHECK_EQ_INT(values[i], (int64_t)hits->row_keys[i] - 1000);
  luxir_hits_free(hits);
  /* A column that does not exist or is not numeric is invalid. */
  const char* bad[] = {"title"};
  o.columns = bad;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_E_INVALID_ARGUMENT);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_count_term_and_range) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare("{\"match\":{\"tag\":\"odd\"}}");
  LX_REQUIRE(index != NULL && q != NULL);
  uint64_t n = 0;
  LX_CHECK_STATUS(luxir_count(index, q, 0, 0, &n), LUXIR_OK);
  LX_CHECK_EQ_INT(n, 1000);
  LX_CHECK_STATUS(luxir_count(index, q, 0, 100, &n), LUXIR_OK);
  LX_CHECK_EQ_INT(n, 50);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_query_hints_through_c) {
  luxir_query* term = prepare(ROUND_QUERY);
  luxir_query* regex = prepare("{\"regex\":{\"field\":\"title\",\"pattern\":\"r.*d\"}}");
  LX_REQUIRE(term != NULL && regex != NULL);
  LX_CHECK_EQ_INT(luxir_query_splits_by_doc_range(term), 1);
  LX_CHECK_EQ_INT(luxir_query_counts_without_postings(term), 1);
  LX_CHECK_EQ_INT(luxir_query_splits_by_doc_range(regex), 0);
  LX_CHECK_EQ_INT(luxir_query_counts_without_postings(regex), 0);
  luxir_query_free(term);
  luxir_query_free(regex);
}

LX_TEST(test_query_invalid_json) {
  LX_CHECK(prepare("{\"match\":") == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_QUERY);
  LX_CHECK(prepare("{\"no_such_query\":{}}") == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_QUERY);
  LX_CHECK(prepare("{\"match\":{\"no_such_field\":\"x\"}}") == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_QUERY);
  LX_CHECK(luxir_query_prepare("{\"fields\":", ROUND_QUERY, strlen(ROUND_QUERY)) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_QUERY);
}

LX_TEST(test_search_range_edges) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_hits* hits = NULL;
  luxir_search_options o = doc_order(0);
  o.doc_end = 5000; /* clamps */
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_CHECK(hits != NULL && hits->count == 200);
  luxir_hits_free(hits);
  o.doc_begin = 2000; /* past the end: nothing */
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_CHECK(hits != NULL && hits->count == 0);
  luxir_hits_free(hits);
  o.doc_begin = 300;
  o.doc_end = 100;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(hits == NULL);
  uint64_t n = 0;
  LX_CHECK_STATUS(luxir_count(index, q, 300, 100, &n), LUXIR_E_INVALID_ARGUMENT);
  luxir_search_options many = top(1000); /* above the match count */
  LX_CHECK_STATUS(luxir_search(index, q, &many, &hits), LUXIR_OK);
  LX_CHECK(hits != NULL && hits->count == 200);
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_search_schema_mismatch) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  const char* schema = "{\"fields\":{\"rid\":{\"type\":\"int\",\"index\":\"none\",\"column\":true},"
                       "\"extra\":{\"type\":\"text\"}}}";
  const char* json = "{\"match\":{\"extra\":\"round\"}}";
  luxir_query* q = luxir_query_prepare(schema, json, strlen(json));
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = top(5);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_E_INVALID_QUERY);
  LX_CHECK(hits == NULL);
  uint64_t n = 0;
  LX_CHECK_STATUS(luxir_count(index, q, 0, 0, &n), LUXIR_E_INVALID_QUERY);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_search_read_failure_is_io_error) {
  /* Large enough that opening leaves the postings unread. */
  lx_index_fixture big;
  lx_build_fixture(50000, &big);
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(&big, &r);
  luxir_query* q = luxir_query_prepare(big.schema_json, ROUND_QUERY, strlen(ROUND_QUERY));
  LX_REQUIRE(index != NULL && q != NULL);
  LX_CHECK(atomic_load(&r.bytes_read) < big.size / 2);
  r.fail_after_reads = atomic_load(&r.reads); /* every read from here fails */
  luxir_search_options o = top(5);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_E_IO);
  LX_CHECK(hits == NULL);
  LX_CHECK(strstr(luxir_last_error_message(), "read callback returned 1") != NULL);
  r.fail_after_reads = -1;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  LX_CHECK(hits != NULL && hits->count == 5);
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
  lx_fixture_free(&big);
}

typedef struct {
  luxir_index* index;
  luxir_query* query;
  uint64_t expected[5];
  int mismatches;
} concurrent_job;

static void* search_many(void* arg) {
  concurrent_job* job = arg;
  luxir_search_options o = top(5);
  for (int i = 0; i < 50; i++) {
    luxir_hits* hits = NULL;
    if (luxir_search(job->index, job->query, &o, &hits) != LUXIR_OK || hits->count != 5 ||
        memcmp(hits->row_keys, job->expected, sizeof job->expected) != 0)
      job->mismatches++;
    luxir_hits_free(hits);
  }
  return NULL;
}

LX_TEST(test_search_concurrent_threads) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  luxir_search_options o = top(5);
  luxir_hits* serial = NULL;
  LX_REQUIRE(luxir_search(index, q, &o, &serial) == LUXIR_OK && serial->count == 5);
  concurrent_job jobs[4];
  for (int t = 0; t < 4; t++) {
    jobs[t].index = index;
    jobs[t].query = q;
    memcpy(jobs[t].expected, serial->row_keys, sizeof jobs[t].expected);
    jobs[t].mismatches = 0;
  }
  luxir_hits_free(serial);
  int before = lx_thread_count();
  pthread_t threads[4];
  for (int t = 0; t < 4; t++) pthread_create(&threads[t], NULL, search_many, &jobs[t]);
  for (int t = 0; t < 4; t++) pthread_join(threads[t], NULL);
  LX_CHECK_EQ_INT(lx_thread_count_settled(before), before);
  for (int t = 0; t < 4; t++) LX_CHECK_EQ_INT(jobs[t].mismatches, 0);
  luxir_query_free(q);
  luxir_index_close(index);
}

LX_TEST(test_open_foreign_file) {
  enum { N = 4096 };
  uint8_t* bytes = malloc(N);
  uint32_t x = 12345;
  for (size_t i = 0; i < N; i++) {
    x = x * 1103515245u + 12345u;
    bytes[i] = (uint8_t)(x >> 16);
  }
  lx_mem_reader r;
  lx_mem_reader_init(&r, bytes, N);
  LX_CHECK(luxir_index_open(&r.reader) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_FORMAT);
  free(bytes);
}

LX_TEST(test_open_truncated) {
  const lx_index_fixture* f = lx_search_fixture();
  lx_mem_reader r;
  lx_mem_reader_init(&r, f->data, f->size / 2);
  LX_CHECK(luxir_index_open(&r.reader) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_FORMAT);
}

LX_TEST(test_hits_outlive_index) {
  lx_mem_reader r;
  luxir_index* index = open_index(&r);
  luxir_query* q = prepare(ROUND_QUERY);
  LX_REQUIRE(index != NULL && q != NULL);
  const char* columns[] = {"pos"};
  luxir_search_options o = top(5);
  o.columns = columns;
  o.num_columns = 1;
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(index, q, &o, &hits), LUXIR_OK);
  luxir_index_close(index);
  luxir_query_free(q);
  LX_REQUIRE(hits != NULL && hits->count == 5);
  const int64_t* pos = hits->columns[0].values;
  for (uint64_t i = 0; i < hits->count; i++) LX_CHECK_EQ_INT(pos[i], (int64_t)hits->row_keys[i] - 1000);
  luxir_hits_free(hits);
}
