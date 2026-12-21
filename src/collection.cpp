#include "luxir_lib/collection.h"

#include <functional>
#include <future>
#include <memory_resource>

#include "internal.h"
#include "luxir/api/build.h"
#include "luxir/api/luxir_types.hpp"
#include "luxir/search/SearchEngine.h"
#include "luxir/search/SearchRequest.h"
#include "luxir/server/DocRequests.h"
#include "luxir/server/JsonRequest.h"
#include "luxir/server/JsonResponse.h"
#include "luxir/server/LuxirNode.h"
#include "luxir/server/UpdateSubmission.h"
#include "luxir/util/ApiError.h"
#include "luxir/util/proto.h"

namespace luxir_lib {
namespace {

namespace api = luxir::api;

[[noreturn]] void throwApiError(const api::Error& e) {
  throw Error((ErrorKind)e.kind, std::string(e.code), std::string(e.message));
}

std::string jsonString(std::string_view s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          static const char* hex = "0123456789abcdef";
          out += "\\u00";
          out += hex[c >> 4];
          out += hex[c & 15];
        } else {
          out += (char)c;
        }
    }
  }
  return out + "\"";
}

// Base-from-member: the request view must exist before luxir::SearchRequest borrows
// it (same pattern as upstream test/test/LocalReq.h).
struct RequestViewHolder {
  api::SearchRequest view;
};

// An in-process search: collects every response; done() frees the arenas. Mirrors
// upstream's LocalReq (test/test/LocalReq.h), which is how upstream runs searches
// without a transport.
class LibSearch final : private RequestViewHolder, public luxir::SearchRequest {
public:
  luxir::ArenaResource mr;
  std::vector<luxir::SearchResponse*> responses;

  LibSearch(luxir::SearchEngine& engine, google::protobuf::Arena& arena)
    : luxir::SearchRequest(engine, this->view, arena), mr(&arena) {}

  api::SearchRequest& request() { return view; }

  ReplyStatus reply(luxir::SearchResponse& response) override {
    responses.push_back(&response);  // retained until done()
    return ReplyStatus::OK;
  }
  void replyCallback(luxir::SearchResponse& response) override { (void)response; }

  void done() override {
    rootCalc.reset();  // calculators reference op state in the arena
    for (auto* r : responses) {
      if (&r->arena != &this->luxir::SearchRequest::arena) luxir::releaseArena(&r->arena);
    }
    luxir::releaseArena(&this->luxir::SearchRequest::arena);
  }
};

using BuildRequest = std::function<void(api::SearchRequest&, std::pmr::memory_resource&)>;

SearchResult runSearch(luxir::LuxirNode& node, const std::string& collection, const BuildRequest& build) {
  auto& engine = node.getSearchEngine();
  auto* arena = luxir::createArena();
  auto* req = luxir::arenaCreate<LibSearch>(*arena, engine, *arena);
  struct Release {
    LibSearch* req;
    ~Release() { req->done(); }
  } release{req};

  try {
    build(req->request(), req->mr);
    req->request().collection = api::build::arenaStr(req->mr, collection);
    engine.submit(*req, 0);
  } catch (...) {
    rethrowAsError(ErrorKind::INVALID_REQUEST);
  }
  if (req->responses.empty()) throw Error(ErrorKind::INTERNAL, "internal", "search produced no response");

  SearchResult out;
  bool shorthand = req->request().json_shorthand;
  for (auto* r : req->responses) {
    if (r->proto.error) throwApiError(*r->proto.error);
    if (!out.json.empty()) out.json += '\n';
    out.json += luxir::renderSearchResponseBody(r->proto, shorthand);
  }
  const auto& first = req->responses.front()->proto;
  for (const auto& [name, val] : first.ops) {
    if (name != "q") continue;
    if (const auto* docs = std::get_if<api::DocList>(&val->kind); docs && docs->found) out.found = *docs->found;
  }
  return out;
}

}  // namespace

UpdateResult Collection::update(std::string_view update_json) {
  NodeRef node(*state_);
  std::shared_ptr<luxir::UpdateResult> completion;
  try {
    auto submission = std::make_unique<luxir::UpdateSubmission>();
    submission->parseJson(update_json);
    submission->request.collection = api::build::arenaStr(submission->arena, name_);
    auto promise = std::make_shared<std::promise<std::shared_ptr<luxir::UpdateResult>>>();
    auto future = promise->get_future();
    luxir::submitUpdate(*node, std::move(submission),
                        [promise](std::shared_ptr<luxir::UpdateResult> r) { promise->set_value(std::move(r)); });
    completion = future.get();
  } catch (...) {
    rethrowAsError(ErrorKind::INVALID_REQUEST);
  }
  if (!completion) throw Error(ErrorKind::INTERNAL, "internal", "update completed without a result");
  const auto& rsp = completion->response;
  if (rsp.error) throwApiError(*rsp.error);

  UpdateResult out;
  out.ok = rsp.status == api::UpdateResponse::Status::OK;
  out.total_errors = rsp.total_errors;
  for (auto id : rsp.ids) out.ids.emplace_back(id);
  if (!rsp.commit.empty()) out.commit = std::string(rsp.commit);
  api::write_json(rsp, out.json);
  return out;
}

UpdateResult Collection::add(std::string_view docs_json_array) {
  std::string body = "{\"docs\":";
  body += docs_json_array;
  body += '}';
  return update(body);
}

UpdateResult Collection::remove(std::span<const std::string> ids) {
  std::string body = "{\"delete_ids\":[";
  for (size_t i = 0; i < ids.size(); i++) {
    if (i) body += ',';
    body += jsonString(ids[i]);
  }
  body += "]}";
  return update(body);
}

CommitInfo Collection::commit() {
  auto r = update(R"({"commit":{}})");
  return CommitInfo{r.commit.value_or(std::string())};
}

SearchResult Collection::search(std::string_view search_json) {
  NodeRef node(*state_);
  return runSearch(*node, name_, [&](api::SearchRequest& req, std::pmr::memory_resource& mr) {
    luxir::parseQueryRequest(search_json, req, mr);
  });
}

SearchResult Collection::get(std::span<const std::string> ids) {
  NodeRef node(*state_);
  std::vector<std::string_view> views(ids.begin(), ids.end());
  return runSearch(*node, name_, [&](api::SearchRequest& req, std::pmr::memory_resource& mr) {
    api::GetRequest get;
    get.ids = views;
    luxir::getAsSearch(get, req, mr);
  });
}

}  // namespace luxir_lib
