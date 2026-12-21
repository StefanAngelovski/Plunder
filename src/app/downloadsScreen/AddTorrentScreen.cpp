// Downloads > Add torrent (see include/AddTorrentScreen.h), on the UI kit.
#include "include/AddTorrentScreen.h"

#include <algorithm>
#include <map>
#include <sys/stat.h>

#include "../ControllerButtons.h"
#include "../gameDetailsScreen/GamePageLayout.h"
#include "../menuApp/include/MenuSystem.h"
#include "../settingsScreen/SettingsField.h"
#include "../sitesScreen/ConsolesScreen.h"
#include "../../downloads/Downloads.h"
#include "../../downloads/GameParts.h"
#include "../../model/Consoles.h"
#include "../../platform/Platform.h"
#include "../../scraper/Archive/include/ArchiveScraper.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"

using namespace UiUtils;

namespace {
// Touch ids. Source: the rows 0..3 (as focus_). Files: the rows from kTapRows (focus_ + kTapRows).
constexpr int kTapBack = 99999, kTapRows = 1000, kTapConsole = 3000;   // the console row (+1: its Change button)
const std::string kEllipsis = "\xE2\x80\xA6";

void makeDirs(const std::string& path) {
    for (size_t at = 1; at != std::string::npos;) {
        at = path.find('/', at + 1);
        mkdir(path.substr(0, at).c_str(), 0755);
    }
}
std::string baseName(const std::string& path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::string consoleName(const std::string& id) {
    for (const ConsoleInfo& c : AllConsoles()) if (c.id == id) return c.name;
    return id;
}
bool usableConsole(const std::string& id) { return !Platform::RomFolder(id).empty() || !Platform::CustomRomDir(id).empty(); }
}  // namespace

std::string AddTorrentScreen::GuessConsole(const std::vector<Torrent::File>& files, const std::vector<bool>& wanted,
                                           const std::string& torrentName) {
    std::map<std::string, long long> bytes;
    for (size_t i = 0; i < files.size(); ++i) {
        if (i < wanted.size() && !wanted[i]) continue;
        std::string folder = ArchiveScraper::GuessFolder(files[i].path, torrentName, "");
        if (!folder.empty()) bytes[folder] += std::max(1LL, files[i].size);
    }
    std::string best;
    long long most = 0;
    for (const auto& [folder, n] : bytes) if (n > most) { most = n; best = folder; }
    return best;
}

AddTorrentScreen::~AddTorrentScreen() { dropPreview(); }

void AddTorrentScreen::showFilesForScreenshot() {
    name_ = "Homebrew Collection (GBA)";
    files_ = {{"Homebrew Collection (GBA)/Anguna (World).gba", 4194304},
              {"Homebrew Collection (GBA)/Another World (World).gba", 8388608},
              {"Homebrew Collection (GBA)/Goodboy Galaxy Demo (World).gba", 16777216},
              {"Homebrew Collection (GBA)/Readme.txt", 2048}};
    wanted_ = {true, true, true, false};
    consoleId_ = GuessConsole(files_, wanted_, name_);
    consoleName_ = consoleId_.empty() ? "" : consoleName(consoleId_);
    step_ = Step::Files;
    focus_ = 2;
}

int AddTorrentScreen::sourceRows() const { return Platform::CanPickFile() ? 4 : 3; }

void AddTorrentScreen::dropPreview() {
    if (previewId_.empty()) return;
    if (Torrent::Engine* engine = Downloads::AppTorrents()) engine->remove(previewId_, true);
    previewId_.clear();
}

void AddTorrentScreen::startPreview(const std::string& source) {
    message_.clear();
    Torrent::Engine* engine = Downloads::AppTorrents();
    if (!engine) { message_ = "Torrents aren't available in this version of Plunder."; messageIsError_ = true; return; }
    const std::string dir = Platform::AppPath("torrents/preview");
    makeDirs(dir);
    std::string error;
    const std::string id = engine->add(source, dir, "", true, &error);
    if (id.empty()) { message_ = error.empty() ? "That torrent can't be added." : error; messageIsError_ = true; return; }
    if (Downloads::Queue* q = Downloads::App()) {
        if (auto e = q->forGame("torrent:" + id); e && e->state != Downloads::State::Failed && e->state != Downloads::State::Canceled) {
            engine->remove(id, true);
            message_ = "That torrent is already in your downloads.";
            messageIsError_ = true;
            return;
        }
    }
    previewId_ = id;
    files_.clear();
    wanted_.clear();
    name_ = Torrent::IsMagnet(source) ? "" : baseName(source);
    waitLine_ = "Looking for peers" + kEllipsis;
    step_ = Step::Fetching;
}

// Fetching: the file list is in once the engine has paused the torrent (or it already has every file).
void AddTorrentScreen::pollPreview() {
    if (step_ != Step::Fetching || previewId_.empty()) return;
    Torrent::Engine* engine = Downloads::AppTorrents();
    auto st = engine ? engine->status(previewId_) : std::nullopt;
    if (!st || st->phase == Torrent::Phase::Error) {
        message_ = st ? "Torrent error: " + st->error : "The torrent stopped.";
        messageIsError_ = true;
        dropPreview();
        step_ = Step::Source;
        return;
    }
    if (st->phase == Torrent::Phase::FetchingInfo) {
        waitLine_ = st->peers > 0 ? "Getting the file list from " + std::to_string(st->peers) + (st->peers == 1 ? " peer" : " peers") + kEllipsis
                                  : "Looking for peers" + kEllipsis;
        return;
    }
    files_ = engine->files(previewId_);
    if (files_.empty()) return;   // not quite yet
    if (!st->name.empty()) name_ = st->name;
    wanted_.assign(files_.size(), true);
    if (consoleId_.empty() || !usableConsole(consoleId_)) {
        consoleId_ = GuessConsole(files_, wanted_, name_);
        if (!consoleId_.empty() && !usableConsole(consoleId_)) consoleId_.clear();
        consoleName_ = consoleId_.empty() ? "" : consoleName(consoleId_);
    }
    step_ = Step::Files;
    focus_ = consoleId_.empty() ? 0 : fileRows() - 1;   // no console yet: start there; else on Add
    firstShown_ = 0;
}

void AddTorrentScreen::openConsolePicker(MenuSystem& menuSystem) {
    std::vector<ListItem> items;
    for (const ConsoleInfo& c : GamePage::ConsoleChoices(AllConsoles(), consoleId_, usableConsole)) {
        ListItem it;
        it.label = c.name;
        it.consoleKey = c.id;
        items.push_back(std::move(it));
    }
    MenuSystem* ms = &menuSystem;
    auto picker = std::make_shared<ConsolesScreen>("Save to", std::move(items), "", [this, ms](const ListItem& item) {
        consoleId_ = item.consoleKey;
        consoleName_ = item.label;
        message_.clear();
        ms->popScreen();   // last: it closes the picker, and this function with it
    });
    picker->setTitle("Pick the console");
    menuSystem.pushScreen(picker);
}

void AddTorrentScreen::addToQueue(MenuSystem& menuSystem) {
    Torrent::Engine* engine = Downloads::AppTorrents();
    Downloads::Queue* q = Downloads::App();
    if (!engine || !q || previewId_.empty()) return;
    if (consoleId_.empty()) {
        message_ = "Pick the console these files are for first.";
        messageIsError_ = true;
        openConsolePicker(menuSystem);
        return;
    }
    std::vector<std::string> paths;
    bool all = true;
    for (size_t i = 0; i < files_.size(); ++i) {
        if (wanted_[i]) paths.push_back(files_[i].path);
        else all = false;
    }
    if (paths.empty()) { message_ = "Choose at least one file."; messageIsError_ = true; return; }
    // The queue starts from a saved .torrent: a magnet then needn't ask peers for its list again.
    const std::string dir = Platform::AppPath("torrents");
    makeDirs(dir);
    const std::string saved = dir + "/" + previewId_ + ".torrent";
    if (!engine->saveTorrentFile(previewId_, saved)) { message_ = "Couldn't save the torrent."; messageIsError_ = true; return; }
    const std::string id = previewId_;
    dropPreview();
    Downloads::Entry entry = Downloads::EntryForTorrent(name_, id, saved, all ? std::vector<std::string>{} : paths, consoleId_, consoleName_);
    if (q->add(entry) == Downloads::Queue::AddResult::AlreadyThere) {
        message_ = "That torrent is already in your downloads.";
        messageIsError_ = true;
        step_ = Step::Source;
        return;
    }
    menuSystem.popScreen();   // last: back on Downloads, where it's listed
}

void AddTorrentScreen::activate(int row, MenuSystem& menuSystem) {
    if (step_ == Step::Source) {
        const bool canPick = Platform::CanPickFile();
        const int continueRow = canPick ? 3 : 2;
        if (row == 0) { keyboardOpen_ = true; keyboard_.resetCaret(); }
        else if (row == 1) {
            if (char* clip = SDL_GetClipboardText()) {
                std::string text = clip;
                SDL_free(clip);
                size_t a = text.find_first_not_of(" \t\r\n"), b = text.find_last_not_of(" \t\r\n");
                magnet_ = a == std::string::npos ? "" : text.substr(a, b - a + 1);
            }
            message_.clear();
            if (magnet_.empty()) { message_ = "Nothing to paste: copy a magnet link first."; messageIsError_ = true; }
        } else if (row == 2 && canPick) {
            if (!picking_) { picking_ = true; Platform::PickTorrentFile(); }
        } else if (row == continueRow) {
            if (!Torrent::IsMagnet(magnet_)) { message_ = "That isn't a magnet link (they start with magnet:?xt=urn:btih:)."; messageIsError_ = true; return; }
            startPreview(magnet_);
        }
        return;
    }
    if (step_ != Step::Files) return;
    if (row == 0) openConsolePicker(menuSystem);
    else if (row == fileRows() - 1) addToQueue(menuSystem);
    else if (row - 1 < (int)wanted_.size()) wanted_[row - 1] = !wanted_[row - 1];
}

void AddTorrentScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (keyboardOpen_) return;
    if (id == kTapBack) {
        SDL_Event ev;
        SDL_zero(ev);
        ev.type = ev.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
        ev.cbutton.button = BUTTON_B;
        handleInput(ev, menuSystem);
        return;
    }
    if (step_ == Step::Source && id >= 0 && id < sourceRows()) { focus_ = id; activate(id, menuSystem); }
    else if (step_ == Step::Files && (id == kTapConsole || id == kTapConsole + 1)) { focus_ = 0; activate(0, menuSystem); }
    else if (step_ == Step::Files && id >= kTapRows && id < kTapConsole) {
        const int row = id - kTapRows;
        if (row > 0 && row < fileRows()) { focus_ = row; activate(row, menuSystem); }
    }
}

void AddTorrentScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (keyboardOpen_) {
        keyboard_.handleInput(e, magnet_, keyboardOpen_);
        if (!keyboardOpen_) message_.clear();
        return;
    }
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const Uint8 b = e.cbutton.button;
    if (b == BUTTON_B) {
        if (step_ == Step::Source) { menuSystem.popScreen(); return; }
        dropPreview();   // back to the source
        step_ = Step::Source;
        focus_ = 0;
        return;
    }
    if (step_ == Step::Fetching) return;
    const int rows = step_ == Step::Source ? sourceRows() : fileRows();
    if (b == BUTTON_DPAD_DOWN) focus_ = std::min(rows - 1, focus_ + 1);
    else if (b == BUTTON_DPAD_UP) focus_ = std::max(0, focus_ - 1);
    else if (b == BUTTON_A) activate(focus_, menuSystem);
    else if (b == BUTTON_Y && step_ == Step::Files) {   // every file, or none
        const bool all = std::all_of(wanted_.begin(), wanted_.end(), [](bool w) { return w; });
        std::fill(wanted_.begin(), wanted_.end(), !all);
    }
}

void AddTorrentScreen::render(SDL_Renderer* r, TTF_Font*) {
    if (picking_) {
        std::string path;
        bool canceled = false;
        if (Platform::TakePickedFile(path, canceled)) {
            picking_ = false;
            if (!canceled && !path.empty()) startPreview(path);
        }
    }
    pollPreview();

    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    ui::Backdrop(r, nullptr);
    const SDL_Rect hr = ui::Header(r, "Downloads", "Add torrent", 0, keyboardOpen_ ? -1 : kTapBack);
    TTF_Font* body = ui::Font(ui::Style::Body);
    TTF_Font* label = ui::Font(ui::Style::Label);
    const int colW = std::min(W - 2 * M, ui::ColumnWidth(L.cls));
    int y = hr.y + hr.h + L.gap;
    auto paragraph = [&](const std::string& text, SDL_Color color) {
        for (const auto& line : WrapText(body, text, colW)) {
            if (y + TextHeight(body) > H - L.footerH) break;
            DrawText(r, body, line, M, y, color);
            y += TextHeight(body);
        }
    };

    if (step_ == Step::Source) {
        if (!keyboardOpen_) {
            paragraph("Paste a magnet link or open a .torrent file. Plunder downloads the files you choose into a "
                      "console's ROM folder and stops sharing them as soon as they're done.", lo);
            y += ui::space::s4;
        }
        DrawText(r, label, "Magnet link", M, y, focus_ == 0 || keyboardOpen_ ? t.textPrimary : WithAlpha(t.textPrimary, 173));
        y += TextHeight(label) + ui::space::s1;
        const int fh = SettingsField::Height();
        SettingsField::Draw(r, SDL_Rect{M, y, colW, fh}, magnet_, "magnet:?xt=urn:btih:" + kEllipsis, focus_ == 0 && !keyboardOpen_,
                            keyboardOpen_, false, keyboardOpen_ ? -1 : 0);
        y += fh + ui::space::s3;
        if (!keyboardOpen_) {
            int x = M;
            auto button = [&](ui::ButtonKind kind, const std::string& text, int row) {
                const SDL_Rect b = ui::Button(r, x, y, kind, 0, text, focus_ == row, row);
                x += b.w + ui::space::s3;
            };
            button(ui::ButtonKind::Secondary, "Paste", 1);
            if (Platform::CanPickFile()) button(ui::ButtonKind::Secondary, picking_ ? "Opening" + kEllipsis : "Open .torrent file", 2);
            button(ui::ButtonKind::Primary, "Continue", sourceRows() - 1);
            y += kit.buttonH + ui::space::s4;
            if (!message_.empty()) paragraph(message_, messageIsError_ ? ui::Danger() : lo);
        }
    } else if (step_ == Step::Fetching) {
        const int cy = hr.y + hr.h + (H - L.footerH - hr.y - hr.h) / 2;
        DrawSpinner(r, W / 2, cy - TextHeight(body), 14, t.accentPrimary);
        RenderTextCentered(r, body, waitLine_, W / 2, cy + ui::space::s3, Color(t.textSecondary));
        if (!name_.empty()) RenderTextCentered(r, label, name_, W / 2, cy + ui::space::s3 + TextHeight(body) + ui::space::s2, Color(lo));
    } else {
        long long total = 0;
        for (size_t i = 0; i < files_.size(); ++i) if (wanted_[i]) total += files_[i].size;
        paragraph(name_ + "  \xC2\xB7  " + Downloads::HumanSize(total) + " to download", t.textPrimary);
        y += ui::space::s2;
        // The console row, then the files (as many as fit, scrolled to the focus), then Add.
        const int rowH = kit.rowH, gap = ui::space::s2;
        ui::ListRow(r, SDL_Rect{M, y, colW, rowH}, nullptr, consoleId_.empty() ? "Pick the console" : "Save to " + consoleName_,
                    consoleId_.empty() ? "Plunder can't tell which console these files are for" : "The files go into its ROM folder",
                    {"Change"}, -1, focus_ == 0, kTapConsole, "", 0, consoleId_.empty() ? ui::Warning() : SDL_Color{0, 0, 0, 0});
        y += rowH + gap;
        const int addTop = H - L.footerH - kit.buttonH - ui::space::s3 - (message_.empty() ? 0 : TextHeight(body) + ui::space::s2);
        const int fit = std::max(1, (addTop - y) / (rowH + gap));
        const int fileFocus = focus_ - 1;
        if (fileFocus >= 0 && fileFocus < (int)files_.size()) {
            if (fileFocus < firstShown_) firstShown_ = fileFocus;
            if (fileFocus >= firstShown_ + fit) firstShown_ = fileFocus - fit + 1;
        }
        firstShown_ = std::max(0, std::min(firstShown_, std::max(0, (int)files_.size() - fit)));
        for (int i = firstShown_; i < (int)files_.size() && i < firstShown_ + fit; ++i) {
            const std::string sub = Downloads::HumanSize(files_[i].size) + "  \xC2\xB7  " + (wanted_[i] ? "Download" : "Skip");
            std::string shown = files_[i].path;   // without the torrent's own top folder
            if (!name_.empty() && shown.rfind(name_ + "/", 0) == 0) shown = shown.substr(name_.size() + 1);
            ui::ListRow(r, SDL_Rect{M, y, colW, rowH}, nullptr, shown, sub, {}, -1, focus_ == i + 1, kTapRows + i + 1, "", 0,
                        wanted_[i] ? SDL_Color{0, 0, 0, 0} : lo, wanted_[i] ? Icon::Check : 0);
            y += rowH + gap;
        }
        if ((int)files_.size() > fit)
            DrawText(r, label, std::to_string(firstShown_ + 1) + "\xE2\x80\x93" + std::to_string(std::min((int)files_.size(), firstShown_ + fit)) +
                     " of " + std::to_string(files_.size()) + " files", M, y, lo);
        y = addTop;
        if (!message_.empty()) {
            DrawText(r, body, message_, M, y, messageIsError_ ? ui::Danger() : lo);
            y += TextHeight(body) + ui::space::s2;
        }
        ui::Button(r, M, y, ui::ButtonKind::Primary, 0, "Add to downloads", focus_ == fileRows() - 1, kTapRows + fileRows() - 1);
    }

    if (keyboardOpen_) {
        const SDL_Rect kb = OnscreenKeyboard::Docked();
        keyboard_.render(r, kb.x, kb.y, kb.w);
        ui::HintBar(r, OnscreenKeyboard::TypingHints("Done"));
    } else if (step_ == Step::Source) {
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", focus_ == 0 ? "Edit" : "Select"}, {"B", "Back"}});
    } else if (step_ == Step::Fetching) {
        ui::HintBar(r, {{"B", "Cancel"}});
    } else {
        const bool onFile = focus_ > 0 && focus_ < fileRows() - 1;
        ui::HintBar(r, {{"DPAD", "Move"}, {"A", focus_ == 0 ? "Change" : onFile ? "Download / Skip" : "Add"}, {"Y", "All / None"}, {"B", "Back"}});
    }
}
