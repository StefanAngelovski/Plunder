#include "SettingsModel.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace SettingsModel {
namespace {
const std::string kDot = " \xC2\xB7 ";
const std::string kEllipsis = "\xE2\x80\xA6";
}  // namespace

std::vector<Group> Groups(bool android, bool desktop) {
    std::vector<Group> out;
    Group ui{"Interface", {
        {RowId::InterfaceSize, "Interface size", Control::Choice},
        {RowId::CardSize, "Card size", Control::Choice},
        {RowId::CoverShape, "Cover shape", Control::Choice},
        {RowId::Theme, "Theme", Control::Open},
        {RowId::Accent, "Accent colour", Control::Swatches},
        {RowId::ReduceEffects, "Reduce effects", Control::Choice},
    }};
    if (desktop) ui.rows[0] = {RowId::Zoom, "Zoom", Control::Slider};
    if (android) ui.rows.push_back({RowId::Rotation, "Screen rotation", Control::Choice});
    ui.rows.push_back({RowId::IntroVideo, "Intro video", Control::Toggle});
    out.push_back(ui);
    out.push_back({"Sources and accounts", {
        {RowId::InternetArchive, "Internet Archive", Control::Open},
        {RowId::Vimm, "Vimm's Lair", Control::Open},
        {RowId::RetroAchievements, "RetroAchievements", Control::Open},
    }});
    out.push_back({"Storage", {
        {RowId::RomFolders, "ROM folders", Control::Open},
        {RowId::Artwork, "Artwork", Control::Open},
        {RowId::ClearCache, "Clear cache", Control::Action},
    }});
    out.push_back({"About", {
        {RowId::CheckUpdates, "Check for updates", Control::Action},
        {RowId::PatchNotes, "Patch notes", Control::Open},
    }});
    return out;
}

std::vector<std::string> ChoiceLabels(RowId id) {
    switch (id) {
        case RowId::InterfaceSize: return {"Auto", "Compact", "Handheld", "TV"};
        case RowId::CardSize: return {"Small", "Medium", "Big"};
        case RowId::CoverShape: return {"Wide", "Square", "Portrait"};
        case RowId::ReduceEffects: return {"Auto", "On", "Off"};
        case RowId::Rotation: return {"Auto", "Landscape", "Portrait"};
        case RowId::Zoom: {
            std::vector<std::string> out;
            for (int z : ui::ZoomSteps()) out.push_back(std::to_string(z) + "%");
            return out;
        }
        default: return {};
    }
}

int Step(int value, int count, int delta) {
    if (count <= 0) return 0;
    return std::max(0, std::min(count - 1, value + delta));
}

int Cycle(int value, int count) {
    if (count <= 0) return 0;
    return ((value + 1) % count + count) % count;
}

std::string InterfaceSizeLine(ui::SizeClass autoPick) {
    switch (autoPick) {
        case ui::SizeClass::Compact: return "Auto picks Compact on this screen";
        case ui::SizeClass::TV: return "Auto picks TV on this screen";
        case ui::SizeClass::Portrait: return "Applies when the screen is landscape";
        default: return "Auto picks Handheld on this screen";
    }
}

std::string ReduceEffectsLine(ui::Tristate value, bool slow) {
    switch (value) {
        case ui::Tristate::On: return "No blur or glow";
        case ui::Tristate::Off: return "Blur and glow always on";
        default: return slow ? "Auto: on, this device is slow" : "Auto: turns on by itself on slow devices";
    }
}

std::string RetroLine(bool signedIn, const std::string& user, int points) {
    if (!signedIn) return "Sign in to see your achievements on game pages";
    return "Signed in as " + user + " \xC2\xB7 " + std::to_string(points) + " points";
}

std::string RotationLine(ui::Rotation value) {
    switch (value) {
        case ui::Rotation::Landscape: return "Always landscape";
        case ui::Rotation::Portrait: return "Always portrait";
        default: return "Follows the device";
    }
}

std::string FormatBytes(long long bytes) {
    if (bytes < 0) bytes = 0;
    char buf[32];
    if (bytes < 1024) std::snprintf(buf, sizeof buf, "%lld B", bytes);
    else if (bytes < 1024LL * 1024) std::snprintf(buf, sizeof buf, "%lld KB", bytes / 1024);
    else if (bytes < 1024LL * 1024 * 1024) std::snprintf(buf, sizeof buf, "%.1f MB", bytes / (1024.0 * 1024.0));
    else std::snprintf(buf, sizeof buf, "%.1f GB", bytes / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

std::string CacheLine(long long bytes, bool clearing) {
    if (clearing) return "Clearing" + kEllipsis;
    if (bytes < 0) return "Working out the size" + kEllipsis;
    if (bytes == 0) return "Nothing cached";
    return "Covers and media" + kDot + FormatBytes(bytes);
}

std::string UpdateLine(const UpdateView& v) {
    switch (v.state) {
        case UpdateState::Checking: return "Checking for updates" + kEllipsis;
        case UpdateState::UpdateAvailable:
#if defined(PLUNDER_PLATFORM_WINDOWS)
            if (!v.selfUpdates) return "Plunder " + v.latest + " is out: get the new Windows zip from the Releases page";
#else
            if (!v.selfUpdates) return "Plunder " + v.latest + " is out: get the new .deb or .flatpak from the Releases page";
#endif
            return "Plunder " + v.latest + " is out (you have " + v.installed + ")";
        case UpdateState::Downloading:
            return "Downloading " + v.latest + kEllipsis + (v.percent >= 0 ? " " + std::to_string(v.percent) + "%" : "");
        case UpdateState::ReadyToInstall: return v.latest + " is ready: install it to update";
        case UpdateState::Error: return "Couldn't update. Check your connection";
        default: return "Plunder " + v.installed + (v.checked ? kDot + "up to date" : "");
    }
}

std::string UpdateButton(const UpdateView& v) {
    switch (v.state) {
        case UpdateState::UpdateAvailable: return v.selfUpdates ? "Download" : "";
        case UpdateState::ReadyToInstall: return "Install";
        case UpdateState::Error: return "Retry";
        case UpdateState::Checking:
        case UpdateState::Downloading: return "";
        default: return "Check";
    }
}

std::string UpdateEyebrow(const UpdateView& v) {
    const std::string base = "Plunder " + v.installed;
    switch (v.state) {
        case UpdateState::UpdateAvailable:
        case UpdateState::Downloading: return base + kDot + v.latest + " available";
        case UpdateState::ReadyToInstall: return base + kDot + "update ready";
        case UpdateState::Idle: return v.checked ? base + kDot + "up to date" : base;
        default: return base;
    }
}

// ===================== The cache folder ===================== //
long long DirBytes(const std::string& dir) {
    DIR* d = opendir(dir.c_str());
    if (!d) return 0;
    long long total = 0;
    while (dirent* e = readdir(d)) {
        if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")) continue;
        const std::string path = dir + "/" + e->d_name;
        struct stat st;
        if (lstat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) total += DirBytes(path);   // lstat: a link to a folder is not a folder
        else total += (long long)st.st_size;
    }
    closedir(d);
    return total;
}

bool ClearDirContents(const std::string& dir) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    std::vector<std::string> names;   // read first, then delete: no removing while readdir walks
    while (dirent* e = readdir(d))
        if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, "..")) names.push_back(e->d_name);
    closedir(d);
    bool ok = true;
    for (const auto& name : names) {
        const std::string path = dir + "/" + name;
        struct stat st;
        if (lstat(path.c_str(), &st) != 0) { ok = false; continue; }
        if (S_ISDIR(st.st_mode)) {
            if (!ClearDirContents(path) || rmdir(path.c_str()) != 0) ok = false;
        } else if (unlink(path.c_str()) != 0) {   // files and symlinks (the link, not its target)
            ok = false;
        }
    }
    return ok;
}

}  // namespace SettingsModel
