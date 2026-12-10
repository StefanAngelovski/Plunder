#include "SiteStats.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include <json-c/json.h>

namespace Downloads {

SiteStats::SiteStats(std::string path) : path_(std::move(path)) {
    if (path_.empty()) return;
    std::ifstream in(path_);
    if (!in) return;
    std::stringstream ss;
    ss << in.rdbuf();
    json_object* root = json_tokener_parse(ss.str().c_str());
    if (!root) return;
    json_object* sites = nullptr;
    if (json_object_object_get_ex(root, "sites", &sites) && json_object_is_type(sites, json_type_object)) {
        json_object_object_foreach(sites, name, obj) {
            Site s;
            json_object* v = nullptr;
            if (json_object_object_get_ex(obj, "speed", &v)) s.speed = json_object_get_double(v);
            if (json_object_object_get_ex(obj, "ok", &v)) s.ok = json_object_get_int(v);
            if (json_object_object_get_ex(obj, "failed", &v)) s.failed = json_object_get_int(v);
            sites_[name] = s;
        }
    }
    json_object_put(root);
}

void SiteStats::Record(const std::string& site, double bytesPerSecond, bool ok) {
    std::lock_guard<std::mutex> l(m_);
    Site& s = sites_[site];
    if (ok) {
        ++s.ok;
        if (bytesPerSecond > 0) s.speed = s.speed > 0 ? 0.7 * s.speed + 0.3 * bytesPerSecond : bytesPerSecond;
    } else {
        ++s.failed;
    }
    save();
}

bool SiteStats::Known(const std::string& site) const {
    std::lock_guard<std::mutex> l(m_);
    auto it = sites_.find(site);
    return it != sites_.end() && it->second.ok > 0;
}

double SiteStats::Speed(const std::string& site) const {
    std::lock_guard<std::mutex> l(m_);
    auto it = sites_.find(site);
    return it == sites_.end() ? 0 : it->second.speed;
}

int SiteStats::Successes(const std::string& site) const {
    std::lock_guard<std::mutex> l(m_);
    auto it = sites_.find(site);
    return it == sites_.end() ? 0 : it->second.ok;
}

int SiteStats::Failures(const std::string& site) const {
    std::lock_guard<std::mutex> l(m_);
    auto it = sites_.find(site);
    return it == sites_.end() ? 0 : it->second.failed;
}

void SiteStats::save() const {   // m_ held
    if (path_.empty()) return;
    json_object* root = json_object_new_object();
    json_object* sites = json_object_new_object();
    for (const auto& kv : sites_) {
        json_object* o = json_object_new_object();
        json_object_object_add(o, "speed", json_object_new_double(kv.second.speed));
        json_object_object_add(o, "ok", json_object_new_int(kv.second.ok));
        json_object_object_add(o, "failed", json_object_new_int(kv.second.failed));
        json_object_object_add(sites, kv.first.c_str(), o);
    }
    json_object_object_add(root, "sites", sites);
    const std::string tmp = path_ + ".tmp";
    {
        std::ofstream out(tmp);
        out << json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY);
    }
    std::rename(tmp.c_str(), path_.c_str());
    json_object_put(root);
}

}  // namespace Downloads
