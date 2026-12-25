# luxir-lib entry point into upstream's build.
#
# luxir-lib is configured with upstream's top-level CMakeLists.txt and presets:
#   cmake -S upstream --preset container-debug -B build/dev \
#         -DCMAKE_PROJECT_INCLUDE=<repo>/cmake/LuxirLibHook.cmake
# (tools/lx build does this). CMake includes this file at the end of every
# project() call; it acts once, on upstream's top-level project:
#   1. stub gRPC (cmake/stubs/gRPC) before upstream's find_package(gRPC)
#   2. after upstream's top-level CMakeLists.txt finishes (DEFER):
#      - carve sync/exclude-src.txt out of upstream's luxir_lib target
#      - exclude every upstream target from `all` (only what we use gets built)
#      - include luxir-lib's own CMakeLists.txt in upstream's top-level directory
#        scope (CMake forbids add_subdirectory during deferred calls), so our
#        targets inherit upstream's directory flags, include dirs and output dirs.
#        Our CMake files therefore use absolute paths (CMAKE_CURRENT_LIST_DIR).
# Nothing under upstream/ is modified.

if(LUXIR_LIB_HOOKED OR NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  return()
endif()
set(LUXIR_LIB_HOOKED TRUE)
cmake_path(SET LUXIR_LIB_ROOT NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/..")
string(REGEX REPLACE "/$" "" LUXIR_LIB_ROOT "${LUXIR_LIB_ROOT}")
include("${LUXIR_LIB_ROOT}/cmake/LuxirUpstream.cmake")

option(LUXIR_LIB_TESTS "Build luxir-lib tests (api, golden, parity, examples)" ON)
set(gRPC_DIR "${LUXIR_LIB_ROOT}/cmake/stubs/gRPC" CACHE PATH "luxir-lib: gRPC is stubbed, never linked" FORCE)
if(NOT LUXIR_LIB_TESTS)
  # No test dependencies are installed (vcpkg `tests` feature off): stub what upstream's
  # test directories find so configuring succeeds; those targets are never built.
  set(GTest_DIR "${LUXIR_LIB_ROOT}/cmake/stubs/GTest" CACHE PATH "luxir-lib: GTest stub" FORCE)
  set(benchmark_DIR "${LUXIR_LIB_ROOT}/cmake/stubs/benchmark" CACHE PATH "luxir-lib: benchmark stub" FORCE)
endif()

function(_luxir_lib_finish)
  luxir_lib_all_targets("${CMAKE_SOURCE_DIR}" _upstream_targets)
  luxir_lib_exclude_from_all(${_upstream_targets})
  luxir_lib_strip_native_march(${_upstream_targets})
  include("${LUXIR_LIB_ROOT}/CMakeLists.txt")
endfunction()
cmake_language(DEFER CALL _luxir_lib_finish)
