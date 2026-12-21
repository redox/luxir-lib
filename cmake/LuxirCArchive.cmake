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
    RULE_LAUNCH_LINK "python3 ${LUXIR_LIB_ROOT}/tools/prelink/prelink.py --platform ${platform} --header ${header} --archive ${archive} ${runtime} --")
endfunction()
