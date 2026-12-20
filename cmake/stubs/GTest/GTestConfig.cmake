# Stub GTest package for LUXIR_LIB_TESTS=OFF (package and vcpkg port builds, where the
# `tests` feature and so gtest are not installed). Upstream's test directories still
# call find_package(GTest); their targets are EXCLUDE_FROM_ALL and never built.
set(GTest_FOUND TRUE)
foreach(_t gtest gtest_main gmock gmock_main)
  if(NOT TARGET GTest::${_t})
    add_library(GTest::${_t} INTERFACE IMPORTED)
  endif()
endforeach()
