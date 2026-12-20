// A collection handle: index documents, commit, search. Requests and responses are
// the upstream luxir JSON formats (upstream/docs/reference), so every upstream
// query/facet/vector feature is reachable without a typed wrapper.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "luxir_lib/error.h"

namespace luxir_lib {

class Engine;
struct EngineState;

struct UpdateResult {
  bool ok = false;                     // status OK: every document indexed
  int64_t total_errors = 0;            // documents rejected (details in json)
  std::vector<std::string> ids;        // returned ids, when the request asked for them
  std::optional<std::string> commit;   // set when the update committed
  std::string json;                    // the full UpdateResponse as JSON
};

struct CommitInfo {
  std::string commit;  // commit id
};

struct SearchResult {
  // Total matches of the root query (`q`, the shorthand form). Counting is opt-in,
  // as upstream: set "count_limit":-1 (exact) or -2 (estimate allowed). -1 when not
  // counted or when the request has no root query (named ops: read them from json).
  int64_t found = -1;
  // The SearchResponse as JSON, exactly as upstream's HTTP API renders it. A
  // streamed request (several responses) yields one JSON object per line.
  std::string json;
};

// Cheap, copyable handle. Thread-safe: any number of threads may update and search one
// collection concurrently. A handle may outlive its Engine: ~Engine waits for calls in
// flight, and every later call throws Error (UNAVAILABLE, code "engine_closed").
class Collection {
public:
  const std::string& name() const noexcept { return name_; }

  // An UpdateRequest body: {"docs":[...], "delete_ids":[...], "commit":{...}, ...}.
  // Throws Error on a malformed request or a refused update; per-document errors
  // are reported in the result (ok == false), not thrown. Creates the collection
  // on first write, like upstream.
  UpdateResult update(std::string_view update_json);
  // Adds or replaces documents: a JSON array of objects.
  UpdateResult add(std::string_view docs_json_array);
  // Deletes documents by id.
  UpdateResult remove(std::span<const std::string> ids);
  // Publishes everything indexed so far to searches.
  CommitInfo commit();

  // A SearchRequest body: {"query":"title_t:dune", "fields":[...], "ops":{...}, ...}.
  // Throws Error (NOT_FOUND for a missing collection, INVALID_REQUEST for a bad body).
  SearchResult search(std::string_view search_json);
  // Fetches documents by id (stored fields).
  SearchResult get(std::span<const std::string> ids);

private:
  friend class Engine;
  Collection(std::shared_ptr<EngineState> state, std::string name)
    : state_(std::move(state)), name_(std::move(name)) {}
  std::shared_ptr<EngineState> state_;
  std::string name_;
};

}  // namespace luxir_lib
