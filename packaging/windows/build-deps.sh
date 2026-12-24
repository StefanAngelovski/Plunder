#!/usr/bin/env bash
# Builds or fetches everything `make PLATFORM=windows` links, for Windows x64 with MinGW-w64
# (Ubuntu: apt install mingw-w64 g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix cmake ninja-build tcl unzip):
#
#   packaging/windows/build-deps.sh [prefix]          (default: /opt/plunder-win64)
#
#   zlib, bzip2, xz, OpenSSL, libcurl, libarchive   scripts/build-deps.sh, static (same pinned
#                                                   versions as the handheld builds)
#   libwebp (decoder), json-c                       built here, static
#   SQLite (store launchers' databases)             built here from the source tree, static
#   libtorrent-rasterbar (torrents), Boost headers  built here, static, against the OpenSSL above
#   SDL2, SDL2_ttf, SDL2_image, SDL2_mixer          libsdl-org's prebuilt MinGW packages (DLLs,
#                                                   shipped next to Plunder.exe)
#   WebView2 SDK                                    Microsoft's NuGet package: WebView2.h and
#                                                   WebView2Loader.dll (shipped next to Plunder.exe)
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
# SQLite: Debian's copy of the release source (sqlite.org's own download needs a SHA3 check).
SQLITE=3.45.1     SQLITE_SHA=e32e817f7b4166a301f60b14a711871bfab7d35c1d7e29b585dfc479ae150aa4
BOOST=1.86.0      BOOST_SHA=a4d99d032ab74c9c5e76eddcecc4489134282245fffa7e079c5804b92b45f51d
LIBTORRENT=2.0.11 LIBTORRENT_SHA=f0db58580f4f29ade6cc40fa4ba80e2c9a70c90265cd77332d3cdec37ecf1e6d
SDL2=2.30.10      SDL2_SHA=a7763f9439ea25685b053e9257dac1eac012e5cd0824f1a801b27b1d92ebe321
SDL2_TTF=2.22.0   SDL2_TTF_SHA=7e3edf46630bbfb1cb8bffd69a5456b037469ed7a20a75232caee0b1752dc65b
SDL2_IMAGE=2.8.2  SDL2_IMAGE_SHA=9dc1348c36d94cbbd4702dd2f2e6ba151b9c835eb13d55ec6c03a9c2cb9b7748
SDL2_MIXER=2.8.0  SDL2_MIXER_SHA=4f426c9f0863707a1315333c7e41e0b56099fa412d26a27756ad8fa4ef0240ae
# Microsoft's WebView2 SDK (NuGet): its headers and WebView2Loader.dll, for the built-in browser.
WEBVIEW2=1.0.4402.50 WEBVIEW2_SHA=ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b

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

echo "== SQLite $SQLITE"
fetch "http://archive.ubuntu.com/ubuntu/pool/main/s/sqlite3/sqlite3_$SQLITE.orig.tar.xz" "$SQLITE_SHA"
# The one-file amalgamation (needs tclsh), compiled for Windows.
(cd "$work" && mkdir -p sqlite-host && cd sqlite-host && CC=gcc CXX=g++ "$work/sqlite3-$SQLITE/configure" > /dev/null &&
    make sqlite3.c > /dev/null)
$CC -O2 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_THREADSAFE=1 -c "$work/sqlite-host/sqlite3.c" -o "$work/sqlite3.o"
$AR rcs "$PREFIX/lib/libsqlite3.a" "$work/sqlite3.o"
cp "$work/sqlite-host/sqlite3.h" "$PREFIX/include/"

echo "== Boost $BOOST headers, libtorrent-rasterbar $LIBTORRENT"
fetch "https://github.com/boostorg/boost/releases/download/boost-$BOOST/boost-$BOOST-b2-nodocs.tar.xz" "$BOOST_SHA"
fetch "https://github.com/arvidn/libtorrent/releases/download/v$LIBTORRENT/libtorrent-rasterbar-$LIBTORRENT.tar.gz" "$LIBTORRENT_SHA"
rm -rf "$PREFIX/include/boost" && cp -r "$work/boost-$BOOST/boost" "$PREFIX/include/"
cmake -S "$work/libtorrent-rasterbar-$LIBTORRENT" -B "$work/lt-build" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" -DCMAKE_RC_COMPILER=$HOST-windres \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_CXX_STANDARD=17 \
    -DCMAKE_FIND_ROOT_PATH="$PREFIX" -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
    -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
    -DBoost_INCLUDE_DIR="$PREFIX/include" -DBoost_NO_SYSTEM_PATHS=ON \
    -DOPENSSL_ROOT_DIR="$PREFIX" -DOPENSSL_USE_STATIC_LIBS=ON \
    -DBUILD_SHARED_LIBS=OFF -Dencryption=ON -Ddeprecated-functions=OFF -Dbuild_tests=OFF -Dbuild_examples=OFF \
    -Dbuild_tools=OFF -Dpython-bindings=OFF > /dev/null
cmake --build "$work/lt-build" -j"$JOBS" > /dev/null && cmake --install "$work/lt-build" > /dev/null
# Their notices ship in the zip's licenses/ folder (Makefile, windows_resources).
mkdir -p "$PREFIX/share/licenses/plunder"
cp "$work/libtorrent-rasterbar-$LIBTORRENT/LICENSE" "$PREFIX/share/licenses/plunder/libtorrent-rasterbar.txt"
cp "$work/boost-$BOOST/LICENSE_1_0.txt" "$PREFIX/share/licenses/plunder/boost.txt"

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

echo "== WebView2 SDK $WEBVIEW2"
# A NuGet package is a zip: fetch() can't unpack it.
wv2="$work/webview2.nupkg"
if [ -n "${DEPS_CACHE:-}" ] && [ -f "$DEPS_CACHE/microsoft.web.webview2.$WEBVIEW2.nupkg" ]; then
    cp "$DEPS_CACHE/microsoft.web.webview2.$WEBVIEW2.nupkg" "$wv2"
else
    curl -fsSL --retry 3 -o "$wv2" "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$WEBVIEW2/microsoft.web.webview2.$WEBVIEW2.nupkg"
fi
echo "$WEBVIEW2_SHA  $wv2" | sha256sum -c - > /dev/null || { echo "checksum mismatch: WebView2 SDK" >&2; exit 1; }
unzip -q -o "$wv2" 'build/native/include/*' 'build/native/x64/WebView2Loader.dll' 'LICENSE.txt' -d "$work/webview2"
cp "$work/webview2/build/native/include/"*.h "$PREFIX/include/"
cp "$work/webview2/build/native/x64/WebView2Loader.dll" "$PREFIX/bin/"
cp "$work/webview2/LICENSE.txt" "$PREFIX/share/licenses/plunder/webview2.txt"

echo "== done: $PREFIX"
ls "$PREFIX/lib"/*.a "$PREFIX/bin"/*.dll
