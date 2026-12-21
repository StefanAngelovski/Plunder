# 🏴‍☠️ Plunder  

**A romsite scraper and frontend for your favourite handhelds!**  

Plunder makes it easy to browse, search, and download games directly from your device.  
It works on the **stock Trimui OS**, **[CrossMix OS](https://github.com/cizia64/CrossMix-OS)**, **[Knulli](https://knulli.org)**, **Android** (e.g. Retroid Pocket) and **Linux** desktops, including the Steam Deck.  

---

## 🚀 Installation  

Download the latest release from [Releases](https://github.com/StefanAngelovski/Plunder/releases).

**Stock OS / CrossMix:** unzip **Plunder.zip** and place the **Plunder** folder into `/SDCARD/Apps/`, then launch it from the app menu.

**Knulli:** unzip **Plunder_Knulli.zip** and place **Plunder.sh** and the **Plunder** folder into `/userdata/roms/ports/` (`roms/ports` on the SD card), then launch it from **Ports**. Games go into Knulli's own ROM folders (`roms/gba`, `roms/snes`, ...).

**Android:** install **Plunder.apk** on the device, then allow **All files access** when Plunder asks. Games go to `/storage/emulated/0/ROMs/<console>` (ES-DE folder names); pick other folders per console under **Settings → ROM Folders**. Works with the built-in controls and touch.

**Linux (Debian, Ubuntu, Mint...):** install **plunder_<version>_amd64.deb** (`sudo apt install ./plunder_*.deb`). **Any distro or Steam Deck:** `flatpak install --user Plunder.flatpak`. Games go to `~/Emulation/roms/<console>` (EmuDeck's folders, so EmuDeck finds them); pick other folders under **Settings → ROM Folders**. F11 toggles fullscreen; on a Steam Deck it starts fullscreen.

**Windows 10 / 11 (x64, preview):** not in the releases yet: take the **Plunder_Windows** artifact from the latest *Windows build* run under Actions, unzip it anywhere and run **Plunder.exe** (keep the DLLs beside it). Settings and the cache live in `%LOCALAPPDATA%\Plunder`; games go to `%USERPROFILE%\Emulation\roms\<console>` (EmuDeck's folders), or pick other folders under **Settings → ROM Folders** (e.g. `D:/ROMs/gba`). F11 toggles fullscreen. Torrents work as on Linux (Windows may ask once to let Plunder through its firewall), and the Library lists your Steam, Epic Games Launcher, GOG Galaxy, EA app, Ubisoft Connect and itch app games. Not there yet on Windows: the built-in browser (so no trailers, no Vimm or FitGirl checks) and in-app updates (Plunder tells you about a new release; replace the folder yourself).

To build: `make` (stock / CrossMix) or `make PLATFORM=knulli`, inside the `plunder-build` Docker image. Android: `docker build -t plunder-android -f android/Dockerfile .` then `docker run --rm -v "$PWD":/app plunder-android android/build.sh` (APK in `build/android/`). Linux: `make PLATFORM=linux` with the SDL2, json-c, curl, libarchive, libwebp and libtorrent-rasterbar development packages (runs from `build/linux/Plunder/`; `TORRENT=0` builds without torrents); packages: `packaging/linux/build-deb.sh` and `packaging/linux/build-flatpak.sh` (see their headers). Windows: cross-compiled on Linux with MinGW-w64 — `packaging/windows/build-deps.sh` once (builds the libraries into `/opt/plunder-win64`; see its header), then `make PLATFORM=windows` (runs from `build/windows/Plunder/`) or `make PLATFORM=windows windows_zip`.

---

## 🎮 Usage  

- **Browse & Scrape:** Explore several popular romsites.  
- **Search & Filter:** Quickly find your favorite games with filtering.  
- **Auto-mapped Consoles:** Scraped games are mapped directly to your device’s folder structure.  
- **Cache Management:** A single button clears the image cache for smoother performance.  

📸 **Preview:**  
<img width="1719" height="1080" alt="UI Screenshot" src="https://github.com/user-attachments/assets/6061aab7-85ca-4c11-9af1-687a1d859faa" />  
🎥 **Preview:**

[**Watch the demo video**](https://github.com/user-attachments/assets/903e35f0-b2c2-46d3-8dd1-a1b69d0ae6be)  

🖼️ **App logo in Trimui menu:**  
<img width="1920" height="1079" alt="Logo" src="https://github.com/user-attachments/assets/cb8dae6a-80de-474a-9b51-248938ad448b" />  

---

## ✨ Features  

- Works with **Linux Debian based operating systems**, **Trimui Stock OS**, **CrossMix OS**, **Knulli** and Android
- Modular scraper design → easily expandable to more romsites  
- Filtering system for faster game discovery  
- One-click **cache clearing** for optimization  
- Direct console ↔ folder mapping
- Auto updating straight from Github releases
- Themes, you can modify your app's appearance
- Torrents on Linux: add a magnet link or .torrent file from Downloads, or get Internet Archive games by torrent (Plunder never seeds)

---

## 🔮 Roadmap / Known Issues  
- [ ] Windows Support
- [ ] Better Readme, new advertising material
- [x] Torrent downloads (Linux; Windows and Android next)
- [ ] Retroachievements support
- [ ] Steam, Epic, GOG, Uplay support and other
- [ ] More sources

---

## ⚙️ Developer Notes  

Development of Plunder was made possible thanks to the excellent **[Trimui Smart Pro Docker Build System by Maxwell](https://github.com/Maxwell-SS/trimui-smart-pro-build-system)**.  
Please consult his documentation if you’d like to build Plunder from source.  

**Releasing:** releases are published automatically by GitHub Actions (`.github/workflows/release.yml`).  
Add notes under `## Unreleased` in [`CHANGELOG.md`](CHANGELOG.md); to ship, rename that heading to `## vX.Y.Z`, set the same `PLUNDER_VERSION` in `src/Version.h`, and push to `master`.  
The workflow builds `Plunder.zip` with the Trimui toolchain and creates the `vX.Y.Z` release with those notes, which the in-app updater and Patch Notes screen pick up.  

---

## 🏴 Credits  

- **Main Developer:** [@StefanAngelovski](https://github.com/StefanAngelovski)  
- **Build System:** [@Maxwell-SS](https://github.com/Maxwell-SS)  
- **Console icons:** RetroArch's monochrome theme from [libretro/retroarch-assets](https://github.com/libretro/retroarch-assets), [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/)  
