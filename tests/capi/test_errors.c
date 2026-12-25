/* The error model, the version string and NULL handling of every entry point. */
#include <ctype.h>
#include <pthread.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "harness.h"

extern char** environ;

LX_TEST(test_version_names_upstream_commit) {
  const char* v = luxir_version();
  LX_REQUIRE(v != NULL);
  const char* plus = strchr(v, '+');
  LX_REQUIRE(plus != NULL);
  LX_CHECK(plus > v); /* a luxir-lib version before the + */
  LX_CHECK_EQ_INT(strlen(plus + 1), 40);
  for (const char* c = plus + 1; *c; c++) LX_CHECK(isxdigit((unsigned char)*c));
  LX_CHECK(strcmp(plus + 1, LX_UPSTREAM_COMMIT) == 0);
}

LX_TEST(test_null_arguments_are_invalid) {
  LX_CHECK(luxir_index_open(NULL) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(strlen(luxir_last_error_message()) > 0);

  LX_CHECK(luxir_query_prepare(NULL, "{}", 2) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(strlen(luxir_last_error_message()) > 0);

  luxir_build_options options = {0};
  LX_CHECK(luxir_builder_new(NULL, &options) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK_STATUS(luxir_builder_add(NULL, NULL), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK_STATUS(luxir_builder_finish(NULL, NULL, NULL), LUXIR_E_INVALID_ARGUMENT);
  luxir_index_info info;
  LX_CHECK_STATUS(luxir_index_info_get(NULL, &info), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(luxir_query_splits_by_doc_range(NULL) < 0);
  LX_CHECK(luxir_query_counts_without_postings(NULL) < 0);
  luxir_hits* hits = NULL;
  LX_CHECK_STATUS(luxir_search(NULL, NULL, NULL, &hits), LUXIR_E_INVALID_ARGUMENT);
  LX_CHECK(hits == NULL);
  uint64_t count = 7;
  LX_CHECK_STATUS(luxir_count(NULL, NULL, 0, 0, &count), LUXIR_E_INVALID_ARGUMENT);
}

/* A schema that breaks Arrow's rules (a NULL child, a column with no format) is refused. */
LX_TEST(test_malformed_arrow_schema_is_invalid) {
  struct ArrowSchema rid = {.format = "L", .name = "rid"};
  struct ArrowSchema no_format = {.name = "body"};
  struct ArrowSchema* null_child[] = {&rid, NULL};
  struct ArrowSchema* no_format_child[] = {&rid, &no_format};
  luxir_build_options options = {.row_key_column = "rid"};
  struct ArrowSchema schema = {.format = "+s", .n_children = 2, .children = null_child};
  LX_CHECK(luxir_builder_new(&schema, &options) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
  schema.children = no_format_child;
  LX_CHECK(luxir_builder_new(&schema, &options) == NULL);
  LX_CHECK_EQ_INT(luxir_last_error_code(), LUXIR_E_INVALID_ARGUMENT);
}

LX_TEST(test_free_functions_accept_null) {
  luxir_builder_free(NULL);
  luxir_index_close(NULL);
  luxir_query_free(NULL);
  luxir_hits_free(NULL);
}

static void* fail_on_this_thread(void* unused) {
  (void)unused;
  luxir_index_open(NULL);
  return (void*)(intptr_t)luxir_last_error_code();
}

/* A fresh thread: its error state is LUXIR_OK until it fails itself. */
static void* watch_other_thread_fail(void* out) {
  pthread_t t;
  void* other = NULL;
  pthread_create(&t, NULL, fail_on_this_thread, NULL);
  pthread_join(t, &other);
  int* codes = (int*)out;
  codes[0] = (int)(intptr_t)other;
  codes[1] = luxir_last_error_code();
  codes[2] = luxir_last_error_message()[0] == '\0';
  return NULL;
}

LX_TEST(test_error_is_per_thread) {
  int codes[3] = {0, -100, 0};
  pthread_t t;
  pthread_create(&t, NULL, watch_other_thread_fail, codes);
  pthread_join(t, NULL);
  LX_CHECK_EQ_INT(codes[0], LUXIR_E_INVALID_ARGUMENT); /* the failing thread saw its error */
  LX_CHECK_EQ_INT(codes[1], LUXIR_OK);                 /* the watching thread did not */
  LX_CHECK(codes[2]);
}

/* The engine's log goes to stderr, never into a host's stdout: a fresh process (the
 * suite again, as lx_stdout_probe) builds, opens and searches with stdout on a pipe. */
LX_TEST(test_engine_never_writes_stdout) {
  int fds[2];
  LX_REQUIRE(pipe(fds) == 0);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, fds[1], 1);
  posix_spawn_file_actions_addclose(&actions, fds[0]);
  posix_spawn_file_actions_addclose(&actions, fds[1]);
  char* argv[] = {(char*)lx_argv0, NULL};
  setenv("LX_STDOUT_PROBE", "1", 1);
  pid_t pid;
  int spawned = posix_spawn(&pid, lx_argv0, &actions, NULL, argv, environ);
  unsetenv("LX_STDOUT_PROBE");
  posix_spawn_file_actions_destroy(&actions);
  close(fds[1]);
  char out[4096];
  size_t len = 0;
  ssize_t n;
  while (spawned == 0 && (n = read(fds[0], out + len, sizeof out - 1 - len)) > 0) len += (size_t)n;
  close(fds[0]);
  out[len] = 0;
  LX_REQUIRE(spawned == 0);
  int status = 0;
  LX_REQUIRE(waitpid(pid, &status, 0) == pid);
  LX_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  if (len != 0) lx_fail(__FILE__, __LINE__, "stdout: %s", out);
}
