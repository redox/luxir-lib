# Parity suite

Upstream's own engine tests, compiled against luxir-lib's build of the engine. A green
parity run means the carve (sync/exclude-src.txt) and shims (shims/) did not break
anything upstream tests.

How it is built (tests/parity/CMakeLists.txt): upstream's `luxir_test` target, with the
files in `sync/exclude-tests.txt` removed and `ParityMain.cpp` added in place of
`test/test/LuxirTest.cpp`. The binary is `build/<preset>/bin/luxir_test`; the CMake
target `luxir_lib_parity_tests` builds it.

Run: `tools/lx test parity` (one suite: `tools/lx test parity -- --gtest_filter='TermQueryTest.*'`,
a CI shard: `tools/lx test parity --shard 2/4`). Upstream's flags work too: `--effort N`.

## ParityMain.cpp is generated

`ParityMain.cpp` mirrors upstream `LuxirTest.cpp` minus the gRPC test server and the
server banner. Never edit it by hand. When `tools/lx check` reports it as a stale mirror,
run `python3 tests/parity/support/gen_parity_main.py`; if an edit no longer matches,
the script names it: update its `EDITS` list.

## Excluding a test file

Only for a test that needs a server transport or an excluded source, never to hide a
failure luxir-lib caused (fix the shim or build instead). Add `path  # reason` to
`sync/exclude-tests.txt`; `tools/lx check` validates it and prints
`parity: files included N/M, excluded K`.
