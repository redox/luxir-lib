# The C ABI before prelinking: luxir_lib_c (luxir_lib::c_internal), linked by the C
# suite (tests/capi) and prelinked into libluxir_c.a (cmake/LuxirCArchive.cmake).
# Included from ../../CMakeLists.txt.
file(GLOB _luxir_c_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/*.cpp")
add_library(luxir_lib_c STATIC ${_luxir_c_sources})
add_library(luxir_lib::c_internal ALIAS luxir_lib_c)
target_include_directories(luxir_lib_c
  PUBLIC "${LUXIR_LIB_ROOT}/include"
  PRIVATE "${CMAKE_BINARY_DIR}/protos")
target_link_libraries(luxir_lib_c PUBLIC luxir_lib_engine)
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/version.cpp" PROPERTIES
  COMPILE_DEFINITIONS "LUXIR_C_VERSION=\"${LUXIR_LIB_VERSION}+${LUXIR_LIB_UPSTREAM_COMMIT}\"")
