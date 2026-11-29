#pragma once
#include <string>
#include <vector>

// One dropdown in a game list's "Search & filter" dialog.
struct FilterField {
    std::string label;                  // "Region"
    std::vector<std::string> options;   // options[0] is the default ("any")
};
