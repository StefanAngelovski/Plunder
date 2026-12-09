#include "ArtPacks.h"

#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <sys/stat.h>

#include <json-c/json.h>

#include "../utils/include/Archive.h"

namespace Art {
namespace {

std::string jsonString(json_object* o, const char* name) {
    json_object* v = nullptr;
    if (!json_object_object_get_ex(o, name, &v) || !json_object_is_type(v, json_type_string)) return "";
    return json_object_get_string(v);
}
long long jsonInt(json_object* o, const char* name) {
    json_object* v = nullptr;
    if (!json_object_object_get_ex(o, name, &v)) return 0;
    return json_object_get_int64(v);
}

bool isDir(const std::string& p) { struct stat st{}; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool isFile(const std::string& p) { struct stat st{}; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

std::string readVersion(const std::string& dir) {
    std::ifstream in(dir + "/version");
    std::string v;
    std::getline(in, v);
    return v;
}

}  // namespace

Manifest ParseManifest(const std::string& json) {
    Manifest m;
    json_tokener* tok = json_tokener_new();
    json_object* root = json_tokener_parse_ex(tok, json.c_str(), (int)json.size());
    const bool parsed = root && json_tokener_get_error(tok) == json_tokener_success;
    json_tokener_free(tok);
    if (!parsed || !json_object_is_type(root, json_type_object)) {
        if (root) json_object_put(root);
        m.error = "The pack list couldn't be read.";
        return m;
    }
    m.keyVersion = (int)jsonInt(root, "keyVersion");
    json_object* list = nullptr;
    if (!json_object_object_get_ex(root, "packs", &list) || !json_object_is_type(list, json_type_array)) {
        json_object_put(root);
        m.error = "The pack list is empty.";
        return m;
    }
    for (size_t i = 0; i < json_object_array_length(list); ++i) {
        json_object* o = json_object_array_get_idx(list, i);
        PackInfo p;
        p.key = jsonString(o, "key");
        if (p.key.empty()) continue;
        p.name = jsonString(o, "name");
        if (p.name.empty()) p.name = p.key;
        p.url = jsonString(o, "url");
        p.sha256 = jsonString(o, "sha256");
        p.version = jsonString(o, "version");
        p.covers = (int)jsonInt(o, "covers");
        p.bytes = jsonInt(o, "bytes");
        m.packs.push_back(p);
    }
    json_object_put(root);
    m.ok = true;
    return m;
}

std::string PackKeyFor(const std::string& folderKey) {
    // Plunder's console folder keys are the same on every OS (Knulli maps them to its
    // own folder names in Platform::RomDir), so a pack is named after the key itself.
    return folderKey;
}

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// Hidden entries and the files/folders firmwares keep in empty system folders
// (Knulli/Batocera "_info.txt", "gamelist.xml", artwork folders, Trimui "Imgs").
bool firmwareEntry(const std::string& name, bool isFolder) {
    if (name.empty() || name[0] == '.' || name[0] == '_') return true;
    const std::string n = lower(name);
    if (isFolder) {
        for (const char* f : {"imgs", "images", "media", "videos", "manuals", "snap", "snaps", "boxart", "thumbnails"})
            if (n == f) return true;
        return false;
    }
    const size_t dot = n.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string ext = n.substr(dot + 1);
    for (const char* e : {"txt", "xml", "cfg", "ini", "json", "md", "pdf", "png", "jpg", "jpeg", "webp", "gif", "bmp", "mp4", "db", "log"})
        if (ext == e) return true;
    return false;
}
}  // namespace

bool FolderHasGames(const std::string& dir) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    bool found = false;
    std::vector<std::string> subdirs;
    while (dirent* e = readdir(d)) {
        const std::string p = dir + "/" + e->d_name;
        const bool folder = isDir(p);
        if (firmwareEntry(e->d_name, folder)) continue;
        if (!folder && isFile(p)) { found = true; break; }
        if (folder) subdirs.push_back(p);
    }
    closedir(d);
    for (size_t i = 0; !found && i < subdirs.size(); ++i) {
        DIR* s = opendir(subdirs[i].c_str());
        if (!s) continue;
        while (dirent* e = readdir(s)) {
            const std::string p = subdirs[i] + "/" + e->d_name;
            if (!firmwareEntry(e->d_name, false) && isFile(p)) { found = true; break; }
        }
        closedir(s);
    }
    return found;
}

Store::Store(std::string root) : root_(std::move(root)) {
    mkdir(root_.c_str(), 0755);
    char real[PATH_MAX];
    if (realpath(root_.c_str(), real)) root_ = real;
    Reload();
}

void Store::Reload() {
    std::map<std::string, std::shared_ptr<const Pack>> packs;
    if (DIR* d = opendir(root_.c_str())) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;   // staging / old copies / . / ..
            const std::string dir = root_ + "/" + e->d_name;
            if (!isDir(dir)) continue;
            auto pack = std::make_shared<Pack>();
            if (!pack->index.Load(dir + "/index.tsv") || pack->index.KeyVersion() != kKeyVersion) continue;
            pack->version = readVersion(dir);
            packs[e->d_name] = pack;
        }
        closedir(d);
    }
    std::lock_guard<std::mutex> l(m_);
    packs_.swap(packs);
}

std::string Store::CoverPath(const std::string& folderKey, const std::string& title) const {
    std::shared_ptr<const Pack> pack;
    const std::string key = PackKeyFor(folderKey);
    {
        std::lock_guard<std::mutex> l(m_);
        auto it = packs_.find(key);
        if (it == packs_.end()) return "";
        pack = it->second;
    }
    const std::string file = pack->index.Find(title);
    if (file.empty()) return "";
    const std::string path = root_ + "/" + key + "/covers/" + file;
    return isFile(path) ? path : "";
}

std::map<std::string, std::string> Store::Installed() const {
    std::map<std::string, std::string> out;
    std::lock_guard<std::mutex> l(m_);
    for (const auto& kv : packs_) out[kv.first] = kv.second->version;
    return out;
}

Downloads::InstallResult Store::Install(const std::string& zipPath, const std::string& key, const std::string& version) {
    Downloads::InstallResult r;
    if (key.empty() || key.find('/') != std::string::npos || key[0] == '.') { r.text = "Bad pack name."; return r; }
    const std::string staging = root_ + "/.staging-" + key, old = root_ + "/.old-" + key, dest = root_ + "/" + key;
    Downloads::RemoveTree(staging);
    std::string error;
    if (!Archive::Extract(zipPath, staging, &error)) {
        Downloads::RemoveTree(staging);
        r.text = "Couldn't unpack the covers" + (error.empty() ? std::string(".") : ": " + error);
        return r;
    }
    Index check;
    if (!check.Load(staging + "/index.tsv") || check.KeyVersion() != kKeyVersion) {
        Downloads::RemoveTree(staging);
        r.text = check.KeyVersion() > kKeyVersion ? "These covers need a newer Plunder." : "The cover pack is damaged.";
        return r;
    }
    // A pack carried over from an earlier week has its own version file; it wins over
    // the release tag in the URL (otherwise the pack would always look out of date).
    if (readVersion(staging).empty()) { std::ofstream(staging + "/version") << version << "\n"; }
    Downloads::RemoveTree(old);
    const bool hadOld = isDir(dest);
    if (hadOld && std::rename(dest.c_str(), old.c_str()) != 0) {
        Downloads::RemoveTree(staging);
        r.text = "Couldn't replace the old covers.";
        return r;
    }
    if (std::rename(staging.c_str(), dest.c_str()) != 0) {
        if (hadOld) std::rename(old.c_str(), dest.c_str());   // put the old pack back
        Downloads::RemoveTree(staging);
        r.text = "Couldn't install the covers.";
        return r;
    }
    Downloads::RemoveTree(old);
    Reload();
    r.ok = true;
    r.text = key + " covers installed";
    return r;
}

bool Store::Remove(const std::string& key) {
    if (key.empty() || key.find('/') != std::string::npos || key[0] == '.') return false;
    {
        std::lock_guard<std::mutex> l(m_);
        packs_.erase(key);   // lookups stop before the files go
    }
    Downloads::RemoveTree(root_ + "/" + key);
    Reload();
    return !isDir(root_ + "/" + key);
}

void ApplyCovers(std::vector<ListItem>& items, size_t from, const std::string& defaultKey,
                 const std::function<std::string(const std::string& consoleLabel)>& keyFor, const Store& store) {
    if (store.Installed().empty()) return;   // the common case: no packs, nothing to do
    std::map<std::string, std::string> keys;   // console label -> folder key (a list has a handful)
    for (size_t i = from; i < items.size(); ++i) {
        ListItem& item = items[i];
        std::string key = defaultKey;
        if (!item.console.empty()) {
            auto it = keys.find(item.console);
            if (it == keys.end()) it = keys.emplace(item.console, keyFor ? keyFor(item.console) : "").first;
            key = it->second;
        }
        if (key.empty()) continue;
        const std::string path = store.CoverPath(key, item.label);
        if (!path.empty()) item.imagePath = path;
    }
}

}  // namespace Art
