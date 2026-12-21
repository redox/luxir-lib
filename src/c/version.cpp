// luxir_version(): the luxir-lib version and the upstream commit the engine is built from.
#include "internal.h"
#include "version.h"

extern "C" const char* luxir_version(void) { return LUXIR_C_VERSION; }
