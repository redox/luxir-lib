/* Test fixtures of the C ABI suite (fixtures.h). */
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__APPLE__)
#include <mach/mach.h>
#else
#include <dirent.h>
#endif

static void* xcalloc(size_t n, size_t size) {
  void* p = calloc(n == 0 ? 1 : n, size == 0 ? 1 : size);
  if (p == NULL) {
    fprintf(stderr, "fixtures: out of memory\n");
    abort();
  }
  return p;
}

static char* xstrdup(const char* s) {
  char* p = xcalloc(strlen(s) + 1, 1);
  memcpy(p, s, strlen(s) + 1);
  return p;
}

/* One column: its Arrow format, buffers and (for vectors) one child. */
struct lx_col {
  char* name;
  char format[32];
  int64_t length;
  int64_t null_count;
  int n_buffers;
  void* buffers[3]; /* [0] validity (NULL = all valid) */
  lx_col* child;
};

static lx_col* col_new(const char* name, const char* format, size_t n, int n_buffers) {
  lx_col* c = xcalloc(1, sizeof *c);
  c->name = xstrdup(name);
  snprintf(c->format, sizeof c->format, "%s", format);
  c->length = (int64_t)n;
  c->n_buffers = n_buffers;
  return c;
}

static void col_free(lx_col* c) {
  if (c == NULL) return;
  for (int i = 0; i < 3; i++) free(c->buffers[i]);
  col_free(c->child);
  free(c->name);
  free(c);
}

void lx_col_set_null(lx_col* c, size_t row) {
  if (c->buffers[0] == NULL) {
    c->buffers[0] = xcalloc(((size_t)c->length + 7) / 8, 1);
    memset(c->buffers[0], 0xff, ((size_t)c->length + 7) / 8);
  }
  uint8_t* bits = c->buffers[0];
  if (bits[row / 8] & (1u << (row % 8))) {
    bits[row / 8] &= (uint8_t)~(1u << (row % 8));
    c->null_count++;
  }
}

static lx_col* fixed(const char* name, const char* format, const void* values, size_t width, size_t n) {
  lx_col* c = col_new(name, format, n, 2);
  c->buffers[1] = xcalloc(n, width);
  if (n > 0) memcpy(c->buffers[1], values, n * width);
  return c;
}

lx_col* lx_col_i64(const char* name, const int64_t* v, size_t n) { return fixed(name, "l", v, 8, n); }
lx_col* lx_col_u64(const char* name, const uint64_t* v, size_t n) { return fixed(name, "L", v, 8, n); }
lx_col* lx_col_f64(const char* name, const double* v, size_t n) { return fixed(name, "g", v, 8, n); }
lx_col* lx_col_ts_us(const char* name, const int64_t* v, size_t n) { return fixed(name, "tsu:", v, 8, n); }

lx_col* lx_col_bool(const char* name, const bool* v, size_t n) {
  lx_col* c = col_new(name, "b", n, 2);
  uint8_t* bits = xcalloc((n + 7) / 8, 1);
  for (size_t i = 0; i < n; i++)
    if (v[i]) bits[i / 8] |= (uint8_t)(1u << (i % 8));
  c->buffers[1] = bits;
  return c;
}

lx_col* lx_col_utf8(const char* name, const char* const* v, size_t n) {
  lx_col* c = col_new(name, "u", n, 3);
  int32_t* offsets = xcalloc(n + 1, sizeof(int32_t));
  size_t total = 0;
  for (size_t i = 0; i < n; i++) total += v[i] != NULL ? strlen(v[i]) : 0;
  char* data = xcalloc(total, 1);
  size_t at = 0;
  for (size_t i = 0; i < n; i++) {
    offsets[i] = (int32_t)at;
    if (v[i] != NULL) {
      memcpy(data + at, v[i], strlen(v[i]));
      at += strlen(v[i]);
    }
  }
  offsets[n] = (int32_t)at;
  c->buffers[1] = offsets;
  c->buffers[2] = data;
  for (size_t i = 0; i < n; i++)
    if (v[i] == NULL) lx_col_set_null(c, i);
  return c;
}

lx_col* lx_col_vec_f32(const char* name, const float* v, size_t dims, size_t n) {
  char format[32];
  snprintf(format, sizeof format, "+w:%zu", dims);
  lx_col* c = col_new(name, format, n, 1);
  c->child = fixed("item", "f", v, sizeof(float), dims * n);
  return c;
}

void lx_columns_add(lx_columns* cols, lx_col* col) {
  if (cols->n == LX_MAX_COLUMNS) {
    fprintf(stderr, "fixtures: more than %d columns\n", LX_MAX_COLUMNS);
    abort();
  }
  cols->cols[cols->n++] = col;
}

void lx_columns_free(lx_columns* cols) {
  for (size_t i = 0; i < cols->n; i++) col_free(cols->cols[i]);
  cols->n = 0;
}

/* ---- schema export ---- */

static void release_schema(struct ArrowSchema* s) {
  for (int64_t i = 0; i < s->n_children; i++) {
    struct ArrowSchema* child = s->children[i];
    if (child->release != NULL) child->release(child);
    free(child);
  }
  free(s->children);
  free((char*)s->format);
  free((char*)s->name);
  s->release = NULL;
}

static void export_schema(const char* name, const char* format, struct ArrowSchema* s, int64_t n_children) {
  memset(s, 0, sizeof *s);
  s->format = xstrdup(format);
  s->name = xstrdup(name);
  s->flags = ARROW_FLAG_NULLABLE;
  s->n_children = n_children;
  s->children = n_children > 0 ? xcalloc((size_t)n_children, sizeof(struct ArrowSchema*)) : NULL;
  s->release = release_schema;
}

static void export_col_schema(const lx_col* c, struct ArrowSchema* s) {
  export_schema(c->name, c->format, s, c->child != NULL ? 1 : 0);
  if (c->child != NULL) {
    s->children[0] = xcalloc(1, sizeof(struct ArrowSchema));
    export_col_schema(c->child, s->children[0]);
  }
}

void lx_schema_export(const lx_columns* cols, struct ArrowSchema* schema) {
  export_schema("", "+s", schema, (int64_t)cols->n);
  schema->flags = 0;
  for (size_t i = 0; i < cols->n; i++) {
    schema->children[i] = xcalloc(1, sizeof(struct ArrowSchema));
    export_col_schema(cols->cols[i], schema->children[i]);
  }
}

/* ---- array export: private_data is the lx_col (NULL for the struct parent) ---- */

static void release_array(struct ArrowArray* a) {
  for (int64_t i = 0; i < a->n_children; i++) {
    struct ArrowArray* child = a->children[i];
    if (child->release != NULL) child->release(child);
    free(child);
  }
  free(a->children);
  free((void*)a->buffers);
  lx_col* c = a->private_data;
  if (c != NULL) {
    c->child = NULL; /* exported as its own child array */
    col_free(c);
  }
  a->release = NULL;
}

static void export_col_array(lx_col* c, struct ArrowArray* a) {
  memset(a, 0, sizeof *a);
  a->length = c->length;
  a->null_count = c->null_count;
  a->n_buffers = c->n_buffers;
  a->buffers = xcalloc((size_t)c->n_buffers, sizeof(void*));
  for (int i = 0; i < c->n_buffers; i++) a->buffers[i] = c->buffers[i];
  if (c->child != NULL) {
    a->n_children = 1;
    a->children = xcalloc(1, sizeof(struct ArrowArray*));
    a->children[0] = xcalloc(1, sizeof(struct ArrowArray));
    export_col_array(c->child, a->children[0]);
  }
  a->release = release_array;
  a->private_data = c;
}

void lx_batch_export(lx_columns* cols, struct ArrowSchema* schema, struct ArrowArray* batch) {
  lx_schema_export(cols, schema);
  memset(batch, 0, sizeof *batch);
  batch->length = cols->n > 0 ? cols->cols[0]->length : 0;
  batch->n_buffers = 1; /* no validity: every row is present */
  batch->buffers = xcalloc(1, sizeof(void*));
  batch->n_children = (int64_t)cols->n;
  batch->children = xcalloc(cols->n, sizeof(struct ArrowArray*));
  for (size_t i = 0; i < cols->n; i++) {
    batch->children[i] = xcalloc(1, sizeof(struct ArrowArray));
    export_col_array(cols->cols[i], batch->children[i]);
  }
  batch->release = release_array;
  cols->n = 0;
}

void lx_batch_slice(struct ArrowArray* batch, int64_t offset, int64_t length) {
  batch->offset += offset;
  batch->length = length;
}

/* ---- memory writer and reader ---- */

static int mem_write(void* ctx, const void* buf, size_t len) {
  lx_mem_writer* w = ctx;
  w->writes++;
  if (w->fail_at_byte >= 0 && (long long)(w->size + len) > w->fail_at_byte) return 1;
  if (w->size + len > w->capacity) {
    size_t cap = w->capacity == 0 ? 4096 : w->capacity;
    while (cap < w->size + len) cap *= 2;
    uint8_t* grown = realloc(w->data, cap);
    if (grown == NULL) return 1;
    w->data = grown;
    w->capacity = cap;
  }
  memcpy(w->data + w->size, buf, len);
  w->size += len;
  return 0;
}

void lx_mem_writer_init(lx_mem_writer* w) {
  memset(w, 0, sizeof *w);
  w->fail_at_byte = -1;
  w->writer.ctx = w;
  w->writer.write = mem_write;
}

void lx_mem_writer_free(lx_mem_writer* w) {
  free(w->data);
  w->data = NULL;
  w->size = w->capacity = 0;
}

static int mem_read(void* ctx, void* buf, size_t len, uint64_t offset) {
  lx_mem_reader* r = ctx;
  long long n = atomic_fetch_add(&r->reads, 1) + 1;
  if (r->fail_after_reads >= 0 && n > r->fail_after_reads) return 1;
  if (offset > r->size || len > r->size - offset) return 1;
  memcpy(buf, r->data + offset, len);
  atomic_fetch_add(&r->bytes_read, (unsigned long long)len);
  return 0;
}

void lx_mem_reader_init(lx_mem_reader* r, const void* data, size_t size) {
  memset(r, 0, sizeof *r);
  r->data = data;
  r->size = size;
  r->fail_after_reads = -1;
  atomic_init(&r->reads, 0);
  atomic_init(&r->bytes_read, 0);
  r->reader.ctx = r;
  r->reader.size = size;
  r->reader.read = mem_read;
}

int lx_thread_count(void) {
#if defined(__APPLE__)
  thread_act_array_t threads;
  mach_msg_type_number_t count = 0;
  if (task_threads(mach_task_self(), &threads, &count) != KERN_SUCCESS) return -1;
  for (mach_msg_type_number_t i = 0; i < count; i++) mach_port_deallocate(mach_task_self(), threads[i]);
  vm_deallocate(mach_task_self(), (vm_address_t)threads, count * sizeof(thread_act_t));
  return (int)count;
#else
  DIR* dir = opendir("/proc/self/task");
  if (dir == NULL) return -1;
  int count = 0;
  struct dirent* e;
  while ((e = readdir(dir)) != NULL) {
    if (e->d_name[0] == '.') continue;
    /* jemalloc's background threads: the test binaries link jemalloc, the shipped
     * archive does not, and jemalloc starts them as more threads allocate. */
    char path[320], name[32] = {0};
    snprintf(path, sizeof path, "/proc/self/task/%s/comm", e->d_name);
    FILE* f = fopen(path, "r");
    if (f != NULL) {
      if (fgets(name, sizeof name, f) == NULL) name[0] = 0;
      fclose(f);
    }
    if (strncmp(name, "jemalloc_bg_thd", 15) != 0) count++;
  }
  closedir(dir);
  return count;
#endif
}

static lx_index_fixture search_fixture;

void lx_build_fixture(size_t N, lx_index_fixture* out) {
  uint64_t* rids = calloc(N, sizeof *rids);
  uint64_t* pos = calloc(N, sizeof *pos);
  char (*text)[32] = calloc(N, sizeof *text);
  const char** titles = calloc(N, sizeof *titles);
  const char** tags = calloc(N, sizeof *tags);
  for (size_t i = 0; i < N; i++) {
    rids[i] = 1000 + i;
    pos[i] = i;
    snprintf(text[i], sizeof text[i], "%s %zu", i % 10 == 0 ? "round" : "plain", i);
    titles[i] = text[i];
    tags[i] = i % 2 ? "odd" : "even";
  }
  lx_columns cols = {0};
  lx_columns_add(&cols, lx_col_u64("rid", rids, N));
  lx_columns_add(&cols, lx_col_utf8("title", titles, N));
  lx_columns_add(&cols, lx_col_utf8("tag", tags, N));
  lx_columns_add(&cols, lx_col_u64("pos", pos, N));
  struct ArrowSchema schema;
  struct ArrowArray batch;
  lx_batch_export(&cols, &schema, &batch);
  luxir_build_options options = {.row_key_column = "rid"};
  luxir_builder* b = luxir_builder_new(&schema, &options);
  schema.release(&schema);
  if (b == NULL) {
    fprintf(stderr, "lx_build_fixture: %s\n", luxir_last_error_message());
    abort();
  }
  lx_mem_writer w;
  lx_mem_writer_init(&w);
  luxir_build_info info = {0};
  if (luxir_builder_add(b, &batch) != LUXIR_OK || luxir_builder_finish(b, &w.writer, &info) != LUXIR_OK) {
    fprintf(stderr, "lx_build_fixture: %s\n", luxir_last_error_message());
    abort();
  }
  out->schema_json = strdup(info.schema_json);
  luxir_builder_free(b);
  out->data = w.data; /* owned by out */
  out->size = w.size;
  free(rids);
  free(pos);
  free(text);
  free(titles);
  free(tags);
}

void lx_fixture_free(lx_index_fixture* f) {
  free(f->data);
  free(f->schema_json);
  memset(f, 0, sizeof *f);
}

const lx_index_fixture* lx_search_fixture(void) {
  if (search_fixture.data == NULL) lx_build_fixture(2000, &search_fixture);
  return &search_fixture;
}

luxir_index* lx_open_fixture(const lx_index_fixture* f, lx_mem_reader* r) {
  lx_mem_reader_init(r, f->data, f->size);
  return luxir_index_open(&r->reader);
}

int lx_thread_count_settled(int expected) {
  /* An exiting thread can linger in /proc briefly after pthread_join returns, and a
   * new jemalloc thread carries its parent's name until it renames itself. */
  int n = lx_thread_count();
  for (int i = 0; i < 100 && n > expected; i++) {
    struct timespec pause = {0, 10 * 1000 * 1000};
    nanosleep(&pause, NULL);
    n = lx_thread_count();
  }
  return n;
}

int lx_stdout_probe(void) {
  lx_index_fixture f;
  lx_build_fixture(100, &f);
  lx_mem_reader r;
  luxir_index* index = lx_open_fixture(&f, &r);
  const char* json = "{\"match\":{\"title\":\"round\"}}";
  luxir_query* q = luxir_query_prepare(f.schema_json, json, strlen(json));
  luxir_search_options o = {0};
  luxir_hits* hits = NULL;
  int rc = index != NULL && q != NULL ? luxir_search(index, q, &o, &hits) : -1;
  luxir_hits_free(hits);
  luxir_query_free(q);
  luxir_index_close(index);
  lx_fixture_free(&f);
  return rc == LUXIR_OK ? 0 : 1;
}
