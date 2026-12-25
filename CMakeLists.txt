# luxir-lib: upstream luxir as an embeddable library.
#
# This file is NOT a top-level project. cmake/LuxirLibHook.cmake include()s it at
# the end of upstream's top-level CMakeLists.txt, in upstream's directory scope,
# so it sees every upstream target and inherits upstream's directory flags.
# Because it is include()d, paths must be absolute (CMAKE_CURRENT_LIST_DIR) and
# sub-files are include()d, not add_subdirectory()d. Build with `tools/lx build`.
if(NOT LUXIR_LIB_HOOKED)
  message(FATAL_ERROR
    "luxir-lib configures through upstream's top-level CMake:\n"
    "  tools/lx build\n"
    "or: cmake -S upstream --preset container-debug -B build/dev "
    "-DCMAKE_PROJECT_INCLUDE=${CMAKE_CURRENT_LIST_DIR}/cmake/LuxirLibHook.cmake")
endif()

luxir_lib_read_pin(VERSION LUXIR_LIB_VERSION)
luxir_lib_read_pin(COMMIT LUXIR_LIB_UPSTREAM_COMMIT)

# --- engine: upstream's own luxir_lib target, minus the transports, plus shims ---
luxir_lib_carve(luxir_lib "${CMAKE_CURRENT_LIST_DIR}/sync/exclude-src.txt")
target_sources(luxir_lib PRIVATE "${CMAKE_CURRENT_LIST_DIR}/shims/ReplicationFollower.cpp")
# Engine + the compiled-in runtime plugins (upstream LUXIR_PLUGIN_DIRS; none by default).
add_library(luxir_lib_engine INTERFACE)
target_link_libraries(luxir_lib_engine INTERFACE luxir_lib luxir_plugins)

include("${CMAKE_CURRENT_LIST_DIR}/src/CMakeLists.txt")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/LuxirInstall.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/src/c/CMakeLists.txt")
if(NOT LUXIR_JEMALLOC)
  include("${CMAKE_CURRENT_LIST_DIR}/cmake/LuxirCArchive.cmake")
endif()

if(LUXIR_LIB_TESTS)
  include("${CMAKE_CURRENT_LIST_DIR}/examples/CMakeLists.txt")
  include("${CMAKE_CURRENT_LIST_DIR}/tests/CMakeLists.txt")
endif()
