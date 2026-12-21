// Shared plumbing of the C ABI (src/c): the per-thread error and the exception
// boundary. No exception crosses a luxir_* function.
#pragma once

#include <luxir_lib/luxir.h>

#include <exception>
#include <new>
#include <string>
#include <utility>

namespace luxir_c {

// Thrown inside the C ABI; guard() turns it into its code and message.
struct Error {
  int code;
  std::string message;
};

// Records the calling thread's error and returns code.
int fail(int code, std::string message);
// Clears the calling thread's error (LUXIR_OK, "").
void clearError();

// Runs body (returning a status); exceptions become error codes. LUXIR_OK clears the error.
template <class F>
int guard(F&& body) noexcept {
  try {
    int rc = std::forward<F>(body)();
    if (rc == LUXIR_OK || rc == LUXIR_NO_DATA) clearError();
    return rc;
  } catch (const Error& e) {
    return fail(e.code, e.message);
  } catch (const std::bad_alloc&) {
    return fail(LUXIR_E_OUT_OF_MEMORY, "out of memory");
  } catch (const std::exception& e) {
    return fail(LUXIR_E_INTERNAL, e.what());
  } catch (...) {
    return fail(LUXIR_E_INTERNAL, "unknown exception");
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

[[noreturn]] inline void notImplemented(const char* fn) {
  throw Error{LUXIR_E_INTERNAL, std::string(fn) + ": not implemented"};
}

}  // namespace luxir_c
