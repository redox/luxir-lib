# luxir-lib

[Luxir](https://github.com/luxir-search/luxir) as an embeddable C++ search library,
the way tantivy sits under Quickwit: indexing, the composable search tree (text,
vectors, facets, metrics, fusion) and storage, without the HTTP/gRPC server.

luxir-lib compiles upstream luxir sources **unmodified** from the pinned `upstream/`
submodule, minus the network transports (see `sync/exclude-src.txt`), and adds a
small public API in `include/luxir_lib/`.

```bash
git clone --recurse-submodules <this repo>
tools/lx check          # repository invariants (seconds)
tools/lx build          # builds inside the upstream dev image (Docker); fills in missing
                        # submodules and upstream's fetched sources (FastPFOR) first
tools/lx test api       # public API tests
```

Use it from CMake (vcpkg port in `vcpkg/ports/luxir-lib`, or an installed prefix):

```cmake
find_package(luxir_lib CONFIG REQUIRED)
target_link_libraries(app PRIVATE luxir_lib::luxir_lib)
```

See [examples/basic/main.cpp](examples/basic/main.cpp). More: [architecture](docs/architecture.md),
[testing](docs/testing.md), [upstream sync](docs/upstream-sync.md), [coverage](sync/coverage.md).

Agents: start with [AGENTS.md](AGENTS.md). Design: [docs/architecture.md](docs/architecture.md).

Licensed under Apache-2.0; see [NOTICE](NOTICE).
