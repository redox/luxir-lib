// luxir_index_*: an index file opened through the caller's read callback.
#include <omp.h>

#include <memory_resource>

#include "bundle.h"
#include "handles.h"
#include "internal.h"

#include "luxir/api/build.h"
#include "luxir/schema/Schema.h"
#include "luxir/search/IndexReader.h"

using namespace luxir_c;

extern "C" luxir_index* luxir_index_open(const luxir_reader* in) {
  return guardPtr<luxir_index>([&] {
    omp_set_num_threads(1);
    requireArg(in, "in");
    if (in->read == nullptr) throw Error{LUXIR_E_INVALID_ARGUMENT, "in->read is NULL"};
    auto index = std::make_unique<luxir_index>();
    index->in = *in;
    luxir_reader callback = *in;
    ReadFn read = [callback](void* buf, size_t len, uint64_t offset) {
      if (int rc = callback.read(callback.ctx, buf, len, offset); rc != 0)
        throw Error{LUXIR_E_IO, "read callback returned " + std::to_string(rc)};
    };
    BundleFooter footer;
    index->reader = openBundle(std::move(read), in->size, &footer);
    index->rowKey = footer.rowKey;
    index->engineVersion = footer.engineVersion;
    for (const auto& segment : index->reader->segments()) index->numDocs += (uint64_t)segment.numLive();
    std::pmr::monotonic_buffer_resource mr;
    auto* def = luxir::api::build::allocMessage<luxir::api::SchemaDef>(mr);
    index->reader->schema()->toProto(def, mr);
    if (!luxir::api::write_json(*def, index->schemaJson)) throw Error{LUXIR_E_INTERNAL, "schema: not renderable"};
    return index.release();
  });
}

extern "C" int luxir_index_info_get(const luxir_index* index, luxir_index_info* info) {
  return guard([&] {
    requireArg(index, "index");
    requireArg(info, "info");
    *info = {index->numDocs, index->schemaJson.c_str(), FORMAT_VERSION, index->engineVersion.c_str()};
    return LUXIR_OK;
  });
}

extern "C" void luxir_index_close(luxir_index* index) { delete index; }
