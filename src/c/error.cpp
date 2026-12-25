// The per-thread last error of the C ABI, and where the engine's log goes.
#include "internal.h"

#include <omp.h>

#include <memory>
#include <new>

#include "spdlog/sinks/stdout_sinks.h"
#include "spdlog/spdlog.h"

namespace luxir_c {
namespace {
thread_local int lastCode = LUXIR_OK;
thread_local std::string lastMessage;
}  // namespace

Error currentError() {
  try {
    throw;
  } catch (const Error& e) {
    return e;
  } catch (const std::bad_alloc&) {
    return {LUXIR_E_OUT_OF_MEMORY, "out of memory"};
  } catch (const std::exception& e) {
    return {LUXIR_E_INTERNAL, e.what()};
  } catch (...) {
    return {LUXIR_E_INTERNAL, "unknown exception"};
  }
}

int fail(Error error) {
  lastCode = error.code;
  lastMessage = std::move(error.message);
  if (lastMessage.empty()) lastMessage = "error " + std::to_string(lastCode);
  return lastCode;
}

void clearError() {
  lastCode = LUXIR_OK;
  lastMessage.clear();
}

void enterEngine() noexcept {
  static const bool quiet = [] {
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
  (void)quiet;
  omp_set_num_threads(1);
}

}  // namespace luxir_c

extern "C" int luxir_last_error_code(void) { return luxir_c::lastCode; }

extern "C" const char* luxir_last_error_message(void) { return luxir_c::lastMessage.c_str(); }
