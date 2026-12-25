# The C ABI suite: C tests (compiled by the preset's GCC) against luxir_lib_c, the
# C ABI before prelinking. tools/lx test capi; ctest label capi.
find_package(Threads REQUIRED)
file(GLOB _capi_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/*.c")
add_executable(luxir_lib_capi_tests ${_capi_tests})
target_link_libraries(luxir_lib_capi_tests PRIVATE luxir_lib_c Threads::Threads)
# C sources, C++ engine: link with the C++ driver.
set_target_properties(luxir_lib_capi_tests PROPERTIES LINKER_LANGUAGE CXX C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_definitions(luxir_lib_capi_tests PRIVATE "LX_UPSTREAM_COMMIT=\"${LUXIR_LIB_UPSTREAM_COMMIT}\"")
add_test(NAME capi COMMAND luxir_lib_capi_tests)
set_tests_properties(capi PROPERTIES LABELS capi TIMEOUT 900
  ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_LIST_DIR}/../sanitizers/lsan.supp")
