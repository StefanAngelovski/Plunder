# Download manager — design

Part 1 of 3 of the "modern Plunder" work (then box art packs, then one entry
per game with a store-style home and game pages).

## Why

Downloads are tied to the game page today: one at a time, leaving the page
cancels it, an interrupted download starts again from zero, and nothing
shows what is going on elsewhere in the app. That was fine for 8 MB GBA
games; it isn't for 6 GB Windows ISOs (Android, Internet Archive), multi-disc
PS1 games (Vimm) or browsing while a batch downloads. A modern app lets you
queue things and keep browsing.

## Goals

- Queue any number of games from their game page; keep browsing while they
  download.
- Downloads keep going when you leave the game page, open other screens or
  (Android) switch to another app.
- Pause, resume and cancel each download; resume continues where it stopped
  (when the server allows it), also after Plunder is closed and reopened.
- Automatic retries on network errors.
- Always-visible progress: a small badge in the header on every screen, and a
  Downloads screen listing everything.
- Everything Plunder downloads today goes through it: multi-disc games (each
  disc is part of one queue entry), Windows ISOs, Archive pack files.
- Works the same with the D-pad and with touch.

## Non-goals

- Downloading from list screens without opening the game (later, with the
  store UI in part 3).
- Bandwidth limits, scheduling, download history beyond the current session's
  finished items.
- Verifying files against No-Intro/Redump checksums (comes with part 2/3).

## Anti-goals (failure even if it "works")

- A download silently lost: a queue entry must always end as done, failed
  (with the reason) or canceled by the user.
- A half-written or corrupt file in a ROM folder. Files are only moved there
  when complete.
- The UI stuttering on the Trimui while downloads run (progress updates must
  stay cheap).
- Downloads breaking what works now: extraction rules per console
  (ConsoleZipPolicy), Vimm's referer/cookie and human check, the Internet
  Archive login, Content-Disposition file names.

## How it works today (what changes)

- `DownloadManager` is a member of `GameDetailsScreen`; its destructor cancels
  the download. Each screen has its own; only one download at a time.
- `downloadWorker` downloads each part (main file + `moreDownloads` discs)
  into `downloads/<name>` in the app folder, then `downloadOne` moves or
  extracts it into `Platform::RomDir(mappedFolder)`.
- `Http::Download` always replaces the file (no resume).

## Design

### One app-wide queue

A single `DownloadQueue` owned by `MenuApplication` (lives as long as the app),
replacing the per-screen `DownloadManager`. The existing per-file logic
(request headers per site, download, move/extract into the ROM folder, site
extras like "Vimm's Lair.txt") moves into it unchanged.

Each entry holds: title, site id, game page URL, cover URL, console
(mappedFolder + consoleName), the list of parts (URL + file name — main file
then discs), state, bytes done/total, current part, status text, and
retry count.

States: queued → downloading → (paused) → finishing (move/extract) → done |
failed | canceled.

- **Two downloads at a time** (one on the Trimui stock/CrossMix build, whose
  SD card and Wi-Fi are slow). Parts of one entry go one after another.
- Order: first queued, first started. The user can move an entry to the top.
- Adding a game that is already queued or downloading does nothing (shows
  "Already in your downloads").

### Resume

- Files download to `downloads/<entry id>/<file>.part`; renamed when complete,
  then moved/extracted as today.
- `Http::Download` gains a resume option: if a `.part` exists, ask the server
  for the rest (HTTP Range). If the server answers with the whole file
  instead (no range support), start that file again from zero. Measured:
  archive.org, ConsoleRoms and Romspedia support ranges; Hexrom and Vimm to be
  checked while building.
- Pause = stop the transfer, keep the `.part`. Cancel = stop and delete it.

### Links that expire

Some download links come with a token from the game page (Vimm's lasts at
least 15 minutes; others may change). The queue stores the game page URL, and
when a part fails with an HTTP error after a pause or restart, it fetches the
game page again through the site's scraper (`fetchGameDetails`) for fresh
links, once, before marking the entry failed. If that needs Vimm's human
check, the entry becomes "Needs the human check" with a button that does the
same as the game page's button today.

### Retries

Network errors (timeouts, connection drops, HTTP 5xx, 429) retry up to 5
times with growing waits (5 s, 15 s, 30 s, 60 s, 120 s), resuming each time.
HTTP 4xx other than 429 → refresh links once (above), then failed with the
reason.

### Surviving restarts

The queue is saved to `downloads/queue.json` (app folder) whenever an entry is
added, changes state, or every few seconds of progress. On start, Plunder
loads it: entries that were downloading come back **paused** (nothing
downloads without the user asking after a restart; on the handheld the user
may be on battery or another network), with a "Resume all" button on the
Downloads screen. Finished/failed/canceled entries are not kept across
restarts.

### Android in the background

When Plunder goes to the background with downloads running, the Java side
starts a foreground service with a notification ("Plunder — downloading 2
games, 45%"), so Android doesn't stop the process. Progress in the
notification updates every few seconds; it shows "Downloads finished" when
done and the service stops. Tapping it opens Plunder on the Downloads screen.
Needs the notification permission on Android 13+ (asked the first time a
download starts) and the foreground-service permission in the manifest.

On the Trimui/Knulli there is no background; downloads run while Plunder is
open (as today).

### What the user sees

- **Game page:** "Download" adds to the queue and starts it (if a slot is
  free). The button then shows the state for this game: "Queued",
  "Downloading 45%" (with a bar), "Paused", "Installed ✓", "Failed — Retry".
  Pressing it while downloading opens the Downloads screen.
- **Header badge (every screen):** a small pill at the right of the header,
  e.g. "⬇ 2 · 45%" while anything downloads; hidden when the queue is empty.
  Selecting it (touch, or a button shown in the footer) opens Downloads.
- **Downloads screen** (also from the main carousel and Settings): one row per
  entry with cover, title, console, site, progress bar, speed and time left,
  status text (e.g. "Disc 2 of 3", "Retrying in 15 s", "Extracting…",
  "Saved to /mnt/SDCARD/Roms/PS"); actions per row: pause/resume, cancel,
  move to top, retry (failed), and "Clear finished" for the list.
- **When something finishes:** a short toast at the bottom ("Saved: Final
  Fantasy VII") on any screen.

```
┌──────────────────────────────────────────────────────────────────┐
│ DOWNLOADS                                         ⬇ 2 · 45%       │
│ ┌────┐ Final Fantasy VII             PS1 · Vimm's Lair            │
│ │cvr │ ████████████░░░░░░░  Disc 2 of 3 · 61%  ·  2.1 MB/s · 4 min│
│ └────┘                                        [Pause] [Cancel]    │
│ ┌────┐ Call of Duty 4                Windows · Internet Archive   │
│ │cvr │ ███░░░░░░░░░░░░░░░░  18% · 1.1 GB of 6.3 GB · 22 min       │
│ └────┘                                        [Pause] [Cancel]    │
│ ┌────┐ Pokémon Emerald               GBA · Romspedia              │
│ │cvr │ Queued                                  [Top] [Remove]     │
│ └────┘                                                            │
│ ✓ Super Mario World — saved to Roms/SFC          [Clear finished] │
└──────────────────────────────────────────────────────────────────┘
```

## Approaches considered

1. **Keep a manager per game page, just stop canceling on exit** — smallest
   change, but no queue, no single place to see progress, and screens would
   share state awkwardly. Rejected.
2. **One app-wide queue in the C++ app, plus a thin Android service only to
   keep the process alive** (chosen). One implementation for all platforms; the
   downloading itself stays in the existing C++ code (libcurl, site headers,
   extraction).
3. **Android's own DownloadManager for Android** — handles background and
   resume itself, but can't send Vimm's referer/cookie rules the same way, can't
   extract into ROM folders with our console rules, and would split the code
   per platform. Rejected.

The user left the how to me ("do what you think is best"); option 2 is my call.

## Decided with the user

- A download manager is wanted: queue, keep browsing, background on Android.
- It comes first of the three parts.

## My calls (the user can change any)

- 2 parallel downloads (1 on Trimui stock), parts of one game sequential.
- After a restart, unfinished downloads come back paused, not auto-resumed.
- Finished entries are shown until cleared or until Plunder restarts.
- Header badge + Downloads screen + toast; Downloads reachable from the
  carousel and Settings.

## Settled after a builder's read-through (my calls)

- **Where partial files live:** next to their destination, in
  `<ROM folder>/.plunder-downloads/<entry id>/`, not in the app folder. On
  Android the app folder is on another filesystem than the ROM folders, so the
  final move of a 6 GB ISO would be a 6 GB copy; on the same filesystem it is a
  rename. Entries whose console has no ROM folder fail before downloading
  (as today, but earlier).
- **Free space:** when the size is known, check the free space on the ROM
  folder's storage before starting (size × 2 for archives that get extracted);
  not enough → failed, "Not enough space (needs 6.4 GB)".
- **Extraction:** each entry extracts in its own temporary folder
  (`.plunder-downloads/<entry id>/extract`), so two downloads finishing at once
  can't mix files (today's shared `.__extract_tmp` would).
- **"Installed ✓" on the game page** means "downloaded by the queue in this
  session". Recognising games already on the SD card comes with the game
  matching in parts 2/3.
- **The Vimm human check** stays on the game page before queueing (as today);
  the queue only sees it again when refreshing an expired link.

## Left to the builder

- Exact UI layout/animation within the existing UiUtils style; how the header
  badge is reached with the D-pad (e.g. a footer hint "Select: Downloads").
- Queue file format details; how often progress is saved.
- How the Android service is wired to the native side (JNI calls like the
  existing `verifyInBrowser`).
- Speed/time-left smoothing.
- Test coverage: unit tests for queue state changes, resume (Range) handling
  and the restart/paused behaviour; checking resume support on Hexrom and Vimm.
