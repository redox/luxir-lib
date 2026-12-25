// Upstream's JSON messages in the C ABI: decoding with the error code the caller owes.
#pragma once

#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>

#include "internal.h"

#include "luxir/api/build.h"

namespace luxir {
class Schema;
}

namespace luxir_c {

// json as upstream's message T, copied into mr. Throws Error{code, "<what>: <reason>"}.
template <class T>
T* parseJson(std::string_view json, std::pmr::memory_resource& mr, int code, const char* what) {
  auto* message = luxir::api::build::allocMessage<T>(mr);
  std::string error;
  if (!luxir::api::read_json(*message, luxir::api::build::arenaStr(mr, json), mr, &error))
    throw Error{code, std::string(what) + ": " + error};
  return message;
}

// The engine's schema for a schema JSON. Throws as parseJson does.
std::shared_ptr<luxir::Schema> loadSchema(std::string_view json, int code, const char* what);

}  // namespace luxir_c
