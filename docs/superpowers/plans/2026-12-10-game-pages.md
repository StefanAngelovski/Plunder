# Game pages: best source, screenshots, trailers. Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a game's page picks the best site to download from, lets you pick another,
and shows screenshots and (Android) a trailer. Search shows one entry per game.

**Architecture:** matching runs on device over the existing catalog (Art::Key, same
console key, retail only). Ranking is a pure function fed by per-site download stats
the queue records. Media indexes are built weekly by plunder-art from libretro tree
listings and LaunchBox trailer links, and fetched per console on demand.

**Tech Stack:** C++17, SDL2, json-c, libcurl; Java (Android WebView); bash and Python
in plunder-art.

**Spec:** docs/superpowers/specs/2026-12-10-game-pages-design.md

## Global Constraints

- Only retail titles (`Art::IsRetail`) with equal `Art::Key` on equal console key merge.
- No push to Plunder without the user's approval. plunder-art data pushes are covered
  by "push the art".
- No co-author attribution lines in commits.
- Trailers only on Android. Other platforms never show the tile.
- The page never blocks on the network.

## Review Focus

1. Two different games with one key (sequel numbers, "Mega Man X" vs "Mega Man 10")
   must not merge. Key rules already map them apart; check SourcesFor with real data.
2. Switching source must keep the download folder (console) and not lose a running download.
3. A best source that fails (no link, needs a check on Trimui) falls back, never strands the page.
4. Media downloads offline / 404: page still works, no spinner forever.
5. Android trailer overlay: Close and Back always dismiss it, and audio stops.

---

### Task 1: Sources from the catalog
**Files:** `src/catalog/Catalog.cpp`, `src/catalog/include/Catalog.h`, `src/sources/Sources.{h,cpp}`, `tests/SourcesTests.cpp`, `tests/run.sh`
- `std::string Sources::RegionOf(const std::string& title)` → "USA"/"World"/"Europe"/"Japan"/"" (tags: USA, US, U, World, Europe, EU, E, UK, Japan, JP, J; first match wins; "(USA, Europe)" → USA).
- `std::vector<Catalog::Source> Catalog::SourcesFor(const std::string& site, const std::string& gameUrl, const std::string& title)`: the tapped one first, then every catalog listing with the same console key and `Art::Key`, if both titles are retail. Lazy index `consoleKey + '\t' + key → entries`, built once per catalog.
- Tests: RegionOf cases, and a merge-key helper `Sources::MergeKey(consoleKey, title)` ("" for non-retail).

### Task 2: Site stats and ranking
**Files:** `src/downloads/SiteStats.{h,cpp}`, `src/sources/Sources.{h,cpp}`, `src/downloads/DownloadQueue.cpp`, tests
- `SiteStats{Load(path), Save(path), Record(site, bytes, seconds, ok), Speed(site) → double (default 1 MB/s), Failures(site)}`, EWMA α=0.3.
- `std::vector<Ranked> Sources::Rank(const std::vector<Catalog::Source>&, const SiteStats&, const std::string& preferredRegion, bool canVerify)`, ordered by (regionRank, needsCheckPenalty, −speed, failures, original order). "Vimm's Lair" may need a check: penalised when !canVerify. `Ranked{source, region, speed, reason}`, where reason is "fastest for you" / "your region" / "only source".
- The queue records stats on Done (bytes / active download seconds) and Failed.

### Task 3: Media index format and build tool
**Files:** `tools/art/artpack.cpp` (mode `media`), `src/art/ArtMatch.{h,cpp}` (`Index::Get`), plunder-art `tools/lb-trailers.py`, `consoles.tsv` (LaunchBox platform column), `build-packs.sh`
- `artpack media TREE_PATHS.txt TRAILERS.tsv REPO OUT.tsv`: TREE_PATHS lists `Named_Snaps/<n>.png`, `Named_Titles/<n>.png`. Per key it picks the retail name ranked by region that has a snap or title. Trailer by key of the LaunchBox name or alternate names. Writes the header, `#repo`, then the rows.
- `lb-trailers.py Metadata.xml PLATFORM` → `name\tvideo\talt1|alt2`.
- Tests: fixture tree + trailers → expected rows (in tests/run.sh, like the artpack checks).

### Task 4: Publish media indexes
- Run locally for all 40 consoles; upload `media-<KEY>.tsv.gz` to the current release; workflow builds them weekly.

### Task 5: Device media store
**Files:** `src/art/MediaStore.{h,cpp}`
- `MediaStore::Find(folderKey, title) → optional<Media{titleUrl, snapUrl, trailer}>`. If the index isn't cached (or is older than 7 days) it starts a background download and returns nullopt with `pending=true`. Tests for parsing and lookup (no network).

### Task 6: Game page: best source and picker
**Files:** `GameDetailsScreen`, `MenuApplication` (hand sources to the page)
- Background ranking and switching (spec). A "From X · reason" line under Download. A Sources button opens an overlay picker (touch and controller). Queue state is checked across all sources.

### Task 7: Game page: media strip, viewer, trailer
**Files:** `GameDetailsScreen`, `src/platform/Platform.{h,cpp}` (`CanPlayTrailers`, `PlayTrailer`), `PlunderActivity.java`
- A strip of the title screen, gameplay shot and ▶ Trailer (Android). Tap or A opens the viewer or trailer. Hints: X Screenshots, Y Trailer.

### Task 8: Search: one entry per game
**Files:** `src/catalog/Catalog.cpp`
- `buildGlobal` merges retail entries by MergeKey. A result shows "N sites". Tapping opens the first source; Task 6 then picks the best.

### Task 9: Release notes, builds, final review
- CHANGELOG, full suite, Trimui build, APK to ~/Downloads, final whole-branch review, fixes.
