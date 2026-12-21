/* dlopen()s the shared library built from the gate archive and runs it. */
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (lib == NULL) {
    printf("gate: dlopen failed: %s\n", dlerror());
    return 1;
  }
  int (*run)(char*, unsigned long) = (int (*)(char*, unsigned long))dlsym(lib, "gate_ext_run");
  if (run == NULL) return 1;
  char message[512];
  int rc = run(message, sizeof message);
  printf("gate (dlopen): %s\n", message);
  dlclose(lib);
  return rc;
}
