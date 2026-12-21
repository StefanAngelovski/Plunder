#include "SteamAppInfo.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace Stores {
namespace {
constexpr uint32_t kMagic27 = 0x07564427, kMagic28 = 0x07564428, kMagic29 = 0x07564429;

uint32_t u32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

struct Reader {
    const unsigned char* d;
    size_t n, i = 0;
    const std::vector<std::string>* strings;
    bool ok = true;

    bool need(size_t k) { if (i + k > n) ok = false; return ok; }
    std::string cstr() {
        const size_t start = i;
        while (i < n && d[i]) ++i;
        if (i >= n) { ok = false; return ""; }
        std::string s((const char*)d + start, i - start);
        ++i;
        return s;
    }
    std::string key() {
        if (!strings) return cstr();
        if (!need(4)) return "";
        const uint32_t idx = u32(d + i);
        i += 4;
        if (idx >= strings->size()) { ok = false; return ""; }
        return (*strings)[idx];
    }
};

void parseMap(Reader& r, VdfNode& into, int depth) {
    while (r.ok && r.need(1)) {
        const unsigned char type = r.d[r.i++];
        if (type == 0x08 || type == 0x0B) return;   // the map's end
        std::string k = r.key();
        if (!r.ok) return;
        VdfNode child;
        switch (type) {
            case 0x00:
                child.section = true;
                if (depth > 64) { r.ok = false; return; }
                parseMap(r, child, depth + 1);
                break;
            case 0x01: child.value = r.cstr(); break;
            case 0x02: case 0x03: case 0x04: case 0x06:   // int32, float, pointer, colour
                if (!r.need(4)) return;
                if (type == 0x02) child.value = std::to_string((int32_t)u32(r.d + r.i));
                r.i += 4;
                break;
            case 0x05:   // UTF-16 string: skipped (Steam doesn't use it for names)
                while (r.need(2) && (r.d[r.i] || r.d[r.i + 1])) r.i += 2;
                if (r.ok) r.i += 2;
                break;
            case 0x07: case 0x0A:   // uint64, int64
                if (!r.need(8)) return;
                r.i += 8;
                break;
            default: r.ok = false; return;   // a type not known: stop rather than misread
        }
        into.children.emplace_back(std::move(k), std::move(child));
    }
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
}  // namespace

VdfNode ParseBinaryVdf(const unsigned char* data, size_t size, const std::vector<std::string>* strings) {
    VdfNode root;
    root.section = true;
    Reader r{data, size, 0, strings};
    parseMap(r, root, 0);
    return root;
}

std::map<uint32_t, SteamAppInfo> ReadSteamAppInfo(const std::string& path, const std::map<uint32_t, bool>* wanted) {
    std::map<uint32_t, SteamAppInfo> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    unsigned char head[16];
    if (std::fread(head, 1, 8, f) != 8) { std::fclose(f); return out; }
    const uint32_t magic = u32(head);
    if (magic != kMagic27 && magic != kMagic28 && magic != kMagic29) { std::fclose(f); return out; }

    // 0x29: the keys' string table, at the offset after the universe.
    std::vector<std::string> strings;
    if (magic == kMagic29) {
        if (std::fread(head + 8, 1, 8, f) != 8) { std::fclose(f); return out; }
        long long off = 0;
        for (int b = 7; b >= 0; --b) off = (off << 8) | head[8 + b];
        const long here = std::ftell(f);
        if (off <= 0 || std::fseek(f, (long)off, SEEK_SET) != 0) { std::fclose(f); return out; }
        unsigned char cnt[4];
        if (std::fread(cnt, 1, 4, f) != 4) { std::fclose(f); return out; }
        const uint32_t count = u32(cnt);
        std::string cur;
        int c;
        while (strings.size() < count && (c = std::fgetc(f)) != EOF) {
            if (c == 0) { strings.push_back(cur); cur.clear(); }
            else cur += (char)c;
        }
        if (strings.size() != count) { std::fclose(f); return out; }
        std::fseek(f, here, SEEK_SET);
    }

    // Per app: id, size, then `size` bytes: info state, last updated, PICS token, SHA-1,
    // change number, [binary SHA-1 (0x28+)], the binary KeyValues.
    const size_t headerLen = 4 + 4 + 8 + 20 + 4 + (magic == kMagic27 ? 0 : 20);
    std::vector<unsigned char> blob;
    for (;;) {
        unsigned char idb[4];
        if (std::fread(idb, 1, 4, f) != 4) break;
        const uint32_t appid = u32(idb);
        if (appid == 0) break;   // the end
        unsigned char szb[4];
        if (std::fread(szb, 1, 4, f) != 4) break;
        const uint32_t size = u32(szb);
        if (size < headerLen || size > (64u << 20)) break;   // a broken file: stop
        if (wanted && !wanted->empty() && !wanted->count(appid)) {
            if (std::fseek(f, (long)size, SEEK_CUR) != 0) break;
            continue;
        }
        blob.resize(size);
        if (std::fread(blob.data(), 1, size, f) != size) break;
        const VdfNode root = ParseBinaryVdf(blob.data() + headerLen, size - headerLen, magic == kMagic29 ? &strings : nullptr);
        const VdfNode* app = root.get("appinfo");
        const VdfNode* common = app ? app->get("common") : nullptr;
        if (!common) continue;
        SteamAppInfo info;
        info.name = common->str("name");
        info.type = lower(common->str("type"));
        if (!info.name.empty()) out[appid] = std::move(info);
    }
    std::fclose(f);
    return out;
}

}  // namespace Stores
