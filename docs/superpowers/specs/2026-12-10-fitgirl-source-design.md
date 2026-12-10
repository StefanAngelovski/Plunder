# FitGirl Repacks as a source (Android)

## Why

The user plays PC games on a Retroid Pocket 5 through Winlator / GameHub.
FitGirl Repacks (fitgirl-repacks.site) is where those games come from. Today
that means a browser, a file host full of ads, 2-15 archive parts by hand and
unpacking them with another app. Plunder should do all of it: find the game,
show it with the usual game page (Steam art, trailer, stats), and on Download
fetch every part, unpack them into one ready folder and delete the archives.
What's left for the user is running `setup.exe` in Winlator / GameHub.

## Goals

- FitGirl is a site in Plunder on Android: search it, browse it, open a game.
- Its games are Windows games: they get Steam art, trailers and the download
  stage like other PC games, and join other sites' copies of the same game
  (one card, FitGirl under Sources).
- Download fetches every required part from FuckingFast through Plunder's own
  queue (progress, pause/resume, retry, the trailer download stage).
- When all parts are in: unpack the archive set into one folder for the game in
  the Windows ROM folder, then delete the archives. The folder holds
  `setup.exe` and the repack's `.bin` files.

## Non-goals

- Torrents / magnet links.
- DataNodes and FileKeeper (untested; FuckingFast only).
- The optional parts (`fg-optional-*`: soundtracks, "useless files", bonus
  content). Not downloaded; the page says how much they would have added.
- Running the installer (needs Windows).
- Trimui and Knulli (no browser that can pass the host's check). FitGirl is
  not listed there at all.

## Anti-goals (a failure even if it "works")

- Plunder solving or faking Cloudflare's check, or a Turnstile token. The
  user's own in-app browser passes it; Plunder only reuses that session.
- The host's cookie written to disk or logs (memory only, like Vimm's session).
- Ad pop-ups reaching the user.
- Unpacking `.partN.rar` volumes one by one (each is a slice of one archive:
  that corrupts the game), or reporting success on a half-unpacked game.
- Deleting the archives before the unpack succeeded.

## What the sites look like (checked 2026-12-10)

**fitgirl-repacks.site** (WordPress, no Cloudflare check; plain requests work):
- Search: `/?s=<query>`. Results are excerpts (no links/sizes); they include
  non-game posts ("Updates Digest for …", "Upcoming Repacks", "Updates List").
- Home: the newest posts in full; `/page/N/` pages back.
- A game post (`article`, `h1.entry-title a` = its URL). In `.entry-content`:
  - `h3`: `#5308 <strong>Kingdom Two Crowns: Pharaoh Edition <span>v2.4.6 + 9 DLCs/Bonuses</span></strong>`
  - cover `img` (imageban.ru), lines `Genres/Tags:`, `Companies:`,
    `Languages:`, `Original Size:`, `Repack Size:` (`1.3/1.8 GB` = without /
    with optional parts; `from 23.6 GB` also occurs).
  - `h3` "Download Mirrors (Direct Links)" then a `ul`: one `li` per host,
    named `Filehoster: FuckingFast` etc., each with a spoiler `div` listing
    every file: `<a href="https://fuckingfast.co/<id>#<file name>">`.
  - `h3` "Download Mirrors (Torrent)" (ignored).
- File names: one `Game_--_fitgirl-repacks.site_--_.rar`, or
  `….part1.rar … .partN.rar` (`part01` when ≥10), sometimes
  `…Changed_Setup_Files_Only…rar` (an update to the setup, required), and
  `fg-optional-*.bin` / `fg-optional-*.partN.rar` (optional).
- The archives are RAR 4 (`52 61 72 21 1a 07 00`).

**fuckingfast.co** (Cloudflare managed check; probe on the Retroid, branch
`probe/fuckingfast`):
- The part page `https://fuckingfast.co/<id>` gives 403 "Just a moment…"
  to plain requests. In the in-app web view the check passes on its own in
  ~8 s (title stops being "Just a moment..."); the web view then has a
  `cf_clearance` cookie.
- Plunder's curl gets the real page with that cookie **and the web view's
  exact User-Agent** (the cookie alone still gets 403).
- The page's DOWNLOAD button is `hx-post="/f/<id>/go"`. Plunder's curl POST to
  it (cookie + UA, headers `HX-Request: true`, `HX-Current-URL: <page>`,
  `Origin: https://fuckingfast.co`) answers `200`, body `OK`, header
  `Hx-Redirect: https://dl.fuckingfast.co/dl/<token>`, a new token each time.
  No Turnstile token needed.
- The `dl.fuckingfast.co` link downloads without the cookie, supports
  `Range` (206) and names the file in `Content-Disposition`.
- Cookie lifetime: unknown.

## Approaches

- **A. Resolve each part's file link right before it downloads (chosen).** The
  queue holds the FuckingFast page URLs; just before a part (or a resume of
  it) transfers, Plunder asks the host for a fresh file link with the session
  from the check. An expired session sends the entry to "needs the check".
  Fresh links for downloads that take hours; fits the queue's existing
  `refreshLinks` / `NeedsCheck` path.
- B. Resolve every link when Download is pressed. Simpler queue, but links
  resolved hours earlier may have expired by their turn. Rejected.
- C. Let the web view download (the probe's fallback). Bypasses the queue: no
  progress, pause or download stage. Rejected.

The user chose A, and that the finished download is unpacked with the
archives removed.

## Design

### FitGirl site (`src/scraper/FitGirl/`)

A `SiteScraper` (C++, like `ConsoleRomsScraper`), id `FitGirl`, name
"FitGirl Repacks".
- One built-in console, Windows. It must use the console key that makes these
  games (a) land in the Windows ROM folder (`Platform::RomDir`), (b) count as
  Steam games (`Art::UsesSteam`) and (c) merge with other sites' Windows
  uploads (`Sources::MergeKey`) — builder: check which key other sites'
  Windows games use and match it.
- `search(query)`: `/?s=` results, minus non-game posts (by title pattern and,
  if the HTML offers it, post category). Titles cleaned for display (no
  `#5308`, version and DLC suffix go to a field instead).
- `fetchGames(console, page)`: the newest repacks, `/page/N/`, same filtering.
- `fetchGameDetails(url)`: title, cover, genres, companies, languages,
  original/repack size into fields; `about` from the post's description if
  present. Required FuckingFast parts in page order: `downloadUrl` = the first,
  `moreDownloads` = the rest, file names from the `#fragment` (URL-decoded).
  Optional parts are left out; `downloadNote`-style line: "Extras not
  included (+0.5 GB)" from the two repack sizes. No FuckingFast mirror:
  unavailable, note "No direct download (torrent only)".
- Lists come live from the site (`browseFromCatalog() == false`) unless the
  builder finds the catalog crawler handles it for free; search must still
  show FitGirl results next to other sites in global search.
- Registered in `Sites.cpp` on Android only; a logo in `images/consoles/`.

### FuckingFast host (`src/scraper/FitGirl/` or `src/net/`)

- `Platform::ClearCheckInBrowser(url)` (from the probe, cleaned up): the
  in-app web view in "Cloudflare" mode. Done when the page's title is no
  longer "Just a moment…"; returns cookies + the web view's User-Agent.
  Pop-up windows are refused. Same look and B-to-close as the Vimm check.
- An in-memory session per host: cookie string + User-Agent. Never saved.
- `Resolve(pageUrl)`: POST `/f/<id>/go` with the session → `Hx-Redirect`
  URL. A 403 / challenge page / no header = session missing or expired.

### Download queue

- **Resolving.** The real `transfer` hook resolves FuckingFast page URLs
  first (each attempt, so resumes get a fresh link too), then downloads the
  file link with resume. No session or an expired one → the entry goes to
  `NeedsCheck` ("Needs FuckingFast's check").
- **Passing the check.** Pressing Download on a FitGirl game with no session
  opens the check first, then queues the game (usually no tap needed).
  `NeedsCheck` entries: the game page's button and the downloads list's Retry
  open the check, then resume. The check is never opened by itself from the
  background.
- **Unpacking once, at the end.** For an entry whose parts are one archive set
  (FitGirl), parts are kept in the work folder as they finish (not installed
  one by one). After the last part: unpack the set (all `.partN.rar` volumes
  in order, plus any other required `.rar` such as "Changed_Setup_Files_Only",
  into the same folder) into `<Windows ROM folder>/<Game title>/`, then delete
  the archives. Status "Unpacking…" with progress if available. Any failure:
  the entry fails, the archives are kept in the work folder (Retry unpacks
  again without downloading), nothing half-done is left in the ROM folder
  (unpack into a temporary folder, move into place on success).
- **Space.** Before starting: free space ≥ repack size (download) + repack
  size (unpacked; FitGirl rars are stored, unpacked ≈ archive size), with
  the queue's usual "not enough space" failure otherwise.
- The download stage (trailer) works as for any game; its line shows
  "Part 3 of 15 · 42%" and "Unpacking…".
- Remove (game page) deletes the game's folder.

### Unpacking RAR 4 volumes — first task (spike)

libarchive's support for multi-volume RAR 4 is uncertain. Before building on
it: download a small multi-part repack's volumes (e.g. The Journey Home,
2 parts, 3.5 GB, or a smaller one) and test
`archive_read_open_filenames` with the ordered volumes in the test docker
image. If libarchive can't, fall back to bundling UnRAR's extraction library
(freeware licence allows extraction-only use; check and record the licence)
for Android. Report the result to the user before continuing.

## Testing

- Parser tests on saved FitGirl HTML (homepage post, search page; trimmed
  fixtures in `tests/`): titles, filtering, sizes, required vs optional parts,
  file names, no-FuckingFast case.
- Host tests on recorded replies: `Hx-Redirect` found; challenge page and
  missing header → "needs check".
- Queue tests with fake hooks: multi-part entry unpacks once at the end;
  unpack failure keeps archives and fails; `NeedsCheck` mid-download and
  resume after the check; space check uses twice the size.
- On the Retroid: Kingdom Two Crowns (one 1.3 GB rar) and one multi-part game
  end to end, folder contains `setup.exe`, archives gone, Remove works.

## Left to the builder

Console key (see above), the filter for non-game posts, field layout on the
game page, the logo, status texts, where the host code lives, and how the
check result reaches the queue (the existing `TakeVerifyResult` channel or a
new one).

## Calls made by Claude (not discussed)

- FuckingFast only; optional parts skipped with a note.
- Browse = newest repacks pages; no A-Z list.
- Game folder named after the cleaned title.
- Download asks for the check up front; the queue never opens it by itself.
- Space check of 2× the repack size.
