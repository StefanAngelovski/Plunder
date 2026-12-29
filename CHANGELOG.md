# Changelog

Release notes for Plunder. Each `## vX.Y.Z` section becomes the body of the
GitHub release for that version (wrapped in `.github/release-template.md`),
and is what the in-app **Patch Notes** screen shows.

**How to release:** add notes under `## Unreleased` as you work. When you're
ready, rename that heading to `## vX.Y.Z`, set the same version in
`src/Version.h` (`PLUNDER_VERSION`), and push to `master`. The release
workflow builds `Plunder.zip`, `Plunder_Knulli.zip` and `Plunder.apk` and
publishes the release. Pushes that don't change the version don't release
anything.

Preview a release body locally with `scripts/release-notes.sh X.Y.Z`.

## Unreleased

## v4.2.0

### New in this update

- **1337x as a source (Android, Linux and Windows).** 1337x's game section is on the Rom Sites page: Windows, Switch, 3DS, DS, Wii, GameCube, PlayStation 1 to 4, PSP, Xbox, Xbox 360 and Dreamcast. Uploads of the same game are merged into one card, and its page lets you pick an upload. Games download by torrent. The first time you open it, 1337x's check appears in a built-in browser and usually passes by itself; its sign-in stays in memory and is never saved.
- **1337x in search.** The offline catalog includes about 9,000 1337x games, so search finds them without opening the site. For Windows it holds the newest 3,000 uploads, as many as 1337x lists.
- **Torrents on Android.** The Android app downloads torrents too, so 1337x games, FitGirl's torrent-only games and Internet Archive torrents work on phones and handhelds.
- **Search in the Filters pickers.** The Console and Site lists in search's Filters have a search field at the top (Y, or tap it): type "gba" or "game boy" to find a console quickly.
- **Torrents (Linux and Windows).** Downloads has a new **Add torrent** button (or L): paste a magnet link or open a .torrent file, pick the files you want and the console they're for, and the torrent downloads alongside your other games, with pause, resume and cancel. Plunder stops sharing a torrent as soon as it finishes.
- **Internet Archive torrents (Linux and Windows).** Internet Archive games and ROM pack files now have a torrent button next to Download. It gets the same file over BitTorrent, from other people and from the Archive's own servers. The usual download links are still there. When the Archive has changed its own files in an item since making its torrent, the last bits of a game can't come over BitTorrent; Plunder then gets just those from the Archive's servers, after checking that their copy is the torrent's.
- **Torrents show their peers.** A torrent's progress says how many people it's connected to out of how many it knows of ("2 of 14 peers"), and while it's still looking, how many it has found.
- **Your PC store games in the Library (Linux and Windows).** Games you own on Steam, Epic Games, GOG, EA, Ubisoft and itch.io show up in the Library, marked installed or not. Installed games have a **Play** button; Steam games that aren't installed have **Install** (Steam downloads them in the background), and the others a **Store page** button. Steam is read from its own files, Epic and GOG from Heroic, and EA, Ubisoft and itch.io from Lutris, so you sign in once in those launchers and they keep running your games with their Proton or Wine set-up. On Windows Plunder reads the stores' own apps instead: Steam, the Epic Games Launcher, GOG Galaxy, the EA app, Ubisoft Connect and the itch app (and Heroic, if you use it there). Epic, EA and Ubisoft list the games installed on the PC; Steam, GOG Galaxy and the itch app also list the ones you own but haven't installed.
- **Epic games get full game pages.** An Epic Games game's page shows what its Epic store page has: the description, developer and publisher, genres, release date, screenshots, the game's logo over its header art, and its trailer, which plays on the page. Games Epic has no pictures for get Steam's, as before.
- **Search, card size and a store filter in the Library.** Type to narrow the games down by title (Y, or click the field; B clears it). The Grid view has the S M L card size the other grids have. The PC tab has a store filter at the right of the tabs: All, Steam, Epic, GOG, Ubisoft, itch.io, EA, and Other (games downloaded with Plunder and the other launchers). Y no longer opens a store game's store page from the Library; its page and its row still have the Store page button.
- **The new Epic Games Launcher (Windows).** Plunder reads the overhauled Epic Games Launcher too, and with it lists every game you own on Epic, not only the installed ones; **Install** asks the launcher to download one. The old launcher's files are still read.
- **Library tabs.** All, PC, then a tab per console. L and R switch tabs.
- **Library views (Linux and Windows).** List, Grid and Carousel: the covers glide to the game you pick. Start (V on a keyboard) or the button at the top switches; Plunder remembers your choice. Choosing a game opens its page.
- **PC stores as sources (Linux and Windows).** Steam, Epic Games, GOG, EA, Ubisoft and itch.io are on the Rom Sites page and in search. Search covers each store's whole catalog where it has a public search (Steam, Epic Games, GOG and itch.io); for EA and Ubisoft it finds the games you have. Games you own say so, and **Filters › Show › Owned games** narrows search to them.
- **Store game pages.** A store game opens on its own page: **Play** when it's installed, **Install** when you own it and the launcher can install it, else **Store page**, where you buy it in the store itself (Plunder never buys anything).
- **Linux: the stores' libraries Lutris syncs have covers.** Epic Games, GOG and Ubisoft games that come from Lutris show their box art (from Lutris's own art, else the store's), and GOG's open their store page.
- **Linux: Play says when a launcher is missing.** If Steam, Heroic or Lutris isn't installed (or was removed and left its files behind), Play tells you so instead of nothing happening.
- **Card trailers on every cover shape.** Rest on a game and its trailer plays in the card with tall and square covers too, not only wide ones. It fills the card, cropped at the sides, never squeezed.
- **Trailers on Windows.** Game trailers play in the Windows app: in the card when you rest on a game, and full size from the game page (Close, Esc or B closes it).
- **Windows: the window fits your screen.** Plunder opens at 80% of the screen instead of a fixed 1280x720, and the pictures no longer disappear after you maximize or resize it.
- **FitGirl on Windows.** FitGirl is on the Windows app's Rom Sites page. Its FuckingFast downloads work as on Linux: FuckingFast's check opens in a built-in browser (Microsoft Edge WebView2, part of Windows 10 and 11) and usually passes by itself; Close, Esc or B closes it. Its sign-in stays in memory and is never saved. Torrents work too, and need no check.
- **Windows in releases.** Releases include **Plunder_Windows.zip**, and the Windows app updates itself from them.
- **FitGirl by torrent.** FitGirl game pages have a torrent button beside Download, and games with no direct download use the torrent for Download itself. It fetches the same files as the direct download, leaving out FitGirl's optional extras, and shows the peers it's connected to.
- **RetroAchievements.** Sign in under **Settings › RetroAchievements** with the same username and password you use in RetroArch or PPSSPP (Plunder keeps only the sign-in, never your password). Game pages then have an **Achievements** section: how many you've earned and your points, two rows of badges (earned ones in colour) and **View all**, a full-screen list of every achievement with what to do to get it and its points. Choose one for the full text, how rare it is and a button to its RetroAchievements page with players' tips. Before you download a game it's matched by name ("probably supported"); once it's downloaded Plunder checks the file itself, the way emulators do, and tells you whether that exact version is supported.
- **Android: screenshots open in landscape.** Tapping a screenshot on a game page while the phone is upright turns the screen sideways so the picture fills it; closing the viewer turns it back.

### Fixes in this update

- **Games you delete outside Plunder stop showing as installed.** Deleting a game's files in a file manager used to leave its page saying Installed until the next restart. The game page and the Library now notice within a few seconds and offer Download again.
- **The top bar's tabs no longer run into the clock (Windows).** The tab names now leave room for the window buttons, and show as icons only when they don't fit.
- **Full-size app icon (Windows and Linux).** Plunder's icon filled only part of its square, so it looked smaller than other apps' on the taskbar and in the Start menu. It now fills it, like theirs.
- **Library covers load faster.** Epic Games covers come at the size the Library shows them (about 25 KB instead of 500 KB each), and a cover appears as soon as it has downloaded instead of up to 5 seconds later.
- **No empty `.plunder-downloads` folders.** Finished and canceled downloads no longer leave an empty `.plunder-downloads` folder behind in the console's ROM folder.

## v4.1.3

### Fixes in this update

- **Android: typing in search works again.** Letters typed in the new text box now reach the search: it searches as you type, and the "Search every site" hint goes the moment you type instead of lingering under your text.

## v4.1.2

### Fixes in this update

- **PC: the mouse lights things up.** Whatever is under the pointer gets a highlight and the pointer turns into a hand; moving the mouse hides the keyboard's focus until you press a key again.
- **PC: no controller hints without a controller.** The "A Open  B Back" hints at the bottom only show while a controller is connected.
- **PC: Up from the top of Home reaches the top bar.** Left / Right move along the tabs, Enter opens one, Down or Esc goes back to Home.
- **Android: search works like a normal text box.** Typing in a search field now uses Android's own text box: letters show as you type (no more waiting for the word to finish), long-press selects text, and copy, paste and the keyboard's suggestions work as in any app. A controller still moves around and B still finishes.
- **Game pages: no dark band above the hints.** On games with bright art (Steam's, for PC games) the fade at the bottom of the page stopped above Move / Download / Back, so it hung in mid-air with the art showing again below it. It now runs down to the bottom edge.

## v4.1.1

### Improvements in this update

- **A top bar on the PC.** On Linux in a landscape window, the menu's places are always on screen across the top: Home, Rom Sites, Search, Downloads (with its count), Library and Artwork, with the clock, the download status, Settings and Exit on the right. Click one to go there; the current place is lit. In a narrow window or at a big zoom the tabs show just their icons. The menu still opens with Esc or the Guide button.
- **Home shows the game's real art.** The banner for the last game you opened now uses the wide picture its game page found (Steam's art for PC games, a gameplay screenshot for retro ones), sharp, instead of a blurred copy of the cover. It shows once you've opened that game's page with this version; games without art keep the blurred cover.
- **The Plunder logo.** The ship from the app icon replaces the plain "P" badge in the top bar and the menu.

## v4.1.0

### Improvements in this update

- **Plunder on Linux.** A .deb for Debian, Ubuntu and Mint, and a Flatpak for any distro and the Steam Deck. Games go to `~/Emulation/roms` (EmuDeck's folders), the window resizes and F11 toggles fullscreen; on a Steam Deck it starts fullscreen in the Compact size. To update, install the new .deb or .flatpak from the release page.
- **Edit search text anywhere.** Tap inside the search field to put the cursor there and fix a letter; long searches scroll sideways to follow the cursor (or swipe left and right to move it a letter at a time). On a PC, the arrow keys, Home and End move it too.
- **More room for games on phones.** Held upright, the games list has a slimmer header: card size sits on the search line and cover shape is in Settings. Without a controller, the button hints at the bottom are gone, leaving just the tab bar.
- **Home's rows keep sliding** when you flick them, instead of stopping where your finger let go.
- **Tap a game's picture to see it full screen.** On the game page, the art behind the title opens big, like the screenshots.
- **On phones, a game's page keeps its cover.** The top no longer swaps to Steam's wide art a few seconds after it opens.
- **Sites and consoles you used last come first.** Opening a site (or a game from it) moves it to the top of Rom Sites, and opening a console moves it to the top of that site's consoles; the rest keep their usual order.
- **Nothing over the top of Home on phones.** The "Good morning" line and the P badge are gone in portrait.
- **Pick the console a game is saved for.** When Plunder can't tell a game's console, the button says Choose console instead of Unavailable; on any other game the console button next to Download saves it for another console (a different ROM folder).
- **All games shows the best-known games first.** Games with a real cover, recognised as a retail game (no betas or hacks) and with screenshots or a trailer come first, then the rest; A-Z in each. The All Sites console lists do the same.
- **The tab bar shows where you are.** Sites, Search, Downloads and Settings now light up when open, not just Home.
- **Typing on Linux PCs.** Search and other fields take your keyboard directly (Backspace deletes, Enter or Esc finishes, Ctrl+V pastes). The on-screen keyboard only shows while a controller is connected.
- **Card trailers start halfway through**, past the opening logos.
- **Zoom on Linux PCs.** Plunder's window now uses the screen like a desktop app: smaller text, more cards per row and a slimmer header. Settings has a Zoom slider (50% to 200%), and Ctrl + / Ctrl − / Ctrl 0 or Ctrl and the mouse wheel zoom like in a browser.
- **FitGirl downloads start on Linux PCs.** FuckingFast's check passed, but the download went straight back to "Needs the human check": Cloudflare refused Plunder's request for the file link. That request now goes the same way as the built-in browser's.
- **Web pages no longer stay blank on Linux PCs.** The download screen, trailers, FitGirl and Vimm's check showed only a white or grey page on desktops like Ubuntu's GNOME; they now draw inside Plunder's window. Pages are drawn without the GPU, which some graphics drivers couldn't show there (`PLUNDER_WEB_GPU=1` turns the GPU back on).
- **The download screen on Linux.** Starting a download, or pressing the trailer button while one runs, now opens the download screen with the trailer behind it (its page was missing from the Linux build).
- **FitGirl, Vimm's check and trailers on Linux.** Web pages open inside Plunder's window, as on Android, so FitGirl Repacks is listed, Vimm's "are you human" check can be passed, and trailers play (full screen and muted in game cards). Everything works with a controller. On a web page, the left stick or D-pad moves a pointer, A clicks, the right stick scrolls, B goes back and Start closes. In a trailer, A plays or pauses, Y mutes and B closes.

## v4.0.1

### Fixes

- **Bigger controls on phones.** Held sideways, Android phones now use the Compact layout, so buttons and the side menu are big enough to tap. Change it in Settings → Interface size.
- **No intro when upright.** The intro video is skipped when Plunder starts in portrait.
- **Swipe through screenshots.** On a game page, slide the Media row with your finger to scroll through the trailer and screenshots; a flick keeps it sliding.
- **Landscape by default on Android.** Plunder now starts in landscape. Pick Auto or Portrait in Settings → Screen rotation; a Portrait choice you already made is kept.

## v4.0.0

### Improvements in this update
- **A new look, everywhere.** Every screen is rebuilt on one set of cards, rows, buttons and sheets, in the Plus Jakarta Sans font, over a soft blurred backdrop of the game you're on. Button hints follow your controller: Xbox letters, Nintendo letters, or PlayStation shapes.
- **Home.** Plunder opens on a home screen: a big card for what you're doing (a download in progress, or the game you looked at last), then rows of your recent games and what was just added on the site you used last. B opens the menu.
- **Library.** A new screen lists every game Plunder installed, grouped by console, with its size on disk. Open a game, or remove it; removing happens in the background, so nothing freezes while the files go.
- **The menu.** Press Guide (or Esc on Home, or swipe in from the left edge) for a menu with Home, Rom Sites, Search, Library, Downloads, Artwork and Settings. On a phone held upright, a tab bar along the bottom does the same.
- **Fits your screen.** Plunder picks a layout for your screen size: Compact for small screens like 640x480 (and on Trimui and Knulli handhelds), Handheld, TV, and a phone layout when held upright. Change it in Settings → Interface size.
- **Rotation (Android).** Turn your phone and Plunder turns with it, keeping your place. Settings → Screen rotation locks it if you prefer.
- **Card size and cover shape in the grid.** Press Up from the first row of games to switch between small, medium and big cards, and tall, square or wide covers. The page number follows the game you're on.
- **Trailers in wide grids (Android).** With wide covers, rest on a game for a second and its trailer plays, muted, right in the card.
- **Search by console.** Results are grouped by console with a row of filters ("All consoles", then each console with its count), and fill in as each site answers. Each row shows the size and how many sites have it.
- **Downloads at a glance.** The header sums it up ("2 in the queue · 22 MB/s · 41 GB free"), with Pause all / Resume all. Failed downloads show in red, ones that need a check in amber, finished ones with a check mark.
- **Settings in one list.** Interface, Sources and accounts, Storage and About, with each control right in its row. New: an accent colour, Reduce effects (turns itself on if your device struggles), and Clear cache with the cache's size.
- **Exit is in the menu.** Exit is no longer a tile on Home: open the menu (Guide, or B on Home) and pick Exit, the last item. On Trimui and Knulli that's how you leave Plunder.
- **Patch notes in Settings.** Patch notes moved from Home to Settings → About, next to Check for updates.
- **Back on Home opens the menu (Android).** The Back button or gesture on Home opens the menu, the way B does with a controller.
- **Typing.** The on-screen keyboard fits phones held upright and leaves more room for results on small screens. Long option lists in the search Filters sheet scroll by touch.
- **Filters as chips.** A site's filters (Region, Sort by, Order, Genre) are chips in the same row as the search field, so the games keep all the room. Press Right from the search field to reach them; A opens a chip's list right under it, and a chosen filter lights up. Clear resets them all. On a site's console, the search runs when you press Done.
- **Faster game pages.** The top of a game page (Steam's wide art and logo) shows as soon as it's downloaded; the screenshots and trailer load after it, all at once.
- **Smoother backgrounds.** The blurred picture behind the screens is smooth, without blocky steps, even when it comes from a small picture.
- **A new game page.** One page that scrolls over the game's own art: the picture fills the screen, with the game's logo (or name), a short summary, genre chips, a big **Download** button and round buttons for Sources, Trailer and Remove. Below: Console, Size, Released and Region at a glance, a details card, the trailer and screenshots as big tiles, and the full description. Scrolling blurs the art behind the page like frosted glass. PC, Switch and PlayStation games get Steam's artwork, logo, summary, genres and developer.
- **Watch the trailer while it downloads (Android).** Press Download and the game's trailer plays full screen, with the progress in a slim frosted bar along the bottom: percentage, size and speed, then a check when it's ready. B (or "Keep browsing") goes back; Y mutes. The game's art shows until the trailer starts.
- **Sharper pictures.** Steam screenshots are full size (1920x1080) and trailers start at the best quality (1080p). Retro screenshots are enlarged in whole pixels in the viewer, so pixel art stays crisp.
- **Steam finds more games.** Names written with dots ("Grand. Theft. Auto. V.v 1.0.3179") are read properly, and a re-release still counts ("Grand Theft Auto V" finds "Grand Theft Auto V Enhanced"). Games that found nothing before look again.
- **Steam art for more PC games**: games filed under a site's own "Windows" console now get Steam's art too. When Steam only has a re-release (Vice City → "The Definitive Edition"), the page shows your game's own name instead of the re-release's logo, and PC titles drop file-name clutter ("Grand Theft Auto Vice City. 7z" → "Grand Theft Auto Vice City").
- **Trailers with a controller**: A opens the trailer and plays / pauses it, B closes it, the same buttons as everywhere else in Plunder (they were swapped on Nintendo-style layouts like the Retroid's). The volume buttons work while a trailer or the download screen is up.
- **One card per PC game**: Windows and Switch uploads named like files ("Silksong GOG. 7z", "Silksong v1.0.30000 (GOG)") join into one game with its sources, like retro games already do.
- **Why it's unavailable**: an "Unavailable" game says why under the button (an upload with no game file, a login needed, ...).
- Stats a site leaves as "unknown" aren't shown.
- **Sharper everything.** Text, icons and rounded corners are drawn at your screen's real resolution (crisp on 1080p screens like the Retroid Pocket 5), with real bold weights of the Inter font and smooth icons.

### Fixes
- Search no longer closes Plunder when a site answers with an error.
- Hexrom consoles with no games in the catalog (Amiga 500, Amstrad GX4000, Acorn Electron, ...) now list the site's games instead of "Nothing here". Hexrom's new page layout is read too, and its Sort by and Order filters work again (Ascending was ignored).
- Games a site has no cover for show the site's logo, not a blurry "no cover" picture stretched over the card.
- Steam art for games named with an edition Steam doesn't list ("Warhammer 40,000: Rogue Trader – Voidfarer Edition" finds "Warhammer 40,000: Rogue Trader").
- On Home, "Continue browsing" shows as soon as it fits, without scrolling down first.
- The menu stays open while you move through it with the D-pad (any button used to close it).
- Android: no more coloured frame around the screen after using a keyboard or some controllers.
- Leaving Settings while it checks for updates no longer crashes.

## v3.0.0

### Improvements in this update
- New **download manager**. Press Download and keep browsing: games download in the background while you look around, and a small pill at the top shows how far along they are. A short message pops up when a game is saved.
- A new **Downloads** screen (main menu, or tap the pill) lists every download with its progress, speed and time left. Pause, resume, cancel, retry, or move a game to the top of the queue.
- Downloads pick up where they stopped: after a pause, a network hiccup, or closing Plunder. Unfinished downloads come back paused the next time you open Plunder; press **Resume all** to go on.
- Network errors are retried on their own (up to 5 times), and expired download links are fetched again from the game page.
- Plunder checks there's enough free space before a big download starts.
- Android: downloads keep going when you switch to another app, with their progress in a notification. Tap it to get back to your downloads.
- **Remove game** on a game's page, right under Installed, deletes the downloaded files (it asks first).
- **Cover art packs**: Settings → **Artwork** downloads real box art for a console in one go (for example Game Boy Advance, about 4,500 covers). Games show the box art instead of each site's picture, wherever a match is found. **Download all** gets every pack, and **Download for my consoles** only the ones for consoles you already have games for. Packs update weekly and can be removed any time. Nothing extra ships with Plunder.
- New **Cover Shape** setting: Wide, Square or Portrait game cards. The same box art is cropped to fit, so there's no extra download.
- Screen titles are centered at the top so they're easier to read.
- Android: a back button sits at the top left of every screen. Actions like **Type** and **Filters** are big buttons you can tap easily, and controller buttons only show when a controller is connected (one connected later, like over Bluetooth, now works too).
- Android: the search **Filters** work by touch: tap Console, Site or Sort, pick an option, and tap **Search sites live** or **Done**.
- Android: tapping a game while the keyboard is up closes the keyboard and opens the game.
- The game page's cover follows your **Cover Shape** setting.
- Scrollbars are thicker and run the full height of the list. On touch screens you can drag them to jump through long lists. Settings → Artwork scrolls smoothly with your finger.
- **One game, every site.** When a game is on several sites, search shows it once with how many sites have it ("4 sites").
- **Best source, picked for you.** Open a game and Plunder looks for the same game on the other sites. It picks the best one: your region first, then sites that work, then the site that downloads fastest for you. It learns those speeds from your own downloads. A line under Download says where it comes from ("From Hexrom · fastest for you"). Tap it, or press Down then A, to see every source and choose another.
- **Screenshots and trailers.** Game pages show the title screen and a gameplay screenshot. Tap one, or press X, to see it big. On Android a **Trailer** tile (or Y) plays the game's trailer inside Plunder. PC, Switch, PS3, PS4, Wii U and Xbox 360 games get screenshots and the trailer from the Steam store when the game is sold there. Trailers fill the screen; Back, B or the Close button ends them.
- **All Sites.** A new card in ROM Sites lists every game from every site, each game once, A to Z: all games together, or one console at a time.
- **Search consoles.** Console lists (ROM sites, All Sites, Settings > ROM Folders, Settings > Artwork) have a search field on top: Y or tap it and type a name, short forms like "snes", "n64" or "gba" work too. In ROM Folders, "Use usual folder" moved from Y to X.
- **Search in All Sites game lists.** Search the games of the console you opened (or every game), across all sites.
- **Card Size.** New in Settings: Big, Medium or Small game cards (4, 5 or 6 per row on a 16:9 screen), for any cover shape. Until you pick one, your cards stay the size they were.
- **Search on touch screens.** Filters is now a button inside the search field (with a count of the filters that are on); the big Type / Filters / Search buttons at the bottom are gone, since tapping the field types.
- **Up to the search field.** With a controller, Up from the top row moves onto the search field: A types, Down goes back to the list. On Search, Right then picks the Filters button.
- **Screenshots with a controller.** On a game page, Right moves into the screenshot / trailer strip; Left / Right move along it and A opens the picture or plays the trailer.
- **Trailers** pause when you leave the app (Home, another app, screen off), and their Close button matches the app. On touch screens the game page drops its Screenshots / Trailer buttons: tap the pictures and the trailer tile.
- **Console icons.** Every console in a site's list has its icon.
- **Flick to scroll.** A fast drag keeps lists sliding after your finger lifts.
- **Screenshots fill the screen**, with arrows at the sides; swipe to see the next one. The Sources list scrolls with your finger.

## v2.10.1

### Improvements in this update
- Internet Archive: new consoles (like Windows on Android) show right after an update, without waiting for the nightly catalog.

## v2.10.0

### Improvements in this update
- New ROM site: **ConsoleRoms**. 51 consoles (42 on the Trimui), with covers, search and direct downloads, no checks or waiting.
- Android: the Internet Archive now lists **Windows** games (about 23,000, as ISOs and installers for Winlator or similar) and Windows 3.x games, plus DOS, Commodore 64, Amiga, Atari 800 / ST, Apple II / IIgs, Amstrad CPC, ZX81, TRS-80, Macintosh and Flash.
- Games without cover art show their site's logo instead of an empty box.
- Fixed covers that showed up cut off or scrambled, mostly on Vimm's Lair.
- Game lists on Romspedia now show their real page count ("Page 1 of 41" instead of "Page 1 of 3").
- The nightly catalog no longer drops the end of very large Internet Archive consoles.

## v2.9.0

### Improvements in this update
- New ROM site: **Vimm's Lair**. Browse its consoles (the Trimui build hides the ones it can't play), page through each console letter by letter, and search. Covers come from Vimm's box art, and multi-disc games download every disc.
- Vimm's Lair shows its downloads only after a quick "are you human" check in a real browser. On Android, Download opens the check in Plunder; pass it once and the download starts. On the Trimui and Knulli, pass it on your phone or PC and enter the session code under **Settings > Vimm's Lair**. Plunder asks again when the session runs out.

## v2.8.2

### Improvements in this update
- Touch screens: the Search & filter dialog in a game list can be used by touch. Tap the search field to type (on Android, the keyboard comes up), tap a dropdown and an option to pick it, and tap Apply.

## v2.8.1

### Improvements in this update
- Knulli and Android list every console, including PS2, PS3, PS Vita, GameCube, Wii, Wii U, Switch, 3DS, Xbox, Xbox 360 and PC, and Internet Archive ROM packs for all of them. Games are saved in the system's folder for that console (created if missing), or a folder named after the console. The Trimui build still hides consoles it can't play.
- Touch screens: the selection highlight is hidden while you use touch, and comes back as soon as you press a button.
- GameCube files from Internet Archive ROM packs no longer end up in the Neo Geo Pocket Color folder.
- Android: the intro video plays at start (tap or any button skips it; Settings > Disable Intro turns it off), and choosing Exit closes Plunder completely, so the next start no longer shows oversized text and missing borders.
- Fills screens of any shape: wide phones (like the Galaxy S25), 4:3 and square handhelds now use the whole screen instead of showing bars at the sides. Game lists show more or fewer columns to match, and dialogs and the keyboard fit narrow screens.

## v2.8.0

### Improvements in this update
- Plunder for Android: download Plunder.apk and install it on Android handhelds such as the Retroid Pocket. It works with the built-in controls and with touch (tap, swipe and drag), types with the Android keyboard, and saves games to /storage/emulated/0/ROMs/<console> (ES-DE folder names) or any folder you pick per console. Updates install from Settings > Check for Updates.
- Downloads, pages and covers are fetched by Plunder itself instead of the system's curl/wget, with up-to-date HTTPS (TLS 1.3) on every OS. Downloads that stall for a minute stop instead of hanging, and canceling is instant.
- Internet Archive game lists open instantly from the catalog (most downloaded first) when you're not logged in. Lists that still come from the site load the next page in the background before you reach the bottom.
- Smooth scrolling: the analog stick now scrolls game lists and descriptions smoothly (faster the further you push it) instead of jumping two rows at a time, and moving with the D-pad keeps the selected game centred on screen.
- ROM Folders (Settings): see where each console's games are saved and choose your own folder for any console (on Android with the system folder picker). Y switches it back to the usual folder.
- Zip, 7z and RAR files are unpacked by Plunder itself (no bundled 7z program any more), and an archive that fails to unpack no longer leaves a hidden temp folder in your ROM folder.
- A download that drops out is retried twice, after a short pause, instead of failing at once.

## v2.7.0

### Improvements in this update
- Plunder now runs on Knulli. Download Plunder_Knulli.zip, put Plunder.sh and the Plunder folder in roms/ports, and start it from Ports. Games are saved straight into Knulli's ROM folders (roms/gba, roms/snes, roms/megadrive...), and new games show up in EmulationStation as soon as you leave Plunder.
- Each OS now updates itself with its own build from Settings > Check for Updates.

## v2.6.0

### Improvements in this update
- New ROM site: Internet Archive. Browse console games from archive.org (Game Boy, SNES, Mega Drive, PlayStation, Atari and more), sort by most downloaded, title or newest, and download straight into the right ROM folder.
- ROM packs: browse archive.org's ROM sets, open one to see its files, and download a single game or a whole console set. Big zips can be opened too, so you can take one game out of a set without downloading all of it.
- Internet Archive login (Settings > Internet Archive) unlocks login-only games and ROM packs. Plunder keeps only the login session, never your password, and sends it only to archive.org.
- Downloaded files keep their real names ("Super Mario World (USA).sfc" instead of "Super%20Mario%20World%20(USA).sfc").
- A failed download no longer saves the site's error page as if it were the game.

## v2.5.0

### Improvements in this update
- Global search: a new Search screen on Home looks through every game on every site at once. Results update as you type, can be filtered by console, site and sort order, and open straight into the right site. "Search sites live" asks the sites directly for games newer than the catalog.
- Covers that were already downloaded are no longer downloaded again.
- Twice as many Romspedia games: the old page reader skipped every other game on Romspedia's lists. Hexrom lists are now complete too.
- Game pages show the real description (no more "Download Rom" line), Romspedia games show their region, and titles keep their accents and symbols ("Pokémon", "Sword & Shield").
- Site pages are read with a proper HTML parser: 20–100× faster on the device and far less likely to break when a site changes its layout.
- Security: web addresses and file names from the ROM sites are no longer passed through a shell, so a malicious page can't run commands on your device.

## v2.4.0

### Improvements in this update
- Game catalog: consoles and complete game lists now open instantly, and searching within a console is instant too. Plunder downloads a pre-built catalog of every game (updated daily) in the background and falls back to the live sites when needed.
- Faster page loading: Plunder is now built with compiler optimisations, so it processes site pages about 3–5× faster on the device.
- Cover art now loads on every firmware: Plunder decodes WebP images itself instead of relying on the system's image library, which can't read them on stock or CrossMix.

### ⚠️ Known Issues
- Regex-based scraping can be messy (plan to improve modularity + readability)

## v2.3.0

### Improvements in this update
- Brand-new look: a modern, dark interface across every screen, with smooth text, rounded cards and button hints at the bottom of each screen.
- Game lists now show cover art in a four-column grid; consoles show their game count at a glance.
- Redesigned game details page, search & filter window and on-screen keyboard.
- All five themes refreshed, with live previews on the Themes screen.
- Hexrom game pages show the title, size, release date and region again.
- Romspedia downloads work again for files with spaces in their names.
- Patch Notes load from GitHub again.
- Removed Gamulator, which is no longer online.

### ⚠️ Known Issues
- Some images may not load due to missing WebP support in CrossMix `SDL2_Image`
- Regex-based scraping can be messy (plan to improve modularity + readability)

## v2.2.0

### Improvements in this update
- MAJOR improvements to compatibility, more games will be available to download from every scraper because of the next fact.
- Found a 7z binary we can use, works much better than unzip, allowing us to unzip .7z, .rar and potentially others if needed, now implemented.

### ⚠️ Known Issues
- Some images may not load due to missing WebP support in CrossMix `SDL2_Image`
- Regex-based scraping can be messy (plan to improve modularity + readability)

## v2.1.0

### Improvements in this update
- Added a themes button and new carousel in the settings menu.
- Select different themes to change the look of your interface

### ⚠️ Known Issues
- Some images may not load due to missing WebP support in CrossMix `SDL2_Image`
- Regex-based scraping can be messy (plan to improve modularity + readability)

## v2.0.0

### Improvements in this update
- "Check for updates" button in settings was added, you can see the current information below it
- Automatically checks for updates when Plunder starts and it informs you in the main screen
- Updating straight from github releases

### 🚀 Features
- Scrapes several romsites for games
- Modular scraper system (more romsites can be added)
- Filtering system to quickly find games
- Direct mapping of consoles to device folders
- One-button **cache clearing** for performance
- Auto updating

### ⚠️ Known Issues
- Some images may not load due to missing WebP support in CrossMix `SDL2_Image`
- Regex-based scraping can be messy (plan to improve modularity + readability)

## v1.0.0-beta

### 🚀 Features
- Scrapes several romsites for games
- Modular scraper system (more romsites can be added)
- Filtering system to quickly find games
- Direct mapping of consoles to device folders
- One-button **cache clearing** for performance

### ⚠️ Known Issues
- Some images may not load due to missing WebP support in CrossMix `SDL2_Image`
- Regex-based scraping can be messy (plan to improve modularity + readability)
- No auto-update yet (planned for future releases)
