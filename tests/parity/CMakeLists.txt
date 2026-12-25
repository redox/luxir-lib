# Parity suite: upstream's own luxir_test target, carved by sync/exclude-tests.txt and
# given tests/parity/support/ParityMain.cpp in place of test/test/LuxirTest.cpp.
# Carving the upstream target (instead of copying its sources and flags into a new one)
# keeps its PCH, include paths, plugins and options in step with upstream.
luxir_lib_carve(luxir_test "${LUXIR_LIB_ROOT}/sync/exclude-tests.txt")
set(_parity_main "${CMAKE_CURRENT_LIST_DIR}/support/ParityMain.cpp")
target_sources(luxir_test PRIVATE "${_parity_main}")
# test/test/CredentialEndpoint.cpp (S3CredentialsTest) serves HTTPS with makeServerTlsContext:
# the test binary compiles upstream's file, which the engine excludes (sync/exclude-src.txt).
target_sources(luxir_test PRIVATE "${CMAKE_SOURCE_DIR}/src/luxir/server/Tls.cpp")
get_target_property(_luxir_test_dir luxir_test SOURCE_DIR)
# Same as upstream's property on test/LuxirTest.cpp (bench mode and Benchmarks.all).
set_source_files_properties("${_parity_main}" DIRECTORY "${_luxir_test_dir}" PROPERTIES
  COMPILE_DEFINITIONS "LUXIR_TEST_BENCHMARKS=$<BOOL:${LUXIR_TEST_BENCHMARKS}>")
# The name lx and CI build; the binary stays bin/luxir_test.
add_custom_target(luxir_lib_parity_tests DEPENDS luxir_test)
