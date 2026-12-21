# A consumer of the installed C archive, as an embedder would write one: find_package,
# clang, no knowledge of the engine (tools/lx test capi-consumer).
#   capi_consumer_tests  every tests/capi/test_*.c, linked by the C driver
#   capi_host_cpp        a C++ host: its own exceptions, locale and inline functions
#   capi_dlopen          the archive inside a dlopen()ed shared library
cmake_minimum_required(VERSION 3.20)
project(luxir_c_consumer C CXX)
find_package(luxir_c REQUIRED)
find_package(Threads REQUIRED)
include(CheckPIESupported)
check_pie_supported()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
enable_testing()

set(capi "${CMAKE_CURRENT_LIST_DIR}/..")
file(STRINGS "${capi}/../../sync/upstream.env" _commit REGEX "^UPSTREAM_COMMIT=")
string(REGEX REPLACE "^UPSTREAM_COMMIT=" "" _commit "${_commit}")

file(GLOB _tests CONFIGURE_DEPENDS "${capi}/test_*.c")
add_executable(capi_consumer_tests ${_tests} "${capi}/harness.c" "${capi}/fixtures.c")
target_link_libraries(capi_consumer_tests PRIVATE luxir_lib::c Threads::Threads)
target_compile_definitions(capi_consumer_tests PRIVATE "LX_UPSTREAM_COMMIT=\"${_commit}\"")
set_target_properties(capi_consumer_tests PROPERTIES LINKER_LANGUAGE C C_STANDARD 11 C_STANDARD_REQUIRED ON)
add_test(NAME capi COMMAND capi_consumer_tests)
set_tests_properties(capi PROPERTIES TIMEOUT 900)

add_executable(capi_host_cpp host_cpp.cpp)
target_link_libraries(capi_host_cpp PRIVATE luxir_lib::c)
set_target_properties(capi_host_cpp PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME capi_host_cpp COMMAND capi_host_cpp)

add_library(capi_ext MODULE ext.c "${capi}/fixtures.c")
target_link_libraries(capi_ext PRIVATE luxir_lib::c Threads::Threads)
set_target_properties(capi_ext PROPERTIES LINKER_LANGUAGE C C_STANDARD 11 C_STANDARD_REQUIRED ON)
add_executable(capi_dlopen loader.c)
target_link_libraries(capi_dlopen PRIVATE ${CMAKE_DL_LIBS})
add_test(NAME capi_dlopen COMMAND capi_dlopen $<TARGET_FILE:capi_ext>)
