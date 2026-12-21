// The per-thread last error of the C ABI, and where the engine's log goes.
#include "internal.h"

#include <memory>

#include "spdlog/sinks/stdout_sinks.h"
#include "spdlog/spdlog.h"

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

void quietLog() noexcept {
  static const bool done = [] {
    try {
      auto logger = std::make_shared<spdlog::logger>("luxir", std::make_shared<spdlog::sinks::stderr_sink_mt>());
      logger->set_level(spdlog::level::warn);
      spdlog::set_default_logger(std::move(logger));
      // Upstream's LogLevelGuard restores the global level: make that warn too.
      spdlog::set_level(spdlog::level::warn);
    } catch (...) {
      // Logging stays as it was; the call it precedes is unaffected.
    }
    return true;
  }();
  (void)done;
}

}  // namespace luxir_c

extern "C" int luxir_last_error_code(void) { return luxir_c::lastCode; }

extern "C" const char* luxir_last_error_message(void) { return luxir_c::lastMessage.c_str(); }
