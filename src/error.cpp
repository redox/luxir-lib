#include "luxir_lib/error.h"

#include <exception>

#include "internal.h"
#include "luxir/util/ApiError.h"

namespace luxir_lib {

static_assert((int)ErrorKind::INTERNAL == (int)luxir::ErrorKind::INTERNAL);
static_assert((int)ErrorKind::INVALID_REQUEST == (int)luxir::ErrorKind::INVALID_REQUEST);
static_assert((int)ErrorKind::NOT_FOUND == (int)luxir::ErrorKind::NOT_FOUND);
static_assert((int)ErrorKind::FAILED_PRECONDITION == (int)luxir::ErrorKind::FAILED_PRECONDITION);

const char* errorKindName(ErrorKind kind) noexcept {
  return luxir::errorKindName((luxir::ErrorKind)kind).data();
}

void rethrowAsError(ErrorKind fallback) {
  try {
    throw;
  } catch (const Error&) {
    throw;
  } catch (const std::exception& e) {
    auto info = luxir::classifyException(e, (luxir::ErrorKind)fallback);
    // A library caller is the operator: keep the full text upstream redacts for clients.
    throw Error((ErrorKind)info.kind, info.code, e.what());
  } catch (...) {
    throw Error(ErrorKind::INTERNAL, "internal", "unknown exception");
  }
}

}  // namespace luxir_lib
