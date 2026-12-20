# Download Manager Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** One app-wide download queue (pause/resume/cancel, resume after restart, retries, background on Android) with a header badge, toasts and a Downloads screen, replacing the per-game-page `DownloadManager`.

**Architecture:** A `Downloads::Queue` (new `src/downloads/`) owns entries and worker threads; the network transfer, link refresh, ROM-folder lookup, free-space check and install step are injected hooks, so the queue is unit-tested without network. Install (move/extract into the ROM folder) and per-site request headers move out of `DownloadManager` into their own files. The UI reads queue snapshots; Android keeps the process alive with a foreground service while downloads run.

**Tech Stack:** C++17, SDL2, libcurl (`src/net/Http`), libarchive (`src/utils/Archive`), json-c, Java (Android activity/service), tests in `tests/` built by `tests/run.sh` in the `plunder-demo` Docker image.

**Spec:** `docs/superpowers/specs/2026-12-09-download-manager-design.md`

## Global Constraints

- Parallel downloads: **2**; **1** on the Trimui stock/CrossMix build (`!PLUNDER_PLATFORM_KNULLI && !PLUNDER_PLATFORM_ANDROID`). Parts (discs) of one entry run one after another.
- Partial files: `<ROM folder>/.plunder-downloads/<entry id>/<file>.part`; extraction temp: `<ROM folder>/.plunder-downloads/<entry id>/extract`. Never write into the ROM folder itself until a file is complete.
- Retries on network errors, HTTP 5xx and 429: up to **5**, waits **5 s, 15 s, 30 s, 60 s, 120 s**, resuming each time. HTTP 4xx (not 429): refresh links once via the site's `fetchGameDetails`, then failed with the reason.
- Free space: when the size is known, need `size` (non-archive) or `size × 2` (archive that will be extracted); else failed "Not enough space (needs X)".
- Queue file: `downloads/queue.json` in the app folder (`Platform::AppPath`). On load, unfinished entries become **Paused**; finished/failed/canceled are dropped.
- Adding a game already queued/downloading/paused (same game page URL) does nothing; the UI says "Already in your downloads".
- Keep today's behaviour: `ConsoleZipPolicy` extraction rules, "Vimm's Lair.txt" skipped, Vimm referer/cookie, Internet Archive login cookie, Content-Disposition file names (`GameDetails::downloadFileName`).
- No co-author attribution lines in commits. Do not push.

## Review Focus

1. **App closed mid-download, reopened** → the entry is Paused with its progress; Resume continues from the `.part` size, not 0. (Task 3 test `persisted_downloads_come_back_paused`, Task 1 test `resume_appends_to_partial_file`.)
2. **Server ignores Range (answers 200)** → the file restarts from 0 and ends complete, never appended twice. (Task 1 test `resume_restarts_when_server_sends_whole_file`.)
3. **Two downloads for the same console finish at once, both archives** → each extracts in its own folder; files never mix. (Task 2 test `two_installs_use_separate_temp_folders`.)
4. **A Vimm link expires while paused** → one refresh via the game page; if that needs the human check, state NeedsCheck, not Failed. (Task 3 test `expired_link_refreshes_once_then_needs_check`.)
5. **Cancel during a disc 2 of 3** → all `.part` files and the entry's `.plunder-downloads/<id>` folder are deleted; discs already installed stay. (Task 3 test `cancel_removes_partial_files`.)

---

### Task 1: Resumable downloads in `Http`

**Files:**
- Modify: `src/net/Http.h`, `src/net/Http.cpp` (`Download`, ~line 120)
- Create: `tests/DownloadTests.cpp`
- Modify: `tests/run.sh` (build and run a second binary `download_tests`, linking `-larchive`)

**Interfaces:**
- Produces:
  - `struct Request` gains `bool resume = false;` — when true and `path` exists, request `Range: bytes=<size>-` and append on HTTP 206; on 200 truncate and write from 0.
  - `Result Download(const Request&, const std::string& path, const std::function<bool(long long received, long long total)>& progress = nullptr, std::string* error = nullptr, long* httpStatus = nullptr);` — `received`/`total` count the whole file including the resumed part. With `resume`, a failed/canceled download **keeps** the partial file (without `resume`, today's delete-on-failure stays).
  - `bool AppendsOnResume(long httpStatus);` — true only for 206.

- [ ] **Step 1: Write the failing tests** in `tests/DownloadTests.cpp` (same `check`/`checkEq` helpers as `ScraperTests.cpp`, copied):
  - `resume_appends_to_partial_file`: write 1,000,000 bytes of a pattern to `src.bin`, first 400,000 to `out.part`; `Download({url:"file://"+abs(src.bin), resume:true}, out.part)` → `Ok`, file equals `src.bin`; the first progress call has `received >= 400000`.
  - `resume_restarts_when_server_sends_whole_file`: `checkEq(AppendsOnResume(200), false)`, `checkEq(AppendsOnResume(206), true)`.
  - `failed_resume_keeps_partial_file`: `file://` URL to a missing file with `resume:true` and an existing 10-byte `out.part` → `Failed`, `out.part` still 10 bytes.
- [ ] **Step 2: Run** `docker run --rm -v $REPO:/app -w /app plunder-demo tests/run.sh` — expected: compile error (no `resume` member).
- [ ] **Step 3: Implement** in `Http.cpp`: open with `"ab"` when resuming and the file exists, `CURLOPT_RESUME_FROM_LARGE` = existing size; after the transfer read `CURLINFO_RESPONSE_CODE`; if resuming and the code is 200, truncate and download again from 0 (one extra attempt). Report `httpStatus`. Keep the 3-attempt transient retry loop, resuming between attempts when `resume` is set.
- [ ] **Step 4: Run tests** — expected: `download_tests` all `ok`, `scraper_tests` still `376 checks, 0 failed`.
- [ ] **Step 5: Commit** `git commit -m "Http: resumable downloads"`

### Task 2: Site request headers and the install step, out of DownloadManager

**Files:**
- Create: `src/downloads/SiteRequests.h/.cpp`, `src/downloads/Installer.h/.cpp`
- Create: `tests/fixtures/downloads/game.zip` (contains `Game (USA).gba`, 1 KB, and `Vimm's Lair.txt`)
- Modify: `tests/DownloadTests.cpp`, `tests/run.sh` (add `src/downloads/*.cpp`, `src/utils/Archive.cpp`)

**Interfaces:**
- Produces:
  - `void Downloads::PrepareRequest(Http::Request& request);` — today's `prepareRequest` from `DownloadManager.cpp` (UA, Vimm referer/cookie, Archive cookie), unchanged.
  - `struct InstallResult { bool ok; std::string text; std::string finalPath; };`
  - `InstallResult Downloads::Install(const std::string& file, const std::string& romDir, const std::string& consoleId, const std::string& tempDir);` — today's move/extract logic from `DownloadManager::downloadOne` (lines ~161–251) with `tempDir` instead of `romDir + "/.__extract_tmp"`; texts unchanged ("Saved to …", "Extracted to …", "(zip kept)", failures). Uses `shouldUnzipForFolder(consoleId)`.
  - `bool Downloads::IsArchiveName(const std::string& fileName);` (.zip/.rar/.7z, case-insensitive)

- [ ] **Step 1: Failing tests:**
  - `install_moves_plain_file`: `Install(tmp/"a.gba", romDir, "GBA", tmp/"x")` → `ok`, `romDir/a.gba` exists, source gone, `text` starts with "Saved to".
  - `install_extracts_and_skips_site_extra`: copy `game.zip`; console id whose policy unzips (pick one from `ConsoleZipPolicy.h` that returns true) → `romDir/Game (USA).gba` exists, no `Vimm's Lair.txt`, no zip, `tempDir` removed.
  - `two_installs_use_separate_temp_folders`: two copies of `game.zip` renamed `a.zip`/`b.zip` installed with temp dirs `t1`, `t2` from two threads → both report `ok`; `t1`, `t2` gone; one `Game (USA).gba` in `romDir`.
  - `is_archive_name`: `.ZIP`, `.7z`, `.rar` true; `.gba`, `.iso` false.
- [ ] **Step 2: Run** — expected: compile error (missing `Downloads::Install`).
- [ ] **Step 3: Implement** by moving the code (not rewriting it); `DownloadManager.cpp` calls the new functions so the app still works unchanged.
- [ ] **Step 4: Run tests** — expected: all pass.
- [ ] **Step 5: Commit** `git commit -m "Downloads: site headers and install step in their own files"`

### Task 3: `Downloads::Queue`

**Files:**
- Create: `src/downloads/DownloadQueue.h/.cpp`
- Modify: `tests/DownloadTests.cpp`

**Interfaces:**
- Consumes: Task 1 `Http::Download`/`Result`, Task 2 `Install`, `IsArchiveName`, `PrepareRequest`.
- Produces (namespace `Downloads`):
  ```cpp
  enum class State { Queued, Downloading, Paused, Finishing, Done, Failed, Canceled, NeedsCheck };
  struct Part { std::string url, fileName; };
  struct Entry {
      int id = 0;
      std::string title, site, gameUrl, coverUrl, consoleId, consoleName;   // consoleId = GameDetails::mappedFolder
      std::vector<Part> parts;
      State state = State::Queued;
      int currentPart = 0;
      long long bytesDone = 0, bytesTotal = 0;   // whole entry (all parts); total 0 = unknown
      double bytesPerSecond = 0;
      std::string status;                         // "Disc 2 of 3 · 61%", "Retrying in 15 s", "Saved to …"
      int retries = 0;
  };
  struct Hooks {
      std::function<Http::Result(const Part&, const std::string& partPath,
                                 const std::function<bool(long long, long long)>& progress,
                                 long* httpStatus, std::string* error)> transfer;
      std::function<bool(Entry& entry, bool& needsCheck)> refreshLinks;   // fresh parts from the game page
      std::function<std::string(const std::string& consoleId)> romDir;   // "" = no folder
      std::function<long long(const std::string& dir)> freeBytes;         // -1 = unknown
      std::function<long long(const Part&)> remoteSize;                    // -1 = unknown
      std::function<InstallResult(const std::string& file, const std::string& romDir,
                                  const std::string& consoleId, const std::string& tempDir)> install;
      std::function<void(int ms)> sleepMs;
  };
  struct Summary { int active = 0; int percent = -1; };   // active = queued+downloading+finishing; percent -1 = unknown
  class Queue {
  public:
      Queue(Hooks hooks, std::string stateFile, int slots);
      ~Queue();                                  // stops workers, keeps .part files
      enum class AddResult { Added, AlreadyThere };
      AddResult add(Entry entry);                // assigns id, state Queued, starts if a slot is free
      void pause(int id); void resume(int id); void cancel(int id); void retry(int id);
      void moveToTop(int id); void resumeAll(); void clearFinished();
      std::vector<Entry> snapshot() const;
      std::optional<Entry> forGame(const std::string& gameUrl) const;
      Summary summary() const;
      std::vector<std::string> takeFinishedTitles();   // for toasts, each title once
      void load();                               // read stateFile; unfinished -> Paused
      bool waitIdle(int timeoutMs);              // tests: true when nothing is queued/downloading/finishing
  };
  int DefaultSlots();                            // 1 on Trimui stock/CrossMix, else 2
  Hooks RealHooks();                             // Http/Install/Platform/scraper-backed hooks
  ```
- [ ] **Step 1: Failing tests** with a fake `transfer` that writes N bytes to `partPath` (appending, honouring existing size) and reports progress, `sleepMs` a no-op, `romDir` = a temp folder, `install` = Task 2 `Install`:
  - `downloads_one_game_into_rom_folder`: add 1 entry, `waitIdle(5000)` → `Done`, file in romDir, `.plunder-downloads/<id>` gone, `takeFinishedTitles() == {title}` then `{}`.
  - `adding_the_same_game_twice`: second `add` with the same `gameUrl` → `AlreadyThere`; `snapshot().size() == 1`.
  - `two_slots_run_two_at_once`: fake transfer blocks until released; add 3 → exactly 2 `Downloading`, 1 `Queued`; release → all `Done`. With `slots = 1` → 1 `Downloading`.
  - `discs_download_in_order`: 3 parts → transfer called with parts 0,1,2 in order; `status` contained "Disc 2 of 3" while part 1 ran.
  - `pause_keeps_partial_and_resume_continues`: pause mid-part → `Paused`, `.part` size > 0; resume → transfer sees the existing size; `Done`.
  - `cancel_removes_partial_files`: 3 parts, cancel during part 1 → `Canceled`, `.plunder-downloads/<id>` gone, part 0's installed file still in romDir.
  - `network_errors_retry_with_backoff`: transfer fails twice (`Failed`, status 0) then succeeds → `Done`, `sleepMs` called with 5000 then 15000. Six failures → `Failed`, sleeps 5000,15000,30000,60000,120000.
  - `expired_link_refreshes_once_then_needs_check`: transfer returns status 403; `refreshLinks` returns new parts → transfer retried with the new URL → `Done`. A second test where `refreshLinks` sets `needsCheck=true` → `NeedsCheck`. A 403 after a successful refresh → `Failed` with "HTTP 403" in status.
  - `not_enough_space_fails_before_downloading`: `remoteSize` 4 GB, archive name, `freeBytes` 6 GB → `Failed`, status "Not enough space (needs 8 GB)" (format via the same human-size helper as the UI), transfer never called.
  - `no_rom_folder_fails_before_downloading`: `romDir` returns "" → `Failed`, transfer never called.
  - `move_to_top_reorders_queued`: slots 1, add A (blocking), B, C; `moveToTop(C)` → after A, C starts before B.
  - `persisted_downloads_come_back_paused`: add 2, pause mid-download, destroy queue; new queue on the same `stateFile`, `load()` → both entries `Paused`, ids/parts/bytes kept; `resumeAll()` → `Done`. Done/Failed/Canceled entries are not restored.
- [ ] **Step 2: Run** — expected: compile error.
- [ ] **Step 3: Implement.** One scheduler mutex + condition variable; up to `slots` worker threads each taking the first `Queued` entry; progress updates the entry under the lock no more than every 200 ms; state saved to `stateFile` (json-c, write to `.tmp` then rename) on every state change and at most every 5 s while downloading. Retry/backoff and refresh rules from Global Constraints. `RealHooks()` wires `Http::Download` (with `resume = true`, `PrepareRequest`), `Http::RemoteSize`, `Platform::RomDir`, `statvfs`, `Install`, and `refreshLinks` = `Sites::Create(entry.site)->fetchGameDetails(entry.gameUrl)` → parts from `downloadUrl`/`downloadFileName` + `moreDownloads`, `needsCheck = !details.verifyUrl.empty()`.
- [ ] **Step 4: Run tests** — expected: all pass, also when run 20 times in a row (`for i in $(seq 20); do build/tests/download_tests || break; done`) to shake out thread races.
- [ ] **Step 5: Commit** `git commit -m "Downloads: app-wide queue with resume, retries and saved state"`

### Task 4: The app uses the queue (game page, badge, toasts)

**Files:**
- Modify: `src/app/menuApp/MenuApplication.cpp/.h` (own the queue: `Downloads::Queue& MenuApplication::downloads()`; create with `RealHooks()`, `Platform::AppPath("downloads/queue.json")`, `DefaultSlots()`; `load()` at start)
- Create: `src/downloads/Downloads.h` — `Downloads::Queue& Downloads::App();` global accessor set by `MenuApplication` (screens use it without plumbing)
- Modify: `src/app/gameDetailsScreen/GameDetailsScreen.cpp/.h` (replace `DownloadManager` use)
- Delete: `src/app/gameDetailsScreen/DownloadManager.cpp`, `include/DownloadManager.h` (keep `getRemoteFileSize` users working: move to `Http::RemoteSize` calls)
- Modify: `src/app/menuApp/MenuSystem.cpp/.h` (global overlay + Select button), `src/app/ControllerButtons.h` (map `SDL_CONTROLLER_BUTTON_BACK` and keyboard `d` to a new `BUTTON_SELECT` if not present)

**Interfaces:**
- Consumes: Task 3 `Queue`, `Entry`, `State`, `Summary`, `takeFinishedTitles`, `forGame`.
- Produces: `MenuSystem::setOpenDownloads(std::function<void()>)` — called on Select (any screen except the Downloads screen itself) and on a tap on the badge.

- [ ] **Step 1: Game page.** Download builds an `Entry` from `GameDetails` (title, `currentSite`, game page URL, `iconUrl`, `mappedFolder`, `consoleName`, parts = main `downloadUrl` + `downloadFileName`, then `moreDownloads`) and calls `add`; `AlreadyThere` → the existing popup text "Already in your downloads". The Vimm human-check flow stays before `add`. The action button reflects `forGame(url)`: Queued → "Queued", Downloading → bar + "Downloading 45%", Paused → "Paused — Resume", Done → "Installed ✓", Failed → "Failed — Retry", NeedsCheck → "Pass check & download"; pressing it while queued/downloading opens Downloads.
- [ ] **Step 2: Overlay** in `MenuSystem::render` after the screen renders: if `summary().active > 0`, a pill at the top-right corner above the header pill (y ≈ 6, height 28): "⬇ 2 · 45%" (percent omitted when −1); registered with `Touch::AddItem` to open Downloads. Toasts: each title from `takeFinishedTitles()` shows "Saved: <title>" for 3 s, bottom-centre above the footer, one at a time.
- [ ] **Step 3: Verify on the desktop build** (`make … CXX=g++` as in the scratch harness) with screenshots via `shape.sh`: queue a Romspedia GBA game, go back to the list while it downloads → badge visible on the list; toast appears when done; reopening the game shows "Installed ✓".
- [ ] **Step 4: Run tests** (both binaries pass) and cross-compile Trimui + Knulli (`plunder-build` image: `make -j8` and `make -j8 PLATFORM=knulli`).
- [ ] **Step 5: Commit** `git commit -m "Downloads: game page, header badge and toasts use the app-wide queue"`

### Task 5: Downloads screen

**Files:**
- Create: `src/app/downloadsScreen/DownloadsScreen.h/.cpp`
- Modify: `src/app/menuApp/MenuApplication.cpp` (carousel item "Downloads" before "Settings", Settings row "Downloads", `MenuSystem::setOpenDownloads` pushes this screen)
- Create: `src/images/mainmenu/downloads.png` (same size/style as the other main-menu icons)

**Interfaces:**
- Consumes: Task 3 `snapshot`, `pause`, `resume`, `cancel`, `retry`, `moveToTop`, `resumeAll`, `clearFinished`.

- [ ] **Step 1: Implement** the layout from the spec sketch: header "Downloads" with pill "N active"; one row per entry (cover via the existing image cache, title, "console · site", progress bar, "61% · 2.1 MB/s · 4 min" with speed smoothed over ~3 s, status text); row actions by state — Downloading: Pause, Cancel; Paused: Resume, Cancel; Queued: Top, Remove; Failed: Retry, Remove; NeedsCheck: "Pass check" (opens the game page); Done: shows "Saved to …". Footer hints: A (action), X ("Resume all" when any Paused, else "Clear finished"), B Back. D-pad: up/down rows, left/right actions. Touch: rows and buttons via `Touch::AddItem`. Empty state: "Nothing downloading. Games you download show up here."
- [ ] **Step 2: Verify** with screenshots at 1280×720 and 1920×1080 (`shape.sh`): two downloads + one queued + one finished; paused after restart shows "Resume all".
- [ ] **Step 3: Commit** `git commit -m "Downloads screen"`

### Task 6: Android: keep downloading in the background

**Files:**
- Create: `android/app/src/main/java/io/github/stefanangelovski/plunder/DownloadService.java`
- Modify: `android/app/src/main/AndroidManifest.xml` (service with `foregroundServiceType="dataSync"`, permissions `FOREGROUND_SERVICE`, `FOREGROUND_SERVICE_DATA_SYNC`, `POST_NOTIFICATIONS`)
- Modify: `PlunderActivity.java` (static `downloadsChanged(int active, int percent, String text)`; request `POST_NOTIFICATIONS` on first call on API 33+; handle the notification intent extra `openDownloads`)
- Modify: `src/platform/Platform.h/.cpp` (`void DownloadsChanged(int active, int percent, const std::string& text);` — Android: JNI to `downloadsChanged`, others no-op; `bool TakeOpenDownloadsRequest();` from a JNI `nativeOpenDownloads`)
- Modify: `src/app/menuApp/MenuApplication.cpp` (call `Platform::DownloadsChanged` at most every 2 s when the summary changes, and once with `active = 0` when the queue empties; poll `TakeOpenDownloadsRequest()` each frame)

- [ ] **Step 1: Implement.** The service starts in the foreground when `active > 0`, updates one notification ("Plunder — downloading 2 games · 45%", determinate progress when percent ≥ 0), and on `active == 0` posts "Downloads finished" (auto-cancel) and stops itself. The notification's tap intent opens `PlunderActivity` with `openDownloads = true`.
- [ ] **Step 2: Verify** build: signed APK via `plunder-android` image (`android/build.sh` with the signing key mounted read-only); `apksigner verify` shows the release certificate. Install on a device when one is available: start a large Archive download, switch apps for 2 minutes → notification progresses and the file completes.
- [ ] **Step 3: Commit** `git commit -m "Android: downloads continue in the background with a notification"`

### Task 7: Live checks and release notes

**Files:**
- Modify: `CHANGELOG.md` (`## Unreleased` bullets for the download manager)

- [ ] **Step 1: Live resume checks** with a scratch program linking the real hooks: Hexrom, Romspedia, ConsoleRoms, Archive — download 30%, pause, resume → complete file with the right size. Record which servers restart instead of resume (expected: works, just from 0). Vimm only if a session is available.
- [ ] **Step 2: Full run:** tests (both binaries), Trimui + Knulli cross-compile, signed APK; desktop screenshots of game page states, badge, toast, Downloads screen.
- [ ] **Step 3: CHANGELOG** "Unreleased": queue and keep browsing; pause/resume (also after closing Plunder); automatic retries; Downloads screen and header badge; Android background downloads with a notification.
- [ ] **Step 4: Commit** `git commit -m "Download manager: release notes"` — no push, no release without the user's approval.
