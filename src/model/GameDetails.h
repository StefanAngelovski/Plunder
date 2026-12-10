#pragma once
#include <string>

#include <string>
#include <vector>
#include "../utils/include/UiUtils.h"

struct GameDetailField {
    std::string label;
    std::string value;
    UiUtils::Color color;
};

// A further file of the same game (Disc 2, Disc 3...).
struct GameDownload {
    std::string url;
    std::string fileName;
};

struct GameDetails {
    std::string title;
    std::string iconUrl;
    std::string publisher;
    std::string genre;
    std::string views;
    std::string downloads;
    std::string releaseDate;
    std::string fileSize;
    std::string about;
    std::string downloadUrl;
    std::string downloadNote;  // why there is no downloadUrl (shown when Download is pressed)
    std::string downloadFileName;  // file name for downloadUrl when its URL has none ("" = from the URL)
    std::vector<GameDownload> moreDownloads;  // further discs, downloaded after downloadUrl
    bool unpackTogether = false;  // the files are one archive set: unpacked once, after the last one
    std::string hostCheckUrl;     // a file host page whose check must be passed (FuckingFast) before downloading
    // Set when the site wants a human check (Vimm's Lair) before it shows the
    // download: the page to open in a browser. downloadUrl is empty then.
    std::string verifyUrl;
    std::string language; 
    std::string consoleName; 
    std::string mappedFolder; // persistent resolved folder mapping for console
    std::vector<GameDetailField> fields;
};
