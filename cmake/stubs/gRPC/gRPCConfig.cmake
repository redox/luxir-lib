# luxir-lib stub for find_package(gRPC). Upstream's CMake requires gRPC for the
# gRPC transport, which luxir-lib excludes (sync/exclude-src.txt). These empty
# INTERFACE targets satisfy upstream's link lines without linking gRPC, so the
# engine provably builds without it. Add a target here when upstream starts
# naming a new one (the configure error says which).
set(gRPC_FOUND TRUE)
set(gRPC_VERSION 0.0.0-luxir-lib-stub)
foreach(_t grpc grpc++ grpc++_reflection grpc_unsecure grpc++_unsecure gpr)
  if(NOT TARGET gRPC::${_t})
    add_library(gRPC::${_t} INTERFACE IMPORTED)
  endif()
endforeach()
