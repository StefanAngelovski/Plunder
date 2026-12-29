# Android build environment for Plunder (arm64 APK).
#   docker build -t plunder-android -f android/Dockerfile .
#   docker run --rm -v "$PWD":/app plunder-android android/build.sh
# Holds: JDK 17, Android SDK + NDK, the SDL2 family / json-c / libwebp sources
# (built by the app's CMake), and libcurl/OpenSSL/libarchive prebuilt for
# Android by scripts/build-deps.sh, the same script and versions as the
# Trimui/Knulli builds. Every download is pinned and checksummed.
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        openjdk-17-jdk-headless ca-certificates curl unzip xz-utils make perl python3 file git \
    && rm -rf /var/lib/apt/lists/*

# --- Android SDK (command-line tools) + NDK -------------------------------------
ENV ANDROID_HOME=/opt/android-sdk
ARG CMDLINE_TOOLS=commandlinetools-linux-15859902_latest.zip
ARG CMDLINE_TOOLS_SHA256=4e4c464f145a7512b57d088ac6c278c03c9eea610886b35a5e0804e74eedf583
ARG NDK_VERSION=27.3.13750724
RUN mkdir -p $ANDROID_HOME/cmdline-tools && cd /tmp && \
    curl -fsSLO https://dl.google.com/android/repository/$CMDLINE_TOOLS && \
    echo "$CMDLINE_TOOLS_SHA256  $CMDLINE_TOOLS" | sha256sum -c - && \
    unzip -q $CMDLINE_TOOLS -d $ANDROID_HOME/cmdline-tools && mv $ANDROID_HOME/cmdline-tools/cmdline-tools $ANDROID_HOME/cmdline-tools/latest && \
    rm $CMDLINE_TOOLS && \
    yes | $ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager --licenses > /dev/null && \
    $ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager --install \
        "platforms;android-34" "build-tools;34.0.0" "cmake;3.22.1" "ndk;$NDK_VERSION" > /dev/null
ENV ANDROID_NDK_ROOT=$ANDROID_HOME/ndk/$NDK_VERSION
ENV ANDROID_NDK_HOME=$ANDROID_NDK_ROOT

# --- Sources the app's CMake builds (android/app/jni/CMakeLists.txt) -------------
WORKDIR /deps/src
RUN set -e; get() { curl -fsSL --retry 3 -o "$2" "$1"; echo "$3  $2" | sha256sum -c - > /dev/null; mkdir -p "$4"; tar -xf "$2" -C "$4" --strip-components=1; rm "$2"; }; \
    get https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz sdl.tgz \
        5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165 SDL2; \
    get https://github.com/libsdl-org/SDL_image/releases/download/release-2.8.12/SDL2_image-2.8.12.tar.gz img.tgz \
        393f5efb50536ec13ca4f4affb69cc9966d3c3f969e6c5e701faddf9f9785381 SDL2_image; \
    get https://github.com/libsdl-org/SDL_ttf/releases/download/release-2.24.0/SDL2_ttf-2.24.0.tar.gz ttf.tgz \
        0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd SDL2_ttf; \
    get https://github.com/libsdl-org/SDL_mixer/releases/download/release-2.8.2/SDL2_mixer-2.8.2.tar.gz mix.tgz \
        938dff531d00ace2296557a6599abe6f34599e2f34f0a4a08a397e2ccac8b8f7 SDL2_mixer; \
    get https://github.com/json-c/json-c/archive/refs/tags/json-c-0.19-20260627.tar.gz jsonc.tgz \
        f17a6d7d265cf840dfd8f0f46a606d98c6b5b26dc7cfe27275d1546a213086c8 json-c; \
    get https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.4.0.tar.gz webp.tgz \
        61f873ec69e3be1b99535634340d5bde750b2e4447caa1db9f61be3fd49ab1e5 libwebp
# Mozilla's CA list (via curl.se) for HTTPS: Android's own store isn't in a form OpenSSL reads.
ARG CACERT_DATE=2026-11-05
ARG CACERT_SHA256=427c064216761a1e72a8b30f0d954d08cb6e4435a82091fb865afd20c8497285
RUN curl -fsSL -o /deps/cacert.pem https://curl.se/ca/cacert-$CACERT_DATE.pem && \
    echo "$CACERT_SHA256  /deps/cacert.pem" | sha256sum -c -

# --- libcurl / OpenSSL / libarchive for Android (arm64, API 26) ------------------
ENV ANDROID_API=26
COPY scripts/build-deps.sh /tmp/build-deps.sh
RUN T=$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin && \
    PATH=$T:$PATH CC=aarch64-linux-android$ANDROID_API-clang AR=llvm-ar RANLIB=llvm-ranlib \
    /tmp/build-deps.sh /deps/arm64 aarch64-linux-android "android-arm64 -D__ANDROID_API__=$ANDROID_API" && \
    rm /tmp/build-deps.sh

# --- Torrents: Boost headers + libtorrent-rasterbar (arm64, against the OpenSSL above) --------
COPY android/build-libtorrent.sh /tmp/build-libtorrent.sh
RUN /tmp/build-libtorrent.sh /deps/arm64 && rm /tmp/build-libtorrent.sh

WORKDIR /app
