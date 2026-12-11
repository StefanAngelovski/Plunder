# Part 5: the UI overhaul

Every screen of Plunder rebuilt in the style of the game page, on one shared UI kit,
and made to fit any screen: 640×480 handhelds, the RP5, phones in portrait, and TVs
or a future Windows build used like Steam Big Picture.

Agreed with the user on 2026-12-11, from the mockups on the artifact canvas
("Plunder UI mockups", https://claude.ai/artifact/U5B9D9XHxtKp8LxzuikqYb).

## Why

The user loves the game page ("very sleek") and wants the rest of the app to match:
"extremely modern", inspired by GameHub. Plunder also has to look right on far more
screens than it was laid out for. Today every screen is hand-drawn on a canvas that
is always 720 units tall, so:

- **portrait doesn't fit** (a phone's width clamps to 720 units, and the layout
  overflows);
- **small screens shrink**: on 640×480 everything is drawn at 0.67×, so 15-unit
  text is about 10 px;
- **big screens only magnify**: a 4K TV shows the 720p layout, bigger.

Screens also drift apart: 16 files choose their own font sizes (120 `GetFont` calls)
and draw their own boxes (73 `FillRoundedRect`), so a style change means editing
every screen.

## Goals

1. **One look everywhere:** the game page's style (blurred art backdrop, glass
   panels, accent glow, rounded cards, big type) on every screen.
2. **Fits every screen:** Compact, Handheld, TV and Portrait layouts, chosen
   automatically, overridable in Settings.
3. **Content first:** Home shows games and downloads, not a menu of tiles. The
   menu is out of the way until called up.
4. **A Library:** every game Plunder installed, with art, size and where it is,
   and Remove.
5. **Less code per screen:** screens are built from shared pieces; the codebase
   doesn't grow overall.

## Non-goals (this round)

- New features beyond Library and the grid's size/shape controls (no
  RetroAchievements, no accounts, no store pages).
- A Windows build. The layout must be ready for it (TV class, mouse, keyboard), but
  porting is a later project.
- Trailers on the Trimui / Knulli (no video playback there, as today).
- Changing the download, scraper or art code, beyond what screens read from them.

## Anti-goals

- **A slower Plunder on the Trimui.** Every screen must stay at full frame rate on
  the Trimui Smart Pro / Brick. Blur and glow switch off by themselves on slow
  devices (Reduce effects).
- **A half-converted app in a release.** The overhaul ships only when every screen
  is converted.
- **Hidden ways back.** The menu is hidden, but B always goes back and every screen
  shows its buttons in the hint bar.
- **Breaking the game page.** It is the reference: it moves onto the kit without
  losing anything it does today.

## Approaches

Considered with the user:

- **A. Our own UI kit on Plunder's SDL drawing code. Chosen.** Size classes and
  shared components (header, card, grid, button, panel, hint bar, menu) in
  `src/ui/`, screens rebuilt on them. No new dependencies, same speed as today,
  runs everywhere Plunder runs, controller navigation stays ours. Cost: we write
  the layout maths (columns, wrapping, size classes) ourselves, a few hundred lines
  with unit tests.
- **B. RmlUi (HTML/CSS-style documents on SDL).** Flexbox and media queries for
  free, but a several-MB library cross-compiled for every target, a full rewrite of
  every screen including the game page, slower layout on the Trimui's CPU, and an
  SDL ≥ 2.0.18 requirement the Trimui's stock SDL may not meet. Rejected for size,
  speed and compatibility.
- **C. Web view UI.** Only Android has a browser engine to use. Rejected.

## Decisions made with the user

- **Home A** (content first) over Home B: a hero for one game at the top, then
  "Downloading" and "Recently added on your sites" rows.
- **Font: Plus Jakarta Sans** (OFL), replacing Inter. Material Icons Round stays.
- **Small labels** in soft white, sentence case, weight 600, never tiny grey caps
  ("Plunder 3.2" and "See all" looked bad in the first mockups).
- **The left menu is hidden.** It slides in with the Guide button (Xbox /
  PlayStation / Home button on a controller), and also with Esc on a keyboard and a
  swipe from the left edge on touch screens. Items: Home, Rom Sites, Search,
  Downloads (with count), Library, Artwork, Settings, and Exit at the bottom (the
  Trimui and Knulli need a way out; on Android it closes the app). A Go, B Close.
- **Game grid controls in the grid itself:** card size S / M / L and cover shape
  Portrait / Square / Wide, as a small segmented control in the header. They replace
  the Card Size and Cover Shape tiles in Settings (the same stored settings).
- **No preview panel next to the grid.** The game page is the preview.
- **Wide covers play the trailer** (Android) on the focused card after the focus
  rests on it for about a second; muted, looping, back to the picture when the focus
  moves. Not on the Trimui / Knulli.
- **Portrait on phones:** a bottom tab bar (Home, Sites, Search, Downloads,
  Settings) when no controller is connected; with a controller it hides and the
  Guide menu is used, as in landscape.
- **Library** (requested after the mockups): a screen listing every installed game.

## Calls made while writing this (for the user to check)

- **Rotation on Android:** today the app is locked to landscape (manifest
  `sensorLandscape`, `SDL_HINT_ORIENTATIONS`). It will follow the device's rotation
  and respect the system's rotation lock (`fullUser`), with Settings → Screen
  rotation: Auto / Landscape / Portrait. Auto defaults to Landscape on devices with
  a built-in gamepad (RP5, AYN) and follows the device on phones and tablets.
- **Exit** moves into the menu (it was a Home tile).
- **Patch notes and Check for updates** move to Settings → About.
- **No sort control** in the grid this round (the mockup's "Newest" chip): sites
  list in their own order, and sorting is a feature, not a restyle.
- **Home's hero** falls back to a cover on a blurred backdrop when no game has wide
  art (most console games on the Trimui), and to a "Pick a site" card when nothing
  has been opened yet.

## How it works

### Size classes

The UI is still drawn in *units* and scaled by SDL, but the canvas is no longer
always 720 units tall. A size class picks the canvas and the layout variant:

| Class | When (Auto) | Canvas | Layout |
|---|---|---|---|
| **Compact** | short side < 600 px (640×480, 720×720 handhelds) | 540 units on the short side | 1 hero + 1 row on Home, grid 3–4 columns, smaller paddings |
| **Handheld** | landscape, short side 600–1199 px | 720 units tall | the mockups as drawn (RP5, TSP, phones in landscape) |
| **TV** | short side ≥ 1200 px, Android TV (`UI_MODE_TYPE_TELEVISION`), Windows later | 720 units tall | larger type scale, wider margins, more columns from the extra width |
| **Portrait** | taller than wide | 720 units wide, height from the shape | single column, bottom tab bar, phone mockups |

- The canvas width follows the shape as today (`layoutW = units × w / h`), clamped;
  Portrait swaps the roles of width and height.
- Settings → Interface size: Auto / Compact / Handheld / TV. Auto says what it
  picked ("Auto picks Handheld on this screen").
- The pixel thresholds are starting points, tuned with the screenshot matrix below.
- `ui::Layout` exposes the class, canvas size, margins, type scale and grid metrics.
  Screens read it; they never test pixel sizes themselves.

### The kit (`src/ui/`)

Built on today's `UiUtils` drawing (rounded shapes, nine-patch shadows, glow, icons,
`GetFont`), which stays as the low-level layer.

- **Type scale:** named styles (`Display`, `Title`, `Heading`, `Body`, `Label`,
  `Caption`), each a size and weight in Plus Jakarta Sans, scaled per class. Screens
  use styles, never raw font sizes.
- **Tokens:** spacing steps, corner radii, panel and glass colours, focus ring,
  accent, all from `Theme` (themes keep working; the accent colour is a theme value).
- **Components** (immediate mode, like today's screens: drawn each frame, return
  their rect and register touch targets):
  - `Backdrop`: blurred art or theme gradient behind a screen.
  - `Header`: eyebrow label, title, a right-side pill or controls.
  - `Button` (primary / secondary / danger / icon), `Segmented` control, `Chip`,
    `Pill`, `ProgressBar`.
  - `Card`: cover with title and subtitle, three shapes, focus lift and glow.
  - `Grid` and `Row` (horizontal shelf): lay out cards from `Layout` metrics,
    handle D-pad focus, smooth scrolling and paging callbacks.
  - `ListRow`: icon, text lines and trailing buttons (Downloads, Library, Settings).
  - `Panel` / `Dialog`: confirmations and messages, with title and buttons.
  - `HintBar`: the footer buttons, with the connected controller's glyphs.
  - `Menu`: the Guide-button side menu (overlay on any screen).
  - `TabBar`: the portrait bottom bar.
- **Layout maths** (`ui/LayoutMath`): pure functions, no SDL (columns for a width
  and card size, card size for a shape, row wrapping, text clamping), unit tested.
- **Effects:** blur, glow and shadows go through one switch. Reduce effects turns
  them off; it turns on by itself when frames take too long (average frame time
  over 25 ms for a few seconds) and can be set in Settings.
- **Glyphs:** the hint bar and buttons show A/B/X/Y in the controller's layout:
  Xbox letters and colours, PlayStation shapes, Nintendo letters, from SDL's
  controller type. The handhelds' own pads use their printed labels.

### Input

- Controller, keyboard, touch and mouse all drive every screen, as today
  (`KeyToControllerEvent`, `Touch`).
- Guide button: `SDL_CONTROLLER_BUTTON_GUIDE`. Some Android handhelds send it as
  `KEYCODE_BUTTON_MODE` or keep the Home button for the system; the builder checks
  the RP5 and falls back to Select (Back) opening the menu where Guide never
  arrives.
- Rotation: Android's activity changes to `fullUser` with the Screen rotation
  setting above; SDL's orientation hint follows it; the layout recomputes its size
  class on every resize (already handled by `updateLayoutSize`).
- Android Back gesture and B keep going back. Esc opens the menu only on the
  screens where B can't go back further (Home); elsewhere it stays "back"
  (keyboard users expect Esc = back).

### Screens

Converted one by one; each loses its old drawing code in the same step.

1. **Home (new, replaces the tile carousel as the start screen):**
   - Hero: the most recent active download if any, otherwise the newest game with
     wide art from a recently opened site; Download / Details buttons.
   - "Downloading" row (hidden when nothing downloads), "Recently added on your
     sites" row (newest entries of the user's sites), "Continue browsing"
     (recently opened games, kept in a small JSON list).
   - Greeting, clock and downloads pill in the header; Compact shows the hero and
     one row.
   - First run (nothing opened yet): a "Pick a site" hero that opens Rom Sites.
2. **Menu** (Guide button overlay) and **Portrait tab bar**.
3. **Rom Sites:** site cards with logo, game count and badge; All Sites first.
4. **Consoles:** console tiles with icon and game count.
5. **Game grid** (ListScreen): header with site · count, sort, S/M/L, shape;
   wide-cover trailers (no sort control this round); the page pill shows the page of the focused item (fixes
   "Page 2 of 831" on open).
6. **Game page:** moved onto the kit, unchanged in look and behaviour.
7. **Search** (global): results grouped by console with chips, as in the mockup.
8. **Downloads:** summary line (count, speed, free space), Pause all, rows with
   progress and trailing buttons; "Removing…" / "Pausing…" / "Canceling…" states.
9. **Library (new):** installed games from the download queue's installed list,
   grouped by console, with cover, size on disk, folder, and Remove (with the
   existing confirmation). Removing runs off the UI thread and shows "Removing…"
   (today a removal from the SD card freezes the screen for ~3 s).
10. **Settings:** grouped list (Interface, Sources and accounts, Storage, About:
    version, Check for updates, Patch notes)
    with inline controls (segmented, toggles) instead of a carousel of tiles;
    ROM Folders, Themes, account screens as sub-screens on the same list style.
11. **Artwork, Patch notes, Loading, Onscreen keyboard, Filter form, Sources
    picker:** restyled on the kit.

### Testing

- Unit tests for `LayoutMath` and size-class selection (in `tests/`, run by
  `tests/run.sh`).
- **Screenshot matrix:** the desktop build (demo image, Xvfb) renders chosen screens
  at 640×480, 720×720, 1024×768, 1280×720, 1920×1080, 2560×1440, 3840×2160 and a
  1080×2400 portrait, saved as PNGs to compare by eye; a `PLUNDER_SCREENSHOT`
  switch dumps a frame and quits.
- On devices: the RP5 (Handheld, Portrait with its screen rotated if possible), the
  Trimui (Compact or Handheld, speed check), a phone in portrait.

## Constraints

- C++17, SDL2 / SDL2_ttf / SDL2_image as today; no new libraries. Plus Jakarta Sans
  TTFs and their OFL licence go in `res/`.
- The Trimui build (`make` in the `plunder-build` image) and the Android build must
  keep working after every step.
- Stored settings stay compatible (card size, cover shape, theme, folders).
- No push, merge or release without the user's approval. Starts after the
  `fitgirl` branch is finished.

## Left to the builder

- Exact unit values, thresholds, paddings and type sizes, tuned on the screenshot
  matrix and the devices.
- File split inside `src/ui/` and the order of screens after Home and the menu.
- How "Recently added on your sites" is gathered (catalog order or a site's first
  page) as long as Home never waits on the network: rows fill in as data arrives.
