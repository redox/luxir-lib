// luxir_index_*: an index file opened through the caller's read callback.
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
    requireArg(in, "in");
    if (in->read == nullptr) throw Error{LUXIR_E_INVALID_ARGUMENT, "in->read is NULL"};
    auto index = std::make_unique<luxir_index>();
    ReadFn read = [callback = *in](void* buf, size_t len, uint64_t offset) {
      if (int rc = callback.read(callback.ctx, buf, len, offset); rc != 0)
        throw Error{LUXIR_E_IO, "read callback returned " + std::to_string(rc)};
    };
    auto bundle = openBundle(std::move(read), in->size);
    index->reader = std::move(bundle.reader);
    index->rowKey = std::move(bundle.rowKey);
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
    // Only an index of this format and engine opens (readFooter).
    *info = {(uint64_t)index->reader->liveDocs(), index->schemaJson.c_str(), FORMAT_VERSION, luxir_version()};
    return LUXIR_OK;
  });
}

extern "C" void luxir_index_close(luxir_index* index) { delete index; }
