#!/bin/bash
# Build FlameRobin on openSUSE with system libraries (no vcpkg), against the
# GTK3 flavour of wxWidgets so that it runs on Wayland and HiDPI screens.
# See "openSUSE" in BUILD.md.
#
#   utils/build-opensuse.sh [install prefix, default /usr/local]
#
# Everything is built under build-opensuse/ in the source tree; nothing is
# installed on the system.

set -euo pipefail

SRC=$(cd "$(dirname "$0")/.." && pwd)
OUT=$SRC/build-opensuse
PREFIX=${1:-/usr/local}

die() { echo "build-opensuse: $*" >&2; exit 1; }

first_lib() {
    local candidate
    for candidate in "$@"; do
        if [ -e "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 0
}

for cmd in cmake ninja g++ git patch wx-config; do
    command -v "$cmd" >/dev/null || die "$cmd not found (see BUILD.md)"
done
case $(wx-config --selected-config) in
    gtk3-*) ;;
    *) die "wx-config is not the GTK3 one: install wxGTK3-3_2-devel" ;;
esac
[ -f /usr/include/boost/dll.hpp ] || die "Boost headers not found: install boost-devel"
[ -f /usr/include/nlohmann/json.hpp ] || die "nlohmann/json.hpp not found: install nlohmann_json-devel"
[ -f /usr/include/firebird/Interface.h ] || die "Firebird headers not found"
FBCLIENT=$(first_lib /usr/lib64/libfbclient.so /usr/lib64/libfbclient.so.*)
[ -n "$FBCLIENT" ] || die "libfbclient not found in /usr/lib64"
# the unversioned name comes with libboost_filesystem-devel, else use the library itself
BOOSTFS=$(first_lib /usr/lib64/libboost_filesystem.so /usr/lib64/libboost_filesystem.so.*)
[ -n "$BOOSTFS" ] || die "libboost_filesystem not found: install libboost_filesystem-devel"

git -C "$SRC" submodule update --init src/fb-cpp

rm -rf "$OUT/fb-cpp-src" "$OUT/fb-cpp-build" "$OUT/prefix" "$OUT/cmake"
mkdir -p "$OUT/cmake"

# fb-cpp and Firebird ship no CMake package for the system client library
cat > "$OUT/cmake/firebirdConfig.cmake" <<EOF
foreach(_name firebird firebird::firebird)
  if(NOT TARGET \${_name})
    add_library(\${_name} INTERFACE IMPORTED)
    set_target_properties(\${_name} PROPERTIES
      INTERFACE_LINK_LIBRARIES "$FBCLIENT"
      INTERFACE_INCLUDE_DIRECTORIES /usr/include)
  endif()
endforeach()
set(firebird_FOUND TRUE)
EOF

# fb-cpp, with the same changes as the vcpkg port, on a copy of the submodule
cp -a "$SRC/src/fb-cpp" "$OUT/fb-cpp-src"
rm -rf "$OUT/fb-cpp-src/.git"
patch -d "$OUT/fb-cpp-src" -p1 < "$SRC/ports/fb-cpp/fb-cpp-flamerobin.patch"
sed -i -e '/CMAKE_TOOLCHAIN_FILE/d' -e 's/VERSION 0\.0\.2/VERSION 1.0.0/' \
    "$OUT/fb-cpp-src/CMakeLists.txt"

cmake -S "$OUT/fb-cpp-src" -B "$OUT/fb-cpp-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT/prefix" \
    -Dfirebird_DIR="$OUT/cmake" -DBUILD_TESTING=OFF \
    -DFB_CPP_USE_BOOST_DLL=ON -DFB_CPP_USE_BOOST_MULTIPRECISION=ON
cmake --build "$OUT/fb-cpp-build"
cmake --install "$OUT/fb-cpp-build"

FBCPP_CONFIG=$(find "$OUT/prefix" -name fb-cppConfig.cmake -print -quit)
[ -n "$FBCPP_CONFIG" ] || die "fb-cppConfig.cmake not found under $OUT/prefix"
FBCPP_DIR=$(dirname "$FBCPP_CONFIG")
cmake -S "$SRC" -B "$OUT/flamerobin" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DENABLE_VCPKG=OFF \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -Dfb-cpp_DIR="$FBCPP_DIR" -Dfirebird_DIR="$OUT/cmake" \
    -DFR_BOOST_FILESYSTEM_LIBRARY="$BOOSTFS"
cmake --build "$OUT/flamerobin" --target flamerobin

cat <<EOF

Built: $OUT/flamerobin/flamerobin
Try it without installing:  "$OUT/flamerobin/flamerobin" -h "$SRC"
Install to $PREFIX:  sudo cmake --install "$OUT/flamerobin"
EOF
