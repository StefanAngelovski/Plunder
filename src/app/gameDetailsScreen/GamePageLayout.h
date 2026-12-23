#pragma once
// The game page's layout maths (pure: no SDL, no I/O; tested in tests/UiTests.cpp): where the
// hero, the action buttons and the stats sit on each size class, and how the action row fits.
#include <functional>
#include <string>
#include <vector>
#include "../../model/Consoles.h"
#include "../../ui/LayoutMath.h"

namespace GamePage {

// Home's banner art from what the game page found: Steam's wide art (the URL that loaded), else the
// gameplay screenshot, else the title screen; "" when none.
std::string BannerArt(const std::string& loadedHero, const std::string& snapUrl, const std::string& titleUrl);

struct PageLayout {
    bool portrait;
    bool showsHero;             // Steam's wide art replaces the cover (landscape); Portrait keeps
                                // the card's picture, so the top doesn't swap seconds in
    int margin;                 // left and right
    // Landscape: the cover on the right, centred in the band coverTop..coverTop+coverBandH and
    // at most coverMaxW x coverMaxH; the hero text stacks up from buttonsY - textGap; the
    // stats strip (statsH tall) at statsY. Handheld is the reference (today's 1280x720 page).
    int coverTop, coverBandH, coverMaxW, coverMaxH;
    int buttonsY, textGap, statsY, statsH;
    // Portrait: the art band across the top (artH tall, the hero text on its lower part) with
    // the back button and the Sources pill at topControlsY; buttonsY is just under the band.
    int artH, topControlsY;
    int tileH;                  // the Media row's 16:9 tiles
    int maxStats;               // stats in the strip (the rest go to the details card)
    int primaryMinW;            // the Download button's least width (0: as wide as its label)
    int sectionGap;             // between the page's sections below the fold
};

// The page's layout for the current layout (class, canvas, margins). overlayPillBottom: the
// global downloads pill's bottom (ui::kOverlayPillBottom); Portrait's top controls go under it.
PageLayout LayoutFor(const ui::LayoutInfo& L, int overlayPillBottom);

// The action row: the Download button, then nIcons square buttons (iconW wide, gap apart).
// fill (Portrait): the row spans rowW, the Download button taking what the icons leave; when
// that is under its label's width (natural), the Download button gets the whole row and the
// icons wrap to a row below. Otherwise the Download button is max(minW, natural) wide,
// narrowed (never under natural) to keep the row inside rowW, and the icons wrap only if
// even that doesn't fit.
struct ActionRow { int primaryW; bool wrap; };
ActionRow FitActions(int rowW, int natural, int minW, int nIcons, int iconW, int gap, bool fill);

// Landscape: where the stats strip goes, p.statsY moved down by a row of buttons
// (buttonH + gap) when the action row's icons wrapped, so they never meet.
int StatsTop(const PageLayout& p, bool actionsWrapped, int buttonH, int gap);

// The Achievements section's badges: up to `rows` rows of `badge`-wide squares `gap` apart
// across `width` (cols at least 1), the first `shown` of `count` achievements.
struct BadgeGrid { int cols, shown; };
BadgeGrid BadgeGridFor(int width, int badge, int gap, int count, int rows);
// The controller in the section: focus 0..shown-1 is a badge, shown is the View all button.
// The new focus, or kGridLeaveUp / kGridLeaveDown when the move leaves the section.
enum class GridDir { Up, Down, Left, Right };
constexpr int kGridLeaveUp = -1, kGridLeaveDown = -2;
int BadgeGridMove(const BadgeGrid& g, int focus, GridDir d);

// The consoles to pick from for where a game is saved: current first (if it's a console at
// all, even one usable() refuses: it shows what's chosen), then every console usable()
// accepts (this device has a folder for it), in all's order.
std::vector<ConsoleInfo> ConsoleChoices(const std::vector<ConsoleInfo>& all, const std::string& current,
                                        const std::function<bool(const std::string&)>& usable);
// The page has to ask which console a game is for: there's something to download (a link,
// or a check to pass first) and no ROM folder for it.
bool NeedsConsole(const std::string& downloadUrl, const std::string& verifyUrl, const std::string& folder);

}  // namespace GamePage
