# A standalone project consuming luxir-lib as a package, the way an embedder would.
# With vcpkg:  cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
#              (vcpkg.json + vcpkg-configuration.json here pull the luxir-lib port)
# Installed:   cmake -B build -S . -DCMAKE_PREFIX_PATH=<luxir-lib prefix>;<deps prefix>
#              (what tools/lx test install does)
cmake_minimum_required(VERSION 3.25)
project(luxir_lib_consumer CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(luxir_lib CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE luxir_lib::luxir_lib)
