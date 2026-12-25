# The shipped C archive: libluxir_c.a, one relocatable object holding the engine, its
# dependencies and GCC's C++ runtime, with only luxir.h's functions global (tools/prelink).
#
# Building luxir_c_prelinked links a probe executable through tools/prelink/prelink.py,
# which CMake hands the full link line (every archive and link option luxir_lib_c carries)
# and which writes ${CMAKE_BINARY_DIR}/luxir_c/libluxir_c.a instead of an executable.
#
# Only defined with LUXIR_JEMALLOC=OFF: the archive must not bring an allocator into the
# host. LUXIR_LIB_PIC_RUNTIME: GCC runtime archives rebuilt as PIC (tools/pic/runtime.sh).
set(LUXIR_LIB_PIC_RUNTIME "" CACHE PATH "PIC GCC runtime archives for the prelink (Linux dist)")

set(_header "${LUXIR_LIB_ROOT}/include/luxir_lib/luxir.h")
set(_prelink "${LUXIR_LIB_ROOT}/tools/prelink/prelink.py")
set(_archive "${CMAKE_BINARY_DIR}/luxir_c/libluxir_c.a")
set(_runtime "")
if(LUXIR_LIB_PIC_RUNTIME)
  set(_runtime "--runtime-dir ${LUXIR_LIB_PIC_RUNTIME}")
endif()
if(APPLE)
  set(_platform macos)
  # Accelerate (vector math), CoreFoundation and Security (curl, time zones),
  # SystemConfiguration (curl's proxy lookup), libiconv: all part of macOS.
  set(LUXIR_C_SYSTEM_LIBS "-framework Accelerate;-framework CoreFoundation;-framework Security;-framework SystemConfiguration;iconv")
else()
  set(_platform linux)
  set(LUXIR_C_SYSTEM_LIBS "m;pthread;dl")
endif()

add_executable(luxir_c_prelinked EXCLUDE_FROM_ALL "${LUXIR_LIB_ROOT}/src/c/prelink_anchor.c")
target_link_libraries(luxir_c_prelinked PRIVATE luxir_lib_c)
set_target_properties(luxir_c_prelinked PROPERTIES
  LINKER_LANGUAGE CXX
  RULE_LAUNCH_LINK "python3 ${_prelink} --platform ${_platform} --header ${_header} --archive ${_archive} ${_runtime} --"
  # The launcher's inputs: a new script or export list relinks the archive.
  LINK_DEPENDS "${_prelink};${_header}")

# Install component luxir_c: the header, the archive, a package config defining
# luxir_lib::c, LICENSE and NOTICE. Excluded from a plain install: cmake --install <dir>
# --component luxir_c after building luxir_c_prelinked (tools/lx test capi-consumer).
set(_pkg "${CMAKE_BINARY_DIR}/luxir_c/package")
include(CMakePackageConfigHelpers)
configure_file("${LUXIR_LIB_ROOT}/cmake/luxir_cConfig.cmake.in" "${_pkg}/luxir_cConfig.cmake" @ONLY)
write_basic_package_version_file("${_pkg}/luxir_cConfigVersion.cmake" VERSION "${LUXIR_LIB_VERSION}"
  COMPATIBILITY SameMinorVersion)
install(FILES "${_header}" DESTINATION include/luxir_lib COMPONENT luxir_c EXCLUDE_FROM_ALL)
install(FILES "${_archive}" DESTINATION lib COMPONENT luxir_c EXCLUDE_FROM_ALL)
install(FILES "${_pkg}/luxir_cConfig.cmake" "${_pkg}/luxir_cConfigVersion.cmake"
  DESTINATION lib/cmake/luxir_c COMPONENT luxir_c EXCLUDE_FROM_ALL)
install(FILES "${LUXIR_LIB_ROOT}/LICENSE" "${LUXIR_LIB_ROOT}/NOTICE"
  DESTINATION share/luxir_lib COMPONENT luxir_c EXCLUDE_FROM_ALL)
