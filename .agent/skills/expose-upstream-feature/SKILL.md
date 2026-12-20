---
name: expose-upstream-feature
description: Makes an upstream luxir capability usable through luxir-lib's public API, test first. Use when sync/coverage.md lists a capability as missing, when a consumer (docs/consumers/) needs something the facade lacks, or when asked to "add", "expose" or "support" an engine feature in luxir-lib.
---

# Expose an upstream feature

The facade passes upstream's JSON request and response formats through, so most engine
features (query types, facets, vectors, geo, sorting, nested docs) already work: they are
`via-json`. Exposing means one of:

1. **Prove a `via-json` feature works**: add a golden case. Cheapest, and the default.
2. **Add API for an operation the facade cannot express**: collection admin, schema
   reads, stats, streaming ingest, storage backends. New methods on `Engine` or
   `Collection`.
3. **Add a typed convenience** over JSON, only when a consumer needs it, never speculatively.

## Steps

1. Find the feature upstream: `upstream/docs/features.md`, the guide page it links,
   the upstream tests that exercise it (`grep -rl` in `upstream/test/basic_tests`), and the
   in-process entry point (`upstream/src/luxir/server/` for node-level operations,
   `search/` for queries). The HTTP handler in `server/HttpServer.cpp` shows how upstream
   maps a request onto the engine: read it, call the same engine functions, never the
   transport.
2. Write the test first and watch it fail:
   - JSON feature: `tests/golden/cases/<name>/` with `docs.ndjson`, `request.json`, optional
     `schema.json`; run `LUXIR_LIB_GOLDEN_UPDATE=1 tools/lx test golden -- --gtest_filter='*/<name>'`,
     then read `expected.json` and check it against the upstream docs by hand;
   - new API: a test in `tests/api/` using only `<luxir_lib/...>` ([writing-tests](../writing-tests/SKILL.md)).
3. Implement in `include/luxir_lib/` and `src/`:
   - keep the public headers free of upstream headers (consumers get only `include/luxir_lib/`);
   - take and return JSON in upstream's format where upstream has one, so the API tracks
     upstream for free;
   - map failures through `rethrowAsError` (`src/internal.h`), which classifies with upstream's
     `classifyException`;
   - hold a `NodeRef` for the duration of any call into the node (it keeps the engine open).
4. `tools/lx test api`, `tools/lx test golden`, `tools/lx test api --preset asan`, `tools/lx check`.
5. Update the row in `sync/coverage.md` (status `exposed` or `via-json`, and the test).
6. Commit `feat: <capability>`.

## Decision rules

- Prefer JSON passthrough to typed structs: a typed wrapper must be updated on every
  upstream format change, JSON does not.
- A feature that needs a network transport (replication follower, HTTP-only endpoints) is
  out of scope: mark it so in `sync/coverage.md`.
- A feature that needs an excluded file: see [upstream-coupling](../upstream-coupling/SKILL.md).
- ABI: the public API is C++ today. Do not add a C ABI ad hoc; that is a design change
  (see `docs/consumers/ducklake-search.md`).

## Definition of done

The test failed before the change and passes after; asan passes; `sync/coverage.md`
row updated; public headers include no upstream header (`tools/lx check` enforces it
for `tests/api`).
