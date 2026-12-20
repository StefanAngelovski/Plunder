# Plunder on Linux desktops Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `PLATFORM=linux` desktop build of Plunder, packaged as a `.deb` and a Flatpak and attached to every release.

**Architecture:** A new `linux` platform beside trimui/knulli in the Makefile, built against system libraries. Pure path/device helpers live in a new `src/platform/Desktop.{h,cpp}` (unit-tested); `Platform.cpp` uses them for the data folder, the installed resources and ROM folders. Packaging scripts live in `packaging/linux/`; the Release workflow builds both packages in containers.

**Tech Stack:** C++17, SDL2 (+ttf/image/mixer), libcurl, libarchive, json-c, libwebp; dpkg-deb/dpkg-shlibdeps in `ubuntu:22.04`; flatpak-builder with the freedesktop runtime.

**Spec:** `docs/superpowers/specs/2026-12-14-linux-desktop-design.md`

## Global Constraints

- Trimui, Knulli and Android builds must behave exactly as before (no change outside `#if defined(PLUNDER_PLATFORM_LINUX)` except shared refactors that keep their results).
- Data folder: `$XDG_DATA_HOME/Plunder`, else `$HOME/.local/share/Plunder`.
- Installed resources: `<prefix>/share/plunder` where the binary is `<prefix>/bin/plunder`.
- ROM root: `rom_folder` in config.json, else `$HOME/Emulation/roms`; console folders use the Android (ES-DE / EmuDeck) names.
- Steam Deck: DMI product name `Jupiter` or `Galileo` (`/sys/devices/virtual/dmi/id/product_name`), or env `SteamDeck=1`.
- Flatpak app id `io.github.stefanangelovski.Plunder`; release assets named `plunder_<version>_amd64.deb` and `Plunder.flatpak`.
- `Plunder.zip` must stay the first `.zip` asset of a release (older updaters).
- No co-author attribution lines in commits.

## Review Focus

- `$HOME` unset or the data folder not creatable: the app must still start (fall back to the binary's folder) rather than crash.
- A data folder left by an older install: resources are re-copied only when the installed build stamp changes, and user files (config.json, caches) are never overwritten.
- Running the binary straight from a build tree (`build/linux/Plunder/Plunder`, no `share/plunder` beside it): resources are found next to the binary.
- Window resized or fullscreen toggled with F11 mid-session: layout recomputes (existing SIZE_CHANGED handling) with no crash.
- Check for Updates on Linux: never downloads or replaces files; it tells the user how to update.

---

### Task 1: Desktop helpers (pure, tested)

**Files:**
- Create: `src/platform/Desktop.h`, `src/platform/Desktop.cpp`
- Create: `tests/DesktopTests.cpp`
- Modify: `tests/run.sh` (build and run desktop_tests)

**Interfaces:**
- Produces (namespace `Platform::Desktop`):
  - `std::string DataDir(const char* xdgDataHome, const char* home)` — `xdg/Plunder` when xdg is non-empty and absolute, else `home/.local/share/Plunder`, else `""`.
  - `std::string ResourceDir(const std::string& exePath)` — `<prefix>/share/plunder` when exePath is `<prefix>/bin/<name>`, else the exe's own folder.
  - `std::string RomRoot(const std::string& configured, const char* home)` — `configured` minus trailing slashes when non-empty, else `home/Emulation/roms`, else `""`.
  - `bool IsSteamDeck(const std::string& dmiProductName, const char* steamDeckEnv)` — true for product `Jupiter`/`Galileo` (trailing newline/whitespace ignored) or env `"1"`.

- [ ] **Step 1: Write the failing tests** in `tests/DesktopTests.cpp` (same CHECK style as `tests/UiTests.cpp`):

```cpp
CHECK(DataDir("/x/data", "/home/u") == "/x/data/Plunder");
CHECK(DataDir("", "/home/u") == "/home/u/.local/share/Plunder");
CHECK(DataDir(nullptr, "/home/u") == "/home/u/.local/share/Plunder");
CHECK(DataDir("relative", "/home/u") == "/home/u/.local/share/Plunder");
CHECK(DataDir(nullptr, nullptr) == "");
CHECK(ResourceDir("/usr/bin/plunder") == "/usr/share/plunder");
CHECK(ResourceDir("/app/bin/plunder") == "/app/share/plunder");
CHECK(ResourceDir("/home/u/Plunder/build/linux/Plunder/Plunder") == "/home/u/Plunder/build/linux/Plunder");
CHECK(RomRoot("/mnt/games/roms/", "/home/u") == "/mnt/games/roms");
CHECK(RomRoot("", "/home/u") == "/home/u/Emulation/roms");
CHECK(RomRoot("", nullptr) == "");
CHECK(IsSteamDeck("Jupiter\n", nullptr));
CHECK(IsSteamDeck("Galileo", nullptr));
CHECK(!IsSteamDeck("B550 AORUS ELITE\n", nullptr));
CHECK(IsSteamDeck("", "1"));
CHECK(!IsSteamDeck("", "0"));
```

- [ ] **Step 2: Add to `tests/run.sh`:** `g++ -O1 -std=c++17 -Isrc tests/DesktopTests.cpp src/platform/Desktop.cpp -o "$out/desktop_tests" && "$out/desktop_tests"`. Run `tests/run.sh` in plunder-demo: expect a build failure (Desktop.h missing).
- [ ] **Step 3: Implement** `Desktop.h/.cpp` (no SDL, no json-c).
- [ ] **Step 4: Run tests** (`docker run --rm -v $PWD:/app -w /app plunder-demo tests/run.sh`): desktop tests pass, all others unchanged.
- [ ] **Step 5: Commit** "Desktop path and device helpers".

### Task 2: The linux platform in the app

**Files:**
- Modify: `Makefile` (PLATFORM=linux), `src/platform/Platform.h`, `src/platform/Platform.cpp`, `src/platform/PlatformTrailer.cpp`, `src/app/menuApp/MenuApplication.cpp`, `src/utils/UpdateChecker.cpp` (+ the settings code that shows its result), `tests/DesktopTests.cpp`, `tests/run.sh`

**Interfaces:**
- Consumes: Task 1's `Platform::Desktop` functions.
- Produces: `make PLATFORM=linux` → `build/linux/Plunder/Plunder` plus resources beside it (fonts in `res/`, `images/`, `sounds/`, `res/blacklist.txt`, `res/cacert.pem`, `icon.png`); `make PLATFORM=linux install PREFIX=/usr DESTDIR=<dir>` → `<dir>/usr/bin/plunder`, `<dir>/usr/share/plunder/<the same resources>`, `<dir>/usr/share/applications/io.github.stefanangelovski.Plunder.desktop`, `<dir>/usr/share/icons/hicolor/256x256/apps/io.github.stefanangelovski.Plunder.png`, `<dir>/usr/share/metainfo/io.github.stefanangelovski.Plunder.metainfo.xml`. `bool Platform::SelfUpdates()` (false on Linux, true elsewhere).

- [ ] **Step 1: Tests** (DesktopTests, built with `-DPLUNDER_PLATFORM_LINUX` against `Platform.cpp`, `Desktop.cpp`, `Blacklist.cpp`, `Http.cpp`, `-lSDL2 -ljson-c -lcurl`): `RomFolder("MD") == "megadrive"`, `RomFolder("WS") == "wonderswan"`, `RomFolder("GAMECUBE") == "gc"`, `RomFolder("@windows") == "windows"`, `!SelfUpdates()`, `ReleaseAsset() == std::string("")`, `Name() == std::string("Linux")`.
- [ ] **Step 2: Run tests**: expect failure (Linux branch missing).
- [ ] **Step 3: Makefile**: `PLATFORM=linux` → `PLATFORM_FLAGS=-DPLUNDER_PLATFORM_LINUX`, system `g++`/`gcc`, `pkg-config` flags and libs for `sdl2 SDL2_ttf SDL2_image SDL2_mixer json-c libcurl libarchive libwebp zlib`, `BUILD_ROOT=build/linux`; `copy_resources` for linux copies only fonts, `blacklist.txt`, `images/`, `sounds/`, `icon.png` and a `cacert.pem` (from `/etc/ssl/certs/ca-certificates.crt` at build time) — not `launch.sh`, `bin/`, `lib/`, `videos/` or the handheld `config.json`; an `install` target as in Interfaces (desktop file and metainfo from `packaging/linux/`).
- [ ] **Step 4: Platform.cpp Linux branch**: name "Linux", release asset `""`; ROM folders as Android (`kAndroidFolders` then `kFolders`; `@name` allowed) under `Desktop::RomRoot(config rom_folder, $HOME)`, created on first use; `AppDir()` = `Desktop::DataDir(getenv XDG_DATA_HOME, getenv HOME)` (created with `makeDirs`; if empty or not creatable, the exe's folder). `Init()`: blacklist off and Android-only consoles shown (as Android); copy every file under `Desktop::ResourceDir(/proc/self/exe)` into AppDir when `<resourceDir>/build-id` differs from `AppDir/.assets_build` (skip the copy when resourceDir == AppDir; copy via temp file + rename; never delete other files); `chdir(AppDir)`; `Http::SetCaBundle(AppPath("res/cacert.pem"))`. `make` writes `build-id` (version + build time) into the resources. `WindowFlags()`: `SHOWN | RESIZABLE`, plus `FULLSCREEN_DESKTOP` on a Steam Deck. `SelfUpdates()` false; `InstallUpdate` not reached.
- [ ] **Step 5: PlatformTrailer.cpp**: on Linux `HasBuiltInGamepad()` = Steam Deck (read the DMI file once); `Platform.h` `PrefersCompact()` = Steam Deck on Linux.
- [ ] **Step 6: F11** in `MenuApplication` toggles `SDL_WINDOW_FULLSCREEN_DESKTOP` (Linux build only).
- [ ] **Step 7: Updates**: where Check for Updates offers the download, when `!Platform::SelfUpdates()` show "Plunder vX.Y.Z is out. Update it with your package manager or Flatpak." and don't download.
- [ ] **Step 8: Run tests** (all pass) and build: `docker run --rm -v $PWD:/app -w /app plunder-demo make PLATFORM=linux -j4` succeeds; the trimui and knulli builds (`plunder-build`) still succeed.
- [ ] **Step 9: Smoke run** in plunder-demo under Xvfb with `HOME=/tmp/h`: starts, creates `/tmp/h/.local/share/Plunder` with `res/`, a screenshot shows Home; ROM path for GBA resolves to `/tmp/h/Emulation/roms/gba`.
- [ ] **Step 10: Commit** "Linux desktop platform".

### Task 3: .deb package

**Files:**
- Create: `packaging/linux/io.github.stefanangelovski.Plunder.desktop`, `packaging/linux/io.github.stefanangelovski.Plunder.metainfo.xml`, `packaging/linux/build-deb.sh`, `packaging/linux/Dockerfile.deb` (ubuntu:22.04 + build deps)

**Interfaces:**
- Consumes: Task 2's `make PLATFORM=linux install`.
- Produces: `build/linux/plunder_<version>_amd64.deb` (version from `src/Version.h`).

- [ ] **Step 1**: Desktop entry: `Name=Plunder`, `Exec=plunder`, `Icon=io.github.stefanangelovski.Plunder`, `Categories=Game;Emulator;`, `Terminal=false`. Metainfo: id, name, summary "Find and download games for your emulators", license from the repo, one release entry.
- [ ] **Step 2**: `build-deb.sh`: `make PLATFORM=linux -j4`, `make install PREFIX=/usr DESTDIR=pkg`, `DEBIAN/control` (Package plunder, Architecture amd64, Maintainer from the repo's GitHub URL, Depends from `dpkg-shlibdeps`), `dpkg-deb --root-owner-group --build`.
- [ ] **Step 3: Verify**: build in the container; `dpkg-deb -I` shows the Depends line; install the .deb in a fresh `debian:bookworm` container (`apt install ./plunder_*.deb`) and run `plunder` under Xvfb for 10 s with a screenshot of Home.
- [ ] **Step 4: Commit** "Linux .deb package".

### Task 4: Flatpak

**Files:**
- Create: `packaging/linux/io.github.stefanangelovski.Plunder.yml`, `packaging/linux/build-flatpak.sh`

**Interfaces:**
- Consumes: Task 2's `make install` (PREFIX=/app), Task 3's desktop file and metainfo.
- Produces: `build/linux/Plunder.flatpak`.

- [ ] **Step 1**: Manifest on `org.freedesktop.Platform//24.08`; modules for whatever the runtime lacks among SDL2_ttf, SDL2_image, SDL2_mixer, json-c, libarchive (check the runtime first); finish-args `--share=network --share=ipc --socket=wayland --socket=fallback-x11 --socket=pulseaudio --device=all --filesystem=home`.
- [ ] **Step 2**: `build-flatpak.sh` runs flatpak-builder in `ghcr.io/flathub-infra/flatpak-github-actions:freedesktop-24.08` (privileged) and `flatpak build-bundle` → `Plunder.flatpak`.
- [ ] **Step 3: Verify**: bundle builds; install it in the same container (`flatpak install --user Plunder.flatpak`) and `flatpak run` under Xvfb gives a Home screenshot.
- [ ] **Step 4: Commit** "Linux Flatpak".

### Task 5: Release workflow, README, changelog

**Files:**
- Modify: `.github/workflows/release.yml`, `README.md` (install section), `CHANGELOG.md` (Unreleased), `.github/release-template.md` (installation lines)

- [ ] **Step 1**: Release job builds the .deb (Task 3 script) and the Flatpak (Task 4 script) before publishing and uploads `plunder_<version>_amd64.deb` and `Plunder.flatpak` after the APK (Plunder.zip stays first).
- [ ] **Step 2**: Install text: "**Linux (Debian/Ubuntu):** download the .deb and open it, or `sudo apt install ./plunder_*.deb`. **Linux (any, Steam Deck):** download Plunder.flatpak and `flatpak install --user Plunder.flatpak`. Games go to ~/Emulation/roms."
- [ ] **Step 3: Verify**: `workflow_dispatch`-free local check — `actionlint` if available, else YAML parse; `scripts/release-notes.sh` output contains the Linux lines.
- [ ] **Step 4: Commit** "Release the Linux packages".
