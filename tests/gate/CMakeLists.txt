# Feasibility gate (C ABI plan, Task 2): the whole engine through the prelink recipe.
# include()d from the root CMakeLists.txt when jemalloc is off (tools/lx build dist).
add_library(luxir_gate STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/Gate.cpp")
target_link_libraries(luxir_gate PRIVATE luxir_lib_engine)
luxir_lib_prelink(luxir_gate HEADER tests/gate/gate.h LINK luxir_gate)
