#include "Vdf.h"

#include <cctype>
#include <cstdio>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

namespace Stores {

const VdfNode* VdfNode::get(const std::string& key) const {
    for (const auto& kv : children)
        if (kv.first.size() == key.size() && strcasecmp(kv.first.c_str(), key.c_str()) == 0) return &kv.second;
    return nullptr;
}

std::string VdfNode::str(const std::string& key) const {
    const VdfNode* n = get(key);
    return (n && !n->section) ? n->value : "";
}

namespace {
struct Lexer {
    const std::string& s;
    size_t i = 0;
    explicit Lexer(const std::string& text) : s(text) {}

    void skip() {
        for (;;) {
            while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
            if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {   // a comment to the line's end
                while (i < s.size() && s[i] != '\n') ++i;
                continue;
            }
            if (i < s.size() && s[i] == '[') {   // a conditional ("[$WIN32]"): ignored
                while (i < s.size() && s[i] != ']' && s[i] != '\n') ++i;
                if (i < s.size() && s[i] == ']') ++i;
                continue;
            }
            return;
        }
    }
    // Next token: a string (quoted or bare), or "{" / "}" (brace true). False at the end.
    bool next(std::string& tok, bool& brace) {
        skip();
        if (i >= s.size()) return false;
        brace = false;
        tok.clear();
        if (s[i] == '{' || s[i] == '}') { tok = s[i++]; brace = true; return true; }
        if (s[i] == '"') {
            ++i;
            while (i < s.size() && s[i] != '"') {
                if (s[i] == '\\' && i + 1 < s.size()) {
                    const char c = s[i + 1];
                    tok += c == 'n' ? '\n' : c == 't' ? '\t' : c;
                    i += 2;
                } else {
                    tok += s[i++];
                }
            }
            if (i < s.size()) ++i;   // the closing quote
            return true;
        }
        while (i < s.size() && !std::isspace((unsigned char)s[i]) && s[i] != '{' && s[i] != '}' && s[i] != '"') tok += s[i++];
        return true;
    }
};

// Reads key/value pairs into `into` until a "}" (or the end). depth guards against hostile nesting.
void parseBody(Lexer& lx, VdfNode& into, int depth) {
    std::string key, tok;
    bool brace = false;
    while (lx.next(key, brace)) {
        if (brace) {
            if (key == "}") return;
            continue;   // a stray "{": skip it
        }
        if (!lx.next(tok, brace)) return;
        VdfNode child;
        if (brace && tok == "{") {
            child.section = true;
            if (depth < 64) parseBody(lx, child, depth + 1);
        } else if (brace) {
            return;   // "key }": the section ends
        } else {
            child.value = tok;
        }
        into.children.emplace_back(key, std::move(child));
    }
}
}  // namespace

VdfNode ParseVdf(const std::string& text) {
    VdfNode root;
    root.section = true;
    Lexer lx(text);
    parseBody(lx, root, 0);
    return root;
}

VdfNode ReadVdf(const std::string& path) {
    std::string text;
    if (!ReadWholeFile(path, text)) { VdfNode n; n.section = true; return n; }
    return ParseVdf(text);
}

bool ReadWholeFile(const std::string& path, std::string& out) {
    out.clear();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

bool IsDir(const std::string& path) {
    struct stat st{};
    return !path.empty() && stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool IsFile(const std::string& path) {
    struct stat st{};
    return !path.empty() && stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

std::vector<std::string> ListDir(const std::string& dir) {
    std::vector<std::string> names;
    DIR* d = opendir(dir.c_str());
    if (!d) return names;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n != "." && n != "..") names.push_back(n);
    }
    closedir(d);
    return names;
}

}  // namespace Stores
