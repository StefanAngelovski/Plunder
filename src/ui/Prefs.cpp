#include "Prefs.h"
#include <json-c/json.h>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace ui {
namespace {
constexpr const char* kSize = "ui_size";
constexpr const char* kReduce = "reduce_effects";
constexpr const char* kRotation = "screen_rotation";   // default Landscape
constexpr const char* kOldRotation = "rotation";       // before 4.0.1: default Auto
constexpr const char* kIntro = "disable_intro";
constexpr const char* kZoom = "ui_zoom";

const char* const kSizeNames[] = {"auto", "compact", "handheld", "tv"};
const char* const kTristateNames[] = {"auto", "on", "off"};
const char* const kRotationNames[] = {"auto", "landscape", "portrait"};

// The index of the string value of `key` in names[count], or 0 (Auto) if absent or unknown.
int readEnum(json_object* cfg, const char* key, const char* const* names, int count) {
    json_object* v = nullptr;
    if (!json_object_object_get_ex(cfg, key, &v) || !json_object_is_type(v, json_type_string)) return 0;
    const char* s = json_object_get_string(v);
    for (int i = 0; i < count; ++i) if (std::strcmp(s, names[i]) == 0) return i;
    return 0;
}

void writeEnum(json_object* cfg, const char* key, const char* name) {
    json_object_object_add(cfg, key, json_object_new_string(name));
}
}  // namespace

Prefs& Prefs::Instance() {
    static Prefs prefs;
    return prefs;
}

bool Prefs::Load(const std::string& path) {
    *this = Prefs();
    json_object* cfg = json_object_from_file(path.c_str());
    if (!cfg) return true;   // no file yet
    if (!json_object_is_type(cfg, json_type_object)) { json_object_put(cfg); return false; }
    size_ = (SizeOverride)readEnum(cfg, kSize, kSizeNames, 4);
    reduce_ = (Tristate)readEnum(cfg, kReduce, kTristateNames, 3);
    // Screen rotation: Landscape unless chosen (an unknown value too). The older key only keeps
    // a Portrait choice: its Auto was the default, now Landscape.
    json_object* rot = nullptr;
    if (json_object_object_get_ex(cfg, kRotation, &rot)) {
        const char* r = json_object_is_type(rot, json_type_string) ? json_object_get_string(rot) : "";
        for (int i = 0; i < 3; ++i) if (std::strcmp(r, kRotationNames[i]) == 0) rotation_ = (Rotation)i;
    } else if (readEnum(cfg, kOldRotation, kRotationNames, 3) == (int)Rotation::Portrait) {
        rotation_ = Rotation::Portrait;
    }
    json_object* zoom = nullptr;
    if (json_object_object_get_ex(cfg, kZoom, &zoom) && json_object_is_type(zoom, json_type_int))
        zoom_ = ZoomStep(json_object_get_int(zoom), 0);
    json_object* intro = nullptr;
    introDisabled_ = json_object_object_get_ex(cfg, kIntro, &intro) && json_object_get_boolean(intro);
    json_object_put(cfg);
    return true;
}

bool Prefs::Save(const std::string& path) const {
    json_object* cfg = json_object_from_file(path.c_str());
    if (!cfg) {
        struct stat st;
        if (stat(path.c_str(), &st) == 0) return false;   // exists but doesn't parse: leave it alone
        cfg = json_object_new_object();
    } else if (!json_object_is_type(cfg, json_type_object)) {
        json_object_put(cfg);
        return false;
    }
    writeEnum(cfg, kSize, kSizeNames[(int)size_]);
    writeEnum(cfg, kReduce, kTristateNames[(int)reduce_]);
    writeEnum(cfg, kRotation, kRotationNames[(int)rotation_]);
    json_object_object_add(cfg, kIntro, json_object_new_boolean(introDisabled_));
    json_object_object_add(cfg, kZoom, json_object_new_int(zoom_));
    // Write beside the file and rename, so a failed write never leaves config.json half-written.
    const std::string tmp = path + ".tmp";
    bool ok = json_object_to_file_ext(tmp.c_str(), cfg, JSON_C_TO_STRING_PRETTY) == 0;
    json_object_put(cfg);
    if (ok) ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

Rotation RequestedRotation(Rotation pref, bool builtInGamepad) {
    return pref == Rotation::Auto && builtInGamepad ? Rotation::Landscape : pref;
}

ViewerTurn ViewerRotation(bool wantLandscape, bool turned, bool portraitNow) {
    if (wantLandscape && !turned && portraitNow) return ViewerTurn::ToLandscape;
    if (!wantLandscape && turned) return ViewerTurn::Restore;
    return ViewerTurn::None;
}

}  // namespace ui
