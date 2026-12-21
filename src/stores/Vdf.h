#pragma once
// Valve's text KeyValues ("VDF"): libraryfolders.vdf, appmanifest_*.acf, loginusers.vdf,
// localconfig.vdf. Keys compare case-insensitively, as Steam does.
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Stores {

struct VdfNode {
    std::string value;   // a leaf's value ("" for a section)
    std::vector<std::pair<std::string, VdfNode>> children;
    bool section = false;

    const VdfNode* get(const std::string& key) const;   // first child with that key (any case), or null
    std::string str(const std::string& key) const;      // a child leaf's value, or ""
};

// Parses VDF text. Never throws: what can't be read is left out (a cut file gives what came before).
VdfNode ParseVdf(const std::string& text);
// Reads and parses a file; an empty node if it can't be read.
VdfNode ReadVdf(const std::string& path);

// Small file helpers shared by the store readers.
bool ReadWholeFile(const std::string& path, std::string& out);
bool IsDir(const std::string& path);
bool IsFile(const std::string& path);
std::vector<std::string> ListDir(const std::string& dir);   // names, no "." / ".."; empty if it can't be read

}  // namespace Stores
