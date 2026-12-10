// Plunder cover pack tool (used by the plunder-art repo's weekly workflow).
//
//   artpack index NAMES.txt OUT_DIR
//       NAMES: libretro box art names (file names without ".png"), one per line.
//       Writes OUT_DIR/index.tsv  ("#plunder-art<TAB>keyVersion<TAB>N", then key<TAB>cover file)
//       and    OUT_DIR/fetch.tsv  (libretro name<TAB>cover file: the covers the pack needs).
//
//   artpack report PACKS_DIR CATALOG.tsv CONSOLEMAP.tsv
//       How many catalog games of each console/site find a cover in PACKS_DIR/<KEY>/index.tsv,
//       with the app's own matching. CONSOLEMAP: device folder key<TAB>pack key.
//       Prints a Markdown table.
//
//   artpack media TREE_PATHS.txt TRAILERS.tsv REPO OUT.tsv
//       TREE_PATHS: the libretro repo's file paths (Named_Snaps/<name>.png, Named_Titles/<name>.png).
//       TRAILERS: LaunchBox name<TAB>video URL<TAB>alternate names (|-separated), see plunder-art
//       tools/lb-trailers.py. Writes the console's media index: "#plunder-art<TAB>keyVersion<TAB>N",
//       "#repo<TAB>REPO", then key<TAB>libretro name<TAB>flags (t title, s snap)<TAB>trailer
//       (a YouTube ID or a video URL; may be empty).
//
// Matching lives in src/art/ArtMatch (shared with the app).

#include "art/ArtMatch.h"
#include "app/consolePolicies/ConsoleFolderMap.h"

#include <cctype>
#include <cstdio>
#include <unistd.h>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <sys/stat.h>
#include <tuple>
#include <vector>

namespace {

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> f;
    size_t start = 0;
    for (size_t p; (p = line.find('\t', start)) != std::string::npos; start = p + 1) f.push_back(line.substr(start, p - start));
    f.push_back(line.substr(start));
    return f;
}

int index(const std::string& namesPath, const std::string& outDir) {
    std::ifstream in(namesPath);
    if (!in) { std::fprintf(stderr, "cannot read %s\n", namesPath.c_str()); return 1; }
    std::vector<std::string> names;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) names.push_back(line);
    }
    mkdir(outDir.c_str(), 0755);
    std::ofstream idx(outDir + "/index.tsv"), fetch(outDir + "/fetch.tsv");
    if (!idx || !fetch) { std::fprintf(stderr, "cannot write to %s\n", outDir.c_str()); return 1; }
    idx << "#plunder-art\tkeyVersion\t" << Art::kKeyVersion << "\n";
    std::set<std::string> fetched;
    const auto chosen = Art::ChooseCovers(names);
    for (const auto& kv : chosen) {
        const std::string file = Art::CoverFileName(kv.second);
        idx << kv.first << "\t" << file << "\n";
        if (fetched.insert(kv.second).second) fetch << kv.second << "\t" << file << "\n";
    }
    std::printf("covers %zu (from %zu names)\n", fetched.size(), names.size());
    return 0;
}

// "AbCdEfGhIjK" from YouTube watch / youtu.be / embed / shorts links; other URLs as they are.
std::string trailerOf(const std::string& url) {
    static const char* marks[] = {"youtube.com/watch?v=", "youtube.com/watch?feature=player_embedded&v=", "youtu.be/",
                                  "youtube.com/embed/", "youtube.com/shorts/", "youtube.com/v/"};
    for (const char* m : marks) {
        size_t p = url.find(m);
        if (p == std::string::npos) continue;
        p += std::string(m).size();
        std::string id;
        while (p < url.size() && (std::isalnum((unsigned char)url[p]) || url[p] == '-' || url[p] == '_')) id += url[p++];
        return id.size() == 11 ? id : "";
    }
    if (url.rfind("https://", 0) == 0) return url;
    return "";
}

int media(const std::string& treePath, const std::string& trailersPath, const std::string& repo, const std::string& outPath) {
    std::ifstream tree(treePath);
    if (!tree) { std::fprintf(stderr, "cannot read %s\n", treePath.c_str()); return 1; }
    std::map<std::string, std::string> flags;   // libretro name -> "t", "s", "ts"
    for (std::string line; std::getline(tree, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const bool title = line.rfind("Named_Titles/", 0) == 0, snap = line.rfind("Named_Snaps/", 0) == 0;
        if ((!title && !snap) || line.size() < 4 || line.compare(line.size() - 4, 4, ".png") != 0) continue;
        const std::string name = line.substr(line.find('/') + 1, line.size() - line.find('/') - 5);
        if (name.empty() || !Art::IsRetail(name)) continue;
        std::string& f = flags[name];
        if (title && f.find('t') == std::string::npos) f = "t" + f;
        if (snap && f.find('s') == std::string::npos) f += "s";
    }
    // Per key: best region, then the most pictures, then the shortest name.
    std::map<std::string, std::string> chosen;
    for (const auto& kv : flags) {
        const std::string key = Art::Key(kv.first);
        if (key.empty()) continue;
        auto it = chosen.find(key);
        if (it == chosen.end()) { chosen[key] = kv.first; continue; }
        const std::string& old = it->second;
        auto rank = [&](const std::string& n) { return std::make_tuple(Art::RegionRank(n), -(int)flags[n].size(), n.size(), n); };
        if (rank(kv.first) < rank(old)) it->second = kv.first;
    }
    std::map<std::string, std::string> trailers;   // key -> trailer (first LaunchBox entry wins)
    {
        std::ifstream in(trailersPath);
        for (std::string line; std::getline(in, line);) {
            auto f = split(line);
            if (f.size() < 2) continue;
            const std::string t = trailerOf(f[1]);
            if (t.empty()) continue;
            std::vector<std::string> names{f[0]};
            if (f.size() >= 3) {
                size_t start = 0;
                for (size_t p; (p = f[2].find('|', start)) != std::string::npos; start = p + 1) names.push_back(f[2].substr(start, p - start));
                names.push_back(f[2].substr(start));
            }
            for (const auto& n : names) {
                const std::string k = Art::Key(n);
                if (!k.empty()) trailers.emplace(k, t);
            }
        }
    }
    std::ofstream out(outPath);
    if (!out) { std::fprintf(stderr, "cannot write %s\n", outPath.c_str()); return 1; }
    out << "#plunder-art\tkeyVersion\t" << Art::kKeyVersion << "\n#repo\t" << repo << "\n";
    size_t withTrailer = 0;
    for (const auto& kv : chosen) {
        auto t = trailers.find(kv.first);
        const std::string trailer = t == trailers.end() ? "" : t->second;
        withTrailer += !trailer.empty();
        out << kv.first << "\t" << kv.second << "\t" << flags[kv.second] << "\t" << trailer << "\n";
    }
    std::printf("media %zu games, %zu with a trailer\n", chosen.size(), withTrailer);
    return 0;
}

int report(const std::string& packsDir, const std::string& catalogPath, const std::string& mapPath) {
    // The console map logs to stdout; the table is published as-is, so send
    // everything but the table to stderr.
    std::fflush(stdout);
    const int table = dup(1);
    dup2(2, 1);
    std::map<std::string, std::string> packFor;   // folder key -> pack key
    {
        std::ifstream in(mapPath);
        for (std::string line; std::getline(in, line);) {
            auto f = split(line);
            if (f.size() >= 2 && !f[0].empty()) packFor[f[0]] = f[1];
        }
    }
    std::map<std::string, Art::Index> packs;
    std::map<std::pair<std::string, std::string>, std::string> consoleLabel;   // (site, url) -> label
    std::map<std::tuple<std::string, std::string>, std::pair<int, int>> counts; // (pack, site) -> matched, total
    std::ifstream in(catalogPath);
    if (!in) { std::fprintf(stderr, "cannot read %s\n", catalogPath.c_str()); return 1; }
    for (std::string line; std::getline(in, line);) {
        auto f = split(line);
        if (f.empty()) continue;
        if (f[0] == "C" && f.size() >= 4) { consoleLabel[{f[1], f[3]}] = f[2]; continue; }
        if (f[0] != "G" || f.size() < 4) continue;
        auto label = consoleLabel.find({f[1], f[2]});
        if (label == consoleLabel.end()) continue;
        auto pk = packFor.find(getFolderForScrapedConsole(label->second));
        if (pk == packFor.end()) continue;
        auto it = packs.find(pk->second);
        if (it == packs.end()) {
            it = packs.emplace(pk->second, Art::Index()).first;
            it->second.Load(packsDir + "/" + pk->second + "/index.tsv");
        }
        if (it->second.Size() == 0) continue;
        auto& c = counts[std::make_tuple(pk->second, f[1])];
        ++c.second;
        if (!it->second.Find(f[3]).empty()) ++c.first;
    }
    std::fflush(stdout);
    dup2(table, 1);
    close(table);
    std::printf("| Console | Site | Covers | Games | Rate |\n|---|---|---|---|---|\n");
    for (const auto& kv : counts) {
        const int matched = kv.second.first, total = kv.second.second;
        std::printf("| %s | %s | %d | %d | %d%% |\n", std::get<0>(kv.first).c_str(), std::get<1>(kv.first).c_str(), matched, total,
                    total ? matched * 100 / total : 0);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "index" && argc == 4) return index(argv[2], argv[3]);
    if (mode == "report" && argc == 5) return report(argv[2], argv[3], argv[4]);
    if (mode == "media" && argc == 6) return media(argv[2], argv[3], argv[4], argv[5]);
    std::fprintf(stderr, "usage: artpack index NAMES.txt OUT_DIR\n       artpack report PACKS_DIR CATALOG.tsv CONSOLEMAP.tsv\n"
                         "       artpack media TREE_PATHS.txt TRAILERS.tsv REPO OUT.tsv\n");
    return 2;
}
