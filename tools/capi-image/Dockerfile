# The C consumer image: links prelinked luxir-lib archives with clang and the distro's
# own libstdc++ (Ubuntu 24.04: clang 18, GCC 13 runtime), the way an embedder would,
# with nothing of the dev image's GCC 16 in reach. Used by `tools/lx test gate`.
FROM ubuntu:24.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      clang cmake ninja-build binutils python3 libstdc++-13-dev libc6-dev \
 && rm -rf /var/lib/apt/lists/*
