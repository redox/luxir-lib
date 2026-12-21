# In-tree examples, built against the luxir_lib::luxir_lib target and run as ctest
# tests labeled `examples` (tools/lx test examples). examples/vcpkg-consumer is not
# built here: tools/lx test install builds it against an installed package.
add_executable(luxir_lib_example_basic "${CMAKE_CURRENT_LIST_DIR}/basic/main.cpp")
target_link_libraries(luxir_lib_example_basic PRIVATE luxir_lib::luxir_lib)
add_test(NAME example.basic COMMAND luxir_lib_example_basic)
set_tests_properties(example.basic PROPERTIES LABELS examples TIMEOUT 300
  PASS_REGULAR_EXPRESSION "found: 2")
add_custom_target(luxir_lib_examples_tests DEPENDS luxir_lib_example_basic)
