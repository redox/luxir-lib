# Public API tests. Files directly in tests/api include only <luxir_lib/...>;
# tests/api/internal may include upstream headers (engine wiring, shims).
file(GLOB _api_tests CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/*.cpp ${CMAKE_CURRENT_LIST_DIR}/internal/*.cpp)
luxir_lib_add_suite(api ${_api_tests})
target_link_libraries(luxir_lib_api_tests PRIVATE luxir_lib::luxir_lib)
# tests/api/internal also covers the C ABI's C++ internals (src/c).
target_link_libraries(luxir_lib_api_tests PRIVATE luxir_lib_c)
target_include_directories(luxir_lib_api_tests PRIVATE "${LUXIR_LIB_ROOT}/src/c" "${CMAKE_BINARY_DIR}/luxir_c")
