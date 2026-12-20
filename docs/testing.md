# Testing

Most luxir-lib work is driven by tests passing in CI, so each layer answers one question.

| Layer | Question | Run | Where |
|---|---|---|---|
| drift | Are the repository's rules intact (pin, exclusions, mirrors, ports, ASCII, docs)? | `tools/lx check` | `tools/drift`, `tools/sync` |
| api | Does the public API behave as documented? | `tools/lx test api` | `tests/api/` |
| golden | Do requests produce the expected responses end to end? | `tools/lx test golden` | `tests/golden/cases/` |
| parity | Does upstream's own test suite still pass on our build of the engine? | `tools/lx test parity` | upstream `test/`, `tests/parity/` |
| asan | Is the API memory-safe? | `tools/lx test api --preset asan` | same as api |
| examples | Does the example program work? | `tools/lx test examples` | `examples/basic` |
| install | Can a consumer build against the installed package? | `tools/lx test install` | `examples/vcpkg-consumer` |

## api

gtest, real engine, no mocks. Files directly in `tests/api/` include only
`<luxir_lib/...>`: they are what a consumer can write, and the drift check rejects
upstream includes there. `tests/api/internal/` tests engine wiring and shims and may
include upstream headers.

## golden

One directory per case: `docs.ndjson` is indexed into an in-memory collection, then
`request.json` is searched and the response compared with `expected.json` after sorting
keys and removing ignored JSON pointers. A mismatch prints the first differing pointer
and both values. [tests/golden/README.md](../tests/golden/README.md) has the format and
update mode.

## parity

Upstream's `luxir_test`, carved by `sync/exclude-tests.txt` (tests that need the gRPC or
HTTP server, separate upstream executables), with `ParityMain.cpp` generated from
upstream's `LuxirTest.cpp` minus the gRPC test server. About 5,300 tests run, in about
15 minutes; tests that need an S3 server or special hardware skip themselves.
`sync/flaky-tests.txt` lists the timing-sensitive tests filtered out on shared CPUs.
[tests/parity/support/README.md](../tests/parity/support/README.md) has the details.

`tools/lx check` prints `parity: files included N/M, excluded K`; the excluded count
should only go down over time.

## asan

`--preset asan` builds with AddressSanitizer and LeakSanitizer. Suppressions live in
`tests/sanitizers/lsan.supp`, each for one third-party frame with its reason.

## CI

`ci.yml` runs on every pull request and push to main: `check`, then `api`, `golden`
and `examples` on the dev preset, and `parity` in two shards. `full.yml` runs nightly
and on pull requests labeled `full-ci`: the asan build with api, golden and parity
(four shards), the release build, `install`, and the vcpkg port built in manifest mode
by `examples/vcpkg-consumer`. `upstream-watch.yml` opens an `upstream drift` issue when
the pin falls behind. Every job goes through `tools/lx`, so a CI failure reproduces
locally with the same command; ccache is restored per preset and image key.
