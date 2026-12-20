# luxir-lib Scaffold Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A buildable, tested C++ library built from unmodified upstream luxir sources, with agent docs, skills, drift tooling and CI.

**Architecture:** `upstream/` is a pinned git submodule. Our CMake compiles `upstream/src` minus `sync/exclude-src.txt`, plus `shims/` (symbols of excluded files) and `src/` (public facade). Tests: drift (python, no build), api + golden (gtest on public headers), parity (upstream tests minus `sync/exclude-tests.txt`).

**Tech Stack:** C++26, GCC 16, CMake >= 3.16 + Ninja, vcpkg (upstream baseline, overlays), gtest, glaze (via upstream), Python 3 stdlib for tooling, GitHub Actions, upstream dev image `ghcr.io/luxir-search/luxir-dev:<key>-<arch>`.

**Spec:** `docs/superpowers/specs/2026-12-20-luxir-lib-design.md`

## Global Constraints

- Never modify anything under `upstream/`. Patch budget: 0.
- Pinned upstream commit: `1a9d2d91` (full sha recorded in `sync/upstream.env`), dev image key `0bc3e4ffef163309ba317a7e33f93c084480ed065105ee8682df4096c0fb25b2` (from `python3 upstream/tools/benchmarks/deps-key.py upstream`).
- Source code and prose: ASCII only, no em dashes (upstream rule). C-style casts for numerics, members at top of classes.
- Every exclusion line format: `<path relative to upstream/>  # <reason>`; no reason = drift failure.
- Tests never mock. API tests include only `<luxir_lib/...>` headers and gtest.
- License Apache-2.0; NOTICE credits upstream luxir.
- All commands go through `tools/lx`; brief gtest output (`--gtest_brief=1 --gtest_print_time=0`).
- CI: standard GitHub-hosted runners only.

## Review Focus

- Malformed or unknown-field JSON in `update`/`search` must throw `luxir_lib::Error` (kind `INVALID_REQUEST`), never abort: test `CollectionTest.MalformedJsonThrows` in Task 3.
- Reopening an `Engine` on the same data dir must see committed docs: `EngineTest.ReopenSeesCommittedDocs` in Task 3.
- A second `Engine` on a data dir already open must fail with a clear `Error`, not corrupt or hang: `EngineTest.SecondEngineOnSameDirFails` in Task 3.
- Searching a collection that does not exist must throw (kind `NOT_FOUND`), not create it: `CollectionTest.SearchMissingCollectionThrows` in Task 3.
- Concurrent `update`/`search` from several threads on one `Collection` must be safe: `CollectionTest.ConcurrentUpdateAndSearch` (4 threads, also run under ASan) in Task 3.

---

### Task 1: Repository skeleton, upstream pin, `tools/lx`, drift checks

**Files:**
- Create: `.gitmodules`, `upstream/` (submodule), `sync/upstream.env`, `sync/exclude-src.txt`, `sync/exclude-tests.txt`, `sync/deps-dropped.txt` (empty-with-header for now), `LICENSE` (Apache-2.0), `NOTICE`, `.gitignore`, `README.md`
- Create: `tools/lx` (bash dispatcher), `tools/drift/check.py`, `tools/drift/test_check.py`

**Interfaces:**
- Produces: `sync/upstream.env` keys `UPSTREAM_REPO`, `UPSTREAM_COMMIT` (full sha), `UPSTREAM_VERSION` (from `project(Luxir VERSION ...)`), `UPSTREAM_SYNCED` (date), `DEV_IMAGE` (`ghcr.io/luxir-search/luxir-dev`), `DEV_IMAGE_KEY`.
- Produces: `tools/lx <cmd>` with `check` (drift), `status`, `build [preset]`, `test [suite] [-- gtest args]`, `shell`, `sync <status|report|bump|ports>`, `image`. Outside a container `build`/`test`/`shell` run inside `$DEV_IMAGE:$DEV_IMAGE_KEY-<arch>` with repo bind-mounted at the same path; inside (env `LUXIR_LIB_IN_IMAGE=1` or `/opt/vcpkg` present) they run directly.
- Produces: `check.py` functions `read_exclusions(path) -> list[(path, reason)]`, `check_all(root) -> list[str]` (problem strings; empty = OK), CLI exits 1 on problems and prints counts `src excluded N/M, tests excluded N/M, patches K/0`.

- [ ] **Step 1:** `git submodule add https://github.com/luxir-search/luxir upstream`; checkout `1a9d2d91`; write `sync/upstream.env`.
- [ ] **Step 2: Write failing tests** `tools/drift/test_check.py` (unittest, temp dirs): `test_missing_reason_fails`, `test_nonexistent_excluded_path_fails`, `test_dirty_submodule_fails` (file modified under fake upstream git repo), `test_pin_mismatch_fails` (HEAD != UPSTREAM_COMMIT), `test_patch_budget_exceeded_fails` (a file in `patches/`), `test_api_test_includes_private_header_fails` (`tests/api/X.cpp` includes `"luxir/index/IndexWriter.h"`), `test_non_ascii_in_our_sources_fails`, `test_dropped_dep_accounting` (dep in upstream vcpkg.json missing from both ours and deps-dropped.txt fails), `test_clean_tree_passes`.
- [ ] **Step 3:** Run `python3 -m unittest discover tools/drift` -> FAIL (module missing).
- [ ] **Step 4:** Implement `check.py`. Scans our tree only (`include/ src/ shims/ tests/ examples/ tools/ docs/ *.md`), skips `upstream/`, `build/`.
- [ ] **Step 5:** Run unittest -> PASS. Run `tools/lx check` -> PASS on the real tree.
- [ ] **Step 6:** Commit `chore: skeleton, upstream pin, lx, drift checks`.

### Task 2: Engine build from upstream sources + shims

**Files:**
- Create: `CMakeLists.txt`, `CMakePresets.json`, `cmake/LuxirUpstream.cmake`, `vcpkg.json`, `vcpkg-configuration.json`, `shims/ReplicationFollower.cpp`, `shims/README.md`, `tests/api/CMakeLists.txt`, `tests/api/EngineLinkTest.cpp`
- Modify: `sync/exclude-src.txt`, `sync/deps-dropped.txt`

**Interfaces:**
- Consumes: Task 1 `sync/*.txt` formats, `tools/lx build`.
- Produces: CMake targets `luxir_lib_engine` (STATIC; upstream src minus exclusions + shims; PUBLIC include dirs `upstream/src`, generated proto dir), `luxir_lib` (facade, Task 3), alias `luxir_lib::luxir_lib`; CMake function `luxir_lib_read_exclusions(<file> <outvar>)`; presets `dev` (Debug), `release`, `asan` binaryDir `build/<preset>`, toolchain `/opt/vcpkg/scripts/buildsystems/vcpkg.cmake` with upstream container triplets (`<arch>-linux-luxir[-v2]` / asan variants) as in `upstream/CMakePresets.json` `base-container`.
- Exclusions (initial): `src/luxir/main.cpp`, `src/luxir/luxir_main.cpp`, `src/luxir/luxir_main.h`, `src/luxir/server/GRPCServer.{h,cpp}`, `src/luxir/server/HttpServer.{h,cpp}`, `src/luxir/server/Tls.{h,cpp}`, `src/luxir/server/ReplicationFollower.cpp`. Extend only via the ladder in the spec.

- [ ] **Step 1: Write the failing test** `EngineLinkTest.NodeStartsAndStops`: construct `luxir::LuxirNode` with `LuxirConfig` whose `store.data_dir` is a fresh temp dir, assert `node.collections()` is reachable, destroy. (This one test may include upstream headers; it lives in `tests/api/internal/` which the drift include rule exempts.)
- [ ] **Step 2:** `tools/lx build dev` -> FAIL (no CMakeLists).
- [ ] **Step 3:** Write `CMakeLists.txt`: replicate from `upstream/CMakeLists.txt` only what the engine needs (CXX 26, compile definitions on `luxir_lib`, warning flags, vendored `uni_algo`/`fastpfor`, cache core subdir, `include(upstream/cmake/hpp_proto.cmake)`, `embed_fds.cmake`, `BuildInfo.cmake`, `add_subdirectory(upstream/protos ...)`, `LuxirPlugins.cmake` with no plugin dirs, PCH list). Each replicated block carries a comment `# from upstream/CMakeLists.txt: <topic>` so sync can diff by topic. `find_package` only engine deps.
- [ ] **Step 4:** `shims/ReplicationFollower.cpp`: define every `ReplicationFollower` member declared in `upstream/src/luxir/server/ReplicationFollower.h` that the kept sources reference; inert behavior (not following, no work scheduled, stats empty). Test `ShimTest.FollowerIsInert` pins it.
- [ ] **Step 5:** Iterate `tools/lx build dev` until link succeeds, applying the ladder for each undefined symbol / network include; record every new exclusion with reason.
- [ ] **Step 6:** `vcpkg.json`: copy `builtin-baseline` and the engine deps from `upstream/deps/vcpkg.json`; list dropped ones (`grpc`, `boost-beast`, `openssl-fips-provider`, `benchmark`, `gtest` moved to feature `tests`, `cli11` only if unused) in `deps-dropped.txt` with reasons. `vcpkg-configuration.json` overlays -> `upstream/deps/ports`, `upstream/deps/triplets`.
- [ ] **Step 7:** `tools/lx test api` -> PASS; `tools/lx check` -> PASS.
- [ ] **Step 8:** Commit `feat: build engine from upstream sources without transports`.

### Task 3: Public API facade

**Files:**
- Create: `include/luxir_lib/luxir_lib.h` (umbrella), `include/luxir_lib/engine.h`, `include/luxir_lib/collection.h`, `include/luxir_lib/error.h`, `include/luxir_lib/advanced.h`, `src/engine.cpp`, `src/collection.cpp`, `src/error.cpp`
- Test: `tests/api/EngineTest.cpp`, `tests/api/CollectionTest.cpp`, `tests/api/TestDir.h` (temp dir RAII, public-only)

**Interfaces:**
- Produces:
  - `struct luxir_lib::EngineOptions { std::filesystem::path data_dir; int64_t max_ram_mb = -1; int search_threads = 0; int index_threads = 0; bool read_only = false; }` (0 = upstream default)
  - `class luxir_lib::Engine { static std::unique_ptr<Engine> open(const EngineOptions&); Collection collection(std::string_view name); Collection createCollection(std::string_view name, std::string_view create_json = "{}"); std::vector<std::string> collections() const; }`
  - `class luxir_lib::Collection { UpdateResult update(std::string_view update_json); UpdateResult add(std::string_view docs_json_array); UpdateResult remove(std::span<const std::string> ids); CommitInfo commit(); SearchResult search(std::string_view search_json); SearchResult get(std::span<const std::string> ids); const std::string& name() const; }` (cheap handle, copyable, valid while Engine lives)
  - `struct UpdateResult { bool ok; int64_t total_errors; std::vector<std::string> ids; std::optional<std::string> commit; std::string json; }`, `struct CommitInfo { std::string commit; }`, `struct SearchResult { int64_t found; std::string json; }`
  - `class luxir_lib::Error : std::runtime_error { ErrorKind kind() const; const std::string& code() const; }`, `enum class ErrorKind { INVALID_REQUEST, NOT_FOUND, CONFLICT, UNAVAILABLE, RESOURCE_EXHAUSTED, INTERNAL, UNKNOWN }` mapped from upstream `ErrorKind`.
  - `advanced.h`: `luxir::LuxirNode& luxir_lib::advanced::node(Engine&)`.
- Implementation path: update = `luxir::api::read_json(UpdateRequest&, body, mr, &err)` then in-process `submitUpdate` (upstream `server/UpdateSubmission.h`) with a blocking callback; search = `parseQueryRequest` (`server/JsonRequest.h`) then `SearchEngine` dispatch as in `upstream/src/luxir/server/HttpServer.cpp` (~2405-2563), rendered with `renderSearchResponseBody` (`server/JsonResponse.h`). Upstream helpers in `upstream/test/test/CollectionHelper.h` show the blocking pattern.

- [ ] **Step 1: Write failing tests**: `EngineTest.OpenCreatesDataDir`, `EngineTest.ReopenSeesCommittedDocs` (add `{"id":"b1","title_t":"Dune"}`, commit, destroy, reopen, search `title_t:dune` -> `found == 1`), `EngineTest.SecondEngineOnSameDirFails` (throws `Error`), `CollectionTest.AddCommitSearch` (README example: 2 docs, query `title_t:(dune OR messiah) AND year_i:>=1965` -> found 2), `CollectionTest.UpdateWithInlineCommit` (`{"docs":[...],"commit":{}}` -> `commit` set), `CollectionTest.RemoveById`, `CollectionTest.GetById`, `CollectionTest.MalformedJsonThrows` (`"{"` and `{"no_such_field":1}` -> `INVALID_REQUEST`), `CollectionTest.SearchMissingCollectionThrows` (`NOT_FOUND`), `CollectionTest.ConcurrentUpdateAndSearch` (4 threads x 50 ops, final found == docs added).
- [ ] **Step 2:** `tools/lx test api` -> FAIL (headers missing).
- [ ] **Step 3:** Implement headers and `src/*.cpp` per Interfaces.
- [ ] **Step 4:** `tools/lx test api` -> PASS; `tools/lx test api --preset asan` -> PASS.
- [ ] **Step 5:** Commit `feat: public Engine/Collection API`.

### Task 4: Golden test runner

**Files:**
- Create: `tests/golden/GoldenTest.cpp`, `tests/golden/README.md`, `tests/golden/cases/basic-match/{docs.ndjson,request.json,expected.json}`, `tests/golden/cases/boolean-range/...`, `tests/golden/cases/field-facet/...`

**Interfaces:**
- Consumes: Task 3 `Engine`, `Collection`.
- Produces: case dir format: `docs.ndjson` (one doc per line), optional `create.json`, `request.json` (search body), `expected.json`; comparison on canonical JSON (keys sorted, numbers normalized) of the response, ignoring keys listed in optional `ignore.json` (array of JSON pointers, e.g. `/took_ms`). Env `LUXIR_LIB_GOLDEN_UPDATE=1` rewrites `expected.json`. One gtest per case dir (`GoldenTest/<case>`), discovered at runtime from `LUXIR_LIB_GOLDEN_DIR`.

- [ ] **Step 1:** Write `basic-match` case and runner test that fails while `expected.json` mismatches a deliberately wrong value; run -> FAIL with a readable diff (first differing JSON pointer + both values).
- [ ] **Step 2:** Implement runner; fix expectation; add the other two cases with expectations generated by update mode and reviewed.
- [ ] **Step 3:** `tools/lx test golden` -> PASS.
- [ ] **Step 4:** Commit `test: data-driven golden suite`.

### Task 5: Parity suite (upstream tests on our engine)

**Files:**
- Create: `tests/parity/CMakeLists.txt`, `tests/parity/support/ParityMain.cpp`, `tests/parity/support/README.md`
- Modify: `sync/exclude-tests.txt`

**Interfaces:**
- Consumes: `luxir_lib_engine`, upstream `test/` sources and helpers.
- Produces: target `luxir_lib_parity_tests`; `tools/lx test parity [--shard i/n]` (gtest sharding env); summary line `parity: files included N/M, excluded K`.
- `ParityMain.cpp` replicates the non-gRPC parts of `upstream/test/test/LuxirTest.cpp` `main()` (logging init, test flags it parses), dropping `GrpcLuxirTest`, `luxir_banner()`, bench mode. Header comment lists the upstream lines it mirrors.

- [ ] **Step 1:** Exclude `test/test/LuxirTest.cpp`, the 33 files including `GrpcLuxirTest.h` or `HttpReq.h`, `test/allocation_tests/`, `test/fips_tests/`, `test/bench/`, `test/cache/` (built separately upstream), `test/blas_lapack_test.cpp`; each with reason. Replication tests excluded only if they need the real follower.
- [ ] **Step 2:** Build `tools/lx build dev --target luxir_lib_parity_tests`; resolve compile/link errors by the ladder (test side: exclusion with reason or `support/` shim).
- [ ] **Step 3:** `tools/lx test parity` and triage failures: real breakage from our carve -> fix shim/build; test needs excluded server -> exclude with reason. Target: zero failing included tests.
- [ ] **Step 4:** `tools/lx check` prints counts; commit `test: run upstream engine tests against luxir-lib`.

### Task 6: Install/export, examples, vcpkg port

**Files:**
- Create: `cmake/luxir_libConfig.cmake.in`, `examples/basic/main.cpp`, `examples/CMakeLists.txt`, `examples/vcpkg-consumer/{CMakeLists.txt,vcpkg.json,vcpkg-configuration.json,main.cpp}`, `vcpkg/ports/luxir-lib/{portfile.cmake,vcpkg.json}`, `tools/sync/ports.py`
- Modify: `CMakeLists.txt` (install/export), `tools/drift/check.py` (ports identical check) + test

**Interfaces:**
- Produces: `find_package(luxir_lib CONFIG REQUIRED)` -> `luxir_lib::luxir_lib`; install includes `include/luxir_lib/` plus the upstream headers `advanced.h` needs; `tools/lx sync ports` copies `upstream/deps/ports/*` into `vcpkg/ports/` byte-identical; drift check `test_ports_copy_identical`.

- [ ] **Step 1:** Write drift test `test_ports_copy_identical` -> FAIL; implement `ports.py` + check -> PASS.
- [ ] **Step 2:** `examples/basic` (index 2 docs, search, print found) registered as ctest `example.basic` expecting output `found: 2`; run -> FAIL then implement -> PASS.
- [ ] **Step 3:** Install rules; `tools/lx test install` builds `examples/vcpkg-consumer` against `cmake --install` prefix (fast path; full vcpkg port build is nightly CI) -> PASS.
- [ ] **Step 4:** Commit `feat: installable package, examples, vcpkg port`.

### Task 7: Upstream sync tooling

**Files:**
- Create: `tools/sync/report.py`, `tools/sync/test_report.py`, `tools/sync/bump.sh`

**Interfaces:**
- Produces: `lx sync status` (pinned vs `origin/main`: commits behind); `lx sync report [<to-ref>]` -> markdown drift report: commit list, files added/removed/renamed under `src/` (with "would be compiled" vs "excluded"), changes under `CMakeLists.txt`, `cmake/`, `protos/`, `deps/`, `test/CMakeLists.txt`, `test/test/LuxirTest.cpp`, `docs/features.md`, new includes of excluded headers from kept files; `lx sync bump <ref>` moves the pin, updates `sync/upstream.env` (commit, version, date, image key), runs `lx sync ports`.
- `report.py` functions: `classify(paths, exclusions) -> dict[str, list[str]]`, `new_coupling(root, old, new, excluded_headers) -> list[(file, header)]`.

- [ ] **Step 1:** Failing unittests on a synthetic two-commit git repo: `test_added_src_file_reported_as_compiled`, `test_excluded_file_change_reported_as_excluded`, `test_new_include_of_excluded_header_flagged`, `test_cmake_change_reported`.
- [ ] **Step 2:** Implement -> PASS; run `lx sync report` against real upstream -> prints "0 commits behind" at the pin.
- [ ] **Step 3:** Commit `feat: upstream drift report and bump`.

### Task 8: Agent docs, skills, coverage backlog

**Files:**
- Create: `AGENTS.md`, `CLAUDE.md`, `.agent/skills/{upstream-sync,expose-upstream-feature,build-and-test,writing-tests,upstream-coupling}/SKILL.md`, `.claude/skills` (symlink -> `../.agent/skills`), `docs/architecture.md`, `docs/testing.md`, `docs/upstream-sync.md`, `sync/coverage.md`
- Modify: `tools/drift/check.py` (+ test `test_agents_md_commands_exist`: every `tools/lx <cmd>` in AGENTS.md and skills is a real subcommand; every path linked exists)

**Interfaces:**
- Skill frontmatter: `name`, `description` (when-to-use, third person). Each skill: when to use, exact commands, decision rules, definition of done, pitfalls.
- `sync/coverage.md`: table `capability | upstream ref (docs/features.md section) | status (exposed / via-json / missing / out-of-scope) | test`.

- [ ] **Step 1:** Drift test for doc commands -> FAIL; implement -> PASS.
- [ ] **Step 2:** Write docs and skills; `tools/lx check` -> PASS.
- [ ] **Step 3:** Commit `docs: agent guide, skills, coverage backlog`.

### Task 9: CI workflows

**Files:**
- Create: `.github/workflows/ci.yml`, `.github/workflows/full.yml`, `.github/workflows/upstream-watch.yml`

**Interfaces:**
- `ci.yml` (PR, push main): job `drift` (`tools/lx check`, unittests); job `build-test` in container `ghcr.io/luxir-search/luxir-dev:${DEV_IMAGE_KEY}-amd64` (read from `sync/upstream.env` in a setup step), submodules recursive, ccache via actions/cache key `ccache-dev-<key>-<sha>` restore-prefix, runs `lx build dev`, `lx test api`, `lx test golden`, `lx test examples`; job `parity` matrix shard 1..2 `lx test parity --shard i/2`. Summary appends `lx check` counts.
- `full.yml` (nightly cron, `full-ci` label): asan build + api/golden/parity; release build; vcpkg-consumer build with vcpkg binary cache (`x-gha`).
- `upstream-watch.yml` (daily cron, dispatch): `lx sync status`; if behind, create or update issue titled `upstream drift` with `lx sync report` body (gh CLI, `issues: write`).

- [ ] **Step 1:** Validate: `docker run --rm -v "$PWD:/repo" -w /repo rhysd/actionlint:latest` -> no findings.
- [ ] **Step 2:** Commit `ci: PR, nightly full, upstream watch`.
