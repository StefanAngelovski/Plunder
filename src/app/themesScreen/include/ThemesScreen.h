#pragma once
#include <functional>
#include <string>
#include <vector>

#include "../../Screen.h"

// Settings -> Theme: the colour themes as a list of rows (ui::ListRow), each with its palette;
// A (or a tap) applies one at once and saves it (config.json "theme"). The accent colour
// chosen in Settings stays over whichever theme is picked.
class ThemesScreen : public Screen {
public:
    explicit ThemesScreen(std::function<void()> onBack = nullptr);
    // The name shown for a theme id ("default" -> "Plunder").
    static std::string ThemeName(const std::string& themeId);
    static std::string getCurrentTheme();
    static void setCurrentTheme(const std::string& themeId);

    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;
    bool scrollBy(int dyPixels) override;
    bool scrollToFraction(float fraction) override;

private:
    struct Option {
        std::string id, name, line;
    };
    void apply(int index);
    void back(MenuSystem& menuSystem);

    std::function<void()> onBack_;
    std::vector<Option> themes_;
    int focus_ = 0;
    float scroll_ = 0, maxScroll_ = 0;
    bool reveal_ = true;
    int lastCls_ = -1;
};
