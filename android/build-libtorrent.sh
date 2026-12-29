#!/usr/bin/env bash
# Torrents for the Android app: Boost's headers and libtorrent-rasterbar, static, for arm64
# (API $ANDROID_API), against the OpenSSL scripts/build-deps.sh built into PREFIX. The same
# pinned versions as the Windows build (packaging/windows/build-deps.sh). Run by android/Dockerfile:
#   android/build-libtorrent.sh /deps/arm64
# Every download is checked against its SHA-256; DEPS_CACHE (a folder of tarballs) is used first.
set -euo pipefail

PREFIX=${1:-/deps/arm64}
API=${ANDROID_API:-26}
JOBS=$(nproc 2>/dev/null || echo 2)
CMAKE=${CMAKE:-$(ls -d "$ANDROID_HOME"/cmake/*/bin | tail -1)/cmake}
NINJA=$(dirname "$CMAKE")/ninja

BOOST=1.86.0      BOOST_SHA=a4d99d032ab74c9c5e76eddcecc4489134282245fffa7e079c5804b92b45f51d
LIBTORRENT=2.0.11 LIBTORRENT_SHA=f0db58580f4f29ade6cc40fa4ba80e2c9a70c90265cd77332d3cdec37ecf1e6d

work=$(mktemp -d)
fetch() {   # url sha256: unpacked into $work
    local url=$1 sha=$2 name=${1##*/} file
    file="$work/$name"
    if [ -n "${DEPS_CACHE:-}" ] && [ -f "$DEPS_CACHE/$name" ]; then cp "$DEPS_CACHE/$name" "$file"
    else curl -fsSL --retry 3 -o "$file" "$url"; fi
    echo "$sha  $file" | sha256sum -c - > /dev/null
    tar -xf "$file" -C "$work"
}

echo "== Boost $BOOST headers, libtorrent-rasterbar $LIBTORRENT (android-arm64, API $API)"
fetch "https://github.com/boostorg/boost/releases/download/boost-$BOOST/boost-$BOOST-b2-nodocs.tar.xz" "$BOOST_SHA"
fetch "https://github.com/arvidn/libtorrent/releases/download/v$LIBTORRENT/libtorrent-rasterbar-$LIBTORRENT.tar.gz" "$LIBTORRENT_SHA"
mkdir -p "$PREFIX/include"
rm -rf "$PREFIX/include/boost" && cp -r "$work/boost-$BOOST/boost" "$PREFIX/include/"
# c++_static: as the app (android/app/build.gradle).
"$CMAKE" -S "$work/libtorrent-rasterbar-$LIBTORRENT" -B "$work/lt-build" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM="android-$API" -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_CXX_STANDARD=17 \
    -DCMAKE_FIND_ROOT_PATH="$PREFIX" \
    -DBoost_INCLUDE_DIR="$PREFIX/include" -DBoost_NO_SYSTEM_PATHS=ON \
    -DOPENSSL_ROOT_DIR="$PREFIX" -DOPENSSL_USE_STATIC_LIBS=ON \
    -DOPENSSL_INCLUDE_DIR="$PREFIX/include" -DOPENSSL_SSL_LIBRARY="$PREFIX/lib/libssl.a" -DOPENSSL_CRYPTO_LIBRARY="$PREFIX/lib/libcrypto.a" \
    -DBUILD_SHARED_LIBS=OFF -Dencryption=ON -Ddeprecated-functions=OFF -Dbuild_tests=OFF -Dbuild_examples=OFF \
    -Dbuild_tools=OFF -Dpython-bindings=OFF > /dev/null
"$CMAKE" --build "$work/lt-build" -j"$JOBS" > /dev/null
"$CMAKE" --install "$work/lt-build" > /dev/null
# The compile definitions libtorrent was built with: the app must use the same (jni/CMakeLists.txt).
sed -n 's/^Cflags://p' "$PREFIX/lib/pkgconfig/libtorrent-rasterbar.pc" | tr ' ' '\n' | sed -n 's/^-D//p' > "$PREFIX/lib/libtorrent-defines.txt"
mkdir -p "$PREFIX/share/licenses/plunder"
cp "$work/libtorrent-rasterbar-$LIBTORRENT/LICENSE" "$PREFIX/share/licenses/plunder/libtorrent-rasterbar.txt"
cp "$work/boost-$BOOST/LICENSE_1_0.txt" "$PREFIX/share/licenses/plunder/boost.txt"
echo "libtorrent defines: $(tr '\n' ' ' < "$PREFIX/lib/libtorrent-defines.txt")"
cd / && rm -rf "$work"
