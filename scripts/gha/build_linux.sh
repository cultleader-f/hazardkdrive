#!/bin/bash
# GitHub Actions, ubuntu-22.04: SDL3, then hazardkdrive and the game SDKs (i386),
# packed into artifacts/hazardkdrive-linux-i386.tar.gz.
set -euo pipefail

cd "$GITHUB_WORKSPACE"
N=$(nproc)
DIST=hazardkdrive-linux-i386

# SDL3, 32-bit, into SDL3_linux/
export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig
CC="gcc -m32" CXX="g++ -m32" cmake -S SDL3_src -B SDL3_src/build -GNinja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX="$PWD/SDL3_linux" \
	-DCMAKE_INSTALL_LIBDIR=lib \
	-DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
ninja -C SDL3_src/build -j$((N+1)) install

# hazardkdrive, FAKK2's and Alice's cgame and fgame
python3 waf configure --sdl3=SDL3_linux
python3 waf build -j"$N"
python3 waf install --destdir="$DIST"

# hazardkdrive finds libSDL3 next to itself ($ORIGIN rpath)
cp -L SDL3_linux/lib/libSDL3.so.0 "$DIST/"
cp scripts/gha/linux/README-linux.txt "$DIST/"

mkdir -p artifacts
tar -czvf "artifacts/$DIST.tar.gz" "$DIST"
