/* Links the prelinked gate archive with the C driver only: any C++ runtime or
   dependency symbol the archive still needs from outside fails this link. */
#include <stdio.h>

#include "gate.h"

int main(void) {
  char message[512];
  int rc = luxir_gate_run(message, sizeof message);
  printf("gate: %s\n", message);
  return rc;
}
