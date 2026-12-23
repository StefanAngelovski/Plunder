#include "LibraryModel.h"

#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>

namespace {
std::string folded(const std::string& s) {
    std::string out = s;
    for (auto& c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}
// A-Z, case aside; the exact text breaks ties so the order never depends on the input's.
bool before(const std::string& a, const std::string& b) {
    const std::string fa = folded(a), fb = folded(b);
    return fa != fb ? fa < fb : a < b;
}
const char* const kOther = "Other";
}  // namespace

const char* const kLibraryTabAll = "All";
const char* const kLibraryTabPc = "PC";

namespace {
bool pcGroup(const LibraryTabGroup& g) { return g.store || g.consoleId == "PC"; }
}  // namespace

std::vector<std::string> LibraryTabs(const std::vector<LibraryTabGroup>& groups) {
    std::vector<std::string> tabs{kLibraryTabAll};
    bool pc = false;
    for (const auto& g : groups) pc = pc || pcGroup(g);
    if (pc) tabs.push_back(kLibraryTabPc);
    for (const auto& g : groups)
        if (!pcGroup(g) && std::find(tabs.begin(), tabs.end(), g.name) == tabs.end()) tabs.push_back(g.name);
    return tabs;
}

namespace {
// LibraryStoreFilters' stores, by option (0 is All, the last is Other).
const char* const kFilterStores[] = {"steam", "epic", "gog", "ubisoft", "itch", "ea"};
constexpr int kFilterStoreCount = (int)(sizeof kFilterStores / sizeof *kFilterStores);
}  // namespace

const std::vector<std::string>& LibraryStoreFilters() {
    static const std::vector<std::string> labels{"All", "Steam", "Epic", "GOG", "Ubisoft", "itch.io", "EA", "Other"};
    return labels;
}

bool LibraryStoreFilterMatch(const std::string& store, int option) {
    if (option <= 0) return true;
    if (option <= kFilterStoreCount) return store == kFilterStores[option - 1];
    for (const char* s : kFilterStores) if (store == s) return false;
    return true;   // Other
}

bool LibraryTitleMatch(const std::string& title, const std::string& query) {
    const std::string t = folded(title), q = folded(query);
    size_t at = 0;
    while (at < q.size()) {
        if (q[at] == ' ') { ++at; continue; }
        size_t end = q.find(' ', at);
        if (end == std::string::npos) end = q.size();
        if (t.find(q.substr(at, end - at)) == std::string::npos) return false;
        at = end;
    }
    return true;
}

bool LibraryGroupInTab(const LibraryTabGroup& group, const std::string& tab) {
    if (tab == kLibraryTabAll) return true;
    if (tab == kLibraryTabPc) return pcGroup(group);
    return !pcGroup(group) && group.name == tab;
}

std::vector<LibraryGroup> GroupLibrary(std::vector<Downloads::InstalledGame> games) {
    std::vector<LibraryGroup> groups;
    for (auto& g : games) {
        const std::string name = g.consoleName.empty() ? kOther : g.consoleName;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const LibraryGroup& x) { return x.consoleName == name; });
        if (it == groups.end()) it = groups.insert(groups.end(), LibraryGroup{name, {}});
        it->games.push_back(std::move(g));
    }
    std::sort(groups.begin(), groups.end(), [](const LibraryGroup& a, const LibraryGroup& b) {
        const bool ao = a.consoleName == kOther, bo = b.consoleName == kOther;
        return ao != bo ? bo : before(a.consoleName, b.consoleName);
    });
    for (auto& grp : groups)
        std::sort(grp.games.begin(), grp.games.end(), [](const Downloads::InstalledGame& a, const Downloads::InstalledGame& b) {
            return a.title != b.title ? before(a.title, b.title) : a.gameUrl < b.gameUrl;
        });
    return groups;
}

// POSIX rather than std::filesystem: the Trimui toolchain's GCC has no <filesystem>.
// Links are not followed (they'd count something twice, or loop).
namespace {
long long treeBytes(const std::string& path, int depth) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0) return 0;   // missing: 0
    if (S_ISREG(st.st_mode)) return (long long)st.st_size;
    if (!S_ISDIR(st.st_mode) || depth > 64) return 0;
    long long total = 0;
    if (DIR* dir = opendir(path.c_str())) {
        while (dirent* e = readdir(dir)) {
            const std::string name = e->d_name;
            if (name == "." || name == "..") continue;
            total += treeBytes(path + "/" + name, depth + 1);
        }
        closedir(dir);
    }
    return total;
}
}  // namespace

long long SizeOnDisk(const std::vector<std::string>& files) {
    long long total = 0;
    for (const auto& f : files) total += treeBytes(f, 0);
    return total;
}

bool LibraryIsRemoving(const std::string& gameUrl, const std::map<std::string, Downloads::InstalledGame>& own,
                       const Downloads::Queue* queue) {
    return own.count(gameUrl) > 0 || (queue && queue->removing(gameUrl));
}
