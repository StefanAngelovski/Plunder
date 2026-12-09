# Part 3: one game, best source, screenshots and trailers

Part 3 of Plunder's modernization (1: download manager, 2: cover art packs). The
direction was agreed in the first conversation ("one entry per game … screenshots,
trailers … like Steam / GameHub", trailers in-app on Android, "a wrong merge is
worse than no merge"). On 2026-12-10 the user asked for it to be finished overnight:
"when pressing a game it shows the game and then it selects the best recommended
romsite based on download speed and stuff like that", plus "screenshots and
trailers functionality per game". This document records the calls made without a
further review round. The user reviews the result in the morning.

## Goals

1. **One game, many sources.** A game's page knows every site that has the same game
   (same console, same title key) and picks the best one to download from.
2. **Best source, automatically:** region first, then sources that download directly
   (no human check on this device), then the fastest site *for this user* (learned
   from their own finished downloads), then the fewest failures. Shown on the page
   ("From Romspedia · fastest for you"), with a Sources picker to choose another.
3. **Screenshots and trailers per game.** The game page shows the title screen and an
   in-game screenshot, plus a ▶ Trailer tile on Android that plays inside the app.
   Tapping a screenshot opens it full screen.
4. **Search shows one entry per game** (retail titles merged across sites), with
   its number of sites.

## Non-goals (this round)

- A store front page with featured rows (later).
- Merging by checksum or LaunchBox alternate names on device. Only exact title keys
  merge, as the matching tests showed.
- Trailers on the Trimui / Knulli (no video playback there; screenshots only).
- Descriptions, ratings and so on from LaunchBox. The page keeps the site's own text.

## Anti-goals

- A wrong merge: a hack, beta or different game behind one Download button. Only
  retail titles (`Art::IsRetail`) with the same `Art::Key` on the same console key
  merge. Everything else stays its own entry.
- A page that waits on the network: the tapped site's page shows at once, and the
  best source is worked out in the background.

## How it works

### Sources (device)
- `Catalog::SourcesFor(site, gameUrl, title)`: other listings in the catalog with
  the same console key and `Art::Key`, retail only. Each one has a region parsed
  from its tags (USA, World, Europe, Japan, …).
- `Sources::Rank`: a pure function over (sources, site stats, preferred region,
  canVerify). The preferred region is the tapped listing's region when it names one,
  otherwise USA > World > Europe > Japan > other.
- `Downloads::SiteStats` (`AppPath("site_stats.json")`): per site, an EWMA of
  download speed and success/failure counts, updated by the queue when an entry
  finishes or fails. Sites with no history get equal default speeds.
- The page opens with the tapped site's details. A background job ranks the sources.
  If the best one isn't the tapped one, it fetches the best one's details. If those
  have a usable download (a URL, or a human check on Android), the page switches its
  Download over to it. Otherwise it tries the next, up to 3. The cover, title and
  About text stay from the tapped page.
- "Installed" / queued state counts any of the game's sources.

### Media (built weekly in plunder-art, fetched on demand)
- `media-<KEY>.tsv` per console, a release asset next to the packs. Its header is
  `#plunder-art\tkeyVersion\t1`, then `#repo\t<libretro repo>`, then
  `key\tlibretro name\tflags\ttrailer`. Flags: `t` title screen, `s` gameplay
  snap. The trailer is a YouTube ID or a video URL from LaunchBox's `VideoURL`.
- The libretro listings come from the same tree listing the pack build already
  fetches (Named_Snaps, Named_Titles). Trailers come from LaunchBox Metadata.xml,
  matched by `Art::Key` of the LaunchBox name and its alternate names, on the
  console's LaunchBox platform (a new column in consoles.tsv).
- Device: `Art::MediaStore` downloads `media-<KEY>.tsv` on first use, then weekly,
  to `AppPath("media/")`. It finds the record with `Art::Index` rules (full key,
  then the part before the subtitle). Images come from raw.githubusercontent.com on
  demand, and textures are made on the render thread.

### Trailers (Android)
- `PlunderActivity.playTrailer(url)`: an overlay with a Close bar and a WebView.
  YouTube plays through the embed player in an HTML page loaded with a real base
  URL, which YouTube needs for the Referer. Direct video files play in an HTML
  `<video>`. Fullscreen goes through `WebChromeClient.onShowCustomView`.

### Data terms (ruling)
LaunchBox data is used **only for trailer links** (YouTube IDs or video URLs:
pointers, not content). No LaunchBox text or images are republished. If that turns
out to be unwelcome, dropping the column costs only the trailer tiles.
libretro-thumbnails is fine to use (as for the packs).
