# Golden suite: one gtest per tests/golden/cases/<case>, registered at runtime.
luxir_lib_add_suite(golden NO_MAIN "${CMAKE_CURRENT_LIST_DIR}/GoldenTest.cpp")
target_link_libraries(luxir_lib_golden_tests PRIVATE luxir_lib::luxir_lib)
target_compile_definitions(luxir_lib_golden_tests PRIVATE
  LUXIR_LIB_GOLDEN_DEFAULT_DIR="${CMAKE_CURRENT_LIST_DIR}")
