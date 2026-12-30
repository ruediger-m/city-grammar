# How vcpkg builds the libraries on Linux: as its own triplet x64-linux-release does, but never
# merging a multiplication and an addition into one step, as cmake/CompilerSettings.cmake asks of
# our own code. Clipper2 rounds the points of a Layout, and GCC on GitHub's Linux machines builds
# for processors that can merge the two, so that some Lots came out different there (ADR 0001).
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Linux)
set(VCPKG_BUILD_TYPE release)
# vcpkg wants both or neither.
set(VCPKG_C_FLAGS "-ffp-contract=off")
set(VCPKG_CXX_FLAGS "-ffp-contract=off")
