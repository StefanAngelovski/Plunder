#include "HomeCovers.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include <sys/stat.h>
#include "../../ui/Components.h"
#include "../../utils/include/HttpUtils.h"
#include "../../utils/include/ImageLoader.h"
#include "../../platform/Platform.h"

namespace {
constexpr Uint32 kRetryMs = 5000;   // a cover that failed to load is tried again this much later
constexpr int kWashW = 40;   // the wash's width in pixels: stretched over the hero, it reads as a strong blur

bool cached(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size > 0;
}

// A small, box-blurred ARGB copy of `src`, kWashW wide (its own proportions).
SDL_Surface* makeSmall(SDL_Surface* src) {
    SDL_Surface* argb = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ARGB8888, 0);
    if (!argb) return nullptr;
    const int w = kWashW, h = std::max(1, std::min(kWashW * 2, argb->h * kWashW / std::max(1, argb->w)));
    SDL_Surface* small = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (small) {
        SDL_SetSurfaceBlendMode(argb, SDL_BLENDMODE_NONE);
        SDL_BlitScaled(argb, nullptr, small, nullptr);
        // Two 3x3 box blurs: no blocky pixels once stretched.
        std::vector<Uint32> tmp((size_t)w * h);
        for (int pass = 0; pass < 2; ++pass) {
            Uint32* px = (Uint32*)small->pixels;
            const int pitch = small->pitch / 4;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    unsigned r = 0, g = 0, b = 0, n = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int xx = std::max(0, std::min(w - 1, x + dx)), yy = std::max(0, std::min(h - 1, y + dy));
                            const Uint32 p = px[yy * pitch + xx];
                            r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; ++n;
                        }
                    tmp[(size_t)y * w + x] = 0xFF000000u | ((r / n) << 16) | ((g / n) << 8) | (b / n);
                }
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) px[y * pitch + x] = tmp[(size_t)y * w + x];
        }
    }
    SDL_FreeSurface(argb);
    return small;
}
}  // namespace

struct HomeCovers::Shared {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::string> want;
    struct Done { std::string url; SDL_Surface* full; SDL_Surface* small; };
    std::vector<Done> ready;
    bool stop = false;
    ~Shared() {
        for (auto& d : ready) {
            if (d.full) SDL_FreeSurface(d.full);
            if (d.small) SDL_FreeSurface(d.small);
        }
    }
};

HomeCovers::HomeCovers() : s_(std::make_shared<Shared>()) {
    // Two loaders, detached: they hold the shared state, so a download still running when
    // Home goes away finishes into it harmlessly.
    for (int i = 0; i < 2; ++i) {
        std::thread([s = s_]() {
            for (;;) {
                std::string url;
                {
                    std::unique_lock<std::mutex> lock(s->m);
                    s->cv.wait(lock, [&] { return s->stop || !s->want.empty(); });
                    if (s->stop) return;
                    url = s->want.front();
                    s->want.pop_front();
                }
                // A pack cover is a local file; a site cover is a cached download.
                const bool local = Platform::IsLocalPath(url);
                const std::string path = local ? url : ImageLoader::CachePath(url);
                SDL_Surface* full = nullptr;
                SDL_Surface* small = nullptr;
                if (cached(path) || (!local && HttpUtils::downloadImage(url, path))) full = ImageLoader::Load(path);
                if (full) small = makeSmall(full);
                std::lock_guard<std::mutex> lock(s->m);
                s->ready.push_back({url, full, small});
            }
        }).detach();
    }
}

HomeCovers::~HomeCovers() {
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->stop = true;
        s_->want.clear();
    }
    s_->cv.notify_all();
    for (auto& kv : pics_) drop(kv.second);
}

void HomeCovers::drop(Pic& p) {
    if (p.tex) { ui::ForgetTexture(p.tex); SDL_DestroyTexture(p.tex); }
    for (SDL_Texture*& w : p.wash)
        if (w) { ui::ForgetTexture(w); SDL_DestroyTexture(w); w = nullptr; }
    for (SDL_Texture*& w : p.shade)
        if (w) { ui::ForgetTexture(w); SDL_DestroyTexture(w); w = nullptr; }
    if (p.small) SDL_FreeSurface(p.small);
    p = Pic{};
}

SDL_Texture* HomeCovers::get(SDL_Renderer*, const std::string& url) {
    if (url.empty() || (!Platform::IsLocalPath(url) && url.rfind("http", 0) != 0)) return nullptr;
    auto it = pics_.find(url);
    if (it != pics_.end()) {
        Pic& p = it->second;
        p.used = true;
        if (p.tex || SDL_GetTicks() - p.failedAt < kRetryMs) return p.tex;
        drop(p);   // failed a while ago: ask again
        pics_.erase(it);
    }
    if (asked_.insert(url).second) {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->want.push_back(url);
        s_->cv.notify_one();
    }
    return nullptr;
}

SDL_Texture* HomeCovers::wash(SDL_Renderer* renderer, const std::string& url, bool fromLeft) {
    auto it = pics_.find(url);
    if (it == pics_.end() || !it->second.small) return nullptr;
    Pic& p = it->second;
    p.used = true;
    SDL_Texture*& out = p.wash[fromLeft ? 0 : 1];
    if (out) return out;
    SDL_Surface* s = SDL_ConvertSurfaceFormat(p.small, SDL_PIXELFORMAT_ARGB8888, 0);
    if (!s) return nullptr;
    // The shade the mockups put over the hero art, baked in so it follows the hero's
    // rounded corners: dark behind the text, the picture showing where there is none.
    Uint32* px = (Uint32*)s->pixels;
    const int pitch = s->pitch / 4;
    for (int y = 0; y < s->h; ++y)
        for (int x = 0; x < s->w; ++x) {
            const float t = fromLeft ? (float)x / std::max(1, s->w - 1) : 1.0f - (float)y / std::max(1, s->h - 1);
            // Landscape: 0.9 dark at the left edge, 0.25 on the right. Portrait: 0.2 at the top, 0.85 at the bottom.
            const float keep = fromLeft ? 0.1f + 0.65f * std::min(1.0f, t * 1.25f) : 0.15f + 0.65f * t;
            Uint32& v = px[y * pitch + x];
            const Uint32 r = (Uint32)(((v >> 16) & 255) * keep), g = (Uint32)(((v >> 8) & 255) * keep), b = (Uint32)((v & 255) * keep);
            v = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    out = SDL_CreateTextureFromSurface(renderer, s);
    SDL_FreeSurface(s);
    if (out) SDL_SetTextureScaleMode(out, SDL_ScaleModeLinear);
    return out;
}

SDL_Texture* HomeCovers::shaded(SDL_Renderer* renderer, const std::string& url, bool fromLeft) {
    auto it = pics_.find(url);
    if (it == pics_.end() || !it->second.tex) return nullptr;
    Pic& p = it->second;
    p.used = true;
    SDL_Texture*& out = p.shade[fromLeft ? 0 : 1];
    if (out) return out;
    int w = 0, h = 0;
    SDL_QueryTexture(p.tex, nullptr, nullptr, &w, &h);
    if (w <= 0 || h <= 0) return nullptr;
    if (w > 1600) { h = h * 1600 / w; w = 1600; }
    out = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (!out) return nullptr;
    SDL_Texture* prev = SDL_GetRenderTarget(renderer);
    if (SDL_SetRenderTarget(renderer, out) != 0) { SDL_DestroyTexture(out); out = nullptr; return nullptr; }
    // A texture target draws in its own pixels (SDL resets the scale and viewport, and puts them back after).
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, p.tex, nullptr, nullptr);
    // The wash's shade: dark behind the text, the picture showing where there is none.
    const SDL_Rect all{0, 0, w, h};
    if (fromLeft) UiUtils::FillHorizontalGradient(renderer, all, SDL_Color{0, 0, 0, 225}, SDL_Color{0, 0, 0, 60});
    else UiUtils::FillVerticalGradient(renderer, all, SDL_Color{0, 0, 0, 50}, SDL_Color{0, 0, 0, 215});
    SDL_SetRenderTarget(renderer, prev);
    SDL_SetTextureScaleMode(out, SDL_ScaleModeLinear);
    return out;
}

void HomeCovers::pump(SDL_Renderer* renderer) {
    std::vector<Shared::Done> done;
    {
        std::lock_guard<std::mutex> lock(s_->m);
        done.swap(s_->ready);
    }
    for (auto& d : done) {
        asked_.erase(d.url);
        Pic& p = pics_[d.url];
        drop(p);
        if (d.full) {
            p.tex = SDL_CreateTextureFromSurface(renderer, d.full);
            if (p.tex) SDL_SetTextureBlendMode(p.tex, SDL_BLENDMODE_BLEND);
            SDL_FreeSurface(d.full);
        }
        if (!p.tex) p.failedAt = SDL_GetTicks();
        p.small = d.small;
    }
}

void HomeCovers::sweep() {
    for (auto it = pics_.begin(); it != pics_.end();) {
        if (!it->second.used) { drop(it->second); it = pics_.erase(it); }
        else { it->second.used = false; ++it; }
    }
}
