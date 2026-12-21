# The C ABI before prelinking: luxir_lib_c (luxir_lib::c_internal), linked by the C
# suite (tests/capi). Included from ../../CMakeLists.txt. The version comes from
# sync/upstream.env, like the package's (cmake/LuxirInstall.cmake, which jemalloc
# builds skip).
foreach(_key VERSION COMMIT)
  file(STRINGS "${LUXIR_LIB_ROOT}/sync/upstream.env" _luxir_c_line REGEX "^UPSTREAM_${_key}=")
  string(REGEX REPLACE "^UPSTREAM_${_key}=" "" _luxir_c_${_key} "${_luxir_c_line}")
endforeach()
set(LUXIR_C_LIB_VERSION "${_luxir_c_VERSION}")
set(LUXIR_LIB_UPSTREAM_COMMIT "${_luxir_c_COMMIT}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/version.h.in" "${CMAKE_BINARY_DIR}/luxir_c/version.h" @ONLY)

file(GLOB _luxir_c_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/*.cpp")
add_library(luxir_lib_c STATIC ${_luxir_c_sources})
add_library(luxir_lib::c_internal ALIAS luxir_lib_c)
target_include_directories(luxir_lib_c
  PUBLIC "${LUXIR_LIB_ROOT}/include"
  PRIVATE "${CMAKE_BINARY_DIR}/luxir_c" "${CMAKE_BINARY_DIR}/protos")
target_link_libraries(luxir_lib_c PUBLIC luxir_lib_engine)

# The shipped C archive: libluxir_c.a from luxir_lib_c and the whole engine, with only the
# header's functions global (tools/lx test capi-consumer; never built with jemalloc).
if(NOT LUXIR_JEMALLOC)
  luxir_lib_prelink(luxir_c HEADER include/luxir_lib/luxir.h LINK luxir_lib_c)
  luxir_lib_install_c_archive(luxir_c HEADER include/luxir_lib/luxir.h COMPONENT luxir_c
    VERSION "${LUXIR_C_LIB_VERSION}")
endif()
