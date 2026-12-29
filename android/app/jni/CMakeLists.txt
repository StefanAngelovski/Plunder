# Native part of the Android app: libSDL2.so + libmain.so (Plunder and its
# libraries, linked statically). Run by Gradle; sources come from the
# plunder-android image (/deps, see android/Dockerfile).
cmake_minimum_required(VERSION 3.22)
project(Plunder C CXX)

set(PLUNDER_DEPS "/deps" CACHE PATH "Sources and prebuilt libraries from android/Dockerfile")
set(SRC_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(DEPS_SRC ${PLUNDER_DEPS}/src)
set(DEPS_LIB ${PLUNDER_DEPS}/arm64)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# --- SDL2 (shared: SDL's Java side loads libSDL2.so) -----------------------------
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory(${DEPS_SRC}/SDL2 SDL2)
# The static SDL2_image/ttf/mixer look for "SDL2::SDL2-static": give them the shared SDL2.
add_library(SDL2::SDL2-static ALIAS SDL2)

# Everything below is static, inside libmain.so.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

# --- SDL2_image: PNG/JPG through its built-in stb backend (WebP covers go through libwebp)
set(SDL2IMAGE_VENDORED OFF CACHE BOOL "" FORCE)
set(SDL2IMAGE_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2IMAGE_TESTS OFF CACHE BOOL "" FORCE)
set(SDL2IMAGE_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL2IMAGE_BACKEND_STB ON CACHE BOOL "" FORCE)
foreach(fmt AVIF JXL TIF WEBP SVG XCF XPM XV LBM PCX PNM QOI TGA GIF)
    set(SDL2IMAGE_${fmt} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL2IMAGE_PNG ON CACHE BOOL "" FORCE)
set(SDL2IMAGE_JPG ON CACHE BOOL "" FORCE)
set(SDL2IMAGE_BMP ON CACHE BOOL "" FORCE)
add_subdirectory(${DEPS_SRC}/SDL2_image SDL2_image)

# --- SDL2_ttf with its bundled FreeType ---------------------------------------------
set(SDL2TTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDL2TTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(SDL2TTF_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2TTF_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${DEPS_SRC}/SDL2_ttf SDL2_ttf)

# --- SDL2_mixer: only WAV is used (menu sounds) ---------------------------------------
set(SDL2MIXER_VENDORED OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_INSTALL OFF CACHE BOOL "" FORCE)
foreach(codec CMD FLAC GME MOD MP3 MIDI OPUS VORBIS WAVPACK)
    set(SDL2MIXER_${codec} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL2MIXER_WAVE ON CACHE BOOL "" FORCE)
add_subdirectory(${DEPS_SRC}/SDL2_mixer SDL2_mixer)

# --- json-c ------------------------------------------------------------------------
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_APPS OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(DISABLE_WERROR ON CACHE BOOL "" FORCE)
add_subdirectory(${DEPS_SRC}/json-c json-c)

# --- libwebp (decoder only) -------------------------------------------------------------
foreach(opt WEBP_BUILD_ANIM_UTILS WEBP_BUILD_CWEBP WEBP_BUILD_DWEBP WEBP_BUILD_GIF2WEBP WEBP_BUILD_IMG2WEBP
            WEBP_BUILD_VWEBP WEBP_BUILD_WEBPINFO WEBP_BUILD_WEBPMUX WEBP_BUILD_EXTRAS WEBP_BUILD_LIBWEBPMUX)
    set(${opt} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(${DEPS_SRC}/libwebp libwebp)

# --- Header layout the code expects: <SDL2/SDL.h>, <SDL2/SDL_image.h>, <json-c/json.h> ---
set(SHIM ${CMAKE_BINARY_DIR}/include-shim)
file(GLOB SDL_HEADERS ${DEPS_SRC}/SDL2/include/*.h)
file(COPY ${SDL_HEADERS} ${DEPS_SRC}/SDL2_image/include/SDL_image.h ${DEPS_SRC}/SDL2_ttf/SDL_ttf.h
          ${DEPS_SRC}/SDL2_mixer/include/SDL_mixer.h DESTINATION ${SHIM}/SDL2)
file(GLOB JSONC_HEADERS ${DEPS_SRC}/json-c/*.h)
file(COPY ${JSONC_HEADERS} ${CMAKE_BINARY_DIR}/json-c/json.h ${CMAKE_BINARY_DIR}/json-c/json_config.h
     DESTINATION ${SHIM}/json-c)

# --- Plunder ---------------------------------------------------------------------------
file(GLOB_RECURSE PLUNDER_SOURCES CONFIGURE_DEPENDS ${SRC_ROOT}/src/*.cpp)
add_library(main SHARED ${PLUNDER_SOURCES} ${SRC_ROOT}/src/scraper/engine/htmlq.c ${SRC_ROOT}/src/retro/RcHash.c)
# RetroAchievements' ROM hashing (vendored rcheevos) finds its own headers.
set_source_files_properties(${SRC_ROOT}/src/retro/RcHash.c PROPERTIES INCLUDE_DIRECTORIES
    "${SRC_ROOT}/third_party/rcheevos/include;${SRC_ROOT}/third_party/rcheevos/src")
target_compile_definitions(main PRIVATE PLUNDER_PLATFORM_ANDROID)
target_include_directories(main PRIVATE ${SRC_ROOT} ${SHIM} ${DEPS_LIB}/include ${DEPS_SRC}/libwebp/src)
target_link_libraries(main PRIVATE
    SDL2::SDL2 SDL2_image::SDL2_image-static SDL2_ttf::SDL2_ttf-static SDL2_mixer::SDL2_mixer-static
    json-c webpdecoder
    ${DEPS_LIB}/lib/libarchive.a ${DEPS_LIB}/lib/libcurl.a ${DEPS_LIB}/lib/libssl.a ${DEPS_LIB}/lib/libcrypto.a
    ${DEPS_LIB}/lib/liblzma.a ${DEPS_LIB}/lib/libbz2.a ${DEPS_LIB}/lib/libz.a
    log android)
# Torrents, when the image has libtorrent (android/build-libtorrent.sh): the definitions it was
# built with, and the library ahead of the OpenSSL it uses.
if(EXISTS ${DEPS_LIB}/lib/libtorrent-rasterbar.a)
    file(STRINGS ${DEPS_LIB}/lib/libtorrent-defines.txt TORRENT_DEFINES)
    target_compile_definitions(main PRIVATE PLUNDER_TORRENT ${TORRENT_DEFINES})
    target_link_libraries(main PRIVATE ${DEPS_LIB}/lib/libtorrent-rasterbar.a ${DEPS_LIB}/lib/libssl.a ${DEPS_LIB}/lib/libcrypto.a)
endif()
