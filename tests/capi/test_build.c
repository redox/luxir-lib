/* luxir_builder_*: Arrow batches in, one index file out through a luxir_writer. */
#include <dirent.h>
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

LX_TEST(test_build_sliced_and_null_input) {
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
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = luxir_builder_new(&schema, &options);
  schema.release(&schema);
  LX_REQUIRE(b != NULL);
  LX_CHECK_STATUS(luxir_builder_add(b, &batch), LUXIR_OK);
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  LX_CHECK_STATUS(luxir_builder_finish(b, &w.writer, &info), LUXIR_OK);
  LX_CHECK_EQ_INT(info.num_docs, 4);
  luxir_builder_free(b);
  lx_mem_writer_free(&w);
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
