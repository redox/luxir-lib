# shims/

Replacements for symbols of upstream files listed in `sync/exclude-src.txt`.
Rules (see `.agent/skills/upstream-coupling/SKILL.md`):

- Implement exactly the declarations of the unmodified upstream header; never copy
  a header here unless it is a documented header shadow (`shims/include/`).
- Shims are inert or fail loudly with a classified `luxir::ApiError`; they never
  half-implement a transport.
- Every shim has a test in `tests/api/internal/ShimTest.cpp` pinning its behavior.
- On each upstream sync, diff the shimmed header (`tools/lx sync report` lists it).

| Shim | Replaces | Behavior |
|------|----------|----------|
| `ReplicationFollower.cpp` | `upstream/src/luxir/server/ReplicationFollower.cpp` | constructor throws `FAILED_PRECONDITION replication_unsupported`; other members inert |
