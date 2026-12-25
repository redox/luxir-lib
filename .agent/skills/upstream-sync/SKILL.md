---
name: upstream-sync
description: Moves luxir-lib's upstream pin forward and makes everything pass again. Use when upstream luxir has new commits (tools/lx sync status shows commits behind, the upstream-watch CI issue fired, or a release was tagged), or when asked to "sync", "pull upstream" or "bump luxir".
---

# Upstream sync

Goal: `upstream/` at a newer upstream commit, every suite green, nothing in `upstream/`
modified, and the new upstream capabilities recorded in `sync/coverage.md`.

## Steps

1. **Measure.** `tools/lx sync status`. Pick the target: `origin/main` by default, a tag
   for a release sync. Large gaps (hundreds of commits) are fine; do not split them unless
   the build breaks in ways you cannot attribute.
2. **Read the drift before moving.** `tools/lx sync report REF > /tmp/drift.md` and read it.
   Its sections tell you where the work is:
   - *Engine sources that would be compiled*: new and changed files we build. New files
     are compiled automatically; changed headers of shimmed files matter (step 5).
   - *Excluded engine sources*: changes to transports. Usually nothing to do, but if an
     excluded file's header changed, the shim implementing it must follow.
   - *Build, protos and dependencies*: `deps/vcpkg.json` changes mean `vcpkg.json` changes
     (step 4); CMake changes can break the hook (`cmake/LuxirLibHook.cmake`).
   - *Files luxir-lib mirrors*: regenerate them (step 4).
   - *New includes of excluded headers*: a kept file now depends on a transport. That is
     a coupling decision ([upstream-coupling](../upstream-coupling/SKILL.md)).
   - *Feature docs*: new capabilities for `sync/coverage.md` (step 8).
3. **Bump.** `tools/lx sync bump REF`. It moves the submodule, rewrites
   `sync/upstream.env` (commit, version, date, dev image key), carries the version into
   `vcpkg.json` and the port, and refreshes `vcpkg/ports/`. It stages nothing.
4. **Make `tools/lx check` pass.** It names each problem:
   - stale exclusion (file gone upstream): remove the entry, or point it at the renamed file;
   - stale mirror: `python3 tests/parity/support/gen_parity_main.py`; if an edit no longer
     matches, update its `EDITS` list to the new upstream text;
   - dependency drift: mirror `upstream/deps/vcpkg.json` changes into `vcpkg.json` (minus
     `sync/deps-dropped.txt`), then make `vcpkg/ports/luxir-lib/vcpkg.json` match;
   - flaky entry no longer names a test: remove it.
5. **Build.** `tools/lx image pull` if the image key changed, then `tools/lx build`.
   Compile or link errors in the engine are either a shim out of date (an excluded
   file's header changed: update `shims/` to the new declarations) or new coupling
   (step 2). Never edit `upstream/`.
6. **Test everything.** `tools/lx test all` (api, golden, examples, parity, install), and
   `tools/lx test api --preset asan`, `tools/lx test capi --preset asan` and
   `tools/lx test capi-consumer` (the C ABI drives upstream's writer and readers
   directly, so internal API changes surface there first). Triage:
   - api/golden failures: upstream changed behavior or a JSON format. If the new behavior
     is intended upstream (check the commit), update the expectation; golden cases with
     `LUXIR_LIB_GOLDEN_UPDATE=1 tools/lx test golden`, then review every changed
     `expected.json` line against the upstream commit.
   - parity failures: run the test alone (`tools/lx test parity -- --gtest_filter=Suite.name`).
     Fails deterministically: our carve or a shim broke it, fix our side. Needs a
     transport: add its file to `sync/exclude-tests.txt` with the reason. Timing-flaky
     (passes alone, fails under load): `sync/flaky-tests.txt` with the evidence.
7. **Review exclusions.** Every exclusion should still be needed. A test file excluded for
   a transport that no longer uses one goes back in.
8. **Coverage.** For each new capability in the report's feature-docs section, add or
   update a row in `sync/coverage.md` (usually `via-json`, with a golden case if it is
   cheap). Missing ones become work for [expose-upstream-feature](../expose-upstream-feature/SKILL.md).
9. **Commit** in one commit: `sync: upstream <old7>..<new7> (v<version>)`, the body
   summarizing the report and each fix. Include `upstream`, `sync/`, `vcpkg*`, and any
   shim, test or doc changes. A pin move changes `luxir_version()`, and an index file
   opens only with the engine version that built it: the commit body and the next
   release's notes say that every C ABI index must be rebuilt
   ([docs/c-abi.md](../../../docs/c-abi.md)). That release is tagged
   `v<UPSTREAM_VERSION>`, or `v<UPSTREAM_VERSION>-<n>` when the version is already released.

## Definition of done

- `git -C upstream status` clean and at the new pin; `tools/lx check` prints `drift: OK`;
- `tools/lx test all`, `tools/lx test api --preset asan`, `tools/lx test capi --preset asan`
  and `tools/lx test capi-consumer` pass;
- no new patch (`PATCH_BUDGET=0`), every new exclusion has a reason that names the transport
  or excluded file it needs;
- `sync/coverage.md` updated for new features.

## Pitfalls

- Reading the report after the bump loses nothing (`tools/lx sync report OLD NEW --no-fetch`),
  but read it before fixing: it explains most build failures.
- A test excluded or marked flaky to make the suite green without understanding why is a
  regression hidden, not a fix. Prove the cause first.
- Upstream renames files often. A rename shows as `R old -> new`; update exclusions to the
  new path rather than deleting them.
- The bump changes the dev image key when upstream's dependencies change. Old build
  directories may need `rm -rf build/<preset>` after the image moves.
