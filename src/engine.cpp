#include "luxir_lib/engine.h"

#include "luxir_lib/advanced.h"

#include <algorithm>
#include <memory_resource>

#include "internal.h"
#include "luxir/LuxirConfig.h"
#include "luxir/api/luxir_types.hpp"
#include "luxir/plugin/Plugin.h"
#include "luxir/server/Collections.h"
#include "luxir/server/LuxirNode.h"
#include "luxir/store/CollectionId.h"

namespace luxir_lib {

EngineState::~EngineState() = default;

NodeRef::NodeRef(EngineState& state) : lock_(state.mutex), node_(state.node.get()) {
  if (!node_) throw Error(ErrorKind::UNAVAILABLE, "engine_closed", "the luxir_lib::Engine was destroyed");
}

std::unique_ptr<Engine> Engine::open(const EngineOptions& options) {
  try {
    // Process-wide and idempotent, as upstream's main() does before the node.
    luxir::initPlugins(luxir::addConfiguredPlugins);
    luxir::LuxirConfig config;
    if (options.data_dir.empty()) {
      config.store.backend = "ram";
    } else {
      config.store.backend = "fs";
      config.store.data_dir = options.data_dir.string();
    }
    config.max_ram_mb = options.max_ram_mb;
    config.server.workers = options.workers;
    config.read_only = options.read_only;
    auto state = std::make_shared<EngineState>();
    state->node = std::make_unique<luxir::LuxirNode>(config);
    return std::unique_ptr<Engine>(new Engine(std::move(state)));
  } catch (...) {
    rethrowAsError(ErrorKind::FAILED_PRECONDITION);
  }
}

Engine::~Engine() {
  std::unique_lock lock(state_->mutex);  // waits for operations in flight
  state_->node.reset();
}

Collection Engine::collection(std::string_view name) {
  try {
    luxir::Collections::validateName(name);
  } catch (...) {
    rethrowAsError(ErrorKind::INVALID_REQUEST);
  }
  return Collection(state_, std::string(name));
}

Collection Engine::createCollection(std::string_view name, std::string_view schema_json) {
  NodeRef node(*state_);
  try {
    luxir::Collections::validateName(name);
    std::pmr::monotonic_buffer_resource mr;
    luxir::api::SchemaDef schema;
    const luxir::api::SchemaDef* requested = nullptr;
    if (!schema_json.empty()) {
      std::string err;
      if (!luxir::api::read_json(schema, schema_json, mr, &err)) {
        throw luxir::RequestError(err.empty() ? "malformed schema" : err, "invalid_json");
      }
      requested = &schema;
    }
    node->collections().create(luxir::CollectionId::of(name), requested);
  } catch (...) {
    rethrowAsError(ErrorKind::INVALID_REQUEST);
  }
  return Collection(state_, std::string(name));
}

std::vector<std::string> Engine::collections() const {
  NodeRef node(*state_);
  std::vector<std::string> names;
  for (auto& entry : node->collections().entries(luxir::CollectionId::kDefaultTenant)) {
    names.push_back(entry.id.name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

struct EngineAccess {
  static EngineState& state(Engine& e) { return *e.state_; }
};

luxir::LuxirNode& advanced::node(Engine& engine) {
  auto& state = EngineAccess::state(engine);
  if (!state.node) throw Error(ErrorKind::UNAVAILABLE, "engine_closed", "the luxir_lib::Engine was destroyed");
  return *state.node;
}

}  // namespace luxir_lib
