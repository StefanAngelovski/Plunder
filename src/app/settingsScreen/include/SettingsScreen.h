#pragma once
#include <functional>
#include <chrono>
#include <json-c/json.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <iostream>
#include <errno.h>
#include <thread>
#include <atomic>
#include <mutex>

#include "../../carousel/include/CarouselMenuScreen.h"
#include "../../../utils/include/UpdateChecker.h"

class SettingsScreen : public CarouselMenuScreen {
public:
    SettingsScreen(std::function<void()> onBack = nullptr, std::function<void()> onThemes = nullptr,
                   std::function<void()> onArchiveAccount = nullptr, std::function<void()> onRomFolders = nullptr,
                   std::function<void()> onVimm = nullptr, std::function<void()> onArtwork = nullptr);

    // Persistent settings
    static bool isIntroDisabled();
    static void setIntroDisabled(bool disabled);
    static void clearCache();

    // UI update
    void updateCheckboxLabel();
    void render(SDL_Renderer* renderer, TTF_Font* font) override;

    // Update checking
    void checkForUpdates();
    void downloadAndInstallUpdate();

protected:
    // Badges / sub-labels for each carousel card
    CarouselItemDecor decorate(int i) override;

private:
    // State
    bool introDisabled;
    std::function<void()> onBackCallback;
    std::function<void()> onThemesCallback;
    std::function<void()> onArchiveCallback;
    std::function<void()> onRomFoldersCallback;
    std::function<void()> onVimmCallback;
    std::function<void()> onArtworkCallback;

    // Animation state for UI effects
    bool disableIntroGlow = false;
    float glowPhase = 0.0f;
    int disableIntroIndex = -1;
    int clearCacheIndex = -1;
    bool cacheClearedFlash = false;
    std::chrono::steady_clock::time_point cacheClearedFlashStart;
    static constexpr int cacheClearedFlashDurationMs = 1000; // 1 second

    // Update state
    enum class UpdateState {
        Idle,
        Checking,
        UpdateAvailable,
        Downloading,
        ReadyToInstall,
        Error
    };
    
    std::atomic<UpdateState> updateState{UpdateState::Idle};
    UpdateInfo updateInfo;
    std::mutex updateMutex;
    std::string stagedUpdatePath;   // downloaded release asset, ready to install (guarded by updateMutex)
    std::string updateStatusText;
    std::atomic<long> downloadProgress{0};
    std::atomic<long> downloadTotal{0};
    
    // Helper to get status text for current update state
    std::string getUpdateStatusText();
};