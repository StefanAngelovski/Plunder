#!/usr/bin/env bash
# Builds the libraries Plunder links statically, for one target:
#   zlib, bzip2, liblzma (xz)   compression, used by libarchive (and zlib by curl)
#   OpenSSL                     TLS for libcurl
#   libcurl                     every HTTP request (pages, covers, downloads, updates)
#   libarchive                  extracting downloaded .zip/.7z/.rar
#
#   scripts/build-deps.sh <prefix> <host triple> <openssl target>
#
# The compiler comes from the environment (CC, AR, RANLIB), e.g. for the Trimui:
#   CC=aarch64-linux-gnu-gcc AR=aarch64-linux-gnu-ar RANLIB=aarch64-linux-gnu-ranlib \
#   scripts/build-deps.sh /sdk/deps aarch64-linux-gnu linux-aarch64
# Results: <prefix>/include and <prefix>/lib/*.a. Versions are pinned and every
# download is checked against its SHA-256, so all builds (Trimui, Knulli,
# Android) use the same, known sources.
set -euo pipefail

PREFIX=${1:?usage: build-deps.sh <prefix> <host triple> <openssl target>}
HOST=${2:?host triple, e.g. aarch64-linux-gnu}
OPENSSL_TARGET=${3:?openssl target, e.g. linux-aarch64 (may include -D flags)}
: "${CC:?set CC}" "${AR:?set AR}" "${RANLIB:?set RANLIB}"
JOBS=$(nproc 2>/dev/null || echo 2)

ZLIB=1.4             ZLIB_SHA=02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584
BZIP2=1.0.8          BZIP2_SHA=ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
XZ=5.8.4             XZ_SHA=0014c7886930454fe8bd4228665b51af55eeae560ea135c9c4cd33f55b2591d9
OPENSSL=3.5.9        OPENSSL_SHA=603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a
CURL=8.23.0          CURL_SHA=8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5
LIBARCHIVE=3.8.11    LIBARCHIVE_SHA=a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

# fetch <url> <sha256>: download into the work dir, verify, unpack.
fetch() {
    local file=${1##*/}
    # DEPS_CACHE: a folder of already downloaded tarballs (still checked below).
    if [ -n "${DEPS_CACHE:-}" ] && [ -f "$DEPS_CACHE/$file" ]; then cp "$DEPS_CACHE/$file" "$file"
    else curl -fsSL --retry 3 -o "$file" "$1"; fi
    echo "$2  $file" | sha256sum -c - > /dev/null || { echo "checksum mismatch: $file" >&2; exit 1; }
    tar -xf "$file"
}

mkdir -p "$PREFIX/include" "$PREFIX/lib"
export CPPFLAGS="-I$PREFIX/include" LDFLAGS="-L$PREFIX/lib" PKG_CONFIG=false
CFLAGS="${CFLAGS:--O2} -fPIC"; export CFLAGS

echo "== zlib $ZLIB"
fetch "https://github.com/madler/zlib/releases/download/v$ZLIB/zlib-$ZLIB.tar.gz" "$ZLIB_SHA"
(cd "zlib-$ZLIB" && CHOST="$HOST" ./configure --static --prefix="$PREFIX" > /dev/null && make -j"$JOBS" libz.a > /dev/null && make install > /dev/null)

echo "== bzip2 $BZIP2"
fetch "https://sourceware.org/pub/bzip2/bzip2-$BZIP2.tar.gz" "$BZIP2_SHA"
(cd "bzip2-$BZIP2" && make -j"$JOBS" CC="$CC" AR="$AR" RANLIB="$RANLIB" CFLAGS="$CFLAGS -D_FILE_OFFSET_BITS=64" libbz2.a > /dev/null &&
    cp bzlib.h "$PREFIX/include/" && cp libbz2.a "$PREFIX/lib/")

echo "== xz (liblzma) $XZ"
fetch "https://github.com/tukaani-project/xz/releases/download/v$XZ/xz-$XZ.tar.gz" "$XZ_SHA"
(cd "xz-$XZ" && ./configure --host="$HOST" --prefix="$PREFIX" --enable-static --disable-shared \
        --disable-xz --disable-xzdec --disable-lzmadec --disable-lzmainfo --disable-lzma-links \
        --disable-scripts --disable-doc --disable-nls > /dev/null &&
    make -j"$JOBS" > /dev/null && make install > /dev/null)

echo "== OpenSSL $OPENSSL"
fetch "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz" "$OPENSSL_SHA"
# $OPENSSL_TARGET may carry flags ("android-arm64 -D__ANDROID_API__=26"): split on purpose.
# shellcheck disable=SC2086
(cd "openssl-$OPENSSL" && ./Configure $OPENSSL_TARGET no-shared no-tests no-docs no-apps no-module \
        --prefix="$PREFIX" --libdir=lib > /dev/null &&
    make -j"$JOBS" build_libs > /dev/null && make install_dev > /dev/null)

echo "== curl $CURL"
fetch "https://curl.se/download/curl-$CURL.tar.xz" "$CURL_SHA"
# Static OpenSSL needs libdl (and on glibc libpthread; Android has threads in libc).
# Windows (MinGW-w64) has no libdl: static OpenSSL needs Winsock, GDI and the crypto API there.
case "$HOST" in *android*) SSL_LIBS="-ldl" ;; *mingw*) SSL_LIBS="-lws2_32 -lgdi32 -lcrypt32" ;; *) SSL_LIBS="-ldl -lpthread" ;; esac
(cd "curl-$CURL" && LIBS="$SSL_LIBS" ./configure --host="$HOST" --prefix="$PREFIX" --enable-static --disable-shared \
        --with-openssl="$PREFIX" --with-zlib="$PREFIX" \
        --without-libpsl --without-brotli --without-zstd --without-nghttp2 --without-libidn2 --without-libssh2 \
        --disable-ldap --disable-ldaps --disable-rtsp --disable-dict --disable-telnet --disable-tftp --disable-pop3 \
        --disable-imap --disable-smtp --disable-gopher --disable-mqtt --disable-manual --disable-docs \
        --without-ca-bundle --without-ca-path > /dev/null &&
    make -j"$JOBS" -C lib > /dev/null && make -C lib install > /dev/null && make -C include install > /dev/null)

echo "== libarchive $LIBARCHIVE"
fetch "https://github.com/libarchive/libarchive/releases/download/v$LIBARCHIVE/libarchive-$LIBARCHIVE.tar.xz" "$LIBARCHIVE_SHA"
# Android: archive.h includes android_lf.h (large-file shims) from contrib/; the app needs it too.
case "$HOST" in *android*)
    cp "libarchive-$LIBARCHIVE/contrib/android/include/android_lf.h" "$PREFIX/include/"
    LA_CPPFLAGS="$CPPFLAGS -I$PWD/libarchive-$LIBARCHIVE/contrib/android/include" ;;
  *) LA_CPPFLAGS="$CPPFLAGS" ;;
esac
(cd "libarchive-$LIBARCHIVE" && CPPFLAGS="$LA_CPPFLAGS" ./configure --host="$HOST" --prefix="$PREFIX" --enable-static --disable-shared \
        --disable-bsdtar --disable-bsdcpio --disable-bsdcat --disable-bsdunzip --disable-acl --disable-xattr \
        --with-zlib --with-bz2lib --with-lzma \
        --without-openssl --without-nettle --without-mbedtls --without-xml2 --without-expat \
        --without-lz4 --without-zstd --without-iconv --without-cng > /dev/null &&
    make -j"$JOBS" libarchive.la > /dev/null && make install-libLTLIBRARIES install-includeHEADERS > /dev/null)

echo "== done: $PREFIX"
ls "$PREFIX/lib"/*.a
