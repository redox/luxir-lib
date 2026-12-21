# vcpkg overlay port for luxir-lib. The port lives in the luxir-lib repository
# (vcpkg/ports/luxir-lib) and builds that checkout, submodules included; set
# LUXIR_LIB_SOURCE_DIR to build another checkout. Use it with overlay-ports
# "<luxir-lib>/vcpkg/ports" (the upstream overlay ports are copied next to it by
# tools/lx sync ports) and overlay-triplets "<luxir-lib>/upstream/deps/triplets".
#
# Built like tools/lx: upstream's CMakeLists is the top-level project, luxir-lib is
# injected with CMAKE_PROJECT_INCLUDE, no tests, and no jemalloc (a library must not
# replace its host's allocator).
if(DEFINED ENV{LUXIR_LIB_SOURCE_DIR})
  set(SOURCE_PATH "$ENV{LUXIR_LIB_SOURCE_DIR}")
else()
  get_filename_component(SOURCE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
endif()
if(NOT EXISTS "${SOURCE_PATH}/cmake/LuxirLibHook.cmake")
  message(FATAL_ERROR "luxir-lib sources not found at ${SOURCE_PATH} (set LUXIR_LIB_SOURCE_DIR)")
endif()
if(NOT EXISTS "${SOURCE_PATH}/upstream/deps/hpp-proto/include")
  vcpkg_execute_required_process(
    COMMAND git submodule update --init --recursive
    WORKING_DIRECTORY "${SOURCE_PATH}"
    LOGNAME submodules)
endif()
if(NOT EXISTS "${SOURCE_PATH}/upstream/deps/FastPFOR")
  vcpkg_execute_required_process(
    COMMAND bash deps/fetch_sources.sh
    WORKING_DIRECTORY "${SOURCE_PATH}/upstream"
    LOGNAME fetch-sources)
endif()

vcpkg_cmake_configure(
  SOURCE_PATH "${SOURCE_PATH}/upstream"
  OPTIONS
    "-DCMAKE_PROJECT_INCLUDE=${SOURCE_PATH}/cmake/LuxirLibHook.cmake"
    -DLUXIR_LIB_TESTS=OFF
    -DLUXIR_JEMALLOC=OFF
    -DLUXIR_CCACHE_RELATIVE_PATHS=OFF
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME luxir_lib CONFIG_PATH lib/cmake/luxir_lib)

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${SOURCE_PATH}/NOTICE")
