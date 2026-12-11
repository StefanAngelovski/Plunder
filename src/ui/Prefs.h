#pragma once
#include <string>
#include "LayoutMath.h"

namespace ui {

enum class Tristate { Auto, On, Off };
enum class Rotation { Auto, Landscape, Portrait };

// The interface preferences stored in config.json ("ui_size", "reduce_effects",
// "rotation"). Unknown or missing values read as Auto.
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

private:
    SizeOverride size_ = SizeOverride::Auto;
    Tristate reduce_ = Tristate::Auto;
    Rotation rotation_ = Rotation::Auto;
};

// The orientation to ask the OS for: Auto on a device with its own gamepad (a handheld) means
// Landscape; on a phone or tablet Auto stays Auto (follow the device); an explicit choice wins.
Rotation RequestedRotation(Rotation pref, bool builtInGamepad);

}  // namespace ui
