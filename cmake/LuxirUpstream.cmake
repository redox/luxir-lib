# Helpers for using upstream's targets unmodified. See cmake/LuxirLibHook.cmake.

# luxir_lib_read_pin(<key> <outvar>): the value of UPSTREAM_<key> in sync/upstream.env.
# A pin move reconfigures: luxir_version() and the package versions come from it.
function(luxir_lib_read_pin key outvar)
  set(_env "${LUXIR_LIB_ROOT}/sync/upstream.env")
  file(STRINGS "${_env}" _line REGEX "^UPSTREAM_${key}=")
  string(REGEX REPLACE "^UPSTREAM_${key}=" "" _value "${_line}")
  set(${outvar} "${_value}" PARENT_SCOPE)
  set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_env}")
endfunction()

# luxir_lib_read_exclusions(<file> <outvar>): entries of a sync/exclude-*.txt file
# (path relative to upstream/, before the '#'), as a list.
function(luxir_lib_read_exclusions file outvar)
  set(_out "")
  file(STRINGS "${file}" _lines)
  foreach(_line IN LISTS _lines)
    string(STRIP "${_line}" _line)
    if(_line STREQUAL "" OR _line MATCHES "^#")
      continue()
    endif()
    string(REGEX REPLACE "[ \t]*#.*$" "" _entry "${_line}")
    list(APPEND _out "${_entry}")
  endforeach()
  set(${outvar} "${_out}" PARENT_SCOPE)
  set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
endfunction()

# luxir_lib_carve(<target> <exclusion file>): remove the excluded upstream paths
# (files or directories) from an upstream target's SOURCES.
function(luxir_lib_carve target exclusion_file)
  luxir_lib_read_exclusions("${exclusion_file}" _entries)
  get_target_property(_srcs ${target} SOURCES)
  get_target_property(_dir ${target} SOURCE_DIR)
  set(_kept "")
  set(_removed 0)
  foreach(_src IN LISTS _srcs)
    set(_abs "${_src}")
    if(NOT IS_ABSOLUTE "${_abs}" AND NOT _abs MATCHES "^\\$<")
      set(_abs "${_dir}/${_src}")
    endif()
    cmake_path(NORMAL_PATH _abs)
    set(_drop FALSE)
    foreach(_e IN LISTS _entries)
      cmake_path(SET _ex NORMALIZE "${CMAKE_SOURCE_DIR}/${_e}")
      string(REGEX REPLACE "/$" "" _ex "${_ex}")
      string(FIND "${_abs}" "${_ex}/" _prefix)
      if(_abs STREQUAL _ex OR _prefix EQUAL 0)
        set(_drop TRUE)
        break()
      endif()
    endforeach()
    if(_drop)
      math(EXPR _removed "${_removed} + 1")
    else()
      list(APPEND _kept "${_src}")
    endif()
  endforeach()
  set_property(TARGET ${target} PROPERTY SOURCES "${_kept}")
  message(STATUS "luxir-lib: carved ${_removed} excluded sources out of ${target}")
endfunction()

# luxir_lib_all_targets(<dir> <outvar>): every target defined in <dir> and its
# subdirectories.
function(luxir_lib_all_targets dir outvar)
  get_property(_out DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
  get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(_d IN LISTS _subdirs)
    luxir_lib_all_targets("${_d}" _nested)
    list(APPEND _out ${_nested})
  endforeach()
  set(${outvar} "${_out}" PARENT_SCOPE)
endfunction()

# luxir_lib_exclude_from_all(<targets...>): our targets pull in what they need.
function(luxir_lib_exclude_from_all)
  foreach(_t IN LISTS ARGN)
    get_target_property(_type ${_t} TYPE)
    if(NOT _type STREQUAL "INTERFACE_LIBRARY")
      set_property(TARGET ${_t} PROPERTY EXCLUDE_FROM_ALL TRUE)
    endif()
  endforeach()
endfunction()

# luxir_lib_strip_native_march(<targets...>): upstream compiles build-time tools with
# -march=native (luxir_runs_during_build). Under Docker on Apple silicon, GCC's
# native detection names extensions the image's assembler does not know, so those
# compiles fail. When a probe compile with -march=native fails, drop the flag from
# every target's COMPILE_OPTIONS (the tools then use the tree-wide CPU target).
function(luxir_lib_strip_native_march)
  include(CheckCXXCompilerFlag)
  check_cxx_compiler_flag(-march=native LUXIR_LIB_MARCH_NATIVE_WORKS)
  if(LUXIR_LIB_MARCH_NATIVE_WORKS)
    return()
  endif()
  message(STATUS "luxir-lib: -march=native does not assemble here; using the tree-wide CPU target for build tools")
  foreach(_t IN LISTS ARGN)
    get_target_property(_opts ${_t} COMPILE_OPTIONS)
    if(_opts)
      list(REMOVE_ITEM _opts -march=native)
      set_property(TARGET ${_t} PROPERTY COMPILE_OPTIONS "${_opts}")
    endif()
  endforeach()
endfunction()
