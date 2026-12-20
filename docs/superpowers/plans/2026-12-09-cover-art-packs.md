# Cover Art Packs Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Optional per-console cover art packs (resized libretro front covers), downloaded from Settings → Artwork, shown in place of site covers when a game matches exactly.

**Architecture:** One C++ matching module (`src/art/ArtMatch`) is shared by the device and by a pack-building tool (`tools/art/artpack`). A weekly workflow in the `plunder-art` repo builds `<KEY>.zip` packs + `manifest.json` as release assets. On the device, `src/art/ArtPacks` installs packs into `AppDir()/art/<KEY>/` (through the download queue) and answers "cover file for this title on this console"; list screens swap in that local file.

**Tech Stack:** C++17 (gnu++17, GCC 7.5 on devices), SDL2, json-c, libarchive (existing `Archive::Extract`), libwebp (existing), GitHub Actions + ImageMagick/cwebp in the pack workflow.

**Spec:** `docs/superpowers/specs/2026-12-09-cover-art-packs-design.md`

## Global Constraints

- Only exact matching layers (Layer 1: full key; Layer 2: pre-subtitle key only when the full key isn't in the index). Never fuzzy.
- Key rules exactly as the spec's "Matching rules"; `keyVersion` = 1. The app uses packs only with a key version it supports.
- Region preference among one key's names: USA, World, Europe, Japan, then shortest name. Skip Beta, Proto, Demo, Sample, Kiosk, Pirate, Unl, Hack.
- Covers: fit within 320×320, aspect kept, WebP quality 80.
- Packs live in `AppDir()/art/<KEY>/` (`index.tsv`, `covers/`, `version`). Installs go through a staging folder + rename.
- Manifest URL: `https://github.com/StefanAngelovski/plunder-art/releases/latest/download/manifest.json`.
- Cover order: pack → site cover → site logo.
- No co-author attribution lines in commits. No pushes (Plunder or plunder-art) without the user's OK.
- Lookups happen when items are set, never per frame.

## Review Focus

1. A sequel or subtitle variant ("Final Fantasy II" against an index that only has "Final Fantasy"; "Castlevania - Aria of Sorrow" when both it and "Castlevania" exist) must never get another game's cover: Layer 2 refuses when the full key exists, and "II" and "2" give the same key.
2. A pack download interrupted or failing mid-extract must leave the previous pack (or none) in place and usable, never a half-filled `art/<KEY>`.
3. Removing or updating a pack while a list shows its covers must not crash (textures/paths held by the list).
4. Pack keys must be Plunder's own console folder keys (FC = NES, SFC = SNES, NGC = Neo Geo Pocket Color, PANASONIC = 3DO); a wrong key gives one console another's covers.
5. Settings → Artwork offline, or with a manifest that fails to parse or has an unknown keyVersion, must show installed packs and a clear message, not hang or crash.

---

### Task 1: Matching module

**Files:**
- Create: `src/art/ArtMatch.h`, `src/art/ArtMatch.cpp`
- Create: `tests/ArtTests.cpp`
- Modify: `tests/run.sh` (build + run `art_tests`), `Makefile` (src/art in sources if not globbed)

**Interfaces:**
- Produces (namespace `Art`):
  - `constexpr int kKeyVersion = 1;`
  - `std::string Key(const std::string& title);`
  - `std::string BeforeSubtitle(const std::string& title);` — "" when no " - " / ": " subtitle.
  - `bool IsRetail(const std::string& libretroName);`
  - `int RegionRank(const std::string& libretroName);` — USA 0, World 1, Europe 2, Japan 3, other 4.
  - `std::map<std::string, std::string> ChooseCovers(const std::vector<std::string>& libretroNames);` — key → chosen name (retail only, best region, then shortest).
  - `std::string CoverFileName(const std::string& libretroName);` — name with `/\:*?"<>|&` replaced by `_`, plus `.webp`.
  - `class Index { public: bool Load(const std::string& tsvPath); void Add(const std::string& key, const std::string& file); std::string Find(const std::string& title) const; size_t Size() const; int KeyVersion() const; };` — `Find` applies Layer 1 then Layer 2, returns the file name or "".

- [ ] **Step 1: Write the failing tests** in `tests/ArtTests.cpp` (same `check`/`checkEq` style as DownloadTests):
  - `Key("The Legend of Zelda - A Link to the Past (USA)") == Key("Legend of Zelda, The - A Link to the Past")`
  - `Key("Final Fantasy III") == Key("Final Fantasy 3")`, `Key("Final Fantasy II") != Key("Final Fantasy III")`
  - `Key("Pokemon - Emerald Version (USA, Europe)") == Key("Pokémon Emerald Version")`
  - `Key("Crash Bandicoot (Disc 1) [SCUS-94900]") == Key("Crash Bandicoot")`, `Key("Sonic & Knuckles") == Key("Sonic and Knuckles")`, `Key("Advance Wars GBA") == Key("Advance Wars")`
  - `IsRetail("Metroid Fusion (USA)")`, `!IsRetail("Metroid Fusion (USA) (Beta)")`, `!IsRetail("Tetris (World) (Unl)")`, `!IsRetail("Game (Proto)")`, `!IsRetail("Game (Demo)")`, `!IsRetail("Game (Kiosk)")`, `!IsRetail("Game (Pirate)")`, `!IsRetail("Game (Hack)")`, `!IsRetail("Game (Sample)")`
  - `ChooseCovers({"Advance Wars (Europe)","Advance Wars (USA)","Advance Wars (USA) (Beta)"})` → `{Key("Advance Wars") : "Advance Wars (USA)"}`; World beats Europe; shortest wins among equal regions (`"X (USA)"` over `"X (USA) (Rev 1)"`).
  - `CoverFileName("Ys I & II (Japan)") == "Ys I _ II (Japan).webp"`
  - Index Layer 1: index {Key("Golden Sun")→a.webp}: `Find("Golden Sun (EU)") == "a.webp"`.
  - Index Layer 2: index {Key("Castlevania")→c.webp}: `Find("Castlevania - Aria of Sorrow") == "c.webp"` **only** when Key("Castlevania - Aria of Sorrow") isn't in the index; with both {Castlevania, Castlevania Aria of Sorrow→d.webp}: returns "d.webp".
  - Sequel guard: index {Key("Final Fantasy")→ff.webp}: `Find("Final Fantasy II") == ""`, `Find("Final Fantasy 2: Dawn") == ""`.
  - `Index::Load` reads `#plunder-art\tkeyVersion\t1` header + lines; `KeyVersion()==1`; a file without the header → `KeyVersion()==0`.
- [ ] **Step 2: Run** `docker run --rm -v $PWD:/app -w /app plunder-demo tests/run.sh` — Expected: compile failure (no `src/art/ArtMatch.h`).
- [ ] **Step 3: Implement** `src/art/ArtMatch.{h,cpp}`. Key: NFKD-style accent folding for Latin-1/Latin Extended-A UTF-8 (é→e, ö→o, ñ→n …; drop other non-ASCII), lower-case, drop `[…]`/`(…)`, drop `disc|disk|cd N (of M)`, `&`→` and `, leading "the " and ", the" removed, split on non-alphanumerics, Roman II–XIII → 2–13 per word, drop one trailing console word from {gba,snes,nes,32x,psx,ps1,genesis,md,sfc,fc,n64,nds,gb,gbc}, join without spaces. (Mirror of the earlier measurement's `key()`, minus the ou/uu folding.)
- [ ] **Step 4: Run** tests — Expected: all art checks pass, other suites unchanged.
- [ ] **Step 5: Commit** `git commit -m "Art: title matching for cover packs"`

### Task 2: Pack building tool

**Files:**
- Create: `tools/art/artpack.cpp`, `tools/art/build.sh`
- Modify: `tests/run.sh` (build artpack, run a fixture check)
- Create: `tests/fixtures/art/names.txt`, `tests/fixtures/art/catalog.tsv`

**Interfaces:**
- Consumes: `Art::ChooseCovers`, `Art::CoverFileName`, `Art::Index`, `Art::kKeyVersion`.
- Produces (CLI):
  - `artpack index NAMES.txt OUT_DIR` — NAMES = libretro box art names without `.png`, one per line. Writes `OUT_DIR/index.tsv` (header + `key\tfile`) and `OUT_DIR/fetch.tsv` (`libretro name\tfile`, one per chosen cover). Prints `covers N`.
  - `artpack report PACKS_DIR CATALOG.tsv CONSOLEMAP.tsv` — CONSOLEMAP: `pack key\tconsole folder key`. For each catalog game whose console (via `Catalog::ConsoleKeyFor` → pack key) has `PACKS_DIR/<KEY>/index.tsv`, counts matched / total per console and site. Prints a Markdown table.

- [ ] **Step 1:** Fixture `names.txt` (≈10 names incl. regions, a Beta, a sequel); `tests/run.sh` runs `artpack index` into a temp dir and checks with `grep`: header line, expected key lines, `fetch.tsv` picks the USA name, Beta absent. Run — Expected: FAIL (no tool).
- [ ] **Step 2:** Implement `artpack.cpp` + `build.sh` (g++ -std=gnu++17, links `src/art/ArtMatch.cpp`, `src/catalog/Catalog.cpp` deps as the crawler's build.sh does for `ConsoleKeyFor`; if Catalog.cpp drags in too much, `report` takes the folder key from CONSOLEMAP's site-label column instead — decide by what links cleanly and ledger it).
- [ ] **Step 3:** Run — Expected: PASS. Run `report` on the fixture catalog — Expected: a table with one console row and the fixture's matched count.
- [ ] **Step 4: Commit** `git commit -m "Art: artpack tool builds pack indexes"`

### Task 3: Packs on the device

**Files:**
- Create: `src/art/ArtPacks.h`, `src/art/ArtPacks.cpp`
- Modify: `tests/ArtTests.cpp`, `tests/run.sh`

**Interfaces:**
- Consumes: `Art::Index`, `Archive::Extract` (src/utils/Archive), `Downloads::RemoveTree`, `Platform::AppPath`.
- Produces (namespace `Art`):
  - `struct PackInfo { std::string key, name, url, sha256, version; int covers = 0; long long bytes = 0; };`
  - `struct Manifest { bool ok = false; int keyVersion = 0; std::vector<PackInfo> packs; std::string error; };`
  - `Manifest ParseManifest(const std::string& json);`
  - `std::string PackKeyFor(const std::string& folderKey);` — alias table: FC→NES, SFC→SNES, PSX→PS, NGC→GAMECUBE, MD stays MD (pack keys are the canonical folder keys used in the workflow's console table); unknown → itself.
  - `class Store { public: explicit Store(std::string root); void Reload(); std::string CoverPath(const std::string& folderKey, const std::string& title) const; std::map<std::string, std::string> Installed() const; /* key -> version */ Downloads::InstallResult Install(const std::string& zipPath, const std::string& key, const std::string& version); bool Remove(const std::string& key); };` — `Install` returns ok, text "<KEY> covers installed", no files.
  - `Store& Packs();` — app-wide store rooted at `Platform::AppPath("art")`.
  - `bool FolderHasGames(const std::string& dir);` — true if `dir` exists and has a non-hidden regular file (one level, plus one level of subfolders); never creates anything.
  - Thread safety: `Store` guards its indexes with a mutex; `CoverPath` is callable from any thread.

- [ ] **Step 1: Failing tests:** manifest parse (good, missing fields, bad JSON → ok=false with error, keyVersion read); `PackKeyFor("SFC")=="SNES"`; Install a fixture zip (built in the test with libarchive or a checked-in `tests/fixtures/art/GBA.zip` containing `index.tsv` + `covers/a.webp`) → `CoverPath("GBA","Golden Sun (EU)")` = absolute path that exists; `Installed()["GBA"]==version`; Install of a corrupt zip → ok=false and the previous pack still answers; `Remove("GBA")` → `CoverPath` "" and folder gone; a pack whose index keyVersion ≠ `kKeyVersion` is ignored by `Reload`; `FolderHasGames` false for missing / empty / only-hidden-files dirs, true with one file.
- [ ] **Step 2: Run** — Expected: compile failure.
- [ ] **Step 3: Implement.** Install: extract to `root/.staging-<key>`, verify `index.tsv` loads with the right key version, write `version`, remove old `root/<key>` (rename to `.old-<key>` first, then delete), rename staging into place, Reload. Any failure removes staging and leaves the old pack.
- [ ] **Step 4: Run** — Expected: PASS (art + download + scraper suites).
- [ ] **Step 5: Commit** `git commit -m "Art: install, remove and look up cover packs"`

### Task 4: Packs through the download queue

**Files:**
- Modify: `src/downloads/RealHooks.cpp`, `src/downloads/DownloadQueue.cpp` (free-space factor), `src/downloads/GameParts.{h,cpp}` (entry builder)
- Modify: `tests/DownloadTests.cpp`

**Interfaces:**
- Consumes: `Art::PackInfo`, `Art::Packs().Install`.
- Produces:
  - Convention: a pack entry has `consoleId = "art/<KEY>"`, `site = "Plunder"`, `gameUrl = "plunder-art:<KEY>"`, `title = "<Name> covers"`, `consoleName = "Artwork"`, one part `{pack url, "<KEY>.zip"}`.
  - `Downloads::Entry Downloads::EntryForPack(const Art::PackInfo&);`
  - `bool Downloads::IsArtEntry(const std::string& consoleId);`
  - `std::string Downloads::PackVersionFromUrl(const std::string& url);` — pack URLs contain the release tag (`…/download/packs-2026-12-13/GBA.zip` → `"2026-12-13"`).
  - RealHooks: `romDir("art/…")` → `Platform::AppPath("art")` (created); `install` for art → `Art::Packs().Install(file, key, PackVersionFromUrl(part url))`; `refreshLinks` for art → false (links don't expire); the `installed` hook isn't called for art (no ROM change).
  - Queue free space: art entries need size ×2 (zip + extracted).
- [ ] **Step 1: Failing tests:** `EntryForPack` fields; `IsArtEntry`; `PackVersionFromUrl`; queue with fake hooks: an art entry with free space 1.5× size → fails with the "Not enough space" status, with 2.5× → proceeds; an art entry finishing does not create an `InstalledGame` record (no Remove game for packs).
- [ ] **Step 2: Run** — Expected: compile failure.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** — Expected: PASS.
- [ ] **Step 5: Commit** `git commit -m "Downloads: cover packs download through the queue"`

### Task 5: Covers in lists, search, game page and downloads

**Files:**
- Modify: `src/app/screenListing/ListScreen.cpp`, `src/app/screenListing/include/ListScreen.h`
- Modify: `src/app/menuApp/MenuApplication.cpp` (game lists set their console; global search; startup `Art::Packs().Reload()`)
- Modify: `src/app/downloadsScreen/DownloadsScreen.cpp` (local cover paths)
- Modify: `src/utils/UiUtils.*` or the card drawing in ListScreen (portrait fit over blurred backdrop)

**Interfaces:**
- Consumes: `Art::Packs().CoverPath`, `Catalog::ConsoleKeyFor`.
- Produces:
  - `void ListScreen::setArtConsole(const std::string& folderKey);` — for single-console game lists.
  - `void ListScreen::applyArt(std::vector<ListItem>& items, size_t from) const;` — for each item from `from`: key = `item.console.empty() ? artConsole_ : Catalog::ConsoleKeyFor(item.console)`; if `CoverPath` hits, `item.imagePath` = that path. Called in the constructor, `applyNewResult(replace)`, `appendItems`, and the shoulder-page path. Console lists (no art console, no item console) are untouched.
  - DownloadsScreen `coverFor`: a `coverUrl` that is a local existing file is used directly.
  - Cards keep today's crop-to-fill drawing (the blurred-backdrop idea is replaced by Task 5b's shape setting).
  - Game page: unchanged — it receives the list's texture and `listCoverUrl_` (the local path), so downloads of that game get the pack cover too.
- [ ] **Step 1: Failing test** (logic only, in ArtTests): a pure helper `Art::ApplyCovers(std::vector<ListItem>&, size_t from, const std::string& defaultKey, const std::function<std::string(const std::string&)>& keyFor, const Store&)` — ListScreen::applyArt calls it. Cases: item with pack hit gets the local path; miss keeps site URL; item.console overrides default key; `from` skips earlier items.
- [ ] **Step 2: Run** — Expected: FAIL. **Step 3: Implement** helper + wiring. **Step 4: Run** — PASS.
- [ ] **Step 5: Screenshot check** (desktop harness, locally built GBA/NES test pack installed into `build/Plunder/art/`): a game list where some cards show pack box art (portrait fitted over a blurred copy) and others keep site covers; global search showing a pack cover; the game page showing the same cover; 640×480 and 1920×1080.
- [ ] **Step 6: Commit** `git commit -m "Covers: installed packs replace site covers in lists, search and downloads"`

### Task 5b: Cover shape setting (the user's decision, added during Task 5)

**Files:**
- Create: `src/art/CoverShape.h`, `src/art/CoverShape.cpp`
- Modify: `src/app/screenListing/ListScreen.cpp` (image-mode layout uses it), `src/app/settingsScreen/SettingsScreen.cpp` + header ("Cover Shape" card), `tests/ArtTests.cpp`, `tests/run.sh`
- Create: `src/images/settingsmenu/covershape.png`

**Interfaces:**
- `enum class Art::CoverShape { Wide = 0, Square = 1, Portrait = 2 };`
- `Art::CoverShape Art::LoadCoverShape(const std::string& path); bool Art::SaveCoverShape(const std::string& path, CoverShape);` (file holds "wide"/"square"/"portrait"; missing/unknown → Wide)
- `const char* Art::CoverShapeName(CoverShape);` ("Wide", "Square", "Portrait"); `CoverShape Art::NextCoverShape(CoverShape)`.
- `struct Art::GridLayout { int columns, cardW, cardH, artH; };`
  `GridLayout Art::LayoutFor(CoverShape, int contentWidth, int gapX);` — Wide = today's (min card 260, card height 254); Square: art 1:1, min card 200; Portrait: art 2:3, min card 150; cardH = art + 16 + 58 (title strip); columns 2–8.
- `Art::CoverShape& Art::CurrentCoverShape();` (app-wide, loaded at startup from `AppPath("settings/cover_shape")`).
- [ ] **Step 1: Failing tests:** load/save round trip, missing file → Wide, garbage → Wide, Next cycles, LayoutFor: Wide at 1184 px matches today (4 columns, cardH 254), Square art is square (cardW-16 == artH ±1), Portrait art ≈ 2:3, columns never < 2 at 600 px.
- [ ] **Step 2: Run** — FAIL. **Step 3: Implement**; ListScreen image mode takes columns/cardW/cardH from `LayoutFor(CurrentCoverShape(), …)`; Settings card shows the shape as its badge and cycles on press.
- [ ] **Step 4: Run** — PASS. **Step 5: Screenshots** of a list in each shape at 1280×720 and 640×480. **Step 6: Commit** `git commit -m "Settings: cover shape (wide, square, portrait)"`

### Task 6: Settings → Artwork

**Files:**
- Create: `src/app/artworkScreen/include/ArtworkScreen.h`, `src/app/artworkScreen/ArtworkScreen.cpp`
- Create: `src/images/settingsmenu/artwork.png` (286×286 outline icon matching the other settings icons)
- Modify: `src/app/settingsScreen/SettingsScreen.cpp` (an "Artwork" card before "Clear Cache"), `src/app/menuApp/MenuApplication.cpp` (open it)
- Modify: `tests/ArtTests.cpp`

**Interfaces:**
- Consumes: `Art::ParseManifest`, `Art::Packs()`, `Downloads::App()`, `Downloads::EntryForPack`, `Art::FolderHasGames`, `Platform::CustomRomDir/DefaultRomDir`, `Http`.
- Produces:
  - `enum class Art::RowState { Download, Queued, Downloading, Installed, Update, NeedsNewerApp };`
  - `Art::RowState Art::StateFor(const PackInfo&, const std::map<std::string,std::string>& installed, int manifestKeyVersion, std::optional<Downloads::State> queued);` (pure, tested)
  - `std::vector<std::string> Art::MyConsoles(const std::vector<PackInfo>&, const std::function<bool(const std::string& key)>& hasGames);` (pure, tested)
  - ArtworkScreen: header "Artwork", rows "Game Boy Advance · 2,140 covers · 33 MB" with the state button (Download / Queued / 45% / Installed ✓ + Remove / Update / Needs a newer Plunder); top action "Download all for my consoles (N)"; manifest fetched on a background thread with a spinner; offline/failed → "Couldn't load the pack list" + installed packs listed with Remove. Remove asks first (same dialog style as Remove game). After install/remove, `Art::Packs().Reload()` and covers update on next list build.
- [ ] **Step 1: Failing tests** for `StateFor` (each state incl. keyVersion mismatch → NeedsNewerApp, installed older version → Update) and `MyConsoles` (only keys whose `hasGames` is true; keeps manifest order).
- [ ] **Step 2: Run** — FAIL. **Step 3: Implement.** **Step 4: Run** — PASS.
- [ ] **Step 5: Screenshot check** with a local manifest served by `python3 -m http.server` (env override `PLUNDER_ART_MANIFEST_URL` for tests/desktop only): list, Download → progress in the Downloads screen → Installed ✓, Remove confirm, offline message; touch mode.
- [ ] **Step 6: Commit** `git commit -m "Settings: Artwork screen to download cover packs"`

### Task 7: The pack workflow (plunder-art repo)

**Files (in a local clone of `StefanAngelovski/plunder-art`, at `~/Projects/plunder-art`):**
- Create: `.github/workflows/packs.yml`, `consoles.tsv`, `build-packs.sh`, `README.md`

**Interfaces:**
- Consumes: `artpack index`, `artpack report` (built from Plunder at `PLUNDER_REF`, default `master`).
- Produces: release `packs-YYYY-MM-DD` (latest) with `<KEY>.zip` per console + `manifest.json` (`format` 1, `keyVersion` 1, packs with key, name, covers, bytes, sha256, version, url); deletes releases older than the last two.
- `consoles.tsv`: `pack key \t display name \t libretro repo` for every console Plunder has a folder key for and libretro has box art for (at least GB, GBC, GBA, NES, SNES, N64, NDS, MD, MS, GG, SEGACD, SEGA32X, SATURN, DC, PS, PSP, PCE, NGP, WS, WSC, LYNX, ATARI2600, ATARI5200, ATARI7800, VB, SG1000, COLECO, INTELLIVISION, VECTREX, POKEMINI, GAMECUBE, 3DO).
- `build-packs.sh [--only KEY] [--limit N]`: per console → GitHub tree API for `Named_Boxarts/` → names → `artpack index` → reuse covers from the previous release's zip when present → fetch the rest from `raw.githubusercontent.com` (8 parallel) → `convert -resize 320x320\> … ` + `cwebp -q 80` → zip; keep the previous pack if the listing fails or the pack shrinks > 20%; write manifest; `artpack report` into `$GITHUB_STEP_SUMMARY`.
- [ ] **Step 1:** Run `build-packs.sh --only GBA --limit 50` locally (docker with imagemagick + webp) — Expected: `out/GBA.zip` with `index.tsv` (full GBA key list) and 50 covers, `out/manifest.json`. (`--limit` caps fetched covers for local testing only; the index still lists every key, and covers missing from the zip simply don't show.)
- [ ] **Step 2:** Install that pack in the desktop build through Settings → Artwork using the local manifest; confirm covers appear (re-use Task 5/6 screenshots).
- [ ] **Step 3:** Commit in the plunder-art clone. **Do not push** — the first push and run need the user's OK and Plunder's `master` must contain this work first.

### Task 8: Release notes

**Files:** Modify `CHANGELOG.md` (Unreleased: "Cover art packs: Settings → Artwork …").
- [ ] **Step 1:** Write the entry; run the full suite and the Trimui build (`plunder-build` image) — Expected: all green, build ok.
- [ ] **Step 2: Commit** `git commit -m "Cover art packs: release notes"`
