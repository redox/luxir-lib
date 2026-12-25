/* luxir_builder_*: Arrow batches in, one index file out through a luxir_writer. */
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fixtures.h"
#include "harness.h"

/* rid, title, n for rows [start, start + n); every title_null-th title is null (0: none). */
static void make_batch(uint64_t start, size_t n, size_t title_null, struct ArrowSchema* schema,
                       struct ArrowArray* batch) {
  uint64_t* rids = calloc(n, sizeof *rids);
  int64_t* ns = calloc(n, sizeof *ns);
  char** titles = calloc(n, sizeof *titles);
  for (size_t i = 0; i < n; i++) {
    rids[i] = start + i;
    ns[i] = (int64_t)(start + i) * 3;
    titles[i] = NULL;
    if (title_null == 0 || (i % title_null) != 0) {
      titles[i] = malloc(48);
      snprintf(titles[i], 48, "title %llu", (unsigned long long)(start + i));
    }
  }
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, n));
  lx_columns_add(&cols, lx_col_utf8("title", (const char* const*)titles, n));
  lx_columns_add(&cols, lx_col_i64("n", ns, n));
  lx_batch_export(&cols, schema, batch);
  for (size_t i = 0; i < n; i++) free(titles[i]);
  free(titles);
  free(rids);
  free(ns);
}

static luxir_builder* new_builder(const luxir_build_options* options) {
  struct ArrowSchema schema;
  struct ArrowArray batch;
  make_batch(0, 1, 0, &schema, &batch);
  luxir_builder* b = luxir_builder_new(&schema, options);
  schema.release(&schema);
  batch.release(&batch);
  return b;
}

static int add_rows(luxir_builder* b, uint64_t start, size_t n, size_t title_null) {
  struct ArrowSchema schema;
  struct ArrowArray batch;
  make_batch(start, n, title_null, &schema, &batch);
  schema.release(&schema);
  return luxir_builder_add(b, &batch);
}

LX_TEST(test_build_basic) {
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  for (int i = 0; i < 3; i++) LX_CHECK_STATUS(add_rows(b, (uint64_t)i * 1000, 1000, 0), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 3000);
  LX_CHECK_EQ_INT(info.bytes, w.size);
  LX_CHECK(w.size > 32);
  LX_CHECK(info.schema_json != NULL && strstr(info.schema_json, "\"title\"") != NULL);
  /* Single use. */
  LX_CHECK_STATUS(add_rows(b, 5000, 10, 0), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_E_INVALID_ARGUMENT);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

LX_TEST(test_build_no_data) {
  /* Row keys and a title column that is null in every row. */
  uint64_t rids[] = {1, 2, 3};
  const char* titles[] = {NULL, NULL, NULL};
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, 3));
  lx_columns_add(&cols, lx_col_utf8("title", titles, 3));
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = luxir_builder_new(&schema, &options);
  schema.release(&schema);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(luxir_builder_add(b, &batch), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_NO_DATA);
  LX_CHECK_EQ_INT(w.size, 0);
  LX_CHECK_EQ_INT(w.writes, 0);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

/* A batch that fails part way (here its last row, past the first 16384-row chunk) must
 * not leave the rows before it in the index: the builder is spent, and finish says so. */
LX_TEST(test_build_failed_add_spends_the_builder) {
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(add_rows(b, 0, 100, 0), LUXIR_OK);
  size_t n = 16384 + 10;
  uint64_t* rids = calloc(n, sizeof *rids);
  int64_t* ns = calloc(n, sizeof *ns);
  const char** titles = calloc(n, sizeof *titles);
  for (size_t i = 0; i < n; i++) {
    rids[i] = 1000 + i;
    titles[i] = "title";
  }
  rids[n - 1] = UINT64_MAX; /* UInt64 row keys above INT64_MAX are rejected */
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, n));
  lx_columns_add(&cols, lx_col_utf8("title", titles, n));
  lx_columns_add(&cols, lx_col_i64("n", ns, n));
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  schema.release(&schema);
  LX_CHECK_STATUS(luxir_builder_add(b, &batch), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK_STATUS(add_rows(b, 50000, 10, 0), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(strstr(luxir_last_error_message(), "earlier") != NULL);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK_EQ_INT(w.size, 0);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
  free(rids);
  free(ns);
  free(titles);
}

LX_TEST(test_build_unsupported_type) {
  struct ArrowSchema schema;
  struct ArrowArray batch;
  make_batch(0, 1, 0, &schema, &batch);
  free((char*)schema.children[1]->format);
  schema.children[1]->format = strdup("+m");
  luxir_build_options options = {.row_key_column = "rid"};
  LX_CHECK(luxir_builder_new(&schema, &options) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(strstr(luxir_last_error_message(), "title") != NULL);
  schema.release(&schema);
  batch.release(&batch);
}

/* rid and a body of `words` words, so a merge has postings to work through. */
static int add_bodies(luxir_builder* b, uint64_t start, size_t n, int words) {
  uint64_t* rids = calloc(n, sizeof *rids);
  char** bodies = calloc(n, sizeof *bodies);
  uint64_t x = start * 2654435761u + 1;
  for (size_t i = 0; i < n; i++) {
    rids[i] = start + i;
    bodies[i] = malloc((size_t)words * 8 + 1);
    char* p = bodies[i];
    for (int w = 0; w < words; w++) {
      x = x * 6364136223846793005ull + 1442695040888963407ull;
      p += sprintf(p, "w%u ", (unsigned)((x >> 33) % 50000));
    }
  }
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, n));
  lx_columns_add(&cols, lx_col_utf8("body", (const char* const*)bodies, n));
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  for (size_t i = 0; i < n; i++) free(bodies[i]);
  free(bodies);
  free(rids);
  int rc = b ? luxir_builder_add(b, &batch) : LUXIR_OK;
  if (!b) batch.release(&batch);
  schema.release(&schema);
  return rc;
}

/* The budget bounds the data held between flushes; the final merge into one segment
 * needs workspace that grows with the index, and must not fail the build. */
LX_TEST(test_build_final_merge_may_exceed_the_budget) {
  uint64_t rid[1] = {0};
  const char* body[1] = {"x"};
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rid, 1));
  lx_columns_add(&cols, lx_col_utf8("body", body, 1));
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  luxir_build_options options = {.row_key_column = "rid", .memory_budget_mb = 1};
  luxir_builder* b = luxir_builder_new(&schema, &options);
  schema.release(&schema);
  batch.release(&batch);
  LX_REQUIRE(b != NULL);
  for (int i = 0; i < 20; i++) LX_CHECK_STATUS(add_bodies(b, (uint64_t)i * 10000, 10000, 30), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 200000);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

static long long count_in(const lx_mem_writer* w, const char* schema_json, const char* query_json,
                          uint64_t* first_key);

struct add_job {
  luxir_builder* builder;
  uint64_t start;
  int rc;
};

/* Five batches of 10000 rows from start. */
static void* add_five(void* arg) {
  struct add_job* job = arg;
  job->rc = LUXIR_OK;
  for (int i = 0; i < 5 && job->rc == LUXIR_OK; i++) job->rc = add_rows(job->builder, job->start + (uint64_t)i * 10000, 10000, 0);
  return NULL;
}

/* With options->threads, that many threads may add to one builder at once. */
LX_TEST(test_build_concurrent_adds) {
  luxir_build_options options = {.row_key_column = "rid", .threads = 4};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  struct add_job jobs[4];
  pthread_t threads[4];
  for (int t = 0; t < 4; t++) {
    jobs[t] = (struct add_job){b, (uint64_t)t * 100000, 0};
    pthread_create(&threads[t], NULL, add_five, &jobs[t]);
  }
  for (int t = 0; t < 4; t++) pthread_join(threads[t], NULL);
  for (int t = 0; t < 4; t++) LX_CHECK_STATUS(jobs[t].rc, LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 200000);
  uint64_t first = 0;
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"all\":true}", NULL), 200000);
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"match\":{\"title\":\"340123\"}}", &first), 1);
  LX_CHECK_EQ_INT(first, 340123);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

/* Helpers that add their share, wait for every add to return, then lend themselves to
   the finish the main thread runs. */
struct join_job {
  luxir_builder* builder;
  uint64_t start;
  int add_rc, join_rc;
  pthread_mutex_t* mutex;
  pthread_cond_t* cond;
  int* adding;
};

static void* add_then_join(void* arg) {
  struct join_job* job = arg;
  job->add_rc = LUXIR_OK;
  for (int i = 0; i < 5 && job->add_rc == LUXIR_OK; i++)
    job->add_rc = add_rows(job->builder, job->start + (uint64_t)i * 10000, 10000, 0);
  pthread_mutex_lock(job->mutex);
  (*job->adding)--;
  pthread_cond_broadcast(job->cond);
  pthread_mutex_unlock(job->mutex);
  job->join_rc = luxir_builder_join(job->builder);
  return NULL;
}

/* Threads that have added may join the finish: it builds the same index. */
LX_TEST(test_build_join_finish) {
  luxir_build_options options = {.row_key_column = "rid", .threads = 4};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
  int adding = 3;
  struct join_job jobs[3];
  pthread_t threads[3];
  for (int t = 0; t < 3; t++) {
    jobs[t] = (struct join_job){b, (uint64_t)(t + 1) * 100000, -1, -1, &mutex, &cond, &adding};
    pthread_create(&threads[t], NULL, add_then_join, &jobs[t]);
  }
  for (int i = 0; i < 5; i++) LX_CHECK_STATUS(add_rows(b, (uint64_t)i * 10000, 10000, 0), LUXIR_OK);
  pthread_mutex_lock(&mutex);
  while (adding > 0) pthread_cond_wait(&cond, &mutex);
  pthread_mutex_unlock(&mutex);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  for (int t = 0; t < 3; t++) pthread_join(threads[t], NULL);
  for (int t = 0; t < 3; t++) {
    LX_CHECK_STATUS(jobs[t].add_rc, LUXIR_OK);
    LX_CHECK_STATUS(jobs[t].join_rc, LUXIR_OK);
  }
  LX_CHECK_EQ_INT(info.num_docs, 200000);
  uint64_t first = 0;
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"all\":true}", NULL), 200000);
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"match\":{\"title\":\"340123\"}}", &first), 1);
  LX_CHECK_EQ_INT(first, 340123);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

/* A join returns at once when no finish will run on the builder any more. */
LX_TEST(test_build_join_after_the_end) {
  LX_CHECK(luxir_builder_join(NULL) < 0);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
  luxir_build_options options = {.row_key_column = "rid", .threads = 2};
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};

  luxir_builder* done = new_builder(&options); /* finished */
  LX_REQUIRE(done != NULL);
  LX_CHECK_STATUS(add_rows(done, 0, 100, 0), LUXIR_OK);
  LX_CHECK_STATUS(luxir_builder_finish(done, &w.writer, &info), LUXIR_OK);
  LX_CHECK_STATUS(luxir_builder_join(done), LUXIR_OK);
  luxir_builder_free(done);

  luxir_builder* failed = new_builder(&options); /* an add failed: finish never runs */
  LX_REQUIRE(failed != NULL);
  uint64_t rid = UINT64_MAX; /* rejected row key */
  const char* title = "title";
  int64_t n = 0;
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", &rid, 1));
  lx_columns_add(&cols, lx_col_utf8("title", &title, 1));
  lx_columns_add(&cols, lx_col_i64("n", &n, 1));
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  schema.release(&schema);
  LX_CHECK_STATUS(luxir_builder_add(failed, &batch), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK_STATUS(luxir_builder_join(failed), LUXIR_OK);
  luxir_builder_free(failed);
  lx_mem_writer_free(&w);
}

LX_TEST(test_build_small_budget_still_one_file) {
  luxir_build_options options = {.row_key_column = "rid", .memory_budget_mb = 1};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  for (int i = 0; i < 5; i++) LX_CHECK_STATUS(add_rows(b, (uint64_t)i * 10000, 10000, 0), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 50000);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

static int dir_entries(const char* path) {
  DIR* d = opendir(path);
  if (d == NULL) return -1;
  int n = 0;
  struct dirent* e;
  while ((e = readdir(d)) != NULL)
    if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) n++;
  closedir(d);
  return n;
}

LX_TEST(test_build_temp_dir) {
  char dir[] = "/tmp/luxir-capi-XXXXXX";
  LX_REQUIRE(mkdtemp(dir) != NULL);
  luxir_build_options options = {.row_key_column = "rid", .temp_dir = dir};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(add_rows(b, 0, 2000, 0), LUXIR_OK);
  LX_CHECK(dir_entries(dir) > 0); /* spilled under it */
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 2000);
  luxir_builder_free(b);
  LX_CHECK_EQ_INT(dir_entries(dir), 0);
  rmdir(dir);
  lx_mem_writer_free(&w);
}

LX_TEST(test_build_write_failure) {
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(add_rows(b, 0, 500, 0), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  w.fail_at_byte = 100;
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_E_IO);
  LX_CHECK(strstr(luxir_last_error_message(), "write callback returned") != NULL);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

/* Matches of query_json in the index w holds; < 0 on error. With first_key, the first
 * match in doc order. */
static long long count_in(const lx_mem_writer* w, const char* schema_json, const char* query_json,
                          uint64_t* first_key) {
  lx_mem_reader r;
  lx_mem_reader_init(&r, w->data, w->size);
  luxir_index* index = luxir_index_open(&r.reader);
  luxir_query* q = index != NULL ? luxir_query_prepare(schema_json, query_json, strlen(query_json)) : NULL;
  long long result = -1;
  luxir_search_options options = {.collect = LUXIR_COLLECT_DOC_ORDER};
  luxir_hits* hits = NULL;
  if (q != NULL && luxir_search(index, q, &options, &hits) == LUXIR_OK) {
    result = (long long)hits->count;
    if (first_key != NULL && hits->count > 0) *first_key = hits->row_keys[0];
    luxir_hits_free(hits);
  }
  luxir_query_free(q);
  luxir_index_close(index);
  return result;
}

/* Builds batch (taking it) and checks what the four rows rid 3..6 below hold:
 *   rid 3 "naive cafe \xC3\xA9" n 30 | rid 4 "" (n null) | rid 5 NULL n 50 | rid 6 "fourth" n 60
 * with "skip" titles on every row outside them. */
static void check_four_rows(struct ArrowSchema* schema, struct ArrowArray* batch) {
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = luxir_builder_new(schema, &options);
  schema->release(schema);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(luxir_builder_add(b, batch), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 4);
  uint64_t key = 0;
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"all\":true}", NULL), 4);
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"match\":{\"title\":\"skip\"}}", NULL), 0);
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"match\":{\"title\":\"fourth\"}}", &key), 1);
  LX_CHECK_EQ_INT(key, 6);
  key = 0;
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"match\":{\"title\":\"\xC3\xA9\"}}", &key), 1);
  LX_CHECK_EQ_INT(key, 3);
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"exists\":{\"field\":\"n\"}}", NULL), 3);
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"exists\":{\"field\":\"title\"}}", NULL), 3); /* "" is a value */
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

LX_TEST(test_build_sliced_and_null_input) {
  /* The batch itself is sliced: struct offset 2, length 4. */
  const char* titles[] = {"skip", "skip", "naive cafe \xC3\xA9", "", NULL, "fourth", "skip"};
  uint64_t rids[] = {1, 2, 3, 4, 5, 6, 7};
  int64_t ns[] = {10, 20, 30, 40, 50, 60, 70};
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, 7));
  lx_columns_add(&cols, lx_col_utf8("title", titles, 7));
  lx_col* n = lx_col_i64("n", ns, 7);
  lx_col_set_null(n, 3);
  lx_columns_add(&cols, n);
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  lx_batch_slice(&batch, 2, 4); /* rows 2..5 */
  check_four_rows(&schema, &batch);
}

LX_TEST(test_build_row_key_override_is_searchable) {
  luxir_build_options options = {.row_key_column = "rid", .schema_json = "{\"fields\":{\"rid\":{\"index\":\"range\"}}}"};
  luxir_builder* b = new_builder(&options);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(add_rows(b, 0, 100, 0), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  uint64_t key = 0;
  LX_CHECK_EQ_INT(count_in(&w, info.schema_json, "{\"range\":{\"field\":\"rid\",\"gte\":90}}", &key), 10);
  LX_CHECK_EQ_INT(key >= 90, 1);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

LX_TEST(test_build_sliced_child_input) {
  /* Only the title child is sliced: it holds one extra leading row, skipped by its offset. */
  const char* titles[] = {"skip", "naive cafe \xC3\xA9", "", NULL, "fourth"};
  uint64_t rids[] = {3, 4, 5, 6};
  int64_t ns[] = {30, 40, 50, 60};
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, 4));
  lx_columns_add(&cols, lx_col_utf8("title", titles, 5));
  lx_col* n = lx_col_i64("n", ns, 4);
  lx_col_set_null(n, 1);
  lx_columns_add(&cols, n);
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  batch.children[1]->offset = 1;
  batch.children[1]->length = 4;
  check_four_rows(&schema, &batch);
}

static void build_once(void) {
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = new_builder(&options);
  if (b == NULL) return;
  add_rows(b, 0, 1000, 0);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  luxir_builder_finish(b, &w.writer, &info);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
}

LX_TEST(test_build_no_new_threads) {
  build_once();
  int after_first = lx_thread_count();
  build_once();
  LX_CHECK_EQ_INT(lx_thread_count(), after_first);
}
