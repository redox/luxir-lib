# Test suites. Each suite is one gtest binary, which `tools/lx test <suite>` runs.
find_package(GTest CONFIG REQUIRED)

# luxir_lib_add_suite(<suite> [NO_MAIN] <sources...>): binary bin/luxir_lib_<suite>_tests.
# NO_MAIN: the suite defines main() itself (e.g. to register tests at runtime).
function(luxir_lib_add_suite suite)
  cmake_parse_arguments(PARSE_ARGV 1 _s "NO_MAIN" "" "")
  set(_target luxir_lib_${suite}_tests)
  add_executable(${_target} ${_s_UNPARSED_ARGUMENTS})
  target_compile_options(${_target} PRIVATE ${LUXIR_TEST_WARNING_OPTIONS})
  target_link_libraries(${_target} PRIVATE GTest::gtest)
  if(NOT _s_NO_MAIN)
    target_link_libraries(${_target} PRIVATE GTest::gtest_main)
  endif()
endfunction()

include("${CMAKE_CURRENT_LIST_DIR}/api/CMakeLists.txt")
include("${CMAKE_CURRENT_LIST_DIR}/capi/CMakeLists.txt")
include("${CMAKE_CURRENT_LIST_DIR}/golden/CMakeLists.txt")
include("${CMAKE_CURRENT_LIST_DIR}/parity/CMakeLists.txt")
