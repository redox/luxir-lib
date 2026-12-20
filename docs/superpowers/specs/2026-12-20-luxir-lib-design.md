# luxir-lib: design

Date: 2026-12-20. Status: draft for approval.

## Intent

`luxir-lib` turns [luxir](https://github.com/luxir-search/luxir) (C++ hybrid search
engine by Yonik Seeley) into an embeddable C++ library, the way tantivy is the
library under Quickwit. Anyone should be able to build a search engine on it:
indexing, the composable search tree (text, vectors, facets, metrics, fusion),
storage. HTTP, gRPC, replication, process/CLI concerns are out.

All code in this repository is written by coding agents. Progress is driven by
CI: a change is done when the right tests exist and pass. The repository must
therefore be self-describing for agents (AGENTS.md, CLAUDE.md, `.agent/skills/`)
and the test suite must be the specification.

The governing constraint: **reuse upstream code verbatim and never modify it**, so
pulling upstream drift stays mechanical.

## Goals

1. Build a static library `luxir_lib::engine` from unmodified upstream sources,
   without the network transports.
2. A small, stable public C++ API (`include/luxir_lib/`) over the upstream engine.
3. Upstream's own engine tests run against our build (parity suite) and pass.
4. One-command upstream sync, assisted by a skill that pulls drift and implements
   what is missing.
5. CI that is the single source of truth: drift checks, API tests, parity tests,
   ASan, examples.

## Non-goals

- HTTP/JSON server, gRPC server, TLS listeners, replication follower, node CLI,
  config-file loading, FIPS mode, release packaging, Prometheus endpoint.
- A Rust (or other language) rewrite.
- C ABI / Rust bindings (planned later, layered on the C++ API; not in this scaffold).
- Native macOS builds in v0 (Docker arm64 image instead).
- Supporting toolchains upstream does not support.

## Anti-goals (failure even if it "works")

- Any edit under `upstream/` or a growing pile of patches: drift becomes manual again.
- Tests made green by excluding them. Every exclusion carries a reason and is
  counted; the count is reported in CI.
- A public API that leaks arena/hpp_proto lifetime rules to casual users.
- Agent docs that drift from reality (commands that no longer work).

## Approaches considered

- **A. Pinned submodule + exclude list + shims (chosen).** `upstream/` is a git
  submodule pinned to a commit. Our CMake compiles upstream `src/` minus an explicit
  exclude list; symbols the excluded files would have provided come from `shims/`.
  Upstream tests are compiled from the submodule minus an exclude list. Sync = bump
  pin, rebuild, fix shims/facade. New engine->server coupling surfaces as a compile
  or link error, which CI turns into a drift signal.
- B. `add_subdirectory(upstream)` and link upstream's `luxir_lib`. Least code, but
  compiles and links the whole server (gRPC, Beast, OpenSSL mandatory for users).
- C. Vendored filtered copy refreshed at each sync. Easier browsing but noisy diffs
  and invites silent edits of upstream code.

## Key facts about upstream (pinned v0.1.0+, commit 1a9d2d91)

- C++26, GCC 16, CMake + vcpkg. ~260k lines in `src/luxir/`, ~290k lines of gtest
  in 425 test files. Upstream already builds everything into a static `luxir_lib`.
- Network libraries are used by only: `server/GRPCServer.{h,cpp}`,
  `server/HttpServer.{h,cpp}`, `server/Tls.{h,cpp}`, `server/ReplicationFollower.cpp`,
  plus entry points `main.cpp`, `luxir_main.{h,cpp}`. `store/object/S3Curl` uses
  curl for object storage and is kept (it is a library feature).
- `server/LuxirNode`, `Collections`, `CommitWaits`, `MemoryPressure`,
  `ControlExecutor`, `ProtoUpdateMessage`, `JsonRequest/JsonResponse` are engine
  coordination with no network dependency and are kept as-is.
- `LuxirNode.cpp` constructs a `ReplicationFollower`; `Stats.cpp` and `Scrubber.cpp`
  include its header. Excluding `ReplicationFollower.cpp` requires a link-level shim
  (no-op follower: never a follower, all calls inert).
- `LuxirConfig.cpp` does not include `Tls.h` (only `luxir_main`, `GRPCServer`,
  `HttpServer`, `Tls`, `ReplicationFollower` do); it uses CLI11 and is kept.
- Upstream's test `main()` lives in `test/test/LuxirTest.cpp` (470 lines) together
  with the `GrpcLuxirTest` fixture (gRPC server + channel) and calls `luxir_banner()`
  from the excluded `luxir_main.h`. 33 test files include `GrpcLuxirTest.h` or
  `HttpReq.h`.
- Upstream has a compiled-in plugin mechanism (`cmake/LuxirPlugins.cmake`,
  `LUXIR_PLUGIN_DIRS`, generated `addConfiguredPlugins`, `test/plugins/example`);
  the engine calls `initPlugins`.
- Upstream publishes a public dev image `ghcr.io/luxir-search/luxir-dev:<key>-<arch>`
  (GCC 16 + all vcpkg deps, normal and ASan triplets, amd64 and arm64), where `<key>`
  is computed by `upstream/tools/benchmarks/deps-key.py upstream`. We build inside
  that image locally (Docker) and in CI as the fast path: its vcpkg tree is built
  from the same manifest baseline, overlay ports and triplets we use.
- Upstream in-process test helpers (`test/test/CollectionHelper.h`, `LocalReq.h`)
  already drive collections without a server, through `LuxirNode`,
  `Collection`, `IndexWriter::submitUpdate(ProtoUpdateMessage*)` and `SearchEngine`.
  The facade follows the same path.

## Consumption: vcpkg

Embedders consume luxir-lib through vcpkg (the first known consumer does). So:

- `vcpkg.json` (ours) is a subset of `upstream/deps/vcpkg.json`: same
  `builtin-baseline`, minus server-only deps (grpc, boost-beast, openssl-fips-provider,
  cli11 if unused, benchmark/gtest only as a `tests` feature). Every upstream dep is
  either in ours or listed in `sync/deps-dropped.txt` with a reason; drift check
  enforces it. Versions and baseline are never chosen by us, only copied.
- `vcpkg-configuration.json` points overlay ports and triplets at
  `upstream/deps/ports` and `upstream/deps/triplets` directly (no copies) for
  in-repo builds.
- The library installs and exports a CMake package: `find_package(luxir_lib CONFIG)`
  -> `luxir_lib::luxir_lib`, with `find_dependency` for the transitive deps.
- `vcpkg/ports/luxir-lib/` (portfile + vcpkg.json) builds luxir-lib from a release
  tag with its submodule. Consumers add `vcpkg/ports` of this repo as overlay ports;
  that directory also carries generated, byte-identical copies of upstream's overlay
  ports (faiss, openblas, lapack, ...) produced by `tools/lx sync ports`, verified
  identical by the drift check. Recommended triplets are upstream's.
- `examples/vcpkg-consumer/` is an out-of-tree project that consumes the port; CI
  builds it (nightly, with vcpkg binary cache) to prove the path works.

## Repository layout

```
AGENTS.md                 canonical agent guide (tool-agnostic)
CLAUDE.md                 "@AGENTS.md" + Claude-specific notes
.agent/skills/<name>/SKILL.md   skills (frontmatter: name, description)
.claude/skills -> ../.agent/skills   symlink so Claude Code discovers them
upstream/                 git submodule luxir-search/luxir, pinned, read-only
sync/
  upstream.env            pinned commit, upstream version, last sync date, image key
  deps-dropped.txt        upstream vcpkg deps we do not take, with reason
  exclude-src.txt         upstream src files not compiled, one per line, "path  # reason"
  exclude-tests.txt       upstream test files/suites not compiled or filtered, with reason
  coverage.md             upstream capability -> public API status (the port backlog)
shims/                    our replacements for symbols of excluded upstream files
patches/                  last resort; budget 0; see rules
include/luxir_lib/        public API headers (the only thing embedders include)
src/                      facade implementation
tests/
  api/                    gtest, includes only <luxir_lib/...>
  parity/                 CMake that compiles upstream tests against our engine
  golden/                 data-driven cases: docs + request JSON -> expected JSON
  drift/                  scripts/tests for repository invariants (no build needed)
examples/                 small embedders; built and run in CI
vcpkg/ports/              luxir-lib port + generated copies of upstream overlay ports
vcpkg.json, vcpkg-configuration.json
cmake/                    our CMake modules
tools/lx                  single entry point for agents and humans
docs/                     architecture, api, testing, upstream-sync
.github/workflows/        ci.yml, upstream-watch.yml
```

## Build

- Root `CMakeLists.txt` is ours. It reproduces only the parts of upstream's root
  CMake the engine needs (compile definitions, flags, proto codegen, vendored
  `uni-algo`/`fastpfor`/`hpp-proto`, cache core), preferring `include()` of
  upstream's own `cmake/*.cmake` modules over copying. Source list =
  `GLOB_RECURSE upstream/src/*.cpp` minus `sync/exclude-src.txt`, plus `shims/*.cpp`,
  plus `src/*.cpp`.
- Because upstream's root CMake cannot be reused without editing, the sync skill
  always diffs `upstream/CMakeLists.txt`, `upstream/cmake/`, `upstream/protos/` and
  `upstream/test/CMakeLists.txt` between old and new pin and reviews each hunk for
  relevance (this is the main manual part of a sync).
- Presets: `dev` (debug), `release`, `asan`, mirroring upstream's container presets.
  Builds run inside the upstream dev image via `tools/lx` (which wraps docker with
  the right image tag); inside a dev container or CI image they run directly.
- Targets: `luxir_lib_engine` (upstream sources + shims), `luxir_lib` (facade,
  public), alias `luxir_lib::luxir_lib`; `luxir_lib_api_tests`, `luxir_lib_parity_tests`,
  examples.

## Rules for upstream coupling (decision ladder)

When upstream code needs something we exclude, try in order:

1. **Keep it**: compile the upstream file if it has no network dependency.
2. **Exclude + shim**: exclude the file; implement the missing symbols in `shims/`
   with the same signatures (header stays upstream's). Shims are inert, documented,
   and covered by a test that pins their behavior.
3. **Header shadow**: only if a header itself pulls a network dependency into engine
   code, provide a same-path header under `shims/include/` placed first on the include
   path. Works only for includes that do not resolve relative to the including file;
   each shadow is listed in `sync/exclude-src.txt` with the reason.
4. **Patch**: a minimal `patches/NNNN-*.patch` applied at configure time to a copy,
   never to the submodule. Requires human approval, a written upstream-PR rationale,
   and raises the budget counter CI reports. Budget starts at 0.

## Public API (v0)

Namespace `luxir_lib`. Owning types, no arenas in signatures. JSON is the primary
request format (upstream's JSON request/response code is reused); typed
`luxir::api` access is an opt-in advanced header.

- `Engine::open(EngineOptions)`: data dir, thread counts, RAM budget. Wraps
  `LuxirNode` lifecycle (arenas, control executor). One per process is typical.
- `Engine::collection(name, CollectionOptions) -> Collection`: open or create
  (templates by default, optional explicit schema JSON).
- `Collection::update(json) -> UpdateResult`, `add(docs)`, `remove(ids)`,
  `commit() -> CommitInfo` (blocking; async variants with callbacks later).
- `Collection::search(json) -> SearchResult` (owning JSON text plus accessors),
  `get(ids)`.
- `luxir_lib/advanced.h`: access to underlying upstream objects (`LuxirNode&`,
  `Collection&`, typed `luxir::api` requests) for embedders who need full power,
  analogous to tantivy exposing segment readers. No stability promise.
- Errors: `luxir_lib::Error` (code, kind, message) mapped from upstream `LuxirError`.

API growth is driven by `sync/coverage.md` (each upstream capability from
`upstream/docs/features.md`: exposed / via-json / missing / out-of-scope).

## Test framework

All suites run through `tools/lx test [suite]`, with brief output (gtest
`--gtest_brief=1`) so green runs cost little context.

1. **drift** (seconds, no compiler): submodule clean and at the pinned commit;
   every `exclude-*.txt` entry exists upstream and has a reason; no network library
   headers reachable from compiled sources; patch budget; `tests/api` includes only
   public headers; AGENTS.md commands parse; exclusion counts printed.
2. **api**: gtest against public headers only. Never mock (upstream rule). Each
   public function has tests; examples in docs are compiled tests.
3. **golden**: data-driven directories (`docs.ndjson`, `request.json`,
   `expected.json`, optional `schema.json`). Runner compares canonical JSON. Agents
   add coverage by adding files. Later: differential mode against an upstream server
   build to generate/verify expectations.
4. **parity**: upstream test sources compiled from `upstream/test` minus
   `sync/exclude-tests.txt` (the 33 gRPC/HTTP files, `LuxirTest.cpp`, replication
   suites), using upstream's helpers. The parity binary is network-free like the
   engine. Its `main()` and the non-gRPC parts of `LuxirTest.cpp` are replaced by
   `tests/parity/support/` (test-side shims, same ladder, kept minimal and diffed
   against `LuxirTest.cpp` on every sync). Upstream's example plugin is compiled in
   as upstream does. Target: all included upstream tests pass. Reported as
   `included/excluded/total` upstream test files and tests.
5. **asan**: api + golden + parity under the ASan preset (deps from the image's
   ASan triplet).
6. **examples**: built and executed.

`tools/lx test affected` runs only suites touched by the diff while iterating;
the full set runs before commit and in CI.

## CI

Standard GitHub-hosted runners only.

- `ci.yml` on PR and main: `drift` (no container), then in the upstream dev image
  (amd64): build `dev` + api + golden + examples, and parity (sharded if a job nears
  its time limit). ccache persisted with actions/cache keyed by pin + preset.
  Summary prints exclusion counts and patch budget.
- `full.yml` nightly and on the `full-ci` label: ASan build of api + golden +
  parity; release build; vcpkg consumer build of `examples/vcpkg-consumer`
  (vcpkg binary cache in actions/cache).
- `upstream-watch.yml`, daily: compares the pin with upstream `main`, and if behind,
  opens/updates an issue "upstream drift: N commits" listing commits and touched
  areas, which is the input for the sync skill.

## Skills (`.agent/skills/`)

- `upstream-sync`: bump pin, classify drift (new/deleted/renamed src files, CMake
  and proto changes, test changes, new engine->server coupling, features.md
  changes), rebuild, resolve with the coupling ladder, update coverage and exclude
  lists, run full suite, open PR with a drift report.
- `expose-upstream-feature` (implement what is missing): take an item from
  `sync/coverage.md`, write failing api/golden tests, implement in the facade only,
  update docs and coverage.
- `build-and-test`: how to drive `tools/lx`, read failures, keep context small.
- `writing-tests`: which layer, conventions, golden format, never mock.
- `upstream-coupling`: the decision ladder applied to a concrete compile/link error.

## Agent documentation

- AGENTS.md: mission, the golden rules (never edit `upstream/`; everything through
  `tools/lx`; tests first; ladder for coupling; inherit upstream code conventions:
  ASCII only, no em dashes, C-style numeric casts, members at top of classes),
  layout, workflows, definition of done.
- CLAUDE.md: `@AGENTS.md` plus Claude-only notes (skills symlink, subagent hints).
- Upstream's AGENTS.md is linked as reference for engine-internal conventions.

## Calls made by the designer (not user decisions)

- Parity binary is network-free; gRPC/HTTP test files are excluded, and the test
  `main()` is our own minimal replacement (see parity).
- Native macOS is not in v0: Mac developers build in the arm64 dev image via
  Docker. Native macOS (upstream's `macos-release` path) is a coverage item.
- Upstream's plugin mechanism is kept as-is (no plugins configured in the library
  build; the example plugin is compiled into parity). A public plugin hook for
  embedders is a coverage item.

## Left to the builder

- Exact list of compile definitions and vendored targets to replicate from upstream's
  root CMake (verified by building).
- Which upstream test files need exclusion (by building and running parity).
- Facade internals (how `Engine` constructs `LuxirNode` with a library config).
