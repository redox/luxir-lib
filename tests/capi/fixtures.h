/* Test fixtures of the C ABI suite: Arrow batches built from plain C arrays, an
 * in-memory luxir_writer and luxir_reader, and the process's thread count.
 *
 *   lx_columns cols = {0};
 *   lx_columns_add(&cols, lx_col_u64("id", ids, 3));
 *   lx_columns_add(&cols, lx_col_utf8("body", bodies, 3));   (NULL entries are nulls)
 *   struct ArrowSchema schema; struct ArrowArray batch;
 *   lx_batch_export(&cols, &schema, &batch);                 (cols is emptied)
 *
 * Both exported structs own their memory and free it in their release callback. */
#ifndef LUXIR_LIB_TESTS_CAPI_FIXTURES_H
#define LUXIR_LIB_TESTS_CAPI_FIXTURES_H

#include <luxir_lib/luxir.h>
#include <stdatomic.h>
#include <stdbool.h>

typedef struct lx_col lx_col;

lx_col* lx_col_utf8(const char* name, const char* const* values, size_t n);
lx_col* lx_col_i64(const char* name, const int64_t* values, size_t n);
lx_col* lx_col_u64(const char* name, const uint64_t* values, size_t n);
lx_col* lx_col_f64(const char* name, const double* values, size_t n);
lx_col* lx_col_bool(const char* name, const bool* values, size_t n);
/* Arrow timestamp[us] without a time zone. */
lx_col* lx_col_ts_us(const char* name, const int64_t* values, size_t n);
/* FixedSizeList<float32>[dims]: n rows of dims floats. */
lx_col* lx_col_vec_f32(const char* name, const float* values, size_t dims, size_t n);
/* Marks row `row` of a column null (any type). */
void lx_col_set_null(lx_col* col, size_t row);

enum { LX_MAX_COLUMNS = 64 };
typedef struct {
  lx_col* cols[LX_MAX_COLUMNS];
  size_t n;
} lx_columns;

void lx_columns_add(lx_columns* cols, lx_col* col);
/* A struct batch with one child per column, and its schema. Moves the columns. */
void lx_batch_export(lx_columns* cols, struct ArrowSchema* schema, struct ArrowArray* batch);
/* Exports only the schema of cols (columns stay). */
void lx_schema_export(const lx_columns* cols, struct ArrowSchema* schema);
/* Frees columns that were never exported. */
void lx_columns_free(lx_columns* cols);
/* Restricts batch to rows [offset, offset + length) through the parent's offset. */
void lx_batch_slice(struct ArrowArray* batch, int64_t offset, int64_t length);

/* A growable buffer behind a luxir_writer. fail_at_byte >= 0: the write that would
 * pass that many bytes fails. */
typedef struct {
  luxir_writer writer;
  uint8_t* data;
  size_t size, capacity;
  long long fail_at_byte;
  int writes;
} lx_mem_writer;
void lx_mem_writer_init(lx_mem_writer* w);
void lx_mem_writer_free(lx_mem_writer* w);

/* A thread-safe luxir_reader over a buffer. fail_after_reads >= 0: reads past that
 * many fail. */
typedef struct {
  luxir_reader reader;
  const uint8_t* data;
  size_t size;
  long long fail_after_reads;
  atomic_llong reads;
  atomic_ullong bytes_read;
} lx_mem_reader;
void lx_mem_reader_init(lx_mem_reader* r, const void* data, size_t size);

/* Threads of this process. */
int lx_thread_count(void);

#endif
