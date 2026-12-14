# Plunder on Linux desktops (.deb and Flatpak) — design

## Intent

Plunder runs on Trimui, Knulli and Android. People with emulators on a PC or a Steam Deck
should be able to install it as a normal desktop app: a `.deb` for Debian/Ubuntu and a
Flatpak (how Steam Deck users install apps). Windows comes later, as its own piece of work.

## Goals

- A `PLATFORM=linux` desktop build that keeps its data in the user's home and saves games
  where desktop emulator setups look for them.
- `plunder_<version>_amd64.deb` and `Plunder.flatpak` attached to every release by the
  Release workflow, next to the existing zips and APK.
- Works with a mouse, a keyboard, a gamepad and a touchscreen (Steam Deck).

## Non-goals

- Windows (next).
- Publishing on Flathub or in an apt repository: the files are release downloads.
- Trailers and the in-browser Cloudflare checks (both need Android's web view): off, as on
  Trimui and Knulli today.

## Anti-goals

- Changing anything about the Trimui, Knulli or Android builds.
- An in-app updater that overwrites files a package manager owns.

## Decided (by the user, from the proposal they approved)

- Games go to `~/Emulation/roms/<console>`, with EmuDeck's (ES-DE's) console folder names, so on a
  Steam Deck with EmuDeck games land in its library. Settings → ROM folders changes it.
- Settings, covers and caches live in `~/.local/share/Plunder`.
- Interface size Auto: Handheld or TV on monitors, Compact on a Steam Deck.
- Linux first; Windows afterwards.

## Approaches considered

1. **A new `linux` platform in the existing Makefile, system libraries, packaged as .deb and
   Flatpak** (chosen). The desktop build already exists for screenshots (system SDL2, curl,
   libarchive, json-c, webp); only paths and packaging are new.
2. AppImage instead of .deb/Flatpak: one file for every distro, but the user asked for .deb and
   Flatpak, and Steam Deck users expect Flatpak.
3. Static build of every library: avoids distro differences, but heavy to maintain; the .deb
   declares its library dependencies instead and the Flatpak brings its own runtime.

## How it works

- **Data folder**: `$XDG_DATA_HOME/Plunder`, else `~/.local/share/Plunder` (`Platform::AppDir`).
  Everything the app writes goes there (config.json, caches, queue).
- **Read-only files** (fonts, images, sounds, blacklist, CA bundle) are installed next to the
  binary's share folder (`<prefix>/share/plunder`, found from `/proc/self/exe`: `../share/plunder`).
  On start, when the installed build differs from the one last unpacked (a stamp file), they are
  copied into the data folder — the same scheme the Android build uses for its APK assets.
  The app then `chdir`s to the data folder, so relative paths behave as on the other platforms.
- **ROM folders**: the Android console naming (ES-DE names, the same as EmuDeck's) under a ROM
  root that is `rom_folder` in config.json, else `~/Emulation/roms`. Folders are created on
  first use. Every console is listed (no blacklist), including the Android-only ones.
- **Device**: not a TV, no built-in gamepad, except a Steam Deck (DMI product name "Jupiter" or
  "Galileo", or `SteamDeck=1` in the environment), which counts as a handheld: Interface size
  Auto picks Compact there, and the window starts fullscreen.
- **Window**: resizable, 1280x720 to start; F11 toggles fullscreen.
- **Updates**: Check for Updates still says a new version exists, but instead of downloading it
  says to update through the package manager / Flatpak (no self-replacing).
- **Intro video**: not played on desktop (it is played by launch.sh on the handhelds).
- **.deb**: built in an Ubuntu 22.04 container (its glibc works on Debian 12 and newer Ubuntu),
  binary in `/usr/bin/plunder`, files in `/usr/share/plunder`, a `.desktop` entry and icon;
  `Depends` worked out by `dpkg-shlibdeps`.
- **Flatpak**: app id `io.github.stefanangelovski.Plunder` (same as the Android package),
  freedesktop runtime, libraries the runtime lacks built as modules; permissions: network,
  Wayland/X11, audio, all devices (controllers), the home folder (ROM folders). Built in CI with
  flatpak-builder in a container and exported as a single-file bundle.

## Left to the builder

- Exact Flatpak runtime version and which SDL2_* / json-c modules it needs.
- The `.desktop` file's categories and the AppStream metadata wording.
- Tests for: the data-folder choice (XDG set / unset), the Steam Deck check, the Linux ROM
  folder names and root.
