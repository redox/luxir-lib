/* main() of the C ABI suite: runs the tests whose name contains argv[1] (all without it). */
#include "harness.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LX_MAX_TESTS = 512 };

static struct {
  const char* name;
  lx_test_fn fn;
} tests[LX_MAX_TESTS];
static int num_tests;
static int current_failed;
const char* lx_argv0;

void lx_register(const char* name, lx_test_fn fn) {
  if (num_tests == LX_MAX_TESTS) {
    fprintf(stderr, "capi: more than %d tests\n", LX_MAX_TESTS);
    return;
  }
  tests[num_tests].name = name;
  tests[num_tests].fn = fn;
  num_tests++;
}

void lx_fail(const char* file, int line, const char* fmt, ...) {
  va_list args;
  current_failed = 1;
  fprintf(stdout, "  %s:%d: ", file, line);
  va_start(args, fmt);
  vfprintf(stdout, fmt, args);
  va_end(args);
  fputc('\n', stdout);
}

int main(int argc, char** argv) {
  lx_argv0 = argv[0];
  if (getenv("LX_STDOUT_PROBE") != NULL) return lx_stdout_probe();
#if defined(__APPLE__)
  /* Accelerate runs its own threads; the thread-count tests count ours. */
  setenv("VECLIB_MAXIMUM_THREADS", "1", 1);
#endif
  const char* filter = argc > 1 ? argv[1] : NULL;
  int run = 0, failed = 0;
  for (int i = 0; i < num_tests; i++) {
    if (filter != NULL && strstr(tests[i].name, filter) == NULL) continue;
    current_failed = 0;
    tests[i].fn();
    run++;
    if (current_failed) {
      failed++;
      printf("FAILED %s\n", tests[i].name);
    }
    fflush(stdout);
  }
  printf("capi: %d tests, %d failed\n", run, failed);
  return failed > 0 || run == 0 ? 1 : 0;
}
