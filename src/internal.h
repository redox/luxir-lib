// luxir-lib internals shared by src/*.cpp. Not installed.
#pragma once

#include <memory>
#include <shared_mutex>

#include "luxir_lib/error.h"

namespace luxir {
class LuxirNode;
}

namespace luxir_lib {

// Owned by the Engine and shared with its Collection handles. ~Engine closes the
// node; a handle used afterwards throws UNAVAILABLE instead of crashing.
struct EngineState {
  std::shared_mutex mutex;  // shared: an operation in flight; unique: closing
  std::unique_ptr<luxir::LuxirNode> node;
  ~EngineState();
};

// Holds the engine open for one operation.
class NodeRef {
public:
  explicit NodeRef(EngineState& state);
  luxir::LuxirNode& operator*() const { return *node_; }
  luxir::LuxirNode* operator->() const { return node_; }

private:
  std::shared_lock<std::shared_mutex> lock_;
  luxir::LuxirNode* node_;
};

// Call inside a catch block: rethrows the in-flight exception as luxir_lib::Error,
// classified with upstream's classifyException (fallback kind when unclassified).
[[noreturn]] void rethrowAsError(ErrorKind fallback);

}  // namespace luxir_lib
