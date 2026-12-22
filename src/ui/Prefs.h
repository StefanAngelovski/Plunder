#pragma once
#include <string>
#include "LayoutMath.h"

namespace ui {

enum class Tristate { Auto, On, Off };
enum class Rotation { Auto, Landscape, Portrait };

// The interface preferences stored in config.json ("ui_size", "reduce_effects",
// "screen_rotation", "disable_intro"). Unknown or missing values read as Auto, except the
// rotation: Landscape (a Portrait choice in the older "rotation" key is kept).
class Prefs {
public:
    // The app's preferences (loaded from AppPath("config.json") by MenuApplication).
    static Prefs& Instance();

    // Reads the keys from the JSON file at `path`. A missing or unreadable file leaves
    // everything Auto and returns true; false only if the file is not a JSON object.
    bool Load(const std::string& path);
    // Writes the keys into the file, keeping every other key it has. False if it can't be written.
    bool Save(const std::string& path) const;

    SizeOverride sizeOverride() const { return size_; }
    void setSizeOverride(SizeOverride v) { size_ = v; }
    Tristate reduceEffects() const { return reduce_; }
    void setReduceEffects(Tristate v) { reduce_ = v; }
    Rotation rotation() const { return rotation_; }
    void setRotation(Rotation v) { rotation_ = v; }
    // "disable_intro" (true: launch.sh and the Android activity skip the intro video).
    // "ui_zoom": a PC window's zoom in percent, one of ZoomSteps() (default 100).
    int zoom() const { return zoom_; }
    void setZoom(int percent) { zoom_ = ZoomStep(percent, 0); }
    bool introDisabled() const { return introDisabled_; }
    void setIntroDisabled(bool v) { introDisabled_ = v; }

private:
    SizeOverride size_ = SizeOverride::Auto;
    Tristate reduce_ = Tristate::Auto;
    Rotation rotation_ = Rotation::Landscape;
    bool introDisabled_ = false;
    int zoom_ = 100;
};

// The orientation to ask the OS for: Auto on a device with its own gamepad (a handheld) means
// Landscape; on a phone or tablet Auto stays Auto (follow the device); an explicit choice wins.
Rotation RequestedRotation(Rotation pref, bool builtInGamepad);

// The screenshot viewer on a portrait screen: turns it landscape while open, back when closed.
// wantLandscape: a screenshot is open; turned: the viewer turned the screen already;
// portraitNow: the screen is taller than wide.
enum class ViewerTurn { None, ToLandscape, Restore };
ViewerTurn ViewerRotation(bool wantLandscape, bool turned, bool portraitNow);

}  // namespace ui
