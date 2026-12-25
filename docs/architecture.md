# Architecture

luxir-lib builds upstream luxir's engine from unmodified sources and wraps it in a small
library API. This page explains the mechanics and the reasons for them.

## Build: upstream is the project, luxir-lib is injected

Upstream's `CMakeLists.txt` assumes it is the top-level project: it reads
`CMAKE_SOURCE_DIR`, its presets pick the vcpkg toolchain and triplets, and its plugin
mechanism finalizes at the end of its configure. So luxir-lib does not wrap upstream
with `add_subdirectory`; it configures upstream directly and injects itself:

```text
cmake -S upstream --preset container-debug -B build/dev \
      -DCMAKE_PROJECT_INCLUDE=<repo>/cmake/LuxirLibHook.cmake \
      -DLUXIR_CCACHE_RELATIVE_PATHS=OFF
```

`tools/lx` runs exactly this (plus per-preset options). The hook
([cmake/LuxirLibHook.cmake](../cmake/LuxirLibHook.cmake)) runs inside upstream's
`project()` call:

1. stubs packages luxir-lib never links: gRPC always (`cmake/stubs/gRPC`), GTest and
   benchmark when `LUXIR_LIB_TESTS=OFF`;
2. defers a call to the end of upstream's root `CMakeLists.txt`, which
   - marks every upstream target `EXCLUDE_FROM_ALL` (only what we depend on is built),
   - strips `-march=native` from host build tools where it does not assemble (Docker on
     Apple silicon),
   - `include()`s luxir-lib's root [CMakeLists.txt](../CMakeLists.txt).

Deferred calls cannot create directories, so every luxir-lib CMake file is included, not
added: paths come from `CMAKE_CURRENT_LIST_DIR` or `LUXIR_LIB_ROOT`.

## The engine: upstream's target, carved

`luxir_lib_carve(luxir_lib sync/exclude-src.txt)`
([cmake/LuxirUpstream.cmake](../cmake/LuxirUpstream.cmake)) removes the excluded
sources (HTTP and gRPC servers, TLS, the server main, the replication follower's HTTP
client) from upstream's own `luxir_lib` target, and `shims/` adds replacements for
symbols kept code still needs. `luxir_lib_engine` is that target plus upstream's
generated `luxir_plugins`. Carving the real target, rather than re-listing its sources,
keeps every compile option, PCH and dependency in step with upstream automatically.

The same carve gives the parity suite: upstream's `luxir_test`, minus
`sync/exclude-tests.txt`, plus a generated `ParityMain.cpp`.

## The API: JSON in, JSON out

`include/luxir_lib/` declares `Engine` (one per data directory; wraps an in-process
`luxir::LuxirNode`, with the `fs` store when `data_dir` is set and `ram` otherwise) and
`Collection` (a cheap handle). Requests and responses are upstream's JSON formats:

- `update` parses with upstream's `UpdateSubmission::parseJson` and runs
  `submitUpdate` with a blocking completion;
- `search` parses with `parseQueryRequest`, runs a `SearchRequest` subclass on the
  node's `SearchEngine` exactly as upstream's in-process test harness (`LocalReq`) does,
  and renders with `renderSearchResponseBody`, the HTTP API's renderer;
- errors are upstream's, classified by `classifyException` into `luxir_lib::Error`
  (`kind()` mirrors upstream's `ErrorKind`, `code()` is upstream's stable code).

Because the formats are upstream's, every query, facet, vector and geo feature works
through the API the day upstream ships it. `advanced.h` exposes the `LuxirNode` for
embedders that need more (no stability promise).

`~Engine` waits for operations in flight and closes the node; a `Collection` used after
that throws `UNAVAILABLE` instead of crashing (`src/internal.h`, `EngineState`).

## The package

`find_package(luxir_lib CONFIG REQUIRED)` gives `luxir_lib::luxir_lib`
([cmake/LuxirInstall.cmake](../cmake/LuxirInstall.cmake)):

- one static archive, `libluxir_lib.a`, merging the facade with every in-tree static
  library it links (found by walking the link graph);
- a config file generated from the imported dependencies: each maps to a
  `find_dependency()` call, and an unmapped one fails configure, so an upstream
  dependency change cannot ship a broken package silently;
- no jemalloc: upstream's jemalloc mode replaces the process allocator, which a library
  must not do to its host. Install rules exist only with `LUXIR_JEMALLOC=OFF`.

The vcpkg port (`vcpkg/ports/luxir-lib`) builds the same way; upstream's overlay ports
are copied next to it so a consumer needs one overlay directory.

## The C ABI

`include/luxir_lib/luxir.h` is a second, smaller surface for hosts that cannot take the
engine's C++: one immutable index file, built from Arrow batches and read through a
callback ([c-abi.md](c-abi.md) is the consumer's guide). It runs without a `LuxirNode`:

- `src/c/node_free_writer.cpp` drives upstream's `IndexWriter` on the caller's thread;
  `bundle.cpp` packs the committed files into one file (components, then a footer with
  the engine version, schema, row-key name and component table) and opens it through
  `bundle_directory.cpp`, a `Directory` whose reads call `luxir_reader.read` inline;
- `query.cpp` parses upstream's JSON query and lowers it once; `search.cpp` creates the
  weight and scorers per segment and collects top-scored or doc-order hits
  (`collectors.cpp`), reading row keys and columns from column storage;
- every entry point runs in `guard` (`internal.h`): exceptions become the per-thread
  error, the engine logs to stderr, and OpenMP stays on the calling thread.

The target `luxir_c_prelinked` (`cmake/LuxirCArchive.cmake`) builds `libluxir_c.a`: the
link line of `luxir_lib_c` with the engine, every dependency archive and GCC's runtime
goes through `ld -r`, and every symbol but `luxir_*` becomes local (`tools/prelink`). On
Linux the inputs are PIC rebuilds of the runtime and dependencies (`tools/pic`), so the archive
links into shared libraries.

## Sync

The pin, the exclusion lists, dropped dependencies and flaky tests live in `sync/`.
`tools/drift/check.py` keeps them honest (every exclusion has a reason and still exists
upstream, mirrors match their upstream blob, ports are byte-identical, docs name real
commands). The process: [upstream-sync.md](upstream-sync.md).
