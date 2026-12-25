# Upstream's container triplet with position-independent code, for the dependencies
# of the C archive: it is linked into PIE executables and shared libraries
# (tools/lx build dist, tools/pic/deps.sh). Everything is localized by the prelink, so
# -fno-semantic-interposition costs nothing and keeps inlining.
include("${CMAKE_CURRENT_LIST_DIR}/../../upstream/deps/triplets/arm64-linux-luxir-v8.cmake")
set(VCPKG_C_FLAGS "-fPIC -fno-semantic-interposition ${VCPKG_C_FLAGS}")
set(VCPKG_CXX_FLAGS "-fPIC -fno-semantic-interposition ${VCPKG_CXX_FLAGS}")
# The C archive is built Release only (tools/lx build dist): no debug libraries.
set(VCPKG_BUILD_TYPE release)
list(APPEND VCPKG_HASH_ADDITIONAL_FILES "${CMAKE_CURRENT_LIST_FILE}")
