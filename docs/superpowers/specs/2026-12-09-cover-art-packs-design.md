# Cover art packs — design

Part 2 of Plunder's modernization (1: download manager, done; 3: one entry per
game with a store-style page, later).

## Why

Game covers today come from each ROM site. They differ a lot: some sites have
real box art, some have wide banners or screenshots, and some games have no
cover, so Plunder shows the site's logo instead. The user wants Plunder to look
like a modern game store, with proper box art everywhere. Small devices (the
Trimui has little storage) must not pay for that unless they want it. So **covers
don't ship with the app**: Settings offers a download per console.

The packs also build the game matching (site title → standard game name) that
part 3 will reuse to merge one game's listings across sites.

## Goals

- Settings → **Artwork**: a list of consoles, each with its pack size and number of
  covers, and Download / Update / Remove.
- With a pack installed, games of that console show the pack's front cover, offline
  and instantly, in game lists, global search, the game page and the Downloads screen.
- Order of covers: **pack cover → the site's own cover → the site logo**.
- Packs are small: front covers only, resized (target: GBA pack ≈ 30–40 MB rather than the
  2.5 GB of originals).
- Packs download through the download manager (progress, pause/resume, background on
  Android, survive a restart).

## Non-goals

- Screenshots and title screens (part 3's game pages, fetched on demand there).
- Merging one game's listings across sites (part 3).
- Covers for consoles libretro has no box art for (e.g. Windows): they keep the site covers.

## Anti-goals (would make this a failure even if it works)

- **A wrong cover.** A sequel's or another game's box on a game is worse than the site's
  own picture. Only exact matches count; near-matches (typos) never get a pack cover.
- Making the app heavier for people who don't download packs, or slowing list scrolling
  on the Trimui.

## Source of the art

[libretro-thumbnails](https://github.com/libretro-thumbnails) on GitHub: one repo per
console (e.g. `Nintendo_-_Game_Boy_Advance`), front covers in `Named_Boxarts/`, named
after the No-Intro / Redump dump names (`Advance Wars (USA).png`). Originals are big
(GBA: 5,961 covers, 2.47 GB; the PS1 repo is 6.8 GB), so Plunder never downloads them
on a device. (libretro's own pack server, thumbnailpacks.libretro.com, no longer works.)

## Approaches considered

1. **Our own small packs, built weekly, hosted in a separate repo (chosen).** A weekly
   job takes one front cover per game from libretro (best region), resizes it, and
   publishes one pack per console. The device matches titles against the pack's full
   name list. Small, fast to install, works offline.
2. **Each device builds its pack from libretro's originals.** Nothing to host, but GBA
   alone means ~800 MB of downloads and decoding thousands of big PNGs on the handheld
   (an hour or more on a Trimui). Rejected.
3. **No packs; fetch covers while browsing.** Light, but it isn't what the user asked
   for (an optional download in Settings). Rejected.

**Hosting (the user's decision):** a separate public repo,
**github.com/StefanAngelovski/plunder-art** (created). The covers are publishers' box
art; if a takedown ever came, it would hit that repo and not Plunder itself.

## How it works

### The pack builder (runs in the `plunder-art` repo)

A GitHub Actions workflow in `plunder-art`, weekly and on demand. It needs no secrets:
it reads Plunder's public source and catalog, and publishes to its own repo with its
own `GITHUB_TOKEN`.

1. Check out Plunder (public) at a pinned ref (`PLUNDER_REF` in the workflow; `master`
   once this work is merged) and build a small C++ tool from it, `tools/art/artpack`,
   which uses **the same key function the app uses** (one implementation).
2. For each console that has a libretro repo (a fixed table: Plunder console key →
   libretro repo name), list `Named_Boxarts/` through the GitHub tree API (one request).
3. Group libretro's names by key (rules below), drop non-retail names, and pick **one
   cover per key** (region preference below). The pack holds a cover for **every** retail
   game libretro has for that console, not only games in today's catalog: the device can
   then run both matching layers safely, and live search results and games added later get
   covers too.
4. Fetch only covers not already in the previous pack (the previous release's assets are
   the cache, so after the first run a week's work is small), resize to fit within
   **320×320** (keep the aspect ratio), and save as **WebP quality 80**.
5. Per console, write `<KEY>.zip` containing `index.tsv` + `covers/*.webp`, and publish
   all zips plus `manifest.json` as assets of a release tagged `packs-YYYY-MM-DD`, marked
   latest. Older releases beyond the last two are deleted (the repo doesn't grow forever).
6. **Report:** match Plunder's current catalog against each pack with the device's rules
   and print the match rate per console and site in the workflow summary (informational;
   the catalog isn't needed to build the packs).

`manifest.json`:
`{"format":1,"keyVersion":1,"generated":"…","packs":[{"key":"GBA","name":"Game Boy Advance","covers":2140,"bytes":34512345,"sha256":"…","version":"2026-12-13","url":"…/GBA.zip"}, …]}`

`index.tsv`: first line `#plunder-art TAB keyVersion TAB 1`, then one line per libretro key:
`<key> TAB <file name in covers/>`. It lists every retail key of the console.

**Key versions:** `keyVersion` changes whenever the key function's output changes. The
app knows the key versions it supports; a pack with another version isn't used, and
Settings shows "Needs a newer Plunder" on it instead of Download. The workflow builds
from the pinned ref, so the key version only moves when the ref is moved on purpose.

**Safety:** a console whose libretro listing fails keeps its previous pack. A pack that
shrinks by more than 20% isn't published (same rule as the catalog).

### Matching rules (exact layers only)

The rules come from the earlier measurement, where only exact layers were safe
(typo matching paired sequels):

- **Key:** the title, lower-case, accents folded; `[…]` and `(…)` removed (regions, serials,
  disc numbers); "Disc N" removed; "&" = "and"; a leading/trailing "The" dropped; Roman
  numerals II–XIII = 2–13; everything except letters and digits removed; a trailing
  console word ("gba", "snes", …) dropped.
- **Layer 1:** the site title's key equals a key in the pack's index.
- **Layer 2:** the part of the site title before a subtitle (" - ", ": ") has a key in the
  index, **and** the full title's key isn't in it. Safe because the index lists every
  retail key of the console. Both layers run on the device.
- **Several libretro names with one key** (regions, revisions): prefer USA, then World,
  then Europe, then Japan, then the shortest name; skip names marked Beta, Proto, Demo,
  Sample, Kiosk, Pirate, Unl, Hack.
- **Not matched:** no pack cover (the site's cover stays). Never fuzzy.

The **key function lives in Plunder's C++ source** (next to `Catalog::NormalizeForSearch`)
and is unit-tested with cases from the measurement (including sequels that must not match).

### On the device

- **Where packs live:** `AppDir()/art/<KEY>/` with `index.tsv` and `covers/`. On Android
  that's the app's own storage; on Trimui/Knulli the SD card next to Plunder.
- **Settings → Artwork** (a new Settings card): fetches `manifest.json` from the latest
  plunder-art release and lists consoles sorted by name: "Game Boy Advance · 2,140 covers ·
  33 MB" with a button **Download**, **Installed ✓ / Remove**, or **Update (+120 covers)**.
  A "Download all for my consoles" action at the top queues packs for consoles whose ROM
  folder **already has at least one game file in it** (checked without creating folders;
  `RomDir()` creates missing ones, so this needs a read-only helper). An empty folder made
  by the firmware doesn't count, so a Trimui doesn't get every pack. Without a network it shows the installed packs only.
- **Downloading:** a pack is a download-manager entry (shown in the Downloads screen with
  the console's name, e.g. "Game Boy Advance covers"). Its install step unpacks into a temp
  folder under `art/` and renames it into place, so a half-installed pack is never used.
  Free-space check: zip size ×2.
- **Using the covers:** at startup (and after a pack installs or is removed) the app loads
  each installed pack's `index.tsv` into memory (a few hundred KB at most). When a list,
  search result, game page or download row needs a cover, it computes the game's key from
  its title and console; on a hit it loads the local WebP (through the existing image
  cache and loader), otherwise it uses the site cover as today. Lookups happen once per item
  when the list is built, not per frame.
- **Remove** deletes `art/<KEY>/` and the covers fall back to the site's.
- **Update:** Settings compares the installed pack's `version` with the manifest's.

### Look (the user's decision)

One art download; the **card shape** is a setting. Settings gets a **Cover Shape** card
that cycles **Wide** (today's cards, the default) → **Square** → **Portrait**, saved
across restarts. Covers are **cropped to fill** the card (as today: centred
horizontally, a little towards the top vertically so box-art titles stay visible).
Square and Portrait cards are narrower, so more columns fit; the title line under the
cover stays. The shape applies to every game grid (site covers too) and to global search.

## Constraints

- No co-author attribution lines in commits. Each push to GitHub needs the user's OK; the first
  workflow run in `plunder-art` and the first published packs are pushes.
- GCC 7.5 on the Trimui/Knulli toolchains (`-std=gnu++17`); WebP decoding is already
  linked (`-lwebp`).
- The device never fetches from libretro directly.
- Packs must work offline once installed.
- **Push order:** the first pack run builds from Plunder's `master`, so it happens after
  this work is merged and pushed (with the user's OK). Until then the device code is
  tested with a locally built pack.

## Left to the builder

- The exact Settings → Artwork screen layout (follow the Downloads screen's style).
- How the download queue tells a pack entry from a game entry (a `kind` field is the
  obvious way) and where the pack install hook lives.
- The console key → libretro repo table (start with every console Plunder has a ROM folder
  for and libretro has box art for).
- Measuring the real match rate per console in the first build run and putting it in the
  workflow summary.
