# The gate's consumer: a C-only project, as an embedder would write it (tools/lx test gate).
# Links the archive into a PIE executable and into a dlopen()ed shared library.
cmake_minimum_required(VERSION 3.20)
project(gate_consumer C)
if(NOT LUXIR_ARCHIVE)
  message(FATAL_ERROR "pass -DLUXIR_ARCHIVE=<path to libluxir_gate.a>")
endif()
include(CheckPIESupported)
check_pie_supported()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
enable_testing()

if(APPLE)
  set(system_libs "-framework Accelerate")
else()
  set(system_libs m pthread dl)
endif()

add_executable(gate_consumer main.c)
target_include_directories(gate_consumer PRIVATE "${CMAKE_CURRENT_LIST_DIR}/..")
target_link_libraries(gate_consumer PRIVATE "${LUXIR_ARCHIVE}" ${system_libs})

add_library(gate_ext MODULE ext.c)
target_include_directories(gate_ext PRIVATE "${CMAKE_CURRENT_LIST_DIR}/..")
target_link_libraries(gate_ext PRIVATE "${LUXIR_ARCHIVE}" ${system_libs})

add_executable(gate_loader loader.c)
target_link_libraries(gate_loader PRIVATE ${CMAKE_DL_LIBS})

add_test(NAME pie_executable COMMAND gate_consumer)
add_test(NAME dlopen_shared_library COMMAND gate_loader $<TARGET_FILE:gate_ext>)
