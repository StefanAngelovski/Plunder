## 🧪 Plunder v{{VERSION}}

This is an official release of Plunder, a romsite scraper and frontend for the **Trimui Smart Pro** handheld.  
It works on the **stock OS**, **[CrossMix OS](https://github.com/cizia64/CrossMix-OS)**, **[Knulli](https://knulli.org)**, **Android**, **Linux** (including the Steam Deck) and **Windows**.  

{{NOTES}}

### 📥 Installation  
**Stock OS / CrossMix:** download **Plunder.zip**, unzip it and place the **Plunder** folder into `SDCARD/Apps/`.  
**Knulli:** download **Plunder_Knulli.zip**, unzip it and place **Plunder.sh** and the **Plunder** folder into `/userdata/roms/ports/` (the `roms/ports` folder on the SD card). Plunder then shows up under **Ports**.  
**Android:** download **Plunder.apk** on the device and open it to install (allow installing from your browser or file manager when asked). On first start, allow **All files access** so Plunder can save games to your ROM folders.  
**Linux (Debian, Ubuntu, Mint...):** download **plunder_{{VERSION}}_amd64.deb** and open it, or run `sudo apt install ./plunder_{{VERSION}}_amd64.deb`.  
**Linux (any distro, Steam Deck):** download **Plunder.flatpak** and run `flatpak install --user Plunder.flatpak` (on a Steam Deck, in Desktop Mode). Games go to `~/Emulation/roms/<console>` (EmuDeck's folders); change them under **Settings → ROM Folders**.  
**Windows 10 / 11 (x64):** download **Plunder_Windows.zip**, unzip it anywhere and run **Plunder.exe** (keep the files beside it). Games go to `%USERPROFILE%\Emulation\roms\<console>`; change them under **Settings → ROM Folders**.

Already on Plunder v2.0.0 or newer? Use **Settings → Check for Updates** on the device instead (on Linux, install the new .deb or .flatpak from this page).
