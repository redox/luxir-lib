# Coverage: upstream capabilities in luxir-lib

The backlog for the [expose-upstream-feature](../.agent/skills/expose-upstream-feature/SKILL.md)
skill. Sections follow `upstream/docs/features.md`. Status:

- `exposed`: a public API call does it, and a test proves it;
- `via-json`: upstream's JSON request format reaches it through `Collection::update` or
  `Collection::search`; the test column says whether a test proves it (`-` = not yet:
  adding a golden case is the cheap next step);
- `missing`: needs new API (an operation the JSON bodies cannot express);
- `out-of-scope`: needs a network transport or server process.

Test names: `<Suite>.<name>` is a gtest test, `capi/<test>` an `LX_TEST` in `tests/capi`,
`golden/<case>` a golden case; `tools/lx check` verifies that each exists.

Upstream at the pin in `sync/upstream.env`; update rows during each sync.

| Capability | Upstream ref (docs/features.md) | Status | Test |
|---|---|---|---|
| Open an engine on a data directory, or in memory | Operations | exposed | `EngineTest.OpenCreatesDataDir`, `EngineTest.InMemoryEngineWithoutDataDir` |
| Reopen and see committed documents | Operations | exposed | `EngineTest.ReopenSeesCommittedDocs` |
| One writer per data directory | Operations | exposed | `EngineTest.SecondEngineOnSameDirFails` |
| Read-only engine over an existing directory | Operations | exposed | - |
| Create a collection (templates or explicit SchemaDef) | Schema and fields | exposed | `EngineTest.CollectionsListsCreatedCollections` |
| List collections | Operations | exposed | `EngineTest.CollectionsListsCreatedCollections` |
| Delete a collection | Operations | missing | - |
| Read or change a collection's schema | Schema and fields | missing | - |
| Field templates (`_t`, `_i`, `_s`, ...) | Schema and fields | via-json | `golden/basic-match` |
| Nested documents | Schema and fields | via-json | - |
| Field variants, per-field index/column/stored choices | Schema and fields | via-json | - |
| Analyzers, tokenizers, token filters | Text analysis | via-json | - |
| Custom analyzers through plugins | Text analysis | missing | - |
| Field types through plugins | Schema and fields | missing | - |
| Add / overwrite documents by id | Indexing and ingest | exposed | `CollectionTest.AddCommitSearch` |
| Update with inline commit | Indexing and ingest | exposed | `CollectionTest.UpdateWithInlineCommit` |
| Delete by id | Indexing and ingest | exposed | `CollectionTest.RemoveById` |
| Get by id | Indexing and ingest | exposed | `CollectionTest.GetById` |
| Per-document errors reported, not thrown | Indexing and ingest | exposed | `CollectionTest.DocumentErrorsAreReportedNotThrown` |
| Atomic groups (`all_or_none`), `field_map`, `id_mode` | Indexing and ingest | via-json | - |
| Streaming NDJSON ingest (unbounded streams) | Indexing and ingest | missing | - |
| Commit visibility (`commit`, `commit_within_ms`) | Indexing and ingest | exposed | `CollectionTest.UncommittedDocsAreNotVisible` |
| Concurrent update and search | Indexing and ingest | exposed | `CollectionTest.ConcurrentUpdateAndSearch` |
| Query tree: match, term, phrase, boolean, range, fuzzy, prefix, regex | Queries | via-json | `golden/boolean-range` |
| Query expression language | Queries | via-json | `golden/boolean-range` |
| Search box input (`simple_query`): field weights, qualifiers | Queries | via-json | `golden/simple-query-qualifiers` |
| Scoring, sorting, paging, min_score, named queries | Search and ranking | via-json | `golden/boolean-range` (sort) |
| Sort `missing` and multi-value `mode` | Search and ranking | via-json | `golden/sort-missing-mode` |
| Highlighting (`highlight`: tagged fragments or parts) | Search and ranking | via-json | `golden/highlight` |
| Match counts (`count_limit`) | Search and ranking | via-json | `CollectionTest.FoundIsOptInLikeUpstream` |
| Field facets | Facets and analytics | via-json | `golden/field-facet` |
| Composite facets, paged in key order (`after`, `next_after`) | Facets and analytics | via-json | `golden/composite-facet` |
| Mergeable sketch states (`percentile_state`, `cardinality_state`, `*_merge`) | Facets and analytics | via-json | `golden/sketch-states` |
| Range, query and nested facets; metrics; analytics ops | Facets and analytics | via-json | - |
| Vector search (flat, HNSW, IVF; filters) | Vector search | via-json | - |
| Hybrid fusion | Vector search | via-json | - |
| Geo fields and queries | Geo | via-json | - |
| Malformed requests are INVALID_REQUEST | API surfaces | exposed | `CollectionTest.MalformedJsonThrows` |
| Missing collection is NOT_FOUND | API surfaces | exposed | `CollectionTest.SearchMissingCollectionThrows` |
| HTTP/JSON API, gRPC API | API surfaces | out-of-scope | - |
| Stats and metrics | Operations | missing | - |
| Shared filesystem and object storage (S3) backends | Operations | missing | - |
| Replication (follower) | Operations | out-of-scope | `ShimTest.FollowerRefusesToStart` |
| Memory budget (`max_ram_mb`) and worker threads | Operations | exposed | - |
| Direct access to the upstream node | - | exposed (`advanced.h`, unstable; headers not installed) | - |
| C ABI: build one index file from Arrow batches (schema derived, overrides, nulls, slices) | Indexing and ingest | exposed (`luxir.h`) | `capi/test_build_basic`, `capi/test_build_sliced_and_null_input`, `ArrowSchemaTest.MapsEveryType`, `ArrowSchemaTest.OverrideReplacesField` |
| C ABI: build one index from several threads at once (`threads`, `luxir_builder_join`), final merge past the budget | Indexing and ingest | exposed (`luxir.h`) | `capi/test_build_concurrent_adds`, `capi/test_build_join_finish`, `capi/test_build_join_after_the_end`, `capi/test_build_final_merge_may_exceed_the_budget` |
| C ABI: open an index file through a read callback (ranged, tail first) | Operations | exposed (`luxir.h`) | `capi/test_open_info`, `BundleTest.ReadsAreRanged`, `BundleTest.OpenReadsTailFirst`, `capi/test_search_read_failure_is_io_error` |
| C ABI: search top-scored, in doc order, over a doc range, with columns | Search and ranking | exposed (`luxir.h`) | `capi/test_search_top_scored`, `capi/test_search_doc_order_first_n`, `capi/test_search_doc_range_scores_whole_segment`, `capi/test_search_columns`, `capi/test_search_constant_scoring_top_is_first_matches`, `capi/test_search_multi_term_splits_match_whole` |
| C ABI: count matches | Search and ranking | exposed (`luxir.h`) | `capi/test_count_term_and_range` |
| C ABI: query hints (splits by doc range, counts without postings, expands terms) | Search and ranking | exposed (`luxir.h`) | `QueryHintsTest.Splits`, `QueryHintsTest.CountsWithoutPostings`, `QueryHintsTest.ExpandsTerms`, `capi/test_query_hints_through_c` |
| C ABI: kNN on vector columns (IVF, search width) | Vector search | exposed (`luxir.h`) | `capi/test_knn_top_k`, `capi/test_knn_small_index_exact`, `capi/test_knn_ef_search`, `KnnSearchWidthTest.EfSearchSetsNprobe` |
