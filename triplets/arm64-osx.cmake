set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)

# The Firebird client loads ICU at run time, a static library is of no use
if(PORT STREQUAL "icu")
    set(VCPKG_LIBRARY_LINKAGE dynamic)
endif()
