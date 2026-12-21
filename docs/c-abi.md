# The C ABI: libluxir_c.a

`include/luxir_lib/luxir.h` builds one immutable index file from Arrow batches, opens it
through a read callback, and searches or counts it with upstream's JSON query format, on
the caller's thread. `libluxir_c.a` carries the engine, its dependencies and its GCC 16
C++ runtime with every symbol but the header's 17 functions local, so C, C++ (clang or
GCC, libc++ or libstdc++) and Rust hosts link it without meeting the engine's C++.

## Getting a release

Each `v<version>` tag publishes, per platform, `luxir-lib-c-<version>-<platform>.tar.gz`
and its `.sha256` ([release.yml](../.github/workflows/release.yml)):

| Platform | Floor |
|---|---|
| `linux-x64` | glibc 2.35 (built on Ubuntu 22.04) |
| `macos-arm64` | macOS 15 (Apple M1 baseline) |

```bash
curl -fLO https://github.com/redox/luxir-lib/releases/download/v0.2.0/luxir-lib-c-0.2.0-linux-x64.tar.gz
curl -fLO https://github.com/redox/luxir-lib/releases/download/v0.2.0/luxir-lib-c-0.2.0-linux-x64.tar.gz.sha256
sha256sum -c luxir-lib-c-0.2.0-linux-x64.tar.gz.sha256
tar -xzf luxir-lib-c-0.2.0-linux-x64.tar.gz
```

(`shasum -a 256 -c` on macOS.) The tarball holds `include/luxir_lib/luxir.h`,
`lib/libluxir_c.a`, a CMake package and `share/luxir_lib/{LICENSE,NOTICE}`:

```cmake
find_package(luxir_c REQUIRED)  # CMAKE_PREFIX_PATH=<extracted directory>
target_link_libraries(app PRIVATE luxir_lib::c)
```

`luxir_lib::c` adds the system libraries the archive needs (`m`, `pthread`, `dl` on
Linux; the Accelerate, CoreFoundation, Security and SystemConfiguration frameworks and
`iconv` on macOS). The archive is position-independent: it links into PIE
executables and into shared libraries that a host `dlopen()`s.

`tools/lx dist` builds the same tarball locally (`build/<preset>/`), after
`tools/lx test capi-consumer` has passed on it; on a Mac, `tools/lx dist macos-dist`
needs `tools/lx setup` first.

## One engine version per index file

An index file opens only with the engine that built it: `luxir_version()` is
`<luxir-lib version>+<upstream commit>`, the file records it, and any other version fails
`luxir_index_open` with `LUXIR_E_FORMAT`. Upstream promises no on-disk compatibility, so
nothing weaker is safe. After upgrading, rebuild every index; `luxir_index_info` gives the
file's `engine_version` and `format_version` to decide which ones.

## Building

`luxir_builder_new` derives the index schema from the Arrow schema: text columns
(`u`, `U`) are full-text fields, integers, floats, booleans, dates and timestamps are
column-stored, and `FixedSizeList<Float32>` columns are vectors with an IVF index. The
row key column (`row_key_column`, `UInt64` or `Int64`, non-null) is what searches return.
`schema_json` overrides a column's field definition in upstream's format
(`{"fields":{"<column>":{...}}}`). Column names follow upstream's field rules: `id` and
`_version_` are reserved, so rename such a column in the Arrow schema.

`luxir_builder_add` takes ownership of each batch, including on failure. Batches may be
sliced and carry nulls (a null is a missing value; a null row key is an error).
`luxir_builder_finish` writes the whole file through `luxir_writer.write` and returns
the derived schema, which queries are prepared against.

## Searching

`luxir_query_prepare` parses a query once (upstream's JSON: `match`, `phrase`,
`boolean`, `range`, `knn`, ...). `luxir_search` runs it with `luxir_search_options`:

- `LUXIR_COLLECT_TOP`: the `limit` best (score, then row order), or every match with
  `limit` 0;
- `LUXIR_COLLECT_DOC_ORDER`: matches in row order, the first `limit`, scored with
  `want_scores`;
- `doc_begin`/`doc_end`: one range of rows, to split one index across workers;
  `luxir_query_splits_by_doc_range` says whether a query gives the same results that
  way;
- `columns`: column values to return beside the row keys (`LUXIR_INT64` for integers,
  dates and booleans, `LUXIR_DOUBLE` for floats);
- `ef_search`: kNN search width (IVF lists probed; 0 = the engine's choice). kNN needs
  `LUXIR_COLLECT_TOP`, a `limit` and the whole index.

`luxir_count` counts matches; `luxir_query_counts_without_postings` says when that
reads no postings. The `luxir_hits` arrays belong to the caller until
`luxir_hits_free` and may be compacted in place.

## Threads and memory

- Every call runs on the calling thread and starts no thread, with one exception: the
  first build starts one idle engine thread that the process keeps.
- A `luxir_index` and a `luxir_query` may be used from several threads at once, so
  `luxir_reader.read` is called concurrently and must be thread-safe. A builder is used
  by one thread at a time.
- The last error is per thread: `luxir_last_error_code()` and
  `luxir_last_error_message()` describe the calling thread's last failed call.
- On macOS, Accelerate (vector math) runs its own threads; `VECLIB_MAXIMUM_THREADS=1`
  keeps them off.
- The build holds at most about `memory_budget_mb` (default 512) of index data before
  flushing, to `temp_dir` when one is given. A search allocates per call and frees
  before returning, except the hits.
- The archive defines no allocator (`malloc`, `operator new`, ...) and links no
  jemalloc: it uses the host's.
- The engine logs warnings and errors to stderr, never to stdout.

## Example

Builds one Arrow batch into a file in memory, opens it and searches it:

```c
#include <luxir_lib/luxir.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The index file, in memory: the writer appends, the reader copies byte ranges. */
typedef struct {
  unsigned char* data;
  size_t size, cap;
} buffer;

static int buffer_write(void* ctx, const void* buf, size_t len) {
  buffer* b = ctx;
  if (b->size + len > b->cap) {
    size_t cap = b->cap != 0 ? b->cap : 65536;
    while (cap < b->size + len) cap *= 2;
    unsigned char* p = realloc(b->data, cap);
    if (p == NULL) return 1;
    b->data = p;
    b->cap = cap;
  }
  memcpy(b->data + b->size, buf, len);
  b->size += len;
  return 0;
}

/* Called from any thread that searches: it must be thread-safe (this one only reads). */
static int buffer_read(void* ctx, void* buf, size_t len, uint64_t offset) {
  const buffer* b = ctx;
  if (offset > b->size || len > b->size - offset) return 1;
  memcpy(buf, b->data + offset, len);
  return 0;
}

static void check(int ok, const char* what) {
  if (!ok) {
    fprintf(stderr, "%s: %s\n", what, luxir_last_error_message());
    exit(1);
  }
}

/* The arrays below live on the stack, so releasing them frees nothing. */
static void release_array(struct ArrowArray* a) { a->release = NULL; }
static void release_schema(struct ArrowSchema* s) { s->release = NULL; }

int main(void) {
  /* One Arrow batch: row (UInt64, the row key) and title (Utf8). */
  uint64_t ids[3] = {1, 2, 3};
  int32_t offsets[4] = {0, 11, 23, 37};
  const char* text = "red bicycleblue bicyclered skateboard";
  const void* id_buffers[2] = {NULL, ids};
  const void* title_buffers[3] = {NULL, offsets, text};
  const void* batch_buffers[1] = {NULL};
  struct ArrowArray id_array = {3, 0, 0, 2, 0, id_buffers, NULL, NULL, release_array, NULL};
  struct ArrowArray title_array = {3, 0, 0, 3, 0, title_buffers, NULL, NULL, release_array, NULL};
  struct ArrowArray* columns[2] = {&id_array, &title_array};
  struct ArrowArray batch = {3, 0, 0, 1, 2, batch_buffers, columns, NULL, release_array, NULL};
  struct ArrowSchema id_field = {"L", "row", NULL, 0, 0, NULL, NULL, release_schema, NULL};
  struct ArrowSchema title_field = {"u", "title", NULL, 0, 0, NULL, NULL, release_schema, NULL};
  struct ArrowSchema* fields[2] = {&id_field, &title_field};
  struct ArrowSchema schema = {"+s", "", NULL, 0, 2, fields, NULL, release_schema, NULL};

  /* Build: one file, written through the callback. */
  luxir_build_options options = {0};
  options.row_key_column = "row";
  luxir_builder* builder = luxir_builder_new(&schema, &options);
  check(builder != NULL, "luxir_builder_new");
  check(luxir_builder_add(builder, &batch) == LUXIR_OK, "luxir_builder_add");
  buffer file = {0};
  luxir_writer writer = {&file, buffer_write};
  luxir_build_info info;
  check(luxir_builder_finish(builder, &writer, &info) == LUXIR_OK, "luxir_builder_finish");

  /* Open it and prepare a query against the schema the build derived. */
  luxir_reader reader = {&file, file.size, buffer_read};
  luxir_index* index = luxir_index_open(&reader);
  check(index != NULL, "luxir_index_open");
  const char* json = "{\"match\":{\"title\":\"red\"}}";
  luxir_query* query = luxir_query_prepare(info.schema_json, json, strlen(json));
  check(query != NULL, "luxir_query_prepare");
  luxir_builder_free(builder); /* info.schema_json is no longer valid */

  /* The ten best matches, best first. */
  luxir_search_options search = {0};
  search.limit = 10;
  luxir_hits* hits = NULL;
  check(luxir_search(index, query, &search, &hits) == LUXIR_OK, "luxir_search");
  for (uint64_t i = 0; i < hits->count; i++)
    printf("row=%llu score=%.3f\n", (unsigned long long)hits->row_keys[i], hits->scores[i]);

  luxir_hits_free(hits);
  luxir_query_free(query);
  luxir_index_close(index);
  free(file.data);
  return 0;
}
```

It prints the two rows whose title matches `red`, best first:

```text
row=1 score=0.214
row=3 score=0.214
```
