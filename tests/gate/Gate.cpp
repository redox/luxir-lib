// Feasibility gate: build an index with no LuxirNode (IndexWriter on a one-slot arena,
// as in the design's spike 5.2), force-merge it to one segment with vector overlays,
// then run a text query and a kNN query offline against the segment's scorers.
#include "gate.h"

#include <omp.h>
#include <oneapi/tbb/task_arena.h>

#include <cmath>
#include <cstdio>
#include <exception>
#include <format>
#include <memory>
#include <memory_resource>
#include <string>

#include "luxir/api/build.h"
#include "luxir/index/CommitSnapshot.h"
#include "luxir/index/CommitSnapshotRegistry.h"
#include "luxir/index/IndexWriter.h"
#include "luxir/plugin/Plugin.h"
#include "luxir/query/ParseContext.h"
#include "luxir/query/ParseView.h"
#include "luxir/query/ProtobufQueryParser.h"
#include "luxir/query/Query.h"
#include "luxir/schema/Schema.h"
#include "luxir/search/IndexReader.h"
#include "luxir/server/ProtoUpdateMessage.h"
#include "luxir/store/Directory.h"
#include "luxir/store/IncarnationState.h"
#include "luxir/util/MemPool.h"
#include "luxir/util/thread.h"

using namespace luxir;

namespace {

constexpr int DOCS = 9000;  // above the 8192 vectors under which kNN always scans exactly
constexpr int DIMS = 8;

class Blocking : public ProtoUpdateMessage {
public:
  Blocker blocker;
  std::string error;
  explicit Blocking(const RequestProto* req) : ProtoUpdateMessage(req) {}
  void done(IndexWriter&) override {
    if (result.errored()) error = result.info().code + ": " + result.info().message;
    blocker.notify();
  }
};

std::string_view arenaCopy(std::pmr::memory_resource& mr, const std::string& s) {
  return api::build::arenaStr(mr, s);
}

std::string vector(int i) {
  std::string out = "[";
  for (int d = 0; d < DIMS; d++) {
    double v = d == i % DIMS ? 1.0 : 0.01 * (double)((i * 7 + d * 3) % 5);
    out += std::format("{}{}", d ? "," : "", v);
  }
  return out + "]";
}

std::string updateJson() {
  std::string out = R"({"docs":[)";
  for (int i = 0; i < DOCS; i++) {
    out += std::format(R"({}{{"body_t":"{} number {}","n_i":{},"vec":{}}})", i ? "," : "", i % 10 == 0 ? "round" : "plain", i,
                       i, vector(i));
  }
  return out + R"(],"commit":{"max_segments":1,"build_aux_indexes":["*"]}})";
}

int64_t countHits(const std::shared_ptr<IndexReader>& reader, const std::string& json) {
  MemPool pool;
  google::protobuf::Arena arena;
  std::pmr::monotonic_buffer_resource mr;
  auto* wire = api::build::allocMessage<api::Query>(mr);
  std::string error;
  if (!api::read_json(*wire, arenaCopy(mr, json), mr, &error)) throw std::runtime_error("query: " + error);
  auto schema = reader->schema();
  auto viewReader = reader;
  ParseView view(*schema, nullptr, &viewReader, nullptr);
  ParseContext context(pool, *schema, arena, CoerceContext{}, "q", nullptr, &view);
  Query* query = ProtobufQueryParser(context).parse(*wire);
  if (query == nullptr) throw std::runtime_error("query lowered to null: " + json);
  Query::Context ctx(pool, *reader);
  auto* weight = query->createWeight(ctx, Query::NEED_SCORES);
  // Whole-index work (kNN runs its vector search here), synchronously: no fanout.
  std::unique_ptr<Query::Weight::PreparedWeight> prepared;
  if (weight->needsPrepare()) {
    Query::Weight::PrepareContext prepareContext(*reader, {}, nullptr, nullptr);
    prepared = weight->prepare(prepareContext);
  }
  auto& segment = ctx.topReader.segments()[0];
  auto* scorer = prepared ? prepared->createScorer(pool, segment) : weight->createScorer(pool, segment);
  int64_t hits = 0;
  if (scorer == nullptr) return hits;
  for (int32_t d = scorer->next(); d != PostingsReader::END; d = scorer->next()) {
    if (!std::isfinite(scorer->score())) throw std::runtime_error("non-finite score");
    hits++;
  }
  return hits;
}

std::string run() {
  omp_set_num_threads(1);
  initPlugins(addConfiguredPlugins);
  std::pmr::monotonic_buffer_resource mr;
  auto* def = api::build::allocMessage<api::SchemaDef>(mr);
  std::string error;
  std::string schemaJson = std::format(
      R"({{"fields":{{"body_t":{{"type":"text"}},"n_i":{{"type":"int"}},"vec":{{"type":"vector","dims":{},"metric":"cosine"}}}}}})", DIMS);
  if (!api::read_json(*def, arenaCopy(mr, schemaJson), mr, &error)) throw std::runtime_error("schema: " + error);
  auto* request = api::build::allocMessage<api::UpdateRequest>(mr);
  if (!api::read_json(*request, arenaCopy(mr, updateJson()), mr, &error)) throw std::runtime_error("update: " + error);

  RAMDir dir;
  IncarnationState::create(dir);
  CommitSnapshotRegistry snapshots(dir);
  {
    oneapi::tbb::task_arena arena(1, 1);
    arena.initialize();
    std::unique_ptr<IndexWriter> iw;
    arena.execute([&] { iw = std::make_unique<IndexWriter>(snapshots, Schema::fromProto(*def), nullptr, 10, std::string{}, &arena); });
    // The message's Blocker is a flow graph bound to the arena it is constructed in:
    // construct it inside the writer's arena, or wait() runs another arena's tasks.
    bool submitted = false;
    std::string updateError;
    arena.execute([&] {
      Blocking msg(request);
      submitted = iw->submitUpdate(&msg);
      if (submitted) msg.blocker.wait();
      updateError = msg.error;
    });
    arena.execute([&] { iw.reset(); });
    if (!submitted) throw std::runtime_error("update not admitted");
    if (!updateError.empty()) throw std::runtime_error("update: " + updateError);
  }
  auto reader = std::make_shared<IndexReader>(dir);
  if (reader->segments().size() != 1) throw std::runtime_error(std::format("{} segments", reader->segments().size()));
  auto text = countHits(reader, R"({"match":{"body_t":"round"}})");
  auto knn = countHits(reader, std::format(R"({{"knn":{{"field":"vec","query":{},"k":10}}}})", vector(3)));
  return std::format("docs={} text_hits={} knn_hits={}", reader->maxDoc(), text, knn);
}

}  // namespace

extern "C" int luxir_gate_run(char* message, unsigned long length) {
  int rc = 0;
  std::string out;
  try {
    out = run();
  } catch (const std::exception& e) {
    out = std::string("error: ") + e.what();
    rc = 1;
  } catch (...) {
    out = "error: unknown exception";
    rc = 1;
  }
  std::snprintf(message, length, "%s", out.c_str());
  return rc;
}
