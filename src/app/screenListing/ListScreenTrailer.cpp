// ListScreenTrailer.cpp: the trailer that plays inside the focused card when the grid shows Wide
// covers (Android). Looks the game's media up in the background (the same lookups as the game page),
// and asks InlineTrailer to show it once focus has rested 1 s. Anything that moves the card, or
// draws something over it, stops asking, and the view goes away (src/app/InlineTrailer.h).
#include <thread>
#include "include/ListScreen.h"
#include "../InlineTrailer.h"
#include "../consolePolicies/ConsoleFolderMap.h"
#include "../../art/ArtPacks.h"
#include "../../art/CoverShape.h"
#include "../../art/MediaStore.h"
#include "../../art/SteamMedia.h"
#include "../../catalog/include/Catalog.h"
#include "../../ui/Components.h"
#include "../../ui/Effects.h"

void ListScreen::trailerFrame(SDL_Renderer* r, int index, SDL_Rect box, bool withSub, const SDL_Rect& area) {
    focusedSeen_ = true;
    if (!InlineTrailer::Supported()) return;
    const ListItem& it = items[index];
    const SDL_Rect art = ui::CardArtRect(box, true, withSub, true);
    rest_.Observe(index, {art.x, art.y, art.w, art.h}, (long long)SDL_GetTicks());

    ui::TrailerContext c;
    c.supported = true;
    c.wide = Art::CurrentCoverShape() == Art::CoverShape::Wide;
    c.effectsOn = ui::EffectsOn();
    c.cardFocused = true;
    c.dialogOpen = modalOpen();
    c.backgrounded = InlineTrailer::Backgrounded();
    // Only a card wholly in view (not half under the header or the footer) plays.
    if (art.y < area.y || art.y + art.h > area.y + area.h) c.cardFocused = false;
    c.restedMs = rest_.RestedMs((long long)SDL_GetTicks());

    std::string folder = !it.console.empty() ? Catalog::ConsoleKeyFor(it.console) : artConsole_;
    if (folder.empty()) folder = getFolderForScrapedConsole(it.consoleName);
    const std::string console = Art::PackKeyFor(folder);
    if (console.empty() || it.label.empty()) return;
    const std::string game = console + "\t" + it.label;

    std::string url, youtubeId;
    bool known = false;
    {
        std::lock_guard<std::mutex> lock(trailers_->mutex);
        auto found = trailers_->byGame.find(game);
        if (found != trailers_->byGame.end() && found->second.done) {
            known = true;
            url = found->second.url;
            youtubeId = found->second.youtubeId;
        }
    }
    c.hasTrailer = known && !url.empty();

    if (!known && ui::ShouldLookUpTrailer(c)) {
        std::shared_ptr<TrailerLookup> cache = trailers_;
        {
            std::lock_guard<std::mutex> lock(cache->mutex);
            if (cache->busy || cache->byGame.count(game)) return;
            cache->busy = true;
            cache->byGame[game];   // started, not done
        }
        const std::string title = it.label;
        std::thread([cache, console, title, game] {
            std::optional<Art::Media> m;
            if (Art::UsesSteam(console)) {
                m = Art::AppSteamMedia().Find(title);
            } else {
                bool pending = false;
                for (int i = 0; i < 60; ++i) {   // the console's index may be downloading
                    m = Art::AppMedia().Find(console, title, &pending);
                    if (!pending) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                }
            }
            std::lock_guard<std::mutex> lock(cache->mutex);
            TrailerLookup::Entry& e = cache->byGame[game];
            if (m) { e.url = m->trailer; e.youtubeId = m->youtubeId; }
            e.done = true;
            cache->busy = false;
        }).detach();
        return;
    }
    if (!ui::ShouldShowTrailer(c)) return;
    InlineTrailer::Request req;
    req.key = game;
    req.art = art;
    req.radius = ui::CardRadius(art);
    req.url = url;
    req.youtubeId = youtubeId;
    InlineTrailer::Want(r, req);
}
