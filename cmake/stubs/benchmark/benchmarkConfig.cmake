# Stub google benchmark package for LUXIR_LIB_TESTS=OFF; see ../GTest/GTestConfig.cmake.
set(benchmark_FOUND TRUE)
foreach(_t benchmark benchmark_main)
  if(NOT TARGET benchmark::${_t})
    add_library(benchmark::${_t} INTERFACE IMPORTED)
  endif()
endforeach()
