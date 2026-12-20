# UI Overhaul Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Rebuild every Plunder screen on a shared UI kit in the game page's style, with Compact / Handheld / TV / Portrait layouts, a hidden Guide-button menu, Home A and a Library.

**Architecture:** A new `src/ui/` kit sits on today's `UiUtils` drawing layer: pure layout maths (unit tested, no SDL drawing), size classes that set the unit canvas, a type scale and tokens, and immediate-mode components. Screens are converted one at a time; each conversion deletes that screen's hand-drawn code. Nothing ships until every screen is converted.

**Tech Stack:** C++17, SDL2, SDL2_ttf, SDL2_image, json-c; Java (Android activity); the existing `plunder-demo` (tests, desktop build), `plunder-build` (Trimui) and `plunder-android` Docker images.

**Spec:** `docs/superpowers/specs/2026-12-11-ui-overhaul-design.md`

## Global Constraints

- No new libraries. Fonts: Plus Jakarta Sans (OFL) TTFs + licence in `res/`; Material Icons Round stays.
- Screens never pick raw font sizes or pixel thresholds: they use `ui::` styles, tokens and `ui::Layout()`.
- Size classes: Compact (short side < 600 px, canvas 540 units on the short side), Handheld (landscape, short side 600–1199 px, 720 units tall), TV (short side ≥ 1200 px or Android TV, 720 units tall, larger type), Portrait (taller than wide, 720 units wide). Settings → Interface size: Auto / Compact / Handheld / TV.
- Labels: sentence case, weight 600, soft white (`textPrimary` at ~68% over the backdrop), never small grey caps.
- Menu: Guide button, Esc on Home, left-edge swipe; items Home, Rom Sites, Search, Downloads (count), Library, Artwork, Settings, Exit.
- Android rotation: activity `fullUser`; Settings → Screen rotation Auto / Landscape / Portrait; Auto = Landscape when the device has a built-in gamepad, else follow the device.
- Stored settings stay compatible: `cover_shape.txt`, `card_size.txt`, theme, `config.json` keys. New keys in `config.json`: `ui_size` ("auto"/"compact"/"handheld"/"tv"), `reduce_effects` ("auto"/"on"/"off"), `rotation` ("auto"/"landscape"/"portrait").
- After every task: `tests/run.sh` passes (plunder-demo image), the Trimui `make -j4` (plunder-build image) succeeds. The Android build runs at least at the end of tasks that touch Java or Android-only code.
- Commits: no co-author attribution lines. No push, merge or release without the user's approval.
- Starts after the `fitgirl` branch is finished and merged (with the user's approval); work on a new branch `ui-overhaul`.

## Review Focus

- **A 640×480 screen:** every screen's text stays ≥ 13 px tall in real pixels and nothing overlaps or runs off screen (screenshot matrix at 640×480, Compact).
- **Rotating a phone mid-screen:** the layout recomputes its size class on the resize event and keeps the focused item (Portrait ↔ Handheld), with no stale textures sized for the old canvas.
- **No Guide button reaching the app** (Android Home intercepted): Select opens the menu, and the hint bar on Home says so.
- **Touch only, no controller:** every screen is usable by taps and drags, including the menu (edge swipe) and grid controls (tappable segments).
- **The Trimui's speed:** Home, the grid and Downloads hold full frame rate on the Trimui with Reduce effects on Auto; Auto turns it on after slow frames.

---

### Task 1: Branch, fonts and the type scale

**Files:**
- Add: `res/PlusJakartaSans-Regular.ttf`, `-Medium.ttf`, `-SemiBold.ttf`, `-Bold.ttf`, `-ExtraBold.ttf`, `res/PlusJakartaSans-LICENSE.txt` (from the official repository, github.com/tokotype/PlusJakartaSans, static TTFs)
- Modify: `src/utils/UiUtils.cpp` (`GetFont` loads Plus Jakarta Sans; add `Weight::ExtraBold`), `src/utils/include/UiUtils.h`
- Remove: `res/Inter-*.ttf`, `res/InterDisplay-*.ttf`, `res/Inter-LICENSE.txt` once nothing loads them
- Create: `src/ui/Type.h`, `src/ui/Type.cpp`
- Test: `tests/UiTests.cpp` (new), `tests/run.sh` (build and run it: `tests/UiTests.cpp src/ui/LayoutMath.cpp src/ui/Type.cpp` and later pure files, `-ljson-c`)

**Interfaces:**
- Produces: `enum class ui::SizeClass { Compact, Handheld, TV, Portrait };` (declared in `src/ui/LayoutMath.h`, created here with only the enum), `enum class ui::Style { Display, Title, Heading, Body, Label, Caption };`, `struct ui::TextSpec { int size; UiUtils::Weight weight; };`, `ui::TextSpec ui::SpecFor(ui::Style, ui::SizeClass)` (pure), `TTF_Font* ui::Font(ui::Style)` (uses the current class).

- [ ] **Step 1:** `git switch -c ui-overhaul` from the merged main (ask the user if `fitgirl` isn't merged yet).
- [ ] **Step 2: failing tests** in `tests/UiTests.cpp`: `SpecFor(Body, Handheld) == {17, Regular}`, `SpecFor(Title, Handheld) == {44, ExtraBold}`, `SpecFor(Label, Handheld) == {14, SemiBold}`; TV sizes are each ≥ 1.15× Handheld; every Compact size ≥ 15 (15 × 480/540 = 13.3 px on 640×480, the floor in Review Focus).
- [ ] **Step 3:** run `tests/run.sh`; expect a compile failure (no `ui::SpecFor`).
- [ ] **Step 4:** implement `Type.h/.cpp` and the font switch. Table (Handheld): Display 56/ExtraBold, Title 44/ExtraBold, Heading 24/Bold, Body 17/Regular, Label 14/SemiBold, Caption 13/Medium; TV ×1.2 (rounded); Compact Display 44, Title 34, Heading 22, Body 17, Label 15, Caption 15; Portrait = Handheld.
- [ ] **Step 5:** tests pass; Trimui build succeeds; Android `res/` copy picks up the new fonts (check `android/build.sh` copies `res/*.ttf`).
- [ ] **Step 6:** commit "UI: Plus Jakarta Sans and the type scale".

### Task 2: Size classes and the canvas

**Files:**
- Modify: `src/ui/LayoutMath.h`, create `src/ui/LayoutMath.cpp`
- Create: `src/ui/Prefs.h`, `src/ui/Prefs.cpp` (the three `config.json` keys, json-c like `Platform::SetCustomRomDir`)
- Modify: `src/utils/include/UiUtils.h` (`SCREEN_H` becomes `extern int SCREEN_H` with `SetScreenSize(int w, int h)`; keep `SetScreenWidth` as a wrapper until callers are gone), `src/utils/UiUtils.cpp`, `src/app/menuApp/MenuApplication.cpp` (`updateLayoutSize`)
- Create: `src/ui/Layout.h`, `src/ui/Layout.cpp` (the app's current layout, set by `updateLayoutSize`)
- Test: `tests/UiTests.cpp`

**Interfaces:**
- Produces:
  - `enum class ui::SizeOverride { Auto, Compact, Handheld, TV };`
  - `ui::SizeClass ui::PickSizeClass(int pxW, int pxH, bool isTv, ui::SizeOverride)` (pure; Portrait whenever pxH > pxW, overrides only apply in landscape)
  - `struct ui::Canvas { int unitsW, unitsH; float pxPerUnit; };` `ui::Canvas ui::CanvasFor(ui::SizeClass, int pxW, int pxH)` (pure; width clamped to 720–2400 units in landscape, height clamped to 720–2400 in portrait)
  - `struct ui::LayoutInfo { SizeClass cls; Canvas canvas; int marginX, headerH, footerH, gap; };` `const ui::LayoutInfo& ui::Layout();` `void ui::SetLayout(const LayoutInfo&)`; margins: Compact 24, Handheld 48, TV 72, Portrait 24.
  - `ui::Prefs` with `SizeOverride sizeOverride(); void setSizeOverride(SizeOverride);` and the same for `reduceEffects` (`enum class ui::Tristate { Auto, On, Off }`) and `rotation` (`enum class ui::Rotation { Auto, Landscape, Portrait }`); `ui::Prefs::Load(path)` / `Save(path)` pure over a file path.
  - `bool Platform::IsTv()` (Android: `UI_MODE_TYPE_TELEVISION` via JNI; others false) and `bool Platform::HasBuiltInGamepad()` (Android: an input device with `SOURCE_GAMEPAD` that isn't external; Trimui/Knulli true).

- [ ] **Step 1: failing tests:** 640×480 → Compact, canvas 720×540; 720×720 → Compact, 540×540; 1920×1080 → Handheld, 1280×720; 1080×2400 → Portrait, 720×1600; 3840×2160 → TV, 1280×720; 1920×1080 with `isTv` → TV; override Compact on 1920×1080 → Compact; override on a portrait screen → Portrait. Prefs: missing file → all Auto; save then load round-trips each key; an unknown value reads as Auto.
- [ ] **Step 2:** run, expect failure.
- [ ] **Step 3:** implement; `updateLayoutSize` reads the real output size, `Platform::IsTv()` and `Prefs`, then calls `SetLayout`, `UiUtils::SetScreenSize`, `SetUiScale(canvas.pxPerUnit)` and `SDL_RenderSetLogicalSize`. Changing the class clears the text and shape caches (fonts are re-opened at the new scale: `UiUtils::ShutdownFonts()`).
- [ ] **Step 4:** fix every use of `SCREEN_H` that needed a constant expression (grep; usually array sizes or `constexpr` maths) so the Trimui and Android builds compile.
- [ ] **Step 5:** tests pass, both builds succeed; commit "UI: size classes and a canvas that fits any screen".

### Task 3: Screenshot harness

**Files:**
- Modify: `src/app/menuApp/MenuApplication.cpp` (env `PLUNDER_SCREENSHOT=/path.png`: after `PLUNDER_SCREENSHOT_FRAMES` frames, default 90, save the frame with `SDL_RenderReadPixels` + `IMG_SavePNG` and quit; env `PLUNDER_START=<screen>` opens a screen at start: `home`, `sites`, `grid`, `game`, `downloads`, `library`, `settings`, `menu`)
- Create: `tools/ui/screenshots.sh` (in the plunder-demo image: builds the desktop app, then for each size in 640×480, 720×720, 1024×768, 1280×720, 1920×1080, 2560×1440, 3840×2160, 1080×2400 runs Xvfb at that size and the app with each `PLUNDER_START`, writing `build/screens/<screen>-<w>x<h>.png`)
- Create: `tests/fixtures/ui/` sample data used by `PLUNDER_START` when offline (a short game list with local covers, a queue file with one downloading, one paused and one done entry, two installed games)

**Interfaces:**
- Produces: `tools/ui/screenshots.sh [screen...]`; screens open with fixture data when `PLUNDER_FIXTURES=1`.

- [ ] **Step 1:** implement the env switches and the script.
- [ ] **Step 2:** run `tools/ui/screenshots.sh home`; expect 8 PNGs of the current (old) start screen; look at the 640×480 and 1080×2400 ones.
- [ ] **Step 3:** commit "UI: screenshot harness for every screen size".

### Task 4: Tokens, effects and Reduce effects

**Files:**
- Create: `src/ui/Tokens.h` (spacing steps 4/8/12/16/24/32/48, radii 10/14/18/24, glass and panel colours derived from `Theme`), `src/ui/Effects.h`, `src/ui/Effects.cpp`
- Modify: `src/utils/UiUtils.cpp` (`DrawGlow`, `DrawShadow`, `MakeBlurredTexture` callers check `ui::EffectsOn()`), `src/app/menuApp/MenuApplication.cpp` (feeds frame times)
- Test: `tests/UiTests.cpp`

**Interfaces:**
- Produces: `class ui::FrameMonitor { void add(float ms); bool slow() const; }` (pure: slow when the average of the last 120 frames > 25 ms; stays slow once tripped until `reset()`); `bool ui::EffectsOn();` (Prefs On → false, Off → true, Auto → !monitor.slow()) — note "Reduce effects On" means effects off.

- [ ] **Step 1: failing tests:** 120 frames at 16 ms → not slow; 120 at 30 ms → slow; slow then 120 at 16 ms → still slow; `reset()` clears.
- [ ] **Step 2:** run, expect failure. **Step 3:** implement. **Step 4:** tests and builds pass; screenshots of the game page unchanged with effects on.
- [ ] **Step 5:** commit "UI: tokens and Reduce effects".

### Task 5: Controller glyphs

**Files:**
- Create: `src/ui/Glyphs.h`, `src/ui/Glyphs.cpp`
- Modify: `src/utils/UiUtils.cpp` (`DrawHints` draws via `ui::GlyphFor`)
- Test: `tests/UiTests.cpp`

**Interfaces:**
- Produces: `enum class ui::PadStyle { Xbox, PlayStation, Nintendo, Generic };` `ui::PadStyle ui::PadStyleFor(SDL_GameControllerType type, bool builtIn)` (pure; built-in pads → Nintendo letters on Trimui/Knulli/Retroid, i.e. label = action letter); `struct ui::Glyph { std::string text; Uint32 icon; SDL_Color fill; }; ui::Glyph ui::GlyphFor(ui::PadStyle, const std::string& action)` where action is "A","B","X","Y","LR","DPAD","MENU" (PlayStation: A → cross icon, B → circle, X → square, Y → triangle; Xbox: green A, red B, blue X, yellow Y; Nintendo: as today's colours).
- Consumes: `SDL_GameControllerGetType` on the last-used controller (tracked in `MenuApplication`).

- [ ] **Step 1: failing tests** for `PadStyleFor` (PS4/PS5 → PlayStation, XBOX360/XBOXONE → Xbox, NINTENDO_SWITCH_PRO → Nintendo, UNKNOWN + builtIn → Nintendo, UNKNOWN external → Generic) and `GlyphFor` (PlayStation "A" has the cross icon; Xbox "B" fill is red).
- [ ] **Step 2–4:** fail, implement, pass. **Step 5:** commit "UI: button glyphs for the connected controller".

### Task 6: Core components

**Files:**
- Create: `src/ui/Components.h`, `src/ui/Components.cpp`
- Test: screenshots via a `PLUNDER_START=kit` gallery screen (`src/ui/KitGallery.cpp`, desktop/fixture only) showing every component in each state

**Interfaces:**
- Produces (all draw in units, return the rect used, register `Touch::AddItem` when given an id ≥ 0):
  - `void ui::Backdrop(SDL_Renderer*, SDL_Texture* art /*nullable*/)` — blurred art or the theme gradient
  - `SDL_Rect ui::Header(SDL_Renderer*, const std::string& eyebrow, const std::string& title, int rightReserve)`
  - `enum class ui::ButtonKind { Primary, Secondary, Danger, Icon };` `SDL_Rect ui::Button(SDL_Renderer*, int x, int y, ButtonKind, Uint32 icon, const std::string& label, bool focused, int touchId, float progress = -1)` (progress ≥ 0 fills like the game page's Downloading button)
  - `SDL_Rect ui::Segmented(SDL_Renderer*, int x, int y, const std::vector<std::string>& options, int selected, bool focused, int focusedOption, int touchIdBase)`
  - `SDL_Rect ui::Chip(...)`, `SDL_Rect ui::Pill(...)`, `void ui::Progress(SDL_Renderer*, SDL_Rect, float)`
  - `SDL_Rect ui::Card(SDL_Renderer*, SDL_Rect box, SDL_Texture* cover, const std::string& title, const std::string& subtitle, bool focused, int touchId)` (focus: lift 4 units, accent ring, glow when effects on)
  - `SDL_Rect ui::ListRow(SDL_Renderer*, SDL_Rect, SDL_Texture* icon, const std::string& title, const std::string& sub, const std::vector<std::string>& buttons, int focusedButton, bool focused, int touchIdBase)`
  - `SDL_Rect ui::Dialog(SDL_Renderer*, const std::string& title, const std::vector<std::string>& lines, const std::vector<std::string>& buttons, int focused, int touchIdBase)` (with scrim)
  - `void ui::HintBar(SDL_Renderer*, const std::vector<UiUtils::Hint>&)` (glyphs from Task 5; hidden in touch mode except on Portrait)
- Consumes: `ui::Font`, `ui::Layout()`, tokens, `ui::EffectsOn()`.

- [ ] **Step 1:** implement the components and the gallery.
- [ ] **Step 2:** `tools/ui/screenshots.sh kit`; check 640×480, 1280×720, 3840×2160 and 1080×2400 by eye: nothing clipped, text legible, focus visible.
- [ ] **Step 3:** commit "UI: core components".

### Task 7: Grid and Row with focus and scrolling

**Files:**
- Modify: `src/ui/LayoutMath.h/.cpp` (grid metrics and focus moves), `src/ui/Components.h/.cpp`
- Create: `src/ui/Grid.h`, `src/ui/Grid.cpp`
- Test: `tests/UiTests.cpp`

**Interfaces:**
- Produces:
  - `ui::GridMetrics ui::GridFor(int contentW, Art::CoverShape, Art::CardSize, ui::SizeClass)` → `{columns, cardW, cardH, artH, gap}`; reuses `Art::LayoutFor`, then: Compact columns −1 (min 2), TV columns +1, Portrait 2/3/4 columns for Big/Medium/Small.
  - `enum class ui::Dir { Up, Down, Left, Right };` `int ui::MoveFocus(int index, int count, int columns, ui::Dir dir)` (pure; Down past the last row returns `count` = "needs next page"; Up from row 0 returns −1 = "leave the grid upward")
  - `int ui::PageOf(int index, int itemsPerPage, int firstPage)` (pure; for the page pill)
  - `class ui::Grid { void layout(SDL_Rect area, const GridMetrics&, int count); void render(SDL_Renderer*, const std::function<void(int, SDL_Rect, bool)>& drawItem); bool handle(const SDL_Event&); int focused() const; void setFocused(int); std::function<void(int)> onActivate, onNeedMore, onLeaveUp; bool scrollBy(int dy); }` — smooth scroll like `ListScreen` today, touch drag via `scrollBy`.
  - `class ui::Row` — the horizontal shelf version (Home rows), same callbacks with `onLeaveUp`/`onLeaveDown`.
- [ ] **Step 1: failing tests:** `GridFor(1184, Portrait, Small, Handheld).columns == 6` (today's value), Compact gives 5, TV gives 7, Portrait screen Big gives 2; `MoveFocus` right at the row end stays put, down from the last full row into a partial row clamps to the last item, down from the last row returns `count`; `PageOf(25, 10, 1) == 3`.
- [ ] **Step 2–4:** fail, implement, pass. **Step 5:** commit "UI: grid and row".

### Task 8: The Guide menu

**Files:**
- Create: `src/ui/Menu.h`, `src/ui/Menu.cpp`
- Modify: `src/app/menuApp/MenuSystem.cpp`, `src/app/menuApp/include/MenuSystem.h` (owns the menu overlay: opens it, routes input to it while open, draws it on top), `src/app/menuApp/MenuApplication.cpp` (Guide / Esc / Select fallback / left-edge swipe → `menuSystem->toggleMenu()`; destinations wired to the existing screen factories), `src/app/ControllerButtons.h` (`BUTTON_GUIDE = SDL_CONTROLLER_BUTTON_GUIDE`, `BUTTON_BACK = SDL_CONTROLLER_BUTTON_BACK`)
- Android: `android/app/src/main/java/.../PlunderActivity.java` — if `KEYCODE_BUTTON_MODE` reaches the activity but not SDL, forward it as Guide.

**Interfaces:**
- Produces: `MenuSystem::toggleMenu()`, `MenuSystem::menuOpen() const`, `MenuSystem::setMenuTargets(std::vector<ui::MenuItem>)` with `struct ui::MenuItem { std::string label; Uint32 icon; std::function<std::string()> badge; std::function<void()> open; };` Opening a destination clears the screen stack to Home first, then pushes it (Home itself just clears).
- [ ] **Step 1:** implement; Esc opens the menu only when the current screen is Home, otherwise Esc stays Back (existing `KeyToControllerEvent` mapping).
- [ ] **Step 2:** check on the RP5 which of Guide / `BUTTON_MODE` / Select arrives (`adb logcat` with an SDL event log line added temporarily); keep the Select fallback only if Guide never arrives.
- [ ] **Step 3:** screenshots `PLUNDER_START=menu` at all sizes; commit "UI: the Guide-button menu".

### Task 9: Rotation and the portrait tab bar

**Files:**
- Modify: `android/app/src/main/AndroidManifest.xml` (`screenOrientation="fullUser"`), `PlunderActivity.java` (`setOrientation(int)` from native: 0 auto, 1 landscape, 2 portrait → `setRequestedOrientation` with `SCREEN_ORIENTATION_FULL_USER` / `SENSOR_LANDSCAPE` / `SENSOR_PORTRAIT`), `src/platform/Platform.h/.cpp` (`void Platform::SetRotation(ui::Rotation)`), `src/app/menuApp/MenuApplication.cpp` (remove the landscape-only `SDL_HINT_ORIENTATIONS`; apply the pref at start: Auto → Landscape if `HasBuiltInGamepad()`)
- Create: `src/ui/TabBar.h`, `src/ui/TabBar.cpp` (Portrait only; hidden while a controller is connected — `SDL_NumJoysticks()` with a game controller)

**Interfaces:**
- Consumes: `ui::Prefs::rotation()`, `MenuSystem` destinations from Task 8 (Home, Sites, Search, Downloads, Settings).
- [ ] **Step 1:** implement; the resize event already calls `updateLayoutSize`; screens re-layout from `ui::Layout()` each frame.
- [ ] **Step 2:** Android build; on the RP5 set Rotation = Portrait in a temporary debug key, confirm the layout switches and back; screenshot 1080×2400 `home` once Home exists (Task 10).
- [ ] **Step 3:** commit "UI: rotation and the portrait tab bar".

### Task 10: Home

**Files:**
- Create: `src/app/homeScreen/HomeScreen.cpp`, `src/app/homeScreen/include/HomeScreen.h`, `src/ui/RecentGames.h`, `src/ui/RecentGames.cpp` (JSON list in `AppPath("recent.json")`, newest first, max 20, by game URL)
- Create: `src/app/homeScreen/HomeModel.h/.cpp` (pure: picks the hero and rows)
- Modify: `src/app/menuApp/MenuApplication.cpp` (Home is the start screen instead of the carousel; the game page records opened games in `RecentGames`)
- Test: `tests/UiTests.cpp`

**Interfaces:**
- Produces: `struct ui::RecentGame { std::string gameUrl, title, site, coverUrl, consoleName; long long openedAt; };` `class ui::RecentGames { void load(path); void save(path) const; void add(RecentGame); const std::vector<RecentGame>& all() const; }`; `struct HomeModel { enum class HeroKind { Download, Recent, PickSite } heroKind; ... }` `HomeModel BuildHome(const std::vector<Downloads::Entry>& queue, const std::vector<ui::RecentGame>& recent, const std::vector<ListItem>& recentlyAdded)` (pure).
- Rows: Downloading (active queue entries), Recently added on your sites (filled in the background from each enabled site's first page or the catalog's newest; the screen shows the row as soon as data arrives, never blocks), Continue browsing (RecentGames).
- [ ] **Step 1: failing tests:** an active download makes it the hero; no downloads + recents → newest recent is the hero; nothing → PickSite; RecentGames dedupes by URL, keeps newest first, caps at 20, round-trips through a file.
- [ ] **Step 2–4:** fail, implement model + store, pass.
- [ ] **Step 5:** implement the screen per the mockup (Main, HomeBrick, HomePhone, HomeTV): header with greeting, clock, downloads pill; hero with backdrop, title, chips, Download / Details; rows with `ui::Row`. Compact: hero + one row. Hero without wide art: cover on a blurred backdrop.
- [ ] **Step 6:** screenshots at all sizes with fixtures; commit "UI: Home".

### Task 11: Rom Sites and Consoles

**Files:**
- Create: `src/app/sitesScreen/SitesScreen.cpp/.h` (replaces the "Choose a source" carousel), modify the consoles path in `MenuApplication.cpp` to use a `ui::Grid` of console tiles (icon, name, game count) inside `ListScreen`'s non-image mode or a new `ConsolesScreen` — the builder picks, deleting the replaced code.
- Remove: the carousel use for sites; `CarouselMenuScreen` stays only while Settings still uses it (deleted in Task 18).

- [ ] **Step 1:** implement per the Sites and Consoles mockups (All Sites card first; badge "Android only" for FitGirl off Android is not shown — FitGirl isn't listed there).
- [ ] **Step 2:** screenshots; Trimui build; commit "UI: Rom Sites and Consoles".

### Task 12: The game grid

**Files:**
- Modify: `src/app/screenListing/ListScreen.cpp`, `include/ListScreen.h` (draw with `ui::Grid`, `ui::Card`, `ui::Header`; in-grid controls: `ui::Segmented` for S/M/L and Portrait/Square/Wide, focus reaches them with Up from the first row, they call `Art::SetCurrentCardSize` / `SetCurrentCoverShape`)
- Modify: page pill = `ui::PageOf(focused, itemsPerPage, 1)` of the focused item
- Remove: the Card Size and Cover Shape tiles from Settings (Task 18 rebuilds Settings; until then hide them)

- [ ] **Step 1:** implement; keep every existing behaviour: paging (`requestPage`), filter/search dialog, touch scrolling, catalog search, art packs.
- [ ] **Step 2:** screenshots at all sizes for Small/Medium/Big × three shapes at 1280×720 plus 640×480 and 1080×2400 Medium Portrait; Trimui run of a long list (Hexrom GBA) for speed; commit "UI: the game grid".

### Task 13: Wide-cover trailers in the grid (Android)

**Files:**
- Modify: `PlunderActivity.java` (`showInlineTrailer(x, y, w, h, youtubeId, hlsUrl)` / `hideInlineTrailer()`: a muted, looping, non-focusable view placed over the card in screen pixels), `src/platform/Platform.h/.cpp`, `ListScreen.cpp` (after the focus rests 1 s on a Wide card whose media lookup has a trailer, show it in the card's art rect; hide on focus move, scroll, screen change, pause)
- Consumes: `Art::AppSteamMedia().Find` / `Art::AppMedia()` as the game page does (looked up in the background, cached).

- [ ] **Step 1:** implement; card rect → pixels with `ui::Layout().canvas.pxPerUnit` and the logical-size offset.
- [ ] **Step 2:** Android build; on the RP5, FitGirl Windows grid in Wide: trailer starts after ~1 s, stops on move, no sound, B leaves cleanly; commit "UI: trailers on wide covers".

### Task 14: The game page on the kit

**Files:**
- Modify: `src/app/gameDetailsScreen/GameDetailsScreen.cpp` (replace hand-drawn buttons, chips, popup, remove confirmation, Sources picker panel, viewer chrome with `ui::` components; layout values from `ui::Layout()`; Portrait: cover above the text, buttons full width)
- Modify: `RecentGames` add on open (if not done in Task 10)

- [ ] **Step 1:** before changing anything, take reference screenshots of the game page at 1280×720 and 1920×1080 with fixtures.
- [ ] **Step 2:** convert; after, screenshots must match the references in layout (same positions within a few units) at 1280×720; Portrait and Compact newly laid out.
- [ ] **Step 3:** commit "UI: the game page on the kit".

### Task 15: Search

**Files:**
- Modify: `src/app/globalSearch/GlobalSearchController.cpp` and the global-search path in `ListScreen.cpp` (results grouped by console with `ui::Chip` filters: All consoles, then each console with its count; result rows show cover, title, sub, size, sites)
- Test: `tests/UiTests.cpp` for the pure grouping function `std::vector<ConsoleGroup> GroupByConsole(const std::vector<ListItem>&)` (counts, order by count then name)

- [ ] **Step 1–3:** failing test, implement, pass. **Step 4:** screenshots; commit "UI: Search".

### Task 16: Downloads

**Files:**
- Modify: `src/app/downloadsScreen/DownloadsScreen.cpp`, `DownloadsOverlay.cpp` (header summary "3 in the queue · 22 MB/s · 41 GB free", Pause all / Resume all, `ui::ListRow` rows, the states Pausing… / Canceling… / Checking… / Removing…)
- Create: pure `std::string Downloads::SummaryLine(const std::vector<Entry>&, long long freeBytes)` in `src/downloads/DownloadQueue.cpp`
- Test: `tests/DownloadTests.cpp` (SummaryLine: nothing → "Nothing downloading"; two active at 10 and 12 MB/s, 41 GB free → "2 in the queue · 22 MB/s · 41 GB free")

- [ ] **Step 1–3:** failing test, implement, pass. **Step 4:** screenshots; commit "UI: Downloads".

### Task 17: Library

**Files:**
- Modify: `src/downloads/DownloadQueue.h/.cpp` (`std::vector<InstalledGame> installedGames() const`; `void uninstallAsync(const std::string& gameUrl, std::function<void(bool, std::string)> done)` running `uninstall` on a worker thread, with `bool removing(const std::string& gameUrl) const`)
- Create: `src/app/libraryScreen/LibraryScreen.cpp/.h`, pure `struct LibraryGroup { std::string consoleName; std::vector<InstalledGame> games; }; std::vector<LibraryGroup> GroupLibrary(std::vector<InstalledGame>)` (console A–Z, games A–Z) and `long long SizeOnDisk(const std::vector<std::string>& files)` (walks folders; computed in the background, cached per game)
- Modify: `src/app/gameDetailsScreen/GameDetailsScreen.cpp` (Remove uses `uninstallAsync`, button shows "Removing…")
- Test: `tests/DownloadTests.cpp` (installedGames lists a finished install; uninstallAsync reports success and `removing` is true until done; GroupLibrary order; SizeOnDisk of a temp folder)

- [ ] **Step 1–3:** failing tests, implement, pass.
- [ ] **Step 4:** the screen: groups with headers, rows with cover, title, size, folder; A opens the game page, X Remove (confirmation dialog), empty state "Games you download with Plunder show up here."
- [ ] **Step 5:** screenshots; RP5: remove a game from Library, the screen never freezes; commit "UI: Library".

### Task 18: Settings

**Files:**
- Create: `src/app/settingsScreen/SettingsList.cpp/.h` (grouped `ui::ListRow` list with inline controls), rebuild `SettingsScreen.cpp` on it; groups and rows:
  - Interface: Interface size (Auto/Compact/Handheld/TV, "Auto picks X on this screen"), Card size, Cover shape, Theme (opens Themes), Accent colour (theme accent presets), Reduce effects (Auto/On/Off), Screen rotation (Android only), Intro video (on/off)
  - Sources and accounts: Internet Archive, Vimm's Lair
  - Storage: ROM folders, Artwork, Clear cache (shows the cache size)
  - About: version and Check for updates (existing update states), Patch notes
- Modify: `RomFoldersScreen.cpp`, `ThemesScreen.cpp`, `ArchiveLoginScreen.cpp`, `VimmSessionScreen.cpp` onto `ui::ListRow` / `ui::Header` / `ui::Dialog`
- Remove: `src/app/carousel/` once nothing uses it; the Settings tile images under `images/settingsmenu/` that are no longer used

- [ ] **Step 1:** implement; every setting changes immediately (Interface size re-runs `updateLayoutSize`).
- [ ] **Step 2:** screenshots; Trimui build; commit "UI: Settings".

### Task 19: The rest

**Files:**
- Modify: `src/app/artworkScreen/ArtworkScreen.cpp`, `src/app/patchNotesScreen/PatchNotesScreen.cpp`, `src/app/loadingScreen/LoadingScreen.cpp`, `src/app/screenListing/OnscreenKeyboard.cpp`, `FilterForm.cpp`, `SearchBar.cpp`, the download popup in `DownloadsOverlay.cpp`
- Remove: `UiUtils` components no longer called (`DrawHeader`, `DrawHints`, `DrawPanel`, … — grep each; keep the drawing primitives)

- [ ] **Step 1:** convert each; `grep -rn 'GetFont(' src/app` returns nothing (screens use `ui::Font`).
- [ ] **Step 2:** full screenshot matrix of every screen; fix anything clipped or overlapping; commit "UI: remaining screens".

### Task 20: Device checks and release notes

- [ ] **Step 1:** Trimui (CrossMix): every screen, Reduce effects Auto turns on if slow, Compact vs Handheld on its 1280×720 screen, Exit from the menu.
- [ ] **Step 2:** Knulli device: same list.
- [ ] **Step 3:** RP5: Handheld, Portrait (rotation setting), Guide menu, trailers in Wide grid, Library remove, buttons in Retroid mode.
- [ ] **Step 4:** a phone in portrait without a controller: tab bar, edge swipe, touch on every screen.
- [ ] **Step 5:** `CHANGELOG.md` "## Unreleased": the new look, Home, Library, menu, size classes, rotation, grid controls, trailers in wide grids.
- [ ] **Step 6:** commit "Changelog: the new UI"; report to the user; no push or release without approval.
