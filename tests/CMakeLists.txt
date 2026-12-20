# Test suites. Each suite is one gtest binary registered as one ctest test labeled
# with the suite name: `tools/lx test <suite>` runs `ctest -L <suite>`.
find_package(GTest CONFIG REQUIRED)

# luxir_lib_add_suite(<suite> <sources...>): binary bin/luxir_lib_<suite>.
function(luxir_lib_add_suite suite)
  set(_target luxir_lib_${suite})
  add_executable(${_target} ${ARGN})
  target_compile_options(${_target} PRIVATE ${LUXIR_TEST_WARNING_OPTIONS})
  target_link_libraries(${_target} PRIVATE GTest::gtest GTest::gtest_main)
  add_test(NAME ${suite} COMMAND ${_target} --gtest_brief=1 --gtest_print_time=0)
  set_tests_properties(${suite} PROPERTIES LABELS ${suite} TIMEOUT 900)
endfunction()

include("${CMAKE_CURRENT_LIST_DIR}/api/CMakeLists.txt")
