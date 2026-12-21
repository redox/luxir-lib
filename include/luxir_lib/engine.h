// The luxir-lib engine: one per data directory (and typically per process).
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "luxir_lib/collection.h"
#include "luxir_lib/error.h"

namespace luxir_lib {

struct EngineOptions {
  // Where collections are stored. Empty: in memory only (lost on destruction).
  std::filesystem::path data_dir;
  // Node-wide RAM budget in MiB: -1 = auto (25% of RAM or cgroup limit), 0 = unlimited.
  int64_t max_ram_mb = -1;
  // Worker threads for indexing, merging and search: 0 = auto.
  int workers = 0;
  // Serve an existing data directory without writing (another process may own it).
  bool read_only = false;
};

struct EngineState;

class Engine {
public:
  // Opens (creating if needed) the data directory. Throws Error, e.g.
  // FAILED_PRECONDITION when another engine holds the directory.
  static std::unique_ptr<Engine> open(const EngineOptions& options);
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Handle to a collection by name. Does not create it: the first update does.
  Collection collection(std::string_view name);
  // Creates a collection now. `schema_json` is an upstream SchemaDef (empty: the
  // built-in field templates). Throws ALREADY_EXISTS if it exists.
  Collection createCollection(std::string_view name, std::string_view schema_json = {});
  // Names of the collections (default tenant), sorted.
  std::vector<std::string> collections() const;

private:
  friend struct EngineAccess;
  explicit Engine(std::shared_ptr<EngineState> state) : state_(std::move(state)) {}
  std::shared_ptr<EngineState> state_;
};

}  // namespace luxir_lib
