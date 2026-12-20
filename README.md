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
tools/lx build          # builds inside the upstream dev image (Docker)
tools/lx test api       # public API tests
```

Agents: start with [AGENTS.md](AGENTS.md). Design: [docs/superpowers/specs/2026-12-20-luxir-lib-design.md](docs/superpowers/specs/2026-12-20-luxir-lib-design.md).

Licensed under Apache-2.0; see [NOTICE](NOTICE).
