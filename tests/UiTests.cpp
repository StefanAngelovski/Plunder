// Pure UI maths tests (type scale, later layout). Built and run by tests/run.sh from the repo root.
#include "../src/utils/include/Touch.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include "../src/ui/Type.h"
#include "../src/ui/Layout.h"
#include "../src/ui/Prefs.h"
#include "../src/ui/Effects.h"
#include "../src/ui/Glyphs.h"
#include "../src/ui/LayoutMath.h"
#include "../src/ui/RecentGames.h"
#include "../src/app/homeScreen/HomeModel.h"
#include "../src/app/sitesScreen/SitesModel.h"
#include "../src/app/screenListing/GridModel.h"
#include "../src/ui/InlineTrailerMath.h"
#include "../src/app/gameDetailsScreen/GamePageLayout.h"
#include "../src/app/globalSearch/SearchGroups.h"
#include "../src/ui/Grid.h"
#include "../src/app/settingsScreen/SettingsModel.h"
#include "../src/app/screenListing/KeyboardMath.h"
#include "../src/utils/include/Theme.h"
#include "../src/platform/Platform.h"
#include <sys/stat.h>

// Type.cpp's Font() opens real fonts; the tests only need SpecFor, so stub the loader.
// It records the last request, so ui::Font(style, weight) can be checked.
static int g_fontSize = 0;
static UiUtils::Weight g_fontWeight = UiUtils::Weight::Regular;
namespace UiUtils {
TTF_Font* GetFont(int size, Weight weight) { g_fontSize = size; g_fontWeight = weight; return nullptr; }
}
// Theme.cpp finds config.json through Platform::AppPath: a folder that doesn't exist here.
namespace Platform {
std::string AppPath(const std::string& relative) { return "/tmp/plunder-ui-tests-no-app/" + relative; }
}

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main() {
    using namespace ui;
    using W = UiUtils::Weight;
    CHECK((SpecFor(Style::Body, SizeClass::Handheld) == TextSpec{17, W::Regular}));
    CHECK((SpecFor(Style::Title, SizeClass::Handheld) == TextSpec{44, W::ExtraBold}));
    CHECK((SpecFor(Style::Label, SizeClass::Handheld) == TextSpec{14, W::SemiBold}));
    CHECK((SpecFor(Style::Display, SizeClass::Handheld) == TextSpec{56, W::ExtraBold}));
    CHECK((SpecFor(Style::Heading, SizeClass::Handheld) == TextSpec{24, W::Bold}));
    CHECK((SpecFor(Style::Caption, SizeClass::Handheld) == TextSpec{13, W::Medium}));
    // Headline: the portrait hero's title (between Heading and Title); Subheading: section
    // headings and greetings (between Body and Heading).
    CHECK((SpecFor(Style::Headline, SizeClass::Handheld) == TextSpec{35, W::ExtraBold}));
    CHECK((SpecFor(Style::Subheading, SizeClass::Handheld) == TextSpec{20, W::Bold}));
    CHECK(SpecFor(Style::Headline, SizeClass::Compact).size == 28);
    CHECK(SpecFor(Style::Subheading, SizeClass::Compact).size == 18);
    CHECK(SpecFor(Style::Subheading, SizeClass::TV).size == 24);
    CHECK(SpecFor(Style::Headline, SizeClass::TV).size == 42);
    {
        // The scale stays ordered on every class: each style at least as big as the next.
        const Style order[] = {Style::Display, Style::Title, Style::Headline, Style::Heading, Style::Subheading, Style::Body};
        const SizeClass classes[] = {SizeClass::Compact, SizeClass::Handheld, SizeClass::TV, SizeClass::Portrait};
        for (SizeClass c : classes)
            for (size_t i = 0; i + 1 < sizeof(order) / sizeof(order[0]); ++i)
                CHECK(SpecFor(order[i], c).size > SpecFor(order[i + 1], c).size);
    }
    {
        // Font(style, weight): the style's size on the current class, another weight.
        SetLayout(MakeLayout(SizeClass::Compact, 640, 480));
        Font(Style::Body, W::Bold);
        CHECK(g_fontSize == SpecFor(Style::Body, SizeClass::Compact).size && g_fontWeight == W::Bold);
        SetLayout(MakeLayout(SizeClass::TV, 3840, 2160));
        Font(Style::Heading, W::ExtraBold);
        CHECK(g_fontSize == SpecFor(Style::Heading, SizeClass::TV).size && g_fontWeight == W::ExtraBold);
        Font(Style::Caption);
        CHECK(g_fontSize == SpecFor(Style::Caption, SizeClass::TV).size && g_fontWeight == W::Medium);
        SetLayout(MakeLayout(SizeClass::Handheld, 1280, 720));
    }
    const Style all[] = {Style::Display, Style::Title, Style::Headline, Style::Heading, Style::Subheading,
                         Style::Body, Style::Label, Style::Caption};
    for (Style s : all) {
        const TextSpec h = SpecFor(s, SizeClass::Handheld);
        CHECK(SpecFor(s, SizeClass::TV).size >= h.size * 1.15);
        CHECK(SpecFor(s, SizeClass::Compact).size >= 15);
        CHECK(SpecFor(s, SizeClass::Portrait) == h);
        CHECK(SpecFor(s, SizeClass::Compact).weight == h.weight);
    }

    // --- Size classes and the canvas ---
    auto pick = [](int w, int h, bool tv = false, SizeOverride o = SizeOverride::Auto) { return PickSizeClass(w, h, tv, o); };
    CHECK(pick(640, 480) == SizeClass::Compact);
    CHECK(pick(720, 720) == SizeClass::Compact);
    CHECK(pick(1024, 768) == SizeClass::Handheld);
    CHECK(pick(792, 720) == SizeClass::Compact);       // squarish: w <= 1.1 h (792) and short side <= 800
    CHECK(pick(800, 720) == SizeClass::Handheld);      // just wider than that
    CHECK(pick(1000, 900) == SizeClass::Handheld);     // short side over 800
    CHECK(pick(1280, 720) == SizeClass::Handheld);
    CHECK(pick(1920, 1080) == SizeClass::Handheld);
    CHECK(pick(3840, 2160) == SizeClass::TV);
    // Trimui and Knulli builds and Android phones: Auto is Compact on a landscape screen; a choice, portrait and TV still win.
    CHECK(PickSizeClass(1280, 720, false, SizeOverride::Auto, true) == SizeClass::Compact);
    CHECK(PickSizeClass(1920, 1080, false, SizeOverride::Auto, true) == SizeClass::Compact);
    CHECK(PickSizeClass(1280, 720, false, SizeOverride::Handheld, true) == SizeClass::Handheld);
    CHECK(PickSizeClass(720, 1280, false, SizeOverride::Auto, true) == SizeClass::Portrait);
    CHECK(PickSizeClass(3840, 2160, false, SizeOverride::Auto, true) == SizeClass::TV);
    CHECK(pick(1920, 1080, true) == SizeClass::TV);
    CHECK(pick(1920, 1080, false, SizeOverride::Compact) == SizeClass::Compact);
    CHECK(pick(640, 480, false, SizeOverride::TV) == SizeClass::TV);
    CHECK(pick(1080, 2400) == SizeClass::Portrait);
    CHECK(pick(1080, 2400, true, SizeOverride::Compact) == SizeClass::Portrait);
    CHECK(pick(480, 640, false, SizeOverride::TV) == SizeClass::Portrait);

    auto canvas = [](SizeClass c, int w, int h, int uw, int uh) {
        const Canvas k = CanvasFor(c, w, h);
        return k.unitsW == uw && k.unitsH == uh;
    };
    CHECK(canvas(SizeClass::Compact, 640, 480, 720, 540));
    CHECK(canvas(SizeClass::Compact, 720, 720, 540, 540));
    CHECK(canvas(SizeClass::Handheld, 1920, 1080, 1280, 720));
    CHECK(canvas(SizeClass::TV, 3840, 2160, 1280, 720));
    CHECK(canvas(SizeClass::Portrait, 1080, 2400, 420, 933));
    CHECK(canvas(SizeClass::Handheld, 5000, 1000, 2400, 720));      // ultra-wide: width clamped
    CHECK(canvas(SizeClass::Portrait, 1000, 5000, 420, 1400));      // ultra-tall: height clamped
    CHECK(canvas(SizeClass::Handheld, 720, 720, 720, 720));         // forced Handheld on a square screen
    CHECK(std::abs(CanvasFor(SizeClass::Handheld, 1920, 1080).pxPerUnit - 1.5f) < 1e-4);
    CHECK(std::abs(CanvasFor(SizeClass::Compact, 640, 480).pxPerUnit - 480.f / 540.f) < 1e-4);
    CHECK(std::abs(CanvasFor(SizeClass::Portrait, 1080, 2400).pxPerUnit - 1080.0f / 420.0f) < 1e-4);

    CHECK(MakeLayout(SizeClass::Compact, 640, 480).marginX == 24);
    CHECK(MakeLayout(SizeClass::Handheld, 1280, 720).marginX == 48);
    CHECK(MakeLayout(SizeClass::TV, 3840, 2160).marginX == 72);
    CHECK(MakeLayout(SizeClass::Portrait, 1080, 2400).marginX == 24);
    CHECK(MakeLayout(SizeClass::Compact, 640, 480).canvas.unitsW == 720);

    // --- Desktop zoom (a PC window): browser-like steps; 100% is one unit per pixel (x base) ---
    CHECK(ZoomSteps().front() == 50 && ZoomSteps().back() == 200);
    CHECK(ZoomStep(100, 1) == 110);
    CHECK(ZoomStep(100, -1) == 90);
    CHECK(ZoomStep(200, 1) == 200);
    CHECK(ZoomStep(50, -1) == 50);
    CHECK(ZoomStep(105, 1) == 110);     // off-step values move to the next step their way
    CHECK(ZoomStep(105, -1) == 100);
    CHECK(ZoomStep(105, 0) == 100);     // 0: the nearest step (a tie goes down)
    CHECK(ZoomStep(30, 0) == 50);
    CHECK(ZoomStep(999, 0) == 200);
    CHECK(ZoomIndex(100) == 5 && ZoomSteps()[ZoomIndex(100)] == 100);
    CHECK(ZoomIndex(104) == 5);
    CHECK(std::abs(DesktopBaseScale(1080) - 1.0f) < 1e-4);
    CHECK(std::abs(DesktopBaseScale(1440) - 1.0f) < 1e-4);
    CHECK(std::abs(DesktopBaseScale(2160) - 1.5f) < 1e-4);
    {
        // The first window: 80% of the screen's usable area at 16:9, at least 1280x720 when that fits.
        int w = 0, h = 0;
        DesktopWindowSize(1920, 1040, w, h);   // 1080p with a taskbar
        CHECK(w == 1479 && h == 832);
        DesktopWindowSize(3840, 2100, w, h);   // 4K
        CHECK(w == 2987 && h == 1680);
        DesktopWindowSize(1366, 728, w, h);    // small laptop: 1280x720 doesn't fit, 80% it is
        CHECK(w == 1035 && h == 582);
        DesktopWindowSize(1600, 860, w, h);    // 80% would be under 1280x720: 1280x720
        CHECK(w == 1280 && h == 720);
        DesktopWindowSize(1080, 1860, w, h);   // a portrait screen: limited by its width
        CHECK(w == 864 && h == 486);
        DesktopWindowSize(0, 0, w, h);         // unknown screen
        CHECK(w == 1280 && h == 720);
    }
    CHECK(std::abs(DesktopBaseScale(0) - 1.0f) < 1e-4);
    auto desk = [](int w, int h, float base, int zoom, int uw, int uh) {
        const Canvas k = DesktopCanvas(w, h, base, zoom);
        return k.unitsW == uw && k.unitsH == uh;
    };
    CHECK(desk(1920, 1080, 1.0f, 100, 1920, 1080));
    CHECK(desk(1920, 1160, 1.0f, 100, 1920, 1160));
    CHECK(desk(1920, 1080, 1.0f, 150, 1280, 720));
    CHECK(desk(1280, 720, 1.0f, 50, 2560, 1440));
    CHECK(desk(3840, 2160, 1.5f, 100, 2560, 1440));
    CHECK(desk(800, 450, 1.0f, 100, 960, 540));       // never under 540 units tall: zooms out to fit
    CHECK(std::abs(DesktopCanvas(800, 450, 1.0f, 100).pxPerUnit - 450.0f / 540.0f) < 1e-4);
    CHECK(desk(10000, 1000, 1.0f, 100, 4000, 1000));  // ultra-wide: width clamped
    CHECK(std::abs(DesktopCanvas(1920, 1080, 1.0f, 125).pxPerUnit - 1.25f) < 1e-4);
    {
        const LayoutInfo d = MakeDesktopLayout(1920, 1080, 1.0f, 100);
        CHECK(d.desktop && d.cls == SizeClass::Handheld);
        CHECK(d.canvas.unitsW == 1920 && d.canvas.unitsH == 1080);
        CHECK(d.headerH < MakeLayout(SizeClass::Handheld, 1280, 720).headerH);   // a slimmer header
        CHECK(!MakeLayout(SizeClass::Handheld, 1280, 720).desktop);
        CHECK(MakeDesktopLayout(800, 450, 1.0f, 100).cls == SizeClass::Compact);   // a small window
        CHECK(MakeDesktopLayout(1000, 1600, 1.0f, 100).cls == SizeClass::Portrait); // taller than wide
        CHECK(MakeDesktopLayout(1000, 1600, 1.0f, 100, true).tabBarH == kTabBarHeight);
        // The top bar (the Guide menu's destinations across the top): PC windows in landscape only.
        CHECK(d.topBarH == kTopBarHeight);
        CHECK(MakeDesktopLayout(800, 450, 1.0f, 100).topBarH == kTopBarHeightCompact);
        CHECK(MakeDesktopLayout(1000, 1600, 1.0f, 100).topBarH == 0);
        CHECK(MakeLayout(SizeClass::Handheld, 1280, 720).topBarH == 0);
        CHECK(MakeLayout(SizeClass::TV, 3840, 2160).topBarH == 0);
    }
    {   // The top bar fits what it can: labels and the wordmark, then labels alone, then icons alone.
        // PlanTopBar(width, fixedW, labelledTabsW, iconTabsW, wordmarkW)
        const TopBarPlan wide = PlanTopBar(1920, 500, 900, 300, 120);
        CHECK(wide.labels && wide.wordmark);
        const TopBarPlan mid = PlanTopBar(1450, 500, 900, 300, 120);   // 1520 with the wordmark: drop it
        CHECK(mid.labels && !mid.wordmark);
        const TopBarPlan narrow = PlanTopBar(1000, 500, 900, 300, 120);   // icons, and room for the wordmark
        CHECK(!narrow.labels && narrow.wordmark);
        const TopBarPlan tiny = PlanTopBar(850, 500, 900, 300, 120);
        CHECK(!tiny.labels && !tiny.wordmark);
    }

    {   // The top bar with the keyboard / D-pad: Left / Right step through its slots and stop at the ends.
        CHECK(TopBarStep(0, -1, 8) == 0);
        CHECK(TopBarStep(0, 1, 8) == 1);
        CHECK(TopBarStep(7, 1, 8) == 7);
        CHECK(TopBarStep(-1, 1, 8) == 0);   // nothing focused yet: the first slot
    }
    {   // Pad hints: always on a handheld / TV; on a PC window only with a controller connected.
        CHECK(ShowsPadHints(false, false));
        CHECK(ShowsPadHints(true, true));
        CHECK(!ShowsPadHints(true, false));
    }
    {   // The mouse over a tappable thing: the topmost target under it, and its rect (window units).
        Touch::BeginFrame();
        Touch::AddItem(SDL_Rect{0, 0, 200, 100}, 1);
        Touch::SetOriginY(60);   // a screen under the top bar
        Touch::AddItem(SDL_Rect{10, 10, 50, 50}, 2);
        Touch::SetOriginY(0);
        SDL_Rect at{0, 0, 0, 0};
        CHECK(Touch::HoverAt(20, 80, at) && at.x == 10 && at.y == 70 && at.w == 50);
        CHECK(Touch::HoverAt(150, 20, at) && at.x == 0 && at.y == 0);
        CHECK(!Touch::HoverAt(500, 500, at));
        Touch::HitTest(5, 5);
        CHECK(Touch::HoverAt(20, 80, at) && Touch::LastTap().x == 5);   // hovering isn't a tap
        Touch::BeginFrame();
    }

    // Layout() is the single source of the current class; Font() follows it.
    CHECK(Layout().cls == SizeClass::Handheld);
    SetLayout(MakeLayout(SizeClass::TV, 3840, 2160));
    CHECK(Layout().cls == SizeClass::TV);
    CHECK(Layout().canvas.unitsW == 1280);

    // --- Prefs ---
    char tmpl[] = "/tmp/plunder_prefs_XXXXXX";
    const int fd = mkstemp(tmpl);
    close(fd);
    const std::string path = tmpl;
    {
        Prefs p;
        CHECK(p.Load(path + ".missing"));   // a missing file is fine: all Auto
        CHECK(p.sizeOverride() == SizeOverride::Auto);
        CHECK(p.reduceEffects() == Tristate::Auto);
        CHECK(p.rotation() == Rotation::Landscape);   // landscape unless chosen
        CHECK(p.zoom() == 100);
    }
    {
        std::ofstream(path) << "{\"rom_folders\": {\"GBA\": \"/x\"}, \"other\": 7}";
        Prefs p;
        p.setSizeOverride(SizeOverride::TV);
        p.setReduceEffects(Tristate::On);
        p.setRotation(Rotation::Portrait);
        CHECK(p.Save(path));
        Prefs q;
        CHECK(q.Load(path));
        CHECK(q.sizeOverride() == SizeOverride::TV);
        CHECK(q.reduceEffects() == Tristate::On);
        CHECK(q.rotation() == Rotation::Portrait);
        CHECK(q.zoom() == 100);
        q.setZoom(125);
        CHECK(q.Save(path));
        Prefs z;
        CHECK(z.Load(path) && z.zoom() == 125);
        p.setSizeOverride(SizeOverride::Compact);
        p.setReduceEffects(Tristate::Off);
        p.setRotation(Rotation::Landscape);
        CHECK(p.Save(path));
        Prefs r;
        r.Load(path);
        CHECK(r.sizeOverride() == SizeOverride::Compact);
        CHECK(r.reduceEffects() == Tristate::Off);
        CHECK(r.rotation() == Rotation::Landscape);
        std::ifstream in(path);
        std::stringstream ss;
        ss << in.rdbuf();
        CHECK(ss.str().find("rom_folders") != std::string::npos);   // unknown keys survive a Save
        CHECK(ss.str().find("\"other\"") != std::string::npos);
    }
    {
        std::ofstream(path) << "{\"ui_size\": \"huge\", \"reduce_effects\": 5, \"rotation\": \"sideways\", \"ui_zoom\": 333}";
        Prefs p;
        CHECK(p.Load(path));
        CHECK(p.sizeOverride() == SizeOverride::Auto);
        CHECK(p.reduceEffects() == Tristate::Auto);
        CHECK(p.rotation() == Rotation::Landscape);   // the old key's Auto is now Landscape
        CHECK(p.zoom() == 200);   // snapped to a step
    }
    {
        // The old "rotation" key: only a Portrait choice carries over; the new key wins.
        std::ofstream(path) << "{\"rotation\": \"portrait\"}";
        Prefs p;
        CHECK(p.Load(path));
        CHECK(p.rotation() == Rotation::Portrait);
        std::ofstream(path) << "{\"rotation\": \"auto\"}";
        CHECK(p.Load(path));
        CHECK(p.rotation() == Rotation::Landscape);
        std::ofstream(path) << "{\"rotation\": \"portrait\", \"screen_rotation\": \"auto\"}";
        CHECK(p.Load(path));
        CHECK(p.rotation() == Rotation::Auto);
        std::ofstream(path) << "{\"screen_rotation\": \"sideways\"}";
        CHECK(p.Load(path));
        CHECK(p.rotation() == Rotation::Landscape);
    }
    {
        // A config.json that doesn't parse is left byte-identical by Save.
        const std::string junk = "{\"rom_folders\": {\"GBA\": ";
        std::ofstream(path) << junk;
        Prefs p;
        p.setSizeOverride(SizeOverride::TV);
        CHECK(!p.Save(path));
        std::ifstream in(path);
        std::stringstream ss;
        ss << in.rdbuf();
        CHECK(ss.str() == junk);
        CHECK(access((path + ".tmp").c_str(), F_OK) != 0);
    }
    unlink(path.c_str());

    {
        FrameMonitor m;
        for (int i = 0; i < 120; ++i) m.add(16.0f);
        CHECK(!m.slow());
        FrameMonitor m2;
        for (int i = 0; i < 119; ++i) m2.add(30.0f);
        CHECK(!m2.slow());   // not enough frames yet
        m2.add(30.0f);
        CHECK(m2.slow());
        for (int i = 0; i < 120; ++i) m2.add(16.0f);
        CHECK(m2.slow());    // stays slow once tripped
        m2.reset();
        CHECK(!m2.slow());
        for (int i = 0; i < 120; ++i) m2.add(16.0f);
        CHECK(!m2.slow());
        FrameMonitor m3;     // one old spike rolls out of the window
        m3.add(500.0f);
        for (int i = 0; i < 130; ++i) m3.add(16.0f);
        CHECK(!m3.slow());
    }
    {
        FrameMonitor w;      // warm-up frames are ignored
        w.skipNext(60);
        for (int i = 0; i < 60; ++i) w.add(400.0f);
        for (int i = 0; i < 120; ++i) w.add(16.0f);
        CHECK(!w.slow());
        w.skipNext(5);
        for (int i = 0; i < 5; ++i) w.add(400.0f);
        CHECK(!w.slow());
    }
    {
        Prefs& p = Prefs::Instance();
        p.setReduceEffects(Tristate::On);
        CHECK(!EffectsOn());
        p.setReduceEffects(Tristate::Off);
        CHECK(EffectsOn());
        p.setReduceEffects(Tristate::Auto);
        CHECK(EffectsOn());
        for (int i = 0; i < 120; ++i) EffectsFrameMonitor().add(40.0f);
        CHECK(!EffectsOn());
        p.setReduceEffects(Tristate::Off);
        CHECK(EffectsOn());   // the user's Off wins over a slow monitor
        EffectsFrameMonitor().reset();
        p.setReduceEffects(Tristate::Auto);
    }

    {
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_PS4, false) == PadStyle::PlayStation);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_PS5, false) == PadStyle::PlayStation);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_XBOX360, false) == PadStyle::Xbox);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_XBOXONE, false) == PadStyle::Xbox);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO, false) == PadStyle::Nintendo);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_UNKNOWN, true) == PadStyle::Nintendo);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_VIRTUAL, true) == PadStyle::Nintendo);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_UNKNOWN, false) == PadStyle::Generic);
        CHECK(PadStyleFor(SDL_CONTROLLER_TYPE_PS4, true) == PadStyle::PlayStation);   // a known type wins over built-in
        Glyph a = GlyphFor(PadStyle::PlayStation, "A");
        CHECK(a.icon == kGlyphCross);
        CHECK(GlyphFor(PadStyle::PlayStation, "B").icon == kGlyphCircle);
        CHECK(GlyphFor(PadStyle::PlayStation, "X").icon == kGlyphSquare);
        CHECK(GlyphFor(PadStyle::PlayStation, "Y").icon == kGlyphTriangle);
        Glyph xb = GlyphFor(PadStyle::Xbox, "B");
        CHECK(xb.text == "B" && xb.icon == kGlyphNone && xb.fill.r > 200 && xb.fill.g < 100 && xb.fill.b < 100);
        CHECK(GlyphFor(PadStyle::Xbox, "A").fill.g > 150 && GlyphFor(PadStyle::Xbox, "A").fill.r < 100);
        Glyph n = GlyphFor(PadStyle::Nintendo, "A");
        CHECK(n.text == "A" && n.fill.r == 226 && n.fill.g == 84 && n.fill.b == 80);
        CHECK(GlyphFor(PadStyle::Generic, "Y").text == "Y");
        CHECK(GlyphFor(PadStyle::Generic, "DPAD").fill.a == 0);
        CHECK(GlyphFor(PadStyle::Nintendo, "LR").text == "L / R");
        CHECK(GlyphFor(PadStyle::Nintendo, "MENU").text == "MENU");
        CHECK(GlyphFor(PadStyle::Nintendo, "L").text == "L");
        SetPadStyle(PadStyle::Xbox);
        CHECK(CurrentPadStyle() == PadStyle::Xbox);
        SetPadStyle(PadStyle::Nintendo);
    }

    {   // Grid metrics: today's 6 columns on a 16:9 handheld, per size class
        using Art::CoverShape; using Art::CardSize;
        CHECK(GridFor(1184, CoverShape::Portrait, CardSize::Small, SizeClass::Handheld).columns == 6);
        // Compact (Ruling R21): no "one column fewer". Its canvas is 540 units tall, not 720, so the
        // cards' narrowest widths shrink with it (x 3/4): cards as big on the screen as on a handheld.
        // 640x480 (672 units of content): 4 / 3 / 3 columns; a 960x544 16:9 screen (907): 6 / 5 / 4, as on Handheld.
        CHECK(GridFor(672, CoverShape::Wide, CardSize::Small, SizeClass::Compact).columns == 4);
        CHECK(GridFor(672, CoverShape::Wide, CardSize::Medium, SizeClass::Compact).columns == 3);
        CHECK(GridFor(672, CoverShape::Portrait, CardSize::Big, SizeClass::Compact).columns == 3);
        CHECK(GridFor(907, CoverShape::Square, CardSize::Small, SizeClass::Compact).columns == 6);
        CHECK(GridFor(907, CoverShape::Square, CardSize::Medium, SizeClass::Compact).columns == 5);
        CHECK(GridFor(907, CoverShape::Square, CardSize::Big, SizeClass::Compact).columns == 4);
        CHECK(GridFor(1184, CoverShape::Portrait, CardSize::Small, SizeClass::TV).columns == 7);
        CHECK(GridFor(372, CoverShape::Wide, CardSize::Big, SizeClass::Portrait).columns == 2);
        CHECK(GridFor(372, CoverShape::Wide, CardSize::Medium, SizeClass::Portrait).columns == 3);
        CHECK(GridFor(372, CoverShape::Wide, CardSize::Small, SizeClass::Portrait).columns == 4);
        CHECK(GridFor(300, CoverShape::Wide, CardSize::Big, SizeClass::Compact).columns == 2);   // never below 2
        for (SizeClass c : {SizeClass::Compact, SizeClass::Handheld, SizeClass::TV, SizeClass::Portrait})
            for (CoverShape sh : {CoverShape::Wide, CoverShape::Square, CoverShape::Portrait}) {
                GridMetrics g = GridFor(c == SizeClass::Portrait ? 372 : 1184, sh, CardSize::Medium, c);
                CHECK(g.columns * g.cardW + (g.columns - 1) * g.gap <= (c == SizeClass::Portrait ? 372 : 1184));
                CHECK(g.cardH == g.artH + 16 + 58 && g.artH > 0 && g.cardW > 16);
            }
        GridMetrics sq = GridFor(1184, CoverShape::Square, CardSize::Small, SizeClass::TV);   // 7 columns: recomputed
        CHECK(sq.artH == sq.cardW - 16);
    }
    {   // Focus moves
        CHECK(MoveFocus(3, 10, 4, Dir::Right) == 3);       // row end: stays
        CHECK(MoveFocus(1, 10, 4, Dir::Right) == 2);
        CHECK(MoveFocus(9, 10, 4, Dir::Right) == 9);       // last item
        CHECK(MoveFocus(4, 10, 4, Dir::Left) == 4);        // row start: stays
        CHECK(MoveFocus(5, 10, 4, Dir::Left) == 4);
        CHECK(MoveFocus(2, 10, 4, Dir::Up) == -1);         // leave upward
        CHECK(MoveFocus(6, 10, 4, Dir::Up) == 2);
        CHECK(MoveFocus(1, 10, 4, Dir::Down) == 5);
        CHECK(MoveFocus(7, 10, 4, Dir::Down) == 9);        // partial last row: clamp to last item
        CHECK(MoveFocus(9, 10, 4, Dir::Down) == 10);       // last row: needs next page
        CHECK(MoveFocus(5, 8, 4, Dir::Down) == 8);         // full last row
        CHECK(MoveFocus(0, 0, 4, Dir::Down) == 0);
        CHECK(PageOf(25, 10, 1) == 3);
        CHECK(PageOf(0, 10, 1) == 1);
        CHECK(PageOf(9, 10, 1) == 1);
        CHECK(PageOf(10, 10, 1) == 2);
        CHECK(PageOf(5, 10, 4) == 4);
        CHECK(PageOf(5, 0, 1) == 1);
    }

    {   // Art::LayoutFor is unchanged by the LayoutForColumns refactor (values from d6aa699)
        using Art::CoverShape; using Art::CardSize; using Art::LayoutFor;
        auto same = [](Art::GridLayout g, int c, int w, int h, int a) { return g.columns == c && g.cardW == w && g.cardH == h && g.artH == a; };
        CHECK(same(LayoutFor(CoverShape::Wide, CardSize::Big, 1184, 24), 4, 278, 254, 180));
        CHECK(same(LayoutFor(CoverShape::Square, CardSize::Medium, 1184, 24), 5, 217, 275, 201));
        CHECK(same(LayoutFor(CoverShape::Portrait, CardSize::Small, 1184, 24), 6, 177, 316, 242));
        CHECK(same(LayoutFor(CoverShape::Portrait, CardSize::Big, 1184, 24), 4, 278, 467, 393));
        CHECK(same(LayoutFor(CoverShape::Wide, CardSize::Small, 672, 24), 3, 208, 206, 132));
        CHECK(same(LayoutFor(CoverShape::Square, CardSize::Big, 672, 24), 2, 324, 382, 308));
    }
    {   // Focus clamping
        CHECK(ClampFocus(5, 0) == 0);
        CHECK(ClampFocus(-3, 10) == 0);
        CHECK(ClampFocus(25, 10) == 9);       // a shrinking count
        CHECK(ClampFocus(3, 10) == 3);
        CHECK(MoveFocus(7, 2, 4, Dir::Down) == 2);    // count < columns: one short row
        CHECK(MoveFocus(1, 2, 4, Dir::Right) == 1);
        CHECK(MoveFocus(1, 2, 4, Dir::Left) == 0);
        CHECK(MoveFocus(5, 3, 4, Dir::Up) == -1);     // stale index past the end is clamped first
    }
    {   // Scroll that keeps an item in view
        // 3 columns, 400-high cards + 16 gap, 5 rows, view 700: focused 25 of 30 is in row 8 of 10
        const int step = 416, view = 700, lift = 8;
        const float maxS = 10 * step - 16 + 2 * lift - view;
        float s = CenterScroll(lift + 8 * step, 400, view, maxS);
        CHECK(s >= 0 && s <= maxS);
        CHECK(lift + 8 * step >= s && lift + 8 * step + 400 <= s + view);   // row 8 is fully in view
        CHECK(CenterScroll(lift, 400, view, maxS) == 0);                    // near the top: clamped
        CHECK(CenterScroll(1e6f, 400, view, maxS) == maxS);
        CHECK(CenterScroll(100, 400, 700, 0) == 0);                         // fits: no scroll
        CHECK(RevealScroll(100, 50, 300, 10, 0, 1000) == 0);                // already visible
        CHECK(RevealScroll(500, 50, 300, 10, 0, 1000) == 260);              // reveal to the right with a peek
        CHECK(RevealScroll(100, 50, 300, 10, 400, 1000) == 90);             // reveal to the left
        CHECK(RevealScroll(900, 50, 300, 10, 0, 600) == 600);               // clamped
        // Drag focus-follow: 4 columns, 10 rows, step 200 (cards 184 + gap 16), view 500
        CHECK(FollowFocus(5, 40, 4, 0, 200, 500, 16, 0) == 5);              // row 1 visible at the top
        CHECK(FollowFocus(0, 40, 4, 600, 200, 500, 16, 0) == 12);           // scrolled to row 3: row 0 -> first fully seen row
        CHECK(FollowFocus(39, 40, 4, 0, 200, 500, 16, 0) == 7);             // last row off the bottom -> last visible row (1), same column
        CHECK(FollowFocus(2, 0, 4, 0, 200, 500, 16, 0) == 0);               // empty
        // A flick let go: the row glides on (against the finger: + vx = toward the start), clamped.
        CHECK(FlingTarget(500, -1000, 2000) > 500);                         // finger moving left: further right
        CHECK(FlingTarget(500, 1000, 2000) < 500);
        CHECK(FlingTarget(500, -1000, 2000) - 500 == 500 - FlingTarget(500, 1000, 2000));
        CHECK(FlingTarget(500, 0, 2000) == 500);                            // lifted after stopping: stays
        CHECK(FlingTarget(1900, -9000, 2000) == 2000 && FlingTarget(100, 9000, 2000) == 0);
        CHECK(FollowFocus(9, 10, 4, 400, 200, 500, 16, 0) == 9);            // last (short) row stays put
        CHECK(FollowFocus(0, 10, 4, 400, 200, 500, 16, 0) == 8);            // short-row clamp: lands on the existing item
        CHECK(FollowFocus(19, 20, 1, 0, 150, 400, 10, 0) <= 2);             // a row view: moved to the last visible item
    }

    {   // Guide menu: left-edge swipe and focus movement
        CHECK(IsEdgeSwipe(0, 60));                 // from the very edge, 60 units right
        CHECK(IsEdgeSwipe(16, 76));                // edge zone is 16 units
        CHECK(!IsEdgeSwipe(17, 200));              // started too far in
        CHECK(!IsEdgeSwipe(5, 64));                // not far enough (59 units)
        CHECK(!IsEdgeSwipe(5, -40));               // leftwards
        CHECK(!IsEdgeSwipe(-1, 100));              // outside the canvas
        CHECK(InEdgeZone(0) && InEdgeZone(16) && !InEdgeZone(17) && !InEdgeZone(-1));
        NavToken nav;
        const unsigned a = nav.current();
        CHECK(!nav.stale(a));                      // nothing cleared since the load began
        nav.bump();                                // the menu cleared the stack
        CHECK(nav.stale(a));                       // that load's result is dropped
        const unsigned b = nav.current();
        CHECK(!nav.stale(b) && nav.stale(a));      // a load begun after the clear is kept
        CHECK(MenuStep(0, 7, 1) == 1);
        CHECK(MenuStep(6, 7, 1) == 0);             // wraps down
        CHECK(MenuStep(0, 7, -1) == 6);            // wraps up
        CHECK(MenuStep(3, 0, 1) == 0);             // no items
        CHECK(MenuStep(9, 7, 1) == 0);             // stale index is clamped first
    }

    // --- Rotation and the portrait tab bar ---
    {
        CHECK(RequestedRotation(Rotation::Auto, true) == Rotation::Landscape);    // a handheld stays landscape
        CHECK(RequestedRotation(Rotation::Auto, false) == Rotation::Auto);        // a phone follows the device
        CHECK(RequestedRotation(Rotation::Portrait, true) == Rotation::Portrait); // an explicit choice wins
        CHECK(RequestedRotation(Rotation::Landscape, false) == Rotation::Landscape);
        // The screenshot viewer turns a portrait screen landscape, and turns it back when it closes.
        CHECK(ViewerRotation(true, false, true) == ViewerTurn::ToLandscape);
        CHECK(ViewerRotation(true, false, false) == ViewerTurn::None);      // already landscape
        CHECK(ViewerRotation(true, true, false) == ViewerTurn::None);       // turned already
        CHECK(ViewerRotation(false, true, false) == ViewerTurn::Restore);   // closed
        CHECK(ViewerRotation(false, false, true) == ViewerTurn::None);
        CHECK(TabBarVisible(SizeClass::Portrait, false));
        CHECK(!TabBarVisible(SizeClass::Portrait, true));                         // hidden with a controller
        CHECK(!TabBarVisible(SizeClass::Handheld, false) && !TabBarVisible(SizeClass::Compact, false) && !TabBarVisible(SizeClass::TV, false));
        const LayoutInfo plain = MakeLayout(SizeClass::Portrait, 1080, 2400);
        const LayoutInfo tabs = MakeLayout(SizeClass::Portrait, 1080, 2400, true);
        CHECK(plain.tabBarH == 0 && tabs.tabBarH == kTabBarHeight);
        // Screens lay out above the bar; with it (no controller) there are no hints, so no hint line.
        CHECK(tabs.footerH == kTabBarHeight + tabs.gap / 2);
        CHECK(tabs.footerH < plain.footerH + kTabBarHeight);
        CHECK(MakeLayout(SizeClass::Handheld, 1280, 720, true).tabBarH == 0);     // only portrait has one
        CHECK(MakeLayout(SizeClass::Handheld, 1280, 720, true).footerH == MakeLayout(SizeClass::Handheld, 1280, 720).footerH);
    }

    // --- Home: the hero and rows, and the recently opened games ---
    {
        using Downloads::Entry;
        using Downloads::State;
        auto entry = [](const std::string& url, State s) { Entry e; e.gameUrl = url; e.title = url; e.state = s; return e; };
        auto recentGame = [](const std::string& url, long long at) { RecentGame g; g.gameUrl = url; g.title = url; g.site = "Hexrom"; g.openedAt = at; return g; };
        ListItem added;
        added.label = "New game";
        added.downloadUrl = "https://site/new";

        // An active download is the hero (over recents); paused and finished ones never are.
        const std::vector<Entry> queue = {entry("paused", State::Paused), entry("done", State::Done), entry("queued", State::Queued),
                                          entry("downloading", State::Downloading)};
        const std::vector<RecentGame> recents = {recentGame("r2", 200), recentGame("r1", 100)};
        HomeModel m = BuildHome(queue, recents, {added});
        CHECK(m.heroKind == HomeModel::HeroKind::Download);
        CHECK(m.heroDownload.gameUrl == "downloading");                 // downloading beats queued
        // The queued and the paused one (not the hero, not the finished one), active first.
        CHECK(m.downloading.size() == 2 && m.downloading[0].gameUrl == "queued" && m.downloading[1].gameUrl == "paused");
        CHECK(m.recentlyAdded.size() == 1 && m.recentlyAdded[0].downloadUrl == "https://site/new");
        CHECK(m.continueBrowsing.size() == 2);                          // the hero isn't a recent: all of them
        CHECK(BuildHome({entry("q", State::Queued)}, {}, {}).heroKind == HomeModel::HeroKind::Download);

        // No active download, some recents: the newest recent is the hero, the rest continue.
        m = BuildHome({entry("paused", State::Paused), entry("done", State::Done)}, recents, {});
        CHECK(m.heroKind == HomeModel::HeroKind::Recent);
        CHECK(m.heroRecent.gameUrl == "r2");
        CHECK(m.continueBrowsing.size() == 1 && m.continueBrowsing[0].gameUrl == "r1");
        CHECK(m.downloading.size() == 1 && m.downloading[0].gameUrl == "paused");
        CHECK(BuildHome({}, {recentGame("old", 1), recentGame("new", 9)}, {}).heroRecent.gameUrl == "new");   // newest by time

        // Nothing at all: Pick a site, every row empty.
        m = BuildHome({}, {}, {});
        CHECK(m.heroKind == HomeModel::HeroKind::PickSite);
        CHECK(m.downloading.empty() && m.recentlyAdded.empty() && m.continueBrowsing.empty());
        CHECK(BuildHome({entry("done", State::Done), entry("c", State::Canceled)}, {}, {}).heroKind == HomeModel::HeroKind::PickSite);

        // RecentGames: deduped by URL, newest first, at most 20, through a file and back.
        RecentGames rg;
        rg.add(recentGame("a", 1));
        rg.add(recentGame("b", 2));
        rg.add(recentGame("a", 3));                                     // opened again: moves to the front, once
        CHECK(rg.all().size() == 2 && rg.all()[0].gameUrl == "a" && rg.all()[0].openedAt == 3 && rg.all()[1].gameUrl == "b");
        rg.add(recentGame("", 4));                                      // no URL: ignored
        CHECK(rg.all().size() == 2);
        for (int i = 0; i < 30; ++i) rg.add(recentGame("g" + std::to_string(i), 10 + i));
        CHECK(rg.all().size() == RecentGames::kMax && RecentGames::kMax == 20);
        CHECK(!rg.all().empty() && rg.all().front().gameUrl == "g29" && rg.all().back().gameUrl == "g10");   // the oldest fell off
        RecentGame full = recentGame("https://hexrom.com/x", 1765500000);
        full.title = "Pok\xC3\xA9mon \"Fire\" Red";
        full.coverUrl = "https://hexrom.com/x.webp";
        full.consoleName = "GBA ROMs (1963)";
        rg.add(full);
        // The game page's wide art, saved for Home's banner: set on that game only, kept when it is opened again.
        const unsigned rev = rg.revision();
        CHECK(rg.setHero("https://hexrom.com/x", "https://cdn/hero.jpg"));
        CHECK(rg.revision() != rev);
        CHECK(!rg.setHero("https://hexrom.com/x", "https://cdn/hero.jpg"));   // unchanged
        CHECK(!rg.setHero("https://nowhere", "https://cdn/other.jpg"));       // not in the list
        CHECK(!rg.setHero("https://hexrom.com/x", ""));                        // nothing found: keeps what it had
        CHECK(rg.all().front().heroUrl == "https://cdn/hero.jpg" && rg.all()[1].heroUrl.empty());
        rg.add(full);   // opened again (the new entry has no hero yet)
        CHECK(rg.all().front().heroUrl == "https://cdn/hero.jpg");
        char dir[] = "/tmp/plunder-ui-tests-XXXXXX";
        CHECK(mkdtemp(dir) != nullptr);
        const std::string path = std::string(dir) + "/recent.json";
        CHECK(rg.save(path));
        RecentGames back;
        back.load(path);
        CHECK(back.all().size() == rg.all().size());
        bool same = back.all().size() == rg.all().size();
        for (size_t i = 0; same && i < back.all().size(); ++i) {
            const RecentGame &x = back.all()[i], &y = rg.all()[i];
            same = x.gameUrl == y.gameUrl && x.title == y.title && x.site == y.site && x.coverUrl == y.coverUrl &&
                   x.consoleName == y.consoleName && x.openedAt == y.openedAt && x.heroUrl == y.heroUrl;
        }
        CHECK(same && back.all().front().heroUrl == "https://cdn/hero.jpg");
        // Home's banner art from what the game page found: Steam's wide art (the one that loaded), else the
        // gameplay screenshot, else the title screen.
        CHECK(GamePage::BannerArt("https://h", "https://s", "https://t") == "https://h");
        CHECK(GamePage::BannerArt("", "https://s", "https://t") == "https://s");
        CHECK(GamePage::BannerArt("", "", "https://t") == "https://t");
        CHECK(GamePage::BannerArt("", "", "").empty());
        // A file listed oldest first, with a duplicate: loaded newest first, once.
        {
            std::ofstream f(path);
            f << R"({"version":1,"games":[{"gameUrl":"u1","title":"One","openedAt":5},{"gameUrl":"u2","title":"Two","openedAt":9},)"
              << R"({"gameUrl":"u1","title":"One again","openedAt":7},{"gameUrl":"u3","coverUrl":"@DIR@/c.png","openedAt":1}]})";
        }
        back.load(path, "/fx");
        CHECK(back.all().size() == 3 && back.all()[0].gameUrl == "u2" && back.all()[1].gameUrl == "u1" && back.all()[1].openedAt == 7);
        CHECK(back.all().size() == 3 && back.all()[2].coverUrl == "/fx/c.png");
        { std::ofstream f(path); f << "not json"; }
        back.load(path);
        CHECK(back.all().empty());                                      // broken file: empty, no crash
        back.load(std::string(dir) + "/missing.json");
        CHECK(back.all().empty());
        std::remove(path.c_str());
        rmdir(dir);
    }

    // --- Rom Sites and Consoles text and layout ---
    {
        using namespace SitesModel;
        // The sites last used come first, newest first; the rest keep the registry's order.
        {
            using V = std::vector<std::string>;
            V recent;
            recent = UseSite(recent, "Vimm");
            recent = UseSite(recent, "Hexrom");
            recent = UseSite(recent, "Vimm");            // used again: back to the front, once
            CHECK((recent == V{"Vimm", "Hexrom"}));
            CHECK((UseSite(recent, "") == recent));     // no id: unchanged
            const V ids{"Hexrom", "Myrient", "Vimm", "Archive"};
            CHECK((OrderByRecent(ids, recent) == std::vector<size_t>{2, 0, 1, 3}));
            CHECK((OrderByRecent(ids, {}) == std::vector<size_t>{0, 1, 2, 3}));
            CHECK((OrderByRecent(ids, V{"Gone", "Archive"}) == std::vector<size_t>{3, 0, 1, 2}));   // unknown ids skipped
            // Pinned entries ("All games") stay on top, the rest reorder under them.
            CHECK((OrderByRecent(ids, V{"Archive"}, 1) == std::vector<size_t>{0, 3, 1, 2}));
            CHECK((OrderByRecent(ids, V{"Hexrom", "Vimm"}, 1) == std::vector<size_t>{0, 2, 1, 3}));
            // Consoles: one key per site and console, the game count left out (it changes).
            CHECK(ConsoleRecentKey("Hexrom", "GBA ROMs (1200)") == "Hexrom|GBA ROMs");
            CHECK(ConsoleRecentKey("Hexrom", "GBA ROMs (1300)") == ConsoleRecentKey("Hexrom", "GBA ROMs"));
            CHECK(ConsoleRecentKey("Vimm", "GBA ROMs") != ConsoleRecentKey("Hexrom", "GBA ROMs"));
            // A cap: the oldest fall off.
            CHECK((UseSite(V{"a", "b", "c"}, "d", 3) == V{"d", "a", "b"}));
        }
        CHECK(FormatCount(0) == "0" && FormatCount(999) == "999" && FormatCount(1000) == "1,000");
        CHECK(FormatCount(97684) == "97,684" && FormatCount(1234567) == "1,234,567");
        CHECK(ToCount("2431") == 2431 && ToCount("") == 0 && ToCount("12a") == 0);
        CHECK(ConsolesText(1) == "1 console" && ConsolesText(41) == "41 consoles");
        CHECK(GamesText(1) == "1 game" && GamesText(2431) == "2,431 games");
        CHECK(SiteLine("Hexrom", 41, 38210) == "41 consoles \xC2\xB7 38,210 games");
        CHECK(SiteLine("Hexrom", 41, 0) == "41 consoles");
        CHECK(SiteLine("FitGirl", 0, 0) == "Windows game repacks");   // the site's id, not its name
        CHECK(SiteLine("1337x", 0, 0) == "Game torrents");
        CHECK(!SiteLine("Vimm's Lair", 0, 0).empty());
        CHECK(SiteLine("Steam", 0, 0) == "PC store \xC2\xB7 your games and the whole store");   // a middle dot, once encoded
        CHECK(SiteLine("EA", 0, 0) == "PC store \xC2\xB7 your games");
        CHECK(SitesEyebrow(6, 97684) == "6 sites \xC2\xB7 97,684 games" && SitesEyebrow(1, 0) == "1 site");
        CHECK(ConsoleTileLine("2431") == "2,431 games" && ConsoleTileLine("") == "" && ConsoleTileLine("1") == "1 game");
        CHECK(ConsolesEyebrow("Hexrom", 41) == "Hexrom \xC2\xB7 41 consoles" && ConsolesEyebrow("Hexrom", 0) == "Hexrom");
        // A label's trailing "(123)", and a site's totals from its console labels.
        {
            std::string n, c;
            SplitCount("GBA ROMs (1,200)", n, c);
            CHECK(n == "GBA ROMs (1,200)" && c.empty());       // not just digits: left alone
            SplitCount("GBA ROMs (1200)", n, c);
            CHECK(n == "GBA ROMs" && c == "1200");
            SplitCount("Switch", n, c);
            CHECK(n == "Switch" && c.empty());
            const ConsoleTotals t = TotalsOf({"GBA ROMs (1200)", "SNES (300)", "No count"});
            CHECK(t.consoles == 3 && t.games == 1500);
            CHECK(TotalsOf({}).consoles == 0 && TotalsOf({}).games == 0);
            ConsoleTotals g = TotalsOf({"A (2)", "B (3)"});
            CHECK(g.consoles == 2 && g.games == 5);
        }
        // Console search: by name, initials, folder key and the full name behind a short label.
        CHECK(ConsoleMatches("game boy", "Game Boy Advance", "GBA"));
        CHECK(ConsoleMatches("gba", "Game Boy Advance", "GBA"));
        CHECK(ConsoleMatches("snes", "Super Nintendo", "SFC"));
        CHECK(ConsoleMatches("n64", "Nintendo 64", "N64"));
        CHECK(ConsoleMatches("advance", "GBA ROMs", "GBA"));        // the full name from the console list
        CHECK(ConsoleMatches("", "Anything", ""));
        CHECK(!ConsoleMatches("dreamcast", "Game Boy Advance", "GBA"));
        CHECK(!ConsoleMatches("zzz", "Switch", ""));
        // The mockups: 4 console columns and 3 site columns on a 1280-unit handheld.
        CHECK(ConsolesGridFor(1184, SizeClass::Handheld).columns == 4);
        CHECK(SitesLayoutFor(1184, SizeClass::Handheld).grid.columns == 3);
        CHECK(ConsolesGridFor(672, SizeClass::Compact).columns == 2);
        CHECK(ConsolesGridFor(372, SizeClass::Portrait).columns == 1 && SitesLayoutFor(372, SizeClass::Portrait).grid.columns == 1);
        const SizeClass classes[] = {SizeClass::Compact, SizeClass::Handheld, SizeClass::TV, SizeClass::Portrait};
        for (SizeClass c : classes) {
            for (int w : {300, 372, 672, 1136, 1184, 2000}) {
                const GridMetrics g = ConsolesGridFor(w, c);
                CHECK(g.columns >= 1 && g.columns <= 5 && g.columns * g.cardW + (g.columns - 1) * g.gap <= w);
                const SitesMetrics s = SitesLayoutFor(w, c);
                CHECK(s.grid.columns >= 1 && s.grid.columns * s.grid.cardW + (s.grid.columns - 1) * s.grid.gap <= w && s.heroH > s.grid.cardH);
            }
        }
    }

    // --- The game grid: controls row, page pill, page jumps, card size ---
    {
        using namespace GridModel;
        using Art::CardSize; using Art::CoverShape;
        // The row: [Search] S M L Portrait Square Wide
        CHECK(SlotCount(true) == 7 && SlotCount(false) == 6);
        CHECK(SlotAt(0, true).part == Part::Search);
        CHECK(SlotAt(1, true).part == Part::Size && SlotAt(1, true).option == 0);
        CHECK(SlotAt(0, false).part == Part::Size && SlotAt(0, false).option == 0);
        CHECK(SlotAt(5, false).part == Part::Shape && SlotAt(5, false).option == 2);
        CHECK(SlotAt(6, true).part == Part::Shape && SlotAt(6, true).option == 2);
        CHECK(SlotAt(99, false).part == Part::Shape && SlotAt(99, false).option == 2);   // clamped
        CHECK(SlotAt(-3, true).part == Part::Search);
        CHECK(CursorOf(Part::Shape, 1, true) == 5 && CursorOf(Part::Shape, 1, false) == 4);
        CHECK(CursorOf(Part::Size, 2, true) == 3 && CursorOf(Part::Search, 0, true) == 0);
        CHECK(CursorOf(Part::Search, 0, false) == 0);   // no search slot: the first slot
        // Up from the grid: onto the search field, else onto the chosen size.
        CHECK(EntryCursor(true, CardSize::Big) == 0);
        CHECK(EntryCursor(false, CardSize::Medium) == 1 && EntryCursor(false, CardSize::Big) == 2);
        CHECK(StepCursor(0, -1, true) == 0 && StepCursor(0, 1, true) == 1);
        CHECK(StepCursor(6, 1, true) == 6 && StepCursor(5, 1, false) == 5 && StepCursor(5, -1, false) == 4);
        // Option order: S M L, Portrait Square Wide; round trips.
        CHECK(SizeAt(0) == CardSize::Small && SizeAt(1) == CardSize::Medium && SizeAt(2) == CardSize::Big);
        CHECK(ShapeAt(0) == CoverShape::Portrait && ShapeAt(1) == CoverShape::Square && ShapeAt(2) == CoverShape::Wide);
        for (int i = 0; i < kOptions; ++i) CHECK(SizeOption(SizeAt(i)) == i && ShapeOption(ShapeAt(i)) == i);
        CHECK(SizeLabels().size() == 3 && SizeLabels()[0] == "S" && SizeLabels()[2] == "L");
        CHECK(ShapeLabels(false)[0] == "Portrait" && ShapeLabels(false)[2] == "Wide" && ShapeLabels(true).size() == 3);
        CHECK(ShapeLabels(true)[0].size() < ShapeLabels(false)[0].size());
        // The page pill: the focused item's page.
        CHECK(PagePill(0, 40, 1, 38, 40, false) == "Page 1 of 38");
        CHECK(PagePill(39, 40, 1, 38, 120, false) == "Page 1 of 38");
        CHECK(PagePill(85, 40, 1, 38, 120, false) == "Page 3 of 38");
        CHECK(PagePill(10, 40, 5, 38, 40, false) == "Page 5 of 38");       // the list starts on page 5 (L loaded it)
        CHECK(PagePill(500, 40, 1, 3, 600, false) == "Page 3 of 3");       // never past the last page
        CHECK(PagePill(7, 0, 2, 9, 8, false) == "Page 2 of 9");            // page size unknown: the first page
        CHECK(PagePill(0, 20, 1, 1, 2431, false) == "2,431 games");
        CHECK(PagePill(0, 20, 1, 1, 1, false) == "1 game");
        CHECK(PagePill(0, 0, 1, 1, 12, true) == "12 results" && PagePill(0, 0, 1, 1, 1, true) == "1 result");
        CHECK(PagePill(0, 0, 1, 1, 0, false) == "");
        // Short (a phone's search line, shared with the card size): pages as "3 / 38", the rest as is.
        CHECK(PagePill(85, 40, 1, 38, 120, false, true) == "3 / 38");
        CHECK(PagePill(0, 20, 1, 1, 2431, false, true) == "2,431 games");
        // L / R jumps.
        CHECK(PageJump(5, 40, 120, 1) == 40 && PageJump(45, 40, 120, 1) == 80);
        CHECK(PageJump(85, 40, 120, 1) == 120);   // the next page is not loaded
        CHECK(PageJump(85, 40, 120, -1) == 40 && PageJump(40, 40, 120, -1) == 0);
        CHECK(PageJump(5, 40, 120, -1) == -1);    // already on the first loaded page
        CHECK(PageJump(5, 0, 120, 1) == 5);       // page size unknown: stays
        // A card: the grid's width and columns, as tall as the cover's shape plus the title strip.
        const ui::GridMetrics g{4, 200, 999, 999, 24};
        const ui::GridMetrics w = CardMetrics(g, CoverShape::Wide, 30);
        CHECK(w.columns == 4 && w.cardW == 200 && w.gap == 24 && w.artH == 137 && w.cardH == 167);
        CHECK(CardMetrics(g, CoverShape::Square, 30).artH == 200 && CardMetrics(g, CoverShape::Square, 30).cardH == 230);
        CHECK(CardMetrics(g, CoverShape::Portrait, 0).artH == 300 && CardMetrics(g, CoverShape::Portrait, 0).cardH == 300);
        // The settings' words (files and the harness's environment overrides).
        CoverShape sh = CoverShape::Wide;
        CHECK(Art::ParseCoverShape("square", sh) && sh == CoverShape::Square);
        CHECK(Art::ParseCoverShape("Portrait", sh) && sh == CoverShape::Portrait);
        CHECK(!Art::ParseCoverShape("round", sh) && sh == CoverShape::Portrait);
        CardSize cs = CardSize::Big;
        CHECK(Art::ParseCardSize("SMALL", cs) && cs == CardSize::Small);
        CHECK(!Art::ParseCardSize("", cs) && cs == CardSize::Small);
    }

    // --- Inline trailers on Wide covers (Android) ---
    {
        using namespace ui;
        // Unit rect -> real pixels: 1280x720 units on a 2560x1440 output scale by 2, no bars.
        PxRect p = UnitRectToPixels({100, 50, 300, 200}, 2560, 1440, 1280, 720);
        CHECK(p.x == 200 && p.y == 100 && p.w == 600 && p.h == 400);
        // A taller output letterboxes: scale = min(1080/1280, 2000/720) = 0.84375, bars top and bottom.
        p = UnitRectToPixels({0, 0, 1280, 720}, 1080, 2000, 1280, 720);
        CHECK(p.x == 0 && p.w == 1080 && p.h == 608 && p.y == (2000 - 608) / 2);
        // A wider output pillarboxes.
        p = UnitRectToPixels({10, 10, 100, 100}, 2000, 720, 1280, 720);   // scale 1, bars (2000-1280)/2 = 360
        CHECK(p.x == 370 && p.y == 10 && p.w == 100 && p.h == 100);
        CHECK(UnitScale(2560, 1440, 1280, 720) == 2.0f);
        CHECK(UnitScale(0, 0, 1280, 720) == 1.0f);   // no output yet: identity
        // Focus must rest on the same card at the same place for 1 s.
        RestTracker rest;
        const URect r{10, 20, 300, 170};
        rest.Observe(3, r, 1000);
        CHECK(rest.RestedMs(1500) == 500);
        rest.Observe(3, r, 1900);
        CHECK(rest.RestedMs(2000) == 1000);
        rest.Observe(4, r, 2100);            // focus moved
        CHECK(rest.RestedMs(2200) == 100);
        rest.Observe(4, {10, 25, 300, 170}, 3000);   // scrolled: the card moved
        CHECK(rest.RestedMs(3050) == 50);
        rest.Observe(4, {10, 25, 300, 170}, 3100);   // same rect again: keeps counting
        CHECK(rest.RestedMs(3600) == 600);
        rest.Reset();
        CHECK(rest.RestedMs(5000) == 0);
        // The decision.
        TrailerContext c;
        c.supported = true; c.effectsOn = true; c.cardFocused = true; c.hasTrailer = true; c.restedMs = 1000;
        CHECK(ShouldShowTrailer(c));
        { TrailerContext x = c; x.restedMs = 999; CHECK(!ShouldShowTrailer(x)); }
        { TrailerContext x = c; x.supported = false; CHECK(!ShouldShowTrailer(x)); }
        { TrailerContext x = c; x.effectsOn = false; CHECK(!ShouldShowTrailer(x)); }
        { TrailerContext x = c; x.cardFocused = false; CHECK(!ShouldShowTrailer(x)); }   // controls row, keyboard
        { TrailerContext x = c; x.hasTrailer = false; CHECK(!ShouldShowTrailer(x)); }
        { TrailerContext x = c; x.menuOpen = true; CHECK(!ShouldShowTrailer(x)); }
        { TrailerContext x = c; x.dialogOpen = true; CHECK(!ShouldShowTrailer(x)); }
        { TrailerContext x = c; x.backgrounded = true; CHECK(!ShouldShowTrailer(x)); }
        // Looking up media starts earlier than showing.
        CHECK(ShouldLookUpTrailer(c) && ShouldLookUpTrailer([&] { TrailerContext x = c; x.restedMs = 300; return x; }()));
        { TrailerContext x = c; x.restedMs = 299; CHECK(!ShouldLookUpTrailer(x)); }
        { TrailerContext x = c; x.supported = false; CHECK(!ShouldLookUpTrailer(x)); }
        { TrailerContext x = c; x.menuOpen = true; CHECK(!ShouldLookUpTrailer(x)); }
        // Which card plays: the focused one, or with a PC's mouse in use the one under the pointer.
        CHECK(TrailerCard(false, 3, -1) == 3);
        CHECK(TrailerCard(false, 3, 7) == 3);    // a pointer resting somewhere, keyboard in use
        CHECK(TrailerCard(true, 3, 7) == 7);     // the mouse: the hovered card, not the hidden focus
        CHECK(TrailerCard(true, 3, -1) == -1);   // the mouse over no card: none plays
    }

    // --- The game page's layout ---
    {
        using namespace GamePage;
        // The Achievements section: two rows of badges across the column, then View all.
        {
            const BadgeGrid g = BadgeGridFor(1000, 64, 16, 197, 2);   // (1000 + 16) / 80 = 12 a row
            CHECK(g.cols == 12);
            CHECK(g.shown == 24);
            CHECK(BadgeGridFor(1000, 64, 16, 5, 2).shown == 5);       // a small set: all of it
            CHECK(BadgeGridFor(40, 64, 16, 9, 2).cols == 1);          // never no column
            // The D-pad: rows and columns, Down from the last row to the button, off the section's ends.
            CHECK(BadgeGridMove(g, 0, GridDir::Right) == 1);
            CHECK(BadgeGridMove(g, 11, GridDir::Right) == 11);        // the row's end
            CHECK(BadgeGridMove(g, 12, GridDir::Left) == 12);
            CHECK(BadgeGridMove(g, 3, GridDir::Down) == 15);
            CHECK(BadgeGridMove(g, 15, GridDir::Down) == g.shown);    // the View all button
            CHECK(BadgeGridMove(g, 3, GridDir::Up) == kGridLeaveUp);
            CHECK(BadgeGridMove(g, g.shown, GridDir::Down) == kGridLeaveDown);
            CHECK(BadgeGridMove(g, g.shown, GridDir::Up) == 12);      // back to the last row
            CHECK(BadgeGridMove(g, g.shown, GridDir::Left) == g.shown);
            // A short last row: Down from a column it doesn't have goes to the button.
            const BadgeGrid s = BadgeGridFor(1000, 64, 16, 15, 2);    // 12 + 3
            CHECK(BadgeGridMove(s, 2, GridDir::Down) == 14);
            CHECK(BadgeGridMove(s, 5, GridDir::Down) == s.shown);
            CHECK(BadgeGridMove(s, 14, GridDir::Right) == 14);
        }
        // Picking the console a game is saved to: the current one first, then every console
        // this device has a folder for, by name; ids it can't save to are left out.
        {
            const std::vector<ConsoleInfo> all{{"GB", "Game Boy"}, {"GBA", "Game Boy Advance"}, {"PS2", "PlayStation 2"}, {"FC", "NES / Famicom"}};
            auto usable = [](const std::string& id) { return id != "PS2"; };
            auto ids = [](const std::vector<ConsoleInfo>& v) { std::vector<std::string> o; for (auto& c : v) o.push_back(c.id); return o; };
            CHECK((ids(ConsoleChoices(all, "GBA", usable)) == std::vector<std::string>{"GBA", "GB", "FC"}));
            CHECK((ids(ConsoleChoices(all, "", usable)) == std::vector<std::string>{"GB", "GBA", "FC"}));
            CHECK((ids(ConsoleChoices(all, "NOPE", usable)) == std::vector<std::string>{"GB", "GBA", "FC"}));
            // The current one stays even where the device has no folder (it shows what's chosen).
            CHECK((ids(ConsoleChoices(all, "PS2", usable)) == std::vector<std::string>{"PS2", "GB", "GBA", "FC"}));
            // The page asks for a console only when there's something to download and no folder.
            CHECK(NeedsConsole("https://x/rom.zip", "", ""));
            CHECK(NeedsConsole("", "https://vimm/check", ""));
            CHECK(!NeedsConsole("https://x/rom.zip", "", "GBA"));
            CHECK(!NeedsConsole("", "", ""));                  // nothing to download: stays Unavailable
        }
        // Handheld (1280x720 and 1920x1080): today's page, unit for unit.
        for (auto px : {std::pair<int, int>{1280, 720}, {1920, 1080}}) {
            const LayoutInfo L = MakeLayout(SizeClass::Handheld, px.first, px.second);
            const PageLayout p = LayoutFor(L, 40);
            CHECK(!p.portrait);
            CHECK(p.margin == 76);                        // 6% of 1280
            CHECK(p.coverTop == 80 && p.coverBandH == 470);
            CHECK(p.coverMaxW == 340 && p.coverMaxH == 420);
            CHECK(p.buttonsY == 458 && p.textGap == 24);
            CHECK(p.statsY == 574 && p.statsH == 58);
            CHECK(p.tileH == 168 && p.maxStats == 4 && p.primaryMinW == 250);
            CHECK(p.statsY + p.statsH <= L.canvas.unitsH - L.footerH);   // R17: above the footer
        }
        // Compact (640x480: a 720x540 canvas): the same page scaled to the shorter canvas,
        // everything above the footer, the buttons and their status line above the stats.
        {
            const LayoutInfo L = MakeLayout(SizeClass::Compact, 640, 480);
            const PageLayout p = LayoutFor(L, 40);
            CHECK(!p.portrait);
            CHECK(p.margin >= L.marginX && p.margin == 43);
            CHECK(p.buttonsY == 343 && p.statsY == 430);
            CHECK(p.buttonsY + KitFor(SizeClass::Compact).buttonH + 36 <= p.statsY);   // a status line under the buttons
            CHECK(p.statsY + p.statsH <= L.canvas.unitsH - L.footerH);
            CHECK(p.coverTop + p.coverBandH <= p.statsY);
            CHECK(p.coverMaxW <= L.canvas.unitsW * 28 / 100);
            CHECK(p.tileH == 126 && p.primaryMinW == 187);
        }
        // 720x720 (Compact, a 540x540 canvas): still inside it.
        {
            const LayoutInfo L = MakeLayout(SizeClass::Compact, 720, 720);
            const PageLayout p = LayoutFor(L, 40);
            CHECK(p.statsY + p.statsH <= L.canvas.unitsH - L.footerH);
            CHECK(p.coverMaxW + 2 * p.margin < L.canvas.unitsW);
        }
        // TV: the 720-unit canvas, the TV margin at least.
        {
            const LayoutInfo L = MakeLayout(SizeClass::TV, 3840, 2160);
            const PageLayout p = LayoutFor(L, 40);
            CHECK(p.margin >= L.marginX);
            CHECK(p.buttonsY == 458 && p.statsY == 574);
            CHECK(p.showsHero);
        }
        // Portrait (a phone, the tab bar shown): the art band on top, controls under the
        // downloads pill, buttons right under the band, 3 stats (the GamePhone mockup).
        {
            const LayoutInfo L = MakeLayout(SizeClass::Portrait, 1080, 2400, true);
            const PageLayout p = LayoutFor(L, 40);
            CHECK(p.portrait);
            CHECK(p.margin == L.marginX);
            CHECK(p.topControlsY >= 40);                  // R13: under the downloads pill
            CHECK(p.artH >= 380 && p.artH <= 480);        // ~47% of the 933-unit canvas
            CHECK(p.buttonsY > p.artH && p.buttonsY <= p.artH + 16);
            CHECK(p.maxStats == 3 && p.primaryMinW == 0);
            CHECK(!p.showsHero);                          // the card's picture stays (no swap to Steam's art)
            CHECK(p.tileH >= 100 && p.tileH * 16 / 9 < L.canvas.unitsW - 2 * p.margin);
            // A short portrait canvas keeps room under the band for the buttons.
            const LayoutInfo SL = MakeLayout(SizeClass::Portrait, 600, 700);
            const PageLayout s = LayoutFor(SL, 40);
            CHECK(s.artH + KitFor(SizeClass::Portrait).buttonH <= SL.canvas.unitsH - SL.footerH);
        }
        // The action row (the kit's button heights: Handheld/Portrait bh, Compact cb).
        {
            const int bh = KitFor(SizeClass::Handheld).buttonH, cb = KitFor(SizeClass::Compact).buttonH;
            CHECK(KitFor(SizeClass::Portrait).buttonH == bh);
            // Landscape: at least minW, wider for a long label; icons after it.
            CHECK(FitActions(1128, 180, 250, 2, bh, 12, false).primaryW == 250);
            CHECK(!FitActions(1128, 180, 250, 2, bh, 12, false).wrap);
            CHECK(FitActions(1128, 300, 250, 2, bh, 12, false).primaryW == 300);
            // Narrow: the button gives up its minimum (not its label) to keep the icons beside it.
            CHECK(FitActions(450, 180, 250, 4, cb, 12, false).primaryW == 450 - 4 * (cb + 12));
            CHECK(!FitActions(450, 180, 250, 4, cb, 12, false).wrap);
            // Not even that: the icons wrap.
            const ActionRow w = FitActions(300, 180, 250, 4, cb, 12, false);
            CHECK(w.wrap && w.primaryW == 250);
            // Portrait: the row's whole width.
            CHECK(FitActions(372, 180, 0, 0, bh, 12, true).primaryW == 372);
            CHECK(FitActions(372, 180, 0, 2, bh, 12, true).primaryW == 372 - 2 * (bh + 12));
            CHECK(!FitActions(372, 180, 0, 2, bh, 12, true).wrap);
            const ActionRow pw = FitActions(372, 180, 0, 4, bh, 12, true);        // 116 left: under the label
            CHECK(pw.wrap && pw.primaryW == 372);
            // Landscape: wrapped icons push the stats strip down by a row (never into the buttons).
            const PageLayout hp = LayoutFor(MakeLayout(SizeClass::Handheld, 1280, 720), 40);
            CHECK(StatsTop(hp, false, bh, 12) == hp.statsY);
            CHECK(StatsTop(hp, true, bh, 12) == hp.statsY + bh + 12);
            const PageLayout cp = LayoutFor(MakeLayout(SizeClass::Compact, 640, 480), 40);
            CHECK(StatsTop(cp, true, cb, 12) >= cp.buttonsY + 2 * cb + 12 + 36);   // two rows, then the status line
        }
    }

    // --- Global search: results by console, chips, rows, focus ---
    {
        using namespace SearchGroups;
        auto game = [](const std::string& label, const std::string& console, const std::string& site, int sites = 1) {
            ListItem it;
            it.label = label;
            it.consoleName = console;
            it.site = site;
            it.downloadUrl = "https://" + site + "/" + label;
            it.siteCount = sites;
            return it;
        };
        const std::vector<ListItem> items = {
            game("FireRed", "GBA", "Hexrom", 4), game("Ranger", "NDS", "Vimm"), game("Emerald", "GBA", "Hexrom"),
            game("Crystal", "GBC", "Romspedia"), game("Diamond", "NDS", "Hexrom"), game("Ruby", "GBA", "Vimm"),
            game("Odd", "", "Hexrom"), game("Gold", "GBC", "Vimm"),
        };
        // The Filters pickers' search field: "All ..." always first, then the options containing
        // every typed word, any case; nothing typed: all of them.
        {
            const std::vector<std::string> opts = {"All sites", "ConsoleRoms", "Hexrom", "1337x", "Vimm's Lair", "Internet Archive"};
            auto shown = [&](const std::string& text) {
                std::string s;
                for (int i : FilterOptions(opts, text)) s += std::to_string(i);
                return s;
            };
            CHECK(shown("") == "012345");
            CHECK(shown("   ") == "012345");
            CHECK(shown("rom") == "012");
            CHECK(shown("ROM") == "012");
            CHECK(shown("1337") == "03");
            CHECK(shown("archive internet") == "05");
            CHECK(shown("zzz") == "0");
            CHECK(FilterOptions({}, "x").empty());
            // Other names an option goes by: "game boy" finds GB and GBA as well as their short names.
            const std::vector<std::string> consoles = {"All consoles", "GB (3,200)", "GBA (7,532)", "NES (900)"};
            const std::vector<std::string> also = {"", "Game Boy", "Game Boy Advance", "Nintendo Entertainment System"};
            std::string g;
            for (int i : FilterOptions(consoles, "game boy", also)) g += std::to_string(i);
            CHECK(g == "012");
            g.clear();
            for (int i : FilterOptions(consoles, "gba", also)) g += std::to_string(i);
            CHECK(g == "02");
        }
        // Counts; most first, then A-Z (GBC before NDS at 2 each); no console: "Other", last.
        const std::vector<ConsoleGroup> g = GroupByConsole(items);
        CHECK(g.size() == 4);
        CHECK(g.size() == 4 && (g[0] == ConsoleGroup{"GBA", 3}) && (g[1] == ConsoleGroup{"GBC", 2}) &&
              (g[2] == ConsoleGroup{"NDS", 2}) && (g[3] == ConsoleGroup{"Other", 1}));
        CHECK(GroupByConsole({}).empty());
        // "Other" stays last even when it has the most.
        const std::vector<ConsoleGroup> og = GroupByConsole({game("A", "", "x"), game("B", "", "x"), game("C", "SNES", "x")});
        CHECK(og.size() == 2 && og[0].name == "SNES" && og[1].name == "Other" && og[1].count == 2);
        // The site's own label when there is no unified name.
        ListItem labelled = game("Z", "", "x");
        labelled.console = "Nintendo 64";
        CHECK(ConsoleOf(labelled) == "Nintendo 64");
        CHECK(ConsoleOf(game("Z", "", "x")) == "Other");

        // Chips: All consoles, then the groups.
        const std::vector<Chip> c = Chips(g, "");
        CHECK(c.size() == 5 && c[0].console.empty() && c[0].label == "All consoles");
        CHECK(c.size() == 5 && c[1].console == "GBA" && c[1].label == "GBA \xC2\xB7 3" && c[4].label == "Other \xC2\xB7 1");
        CHECK(ChipIndex(c, "") == 0 && ChipIndex(c, "NDS") == 3 && ChipIndex(c, "PSP") == 0);
        // A chosen console the results lost keeps its chip (0, at the end).
        const std::vector<Chip> kept = Chips(g, "PSP");
        CHECK(kept.size() == 6 && kept[5].console == "PSP" && kept[5].label == "PSP \xC2\xB7 0" && ChipIndex(kept, "PSP") == 5);
        CHECK(Chips({}, "").size() == 1);
        // Filtering by a chip keeps the order.
        const std::vector<ListItem> gba = OfConsole(items, "GBA");
        CHECK(gba.size() == 3 && gba[0].label == "FireRed" && gba[1].label == "Emerald" && gba[2].label == "Ruby");
        CHECK(OfConsole(items, "").size() == items.size());
        CHECK(OfConsole(items, "Other").size() == 1 && OfConsole(items, "PSP").empty());

        // Focus stays on the same game when results stream in or a chip changes.
        const std::vector<ListItem> more = {game("Sapphire", "GBA", "Vimm"), items[0], items[1], items[2]};
        CHECK(RefocusIndex(items, 2, more) == 3);            // Emerald moved down by one
        CHECK(RefocusIndex(items, 2, gba) == 1);             // the GBA chip: Emerald is second
        CHECK(RefocusIndex(items, 3, gba) == 0);             // Crystal isn't a GBA game: the first
        CHECK(RefocusIndex(items, 0, {}) == 0);
        CHECK(RefocusIndex({}, 0, items) == 0);
        CHECK(RefocusIndex(items, 99, items) == 0);          // a stale index: the first
        // Same title on another site is another listing.
        CHECK(RefocusIndex({game("X", "GBA", "Hexrom")}, 0, {game("X", "GBA", "Vimm"), game("X", "GBA", "Hexrom")}) == 1);

        // Row text.
        ListItem fr = items[0];
        fr.size = "8 MB";
        CHECK(SitesText(fr) == "On 4 sites");
        CHECK(SitesText(items[1]) == "Vimm");
        CHECK(RowSub(fr, false) == "GBA");
        CHECK(RowSub(fr, true) == "GBA \xC2\xB7 On 4 sites \xC2\xB7 8 MB");
        CHECK(RowSub(items[1], true) == "NDS \xC2\xB7 Vimm");
        CHECK(RowSub(game("Odd", "", "Hexrom"), false) == "Other");
        CHECK(CountText(18, 6) == "18 games \xC2\xB7 6 sites");
        CHECK(CountText(1, 1) == "1 game \xC2\xB7 1 site");
        CHECK(CountText(1200, 3) == "1,200 games \xC2\xB7 3 sites");
        CHECK(CountText(0, 0).empty());
        CHECK(ProgressText(3, 7) == "Searching 3 of 7 sites\xE2\x80\xA6");
        CHECK(ProgressText(0, 1) == "Searching 0 of 1 site\xE2\x80\xA6");
        CHECK(FailedText({}).empty());
        CHECK(FailedText({"Romspedia"}) == "Romspedia didn't answer");
        CHECK(FailedText({"Romspedia", "Vimm"}) == "Romspedia and Vimm didn't answer");
        CHECK(FailedText({"A", "B", "C"}) == "3 sites didn't answer");

        // The chip row scrolls the least that shows the focused chip with a peek of its neighbours.
        const std::vector<int> w = {100, 80, 80, 80, 80};   // 4 gaps of 10: 460 wide
        CHECK(ChipsWidth(w, 10) == 460);
        CHECK(ChipsWidth({}, 10) == 0);
        CHECK(ChipScroll(w, 10, 0, 300, 20, 0) == 0);        // in view already
        CHECK(ChipScroll(w, 10, 2, 300, 20, 0) == 0);        // 200..280 +20 peek = 300: just fits
        CHECK(ChipScroll(w, 10, 3, 300, 20, 0) == 90);       // 290..370 +20: scroll to 390-300
        CHECK(ChipScroll(w, 10, 4, 300, 20, 90) == 160);     // the last: to the end (max 160)
        CHECK(ChipScroll(w, 10, 1, 300, 20, 160) == 90);     // back left: 110-20
        CHECK(ChipScroll(w, 10, 0, 300, 20, 160) == 0);
        CHECK(ChipScroll(w, 10, 4, 600, 20, 0) == 0);        // everything fits: never scrolls
        CHECK(ChipScroll(w, 10, 9, 300, 20, 50) == 50);      // no such chip: stays
    }

    // --- ui::Grid: the items replaced under the same view (search results changing) ---
    {
        const SDL_Rect area{0, 0, 400, 300};
        const GridMetrics rows{1, 380, 60, 0, 10};             // a row every 70 units
        Grid g;
        g.layout(area, rows, 5);                               // 5 results (one console's)
        g.setFocused(3);
        // All consoles: 20 results, the same game now 12th. The focus lands on it, not on the
        // old list's last row, and the view centres it with the new list's height.
        g.replace(20, 11, false);
        CHECK(g.focused() == 11);
        CHECK(g.targetScroll() == 8 + 11 * 70 - (300 - 60) / 2);   // 658
        g.layout(area, rows, 20);
        CHECK(g.focused() == 11);
        // A site answering a live search: the view stays where the finger left it.
        Grid t;
        t.layout(area, rows, 20);
        CHECK(t.scrollBy(-200));
        CHECK(t.scroll() == 200);
        t.replace(24, 5, true);
        CHECK(t.focused() == 5 && t.scroll() == 200 && t.targetScroll() == 200);
        // Fewer results: still kept, clamped to the new end.
        t.replace(3, 0, true);
        CHECK(t.scroll() == 0 && t.targetScroll() == 0);
        t.replace(6, 9, true);                                 // a stale focus: clamped
        CHECK(t.focused() == 5);
        Grid e;
        e.layout(area, rows, 4);
        e.replace(0, 0, false);
        CHECK(e.focused() == 0 && e.targetScroll() == 0);
    }

    // --- Settings: rows per platform, labels, value lines, updates, cache ---
    {
        using namespace SettingsModel;
        auto names = [](const std::vector<Group>& gs) {
            std::string s;
            for (const auto& g : gs) { s += "[" + g.name + "]"; for (const auto& r : g.rows) s += r.title + ";"; }
            return s;
        };
        CHECK(names(Groups(false)) ==
              "[Interface]Interface size;Card size;Cover shape;Theme;Accent colour;Reduce effects;Intro video;"
              "[Sources and accounts]Internet Archive;Vimm's Lair;RetroAchievements;"
              "[Storage]ROM folders;Artwork;Clear cache;"
              "[About]Check for updates;Patch notes;");
        // A PC: Zoom (a slider) instead of Interface size.
        CHECK(names(Groups(false, true)).find("[Interface]Zoom;Card size;") == 0);
        for (const auto& r : Groups(false, true)[0].rows)
            if (r.id == RowId::Zoom) CHECK(r.control == Control::Slider && ChoiceLabels(r.id).size() == ZoomSteps().size());
        CHECK(ChoiceLabels(RowId::Zoom).front() == "50%" && ChoiceLabels(RowId::Zoom)[5] == "100%");
        const auto android = Groups(true);
        CHECK(names(android).find("Reduce effects;Screen rotation;Intro video;") != std::string::npos);
        CHECK(android.size() == 4 && android[0].rows.size() == 8);
        // Every row's control matches what it does.
        for (const auto& g : android)
            for (const auto& r : g.rows) {
                const bool choice = r.id == RowId::InterfaceSize || r.id == RowId::CardSize || r.id == RowId::CoverShape ||
                                    r.id == RowId::ReduceEffects || r.id == RowId::Rotation;
                CHECK(choice == (r.control == Control::Choice));
                CHECK(choice == !ChoiceLabels(r.id).empty());
                if (r.id == RowId::IntroVideo) CHECK(r.control == Control::Toggle);
                if (r.id == RowId::Accent) CHECK(r.control == Control::Swatches);
                if (r.id == RowId::ClearCache || r.id == RowId::CheckUpdates) CHECK(r.control == Control::Action);
                if (r.id == RowId::Theme || r.id == RowId::RomFolders || r.id == RowId::PatchNotes) CHECK(r.control == Control::Open);
            }
        // Labels in the enums' order.
        CHECK((ChoiceLabels(RowId::InterfaceSize) == std::vector<std::string>{"Auto", "Compact", "Handheld", "TV"}));
        CHECK((ChoiceLabels(RowId::CardSize) == std::vector<std::string>{"Small", "Medium", "Big"}));
        CHECK((ChoiceLabels(RowId::CoverShape) == std::vector<std::string>{"Wide", "Square", "Portrait"}));
        CHECK((ChoiceLabels(RowId::ReduceEffects) == std::vector<std::string>{"Auto", "On", "Off"}));
        CHECK((ChoiceLabels(RowId::Rotation) == std::vector<std::string>{"Auto", "Landscape", "Portrait"}));
        CHECK(ChoiceLabels(RowId::Theme).empty());
        CHECK((int)Art::CardSize::Big == 2 && (int)Art::CoverShape::Portrait == 2 && (int)SizeOverride::TV == 3 &&
              (int)Tristate::Off == 2 && (int)Rotation::Portrait == 2);
        // L/R stops at the ends; A wraps.
        CHECK(Step(0, 4, -1) == 0);
        CHECK(Step(0, 4, 1) == 1);
        CHECK(Step(3, 4, 1) == 3);
        CHECK(Step(2, 4, -1) == 1);
        CHECK(Step(9, 4, 0) == 3);   // out of range: clamped
        CHECK(Cycle(0, 3) == 1);
        CHECK(Cycle(2, 3) == 0);
        CHECK(Cycle(0, 0) == 0);
        // Value lines.
        CHECK(InterfaceSizeLine(SizeClass::Handheld) == "Auto picks Handheld on this screen");
        CHECK(InterfaceSizeLine(SizeClass::Compact) == "Auto picks Compact on this screen");
        CHECK(InterfaceSizeLine(SizeClass::TV) == "Auto picks TV on this screen");
        CHECK(InterfaceSizeLine(SizeClass::Portrait) == "Applies when the screen is landscape");
        CHECK(ReduceEffectsLine(Tristate::Auto, false) == "Auto: turns on by itself on slow devices");
        CHECK(ReduceEffectsLine(Tristate::Auto, true) == "Auto: on, this device is slow");
        CHECK(ReduceEffectsLine(Tristate::On, false) == "No blur or glow");
        CHECK(ReduceEffectsLine(Tristate::Off, true) == "Blur and glow always on");
        CHECK(RotationLine(Rotation::Auto) == "Follows the device");
        CHECK(RotationLine(Rotation::Landscape) == "Always landscape");
        CHECK(RotationLine(Rotation::Portrait) == "Always portrait");
        // RetroAchievements: under Sources and accounts, after Vimm's Lair; its line says who is signed in.
        CHECK(RetroLine(false, "", 0) == "Sign in to see your achievements on game pages");
        CHECK(RetroLine(true, "Phys", 1200) == "Signed in as Phys \xC2\xB7 1200 points");
        {
            bool found = false;
            for (const auto& g : Groups(false, false))
                for (size_t i = 0; i < g.rows.size(); ++i)
                    if (g.rows[i].id == RowId::RetroAchievements)
                        found = g.name == "Sources and accounts" && i > 0 && g.rows[i - 1].id == RowId::Vimm &&
                                g.rows[i].title == "RetroAchievements";
            CHECK(found);
        }
        // Sizes and the cache line.
        CHECK(FormatBytes(0) == "0 B");
        CHECK(FormatBytes(980) == "980 B");
        CHECK(FormatBytes(2048) == "2 KB");
        CHECK(FormatBytes(13002342) == "12.4 MB");
        CHECK(FormatBytes(3LL * 1024 * 1024 * 1024) == "3.0 GB");
        CHECK(CacheLine(-1, false) == "Working out the size\xE2\x80\xA6");
        CHECK(CacheLine(-1, true) == "Clearing\xE2\x80\xA6");
        CHECK(CacheLine(0, false) == "Nothing cached");
        CHECK(CacheLine(13002342, false) == "Covers and media \xC2\xB7 12.4 MB");
        // Updates: the existing states' texts.
        UpdateView v;
        v.installed = "3.1.0";
        CHECK(UpdateLine(v) == "Plunder 3.1.0");
        CHECK(UpdateButton(v) == "Check");
        CHECK(UpdateEyebrow(v) == "Plunder 3.1.0");
        v.checked = true;
        CHECK(UpdateLine(v) == "Plunder 3.1.0 \xC2\xB7 up to date");
        CHECK(UpdateEyebrow(v) == "Plunder 3.1.0 \xC2\xB7 up to date");
        v.state = UpdateState::Checking;
        CHECK(UpdateLine(v) == "Checking for updates\xE2\x80\xA6");
        CHECK(UpdateButton(v).empty());
        v.state = UpdateState::UpdateAvailable;
        v.latest = "3.2.0";
        CHECK(UpdateLine(v) == "Plunder 3.2.0 is out (you have 3.1.0)");
        CHECK(UpdateButton(v) == "Download");
        CHECK(UpdateEyebrow(v) == "Plunder 3.1.0 \xC2\xB7 3.2.0 available");
        {
            // Linux packages: the package manager or Flatpak updates the app, so no Download button.
            UpdateView pkg = v;
            pkg.selfUpdates = false;
            CHECK(UpdateLine(pkg) == "Plunder 3.2.0 is out: get the new .deb or .flatpak from the Releases page");
            CHECK(UpdateButton(pkg).empty());
        }
        v.state = UpdateState::Downloading;
        CHECK(UpdateLine(v) == "Downloading 3.2.0\xE2\x80\xA6");
        v.percent = 45;
        CHECK(UpdateLine(v) == "Downloading 3.2.0\xE2\x80\xA6 45%");
        CHECK(UpdateButton(v).empty());
        v.state = UpdateState::ReadyToInstall;
        CHECK(UpdateLine(v) == "3.2.0 is ready: install it to update");
        CHECK(UpdateButton(v) == "Install");
        CHECK(UpdateEyebrow(v) == "Plunder 3.1.0 \xC2\xB7 update ready");
        v.state = UpdateState::Error;
        CHECK(UpdateLine(v) == "Couldn't update. Check your connection");
        CHECK(UpdateButton(v) == "Retry");
        CHECK(UpdateEyebrow(v) == "Plunder 3.1.0");

        // The cache folder: sized, then emptied, never following a link out of it.
        char dtmpl[] = "/tmp/plunder_cache_XXXXXX";
        const std::string dir = mkdtemp(dtmpl);
        char otmpl[] = "/tmp/plunder_outside_XXXXXX";
        const std::string outside = mkdtemp(otmpl);
        std::ofstream(outside + "/keep.txt") << "precious";
        mkdir((dir + "/images").c_str(), 0755);
        mkdir((dir + "/media").c_str(), 0755);
        std::ofstream(dir + "/images/a.webp") << std::string(1000, 'a');
        std::ofstream(dir + "/media/b.mp4") << std::string(24, 'b');
        CHECK(symlink(outside.c_str(), (dir + "/link").c_str()) == 0);   // a link to a folder outside
        CHECK(DirBytes(dir) >= 1024 && DirBytes(dir) < 1024 + 4096);     // the files (+ the link's own few bytes)
        CHECK(DirBytes(dir + "/missing") == 0);
        CHECK(ClearDirContents(dir));
        struct stat st;
        CHECK(stat(dir.c_str(), &st) == 0);                       // the folder stays
        CHECK(access((dir + "/images").c_str(), F_OK) != 0);
        CHECK(lstat((dir + "/link").c_str(), &st) != 0);           // the link went...
        CHECK(access((outside + "/keep.txt").c_str(), F_OK) == 0); // ...not what it pointed to
        CHECK(DirBytes(dir) == 0);
        CHECK(!ClearDirContents(dir + "/missing"));
        unlink((outside + "/keep.txt").c_str());
        rmdir(outside.c_str());
        rmdir(dir.c_str());
    }

    // --- Prefs: the intro video (config.json "disable_intro", read by launch.sh and Android) ---
    {
        char ptmpl[] = "/tmp/plunder_intro_XXXXXX";
        const int pfd = mkstemp(ptmpl);
        close(pfd);
        const std::string ipath = ptmpl;
        std::ofstream(ipath) << "{\"disable_intro\": true, \"theme\": \"ocean\"}";
        Prefs p;
        CHECK(p.Load(ipath));
        CHECK(p.introDisabled());
        p.setIntroDisabled(false);
        CHECK(p.Save(ipath));
        Prefs q;
        q.Load(ipath);
        CHECK(!q.introDisabled());
        std::ifstream in(ipath);
        std::stringstream ss;
        ss << in.rdbuf();
        CHECK(ss.str().find("\"ocean\"") != std::string::npos);
        Prefs fresh;
        CHECK(fresh.Load(ipath + ".missing"));
        CHECK(!fresh.introDisabled());
        unlink(ipath.c_str());
    }

    // --- Layout tokens for lists and forms (Settings' sidebar, form columns) ---
    {
        CHECK(SidebarWidth(SizeClass::Handheld, 1184) == 240);   // 1280 canvas, margins 48
        CHECK(SidebarWidth(SizeClass::TV, 1136) == 300);         // TV: margins 72
        CHECK(SidebarWidth(SizeClass::Handheld, 864) == 0);      // 1024x768: the list would be too narrow
        CHECK(SidebarWidth(SizeClass::Handheld, 240 + kMinListBesideSidebar) == 240);
        CHECK(SidebarWidth(SizeClass::Handheld, 239 + kMinListBesideSidebar) == 0);
        CHECK(SidebarWidth(SizeClass::Compact, 1184) == 0);
        CHECK(SidebarWidth(SizeClass::Portrait, 372) == 0);
        CHECK(ColumnWidth(SizeClass::Handheld) == 820);
        CHECK(ColumnWidth(SizeClass::TV) == 1000);
        CHECK(ColumnWidth(SizeClass::Compact) == 720);
        CHECK(ColumnWidth(SizeClass::Portrait) == 420);
    }
    {
        // The gamepad keyboard: 4 rows of at most 10 keys, fitted to the width it gets.
        auto fits = [](const KeyboardMetrics& k, int availW) {
            return k.width == 10 * k.keyW + 9 * k.gap + 2 * k.pad && k.width <= availW &&
                   k.height == 4 * k.keyH + 3 * k.gap + 2 * k.pad;
        };
        const KeyboardMetrics hh = KeyboardFor(SizeClass::Handheld, 1280 - 96);
        CHECK(fits(hh, 1280 - 96));
        CHECK(hh.keyW == 64 && hh.keyH == 50);                  // wide screens: the keys stop growing
        const KeyboardMetrics tv = KeyboardFor(SizeClass::TV, 2400);
        CHECK(fits(tv, 2400) && tv.keyH > hh.keyH && tv.keyW > hh.keyW);
        // Portrait (420 wide): narrower keys, still the whole grid on the screen, finger-tall.
        const KeyboardMetrics ph = KeyboardFor(SizeClass::Portrait, 420 - 16);
        CHECK(fits(ph, 420 - 16));
        CHECK(ph.keyW >= 30 && ph.keyH >= 44);
        const KeyboardMetrics narrow = KeyboardFor(SizeClass::Portrait, 300);
        CHECK(fits(narrow, 300) && narrow.keyW > 0);
        // Compact (540 tall): shorter than Handheld's, keys no less than 36 tall.
        const KeyboardMetrics cp = KeyboardFor(SizeClass::Compact, 720 - 48);
        CHECK(fits(cp, 720 - 48));
        CHECK(cp.keyH >= 36 && cp.height < hh.height && cp.height <= 180);
        // A 640x480 screen keeps room above it for the header, the field and two rows of results.
        const LayoutInfo C = MakeLayout(SizeClass::Compact, 640, 480);
        const KitMetrics ck = KitFor(SizeClass::Compact);
        CHECK(C.canvas.unitsH - C.footerH - cp.height - C.headerH - ck.buttonH >= 2 * (ck.rowH + 12));
    }

    // --- Theme accent: saved in config.json, "" removes it, other keys stay ---
    {
        char ttmpl[] = "/tmp/plunder_accent_XXXXXX";
        const int tfd = mkstemp(ttmpl);
        close(tfd);
        const std::string tpath = ttmpl;
        auto read = [](const std::string& f) { std::ifstream in(f); std::stringstream ss; ss << in.rdbuf(); return ss.str(); };
        std::ofstream(tpath) << "{\"theme\": \"ocean\", \"rom_folders\": {\"GBA\": \"/x\"}}";
        CHECK(Theme::SaveAccent(tpath, "sky"));
        std::string t = read(tpath);
        CHECK(t.find("\"accent\"") != std::string::npos && t.find("\"sky\"") != std::string::npos);
        CHECK(t.find("\"ocean\"") != std::string::npos && t.find("rom_folders") != std::string::npos);
        CHECK(Theme::SaveAccent(tpath, ""));
        t = read(tpath);
        CHECK(t.find("accent") == std::string::npos);
        CHECK(t.find("\"ocean\"") != std::string::npos && t.find("rom_folders") != std::string::npos);
        const std::string junk = "{\"theme\": ";
        std::ofstream(tpath) << junk;
        CHECK(!Theme::SaveAccent(tpath, "gold"));
        CHECK(read(tpath) == junk);                          // left alone
        CHECK(access((tpath + ".tmp").c_str(), F_OK) != 0);
        unlink(tpath.c_str());
        CHECK(Theme::SaveAccent(tpath, "gold"));             // no file yet: made
        CHECK(read(tpath).find("\"gold\"") != std::string::npos);
        unlink(tpath.c_str());
        CHECK(Theme::accentPresets().size() == 5);
    }

    // ListWindowFor: a scrolling list's offset and the rows in view (sheet option lists).
    {
        // 20 rows 40 tall, 10 apart (step 50) in a 230 view: content 990, max scroll 760.
        ListWindow w = ListWindowFor(20, 40, 10, 230, 0.0f, 0, false);
        CHECK(w.maxScroll == 760.0f && w.offset == 0.0f);
        CHECK(w.first == 0 && w.last == 4);            // row 4 at 200..240: partly in view
        CHECK(w.firstFull == 0 && w.lastFull == 3);    // row 3 at 150..190
        w = ListWindowFor(20, 40, 10, 230, 125.0f, 0, false);   // dragged: the cursor stays where it was
        CHECK(w.offset == 125.0f);
        CHECK(w.first == 2 && w.last == 7);            // row 2 ends at 140 > 125; row 7 starts at 350 < 355
        CHECK(w.firstFull == 3 && w.lastFull == 6);    // row 3 at 150; row 6 ends at 340 <= 355
        CHECK(KeepInWindow(0, w) == 3 && KeepInWindow(19, w) == 6 && KeepInWindow(5, w) == 5);
        w = ListWindowFor(20, 40, 10, 230, 9999.0f, 0, false);  // clamped
        CHECK(w.offset == 760.0f && w.last == 19 && w.lastFull == 19);
        w = ListWindowFor(20, 40, 10, 230, -50.0f, 0, false);
        CHECK(w.offset == 0.0f);
        // reveal: the least scroll that shows the cursor's row whole.
        w = ListWindowFor(20, 40, 10, 230, 0.0f, 10, true);     // row 10 at 500..540
        CHECK(w.offset == 310.0f && w.lastFull == 10);
        w = ListWindowFor(20, 40, 10, 230, 600.0f, 10, true);   // from below: row 10 at the top
        CHECK(w.offset == 500.0f && w.firstFull == 10);
        w = ListWindowFor(20, 40, 10, 230, 125.0f, 4, true);    // already whole in view: unchanged
        CHECK(w.offset == 125.0f);
        // Fits: nothing to scroll; empty list; a view shorter than a row.
        w = ListWindowFor(3, 40, 10, 230, 40.0f, 2, true);
        CHECK(w.maxScroll == 0.0f && w.offset == 0.0f && w.first == 0 && w.last == 2 && w.lastFull == 2);
        w = ListWindowFor(0, 40, 10, 230, 0.0f, 0, true);
        CHECK(w.maxScroll == 0.0f && w.last < w.first);
        w = ListWindowFor(5, 40, 10, 30, 55.0f, 0, false);
        CHECK(w.firstFull >= 0 && w.firstFull == w.lastFull && KeepInWindow(4, w) == w.firstFull);
    }

    // A text field's caret: moves by whole UTF-8 characters, types and deletes where it is, the
    // field scrolls sideways to keep it in view, and a tap puts it at the nearest character edge.
    {
        using namespace KeyboardMath;
        std::string s = "Hello";
        size_t c = 3;                                  // Hel|lo
        c = InsertAt(s, c, "X");
        CHECK(s == "HelXlo" && c == 4);
        c = EraseBefore(s, c);
        CHECK(s == "Hello" && c == 3);
        CHECK(EraseBefore(s, 0) == 0 && s == "Hello");   // at the start: nothing to delete
        CHECK(InsertAt(s, std::string::npos, "!") == 6 && s == "Hello!");   // npos: the end
        std::string u = "a\xC3\xA9" "b";                  // a é b
        CHECK(CaretRight(u, 1) == 3 && CaretLeft(u, 3) == 1);
        CHECK(CaretLeft(u, 0) == 0 && CaretRight(u, 4) == 4);
        CHECK(ClampCaret(u, 2) == 1);                     // inside é: back to its start
        CHECK(ClampCaret(u, std::string::npos) == 4);
        c = EraseBefore(u, 3);
        CHECK(u == "ab" && c == 1);                       // deletes all of é
        // Scrolling: 0 while it fits; the caret past the right edge scrolls it into view, and
        // back past the left edge scrolls back; never past the text's end.
        CHECK(ScrollToShow(0, 50, 80, 100) == 0);
        CHECK(ScrollToShow(0, 250, 300, 100) == 150);
        CHECK(ScrollToShow(150, 120, 300, 100) == 120);
        CHECK(ScrollToShow(150, 250, 300, 100) == 150);
        CHECK(ScrollToShow(250, 300, 300, 100) == 200);   // past the end: clamped
        CHECK(ScrollToShow(200, 40, 120, 100) == 20);     // text got shorter
        // Taps: edges are each caret position's x (0 = before the first character).
        const std::vector<int> edges{0, 10, 22, 30};
        CHECK(NearestEdge(edges, -5) == 0);
        CHECK(NearestEdge(edges, 4) == 0 && NearestEdge(edges, 6) == 1);
        CHECK(NearestEdge(edges, 17) == 2 && NearestEdge(edges, 99) == 3);
    }

    // The on-screen keyboard: tap ids <-> keys, and Left / Right over the space bar.
    {
        using namespace KeyboardMath;
        int row = -1, col = -1;
        CHECK(FromTapId(TapId(0, 0), row, col) && row == 0 && col == 0);
        CHECK(FromTapId(TapId(3, 9), row, col) && row == 3 && col == 9);
        CHECK(FromTapId(TapId(2, 31), row, col) && row == 2 && col == 31);
        CHECK(!FromTapId(kTapKeys - 1, row, col));
        CHECK(!FromTapId(0, row, col));
        CHECK(!FromTapId(TapId(kMaxRows, 0), row, col));       // past the last row: not a key
        CHECK(TapId(1, 0) != TapId(0, 31) && TapId(1, 0) > TapId(0, 31));
        const std::string keys = std::string("\x19/") + "     " + ".\x1a";   // ?123 / [space x5] . done
        // Right: onto the space bar, then over all of it in one step.
        CHECK(MoveAcross(keys, 0, 1) == 1);
        // A PC types with its own keyboard; the on-screen keys only show with a controller there.
        CHECK(ShowKeys(false, false, false));   // a handheld: always the keys
        CHECK(!ShowKeys(true, false, true));    // Android: its system keyboard
        CHECK(!ShowKeys(false, true, false));   // a PC, keyboard and mouse
        CHECK(ShowKeys(false, true, true));     // a PC with a controller
        CHECK(TypesKeys(false, true) && TypesKeys(true, false) && !TypesKeys(false, false));
        CHECK(MoveAcross(keys, 1, 1) == 2);
        CHECK(MoveAcross(keys, 2, 1) == 7);
        CHECK(MoveAcross(keys, 4, 1) == 7);    // from the middle of the bar too
        CHECK(MoveAcross(keys, 8, 1) == 8);    // the last key: stays
        // Left: onto the bar lands at its start; from the bar, past it.
        CHECK(MoveAcross(keys, 7, -1) == 2);
        CHECK(MoveAcross(keys, 2, -1) == 1);
        CHECK(MoveAcross(keys, 5, -1) == 1);
        CHECK(MoveAcross(keys, 0, -1) == 0);
        CHECK(MoveAcross("qwerty", 2, 1) == 3 && MoveAcross("qwerty", 2, -1) == 1);
        CHECK(MoveAcross("   ab", 3, -1) == 0);       // a bar at the start: its start
        CHECK(MoveAcross("   ab", 1, -1) == 0);
        // The footer's hints while typing: the keys' controls, or (the system keyboard types) A brings
        // it back and B finishes; a screen's own extras go before B.
        auto joined = [](const std::vector<std::pair<std::string, std::string>>& h) {
            std::string s;
            for (const auto& x : h) s += x.first + "=" + x.second + " ";
            return s;
        };
        CHECK(joined(TypingHints(false, "Done")) == "DPAD=Move A=Type X=Delete B=Done ");
        CHECK(joined(TypingHints(false, "Save", {}, false)) == "A=Type X=Delete B=Save ");
        CHECK(joined(TypingHints(false, "Done", {{"Y", "Filters"}}, false)) == "A=Type X=Delete Y=Filters B=Done ");
        CHECK(joined(TypingHints(true, "Done")) == "A=Keyboard B=Done ");
        CHECK(joined(TypingHints(true, "Save", {}, false)) == "A=Keyboard B=Save ");
        CHECK(joined(TypingHints(true, "Done", {{"Y", "Filters"}})) == "A=Keyboard Y=Filters B=Done ");
    }

    // Filter chips: the label while on the site's "any" option, else "Label: choice"; a field
    // whose first option is a real choice (Sort by: Date) always shows it.
    {
        using namespace GridModel;
        const FilterField region{"Region", {"Select Region", "USA", "Europe"}};
        CHECK(FilterChipLabel(region, 0) == "Region");
        CHECK(FilterChipLabel(region, 2) == "Region: Europe");
        CHECK(FilterChipLabel(region, 9) == "Region: Europe");   // clamped
        CHECK(FilterChipLabel(region, -1) == "Region");
        CHECK(FilterChipLabel({"Region", {"Any region", "Japan"}}, 0) == "Region");
        CHECK(FilterChipLabel({"Genre", {"All", "RPG"}}, 0) == "Genre");
        CHECK(FilterChipLabel({"Genre", {"all genres", "RPG"}}, 0) == "Genre");
        CHECK(FilterChipLabel({"Sort by", {"Date", "Title"}}, 0) == "Sort by: Date");
        CHECK(FilterChipLabel({"Sort by", {"Date", "Title"}}, 1) == "Sort by: Title");
        CHECK(FilterChipLabel({"Order", {}}, 0) == "Order");
        CHECK(FilterIsPlaceholder("Select Genre") && FilterIsPlaceholder("Any") && FilterIsPlaceholder("") && FilterIsPlaceholder("-"));
        CHECK(!FilterIsPlaceholder("Date") && !FilterIsPlaceholder("Allegro") && !FilterIsPlaceholder("Anyway"));
        // Any choice off its first option: the chips are filtering (the Clear chip shows).
        CHECK(!FiltersChosen({0, 0}) && FiltersChosen({0, 2}) && !FiltersChosen({}));
        // Touch ids: chips, the open list's options and the outside never meet.
        CHECK(FilterTapOf(FilterTapChip(0)).kind == FilterTap::Chip && FilterTapOf(FilterTapChip(0)).index == 0);
        CHECK(FilterTapOf(FilterTapChip(kFilterMaxChips - 1)).index == kFilterMaxChips - 1);
        CHECK(FilterTapOf(FilterTapOption(0)).kind == FilterTap::Option && FilterTapOf(FilterTapOption(0)).index == 0);
        CHECK(FilterTapOf(FilterTapOption(kFilterMaxOptions - 1)).index == kFilterMaxOptions - 1);
        CHECK(FilterTapOf(kFilterTapOutside).kind == FilterTap::Outside);
        CHECK(FilterTapOf(-1).kind == FilterTap::None && FilterTapOf(kFilterTapEnd).kind == FilterTap::None);
    }

    if (failures == 0) std::printf("ui tests passed\n");
    return failures ? 1 : 0;
}
