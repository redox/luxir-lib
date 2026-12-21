---
name: writing-tests
description: Chooses the right luxir-lib test layer and writes the failing test before the code. Use before any change to src/, include/, shims/, cmake/ or tools/, and when adding a golden case, an API test, a drift check or a parity exclusion.
---

# Writing tests

Write the test first, run it, and watch it fail for the reason you expect. Only then
write the code. A test that passes before the change proves nothing.

## Which layer

| Change | Test | Where |
|---|---|---|
| public API behavior | gtest against `<luxir_lib/...>` only | `tests/api/*.cpp` |
| engine wiring, shims, upstream internals | gtest that may include upstream headers | `tests/api/internal/*.cpp` |
| a search or update feature through JSON | a golden case | `tests/golden/cases/<name>/` |
| the carve or a shim breaking upstream behavior | the parity suite (upstream's tests) | nothing to write: run it |
| repository rules, sync tooling | Python unittest | `tools/drift/test_check.py`, `tools/sync/test_*.py` |
| packaging | `tools/lx test install` | `examples/vcpkg-consumer` |

## API tests

- One behavior per test, named for it (`SearchMissingCollectionThrows`).
- Real engine, no mocks: `Engine::open({})` (in memory) or `Engine::open({.data_dir = dir.path})`
  with `luxir_lib::test::TestDir` (`tests/api/TestDir.h`), which removes the directory.
- Ask for counts explicitly: `"count_limit":-1` (upstream does not count by default).
- Errors: assert `Error::kind()` and, when it is part of the contract, `Error::code()`.
- Print the response on failure: `EXPECT_EQ(r.found, 2) << r.json;`.
- Concurrency claims get a test with real threads (see `ConcurrentUpdateAndSearch`).

## Golden cases

`docs.ndjson` + `request.json` (+ `schema.json`, `ignore.json`). Generate `expected.json`
with `LUXIR_LIB_GOLDEN_UPDATE=1 tools/lx test golden`, then review it line by line: update
mode records whatever the engine answers, right or wrong. Ignore volatile values with JSON
pointers in `ignore.json` (`/docs/*/_score_`), not by loosening the runner.

## Drift and tooling tests

`tools/drift/test_check.py` builds a fake checkout with a git upstream (`Tree`); add a
failing case for the new rule, then the rule in `tools/drift/check.py` and its entry in
`CHECKS`. Keep non-ASCII test data as `\u` escapes.

## Parity

Never edit upstream tests. A failing parity test is evidence: run it alone, find whether
luxir-lib caused it. Only a test that needs a transport is excluded
(`sync/exclude-tests.txt`), only a proven timing flake is filtered (`sync/flaky-tests.txt`).

## Definition of done

The new test failed first, for the expected reason; it passes now; the suites from
AGENTS.md "Definition of done" pass.
