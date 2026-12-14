APP_LABEL = Plunder
APP_DESCRIPTION = Rom store, crawler and scraper for several rom sites.

APP_LABEL_SLUG = $(shell echo "$(APP_LABEL)" | tr ' ' '_')

# Target OS (see src/platform/Platform.h):
#   make                    Trimui stock OS / CrossMix  -> build/Plunder
#   make PLATFORM=knulli    Knulli                      -> build/knulli/ (Plunder.sh + Plunder/)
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
else
$(error Unknown PLATFORM '$(PLATFORM)' (use trimui or knulli))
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

all: $(OUT) copy_resources

$(OUT): $(OBJ)
	mkdir -p $(BUILD_DIR)
	$(CXX) $(OBJ) -o $(OUT) $(LDFLAGS) $(LIBS)

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PLATFORM_FLAGS) -MMD -MP -c $< -o $@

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
	cp res/PlusJakartaSans-*.ttf res/PlusJakartaSans-LICENSE.txt res/MaterialIconsRound-Regular.otf res/MaterialIcons-LICENSE.txt $(BUILD_DIR)/res/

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

clean:
	rm -rf $(BUILD_DIR) $(OBJ_DIR) $(BUILD_ROOT)/Plunder.sh
.PHONY: all copy_resources clean
