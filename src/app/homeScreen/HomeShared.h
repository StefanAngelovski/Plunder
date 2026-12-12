#pragma once
// Shared by HomeScreen.cpp and HomeHero.cpp: touch ids (Touch::AddItem) and helpers.
#include <string>
#include "../../downloads/DownloadQueue.h"

namespace HomeIds {
constexpr const char* kDot = " \xC2\xB7 ";   // " · " between parts of a line
constexpr int kTapMenu = 10;           // the header's menu button (touch, landscape)
constexpr int kTapHeroButton = 20;     // + the hero button's index
constexpr int kTapHeroCover = 40;      // the hero's picture
constexpr int kTapAllDownloads = 50;   // "All downloads" on the Downloading row
constexpr int kTapRow = 1000;          // + row * kTapRowStride + item
constexpr int kTapRowStride = 1000;
// A download's state in a few words: "62% · 5 MB of 8 MB · 2.1 MB/s · 2 s", "Paused · 19%".
std::string StatusOf(const Downloads::Entry& e);
}  // namespace HomeIds
