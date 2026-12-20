// luxir-lib errors. Every failure of the public API is a luxir_lib::Error.
#pragma once

#include <stdexcept>
#include <string>

namespace luxir_lib {

// Mirrors upstream luxir::ErrorKind (upstream/src/luxir/util/ApiError.h) one to one.
enum class ErrorKind {
  UNKNOWN = 0,
  INVALID_REQUEST = 1,      // the request as written cannot be served (bad JSON, unknown field)
  NOT_FOUND = 2,            // e.g. searching a collection that does not exist
  ALREADY_EXISTS = 3,       // e.g. creating a collection twice
  FAILED_PRECONDITION = 4,  // state does not allow it (data dir locked, read-only engine)
  RESOURCE_EXHAUSTED = 5,   // memory or admission limits
  UNAVAILABLE = 6,          // collection failed or shutting down; may succeed later
  INTERNAL = 7,
};

const char* errorKindName(ErrorKind kind) noexcept;

class Error : public std::runtime_error {
public:
  Error(ErrorKind kind, std::string code, const std::string& message)
    : std::runtime_error(message), kind_(kind), code_(std::move(code)) {}

  ErrorKind kind() const noexcept { return kind_; }
  // Stable snake_case machine key from upstream ("collection_not_found").
  const std::string& code() const noexcept { return code_; }

private:
  ErrorKind kind_;
  std::string code_;
};

}  // namespace luxir_lib
