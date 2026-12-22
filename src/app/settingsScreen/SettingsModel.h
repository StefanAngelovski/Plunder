#pragma once
// Settings' pure parts (no SDL): which rows each group has on this platform, the labels of
// the multi-choice rows, the texts that describe a value ("Auto picks Handheld on this
// screen"), the update states' texts and the cache size line. Unit-tested in tests/UiTests.cpp.
#include <string>
#include <vector>

#include "../../ui/LayoutMath.h"
#include "../../ui/Prefs.h"

namespace SettingsModel {

enum class RowId {
    InterfaceSize, Zoom, CardSize, CoverShape, Theme, Accent, ReduceEffects, Rotation, IntroVideo,   // Interface
    InternetArchive, Vimm, RetroAchievements,                                                  // Sources and accounts
    RomFolders, Artwork, ClearCache,                                                           // Storage
    CheckUpdates, PatchNotes                                                                   // About
};

// How a row is changed: Choice (a segmented control), Toggle (on/off), Swatches (colour dots),
// Open (opens a screen: a chevron), Action (a button on the row).
// Slider: a track with a knob over ChoiceLabels' steps (Zoom).
enum class Control { Choice, Toggle, Swatches, Open, Action, Slider };

struct Row {
    RowId id;
    std::string title;
    Control control;
};
struct Group {
    std::string name;
    std::vector<Row> rows;
};

// The groups and rows, in order. Screen rotation only on Android (the OS can turn the screen).
// desktop (a PC window): Zoom in place of Interface size.
std::vector<Group> Groups(bool android, bool desktop = false);

// The options of a Choice row, in the order of the enum they stand for (Interface size:
// Auto/Compact/Handheld/TV = ui::SizeOverride; Card size: Small/Medium/Big = Art::CardSize;
// Cover shape: Wide/Square/Portrait = Art::CoverShape; Reduce effects: Auto/On/Off =
// ui::Tristate; Screen rotation: Auto/Landscape/Portrait = ui::Rotation). Empty for other rows.
std::vector<std::string> ChoiceLabels(RowId id);

// L/R and Left/Right: the value moved by delta, stopping at the ends. A: the next value, wrapping.
int Step(int value, int count, int delta);
int Cycle(int value, int count);

// Interface size's second line. autoPick = what Auto picks on this screen (PickSizeClass with
// Auto); a portrait screen always uses the portrait layout, whatever is chosen.
std::string InterfaceSizeLine(ui::SizeClass autoPick);
// Reduce effects' second line; slow = the frame monitor has found the device slow.
std::string ReduceEffectsLine(ui::Tristate value, bool slow);
// Screen rotation's second line.
std::string RotationLine(ui::Rotation value);
// RetroAchievements' second line: who is signed in, or what signing in is for.
std::string RetroLine(bool signedIn, const std::string& user, int points);

// "12.4 MB", "980 KB", "0 B" (1024-based, one decimal from MB up).
std::string FormatBytes(long long bytes);
// Clear cache's second line: bytes < 0 while it is being worked out, or while clearing.
std::string CacheLine(long long bytes, bool clearing);

// The updater's states (the flow of UpdateChecker: check, download, install).
enum class UpdateState { Idle, Checking, UpdateAvailable, Downloading, ReadyToInstall, Error };
struct UpdateView {
    UpdateState state = UpdateState::Idle;
    bool checked = false;        // a check finished (Idle then means "up to date")
    std::string installed;       // PLUNDER_VERSION
    std::string latest;          // the release found
    int percent = -1;            // Downloading: 0..100, or -1 when the size is unknown
    bool selfUpdates = true;     // false: the package manager / Flatpak updates the app (Linux)
};
// Check for updates' second line, its button ("" = none while busy) and the header's eyebrow.
std::string UpdateLine(const UpdateView& v);
std::string UpdateButton(const UpdateView& v);
std::string UpdateEyebrow(const UpdateView& v);

// --- The cache folder (POSIX, no <filesystem>: the Trimui's GCC 7 lacks it) ---------------
// Bytes the files under `dir` take (symlinks count as themselves and are never followed).
// Can be slow on an SD card: call it off the UI thread. 0 if dir is missing.
long long DirBytes(const std::string& dir);
// Deletes everything inside `dir`, keeping `dir` itself. Never follows a symlink (the link
// is removed, not what it points to), so nothing outside `dir` is touched. False if
// something couldn't be removed (the rest still is).
bool ClearDirContents(const std::string& dir);

}  // namespace SettingsModel
