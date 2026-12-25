// loadSchema (wire.h).
#include "wire.h"

#include "luxir/schema/Schema.h"

namespace luxir_c {

std::shared_ptr<luxir::Schema> loadSchema(std::string_view json, int code, const char* what) {
  std::pmr::monotonic_buffer_resource mr;
  auto* def = parseJson<luxir::api::SchemaDef>(json, mr, code, what);
  try {
    return luxir::Schema::fromProto(*def);
  } catch (const std::exception& e) {
    throw Error{code, std::string(what) + ": " + e.what()};
  }
}

}  // namespace luxir_c
