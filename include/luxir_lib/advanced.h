// Escape hatch to the unmodified upstream engine objects, for embedders that need
// more than the JSON API (custom request types, stats, plugins). No stability
// promise: these are upstream internals and change with every upstream sync.
#pragma once

#include "luxir_lib/engine.h"

namespace luxir {
class LuxirNode;
}

namespace luxir_lib::advanced {

// The upstream node behind an engine (collections, search engine, config).
luxir::LuxirNode& node(Engine& engine);

}  // namespace luxir_lib::advanced
