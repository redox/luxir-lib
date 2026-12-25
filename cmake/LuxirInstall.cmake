# Install rules: one static archive plus a CMake package, consumed with
#   find_package(luxir_lib CONFIG REQUIRED)
#   target_link_libraries(app PRIVATE luxir_lib::luxir_lib)
#
# libluxir_lib.a merges the facade with every in-tree archive it links (upstream's
# luxir_lib, plugins and vendored libraries), found by walking the link graph, so the
# package does not export upstream's target graph. Imported dependencies (vcpkg
# packages) become find_dependency() calls in the generated config, through the map
# below. An upstream sync that adds a dependency fails configure here until the map
# names it: never guess a package name.
#
# The package is only defined with LUXIR_JEMALLOC=OFF: upstream's jemalloc mode links
# jemalloc whole-archive and replaces the process allocator, which a library must not
# do to its host. tools/lx test install and the vcpkg port configure with it OFF.
include("${CMAKE_CURRENT_LIST_DIR}/LuxirLinkClosure.cmake")
include(CMakePackageConfigHelpers)

if(LUXIR_JEMALLOC)
  message(STATUS "luxir-lib: install rules off (LUXIR_JEMALLOC=ON replaces the process "
                 "allocator; configure with -DLUXIR_JEMALLOC=OFF to package)")
  return()
endif()

# Imported-target prefix -> the find_dependency() arguments that define it.
set(_luxir_lib_dep_map
  "TBB::=TBB CONFIG"
  "xxHash::=xxHash CONFIG"
  "protobuf::=Protobuf CONFIG"
  "OpenSSL::=OpenSSL"
  "absl::=absl CONFIG"
  "spdlog::=spdlog CONFIG"
  "CLI11::=CLI11 CONFIG"
  "lz4::=lz4 CONFIG"
  "zstd::=zstd CONFIG"
  "CURL::=CURL CONFIG"
  "OpenBLAS::=OpenBLAS CONFIG"
  "Threads::=Threads"
  "glaze::=glaze CONFIG"
  "OpenMP::=OpenMP"
  "faiss=faiss CONFIG")
# Link items that need no package: the toolchain provides them.
set(_luxir_lib_toolchain_items stdc++exp)
if(APPLE)
  list(APPEND _luxir_lib_toolchain_items iconv)  # libiconv ships in the macOS SDK
endif()

luxir_lib_link_closure(luxir_lib_api _luxir_lib_internal _luxir_lib_external)

set(_deps "")
set(_boost_components "")
set(_links "")
foreach(_item IN LISTS _luxir_lib_external)
  if(_item MATCHES "^gRPC::")
    continue()  # stubbed INTERFACE targets with no libraries (cmake/stubs/gRPC)
  endif()
  if(_item MATCHES "^Boost::(.+)$")
    list(APPEND _boost_components "${CMAKE_MATCH_1}")
    list(APPEND _links "${_item}")
    continue()
  endif()
  if(_item IN_LIST _luxir_lib_toolchain_items)
    list(APPEND _links "${_item}")
    continue()
  endif()
  set(_found "")
  foreach(_entry IN LISTS _luxir_lib_dep_map)
    string(REPLACE "=" ";" _kv "${_entry}")
    list(GET _kv 0 _prefix)
    list(GET _kv 1 _args)
    if(_item STREQUAL _prefix OR (_prefix MATCHES "::$" AND _item MATCHES "^${_prefix}"))
      set(_found "${_args}")
      break()
    endif()
  endforeach()
  if(NOT _found)
    message(FATAL_ERROR "luxir-lib: '${_item}' is linked by the engine but has no package in "
                        "_luxir_lib_dep_map (cmake/LuxirInstall.cmake). Add the find_dependency() "
                        "arguments that define it.")
  endif()
  list(APPEND _deps "${_found}")
  list(APPEND _links "${_item}")
endforeach()
list(REMOVE_DUPLICATES _deps)
list(REMOVE_DUPLICATES _boost_components)

# faiss needs OpenMP found first, and upstream pins the static libgomp (root CMakeLists).
set(_find_deps "")
if(OpenMP_gomp_LIBRARY)
  string(APPEND _find_deps
    "if(NOT DEFINED OpenMP_gomp_LIBRARY AND EXISTS \"${OpenMP_gomp_LIBRARY}\")\n"
    "  set(OpenMP_gomp_LIBRARY \"${OpenMP_gomp_LIBRARY}\" CACHE FILEPATH \"OpenMP runtime\")\n"
    "endif()\n")
endif()
if("faiss CONFIG" IN_LIST _deps)
  string(APPEND _find_deps "find_dependency(OpenMP)\n")
endif()
foreach(_d IN LISTS _deps)
  string(APPEND _find_deps "find_dependency(${_d})\n")
endforeach()
if(_boost_components)
  list(JOIN _boost_components " " _bc)
  string(APPEND _find_deps "find_dependency(Boost CONFIG COMPONENTS ${_bc})\n")
endif()

# Link options the engine's targets require of the final link (TBB allocator anchors).
set(_link_options "")
foreach(_t IN LISTS _luxir_lib_internal)
  get_target_property(_opts ${_t} INTERFACE_LINK_OPTIONS)
  if(_opts)
    list(APPEND _link_options ${_opts})
  endif()
endforeach()
list(REMOVE_DUPLICATES _link_options)

# The merged archive (GNU ar MRI script).
set(_pkg_dir "${CMAKE_BINARY_DIR}/luxir_lib_package")
set(_archive "${_pkg_dir}/libluxir_lib.a")
set(_mri "CREATE ${_archive}\n")
set(_archive_deps "")
foreach(_t IN LISTS _luxir_lib_internal)
  # OBJECT libraries need no merge: CMake puts their objects into each target that
  # links them directly (upstream's luxir_lib holds luxir_cache_core's).
  get_target_property(_type ${_t} TYPE)
  if(_type STREQUAL "STATIC_LIBRARY")
    string(APPEND _mri "ADDLIB $<TARGET_FILE:${_t}>\n")
    list(APPEND _archive_deps ${_t})
  endif()
endforeach()
string(APPEND _mri "SAVE\nEND\n")
file(GENERATE OUTPUT "${_pkg_dir}/merge.mri" CONTENT "${_mri}")
add_custom_command(OUTPUT "${_archive}"
  COMMAND ${CMAKE_COMMAND} -E rm -f "${_archive}"
  COMMAND ${CMAKE_AR} -M < "${_pkg_dir}/merge.mri"
  DEPENDS ${_archive_deps} "${_pkg_dir}/merge.mri"
  COMMENT "luxir-lib: merging ${_archive_deps} into libluxir_lib.a"
  VERBATIM)
add_custom_target(luxir_lib_package ALL DEPENDS "${_archive}")

# Config and version files.
file(STRINGS "${LUXIR_LIB_ROOT}/sync/upstream.env" _ver REGEX "^UPSTREAM_VERSION=")
string(REGEX REPLACE "^UPSTREAM_VERSION=" "" LUXIR_LIB_VERSION "${_ver}")
set(LUXIR_LIB_FIND_DEPENDENCIES "${_find_deps}")
list(JOIN _links ";" LUXIR_LIB_INTERFACE_LINK_LIBRARIES)
list(JOIN _link_options ";" LUXIR_LIB_INTERFACE_LINK_OPTIONS)
set(_cmake_dir "lib/cmake/luxir_lib")
configure_package_config_file("${LUXIR_LIB_ROOT}/cmake/luxir_libConfig.cmake.in"
  "${_pkg_dir}/luxir_libConfig.cmake" INSTALL_DESTINATION "${_cmake_dir}")
write_basic_package_version_file("${_pkg_dir}/luxir_libConfigVersion.cmake"
  VERSION "${LUXIR_LIB_VERSION}" COMPATIBILITY SameMinorVersion)

install(FILES "${_archive}" DESTINATION lib COMPONENT luxir_lib)
install(DIRECTORY "${LUXIR_LIB_ROOT}/include/luxir_lib" DESTINATION include COMPONENT luxir_lib)
install(FILES "${_pkg_dir}/luxir_libConfig.cmake" "${_pkg_dir}/luxir_libConfigVersion.cmake"
  DESTINATION "${_cmake_dir}" COMPONENT luxir_lib)
install(FILES "${LUXIR_LIB_ROOT}/LICENSE" "${LUXIR_LIB_ROOT}/NOTICE"
  DESTINATION share/luxir_lib COMPONENT luxir_lib)
message(STATUS "luxir-lib: package ${LUXIR_LIB_VERSION}: ${_luxir_lib_internal}")
