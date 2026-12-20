# Golden suite

Data-driven end-to-end cases for the public API. Each directory under `cases/` is one
test, `GoldenTest/<case>`, run on a fresh in-memory `luxir_lib::Engine`:

| File            | Required | Meaning                                                              |
|-----------------|----------|----------------------------------------------------------------------|
| `docs.ndjson`   | yes      | One document per line, added to collection `golden`, then committed. |
| `request.json`  | yes      | The search body (upstream SearchRequest JSON).                       |
| `expected.json` | yes      | The expected response, canonical (sorted keys, pretty-printed).      |
| `schema.json`   | no       | An upstream SchemaDef for the collection (default: field templates). |
| `ignore.json`   | no       | Array of JSON pointers removed before comparing (`*` = any element). |

`/took_us` and `/commit` are always ignored. Numbers compare by value.

Run: `tools/lx test golden` (one case: `tools/lx test golden -- --gtest_filter='*/basic-match'`).

Add a case: create the directory with `docs.ndjson` and `request.json`, run
`LUXIR_LIB_GOLDEN_UPDATE=1 tools/lx test golden`, then **review** the generated
`expected.json` before committing: update mode records whatever the engine answers.

A mismatch prints the first differing JSON pointer, both values, and the full actual
response. `LUXIR_LIB_GOLDEN_DIR` points the runner at another case root.
