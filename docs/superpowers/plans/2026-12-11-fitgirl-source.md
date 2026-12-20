# FitGirl Repacks Source Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Android, FitGirl Repacks is a Plunder site: search/browse, game page, and Download fetches every FuckingFast part through Plunder's queue, unpacks the set once into `<Windows folder>/<Game>/` and deletes the archives.

**Architecture:** A `FitGirlScraper` (C++, `SiteScraper`) parses fitgirl-repacks.site. A `FuckingFast` module keeps the user's check session (cookie + web-view User-Agent, memory only) and resolves a part page to a fresh file link just before each transfer. The download queue gets "unpack together" entries: parts are kept until all are in, then one `Installer::InstallSet` unpacks them.

**Tech Stack:** C++17, libcurl, libarchive, json-c, SDL2; Java (Android WebView) for the check.

**Spec:** `docs/superpowers/specs/2026-12-10-fitgirl-source-design.md`

## Global Constraints

- Android only: FitGirl is in `Sites::Ids()` only under `PLUNDER_PLATFORM_ANDROID` (the catalog crawler and Trimui/Knulli never see it).
- Plunder never solves or fakes Cloudflare's check or a Turnstile token; only the user's web view passes it.
- The FuckingFast cookie lives in memory only: never in a file, never in a log line (log cookie *names* at most).
- FuckingFast only (no DataNodes/FileKeeper, no torrents). `fg-optional-*` parts are never downloaded.
- Archives are deleted only after the whole set unpacked; a failed unpack keeps them and leaves nothing in the ROM folder.
- Every test suite in `tests/run.sh` passes: `timeout 500 docker run --rm -v $PWD:/app -w /app plunder-demo tests/run.sh`.
- Commits without co-author attribution lines. No push without the user's approval.
- Work on a branch `fitgirl` off master. The probe branch `probe/fuckingfast` (commit 1e04fa0) holds working Java/C++ for the check and the `/go` POST: reuse its logic, not its debug code (`src/app/Probe.*`, `/sdcard/plunder-probe.txt` trigger).

## Review Focus

- A part's session expires mid-game (cookie lifetime unknown): the entry must go to NeedsCheck, keep finished parts, and continue after the check without re-downloading them. → Task 6 test `testUnpackTogetherNeedsCheckKeepsParts`.
- Unpack fails (disk full, bad volume): archives kept, ROM folder untouched, Retry unpacks again without transferring. → Task 6 test `testUnpackTogetherRetryAfterFailedUnpack`.
- App restarted mid-download: the saved entry keeps `unpackTogether`/`folderName`, and parts already finished stay finished. → Task 6 test `testUnpackTogetherSurvivesReload`.
- A game whose post has no FuckingFast mirror, or only optional parts there: page says unavailable with a reason, no crash. → Task 4 test "fitgirl: no FuckingFast mirror".
- Title with characters a folder can't have (`:`, `/`, `?`, as in "Theos: Cities Of Myth"): folder name sanitized. → Task 2 test `testInstallSetFolderName`.

---

### Task 1: Spike — can libarchive unpack RAR 4 volumes?

Throwaway check that decides Task 2's approach. Report the result to the user before Task 2.

**Files:**
- Create: `tests/fixtures/downloads/rar4-volumes/` (small RAR 4 multi-volume set, committed if libarchive reads it)

- [ ] **Step 1: Make a RAR 4 multi-volume fixture.** In a throwaway docker container (Debian, `non-free` component, package `rar`): two small files (`setup.exe` with 300 KB random bytes, `fg-01.bin` with 300 KB random bytes) → `rar a -ma4 -m0 -v200k Game_--_fitgirl-repacks.site_--_.rar setup.exe fg-01.bin`. Expect `….part1.rar` … `.part4.rar` whose first bytes are `52 61 72 21 1a 07 00`. Also one single-file RAR 4 `Changed_Setup_Files_Only.rar` holding `setup.exe` (different content). Keep the source files' SHA-256s.
- [ ] **Step 2: Try libarchive.** Small C++ program in the scratchpad, built in `plunder-demo`: `archive_read_support_format_rar` + `archive_read_open_filenames(a, {part1, part2, …, nullptr}, 65536)`, extract every entry, compare SHA-256s.
- [ ] **Step 3: Decide.** Pass → Task 2 uses libarchive; commit the fixture (`git add tests/fixtures/downloads/rar4-volumes`, message "Test fixture: RAR 4 multi-volume set"). Fail → stop and tell the user; the fallback (UnRAR library, licence check) needs their go-ahead and replaces Task 2's `Archive::ExtractVolumes` body only.

---

### Task 2: Unpacking a set of archives

**Files:**
- Modify: `src/utils/include/Archive.h`, `src/utils/Archive.cpp`
- Modify: `src/downloads/Installer.h`, `src/downloads/Installer.cpp`
- Test: `tests/DownloadTests.cpp`

**Interfaces:**
- Produces:
  - `bool Archive::ExtractVolumes(const std::vector<std::string>& volumes, const std::string& destDir, std::string* error = nullptr);` — volumes in order, same safety rules as `Extract`.
  - `std::vector<std::vector<std::string>> Downloads::ArchiveSets(const std::vector<std::string>& files);` — groups `X.partN.rar` (N with or without leading zeros) by prefix `X`, each sorted by N; every other `.rar/.zip/.7z` is its own set; non-archives are not in any set. Order: the multi-volume sets first (by name), then single archives (by name) — so "Changed_Setup_Files_Only" overwrites the main set's files.
  - `std::string Downloads::FolderNameFor(const std::string& title);` — `:`→` -`, `/ \ ? * " < > |` removed, trimmed, never empty (`"Game"`).
  - `InstallResult Downloads::InstallSet(const std::vector<std::string>& files, const std::string& romDir, const std::string& folderName, const std::string& tempDir);` — unpack every set into `tempDir/<folderName>`, move it to `romDir/<folderName>` (replacing an existing folder of that name), then delete `files`. Non-archive files are moved in as-is. Result `text` "Unpacked to <romDir>/<folderName>", `files` = {`romDir/<folderName>`}. On any failure: `ok=false`, `text` says why ("Couldn't unpack <file>: <error>"), `files` untouched on disk, nothing in `romDir`, `tempDir` removed.

- [ ] **Step 1: Write the failing tests** in `tests/DownloadTests.cpp` (new `testInstallSet()`, called from `main`):
  - `ArchiveSets({"a/G.part2.rar","a/G.part10.rar","a/G.part1.rar","a/Changed.rar","a/x.bin"})` == `{{"a/G.part1.rar","a/G.part2.rar","a/G.part10.rar"},{"a/Changed.rar"}}`.
  - `testInstallSetFolderName`: `FolderNameFor("Theos: Cities Of Myth")` == `"Theos - Cities Of Myth"`; `FolderNameFor("A/B?")` == `"AB"`; `FolderNameFor("??")` == `"Game"`.
  - With the Task 1 fixture copied to a temp dir: `InstallSet(all five files, rom, "Game", tmp)` → ok; `rom/Game/fg-01.bin` matches its SHA-256; `rom/Game/setup.exe` equals the Changed_Setup_Files_Only version; none of the five archives exist; `tmp` gone.
  - Failure: same but `part3` truncated to 10 bytes → `ok == false`; all five archives still exist; `rom/Game` doesn't exist.
- [ ] **Step 2: Run to verify they fail.** `timeout 500 docker run --rm -v $PWD:/app -w /app plunder-demo tests/run.sh` → compile error (`InstallSet` not declared).
- [ ] **Step 3: Implement** `ExtractVolumes` (libarchive `archive_read_open_filenames`, shared entry-writing code with `Extract`), `ArchiveSets`, `FolderNameFor`, `InstallSet` (`MoveFile` for the final move).
- [ ] **Step 4: Run the suites** → all pass.
- [ ] **Step 5: Commit** "Unpack multi-part archive sets into one folder".

---

### Task 3: FuckingFast session and link resolving

**Files:**
- Create: `src/net/FuckingFast.h`, `src/net/FuckingFast.cpp`
- Modify: `src/net/Http.h`, `src/net/Http.cpp` (response headers)
- Modify: `tests/run.sh` (add `src/net/FuckingFast.cpp` to the download_tests build)
- Test: `tests/DownloadTests.cpp`

**Interfaces:**
- Produces:
  - `Http::Response::headers` (`std::string`, raw header lines of the last response) filled when `Http::Request::keepHeaders` (`bool`, default false) is set.
  - Namespace `FuckingFast`:
    - `bool IsPageUrl(const std::string& url);` — host `fuckingfast.co` (not `dl.fuckingfast.co`), path `/<id>`.
    - `std::string GoUrl(const std::string& pageUrl);` — `https://fuckingfast.co/n9ppgxae4ldr#x.rar` → `https://fuckingfast.co/f/n9ppgxae4ldr/go`.
    - `std::string RedirectFrom(const std::string& headers);` — value of `Hx-Redirect` (case-insensitive), trimmed; "" if absent.
    - `void SetSession(const std::string& cookies, const std::string& userAgent);` `bool HasSession();` `void ClearSession();` — thread-safe, memory only.
    - `enum class Resolved { Ok, NeedsCheck, Failed };`
    - `Resolved Resolve(const std::string& pageUrl, std::string& fileUrl, std::string* error = nullptr);` — no session → NeedsCheck without a request. POST `GoUrl` (empty body) with headers `Cookie: <cookies>`, `HX-Request: true`, `HX-Current-URL: <pageUrl without #fragment>`, `Origin: https://fuckingfast.co`, User-Agent = session UA, `failOnHttpError=false`, `keepHeaders=true`, timeout 30 s. 200 + redirect → Ok. 403 or body containing "Just a moment" → `ClearSession()`, NeedsCheck. Anything else → Failed.
    - `bool IsChallenge(long status, const std::string& body);` — used by Resolve; testable alone.

- [ ] **Step 1: Write the failing tests** (`testFuckingFast()`):
  - `IsPageUrl("https://fuckingfast.co/n9ppgxae4ldr#Kingdom_Two_Crowns_--_fitgirl-repacks.site_--_.rar")` true; `IsPageUrl("https://dl.fuckingfast.co/dl/abc")` false; `IsPageUrl("https://datanodes.to/x/y.rar")` false.
  - `GoUrl(...)` as above.
  - `RedirectFrom("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nHx-Redirect: https://dl.fuckingfast.co/dl/q0o_Ik\r\nServer: cloudflare\r\n\r\n")` == `"https://dl.fuckingfast.co/dl/q0o_Ik"`; lower-case `hx-redirect:` works; absent → "".
  - `IsChallenge(403, "<title>Just a moment...</title>")` true; `IsChallenge(200, "OK")` false.
  - With no session: `Resolve(page, url)` == `Resolved::NeedsCheck`.
- [ ] **Step 2: Run** → fails to compile.
- [ ] **Step 3: Implement** (header capture via `CURLOPT_HEADERFUNCTION`, reset on each redirect hop's status line).
- [ ] **Step 4: Run the suites** → pass.
- [ ] **Step 5: Commit** "FuckingFast: resolve part pages to file links with the user's check session".

---

### Task 4: FitGirl scraper

**Files:**
- Create: `src/scraper/FitGirl/include/FitGirlScraper.h`, `src/scraper/FitGirl/FitGirlScraper.cpp`
- Create: `tests/fixtures/fitgirl/home.html` (from `$S/fg/home.html`, trimmed to the Kingdom Two Crowns, Metaphor ReFantazio, Guns of Eschaton and "Upcoming Repacks" articles), `tests/fixtures/fitgirl/search.html` (from `$S/fg/search.html`), `tests/fixtures/fitgirl/game_nofuckingfast.html` (the Kingdom Two Crowns article with its FuckingFast `li` removed) — `$S` = this session's scratchpad; if gone, re-fetch only with the user's permission.
- Modify: `src/model/GameDetails.h` (fields below), `tests/run.sh` (add `src/scraper/FitGirl/*.cpp` to scraper_tests)
- Test: `tests/ScraperTests.cpp`

**Interfaces:**
- Consumes: `FuckingFast::IsPageUrl` (Task 3), `Downloads::FolderNameFor` is *not* used here.
- Produces:
  - `GameDetails::unpackTogether` (`bool`, default false): the files are one archive set, unpacked once at the end.
  - `GameDetails::hostCheckUrl` (`std::string`): a file host page whose check must be passed (FuckingFast) before downloading.
  - `class FitGirlScraper : public SiteScraper` with `static const char* const kId;` (`"FitGirl"`), `getName()` `"FitGirl Repacks"`, `fetchConsoles()` = one item label `"Windows"`, url `https://fitgirl-repacks.site/`; `builtInConsoles()` true; `browseFromCatalog()` false; `fetchGames(console, page)` = `/` or `/page/N/`; `search(query)` = `/?s=<url-encoded>`, each `ListItem::console = "Windows"`; `fetchGameDetails(url)`.
  - Pure parsers (public, for tests): `std::vector<ListItem> parseList(const std::string& html) const;` and `GameDetails parseGame(const std::string& html, const std::string& url) const;` — `parseGame` reads the article whose `h1.entry-title a` href is `url` (the homepage holds several).
- Rules:
  - Non-game posts dropped from lists: titles starting "Updates Digest", "Upcoming Repacks", "Updates List" (case-insensitive), and articles without `Repack Size:` *when the list page has full posts* (search excerpts don't, so search relies on the title rule).
  - List label: the post title as shown (`h1.entry-title a` text); `imagePath` = first `.entry-content img` src when present.
  - Game: `title` = the `h3 strong` text without its grey version `span` ("Kingdom Two Crowns: Pharaoh Edition"); fields `Version` (the span: "v2.4.6 + 9 DLCs/Bonuses"), `Genres`, `Companies`, `Languages`, `Original size`, `Repack size`; `fileSize` = the repack size without extras ("1.3 GB" from "1.3/1.8 GB"; "23.6 GB" from "from 23.6 GB"); `iconUrl` = cover img; `consoleName` = "Windows".
  - Parts: links in the `li` whose text starts `Filehoster: FuckingFast`, in page order, excluding file names starting `fg-optional-`. `downloadUrl` = first, `downloadFileName` = its `#fragment` URL-decoded, `moreDownloads` = the rest with their file names. `unpackTogether = true`, `hostCheckUrl = downloadUrl`.
  - `downloadNote` when extras exist: "Extras not included (+0.5 GB)" (difference of the two sizes, one decimal). No FuckingFast parts → `downloadUrl` empty, `downloadNote` "No direct download (torrent only)".

- [ ] **Step 1: Write the failing tests** (`ScraperTests.cpp`, section "FitGirl"):
  - "fitgirl: list" — `parseList(home)`: no "Upcoming Repacks"; contains "Kingdom Two Crowns" with `downloadUrl` `https://fitgirl-repacks.site/kingdom-two-crowns/` and console "Windows".
  - "fitgirl: search" — `parseList(search)`: first is `https://fitgirl-repacks.site/hollow-knight-silksong/`; no item whose label starts "Updates Digest"; none "Updates List".
  - "fitgirl: game" — `parseGame(home, ".../kingdom-two-crowns/")`: title "Kingdom Two Crowns: Pharaoh Edition"; `fileSize` "1.3 GB"; `downloadUrl` `https://fuckingfast.co/n9ppgxae4ldr#Kingdom_Two_Crowns_--_fitgirl-repacks.site_--_.rar`; `downloadFileName` `Kingdom_Two_Crowns_--_fitgirl-repacks.site_--_.rar`; `moreDownloads.size()` 0 (both others are optional); `downloadNote` "Extras not included (+0.5 GB)"; `unpackTogether`; `hostCheckUrl == downloadUrl`; field "Companies" == "Licorice, Noio, Raw Fury Games".
  - "fitgirl: multi-part game" — Metaphor: first part `Metaphor_ReFantazio_Changed_Setup_Files_Only_--_fitgirl-repacks.site_--_.rar`, then `…part01.rar` …; no `fg-optional-` name anywhere; `fileSize` "23.6 GB".
  - "fitgirl: no FuckingFast mirror" — `downloadUrl` empty, `downloadNote` "No direct download (torrent only)".
  - "fitgirl: console folder" — `getFolderForScrapedConsole("Windows")`, `Catalog::ConsoleKeyFor("Windows")`: assert they give the key for which `Art::UsesSteam(key)` is true and `Sources` treats as mergeable (expected `"@windows"`; if not, map "Windows" to it here and say so in the commit).
- [ ] **Step 2: Run** → fails to compile.
- [ ] **Step 3: Implement** with the engine's HTML helpers (`src/scraper/engine/Html.h`) and `Http::Fetch` for the network methods.
- [ ] **Step 4: Run the suites** → pass.
- [ ] **Step 5: Commit** "FitGirl Repacks site: lists, search and game pages".

---

### Task 5: The check in the web view (Android) and site registration

**Files:**
- Modify: `android/app/src/main/java/io/github/stefanangelovski/plunder/PlunderActivity.java`
- Modify: `src/platform/Platform.h`, `src/platform/Platform.cpp`
- Modify: `src/scraper/Sites.cpp`
- Create: `src/images/consoles/fitgirl.png` (logo: same size/style as the other site logos — a plain wordmark "FitGirl", not the site's artwork) — check where `images/consoles/*.png` live and match.

**Interfaces:**
- Produces:
  - `void Platform::PassHostCheck(const std::string& url);` and `bool Platform::TakeHostCheckResult(std::string& cookies, std::string& userAgent, bool& passed);` — own result slot (not Vimm's `TakeVerifyResult`). Non-Android stubs: no-op / false.
  - Java `public static boolean passHostCheck(String url)` → web view in "host check" mode (from the probe): passed when `document.title` is non-empty and lacks "Just a moment"; then `nativeHostChecked(cookies, userAgent)` and close. Close/B before passing → `nativeHostChecked("", "")`. Pop-up windows refused (`setSupportMultipleWindows(true)` + `onCreateWindow` → false). Top bar text "Checking FuckingFast — this usually passes by itself". Same key handling as the Vimm check (B closes).
  - `Sites::Ids()` includes `FitGirlScraper::kId` last, Android only; `Create` and `LogoPath` know it.

- [ ] **Step 1: Implement** the Java mode, JNI (`Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeHostChecked`), Platform functions, registration, logo.
- [ ] **Step 2: Build** the Trimui target (`make -j4` in `plunder-build`, must not list FitGirl) and the APK (`android/build.sh`) → both succeed; run the suites → pass.
- [ ] **Step 3: Commit** "Android: pass a file host's check in the web view; FitGirl listed on Android".

---

### Task 6: Queue — unpack-together entries and FuckingFast transfers

**Files:**
- Modify: `src/downloads/DownloadQueue.h`, `src/downloads/DownloadQueue.cpp`
- Modify: `src/downloads/GameParts.cpp`, `src/downloads/RealHooks.cpp`
- Modify: `src/app/downloadsScreen/DownloadsScreen.cpp` (NeedsCheck text)
- Test: `tests/DownloadTests.cpp`

**Interfaces:**
- Consumes: `Downloads::InstallSet`, `Downloads::FolderNameFor` (Task 2); `FuckingFast::IsPageUrl/Resolve/HasSession` (Task 3); `GameDetails::unpackTogether` (Task 4).
- Produces:
  - `Entry::unpackTogether` (`bool`) and `Entry::folderName` (`std::string`), saved/loaded with the queue (JSON keys `"unpackTogether"`, `"folderName"`; missing → false/"").
  - `Hooks::installSet` — `std::function<InstallResult(const std::vector<std::string>& files, const std::string& romDir, const std::string& folderName, const std::string& tempDir)>`; real = `InstallSet`.
  - `EntryFor` sets both from `details` (`folderName = FolderNameFor(details.title)`).
- Behaviour for `unpackTogether` entries:
  - A finished part is renamed into the work folder and **not** installed; `partsDoneBytes` grows, next part.
  - At start of a run, parts whose final file already exists in the work folder are skipped (no transfer).
  - After the last part: state Finishing, status "Unpacking…", `installSet(all part files, romDir, folderName, work + "/extract")`. Ok → Done, `installedFiles` = result files, work folder removed. Fail → Failed with the result text, **work folder kept**.
  - Space: `roomFor` counts unpack-together parts twice.
  - Status prefix "Part 3 of 15 · " instead of "Disc".
- Real hooks (`RealHooks.cpp`) for part URLs where `FuckingFast::IsPageUrl`:
  - `transfer`: `Resolve` first; NeedsCheck → return Failed with `*httpStatus = 403` (the queue then calls `refreshLinks`); Ok → download the file link with resume; Failed → Failed with the error.
  - `remoteSize`: Resolve, then the existing HEAD on the file link; -1 when not Ok.
  - `refreshLinks` for site `FitGirl`: `needsCheck = !FuckingFast::HasSession()`; return false (page URLs never change).
- Downloads list NeedsCheck text for FitGirl entries: "Needs FuckingFast's check — open the game and press Download".

- [ ] **Step 1: Write the failing tests** (`testUnpackTogether()` with `FakeNet`; `installSet` fake records its call and writes `romDir/<folderName>/setup.exe`):
  - three parts → three transfers, `installSet` called once with the three files in order and `folderName` "Game", entry Done, `install` (single-file hook) never called.
  - `testUnpackTogetherNeedsCheckKeepsParts`: transfer 2 fails 403, `refresh` sets `needsCheck=true` → NeedsCheck; `retry(id)` → only parts 2 and 3 transferred again (call list), then Done.
  - `testUnpackTogetherRetryAfterFailedUnpack`: fake `installSet` fails once → Failed, the three part files still in the work folder; `retry` → no new transfer calls, `installSet` called again, Done.
  - `testUnpackTogetherSurvivesReload`: save mid-way (after part 1), new `Queue` loads the file → `unpackTogether` true, `folderName` "Game", part 1 not transferred again.
  - space: `freeBytes` = 1.5 × total → Failed "Not enough space".
- [ ] **Step 2: Run** → fail.
- [ ] **Step 3: Implement** queue, `EntryFor`, real hooks, downloads text.
- [ ] **Step 4: Run the suites** → pass, including every existing queue test unchanged.
- [ ] **Step 5: Commit** "Queue: download a game's parts, then unpack them once; FuckingFast links resolved per transfer".

---

### Task 7: Game page — pass the check, then download

**Files:**
- Modify: `src/app/gameDetailsScreen/GameDetailsScreen.cpp`, `.h`
- Modify: `res/download-stage.html` only if the stage needs a new state text (expect none: "finishing" + line "Unpacking…")

**Interfaces:**
- Consumes: `Platform::PassHostCheck/TakeHostCheckResult` (Task 5), `FuckingFast::SetSession/HasSession` (Task 3), `GameDetails::hostCheckUrl` (Task 4).
- Behaviour:
  - Download pressed with `!details.hostCheckUrl.empty() && !FuckingFast::HasSession()` → `PassHostCheck(hostCheckUrl)`; button shows its busy state meanwhile. Passed → `SetSession`, then `startDownloadNow()`. Not passed → popup "The check wasn't finished, so nothing was downloaded."
  - Queue entry in NeedsCheck for a FitGirl game → the button reads "Pass check & download"; pressing it runs the same check, then `q->retry(id)`.
  - Under the button when idle: `downloadNote` as today (extras / torrent-only).
  - Stats strip: Size = `fileSize`; Sources stat unchanged.

- [ ] **Step 1: Implement** (poll `TakeHostCheckResult` where `pollCheck()` polls Vimm's).
- [ ] **Step 2: Build** APK and Trimui → succeed; suites → pass.
- [ ] **Step 3: Commit** "Game page: FuckingFast's check before a FitGirl download".

---

### Task 8: On the Retroid

Ask the user before each install (Plunder must not be running mid-use). Report each result.

- [ ] **Step 1:** Install the APK. Search "kingdom two crowns" → FitGirl result, merged card if another site has it; open it: Steam art, size "1.3 GB", "Extras not included (+0.5 GB)".
- [ ] **Step 2:** Download → check passes by itself → trailer stage → "Unpacking…" → Done. On the device: `<windows folder>/Kingdom Two Crowns - Pharaoh Edition/setup.exe` exists, no `.rar` left (`adb shell ls`).
- [ ] **Step 3:** A multi-part game the user picks with free space for 2× its size (e.g. The Journey Home, 3.5 GB, 2 parts). Pause/resume once mid-part. Done → folder with `setup.exe` and `.bin` files, archives gone.
- [ ] **Step 4:** Remove on the game page → folder gone.
- [ ] **Step 5:** CHANGELOG "## Unreleased": "FitGirl Repacks (Android)" entry. Commit "Changelog: FitGirl Repacks". Tell the user it's ready to push/release; push only on approval.
