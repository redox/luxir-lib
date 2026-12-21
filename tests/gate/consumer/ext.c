/* A shared library holding the gate archive, as a loadable extension would. */
#include "gate.h"

int gate_ext_run(char* message, unsigned long length) { return luxir_gate_run(message, length); }
