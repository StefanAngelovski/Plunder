// Pure UI maths tests (type scale, later layout). Built and run by tests/run.sh from the repo root.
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

// Type.cpp's Font() opens real fonts; the tests only need SpecFor, so stub the loader.
namespace UiUtils {
TTF_Font* GetFont(int, Weight) { return nullptr; }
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
    const Style all[] = {Style::Display, Style::Title, Style::Heading, Style::Body, Style::Label, Style::Caption};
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
        CHECK(p.rotation() == Rotation::Auto);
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
        std::ofstream(path) << "{\"ui_size\": \"huge\", \"reduce_effects\": 5, \"rotation\": \"sideways\"}";
        Prefs p;
        CHECK(p.Load(path));
        CHECK(p.sizeOverride() == SizeOverride::Auto);
        CHECK(p.reduceEffects() == Tristate::Auto);
        CHECK(p.rotation() == Rotation::Auto);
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
        CHECK(GridFor(1184, CoverShape::Portrait, CardSize::Small, SizeClass::Compact).columns == 5);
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

    if (failures == 0) std::printf("ui tests passed\n");
    return failures ? 1 : 0;
}
