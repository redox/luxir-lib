// NodeFreeWriter (node_free_writer.h): IndexWriter on an arena of caller slots only.
#include "node_free_writer.h"

#include <omp.h>

#include <atomic>
#include <format>
#include <memory_resource>
#include <unistd.h>

#include "internal.h"

#include "luxir/api/build.h"
#include "luxir/index/CommitSnapshot.h"
#include "luxir/index/CommitSnapshotRegistry.h"
#include "luxir/index/IndexRamBudget.h"
#include "luxir/index/IndexWriter.h"
#include "luxir/plugin/Plugin.h"
#include "luxir/schema/Schema.h"
#include "luxir/server/ProtoUpdateMessage.h"
#include "luxir/store/Directory.h"
#include "luxir/store/FSDirectory.h"
#include "luxir/store/IncarnationState.h"
#include "luxir/util/thread.h"

namespace luxir_c {
namespace {

// Waits for one update. The Blocker is a flow graph bound to the arena it is built in:
// construct the message inside the writer's arena.
class Blocking : public luxir::ProtoUpdateMessage {
public:
  luxir::Blocker blocker;
  std::string error;
  int code = LUXIR_E_INTERNAL;
  explicit Blocking(const RequestProto* req) : ProtoUpdateMessage(req) {}
  void done(luxir::IndexWriter&) override {
    for (const auto& e : docErrors()) {
      if (e.error) {
        error = std::format("document {}: {}", e.index, e.error->message);
        code = LUXIR_E_INVALID_ARGUMENT;
        break;
      }
    }
    if (error.empty() && result.errored()) error = result.info().code + ": " + result.info().message;
    blocker.notify();
  }
};

std::atomic<uint64_t> nextTemp{0};

}  // namespace

NodeFreeWriter::NodeFreeWriter(std::string_view schemaJson, uint32_t memoryBudgetMb, const std::string& tempDir,
                               uint32_t threads) {
  omp_set_num_threads(1);
  luxir::initPlugins(luxir::addConfiguredPlugins);
  std::pmr::monotonic_buffer_resource mr;
  auto* def = luxir::api::build::allocMessage<luxir::api::SchemaDef>(mr);
  std::string error;
  if (!luxir::api::read_json(*def, luxir::api::build::arenaStr(mr, schemaJson), mr, &error))
    throw Error{LUXIR_E_INVALID_ARGUMENT, "schema: " + error};
  std::shared_ptr<luxir::Schema> schema;
  try {
    schema = luxir::Schema::fromProto(*def);
  } catch (const std::exception& e) {
    throw Error{LUXIR_E_INVALID_ARGUMENT, std::string("schema: ") + e.what()};
  }
  if (tempDir.empty()) {
    directory = std::make_unique<luxir::RAMDir>();
  } else {
    tempPath = std::filesystem::path(tempDir) /
               std::format("luxir-build-{}-{}", (long)getpid(), nextTemp.fetch_add(1));
    std::filesystem::create_directories(tempPath);
    directory = std::make_unique<luxir::FSDirectory>(tempPath);
  }
  luxir::IncarnationState::create(*directory);
  snapshots = std::make_unique<luxir::CommitSnapshotRegistry>(*directory);
  ramBudget = std::make_unique<luxir::IndexRamBudget>((int64_t)(memoryBudgetMb ? memoryBudgetMb : 512) << 20);
  // Every slot is reserved for a calling thread, so the arena starts no worker: the
  // update graph's parallel stages run on the threads that are submitting.
  int slots = (int)std::max<uint32_t>(threads, 1);
  arena.initialize(slots, (unsigned)slots);
  arena.execute([&] {
    writer = std::make_unique<luxir::IndexWriter>(*snapshots, schema, ramBudget.get(),
                                                  luxir::LogMergePolicy::DEFAULT_MERGE_FACTOR, std::string{}, &arena);
  });
}

NodeFreeWriter::~NodeFreeWriter() {
  cancelFinish();
  arena.execute([&] { writer.reset(); });
  snapshots.reset();
  directory.reset();
  if (!tempPath.empty()) {
    std::error_code ignored;
    std::filesystem::remove_all(tempPath, ignored);
  }
}

void NodeFreeWriter::run(const luxir::api::UpdateRequest& request) {
  omp_set_num_threads(1);
  bool submitted = false;
  std::string error;
  int code = LUXIR_E_INTERNAL;
  arena.execute([&] {
    Blocking msg(&request);
    submitted = writer->submitUpdate(&msg);
    if (submitted) msg.blocker.wait();
    error = msg.error;
    code = msg.code;
  });
  if (!submitted) throw Error{LUXIR_E_INTERNAL, "update not admitted"};
  if (!error.empty()) throw Error{code, error};
}

void NodeFreeWriter::submit(const luxir::api::UpdateRequest& request) { run(request); }

void NodeFreeWriter::finish() {
  std::pmr::monotonic_buffer_resource mr;
  auto* request = luxir::api::build::allocMessage<luxir::api::UpdateRequest>(mr);
  std::string error;
  std::string_view json = R"({"commit":{"max_segments":1,"build_aux_indexes":["*"]}})";
  if (!luxir::api::read_json(*request, luxir::api::build::arenaStr(mr, json), mr, &error))
    throw Error{LUXIR_E_INTERNAL, "commit: " + error};
  // The budget bounds what ingestion holds between flushes. The final merge into one
  // segment needs workspace that grows with the index (upstream refuses a merge whose
  // serial workspace exceeds the cap), so it runs uncapped.
  ramBudget->setTotalBytes(0);
  struct End {
    NodeFreeWriter* w;
    ~End() { w->cancelFinish(); }  // assisting threads return whether finish succeeded or threw
  } end{this};
  // Open the finish to assisting threads from inside the arena: this thread holds a slot
  // before they take theirs, so options->threads - 1 of them can help.
  arena.execute([&] {
    openFinish();
    run(*request);
  });
}

void NodeFreeWriter::openFinish() {
  {
    const std::lock_guard lock(finishMutex);
    finishOpen = true;
  }
  finishStarted.notify_all();
}

void NodeFreeWriter::cancelFinish() {
  {
    const std::lock_guard lock(finishMutex);
    finishOpen = true;
    if (!finishEnded) {
      finishEnded = true;
      finishDone.release();
    }
  }
  finishStarted.notify_all();
}

void NodeFreeWriter::assist() {
  {
    std::unique_lock lock(finishMutex);
    finishStarted.wait(lock, [&] { return finishOpen; });
    if (finishEnded) return;
  }
  arena.execute([&] {
    oneapi::tbb::task_group_context context;
    oneapi::tbb::detail::d1::wait(finishDone, context);
  });
}

std::shared_ptr<const luxir::CommitSnapshot> NodeFreeWriter::snapshot() {
  auto s = snapshots->snapshot();
  if (!s) throw Error{LUXIR_E_INTERNAL, "no committed snapshot"};
  return s;
}

}  // namespace luxir_c
