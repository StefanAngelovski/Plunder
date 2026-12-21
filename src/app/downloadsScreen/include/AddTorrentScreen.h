#pragma once
#include <string>
#include <vector>

#include "../../Screen.h"
#include "../../screenListing/include/OnscreenKeyboard.h"
#include "../../../torrent/Engine.h"

// Downloads > Add torrent: a magnet link (typed or pasted) or a .torrent file (the desktop's file
// chooser), then its file list: which files to get and which console they're for. The torrent
// joins the download queue; Plunder stops sharing it when it's done (no seeding).
//
// While the file list is shown the torrent sits paused in the engine (a magnet fetched its list
// from peers); leaving the screen drops it, Add saves its metadata as a .torrent for the queue.
class AddTorrentScreen : public Screen {
public:
    ~AddTorrentScreen() override;
    void render(SDL_Renderer* renderer, TTF_Font* font) override;
    void handleInput(const SDL_Event& e, MenuSystem& menuSystem) override;
    void handleTap(int id, MenuSystem& menuSystem) override;

    // The console a torrent's files are most likely for: the guess (ArchiveScraper::GuessFolder) that
    // covers the most bytes of the wanted files, "" when none. Tests.
    static std::string GuessConsole(const std::vector<Torrent::File>& files, const std::vector<bool>& wanted,
                                    const std::string& torrentName);
    // Screenshots (PLUNDER_START=add-torrent-files): the file list of a sample torrent, offline.
    void showFilesForScreenshot();

private:
    enum class Step { Source, Fetching, Files };

    void startPreview(const std::string& source);
    void dropPreview();
    void pollPreview();
    void openConsolePicker(MenuSystem& menuSystem);
    void addToQueue(MenuSystem& menuSystem);
    void activate(int row, MenuSystem& menuSystem);
    int sourceRows() const;           // field, Paste, [Open file], Continue
    int fileRows() const { return (int)files_.size() + 2; }   // console, files..., Add

    Step step_ = Step::Source;
    std::string magnet_, message_;
    bool messageIsError_ = false;
    bool keyboardOpen_ = false;
    bool picking_ = false;            // the file chooser is open
    OnscreenKeyboard keyboard_;
    int focus_ = 0;
    int firstShown_ = 0;              // Files: the first file row in view

    std::string previewId_, name_, consoleId_, consoleName_, waitLine_;
    std::vector<Torrent::File> files_;
    std::vector<bool> wanted_;
};
