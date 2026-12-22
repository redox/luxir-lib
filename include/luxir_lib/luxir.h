/* luxir_lib/luxir.h: the C ABI of luxir-lib. Every symbol is luxir_*; a C program
 * links the prelinked archive (libluxir_c.a) and needs no C++ runtime of its own.
 *
 * Errors: a function returning int returns LUXIR_OK (0), LUXIR_NO_DATA (1) or a
 * negative LUXIR_E_* code; a function returning a pointer returns NULL on failure.
 * Either way the calling thread's luxir_last_error_code() and
 * luxir_last_error_message() then describe the failure; a successful call clears
 * them. Every luxir_*_free and luxir_*_close accepts NULL. */
#ifndef LUXIR_LIB_LUXIR_H
#define LUXIR_LIB_LUXIR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LUXIR_ABI_VERSION 1

#ifndef ARROW_C_DATA_INTERFACE
#define ARROW_C_DATA_INTERFACE
/* ArrowSchema and ArrowArray exactly as the Arrow C Data Interface defines them. */
#define ARROW_FLAG_DICTIONARY_ORDERED 1
#define ARROW_FLAG_NULLABLE 2
#define ARROW_FLAG_MAP_KEYS_SORTED 4

struct ArrowSchema {
  const char* format;
  const char* name;
  const char* metadata;
  int64_t flags;
  int64_t n_children;
  struct ArrowSchema** children;
  struct ArrowSchema* dictionary;
  void (*release)(struct ArrowSchema*);
  void* private_data;
};

struct ArrowArray {
  int64_t length;
  int64_t null_count;
  int64_t offset;
  int64_t n_buffers;
  int64_t n_children;
  const void** buffers;
  struct ArrowArray** children;
  struct ArrowArray* dictionary;
  void (*release)(struct ArrowArray*);
  void* private_data;
};
#endif /* ARROW_C_DATA_INTERFACE */

enum {
  LUXIR_OK = 0,
  LUXIR_NO_DATA = 1,
  LUXIR_E_INVALID_ARGUMENT = -1,
  LUXIR_E_INVALID_QUERY = -2,
  LUXIR_E_IO = -3,
  LUXIR_E_FORMAT = -4,
  LUXIR_E_OUT_OF_MEMORY = -5,
  LUXIR_E_INTERNAL = -6
};

/* The calling thread's last error: LUXIR_OK and "" after a successful call. */
int luxir_last_error_code(void);
const char* luxir_last_error_message(void);
/* "<upstream version>+<upstream commit>": the engine an index was built with. */
const char* luxir_version(void);

typedef struct luxir_builder luxir_builder;
typedef struct luxir_index luxir_index;
typedef struct luxir_query luxir_query;

/* write returns 0 on success; anything else fails the call with LUXIR_E_IO. */
typedef struct {
  void* ctx;
  int (*write)(void* ctx, const void* buf, size_t len);
} luxir_writer;

/* read fills buf with len bytes at offset and returns 0; it is called from several
 * threads at once and must be thread-safe. */
typedef struct {
  void* ctx;
  uint64_t size;
  int (*read)(void* ctx, void* buf, size_t len, uint64_t offset);
} luxir_reader;

/* ---- building an index from Arrow batches ---- */

typedef struct {
  const char* row_key_column; /* required: UInt64 or Int64, non-null */
  const char* schema_json;    /* optional: {"fields":{"<column>":{<field def>}}} overrides */
  const char* temp_dir;       /* optional: spill directory; NULL = RAM */
  uint32_t memory_budget_mb;  /* 0 = 512; bounds ingestion, not the final merge */
  uint32_t threads;           /* how many threads may run luxir_builder_add at once; 0 = 1 */
} luxir_build_options;

/* schema_json is owned by the builder and valid until luxir_builder_free. */
typedef struct {
  uint64_t num_docs;
  uint64_t bytes;
  const char* schema_json;
} luxir_build_info;

luxir_builder* luxir_builder_new(const struct ArrowSchema* schema, const luxir_build_options* options);
/* Takes ownership of batch (released even on failure). A failed add spends the builder:
 * later adds and finish fail, so no index is written with part of a batch. Up to
 * options->threads threads may add at once, each indexing its own batch; finish runs
 * after every add has returned. */
int luxir_builder_add(luxir_builder* builder, struct ArrowArray* batch);
int luxir_builder_finish(luxir_builder* builder, const luxir_writer* out, luxir_build_info* info);
/* Lends the calling thread to the builder's finish, which runs on another thread: up to
 * options->threads - 1 threads that have added may join, and help flush and merge what
 * the adds left. Returns 0 once that finish has committed, or at once when none will run
 * any more (finished, or an add failed); finish reports the build's result. Join only
 * once every add has returned and finish is called or about to be. */
int luxir_builder_join(luxir_builder* builder);
void luxir_builder_free(luxir_builder* builder);

/* ---- opening an index ---- */

/* Strings are owned by the index and valid until luxir_index_close. */
typedef struct {
  uint64_t num_docs;
  const char* schema_json;
  uint32_t format_version;
  const char* engine_version;
} luxir_index_info;

/* in must outlive the index; its ctx is used from several threads. */
luxir_index* luxir_index_open(const luxir_reader* in);
int luxir_index_info_get(const luxir_index* index, luxir_index_info* info);
void luxir_index_close(luxir_index* index);

/* ---- queries: upstream's JSON query format, parsed once against a schema ---- */

luxir_query* luxir_query_prepare(const char* schema_json, const char* query_json, size_t length);
/* 1, 0, or < 0 on error. */
int luxir_query_splits_by_doc_range(const luxir_query* query);
int luxir_query_counts_without_postings(const luxir_query* query);
/* Whether it walks a term dictionary (prefix, wildcard, regex, fuzzy, a fuzzy or
   case-insensitive match, a string range): every search or count repeats the walk,
   whatever its doc range, so a split of it pays the walk once per range. */
int luxir_query_expands_terms(const luxir_query* query);
void luxir_query_free(luxir_query* query);

/* ---- search and count ---- */

typedef enum { LUXIR_COLLECT_TOP = 0, LUXIR_COLLECT_DOC_ORDER = 1 } luxir_collect;

/* All-zero = top-scored, every match, whole index. */
typedef struct {
  luxir_collect collect;
  uint64_t limit;              /* 0 = every match */
  uint32_t doc_begin, doc_end; /* doc_end 0 = to the end */
  int want_scores;             /* LUXIR_COLLECT_TOP always scores */
  const char* const* columns;
  size_t num_columns;
  uint32_t ef_search; /* kNN; 0 = default */
} luxir_search_options;

typedef enum { LUXIR_INT64 = 0, LUXIR_UINT64 = 1, LUXIR_DOUBLE = 2 } luxir_column_type;

typedef struct {
  const char* name;
  luxir_column_type type;
  void* values;
  uint8_t* valid; /* NULL when every value is present */
} luxir_column;

/* The arrays are mutable: the caller may compact them in place. */
typedef struct {
  uint64_t count;
  uint64_t* row_keys;
  float* scores; /* NULL when not computed */
  size_t num_columns;
  luxir_column* columns;
} luxir_hits;

int luxir_search(const luxir_index* index, const luxir_query* query, const luxir_search_options* options,
                 luxir_hits** out);
int luxir_count(const luxir_index* index, const luxir_query* query, uint32_t doc_begin, uint32_t doc_end,
                uint64_t* out);
void luxir_hits_free(luxir_hits* hits);

#ifdef __cplusplus
}
#endif

#endif /* LUXIR_LIB_LUXIR_H */
