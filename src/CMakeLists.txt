# The public facade: luxir_lib::luxir_lib. Included from ../CMakeLists.txt (absolute paths).
add_library(luxir_lib_api STATIC
  "${CMAKE_CURRENT_LIST_DIR}/collection.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/engine.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/error.cpp")
add_library(luxir_lib::luxir_lib ALIAS luxir_lib_api)
target_include_directories(luxir_lib_api PUBLIC
  "$<BUILD_INTERFACE:${LUXIR_LIB_ROOT}/include>" "$<INSTALL_INTERFACE:include>")
target_link_libraries(luxir_lib_api PUBLIC luxir_lib_engine)
# luxir_descriptors-style generated headers live in the upstream build tree.
target_include_directories(luxir_lib_api PRIVATE "${CMAKE_BINARY_DIR}/protos")
