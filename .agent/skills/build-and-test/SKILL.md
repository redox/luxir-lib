---
name: build-and-test
description: Builds luxir-lib and runs its test suites through tools/lx, and reads their failures. Use whenever code, CMake or the pin changes and something must be compiled or verified, or when a build or test fails and needs diagnosing.
---

# Build and test

## Commands

```bash
tools/lx check                      # host, seconds: drift checks + tooling unit tests
tools/lx build                      # dev preset (debug); also: release, asan, package
tools/lx test api                   # public API (gtest binary, args after --)
tools/lx test api -- --gtest_filter='CollectionTest.*'
tools/lx test api --preset asan     # same suite under AddressSanitizer
tools/lx test golden                # data-driven cases (tests/golden/README.md)
tools/lx test examples              # examples/basic must print "found: 2"
tools/lx test parity                # upstream's engine tests (~15 min), sharding: --shard 2/4
tools/lx test install               # package preset -> install -> build examples/vcpkg-consumer
tools/lx test capi                  # the C ABI suite (tests/capi), plain C
tools/lx test capi -- test_search   # only the tests whose name contains test_search
tools/lx test capi --preset asan    # same suite under AddressSanitizer
tools/lx test capi-consumer         # prelinked libluxir_c.a, installed, linked by clang
tools/lx dist                       # capi-consumer, then the release tarball + SHA-256
tools/lx test all                   # every suite above but capi-consumer
tools/lx shell                      # a shell in the dev image (build/<preset>/bin/...)
```

Presets map to upstream's container presets: `dev` = container-debug, `release` =
container-release, `asan` = container-asan, `package` = container-debug with
`LUXIR_LIB_TESTS=OFF LUXIR_JEMALLOC=OFF` (what the vcpkg port builds). Each has its own
build directory `build/<preset>/` and log `build/<preset>.log`. `dist` is the release
build for the C archive (PIC runtime and dependencies from `tools/pic`, cached under the
luxir-lib cache dir; the first run takes hours).

On a Mac, `macos-dist` builds natively instead of in the image: `tools/lx setup` once
(Homebrew GCC 16, vcpkg at `LX_VCPKG_ROOT`, `~/vcpkg` or `/opt/vcpkg` on upstream's
baseline), then `tools/lx test capi-consumer --preset macos-dist` or
`tools/lx dist macos-dist`.

## Timing

- A cold build of any preset is about 20 minutes (the engine is ~700 files); incremental
  builds of our code take seconds. A first `parity` build compiles ~380 upstream test
  files (about 30 minutes cold).
- Run cold builds and `parity` in the background. Do not poll; wait for completion.

## Reading failures

- `tools/lx build` prints warnings and the first errors; the full log is
  `build/<preset>.log`. Read it with `grep -n "error:"`, never in full.
- Configure errors: rerun after `rm -rf build/<preset>`. The hook prints `luxir-lib:` lines
  (carved sources, `-march=native` fallback, package contents): check them first.
- Link errors naming `luxir::GRPCServer`, `HttpServer` or `grpc_*` in a test: that file
  needs a transport and belongs in `sync/exclude-tests.txt`. In the engine itself: an
  excluded source is still referenced, see [upstream-coupling](../upstream-coupling/SKILL.md).
- A gtest failure prints the assertion; rerun just that test with `-- --gtest_filter=...`.
- A capi failure prints `file:line: condition` under `FAILED <test>`; rerun it with
  `tools/lx test capi -- <test>`. `capi-consumer` judges by its last line,
  `lx: test capi-consumer OK`; its logs are in `build/capi-consumer/`.
- `check_archive` failures name a global symbol other than `luxir_*`: something linked
  into `luxir_lib_c` escaped localization (see `tools/prelink`).
- ASan reports: a leak in a third-party frame on exiting threads can be suppressed in
  `tests/sanitizers/lsan.supp` with the reason; anything in `src/`, `shims/` or upstream
  code is a real bug.

## Pitfalls

- `tools/lx` re-executes itself inside the dev image; environment variables do not pass
  through except `LUXIR_LIB_GOLDEN_UPDATE`, `LUXIR_LIB_GOLDEN_DIR` and `GTEST_FILTER`.
- The dev image is pinned by `DEV_IMAGE_KEY` in `sync/upstream.env`; `tools/lx image pull`
  after a pin move.
- Never edit `tools/lx` while a `tools/lx` command runs: bash reads the script as it
  goes, and the running command fails with a syntax error.
- On Apple silicon Docker, `-march=native` does not assemble; the hook strips it from host
  build tools automatically (status line `-march=native does not assemble here`).
