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
// Matching lives in src/art/ArtMatch (shared with the app).

#include "art/ArtMatch.h"
#include "app/consolePolicies/ConsoleFolderMap.h"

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
    std::fprintf(stderr, "usage: artpack index NAMES.txt OUT_DIR\n       artpack report PACKS_DIR CATALOG.tsv CONSOLEMAP.tsv\n");
    return 2;
}
