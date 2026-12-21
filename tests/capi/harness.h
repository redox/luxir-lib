/* A minimal C test harness for the C ABI suite (tools/lx test capi).
 *   LX_TEST(name) { LX_CHECK(...); }   registers a test through a constructor
 *   LX_CHECK(cond)                     records file:line: cond and continues
 *   LX_REQUIRE(cond)                   records and returns from the test
 *   LX_CHECK_EQ_INT(a, b)              records both values on mismatch
 *   LX_CHECK_STATUS(call, code)        records the call's status and luxir_last_error_message() */
#ifndef LUXIR_LIB_TESTS_CAPI_HARNESS_H
#define LUXIR_LIB_TESTS_CAPI_HARNESS_H

#include <luxir_lib/luxir.h>

typedef void (*lx_test_fn)(void);
/* argv[0] of the suite, for tests that run it again as a child process. */
extern const char* lx_argv0;
/* With LX_STDOUT_PROBE=1 in its environment the suite runs no test: main returns
 * lx_stdout_probe() (fixtures.c), which uses the engine for the first time in the process. */
int lx_stdout_probe(void);
void lx_register(const char* name, lx_test_fn fn);
void lx_fail(const char* file, int line, const char* fmt, ...) __attribute__((format(printf, 3, 4)));

#define LX_TEST(name)                                                                   \
  static void name(void);                                                               \
  __attribute__((constructor)) static void name##_register(void) { lx_register(#name, name); } \
  static void name(void)

#define LX_CHECK(cond)                                  \
  do {                                                  \
    if (!(cond)) lx_fail(__FILE__, __LINE__, "%s", #cond); \
  } while (0)

#define LX_REQUIRE(cond)                       \
  do {                                         \
    if (!(cond)) {                             \
      lx_fail(__FILE__, __LINE__, "%s", #cond); \
      return;                                  \
    }                                          \
  } while (0)

#define LX_CHECK_EQ_INT(a, b)                                                                     \
  do {                                                                                            \
    long long lx_a_ = (long long)(a), lx_b_ = (long long)(b);                                     \
    if (lx_a_ != lx_b_) lx_fail(__FILE__, __LINE__, "%s == %s (%lld vs %lld)", #a, #b, lx_a_, lx_b_); \
  } while (0)

#define LX_CHECK_STATUS(call, code)                                                              \
  do {                                                                                           \
    int lx_s_ = (call);                                                                          \
    if (lx_s_ != (code))                                                                         \
      lx_fail(__FILE__, __LINE__, "%s returned %d, want %d (%s)", #call, lx_s_, (int)(code),     \
              luxir_last_error_message());                                                       \
  } while (0)

#endif
