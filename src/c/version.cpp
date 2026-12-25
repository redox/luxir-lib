// luxir_version(): the luxir-lib version and the upstream commit the engine is built from.
// LUXIR_C_VERSION comes from sync/upstream.env (CMakeLists.txt).
#include <luxir_lib/luxir.h>

extern "C" const char* luxir_version(void) { return LUXIR_C_VERSION; }
