# Upstream sync

luxir-lib tracks upstream luxir by moving one pin. Nothing in `upstream/` is ever
edited, so a sync is: see what changed, move the pin, fix luxir-lib's side, prove it.
Agents follow the [upstream-sync skill](../.agent/skills/upstream-sync/SKILL.md); this
page describes the tools and the files they maintain.

## State

[sync/upstream.env](../sync/upstream.env) holds the pin: upstream repository, commit,
version (from upstream's `project(Luxir VERSION ...)`), sync date, the dev image key
(computed by upstream's `tools/benchmarks/deps-key.py`), and the patch budget.

| File | Holds |
|---|---|
| `sync/exclude-src.txt` | upstream sources not compiled into the engine, each with a reason |
| `sync/exclude-tests.txt` | upstream test files the parity suite does not compile |
| `sync/flaky-tests.txt` | upstream tests filtered from parity runs (timing on shared CPUs) |
| `sync/deps-dropped.txt` | upstream vcpkg dependencies luxir-lib does not need |
| `sync/coverage.md` | upstream capabilities and how luxir-lib exposes them |

## Tools

- `tools/lx sync status`: how many commits the pin is behind `origin/main`.
- `tools/lx sync report [REF]` (or `OLD NEW`): a markdown report of the drift, sorted by
  what it means here: sources that would be compiled vs excluded, parity tests,
  build and dependency files, files luxir-lib mirrors, feature docs, and kept files that
  newly include excluded headers.
- `tools/lx sync bump REF`: moves the submodule (nested submodules and fetched sources
  too), rewrites `sync/upstream.env`, carries the version into `vcpkg.json` and the port,
  refreshes `vcpkg/ports/`. It commits nothing.
- `tools/lx sync ports`: refreshes `vcpkg/ports/` from `upstream/deps/ports/` alone.
- `tools/lx check`: after a bump, names every exclusion, mirror, port copy, dependency
  or flaky entry the new upstream invalidated.

## Automation

`.github/workflows/upstream-watch.yml` checks the pin daily and opens (or updates) an
issue when it falls behind, with the drift report attached, for an agent to pick up with
the upstream-sync skill.
