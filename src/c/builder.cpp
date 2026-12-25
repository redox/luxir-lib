// luxir_builder_*: Arrow batches to one index file (a bundle, bundle.h), with no LuxirNode.
#include <atomic>
#include <memory_resource>
#include <mutex>
#include <vector>

#include "arrow_rows.h"
#include "arrow_schema.h"
#include "bundle.h"
#include "internal.h"
#include "node_free_writer.h"

#include "luxir/api/build.h"

using namespace luxir_c;

namespace {

constexpr int64_t CHUNK_ROWS = 16384;

// A deep copy of the caller's ArrowSchema: batches arrive after luxir_builder_new returns.
struct OwnedSchema {
  std::string format, name;
  std::vector<std::unique_ptr<OwnedSchema>> children;
  std::vector<ArrowSchema*> childPointers;
  ArrowSchema schema{};

  explicit OwnedSchema(const ArrowSchema& from)
      : format(from.format != nullptr ? from.format : ""), name(from.name != nullptr ? from.name : "") {
    for (int64_t i = 0; i < from.n_children; i++) {
      requireArg(from.children[i], "schema child");
      children.push_back(std::make_unique<OwnedSchema>(*from.children[i]));
      childPointers.push_back(&children.back()->schema);
    }
    schema.format = format.c_str();
    schema.name = name.c_str();
    schema.flags = from.flags;
    schema.n_children = (int64_t)childPointers.size();
    schema.children = childPointers.data();
  }
};

}  // namespace

struct luxir_builder {
  std::string rowKey;
  std::string schemaJson;
  std::unique_ptr<OwnedSchema> schema;
  std::unique_ptr<NodeFreeWriter> writer;
  std::atomic<uint64_t> numDocs = 0;
  std::atomic<bool> hasData = false;  // some row had a value besides its row key
  // Adds may run on several threads at once (options->threads).
  mutable std::mutex mutex;
  bool finished = false;
  std::string failed;  // why an add failed: its rows may be half indexed, so the builder is spent

  void usable() const {
    const std::lock_guard lock(mutex);
    if (finished) throw Error{LUXIR_E_INVALID_ARGUMENT, "builder is finished"};
    if (!failed.empty()) throw Error{LUXIR_E_INVALID_ARGUMENT, "builder failed earlier: " + failed};
  }
  void fail(std::string why) {
    {
      const std::lock_guard lock(mutex);
      if (failed.empty()) failed = std::move(why);
    }
    writer->cancelFinish();  // finish will not run: release joined threads
  }
};

extern "C" luxir_builder* luxir_builder_new(const struct ArrowSchema* schema, const luxir_build_options* options) {
  return guardPtr<luxir_builder>([&] {
    requireArg(schema, "schema");
    requireArg(options, "options");
    requireArg(options->row_key_column, "options->row_key_column");
    auto b = std::make_unique<luxir_builder>();
    b->rowKey = options->row_key_column;
    b->schemaJson = deriveSchemaJson(*schema, b->rowKey, options->schema_json != nullptr ? options->schema_json : "");
    b->schema = std::make_unique<OwnedSchema>(*schema);
    b->writer = std::make_unique<NodeFreeWriter>(b->schemaJson, options->memory_budget_mb,
                                                 options->temp_dir != nullptr ? options->temp_dir : "",
                                                 options->threads);
    return b.release();
  });
}

extern "C" int luxir_builder_add(luxir_builder* builder, struct ArrowArray* batch) {
  return guard([&] {
    // The batch is ours from here on, whatever happens.
    struct Release {
      ArrowArray* a;
      ~Release() {
        if (a != nullptr && a->release != nullptr) a->release(a);
      }
    } release{batch};
    requireArg(builder, "builder");
    requireArg(batch, "batch");
    if (batch->release == nullptr) throw Error{LUXIR_E_INVALID_ARGUMENT, "batch is released"};
    builder->usable();
    try {
      for (int64_t start = 0; start < batch->length; start += CHUNK_ROWS) {
        ArrowArray chunk = *batch;
        chunk.offset = batch->offset + start;
        chunk.length = std::min(CHUNK_ROWS, batch->length - start);
        std::pmr::monotonic_buffer_resource mr;
        auto* request = luxir::api::build::allocMessage<luxir::api::UpdateRequest>(mr);
        appendRows(builder->schema->schema, chunk, builder->rowKey, *request, mr);
        for (const auto& doc : request->docs)
          if (doc.fields.size() > 1) builder->hasData.store(true, std::memory_order_relaxed);
        builder->writer->submit(*request);
        builder->numDocs += (uint64_t)chunk.length;
      }
    } catch (const Error& e) {
      builder->fail(e.message);
      throw;
    } catch (const std::exception& e) {
      builder->fail(e.what());
      throw;
    } catch (...) {
      builder->fail("unknown error");
      throw;
    }
    return LUXIR_OK;
  });
}

extern "C" int luxir_builder_finish(luxir_builder* builder, const luxir_writer* out, luxir_build_info* info) {
  return guard([&] {
    requireArg(builder, "builder");
    requireArg(out, "out");
    if (out->write == nullptr) throw Error{LUXIR_E_INVALID_ARGUMENT, "out->write is NULL"};
    builder->usable();
    {
      const std::lock_guard lock(builder->mutex);
      builder->finished = true;
    }
    if (info != nullptr) *info = {builder->numDocs, 0, builder->schemaJson.c_str()};
    if (!builder->hasData) {
      builder->writer->cancelFinish();
      return LUXIR_NO_DATA;
    }
    builder->writer->finish();
    uint64_t bytes = 0;
    writeBundle(builder->writer->dir(), *builder->writer->snapshot(), builder->rowKey, [&](const void* data, size_t len) {
      if (int rc = out->write(out->ctx, data, len); rc != 0)
        throw Error{LUXIR_E_IO, "write callback returned " + std::to_string(rc)};
      bytes += len;
    });
    if (info != nullptr) info->bytes = bytes;
    return LUXIR_OK;
  });
}

extern "C" int luxir_builder_join(luxir_builder* builder) {
  return guard([&] {
    requireArg(builder, "builder");
    builder->writer->assist();
    return LUXIR_OK;
  });
}

extern "C" void luxir_builder_free(luxir_builder* builder) { delete builder; }
