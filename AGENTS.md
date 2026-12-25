# AGENTS.md

luxir-lib is [luxir](https://github.com/luxir-search/luxir), a C++ hybrid search engine,
packaged as an embeddable library, the way tantivy sits under Quickwit. Agents do all the
work here: ports, upstream syncs, new API surface. This file is the map; the skills in
[.agent/skills/](.agent/skills/) are the procedures.

## The one rule

**Never modify `upstream/`.** It is a pinned submodule of upstream luxir, compiled as is.
Everything luxir-lib needs is built around it, so an upstream sync is a pin move plus
fixes on our side. When upstream code is in the way, climb the coupling ladder
([upstream-coupling](.agent/skills/upstream-coupling/SKILL.md)):
keep > exclude + shim > header shadow > patch (patch budget: 0, `sync/upstream.env`).

## Layout

| Path | What |
|---|---|
| `upstream/` | luxir at the pin in `sync/upstream.env` (never edited) |
| `include/luxir_lib/`, `src/` | the public API (`Engine`, `Collection`, `Error`) and its implementation |
| `include/luxir_lib/luxir.h`, `src/c/` | the C ABI: one index file built from Arrow, searched through callbacks ([docs/c-abi.md](docs/c-abi.md)) |
| `shims/` | replacements for excluded upstream sources (`shims/README.md`) |
| `cmake/` | the hook that injects luxir-lib into upstream's CMake, carving, stubs, packaging |
| `sync/` | pin, exclusion lists, dropped deps, flaky tests, coverage backlog |
| `tests/api`, `tests/golden`, `tests/parity`, `tests/capi` | test suites ([docs/testing.md](docs/testing.md)) |
| `examples/` | `basic` (in-tree) and `vcpkg-consumer` (against the installed package) |
| `vcpkg/ports/` | luxir-lib's vcpkg port plus byte-identical copies of upstream's overlay ports |
| `tools/lx` | the task runner; `tools/drift`, `tools/sync`, `tools/prelink`, `tools/pic` its helpers |
| `docs/` | [architecture](docs/architecture.md), [testing](docs/testing.md), [upstream sync](docs/upstream-sync.md) |

## Commands

Everything goes through `tools/lx` (`tools/lx help`). Builds and tests run inside
upstream's dev image (Docker, GCC 16); `tools/lx check` and `tools/lx sync status` run on the host.
On a Mac, the `macos-dist` preset builds natively (Homebrew GCC 16, vcpkg at
`LX_VCPKG_ROOT`, `~/vcpkg` or `/opt/vcpkg`, set up by `tools/lx setup`).

| Command | Use |
|---|---|
| `tools/lx check` | repository invariants and tooling unit tests: seconds, run it first and last |
| `tools/lx build [dev\|release\|asan\|package]` | configure if needed, then build; log in `build/<preset>.log` |
| `tools/lx test api` | public API tests (gtest; `-- --gtest_filter=...` works) |
| `tools/lx test golden` | data-driven request/response cases |
| `tools/lx test examples` | builds and runs `examples/basic` |
| `tools/lx test parity` | upstream's own engine tests on our build (~15 min) |
| `tools/lx test install` | installs the package and builds the consumer against it |
| `tools/lx test capi` | the C ABI suite (`tests/capi`, plain C; an argument filters by test name) |
| `tools/lx test capi-consumer` | prelinks `libluxir_c.a`, installs it, links the C suite, a C++ host and a dlopen()ed library with clang |
| `tools/lx dist [dist\|macos-dist]` | capi-consumer, then the release tarball and its SHA-256 |
| `tools/lx setup` | on a Mac: the Homebrew and vcpkg dependencies for `macos-dist` |
| `tools/lx test all` | every suite but capi-consumer |
| `tools/lx sync status` / `tools/lx sync report` / `tools/lx sync bump REF` | upstream drift |
| `tools/lx shell [cmd]` | a shell or command inside the dev image |

A cold build of the engine takes about 20 minutes; run long builds in the background and
read `build/<preset>.log` with `grep`, never whole.

## How it fits together

- Upstream's top-level `CMakeLists.txt` is the project. `tools/lx` configures it with
  `-DCMAKE_PROJECT_INCLUDE=cmake/LuxirLibHook.cmake`; the hook stubs gRPC and, at the end
  of upstream's configure, `include()`s our root `CMakeLists.txt`. Our CMake files are
  included, not added as directories: use `CMAKE_CURRENT_LIST_DIR` or `LUXIR_LIB_ROOT`
  for paths, never `CMAKE_CURRENT_SOURCE_DIR`, and never `add_subdirectory`.
- Upstream's `luxir_lib` target is carved: `sync/exclude-src.txt` sources (the HTTP/gRPC
  transports, the server main) are removed and `shims/` added. `luxir_lib_engine` is the
  carved engine plus plugins. All upstream targets are `EXCLUDE_FROM_ALL`.
- `luxir_lib::luxir_lib` (target `luxir_lib_api`) is the facade: JSON requests in, JSON
  responses out, on an in-process `LuxirNode`. Upstream's JSON formats are the API, so
  every query, facet and vector feature is reachable without a typed wrapper.
- The parity suite is upstream's own `luxir_test` target, carved by
  `sync/exclude-tests.txt`, with `tests/parity/support/ParityMain.cpp` (generated) as main.
- The package (`find_package(luxir_lib)`) is one merged static archive plus a generated
  config; it never links jemalloc, so it never replaces the host's allocator.
- The C ABI (`luxir.h`, `src/c/`) drives upstream's writer and readers without a node.
  `libluxir_c.a` prelinks it with the engine and GCC's runtime into one object whose
  only globals are the header's functions (`cmake/LuxirCArchive.cmake`,
  `tools/prelink`); `find_package(luxir_c)` gives `luxir_lib::c`.

Details and rationale: [docs/architecture.md](docs/architecture.md).

## Skills

| Skill | When |
|---|---|
| [upstream-sync](.agent/skills/upstream-sync/SKILL.md) | upstream moved: report, bump, fix, verify, commit |
| [expose-upstream-feature](.agent/skills/expose-upstream-feature/SKILL.md) | a capability in `sync/coverage.md` is missing or needs a typed API |
| [build-and-test](.agent/skills/build-and-test/SKILL.md) | building, running suites, reading failures |
| [writing-tests](.agent/skills/writing-tests/SKILL.md) | choosing the test layer and writing the test first |
| [upstream-coupling](.agent/skills/upstream-coupling/SKILL.md) | upstream code does not fit: exclude, shim, shadow or (never) patch |

## Definition of done

A change is done when the tests that prove it were written first and watched failing,
and then:

- `tools/lx check` prints `drift: OK`;
- `tools/lx test api` and `tools/lx test golden` pass, and `tools/lx test api --preset asan` for
  changes under `src/` or `include/`;
- `tools/lx test parity` passes for changes to the carve, shims, hook or a pin move;
- `tools/lx test install` passes for changes to `cmake/`, packaging or dependencies;
- `tools/lx test capi` (and `--preset asan`) passes for changes under `src/c/` or to
  `luxir.h`, and `tools/lx test capi-consumer` for changes to `cmake/`, `tools/prelink`,
  `tools/pic` or packaging;
- `sync/coverage.md` reflects any capability the change exposes.

## Conventions

Upstream's, so code reads the same on both sides of the boundary:

- ASCII only in every file we own (no em dashes); `tools/lx check` enforces it.
- C-style casts for numeric values; class members at the top, no prefix or suffix.
- Never mock: tests run the real engine on temp directories or in memory.
- gtest output: `--gtest_brief=1 --gtest_print_time=0` (`tools/lx` passes it).
- Files in `tests/api/` outside `internal/` include only `<luxir_lib/...>`, never upstream
  headers: they are what a consumer can write.
- Commit messages: `feat:`, `fix:`, `test:`, `docs:`, `chore:`, `sync:` prefixes.

## Pitfalls

- `found` is opt-in in upstream: a search needs `"count_limit":-1` (exact) or `-2`.
- `tools/lx test api -- ...` passes arguments to the gtest binary; `examples` runs through
  ctest.
- An LSan suppression (`tests/sanitizers/lsan.supp`) covers libgomp's per-thread state on
  exited TBB workers. Add an entry only for a third-party frame, with the reason.
- Parity failures are never fixed by editing upstream tests. A timing-flaky upstream test
  goes in `sync/flaky-tests.txt` with evidence; a test needing a transport goes in
  `sync/exclude-tests.txt`.
- `ParityMain.cpp` and `vcpkg/ports/*` (except `luxir-lib`) are generated: regenerate,
  never hand-edit (`tools/lx check` says how).
