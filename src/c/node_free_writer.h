// An IndexWriter with no LuxirNode, for luxir_builder: a task arena with one slot per
// thread that may submit at once and no worker threads, a temporary RAM or filesystem
// directory.
#pragma once

#include <oneapi/tbb/task_arena.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace luxir {
class CommitSnapshotRegistry;
class Directory;
class IndexRamBudget;
class IndexWriter;
struct CommitSnapshot;
namespace api {
struct UpdateRequest;
}
}  // namespace luxir

namespace luxir_c {

class NodeFreeWriter {
  oneapi::tbb::task_arena arena;
  std::filesystem::path tempPath;  // empty: RAM
  std::unique_ptr<luxir::Directory> directory;
  std::unique_ptr<luxir::CommitSnapshotRegistry> snapshots;
  std::unique_ptr<luxir::IndexRamBudget> ramBudget;
  std::unique_ptr<luxir::IndexWriter> writer;

  void run(const luxir::api::UpdateRequest& request);

public:
  // schemaJson: upstream's schema format ({"fields":{...}}). tempDir empty: RAM.
  // threads: how many callers may submit at once (each runs its own batch's work).
  NodeFreeWriter(std::string_view schemaJson, uint32_t memoryBudgetMb, const std::string& tempDir,
                 uint32_t threads = 1);
  ~NodeFreeWriter();
  NodeFreeWriter(const NodeFreeWriter&) = delete;
  NodeFreeWriter& operator=(const NodeFreeWriter&) = delete;

  // Throws Error{LUXIR_E_INVALID_ARGUMENT, first document error} when a document fails.
  void submit(const luxir::api::UpdateRequest& request);
  // Commits one segment with every auxiliary index (vector overlays) built.
  void finish();
  luxir::Directory& dir() { return *directory; }
  std::shared_ptr<const luxir::CommitSnapshot> snapshot();
};

}  // namespace luxir_c
