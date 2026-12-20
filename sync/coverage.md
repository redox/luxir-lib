# Coverage: upstream capabilities in luxir-lib

The backlog for the [expose-upstream-feature](../.agent/skills/expose-upstream-feature/SKILL.md)
skill. Sections follow `upstream/docs/features.md`. Status:

- `exposed`: a public API call does it, and a test proves it;
- `via-json`: upstream's JSON request format reaches it through `Collection::update` or
  `Collection::search`; the test column says whether a test proves it (`-` = not yet:
  adding a golden case is the cheap next step);
- `missing`: needs new API (an operation the JSON bodies cannot express);
- `out-of-scope`: needs a network transport or server process.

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
| Scoring, sorting, paging, min_score, named queries | Search and ranking | via-json | `golden/boolean-range` (sort) |
| Match counts (`count_limit`) | Search and ranking | via-json | `CollectionTest.FoundIsOptInLikeUpstream` |
| Field facets | Facets and analytics | via-json | `golden/field-facet` |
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
