#!/usr/bin/env bash
# Builds or fetches everything `make PLATFORM=windows` links, for Windows x64 with MinGW-w64
# (Ubuntu: apt install mingw-w64 g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix cmake):
#
#   packaging/windows/build-deps.sh [prefix]          (default: /opt/plunder-win64)
#
#   zlib, bzip2, xz, OpenSSL, libcurl, libarchive   scripts/build-deps.sh, static (same pinned
#                                                   versions as the handheld builds)
#   libwebp (decoder), json-c                       built here, static
#   SDL2, SDL2_ttf, SDL2_image, SDL2_mixer          libsdl-org's prebuilt MinGW packages (DLLs,
#                                                   shipped next to Plunder.exe)
#
# Every download is checked against its SHA-256. DEPS_CACHE (a folder of tarballs) is used
# before the network, as in scripts/build-deps.sh.
set -euo pipefail

PREFIX=${1:-/opt/plunder-win64}
HOST=x86_64-w64-mingw32
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
JOBS=$(nproc 2>/dev/null || echo 2)

# The posix thread model: std::thread / std::mutex (the default win32 one has neither on GCC < 13).
export CC=$HOST-gcc-posix CXX=$HOST-g++-posix AR=$HOST-ar RANLIB=$HOST-ranlib
command -v "$CC" > /dev/null || export CC=$HOST-gcc CXX=$HOST-g++

LIBWEBP=1.4.0     LIBWEBP_SHA=61f873ec69e3be1b99535634340d5bde750b2e4447caa1db9f61be3fd49ab1e5
JSONC=0.18        JSONC_SHA=876ab046479166b869afc6896d288183bbc0e5843f141200c677b3e8dfb11724
SDL2=2.30.10      SDL2_SHA=a7763f9439ea25685b053e9257dac1eac012e5cd0824f1a801b27b1d92ebe321
SDL2_TTF=2.22.0   SDL2_TTF_SHA=7e3edf46630bbfb1cb8bffd69a5456b037469ed7a20a75232caee0b1752dc65b
SDL2_IMAGE=2.8.2  SDL2_IMAGE_SHA=9dc1348c36d94cbbd4702dd2f2e6ba151b9c835eb13d55ec6c03a9c2cb9b7748
SDL2_MIXER=2.8.0  SDL2_MIXER_SHA=4f426c9f0863707a1315333c7e41e0b56099fa412d26a27756ad8fa4ef0240ae

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

fetch() {   # fetch <url> <sha256> <file name>
    local file=${3:-${1##*/}}
    if [ -n "${DEPS_CACHE:-}" ] && [ -f "$DEPS_CACHE/$file" ]; then cp "$DEPS_CACHE/$file" "$work/$file"
    else curl -fsSL --retry 3 -o "$work/$file" "$1"; fi
    echo "$2  $work/$file" | sha256sum -c - > /dev/null || { echo "checksum mismatch: $file" >&2; exit 1; }
    tar -xf "$work/$file" -C "$work"
}

mkdir -p "$PREFIX/include" "$PREFIX/lib" "$PREFIX/bin"

echo "== static libraries (scripts/build-deps.sh)"
"$ROOT/scripts/build-deps.sh" "$PREFIX" "$HOST" mingw64

echo "== libwebp $LIBWEBP (decoder)"
fetch "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-$LIBWEBP.tar.gz" "$LIBWEBP_SHA"
make -C "$work/libwebp-$LIBWEBP" -f makefile.unix -j"$JOBS" CC="$CC" AR="$AR" src/libwebpdecoder.a > /dev/null
mkdir -p "$PREFIX/include/webp"
cp "$work/libwebp-$LIBWEBP"/src/webp/{decode.h,types.h} "$PREFIX/include/webp/"
cp "$work/libwebp-$LIBWEBP/src/libwebpdecoder.a" "$PREFIX/lib/"

echo "== json-c $JSONC"
fetch "https://s3.amazonaws.com/json-c_releases/releases/json-c-$JSONC.tar.gz" "$JSONC_SHA"
cmake -S "$work/json-c-$JSONC" -B "$work/json-c-build" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER="$CC" -DCMAKE_RC_COMPILER=$HOST-windres \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_TESTING=OFF -DDISABLE_EXTRA_LIBS=ON > /dev/null
cmake --build "$work/json-c-build" > /dev/null && cmake --install "$work/json-c-build" > /dev/null

echo "== SDL2 $SDL2, SDL2_ttf $SDL2_TTF, SDL2_image $SDL2_IMAGE, SDL2_mixer $SDL2_MIXER (MinGW packages)"
sdl() {   # sdl <repo> <tag> <package> <sha256>
    fetch "https://github.com/libsdl-org/$1/releases/download/release-$2/$3-devel-$2-mingw.tar.gz" "$4"
    cp -r "$work/$3-$2/$HOST"/{include,lib,bin} "$PREFIX/"
}
sdl SDL "$SDL2" SDL2 "$SDL2_SHA"
sdl SDL_ttf "$SDL2_TTF" SDL2_ttf "$SDL2_TTF_SHA"
sdl SDL_image "$SDL2_IMAGE" SDL2_image "$SDL2_IMAGE_SHA"
sdl SDL_mixer "$SDL2_MIXER" SDL2_mixer "$SDL2_MIXER_SHA"
# The packages' sdl2-config and .pc files carry their build machine's prefix.
sed -i "s|^prefix=.*|prefix=$PREFIX|" "$PREFIX"/lib/pkgconfig/*.pc "$PREFIX/bin/sdl2-config" 2>/dev/null || true

echo "== done: $PREFIX"
ls "$PREFIX/lib"/*.a "$PREFIX/bin"/*.dll
