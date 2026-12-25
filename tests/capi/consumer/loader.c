/* dlopen()s capi_ext, as a host loads a plugin, and runs it. */
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (lib == NULL) {
    fprintf(stderr, "capi_dlopen: %s\n", dlerror());
    return 1;
  }
  int (*run)(void) = (int (*)(void))dlsym(lib, "capi_ext_run");
  if (run == NULL) {
    fprintf(stderr, "capi_dlopen: no capi_ext_run\n");
    return 1;
  }
  int hits = run();
  printf("capi_dlopen: round=%d\n", hits);
  return hits == 50 ? 0 : 1;
}
