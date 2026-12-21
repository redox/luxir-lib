// The per-thread last error of the C ABI.
#include "internal.h"

namespace luxir_c {
namespace {
thread_local int lastCode = LUXIR_OK;
thread_local std::string lastMessage;
}  // namespace

int fail(int code, std::string message) {
  lastCode = code;
  lastMessage = std::move(message);
  if (lastMessage.empty()) lastMessage = "error " + std::to_string(code);
  return code;
}

void clearError() {
  lastCode = LUXIR_OK;
  lastMessage.clear();
}

}  // namespace luxir_c

extern "C" int luxir_last_error_code(void) { return luxir_c::lastCode; }

extern "C" const char* luxir_last_error_message(void) { return luxir_c::lastMessage.c_str(); }
