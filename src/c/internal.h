// Shared plumbing of the C ABI (src/c): the per-thread error and the exception
// boundary. No exception crosses a luxir_* function.
#pragma once

#include <luxir_lib/luxir.h>

#include <string>
#include <utility>

namespace luxir_c {

// Thrown inside the C ABI; guard() turns it into its code and message.
struct Error {
  int code;
  std::string message;
};

// Call inside a catch block: the in-flight exception as the caller will see it.
Error currentError();
// Records the calling thread's error and returns its code.
int fail(Error error);
// Clears the calling thread's error (LUXIR_OK, "").
void clearError();
// What every luxir_* call needs of its process and thread: the engine's log (spdlog's
// default logger, stdout at info) on stderr at warn and above, so a host's stdout carries
// only what the host writes, and OpenMP (Faiss) kept to the calling thread.
void enterEngine() noexcept;

// Runs body (returning a status); exceptions become error codes. LUXIR_OK clears the error.
template <class F>
int guard(F&& body) noexcept {
  try {
    enterEngine();
    int rc = std::forward<F>(body)();
    if (rc == LUXIR_OK || rc == LUXIR_NO_DATA) clearError();
    return rc;
  } catch (...) {
    return fail(currentError());
  }
}

// guard() for constructors: NULL on failure.
template <class T, class F>
T* guardPtr(F&& body) noexcept {
  T* out = nullptr;
  guard([&] {
    out = std::forward<F>(body)();
    return LUXIR_OK;
  });
  return out;
}

// Throws Error{LUXIR_E_INVALID_ARGUMENT, "<what> is NULL"} when p is NULL.
template <class P>
void requireArg(const P* p, const char* what) {
  if (p == nullptr) throw Error{LUXIR_E_INVALID_ARGUMENT, std::string(what) + " is NULL"};
}

}  // namespace luxir_c
