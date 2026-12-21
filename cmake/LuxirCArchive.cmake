# Prelinked C archives: one relocatable object holding the engine, its dependencies and
# GCC's C++ runtime, with only the header's luxir_* functions global (tools/prelink).
#
# luxir_lib_prelink(<name> HEADER <header> LINK <targets...>)
#   adds the EXCLUDE_FROM_ALL target <name>_prelinked. Building it links a probe
#   executable through tools/prelink/prelink.py, which CMake hands the full link line
#   (every archive and link option the targets carry) and which writes
#   ${CMAKE_BINARY_DIR}/luxir_c/lib<name>.a instead of an executable.
#
# Never with jemalloc: the archive must not bring an allocator into the host.
# LUXIR_LIB_PIC_RUNTIME: GCC runtime archives rebuilt as PIC (tools/pic/runtime.sh).
set(LUXIR_LIB_PIC_RUNTIME "" CACHE PATH "PIC GCC runtime archives for the prelink (Linux dist)")

function(luxir_lib_prelink name)
  cmake_parse_arguments(PRELINK "" "HEADER" "LINK" ${ARGN})
  if(LUXIR_JEMALLOC)
    message(FATAL_ERROR "luxir_lib_prelink(${name}): configure with -DLUXIR_JEMALLOC=OFF (tools/lx build dist)")
  endif()
  if(NOT PRELINK_HEADER OR NOT PRELINK_LINK)
    message(FATAL_ERROR "luxir_lib_prelink(${name} HEADER <header> LINK <targets...>)")
  endif()
  cmake_path(ABSOLUTE_PATH PRELINK_HEADER BASE_DIRECTORY "${LUXIR_LIB_ROOT}" OUTPUT_VARIABLE header)
  if(APPLE)
    set(platform macos)
  else()
    set(platform linux)
  endif()
  set(archive "${CMAKE_BINARY_DIR}/luxir_c/lib${name}.a")
  set(runtime "")
  if(LUXIR_LIB_PIC_RUNTIME)
    set(runtime "--runtime-dir ${LUXIR_LIB_PIC_RUNTIME}")
  endif()
  add_executable(${name}_prelinked EXCLUDE_FROM_ALL "${LUXIR_LIB_ROOT}/src/c/prelink_anchor.c")
  target_link_libraries(${name}_prelinked PRIVATE ${PRELINK_LINK})
  set_target_properties(${name}_prelinked PROPERTIES
    LINKER_LANGUAGE CXX
    RULE_LAUNCH_LINK "python3 ${LUXIR_LIB_ROOT}/tools/prelink/prelink.py --platform ${platform} --header ${header} --archive ${archive} ${runtime} --"
    # The launcher's inputs: a new script or export list relinks the archive.
    LINK_DEPENDS "${LUXIR_LIB_ROOT}/tools/prelink/prelink.py;${header}")
endfunction()

# Install component <component> for the archive luxir_lib_prelink(<name>) writes: the
# header, lib<name>.a, a package config defining luxir_lib::c, LICENSE and NOTICE.
# Excluded from a plain install: cmake --install <dir> --component <component> after
# building <name>_prelinked (tools/lx test capi-consumer).
function(luxir_lib_install_c_archive name)
  cmake_parse_arguments(C "" "HEADER;COMPONENT;VERSION" "" ${ARGN})
  set(archive "${CMAKE_BINARY_DIR}/luxir_c/lib${name}.a")
  if(APPLE)
    # Accelerate (vector math), CoreFoundation and Security (curl, time zones),
    # SystemConfiguration (curl's proxy lookup), libiconv: all part of macOS.
    set(LUXIR_C_SYSTEM_LIBS "-framework Accelerate;-framework CoreFoundation;-framework Security;-framework SystemConfiguration;iconv")
  else()
    set(LUXIR_C_SYSTEM_LIBS "m;pthread;dl")
  endif()
  set(LUXIR_C_ARCHIVE_NAME "lib${name}.a")
  set(LUXIR_C_VERSION "${C_VERSION}")
  set(pkg "${CMAKE_BINARY_DIR}/luxir_c/package")
  configure_file("${LUXIR_LIB_ROOT}/cmake/luxir_cConfig.cmake.in" "${pkg}/luxir_cConfig.cmake" @ONLY)
  include(CMakePackageConfigHelpers)
  write_basic_package_version_file("${pkg}/luxir_cConfigVersion.cmake" VERSION "${C_VERSION}"
    COMPATIBILITY SameMinorVersion)
  install(FILES "${LUXIR_LIB_ROOT}/${C_HEADER}" DESTINATION include/luxir_lib COMPONENT ${C_COMPONENT} EXCLUDE_FROM_ALL)
  install(FILES "${archive}" DESTINATION lib COMPONENT ${C_COMPONENT} EXCLUDE_FROM_ALL)
  install(FILES "${pkg}/luxir_cConfig.cmake" "${pkg}/luxir_cConfigVersion.cmake"
    DESTINATION lib/cmake/luxir_c COMPONENT ${C_COMPONENT} EXCLUDE_FROM_ALL)
  install(FILES "${LUXIR_LIB_ROOT}/LICENSE" "${LUXIR_LIB_ROOT}/NOTICE"
    DESTINATION share/luxir_lib COMPONENT ${C_COMPONENT} EXCLUDE_FROM_ALL)
endfunction()
