#include "GamePageLayout.h"
#include <algorithm>

namespace GamePage {

std::string BannerArt(const std::string& loadedHero, const std::string& snapUrl, const std::string& titleUrl) {
    if (!loadedHero.empty()) return loadedHero;
    return !snapUrl.empty() ? snapUrl : titleUrl;
}

PageLayout LayoutFor(const ui::LayoutInfo& L, int overlayPillBottom) {
    const int W = L.canvas.unitsW, H = L.canvas.unitsH - L.topBarH;   // below the desktop top bar
    PageLayout p{};
    if (L.cls == ui::SizeClass::Portrait) {
        // The GamePhone mockup: 400 of 844 px of art, 20 px margins, 112 px media tiles.
        p.portrait = true;
        p.showsHero = false;
        p.margin = L.marginX;
        p.artH = std::max(300, std::min(H * 47 / 100, 480));
        p.topControlsY = overlayPillBottom + 12;
        p.buttonsY = p.artH + 8;
        p.textGap = 14;
        p.tileH = W * 2 / 7;
        p.maxStats = 3;
        p.primaryMinW = 0;
        p.sectionGap = 24;
        return p;
    }
    // Landscape: the Handheld page (720 units tall) scaled to the canvas height (Compact: 540).
    auto s = [H](int v) { return v * H / 720; };
    p.portrait = false;
    p.showsHero = true;
    p.margin = std::max(L.marginX, W * 6 / 100);
    p.coverTop = s(80);
    p.coverBandH = s(470);
    p.coverMaxW = std::min(s(340), W * 28 / 100);
    p.coverMaxH = s(420);
    p.buttonsY = s(458);
    p.textGap = s(24);
    p.statsY = s(574);
    p.statsH = s(58);
    p.tileH = s(168);
    p.maxStats = 4;
    p.primaryMinW = s(250);
    p.sectionGap = s(44);
    return p;
}

ActionRow FitActions(int rowW, int natural, int minW, int nIcons, int iconW, int gap, bool fill) {
    const int icons = nIcons * (iconW + gap);
    if (fill) {
        const int left = rowW - icons;
        return left >= natural ? ActionRow{left, false} : ActionRow{rowW, nIcons > 0};
    }
    const int wanted = std::max(minW, natural);
    if (wanted + icons <= rowW) return {wanted, false};
    const int narrowed = std::max(natural, rowW - icons);
    if (narrowed + icons <= rowW) return {narrowed, false};
    return {wanted, nIcons > 0};
}

int StatsTop(const PageLayout& p, bool actionsWrapped, int buttonH, int gap) {
    return p.statsY + (actionsWrapped ? buttonH + gap : 0);
}

std::vector<ConsoleInfo> ConsoleChoices(const std::vector<ConsoleInfo>& all, const std::string& current,
                                        const std::function<bool(const std::string&)>& usable) {
    std::vector<ConsoleInfo> out;
    for (const auto& c : all) if (c.id == current) out.push_back(c);
    for (const auto& c : all) if (c.id != current && usable(c.id)) out.push_back(c);
    return out;
}

bool NeedsConsole(const std::string& downloadUrl, const std::string& verifyUrl, const std::string& folder) {
    return folder.empty() && (!downloadUrl.empty() || !verifyUrl.empty());
}

BadgeGrid BadgeGridFor(int width, int badge, int gap, int count, int rows) {
    const int cols = std::max(1, (width + gap) / std::max(1, badge + gap));
    return BadgeGrid{cols, std::max(0, std::min(count, cols * rows))};
}

int BadgeGridMove(const BadgeGrid& g, int focus, GridDir d) {
    const int button = g.shown;
    if (focus >= button) {
        if (d == GridDir::Down) return kGridLeaveDown;
        if (d == GridDir::Up) return g.shown > 0 ? (g.shown - 1) / g.cols * g.cols : kGridLeaveUp;
        return button;
    }
    const int col = focus % g.cols;
    switch (d) {
        case GridDir::Left: return col > 0 ? focus - 1 : focus;
        case GridDir::Right: return col < g.cols - 1 && focus + 1 < g.shown ? focus + 1 : focus;
        case GridDir::Up: return focus >= g.cols ? focus - g.cols : kGridLeaveUp;
        case GridDir::Down: return focus + g.cols < g.shown ? focus + g.cols : button;
    }
    return focus;
}

}  // namespace GamePage
