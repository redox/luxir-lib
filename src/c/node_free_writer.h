// An IndexWriter with no LuxirNode, for luxir_builder: a task arena with one slot per
// thread that may submit at once and no worker threads, a temporary RAM or filesystem
// directory.
#pragma once

#include <oneapi/tbb/task_arena.h>
#include <oneapi/tbb/task_group.h>

#include <condition_variable>
#include <mutex>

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
  // The finish that assisting threads wait on. Waiting on a wait_context inside the arena
  // runs the arena's tasks meanwhile; it is the primitive tbb::collaborative_call_once's
  // helpers use, which itself runs its functor in an arena of its own.
  std::mutex finishMutex;
  std::condition_variable finishStarted;
  enum class FinishState {
    PENDING,
    RUNNING,  // finish holds an arena slot
    ENDED,    // finishDone released: finish returned or threw, or none will run
  } finishState = FinishState::PENDING;
  oneapi::tbb::detail::d1::wait_context finishDone{1};

  void advanceFinish(FinishState to);  // never back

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
  // Commits one segment with every auxiliary index (vector overlays) built; once.
  void finish();
  // Runs the arena's tasks until finish has committed (flushes and merges are tasks), or
  // returns at once after endFinish. Waits for finish to take its slot first.
  void assist();
  // Releases assisting threads: finish is over, or none will run (no data, or an add failed).
  void endFinish() { advanceFinish(FinishState::ENDED); }
  luxir::Directory& dir() { return *directory; }
  std::shared_ptr<const luxir::CommitSnapshot> snapshot();
};

}  // namespace luxir_c
