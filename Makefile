APP_LABEL = Plunder
APP_DESCRIPTION = Rom store, crawler and scraper for several rom sites.

APP_LABEL_SLUG = $(shell echo "$(APP_LABEL)" | tr ' ' '_')

# Target OS (see src/platform/Platform.h):
#   make                    Trimui stock OS / CrossMix  -> build/Plunder
#   make PLATFORM=knulli    Knulli                      -> build/knulli/ (Plunder.sh + Plunder/)
#   make PLATFORM=linux     Linux desktops (system libs) -> build/linux/Plunder/ (runs from there)
#   make PLATFORM=linux install PREFIX=/usr DESTDIR=pkg  -> pkg/usr/bin/plunder, pkg/usr/share/...
#   make PLATFORM=windows   Windows x64, cross-built with MinGW-w64 (libraries from
#                           packaging/windows/build-deps.sh) -> build/windows/Plunder/ (Plunder.exe + DLLs)
#   make PLATFORM=windows windows_zip                     -> build/windows/Plunder_Windows.zip
PLATFORM ?= trimui
ifeq ($(PLATFORM),trimui)
BUILD_ROOT = build
PLATFORM_FLAGS = -DPLUNDER_PLATFORM_TRIMUI
JSONC_LIB = -ljson-c
else ifeq ($(PLATFORM),knulli)
BUILD_ROOT = build/knulli
PLATFORM_FLAGS = -DPLUNDER_PLATFORM_KNULLI
# Knulli ships json-c 5, the SDK has 4: link it in.
JSONC_LIB = $(SYSROOT_DIR)/lib/libjson-c.a
else ifeq ($(PLATFORM),linux)
BUILD_ROOT = build/linux
PLATFORM_FLAGS = -DPLUNDER_PLATFORM_LINUX -DPLUNDER_HAVE_SQLITE -DPLUNDER_STORES
else ifeq ($(PLATFORM),windows)
BUILD_ROOT = build/windows
PLATFORM_FLAGS = -DPLUNDER_PLATFORM_WINDOWS -DPLUNDER_HAVE_SQLITE -DPLUNDER_STORES
else
$(error Unknown PLATFORM '$(PLATFORM)' (use trimui, knulli, linux or windows))
endif

BUILD_DIR = $(BUILD_ROOT)/$(APP_LABEL_SLUG)
OUT = $(BUILD_DIR)/$(APP_LABEL_SLUG)

TOOLCHAIN_DIR = /sdk/aarch64-linux-gnu-7.5.0-linaro
SYSROOT_DIR = /sdk/usr
SDL_DIR = /sdk/SDL2-2.26.1
# libwebp decoder built by the Dockerfile; linked statically (no runtime dependency)
WEBP_DIR = /sdk/webp
# libcurl, OpenSSL, libarchive, zlib, bzip2, liblzma: built by scripts/build-deps.sh (Dockerfile), linked statically
DEPS_DIR = /sdk/deps
DEPS_LIBS = $(DEPS_DIR)/lib/libarchive.a $(DEPS_DIR)/lib/libcurl.a $(DEPS_DIR)/lib/libssl.a $(DEPS_DIR)/lib/libcrypto.a \
            $(DEPS_DIR)/lib/liblzma.a $(DEPS_DIR)/lib/libbz2.a $(DEPS_DIR)/lib/libz.a -ldl

# Compiler Setup
CXX = $(TOOLCHAIN_DIR)/bin/aarch64-linux-gnu-g++
CC = $(TOOLCHAIN_DIR)/bin/aarch64-linux-gnu-gcc
CFLAGS = -O2
# -O2: optimised build so the app runs as fast as possible on the handheld
CXXFLAGS = -O2 -std=gnu++17 -I$(DEPS_DIR)/include -I$(SDL_DIR)/include -I$(SYSROOT_DIR)/include -I$(WEBP_DIR)/include -I.
LDFLAGS = -L$(SYSROOT_DIR)/lib -L$(SYSROOT_DIR)/lib/mali -Wl,-rpath-link=$(SYSROOT_DIR)/lib -Wl,-rpath-link=$(SYSROOT_DIR)/lib/mali
LIBS = $(WEBP_DIR)/lib/libwebpdecoder.a $(DEPS_LIBS) -lSDL2 -lSDL2_ttf -lSDL2_image -lSDL2_mixer -lmad -lfreetype -lGLESv2 -lEGL -lIMGegl -lsrv_um -lusc -lglslcompiler -lm -lpthread $(JSONC_LIB)

ifeq ($(PLATFORM),linux)
# The system's compiler and libraries (pkg-config): a desktop build.
LINUX_PKGS = sdl2 SDL2_ttf SDL2_image SDL2_mixer json-c libcurl libarchive libwebp zlib gtk+-3.0 webkit2gtk-4.1 libsoup-3.0 x11 sqlite3
CXX = g++
CC = gcc
CFLAGS = -O2
CXXFLAGS = -O2 -std=gnu++17 -I. $(shell pkg-config --cflags $(LINUX_PKGS))
LDFLAGS =
LIBS = $(shell pkg-config --libs $(LINUX_PKGS)) -lpthread -lm
# Torrents (libtorrent-rasterbar 2.0); TORRENT=0 builds without them. TORRENT_PKG_CONFIG: how its
# flags are found (the .deb: a static libtorrent of its own, see packaging/linux/Dockerfile.deb).
TORRENT ?= 1
TORRENT_PKG_CONFIG ?= pkg-config
ifeq ($(TORRENT),1)
CXXFLAGS += -DPLUNDER_TORRENT $(shell $(TORRENT_PKG_CONFIG) --cflags libtorrent-rasterbar)
LIBS += $(shell $(TORRENT_PKG_CONFIG) --libs libtorrent-rasterbar)
endif
PREFIX ?= /usr
DESTDIR ?=
APP_ID = io.github.stefanangelovski.Plunder
# CA bundle for curl (copied into the app's files, as on the handhelds).
CA_BUNDLE ?= /etc/ssl/certs/ca-certificates.crt
PLUNDER_VERSION := $(shell sed -n 's/^.define PLUNDER_VERSION "\(.*\)"/\1/p' src/Version.h)
endif

ifeq ($(PLATFORM),windows)
# MinGW-w64 (posix threads, for std::thread) and the libraries packaging/windows/build-deps.sh puts in WIN_DEPS.
WIN_DEPS ?= /opt/plunder-win64
WIN_HOST = x86_64-w64-mingw32
CXX = $(WIN_HOST)-g++-posix
CC = $(WIN_HOST)-gcc-posix
WINDRES = $(WIN_HOST)-windres
CFLAGS = -O2
# WinCompat.h and src/platform/win/: the few POSIX calls and headers the shared code uses, on Windows.
CXXFLAGS = -O2 -std=gnu++17 -I. -Isrc/platform/win -I$(WIN_DEPS)/include -I$(WIN_DEPS)/include/SDL2 -DCURL_STATICLIB -DLIBARCHIVE_STATIC -D_WIN32_WINNT=0x0A00 \
           -include src/platform/WinCompat.h
# A GUI program (no console window), stripped; libstdc++, libgcc and winpthread linked in. SDL's DLLs ship beside the exe.
# --wrap=rename: rename() replaces an existing file, as on POSIX (src/platform/WinFiles.cpp).
LDFLAGS = -mwindows -s -static-libgcc -static-libstdc++ -Wl,--wrap=rename
LIBS = $(WIN_DEPS)/lib/libwebpdecoder.a $(WIN_DEPS)/lib/libarchive.a $(WIN_DEPS)/lib/libcurl.a \
       $(WIN_DEPS)/lib/libssl.a $(WIN_DEPS)/lib/libcrypto.a $(WIN_DEPS)/lib/liblzma.a $(WIN_DEPS)/lib/libbz2.a \
       $(WIN_DEPS)/lib/libz.a $(WIN_DEPS)/lib/libjson-c.a \
       -L$(WIN_DEPS)/lib -lmingw32 -lSDL2main -lSDL2 -lSDL2_ttf -lSDL2_image -lSDL2_mixer \
       $(WIN_DEPS)/lib/libsqlite3.a \
       -lws2_32 -liphlpapi -lcrypt32 -lgdi32 -lbcrypt -ladvapi32 -lshell32 -lole32 -luuid -lcomdlg32 \
       -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic
# Torrents: libtorrent-rasterbar, static, with the defines it was built with (its .pc file);
# TORRENT=0 builds without them.
TORRENT ?= 1
ifeq ($(TORRENT),1)
WIN_PKG = PKG_CONFIG_LIBDIR=$(WIN_DEPS)/lib/pkgconfig PKG_CONFIG_SYSROOT_DIR= pkg-config --static
CXXFLAGS += -DPLUNDER_TORRENT
# Only the engine includes libtorrent's headers (its WIN32_LEAN_AND_MEAN stays out of the rest).
TORRENT_CXXFLAGS := $(shell $(WIN_PKG) --cflags libtorrent-rasterbar)
LIBS := $(WIN_DEPS)/lib/libtorrent-rasterbar.a $(LIBS) -lmswsock -ldbghelp
endif
CA_BUNDLE ?= /etc/ssl/certs/ca-certificates.crt
PLUNDER_VERSION := $(shell sed -n 's/^.define PLUNDER_VERSION "\(.*\)"/\1/p' src/Version.h)
OUT = $(BUILD_DIR)/$(APP_LABEL_SLUG).exe
# Icon, version info and the manifest (UTF-8 paths, DPI awareness): packaging/windows/plunder.rc.
WIN_RES = $(BUILD_ROOT)/obj/plunder.res.o
endif

SRC = $(shell find src -name '*.cpp')
# C sources: src/scraper/engine/htmlq.c, which compiles the vendored lexbor HTML parser.
CSRC = $(shell find src -name '*.c')

# Incremental, parallel build: one object per source file in build/obj (kept out
# of $(BUILD_DIR), which is what ships). -MMD -MP records header dependencies,
# so editing a .h recompiles exactly the files that include it.
OBJ_DIR = $(BUILD_ROOT)/obj
OBJ = $(SRC:%.cpp=$(OBJ_DIR)/%.o) $(CSRC:%.c=$(OBJ_DIR)/%.c.o)
DEP = $(OBJ:.o=.d)

# Use every core by default; override with e.g. `make -j2`.
ifeq ($(filter -j%,$(MAKEFLAGS)),)
MAKEFLAGS += -j$(shell nproc 2>/dev/null || echo 2)
endif

ifeq ($(PLATFORM),linux)
all: $(OUT) linux_resources
else ifeq ($(PLATFORM),windows)
all: $(OUT) windows_resources
else
all: $(OUT) copy_resources
endif

$(OUT): $(OBJ) $(WIN_RES)
	mkdir -p $(BUILD_DIR)
	$(CXX) $(OBJ) $(WIN_RES) -o $(OUT) $(LDFLAGS) $(LIBS)

$(WIN_RES): packaging/windows/plunder.rc packaging/windows/plunder.manifest packaging/windows/plunder.ico src/Version.h
	@mkdir -p $(dir $@)
	$(WINDRES) -I. $< -O coff -o $@

ifneq ($(TORRENT_CXXFLAGS),)
$(OBJ_DIR)/src/torrent/LibtorrentEngine.o: CXXFLAGS += $(TORRENT_CXXFLAGS)
endif

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PLATFORM_FLAGS) -MMD -MP -c $< -o $@

# RetroAchievements' ROM hashing (vendored rcheevos) finds its own headers.
$(OBJ_DIR)/src/retro/RcHash.c.o: CFLAGS += -Ithird_party/rcheevos/include -Ithird_party/rcheevos/src

$(OBJ_DIR)/%.c.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(DEP)

copy_resources:
	mkdir -p $(BUILD_DIR)/res
	cp res/blacklist.txt $(BUILD_DIR)/res/blacklist.txt
	cp res/icon.png $(BUILD_DIR)/icon.png

	# Create config.json
	echo '{' > $(BUILD_DIR)/config.json
	echo '  "label":"$(APP_LABEL)",' >> $(BUILD_DIR)/config.json
	echo '  "icon":"icon.png",' >> $(BUILD_DIR)/config.json
	echo '  "iconsel":"icon.png",' >> $(BUILD_DIR)/config.json
	echo '  "launch":"launch.sh",' >> $(BUILD_DIR)/config.json
	echo '  "description":"$(APP_DESCRIPTION)"' >> $(BUILD_DIR)/config.json
	echo '}' >> $(BUILD_DIR)/config.json

	cp res/launch.sh $(BUILD_DIR)/launch.sh
	chmod +x $(BUILD_DIR)/launch.sh

	# Copy font into res folder
	mkdir -p $(BUILD_DIR)/res
	cp res/PlusJakartaSans-*.ttf res/PlusJakartaSans-LICENSE.txt res/MaterialIconsRound-Regular.otf res/MaterialIcons-LICENSE.txt res/logo.png $(BUILD_DIR)/res/

	# Copy sound effect for cancel button
	mkdir -p $(BUILD_DIR)/sounds
	cp -r src/sounds/* $(BUILD_DIR)/sounds/

	# Copy videos folder and contents
	mkdir -p $(BUILD_DIR)/videos
	cp -r src/videos/* $(BUILD_DIR)/videos/

	# Copy images folder and contents
	mkdir -p $(BUILD_DIR)/images
	cp -r src/images/* $(BUILD_DIR)/images/

	# Copy lib folder and contents
	mkdir -p $(BUILD_DIR)/lib
	cp -r src/lib/* $(BUILD_DIR)/lib/

	# Copy bin folder and contents
	mkdir -p $(BUILD_DIR)/bin
	cp -r src/bin/* $(BUILD_DIR)/bin/

ifeq ($(PLATFORM),knulli)
	# Ports entry for EmulationStation, next to the Plunder/ folder
	cp res/knulli/Plunder.sh $(BUILD_ROOT)/Plunder.sh
	chmod +x $(BUILD_ROOT)/Plunder.sh
endif

# Linux: only what the desktop app reads (no launch.sh, ffplay, its libs or the intro video).
# build-id changes with every build: the app copies these files into its data folder again.
linux_resources: $(OUT)
	mkdir -p $(BUILD_DIR)/res $(BUILD_DIR)/images $(BUILD_DIR)/sounds
	cp res/blacklist.txt res/download-stage.html res/PlusJakartaSans-*.ttf res/PlusJakartaSans-LICENSE.txt res/MaterialIconsRound-Regular.otf res/MaterialIcons-LICENSE.txt res/logo.png $(BUILD_DIR)/res/
	cp $(CA_BUNDLE) $(BUILD_DIR)/res/cacert.pem
	cp res/icon.png $(BUILD_DIR)/icon.png
	cp -r src/images/* $(BUILD_DIR)/images/
	cp -r src/sounds/* $(BUILD_DIR)/sounds/
	echo "$(PLUNDER_VERSION) $$(date -u +%Y%m%dT%H%M%SZ)" > $(BUILD_DIR)/build-id

# Windows: what the app reads and SDL's DLLs. As on Linux, the app copies these files into its
# data folder (%LOCALAPPDATA%\Plunder) when build-id changes.
windows_resources: $(OUT)
	mkdir -p $(BUILD_DIR)/res $(BUILD_DIR)/images $(BUILD_DIR)/sounds
	cp res/blacklist.txt res/download-stage.html res/PlusJakartaSans-*.ttf res/PlusJakartaSans-LICENSE.txt res/MaterialIconsRound-Regular.otf res/MaterialIcons-LICENSE.txt res/logo.png $(BUILD_DIR)/res/
	cp $(CA_BUNDLE) $(BUILD_DIR)/res/cacert.pem
	cp res/icon.png $(BUILD_DIR)/icon.png
	cp -r src/images/* $(BUILD_DIR)/images/
	cp -r src/sounds/* $(BUILD_DIR)/sounds/
	cp $(WIN_DEPS)/bin/*.dll $(BUILD_DIR)/
	$(WIN_HOST)-strip $(BUILD_DIR)/*.dll
	cp LICENSE $(BUILD_DIR)/LICENSE.txt
	if [ -d $(WIN_DEPS)/share/licenses/plunder ]; then mkdir -p $(BUILD_DIR)/licenses && cp $(WIN_DEPS)/share/licenses/plunder/* $(BUILD_DIR)/licenses/; fi
	echo "$(PLUNDER_VERSION) $$(date -u +%Y%m%dT%H%M%SZ)" > $(BUILD_DIR)/build-id

# -FS keeps the zip in step with the folder (drops files no longer built).
windows_zip: all
	cd $(BUILD_ROOT) && zip -qrFS $(APP_LABEL_SLUG)_Windows.zip $(APP_LABEL_SLUG)

install: all
	install -Dm755 $(OUT) $(DESTDIR)$(PREFIX)/bin/plunder
	mkdir -p $(DESTDIR)$(PREFIX)/share/plunder
	cd $(BUILD_DIR) && cp -r res images sounds icon.png build-id $(abspath $(DESTDIR)$(PREFIX))/share/plunder/
	install -Dm644 packaging/linux/$(APP_ID).desktop $(DESTDIR)$(PREFIX)/share/applications/$(APP_ID).desktop
	install -Dm644 packaging/linux/$(APP_ID).png $(DESTDIR)$(PREFIX)/share/icons/hicolor/256x256/apps/$(APP_ID).png
	mkdir -p $(DESTDIR)$(PREFIX)/share/metainfo
	sed 's/@VERSION@/$(PLUNDER_VERSION)/' packaging/linux/$(APP_ID).metainfo.xml > $(DESTDIR)$(PREFIX)/share/metainfo/$(APP_ID).metainfo.xml

clean:
	rm -rf $(BUILD_DIR) $(OBJ_DIR) $(BUILD_ROOT)/Plunder.sh
.PHONY: all copy_resources linux_resources windows_resources windows_zip install clean
