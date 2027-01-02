#include "app.h"

#include "debug.h"
#include "selftest.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace triton {

namespace {

bool parseSeedArg(const char* s, uint64_t& out) {
    if (!s || !*s) return false;
    char* end = nullptr;
    errno = 0;
    unsigned long long v = std::strtoull(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') return false;
    out = static_cast<uint64_t>(v);
    return true;
}

int dirFromScancode(int sc, int& dx, int& dy) {
    dx = dy = 0;
    switch (sc) {
        case SDL_SCANCODE_W:
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_KP_8: dy = -1; return 1;
        case SDL_SCANCODE_S:
        case SDL_SCANCODE_DOWN:
        case SDL_SCANCODE_KP_2: dy = 1; return 1;
        case SDL_SCANCODE_A:
        case SDL_SCANCODE_LEFT:
        case SDL_SCANCODE_KP_4: dx = -1; return 1;
        case SDL_SCANCODE_D:
        case SDL_SCANCODE_RIGHT:
        case SDL_SCANCODE_KP_6: dx = 1; return 1;
        case SDL_SCANCODE_Y:
        case SDL_SCANCODE_KP_7: dx = -1; dy = -1; return 1;
        case SDL_SCANCODE_U:
        case SDL_SCANCODE_KP_9: dx = 1; dy = -1; return 1;
        case SDL_SCANCODE_B:
        case SDL_SCANCODE_KP_1: dx = -1; dy = 1; return 1;
        case SDL_SCANCODE_N:
        case SDL_SCANCODE_KP_3: dx = 1; dy = 1; return 1;
        default: return 0;
    }
}

bool screenShowsHubToast(Screen screen) {
    switch (screen) {
        case Screen::Shuttle:
        case Screen::Hub:
        case Screen::Armory:
        case Screen::Artifacts:
        case Screen::Contracts:
            return true;
        default:
            return false;
    }
}

}  // namespace

App::App() = default;
App::~App() { cleanup(); }

std::time_t App::eventNow() const {
    if (eventTimeOverride_ >= 0) return eventTimeOverride_;
    return std::time(nullptr);
}

bool App::init(int argc, char** argv) {
    options_ = AppOptions{};
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--no-save") options_.noSave = true;
        else if (a == "--rich") options_.richProfile = true;
        else if (a == "--mute") options_.mute = true;
        else if (a == "--console") options_.console = true;
        else if (a == "--console-cmd" && i + 1 < argc) options_.consoleCommands.push_back(argv[++i]);
        else if (a == "--shots" && i + 1 < argc) {
            options_.shots = true;
            options_.shotsDir = argv[++i];
            options_.noSave = true;
        } else if (a == "--shots-scale" && i + 1 < argc) {
            char* end = nullptr;
            float v = std::strtof(argv[i + 1], &end);
            if (end != argv[i + 1] && *end == '\0' && v >= 1.0f && v <= 4.0f) {
                options_.shotsScale = v;
                ++i;
            }
        } else if (a == "--seed" && i + 1 < argc) {
            uint64_t v = 0;
            if (parseSeedArg(argv[i + 1], v)) {
                options_.hasSeed = true;
                options_.seed = v;
                ++i;
            }
        } else if ((a == "--lang" || a == "--language") && i + 1 < argc) {
            options_.language = argv[++i];
        }
    }
    if (!options_.consoleCommands.empty()) options_.console = true;
    if (options_.shots) options_.noSave = true;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TRITON", SDL_GetError(), nullptr);
        return false;
    }
    {
        const int version = SDL_GetVersion();
        const char* platform = SDL_GetPlatform();
        dbgLog(DebugLevel::Info, "TRITON %s starting: SDL %d.%d.%d, platform %s", TRITON_VERSION,
               SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version),
               platform ? platform : "?");
    }

#if defined(SDL_PLATFORM_ANDROID)
    // Assets live inside the APK; SDL_IOFromFile resolves relative paths through
    // the asset manager, so they are addressed without any directory prefix.
    assetDir_ = "";
#else
    // Locate assets next to the executable, falling back to the working directory.
    const char* base = SDL_GetBasePath();
    assetDir_ = base ? (std::string(base) + "assets/") : std::string("assets/");
    {
        SDL_IOStream* probe = SDL_IOFromFile((assetDir_ + "fonts/Play-Regular.ttf").c_str(), "rb");
        if (probe) SDL_CloseIO(probe);
        else assetDir_ = "assets/";
    }
#endif
    dbgLog(DebugLevel::Info, "assets: %s", assetDir_.c_str());
    savePath_ = defaultProfilePath();
    runPath_ = defaultRunPath();
    abyssalPath_ = defaultAbyssalWorldPath();
    initI18n(assetDir_);
    if (!options_.noSave) {
        const bool profileLoaded = loadProfile(profile_, savePath_);
        dbgLog(profileLoaded ? DebugLevel::Success : DebugLevel::Info, "profile: %s %s",
               profileLoaded ? "loaded" : "new (defaults)", savePath_.c_str());
        // The abyssal plain is the profile's constant companion: load it, or
        // roll a fresh map the first time around.
        const bool worldLoaded = abyssalWorld_.load(abyssalPath_);
        if (!worldLoaded) abyssalWorld_.newWorld();
        dbgLog(DebugLevel::Info, "abyssal map: %s %s", worldLoaded ? "loaded" : "generated", abyssalPath_.c_str());
    } else {
        abyssalWorld_.newWorld();
        dbgLog(DebugLevel::Info, "profile: --no-save, using a clean in-memory profile");
    }
    {
        std::string requested = !options_.language.empty() ? options_.language : profile_.language;
        Lang lang = requested.empty() ? detectSystemLanguage() : languageFromCode(requested);
        applyLanguage(lang, false);
        profile_.language = languageCode(language_);
        dbgLog(DebugLevel::Info, "language: %s", languageCode(language_));
    }
    // Touch devices get the on-screen action bar: taps step on the map and the
    // bar replaces the keyboard hint strip (see drawTouchBar / screens2.cpp).
#if defined(SDL_PLATFORM_ANDROID)
    touchUI_ = true;
#else
    int touchCount = 0;
    SDL_TouchID* touches = SDL_GetTouchDevices(&touchCount);
    SDL_free(touches);
    touchUI_ = touchCount > 0;
#endif
    dbgLog(DebugLevel::Info, "touch ui: %s", touchUI_ ? "on" : "off");
    if (options_.richProfile) {
        applyRichProfile();
        dbgLog(DebugLevel::Info, "profile: --rich demo progress applied");
    }
    {
        // Backfill achievements for profiles created before the archive had
        // this tab: conditions based on existing lore/stats unlock on first run.
        const auto newly = updateAchievements(profile_);
        if (!newly.empty() && !options_.noSave) saveProfile(profile_, savePath_);
    }

    if (options_.shots) {
        if (!initOffscreen()) {
            SDL_Log("TRITON: offscreen initialisation failed");
            dbgLog(DebugLevel::Error, "offscreen: initialisation failed");
            return false;
        }
        active_ = true;
        time_ = 3.2f;
        if (options_.console) {
            openConsole();
            for (const std::string& command : options_.consoleCommands) runConsoleCommand(command);
        }
        runScreenshotTour(*this, options_.shotsDir);
        quitAfterInit_ = true;
        return true;
    }

    if (!initWindow()) {
        dbgLog(DebugLevel::Error, "window: startup failed");
        const std::string title = tr("ТРИТОН");
        const std::string message =
            tr("Не удалось запустить SDL3-рендерер или загрузить ресурсы из папки assets.");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), message.c_str(), window_);
        return false;
    }
    active_ = true;
    audio_.setMode(MusicMode::Menu);
    screen_ = Screen::Menu;
    menuIndex_ = 0;
    shuttleSelected_ = clampShuttleSelection(profile_, profile_.lastShuttle);
    hubShuttle_ = shuttleSelected_;
    snapCameraNext_ = true;
    perfLast_ = SDL_GetPerformanceCounter();
    time_ = 0.0f;
    if (!options_.noSave && !runPath_.empty()) refreshSavedRunPreview();
    if (options_.console) {
        openConsole();
        for (const std::string& command : options_.consoleCommands) runConsoleCommand(command);
    }
    return true;
}

bool App::initCommon(const std::string& assetDir) {
    assetDir_ = assetDir;
    if (!gfx_.init(renderer_, assetDir_)) {
        dbgLog(DebugLevel::Error, "gfx: initialization failed (assets=%s)", assetDir_.c_str());
        return false;
    }
    dbgLog(DebugLevel::Info, "gfx: fonts and textures ready (assets=%s)", assetDir_.c_str());
    if (!offscreen_) {
        const bool audioReady = audio_.init();
        dbgLog(audioReady ? DebugLevel::Info : DebugLevel::Warn, "audio: %s",
               audioReady ? "ready" : "unavailable");
        if (options_.mute) audio_.setMuted(true);
    }
    RNG rng(0xB0BB1E5EEDULL);
    bubbles_.clear();
    for (int i = 0; i < 64; ++i) {
        Bubble b;
        b.x = rng.unit();
        b.y = rng.unit();
        b.r = 0.8f + rng.unit() * 2.2f;
        b.speed = 8.0f + rng.unit() * 24.0f;
        b.phase = rng.unit() * 6.28318f;
        b.alpha = 34.0f + rng.unit() * 92.0f;
        bubbles_.push_back(b);
    }
    perfLast_ = SDL_GetPerformanceCounter();
    return true;
}

bool App::initWindow() {
    const std::string title = tr("ТРИТОН — Глубины Трития");
    window_ = SDL_CreateWindow(title.c_str(), SCREEN_W, SCREEN_H, SDL_WINDOW_RESIZABLE);
    if (!window_) {
        SDL_Log("TRITON: SDL_CreateWindow failed: %s", SDL_GetError());
        dbgLog(DebugLevel::Error, "window: SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
    SDL_SetWindowMinimumSize(window_, 960, 540);
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) {
        SDL_Log("TRITON: SDL_CreateRenderer failed: %s", SDL_GetError());
        dbgLog(DebugLevel::Error, "renderer: SDL_CreateRenderer failed: %s", SDL_GetError());
        return false;
    }
    {
        int ow = 0, oh = 0;
        SDL_GetRenderOutputSize(renderer_, &ow, &oh);
        const char* rendererName = SDL_GetRendererName(renderer_);
        dbgLog(DebugLevel::Info, "window: %dx%d, renderer=%s, output=%dx%d", SCREEN_W, SCREEN_H,
               rendererName ? rendererName : "?", ow, oh);
    }
    {
        const std::string iconPath = assetDir_ + "icon.bmp";
        if (SDL_Surface* icon = SDL_LoadBMP(iconPath.c_str())) {
            SDL_SetWindowIcon(window_, icon);
            SDL_DestroySurface(icon);
        } else {
            SDL_Log("TRITON: window icon missing: %s", iconPath.c_str());
            dbgLog(DebugLevel::Warn, "window: icon missing: %s", iconPath.c_str());
        }
    }
    SDL_SetRenderVSync(renderer_, 1);
    offscreen_ = false;
    if (!initCommon(assetDir_)) {
        SDL_Log("TRITON: initCommon failed");
        dbgLog(DebugLevel::Error, "init: initCommon failed");
        return false;
    }
    rebuildOutputLayout();
    dbgLog(DebugLevel::Info, "output: %dx%d window pixels, logical %dx%d, scale %.2f", outW_, outH_, SCREEN_W,
           SCREEN_H, outScale_);
    return true;
}

bool App::initOffscreen() {
    offscreen_ = true;
    int w = std::max(1, static_cast<int>(std::lround(SCREEN_W * options_.shotsScale)));
    int h = std::max(1, static_cast<int>(std::lround(SCREEN_H * options_.shotsScale)));
    offscreenSurface_ = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888);
    if (!offscreenSurface_) {
        SDL_Log("TRITON: SDL_CreateSurface failed: %s", SDL_GetError());
        dbgLog(DebugLevel::Error, "offscreen: SDL_CreateSurface failed: %s", SDL_GetError());
        return false;
    }
    renderer_ = SDL_CreateSoftwareRenderer(offscreenSurface_);
    if (!renderer_) {
        SDL_Log("TRITON: SDL_CreateSoftwareRenderer failed: %s", SDL_GetError());
        dbgLog(DebugLevel::Error, "offscreen: SDL_CreateSoftwareRenderer failed: %s", SDL_GetError());
        return false;
    }
    dbgLog(DebugLevel::Info, "offscreen: %dx%d software surface, scale %.2f", w, h, options_.shotsScale);
    if (!initCommon(assetDir_)) {
        SDL_Log("TRITON: initCommon failed");
        dbgLog(DebugLevel::Error, "init: initCommon failed");
        return false;
    }
    rebuildOutputLayout();
    dbgLog(DebugLevel::Info, "output: %dx%d offscreen pixels, logical %dx%d, scale %.2f", outW_, outH_, SCREEN_W,
           SCREEN_H, outScale_);
    return true;
}

void App::cleanup() {
    if (consoleOpen_ && window_ && !offscreen_) SDL_StopTextInput(window_);
    if (active_ && !options_.noSave && !offscreen_) {
        if (!savePath_.empty()) saveProfile(profile_, savePath_);
        if (screen_ == Screen::Play && game.inRun && !runSavedOnExit_) persistRunSnapshot(false);
    }
    active_ = false;
    destroySavedRunTexture();
    audio_.shutdown();
    gfx_.shutdown();
    if (cursor_) {
        SDL_DestroyCursor(cursor_);
        cursor_ = nullptr;
    }
    if (renderer_) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    if (offscreenSurface_) {
        SDL_DestroySurface(offscreenSurface_);
        offscreenSurface_ = nullptr;
    }
}

void App::rebuildOutputLayout() {
    if (offscreen_) {
        outW_ = offscreenSurface_ ? offscreenSurface_->w : SCREEN_W;
        outH_ = offscreenSurface_ ? offscreenSurface_->h : SCREEN_H;
        float sc = std::min(static_cast<float>(outW_) / SCREEN_W, static_cast<float>(outH_) / SCREEN_H);
        if (sc <= 0.0f) sc = 1.0f;
        outScale_ = sc;
        float dw = SCREEN_W * sc, dh = SCREEN_H * sc;
        outDest_ = Rect{(outW_ - dw) * 0.5f, (outH_ - dh) * 0.5f, dw, dh};
        return;
    }
    int w = SCREEN_W, h = SCREEN_H;
    if (renderer_) SDL_GetRenderOutputSize(renderer_, &w, &h);
    if (w <= 0 || h <= 0) {
        w = SCREEN_W;
        h = SCREEN_H;
    }
    outW_ = w;
    outH_ = h;
    // Letterbox inside the window's safe area: on Android the status bar and
    // the gesture pill overlay the window (edge-to-edge), so the frame must
    // fit between them instead of touching the raw window edges.
    float sx = 0.0f, sy = 0.0f, sw = static_cast<float>(w), sh = static_cast<float>(h);
    SDL_Rect safe{};
    if (window_ && SDL_GetWindowSafeArea(window_, &safe) && !SDL_RectEmpty(&safe)) {
        int ww = 0, wh = 0;
        SDL_GetWindowSize(window_, &ww, &wh);
        if (ww > 0 && wh > 0) {
            const float kx = static_cast<float>(w) / ww, ky = static_cast<float>(h) / wh;
            sx = safe.x * kx;
            sy = safe.y * ky;
            sw = safe.w * kx;
            sh = safe.h * ky;
            if (sw <= 0.0f || sh <= 0.0f) {
                sx = 0.0f;
                sy = 0.0f;
                sw = static_cast<float>(w);
                sh = static_cast<float>(h);
            }
        }
    }
    float sc = std::min(sw / SCREEN_W, sh / SCREEN_H);
    if (sc <= 0.0f) sc = 1.0f;
    outScale_ = sc;
    float dw = SCREEN_W * sc, dh = SCREEN_H * sc;
    outDest_ = Rect{sx + (sw - dw) * 0.5f, sy + (sh - dh) * 0.5f, dw, dh};
}

void App::updateMouseFromWindow(float wx, float wy) {
    if (offscreen_ || !window_) {
        mouseX_ = mouseY_ = -1000.0f;
        return;
    }
    rebuildOutputLayout();
    int ww = 0, wh = 0;
    SDL_GetWindowSize(window_, &ww, &wh);
    if (ww <= 0 || wh <= 0 || outDest_.w <= 0 || outDest_.h <= 0) {
        mouseX_ = mouseY_ = -1000.0f;
        return;
    }
    float px = wx * (static_cast<float>(outW_) / ww);
    float py = wy * (static_cast<float>(outH_) / wh);
    mouseX_ = (px - outDest_.x) * SCREEN_W / outDest_.w;
    mouseY_ = (py - outDest_.y) * SCREEN_H / outDest_.h;
}

void App::updateMouseFromState() {
    if (offscreen_ || !window_) {
        mouseX_ = mouseY_ = -1000.0f;
        return;
    }
    float x = 0.0f, y = 0.0f;
    SDL_GetMouseState(&x, &y);
    updateMouseFromWindow(x, y);
}

bool App::saveScreenshot(const std::string& path) {
    if (!renderer_) return false;
    SDL_Surface* ss = SDL_RenderReadPixels(renderer_, nullptr);
    if (!ss) {
        SDL_Log("TRITON: SDL_RenderReadPixels failed: %s", SDL_GetError());
        return false;
    }
    bool ok = SDL_SaveBMP(ss, path.c_str());
    if (!ok) SDL_Log("TRITON: SDL_SaveBMP(%s) failed: %s", path.c_str(), SDL_GetError());
    SDL_DestroySurface(ss);
    return ok;
}

void App::destroySavedRunTexture() {
    if (savedRunThumbnail_) {
        SDL_DestroyTexture(savedRunThumbnail_);
        savedRunThumbnail_ = nullptr;
    }
}

void App::installSavedRunPreview(SavedRunPreview preview) {
    destroySavedRunTexture();
    savedRun_ = std::move(preview);
    if (!savedRun_.valid || savedRun_.thumbnail.empty() || !renderer_) return;
    const int w = savedRun_.thumbnailWidth;
    const int h = savedRun_.thumbnailHeight;
    if (w <= 0 || h <= 0 || savedRun_.thumbnail.size() != static_cast<size_t>(w) * h * 4u) return;
    SDL_Texture* tex = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) return;
    if (!SDL_UpdateTexture(tex, nullptr, savedRun_.thumbnail.data(), w * 4)) {
        SDL_DestroyTexture(tex);
        return;
    }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    savedRunThumbnail_ = tex;
}

void App::refreshSavedRunPreview() {
    SavedRunPreview preview;
    if (!runPath_.empty() && loadRunPreview(runPath_, preview)) {
        installSavedRunPreview(std::move(preview));
        return;
    }
    installSavedRunPreview(SavedRunPreview{});
}

void App::discardSavedRunSnapshot() {
    if (!options_.noSave && !runPath_.empty()) deleteRunSnapshot(runPath_);
    installSavedRunPreview(SavedRunPreview{});
    runSavedOnExit_ = false;
}

bool App::captureRunThumbnail(std::vector<uint8_t>& rgba, int& width, int& height) {
    rgba.clear();
    width = 0;
    height = 0;
    if (!renderer_ || !game.inRun || game.level.w <= 0) return false;

    SDL_Texture* target = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                            SCREEN_W, SCREEN_H);
    if (!target) return false;
    if (!SDL_SetRenderTarget(renderer_, target)) {
        SDL_DestroyTexture(target);
        return false;
    }

    // Draw one clean gameplay frame into an off-screen target, without the
    // pause backdrop or any click regions. The map viewport crop is scaled to
    // the thumbnail size with a linear filter so it reads as a tiny screenshot.
    const Overlay previousOverlay = overlay_;
    const int previousTurret = turretPlacement_;
    const float previousPixelScale = gfx_.pixelScale();
    overlay_ = Overlay::None;
    turretPlacement_ = -1;
    gfx_.setButtons(nullptr);
    gfx_.setPixelScale(1.0f);
    SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
    SDL_SetRenderViewport(renderer_, nullptr);
    drawPlay();
    const SDL_Rect crop{static_cast<int>(PLAY_MAP_X), static_cast<int>(PLAY_MAP_Y),
                        static_cast<int>(PLAY_MAP_W), static_cast<int>(PLAY_MAP_H)};
    SDL_Surface* frame = SDL_RenderReadPixels(renderer_, &crop);

    overlay_ = previousOverlay;
    turretPlacement_ = previousTurret;
    gfx_.setPixelScale(previousPixelScale);
    gfx_.setButtons(consoleOpen_ || diveAnimActive_ ? nullptr : &buttons_);
    SDL_SetRenderTarget(renderer_, nullptr);
    SDL_DestroyTexture(target);
    if (!frame) return false;

    SDL_Surface* thumb = SDL_CreateSurface(RUN_THUMBNAIL_W, RUN_THUMBNAIL_H, SDL_PIXELFORMAT_RGBA32);
    if (!thumb) {
        SDL_DestroySurface(frame);
        return false;
    }
    bool ok = SDL_BlitSurfaceScaled(frame, nullptr, thumb, nullptr, SDL_SCALEMODE_LINEAR) &&
              SDL_LockSurface(thumb);
    SDL_DestroySurface(frame);
    if (!ok) {
        SDL_DestroySurface(thumb);
        return false;
    }
    rgba.resize(static_cast<size_t>(RUN_THUMBNAIL_W) * RUN_THUMBNAIL_H * 4u);
    const auto* pixels = static_cast<const uint8_t*>(thumb->pixels);
    for (int y = 0; y < RUN_THUMBNAIL_H; ++y) {
        std::memcpy(rgba.data() + static_cast<size_t>(y) * RUN_THUMBNAIL_W * 4u,
                    pixels + static_cast<size_t>(y) * static_cast<size_t>(thumb->pitch),
                    static_cast<size_t>(RUN_THUMBNAIL_W) * 4u);
    }
    SDL_UnlockSurface(thumb);
    SDL_DestroySurface(thumb);
    width = RUN_THUMBNAIL_W;
    height = RUN_THUMBNAIL_H;
    return true;
}

bool App::persistRunSnapshot(bool updatePreview) {
    if (options_.noSave || runPath_.empty() || !game.inRun || game.level.w <= 0) return false;
    if (game.isAbyssal() && game.world) {
        // The Abyssal map is a separate persistent file. Flush the current
        // scroll window before taking the snapshot so visited ground, looted
        // resources and cleared arks survive the suspended dive.
        game.world->flushWindow(game.level);
        if (!abyssalPath_.empty() && !abyssalWorld_.save(abyssalPath_)) {
            dbgLog(DebugLevel::Warn, "run: could not persist abyssal world for suspended dive");
        }
    }
    if (!savePath_.empty()) saveProfile(profile_, savePath_);

    // Only modal story screens need to come back after Continue. Pausing,
    // showing the map or closing a terminal simply returns to the live level.
    int resumeOverlay = static_cast<int>(Overlay::None);
    int resumeLore = -1;
    if (overlay_ == Overlay::Lore) {
        resumeOverlay = static_cast<int>(Overlay::Lore);
        resumeLore = loreModalIndex_;
    } else if (overlay_ == Overlay::Choice) {
        resumeOverlay = static_cast<int>(Overlay::Choice);
    }

    std::vector<uint8_t> thumbnail;
    int thumbW = 0, thumbH = 0;
    if (renderer_) captureRunThumbnail(thumbnail, thumbW, thumbH);
    const bool ok = saveRunSnapshot(game, resumeOverlay, resumeLore, thumbnail, thumbW, thumbH, runPath_);
    if (ok) {
        dbgLog(DebugLevel::Info, "run: snapshot saved (%d bytes thumbnail %dx%d)",
               static_cast<int>(thumbnail.size()), thumbW, thumbH);
        if (updatePreview) refreshSavedRunPreview();
    } else {
        dbgLog(DebugLevel::Error, "run: snapshot save failed: %s", runPath_.c_str());
    }
    return ok;
}

bool App::continueSavedRun() {
    if (runPath_.empty()) return false;
    Game loaded;
    int resumeOverlay = static_cast<int>(Overlay::None);
    int resumeLore = -1;
    if (!loadRunSnapshot(loaded, profile_, &abyssalWorld_, resumeOverlay, resumeLore, runPath_)) return false;

    game = std::move(loaded);
    contractIndex_ = -1;
    abyssalPending_ = false;
    storyPendingDive_ = -1;
    storyPendingOption_ = 0;
    if (game.mode == GameMode::Story) {
        storyDiveEvent_ = game.storyEvent;
        storyDiveOption_ = game.storyOption;
    }
    shuttleReturn_ = Screen::Hub;
    shuttleSelected_ = clampInt(game.shuttleIdx, 0, SHUTTLE_COUNT - 1);
    hubShuttle_ = shuttleSelected_;
    turretPlacement_ = -1;
    playBannerKey_ = 0;
    playBannerTime_ = 0.0f;
    playBannerText_.clear();
    pauseNotice_.clear();
    runSavedOnExit_ = false;
    setScreen(Screen::Play);
    overlay_ = static_cast<Overlay>(resumeOverlay);
    loreModalIndex_ = overlay_ == Overlay::Lore ? resumeLore : -1;
    snapCamera();
    audio_.play(Sfx::Confirm, 0.9f);
    return true;
}

// ---------------------------------------------------------------------------
// Events and input
// ---------------------------------------------------------------------------

bool App::handleEvent(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_QUIT) return false;
    if (ev.type == SDL_EVENT_TEXT_INPUT) {
        if (consoleOpen_ && SDL_GetTicksNS() >= consoleIgnoreTextUntil_) {
            handleConsoleText(ev.text.text ? ev.text.text : "");
        }
        return true;
    }
    if (ev.type == SDL_EVENT_WINDOW_RESIZED || ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
        ev.type == SDL_EVENT_WINDOW_SAFE_AREA_CHANGED ||
        ev.type == SDL_EVENT_WINDOW_MAXIMIZED || ev.type == SDL_EVENT_WINDOW_RESTORED) {
        rebuildOutputLayout();
        updateMouseFromState();
        return true;
    }
    if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        updateMouseFromWindow(ev.motion.x, ev.motion.y);
        if (eventBoardDragging_ && screen_ == Screen::Menu) eventBoardDragTo(mouseY_);
        return true;
    }
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
        eventBoardDragging_ = false;
        return true;
    }
    if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
        if (consoleOpen_) {
            if (ev.wheel.y > 0.0f) consoleScrollBy(2);
            else if (ev.wheel.y < 0.0f) consoleScrollBy(-2);
            return true;
        }
        if (screen_ == Screen::Help) {
            helpScroll_ = clampF(helpScroll_ - ev.wheel.y * 56.0f, 0.0f, helpMaxScroll_);
        } else if (screen_ == Screen::Menu && !langMenuOpen_ && eventBoardPanel_.w > 0.0f &&
                   eventBoardPanel_.contains(mouseX_, mouseY_)) {
            eventBoardScrollBy(-ev.wheel.y * 72.0f);
        }
        return true;
    }
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
        // An open console is modal for game input: clicks must not activate
        // the controls or the map underneath it.
        if (consoleOpen_) return true;
        updateMouseFromWindow(ev.button.x, ev.button.y);
        if (screen_ == Screen::Play && overlay_ == Overlay::None && game.controlLocked() &&
            Rect{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H}.contains(mouseX_, mouseY_)) {
            return true;
        }
        // An open language picker behaves like a menu: a click outside closes
        // it instead of activating the control underneath.
        if (screen_ == Screen::Menu && langMenuOpen_ && !langPopupRect_.contains(mouseX_, mouseY_) &&
            !langButtonRect_.contains(mouseX_, mouseY_)) {
            langMenuOpen_ = false;
            audio_.play(Sfx::UiClick, 0.5f);
            return true;
        }
        if (screen_ == Screen::Menu && !langMenuOpen_ && eventBoardTrack_.w > 0.0f) {
            if (eventBoardThumb_.w > 0.0f && eventBoardThumb_.contains(mouseX_, mouseY_)) {
                eventBoardDragging_ = true;
                eventBoardDragGrab_ = mouseY_ - eventBoardThumb_.y;
                return true;
            }
            if (eventBoardTrack_.contains(mouseX_, mouseY_)) {
                eventBoardDragging_ = true;
                eventBoardDragGrab_ = eventBoardThumb_.h * 0.5f;
                eventBoardDragTo(mouseY_);
                return true;
            }
        }
        // In aiming mode a click on the map fires the harpoon.
        if (screen_ == Screen::Play && overlay_ == Overlay::None && game.targeting) {
            Rect mapArea{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
            if (mapArea.contains(mouseX_, mouseY_) && game.level.w > 0) {
                int tx = static_cast<int>(std::floor(clampedCameraX() + (mouseX_ - PLAY_MAP_X) / TILE));
                int ty = static_cast<int>(std::floor(clampedCameraY() + (mouseY_ - PLAY_MAP_Y) / TILE));
                if (game.level.inside(tx, ty)) doAimAt(tx, ty);
                return true;
            }
        }
        if (screen_ == Screen::Play && overlay_ == Overlay::None && turretPlacement_ >= 0 && game.isDefense()) {
            Rect mapArea{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
            if (mapArea.contains(mouseX_, mouseY_) && game.level.w > 0) {
                int tx = static_cast<int>(std::floor(clampedCameraX() + (mouseX_ - PLAY_MAP_X) / TILE));
                int ty = static_cast<int>(std::floor(clampedCameraY() + (mouseY_ - PLAY_MAP_Y) / TILE));
                if (game.level.inside(tx, ty)) {
                    std::string reason;
                    if (game.placeTurret(turretPlacement_, tx, ty, &reason)) {
                        audio_.play(Sfx::Confirm, 0.85f);
                        const int type = turretPlacement_;
                        if (type >= 0 && type < static_cast<int>(turretDefs().size()) &&
                            game.carriedTritium < turretDefs()[static_cast<size_t>(type)].cost) {
                            turretPlacement_ = -1;
                        }
                    } else {
                        audio_.play(Sfx::Error, 0.7f);
                        game.addLog(reason, pal::Amber);
                    }
                    return true;
                }
            }
        }
        // Touch navigation: tap the map to act. A tap on an adjacent tile walks
        // (or attacks) there; a tap farther away makes a single deliberate step
        // along the way — one tap is always at most one turn.
        if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting && turretPlacement_ < 0 &&
            game.level.w > 0) {
            Rect mapArea{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
            if (mapArea.contains(mouseX_, mouseY_)) {
                int tx = static_cast<int>(std::floor(clampedCameraX() + (mouseX_ - PLAY_MAP_X) / TILE));
                int ty = static_cast<int>(std::floor(clampedCameraY() + (mouseY_ - PLAY_MAP_Y) / TILE));
                if (game.level.inside(tx, ty)) doMoveToward(tx, ty);
                return true;
            }
        }
        for (auto it = buttons_.rbegin(); it != buttons_.rend(); ++it) {
            if (it->rect.contains(mouseX_, mouseY_)) {
                if (it->enabled) dispatchAction(it->action);
                else audio_.play(Sfx::Error, 0.6f);
                return true;
            }
        }
        return true;
    }
    if (ev.type == SDL_EVENT_KEY_DOWN) {
        int sc = ev.key.scancode;
        // `~` (the grave/tilde physical key) toggles the console from any
        // screen, including pause, maps and the dive intro.
        if (sc == SDL_SCANCODE_GRAVE || ev.key.key == SDLK_TILDE || ev.key.key == SDLK_GRAVE) {
            if (!ev.key.repeat) toggleConsole();
            return true;
        }
        if (consoleOpen_) {
            handleConsoleKey(ev);
            return true;
        }
        if (ev.key.repeat) {
            if (screen_ == Screen::Help &&
                (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_PAGEUP ||
                 sc == SDL_SCANCODE_PAGEDOWN)) {
                handleKey(ev.key.key, sc);
            }
            return true;
        }
        if (sc == SDL_SCANCODE_F10) {
            audio_.toggleMute();
            return true;
        }
        if (sc == SDL_SCANCODE_F11) {
            if (window_) {
                bool isFull = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
                SDL_SetWindowFullscreen(window_, !isFull);
            }
            return true;
        }
        handleKey(ev.key.key, sc);
        return true;
    }
    return true;
}

void App::handleKey(const SDL_Keycode& key, int sc) {
    (void)key;
    // The Android back button surfaces as AC_BACK and must behave like Escape:
    // close overlays, pause the dive, leave screens.
    if (sc == SDL_SCANCODE_AC_BACK) sc = SDL_SCANCODE_ESCAPE;
    if (screen_ == Screen::Menu && langMenuOpen_) {
        if (sc == SDL_SCANCODE_ESCAPE) {
            langMenuOpen_ = false;
            audio_.play(Sfx::UiClick, 0.5f);
            return;
        }
        if (sc >= SDL_SCANCODE_1 && sc < SDL_SCANCODE_1 + LANG_COUNT) {
            dispatchAction(ACT_LANG_PICK + (sc - SDL_SCANCODE_1));
            return;
        }
    }
    auto activateMenu = [&](int idx) {
        switch (idx) {
            case 0: dispatchAction(ACT_MENU_DIVE); break;
            case 1: dispatchAction(ACT_MENU_ARCHIVE); break;
            case 2: dispatchAction(ACT_MENU_HELP); break;
            default: dispatchAction(ACT_MENU_QUIT); break;
        }
    };
    if (overlay_ != Overlay::None) {
        if (overlay_ == Overlay::Pause) {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER)
                dispatchAction(ACT_PAUSE_RESUME);
            else if (sc == SDL_SCANCODE_A) dispatchAction(ACT_PAUSE_ASCENT);
            else if (sc == SDL_SCANCODE_S) dispatchAction(ACT_PAUSE_SAVE_EXIT);
            return;
        }
        if (overlay_ == Overlay::Map) {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_M || sc == SDL_SCANCODE_TAB)
                dispatchAction(ACT_MAP_CLOSE);
            return;
        }
        if (overlay_ == Overlay::Lore) {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_E || sc == SDL_SCANCODE_RETURN ||
                sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_KP_ENTER)
                dispatchAction(ACT_LORE_CLOSE);
            return;
        }
        if (overlay_ == Overlay::Choice) {
            if (sc == SDL_SCANCODE_ESCAPE) dispatchAction(ACT_CHOICE_CANCEL);
            else if (sc == SDL_SCANCODE_1) dispatchAction(ACT_CHOICE + 0);
            else if (sc == SDL_SCANCODE_2) dispatchAction(ACT_CHOICE + 1);
            else if (sc == SDL_SCANCODE_3) dispatchAction(ACT_CHOICE + 2);
            return;
        }
    }

    switch (screen_) {
        case Screen::Menu: {
            if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                menuIndex_ = (menuIndex_ + 3) % 4;
                audio_.play(Sfx::UiMove);
            } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                menuIndex_ = (menuIndex_ + 1) % 4;
                audio_.play(Sfx::UiMove);
            } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SPACE) {
                activateMenu(menuIndex_);
            } else if (sc == SDL_SCANCODE_B) {
                dispatchAction(ACT_MENU_EVENT);
            } else if (sc == SDL_SCANCODE_C && !langMenuOpen_) {
                dispatchAction(ACT_MENU_CONTINUE);
            } else if (sc == SDL_SCANCODE_E && !langMenuOpen_) {
                dispatchAction(ACT_STORY_OPEN);
            }
            break;
        }
        case Screen::Shuttle: {
            if (diveAnimActive_) break;  // the dive intro cannot be interrupted
            const int shuttleCount = static_cast<int>(shuttleDefs().size());
            int picked = -1;
            if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_5) picked = sc - SDL_SCANCODE_1;
            if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_5) picked = sc - SDL_SCANCODE_KP_1;
            if (picked >= 0 && picked < shuttleCount)
                dispatchAction(ACT_SHUTTLE_PICK + picked);
            else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SPACE)
                dispatchAction(ACT_SHUTTLE_START);
            else if (sc == SDL_SCANCODE_ESCAPE) dispatchAction(ACT_SHUTTLE_BACK);
            else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT) {
                const int dir = sc == SDL_SCANCODE_LEFT ? -1 : 1;
                for (int step = 1; step <= shuttleCount; ++step) {
                    int cand = (shuttleSelected_ + dir * step + shuttleCount * 2) % shuttleCount;
                    if (shuttleUnlocked(profile_, cand)) {
                        dispatchAction(ACT_SHUTTLE_PICK + cand);
                        break;
                    }
                }
            }
            break;
        }
        case Screen::Hub: {
            if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SPACE)
                dispatchAction(ACT_HUB_DIVE);
            else if (sc == SDL_SCANCODE_I) dispatchAction(ACT_HUB_ARMORY);
            else if (sc == SDL_SCANCODE_T) dispatchAction(ACT_HUB_ARTIFACTS);
            else if (sc == SDL_SCANCODE_R) dispatchAction(ACT_HUB_REPAIR);
            else if (sc == SDL_SCANCODE_ESCAPE) dispatchAction(ACT_HUB_MENU);
            else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT) {
                const int count = static_cast<int>(shuttleDefs().size());
                int next = (hubShuttle_ + (sc == SDL_SCANCODE_LEFT ? -1 : 1) + count) % count;
                dispatchAction(ACT_HUB_SHUTTLE + next);
            } else if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_7)
                dispatchAction(ACT_HUB_UPGRADE + (sc - SDL_SCANCODE_1));
            break;
        }
        case Screen::Archive: {
            const int count = archiveTab_ == 0 ? static_cast<int>(loreDefs().size())
                             : archiveTab_ == 1 ? static_cast<int>(enemyDefs().size())
                                                : ACH_COUNT;
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) dispatchAction(ACT_ARCHIVE_BACK);
            else if (sc == SDL_SCANCODE_TAB)
                dispatchAction(archiveTab_ == 0 ? ACT_ARCHIVE_TAB_BESTIARY
                                                 : archiveTab_ == 1 ? ACT_ARCHIVE_TAB_ACHIEVEMENTS
                                                                    : ACT_ARCHIVE_TAB_LORE);
            else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                archiveSelected_ = (archiveSelected_ + count - 1) % count;
                audio_.play(Sfx::UiMove);
            } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                archiveSelected_ = (archiveSelected_ + 1) % count;
                audio_.play(Sfx::UiMove);
            } else if (sc == SDL_SCANCODE_PAGEUP) {
                archiveSelected_ = (archiveSelected_ + count - 5) % count;
                audio_.play(Sfx::UiMove);
            } else if (sc == SDL_SCANCODE_PAGEDOWN) {
                archiveSelected_ = (archiveSelected_ + 5) % count;
                audio_.play(Sfx::UiMove);
            } else if (sc == SDL_SCANCODE_1) dispatchAction(ACT_ARCHIVE_TAB_LORE);
            else if (sc == SDL_SCANCODE_2) dispatchAction(ACT_ARCHIVE_TAB_BESTIARY);
            else if (sc == SDL_SCANCODE_3) dispatchAction(ACT_ARCHIVE_TAB_ACHIEVEMENTS);
            break;
        }
        case Screen::Help: {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE ||
                sc == SDL_SCANCODE_KP_ENTER) {
                dispatchAction(ACT_HELP_BACK);
            } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                helpScroll_ = clampF(helpScroll_ - 40.0f, 0.0f, helpMaxScroll_);
            } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                helpScroll_ = clampF(helpScroll_ + 40.0f, 0.0f, helpMaxScroll_);
            } else if (sc == SDL_SCANCODE_PAGEUP) {
                helpScroll_ = clampF(helpScroll_ - 200.0f, 0.0f, helpMaxScroll_);
            } else if (sc == SDL_SCANCODE_PAGEDOWN) {
                helpScroll_ = clampF(helpScroll_ + 200.0f, 0.0f, helpMaxScroll_);
            } else if (sc == SDL_SCANCODE_HOME) {
                helpScroll_ = 0.0f;
            } else if (sc == SDL_SCANCODE_END) {
                helpScroll_ = helpMaxScroll_;
            }
            break;
        }
        case Screen::Contracts: {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) {
                dispatchAction(ACT_CONTRACTS_BACK);
            } else if (sc == SDL_SCANCODE_LEFT) {
                dispatchAction(ACT_CONTRACTS_PREV);
            } else if (sc == SDL_SCANCODE_RIGHT) {
                dispatchAction(ACT_CONTRACTS_NEXT);
            } else if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_3) {
                int idx = contractPage_ * 3 + (sc - SDL_SCANCODE_1);
                if (idx < static_cast<int>(contractDefs().size()))
                    dispatchAction(ACT_CONTRACTS_ACCEPT + idx);
            }
            break;
        }
        case Screen::Abyssal: {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) {
                dispatchAction(ACT_ABYSSAL_BACK);
            } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SPACE) {
                dispatchAction(ACT_ABYSSAL_DIVE);
            }
            break;
        }
        case Screen::Story: {
            storyHandleKey(sc);
            break;
        }
        case Screen::Armory: {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) {
                dispatchAction(ACT_ARMORY_BACK);
            } else if (sc >= SDL_SCANCODE_1 && sc < SDL_SCANCODE_1 + ITEM_COUNT) {
                dispatchAction(ACT_ARMORY_BUY + (sc - SDL_SCANCODE_1));
            } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT) {
                const int count = static_cast<int>(shuttleDefs().size());
                int next = (hubShuttle_ + (sc == SDL_SCANCODE_LEFT ? -1 : 1) + count) % count;
                dispatchAction(ACT_ARMORY_SHUTTLE + next);
            }
            break;
        }
        case Screen::Artifacts: {
            if (artifactFusionOpen_) {
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
                    sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_F)
                    dispatchAction(ACT_ARTIFACTS_FUSE_CLOSE);
            } else if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) {
                dispatchAction(ACT_ARTIFACTS_BACK);
            } else if (sc == SDL_SCANCODE_F) {
                dispatchAction(ACT_ARTIFACTS_FUSE);
            } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT) {
                const int count = static_cast<int>(shuttleDefs().size());
                int next = (hubShuttle_ + (sc == SDL_SCANCODE_LEFT ? -1 : 1) + count) % count;
                dispatchAction(ACT_ARTIFACTS_SHUTTLE + next);
            }
            break;
        }
        case Screen::Summary: {
            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE ||
                sc == SDL_SCANCODE_KP_ENTER)
                dispatchAction(ACT_SUMMARY_CONTINUE);
            break;
        }
        case Screen::Play: {
            handlePlayKey(sc);
            break;
        }
    }
}

void App::handlePlayKey(int sc) {
    // A heavy enemy special just played: let its animation finish before the
    // diver acts again. Pausing and opening the map stay available.
    if (playControlLocked() && sc != SDL_SCANCODE_ESCAPE && sc != SDL_SCANCODE_M && sc != SDL_SCANCODE_TAB) return;
    if (game.targeting) {
        if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_F) {
            game.cancelAim();
            audio_.play(Sfx::UiMove);
            return;
        }
        int dx = 0, dy = 0;
        if (dirFromScancode(sc, dx, dy)) {
            const int range = std::max(1, game.aimRange());
            doAimAt(game.player.x + dx * range, game.player.y + dy * range);
        }
        return;
    }
    if (turretPlacement_ >= 0 && sc == SDL_SCANCODE_ESCAPE) {
        turretPlacement_ = -1;
        audio_.play(Sfx::UiMove);
        return;
    }
    int dx = 0, dy = 0;
    if (dirFromScancode(sc, dx, dy)) {
        doMove(dx, dy);
        return;
    }
    switch (sc) {
        case SDL_SCANCODE_SPACE:
        case SDL_SCANCODE_KP_5:
        case SDL_SCANCODE_PERIOD:
            doWait();
            break;
        case SDL_SCANCODE_F:
            turretPlacement_ = -1;
            if (game.beginAim()) audio_.play(Sfx::UiClick, 0.6f);
            else audio_.play(Sfx::Error, 0.7f);
            break;
        case SDL_SCANCODE_G:
            doSonar();
            break;
        case SDL_SCANCODE_R:
            doShock();
            break;
        case SDL_SCANCODE_Q:
            turretPlacement_ = -1;
            doSignatureAbility();
            break;
        case SDL_SCANCODE_X:
            turretPlacement_ = -1;
            doUltimate();
            break;
        case SDL_SCANCODE_E:
            doInteract();
            break;
        case SDL_SCANCODE_1:
            doUseItem(0);
            break;
        case SDL_SCANCODE_2:
            doUseItem(1);
            break;
        case SDL_SCANCODE_3:
            doUseItem(2);
            break;
        case SDL_SCANCODE_4:
            doUseItem(3);
            break;
        case SDL_SCANCODE_5:
        case SDL_SCANCODE_6: {
            if (!game.isDefense()) break;
            int type = sc - SDL_SCANCODE_5;
            if (type < 0 || type >= static_cast<int>(turretDefs().size())) break;
            if (turretPlacement_ == type) {
                turretPlacement_ = -1;
                audio_.play(Sfx::UiMove);
                break;
            }
            const TurretDef& def = turretDefs()[static_cast<size_t>(type)];
            if (game.carriedTritium < def.cost) {
                game.addLog(fmt("Недостаточно трития для %s: нужно %d, в трюме %d.", def.name.c_str(), def.cost,
                                game.carriedTritium),
                            pal::Amber);
                audio_.play(Sfx::Error, 0.7f);
                break;
            }
            turretPlacement_ = type;
            audio_.play(Sfx::UiClick, 0.6f);
            break;
        }
        case SDL_SCANCODE_M:
        case SDL_SCANCODE_TAB:
            overlay_ = Overlay::Map;
            audio_.play(Sfx::UiClick, 0.6f);
            break;
        case SDL_SCANCODE_ESCAPE:
            overlay_ = Overlay::Pause;
            audio_.play(Sfx::UiClick, 0.6f);
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Gameplay action wrappers
// ---------------------------------------------------------------------------

bool App::playControlLocked() const {
    return screen_ == Screen::Play && overlay_ == Overlay::None && game.controlLocked();
}

void App::doMove(int dx, int dy) {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    bool hadEnemy = game.enemyAt(game.player.x + dx, game.player.y + dy) != nullptr;
    bool ok = game.tryMove(dx, dy);
    if (ok) {
        if (hadEnemy) audio_.play(Sfx::Hit, 0.85f);
        else audio_.play(Sfx::UiMove, 0.35f);
    }
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doMoveToward(int tx, int ty) {
    const int dx = tx - game.player.x, dy = ty - game.player.y;
    if (dx == 0 && dy == 0) {
        doWait();
        return;
    }
    // A tap is always at most one deliberate turn: step (or bump, or melee
    // attack) along the sign of the delta, exactly like one key press.
    const int sx = (dx > 0) - (dx < 0);
    const int sy = (dy > 0) - (dy < 0);
    doMove(sx, sy);
}

void App::doFireHarpoon(int tx, int ty) {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    bool ok = game.fireHarpoonAt(tx, ty);
    if (ok) audio_.play(Sfx::Shoot, 0.9f);
    else audio_.play(Sfx::Error, 0.7f);
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doAimAt(int tx, int ty) {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    const AimKind kind = game.aimKind;
    bool ok = game.fireAimedAt(tx, ty);
    if (ok) {
        if (kind == AimKind::Dash) {
            audio_.play(Sfx::UiMove, 0.85f);
            snapCameraNext_ = true;
        } else {
            audio_.play(Sfx::Shoot, 0.9f);
        }
    } else {
        audio_.play(Sfx::Error, 0.7f);
    }
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doSignatureAbility() {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    const bool wasTargeting = game.targeting;
    bool ok = game.signatureAbility();
    if (ok) {
        if (game.targeting && !wasTargeting) {
            audio_.play(Sfx::UiClick, 0.6f);
        } else {
            switch (game.shuttleIdx) {
                case SH_BATH: audio_.play(Sfx::Confirm, 0.85f); break;
                case SH_NAUTILUS: audio_.play(Sfx::UiMove, 0.8f); break;
                case SH_SYMBIONT: audio_.play(Sfx::Heal, 0.9f); break;
                default: audio_.play(Sfx::Shock, 0.8f); break;
            }
        }
    } else {
        audio_.play(Sfx::Error, 0.7f);
    }
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doUltimate() {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    const bool wasTargeting = game.targeting;
    bool ok = game.ultimateAbility();
    if (ok) {
        if (game.targeting && !wasTargeting) {
            audio_.play(Sfx::UiClick, 0.6f);
        } else {
            switch (game.shuttleIdx) {
                case SH_SYMBIONT: audio_.play(Sfx::Heal, 1.0f); break;
                case SH_DRAGONFLY: audio_.play(Sfx::Shoot, 1.0f); break;
                default: audio_.play(Sfx::Shock, 1.0f); break;
            }
        }
    } else {
        audio_.play(Sfx::Error, 0.7f);
    }
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doSonar() {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    bool ok = game.sonarPulse();
    if (ok) audio_.play(Sfx::Sonar, 1.0f);
    else audio_.play(Sfx::Error, 0.7f);
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doShock() {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    bool ok = game.shockBurst();
    if (ok) audio_.play(Sfx::Shock, 0.9f);
    else audio_.play(Sfx::Error, 0.7f);
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doWait() {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    game.waitTurn();
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doUseItem(int idx) {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    bool ok = game.useItem(idx);
    if (ok) audio_.play(Sfx::Heal, 0.9f);
    else audio_.play(Sfx::Error, 0.7f);
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::doInteract() {
    int prevHp = game.player.hp, prevTrit = game.carriedTritium, prevKills = game.kills;
    int prevSector = game.sector;
    int prevOxygen = game.player.oxygen;
    size_t prevLogs = game.logs.size();
    const Tile& beforeTile = game.level.at(game.player.x, game.player.y);
    const int pocketChargesBefore = beforeTile.obj == ObjType::AirPocket ? beforeTile.amount : -1;
    game.interact();
    bool special = game.requestLore || game.requestFinalChoice || game.sector != prevSector;
    const Tile& afterTile = game.level.at(game.player.x, game.player.y);
    bool pocketUsed = pocketChargesBefore >= 0 &&
                      (afterTile.obj == ObjType::None || afterTile.amount < pocketChargesBefore);
    bool reward = game.carriedTritium > prevTrit || game.player.oxygen > prevOxygen || pocketUsed;
    if (!special && !reward && (game.logs.size() != prevLogs || true)) audio_.play(Sfx::Error, 0.45f);
    afterGameAction(prevHp, prevTrit, prevKills, prevSector, prevOxygen);
}

void App::afterGameAction(int prevHp, int prevTritium, int prevKills, int prevSector, int prevOxygen) {
    (void)prevKills;
    if (screen_ != Screen::Play) return;
    if (game.mawHowlEvents > 0) {
        audio_.play(Sfx::MawHowl, 1.0f);
        game.mawHowlEvents = 0;
    }
    if (game.requestLore) {
        overlay_ = Overlay::Lore;
        loreModalIndex_ = game.targetLoreIndex;
        game.requestLore = false;
        game.targetLoreIndex = -1;
        audio_.play(Sfx::Lore, 1.0f);
        return;
    }
    if (game.requestFinalChoice) {
        overlay_ = Overlay::Choice;
        game.requestFinalChoice = false;
        audio_.play(Sfx::Alert, 0.9f);
        return;
    }
    if (game.player.hp <= 0) {
        finishRun(SummaryKind::Death);
        return;
    }
    if (game.coreDestroyed()) {
        finishRun(SummaryKind::Death);
        return;
    }
    if (game.mode == GameMode::Story && game.storyRequestFinish) {
        game.storyRequestFinish = false;
        finishRun(SummaryKind::Ascent);
        return;
    }
    if (game.sector != prevSector) {
        snapCameraNext_ = true;
        audio_.play(Sfx::Descend, 0.9f);
        return;
    }
    if (game.isAbyssal() && game.windowShifted) {
        // The scroll window recentered: local coordinates jumped, so the
        // camera must snap to the diver's new position.
        game.windowShifted = false;
        snapCameraNext_ = true;
    }
    if (game.carriedTritium > prevTritium || game.player.oxygen > prevOxygen) audio_.play(Sfx::Pickup, 0.75f);
    else if (game.player.hp < prevHp) audio_.play(Sfx::Hurt, 0.9f);
}

// ---------------------------------------------------------------------------
// Actions, screens and run lifecycle
// ---------------------------------------------------------------------------

void App::setHubToast(const std::string& text, Color color) {
    hubToast_ = text;
    hubToastColor_ = color;
    hubToastTime_ = 2.6f;
}

void App::announceAchievements(const std::vector<int>& ids) {
    const auto& defs = achievementDefs();
    for (int id : ids) {
        if (id < 0 || id >= static_cast<int>(defs.size())) continue;
        const AchievementDef& def = defs[static_cast<size_t>(id)];
        achievementToastQueue_.push_back(fmt("ДОСТИЖЕНИЕ: %s (+%d)", def.name.c_str(), def.score));
    }
}

void App::showNextAchievementToast() {
    if (achievementToastQueue_.empty() || !screenShowsHubToast(screen_)) return;
    setHubToast(achievementToastQueue_.front(), pal::Green);
    achievementToastQueue_.pop_front();
}

void App::applyLanguage(Lang lang, bool save) {
    int index = static_cast<int>(lang);
    if (index < 0 || index >= LANG_COUNT) lang = Lang::Russian;
    setI18nLanguage(lang);
    language_ = lang;
    profile_.language = languageCode(lang);
    if (window_) {
        const std::string title = tr("ТРИТОН — Глубины Трития");
        SDL_SetWindowTitle(window_, title.c_str());
    }
    if (save && active_ && !options_.noSave && !savePath_.empty()) saveProfile(profile_, savePath_);
}

void App::openAbyssal(Screen from) {
    // The briefing is always open for reading; the dive button itself waits
    // out the winch cooldown.
    audio_.play(Sfx::UiClick);
    abyssalReturn_ = from;
    setScreen(Screen::Abyssal);
}

void App::repairStation() {
    if (screen_ != Screen::Hub) return;
    const int integrity = clampInt(profile_.stationIntegrity, 0, STATION_MAX_INTEGRITY);
    const int missing = STATION_MAX_INTEGRITY - integrity;
    if (missing <= 0) {
        audio_.play(Sfx::Error, 0.7f);
        setHubToast("Станция уже в штатном режиме: 100%.", pal::Cyan);
        return;
    }
    const int affordablePoints = profile_.bank / STATION_REPAIR_COST;
    if (affordablePoints <= 0) {
        audio_.play(Sfx::Error, 0.7f);
        setHubToast(fmt("Ремонт станции: нужно хотя бы %d трития на складе.", STATION_REPAIR_COST), pal::Amber);
        return;
    }
    const int points = std::min({STATION_REPAIR_STEP, missing, affordablePoints});
    const int cost = points * STATION_REPAIR_COST;
    profile_.bank -= cost;
    profile_.stationIntegrity = integrity + points;
    announceAchievements(updateAchievements(profile_));
    if (!options_.noSave) saveProfile(profile_, savePath_);
    audio_.play(Sfx::Confirm, 0.9f);
    setHubToast(fmt("Ремонт станции: +%d%% → %d%%, списано %d трития.", points, profile_.stationIntegrity, cost),
                pal::Green);
}

DiveScene App::diveScene() const {
    if (game.isAbyssal()) return DiveScene::Abyssal;
    if (game.isLava()) return DiveScene::LavaReefs;
    if (game.isDefense()) return DiveScene::CoreDefense;
    // The biome order of the campaign is the order of the dive palettes.
    constexpr int kBiomes = static_cast<int>(DiveScene::LavaReefs);
    return static_cast<DiveScene>(clampInt(game.level.biomeId, 0, kBiomes - 1));
}

// The danger the dive music should express: hunters already on the player, the
// lava at the heels, a wave breaking on the core, the oxygen running out. The
// depth and the dread of a place live in the compositions themselves; this is
// what is happening to the player right now. On the station the dying hull
// sets the mood.
float App::musicTension() const {
    if (screen_ == Screen::Play && game.inRun) {
        float t = 0.0f;
        int hunters = 0;
        bool bossInRange = false;
        for (const Enemy& e : game.enemies) {
            if (e.hp <= 0 || !e.aggroed || !game.isEnemyVisible(e)) continue;
            if (e.boss) bossInRange = true; else ++hunters;
        }
        if (hunters > 0) t = std::max(t, 0.3f + 0.1f * static_cast<float>(std::min(hunters, 5)));
        const int oxygen = game.oxygenPercent();
        if (oxygen < 50) t = std::max(t, 1.0f - 0.02f * static_cast<float>(oxygen));
        if (game.isLava()) t = std::max(t, std::clamp(1.0f - (game.player.x - game.lavaFront) / 25.0f, 0.0f, 0.85f));
        if (game.isDefense() && game.waveActive) t = std::max(t, 0.7f);
        if (bossInRange) t = std::max(t, 0.85f);
        if (game.isAbyssal()) {
            // A surfaced abyssal maw anywhere in view is mortal danger; its
            // buried tremors keep a low dread simmering.
            bool mawVisible = false, mawNear = false;
            for (const Enemy& e : game.enemies) {
                if (e.hp <= 0 || e.type != E_ABYSSMAW) continue;
                const int adx = std::abs(e.x - game.player.x), ady = std::abs(e.y - game.player.y);
                if (e.burrowed) {
                    if (std::max(adx, ady) <= 42) mawNear = true;
                } else {
                    mawVisible = true;
                }
            }
            if (mawVisible) t = std::max(t, 0.9f);
            else if (mawNear) t = std::max(t, 0.45f);
        }
        if (game.oxygenLow()) t = std::max(t, 0.95f);
        return std::clamp(t, 0.0f, 1.0f);
    }
    const bool aboard = screen_ == Screen::Menu || screen_ == Screen::Shuttle || screen_ == Screen::Hub;
    return aboard ? 1.0f - static_cast<float>(profile_.stationIntegrity) / 100.0f : 0.0f;
}

void App::updateAudioMode() {
    MusicMode mode = MusicMode::Menu;
    switch (screen_) {
        case Screen::Menu: mode = MusicMode::Menu; break;
        case Screen::Play: mode = MusicMode::Dive; break;
        case Screen::Archive: mode = archiveReturn_ == Screen::Hub ? MusicMode::Station : MusicMode::Menu; break;
        case Screen::Help: mode = helpReturn_ == Screen::Hub ? MusicMode::Station : MusicMode::Menu; break;
        default: mode = MusicMode::Station; break;
    }
    audio_.setDive(diveScene(), game.isAbyss());
    audio_.setTension(musicTension());
    audio_.setMode(mode);
}

void App::setScreen(Screen s) {
    screen_ = s;
    eventBoardDragging_ = false;
    artifactFusionOpen_ = false;
    if (s != Screen::Menu) langMenuOpen_ = false;
    overlay_ = Overlay::None;
    choiceHover_ = -1;
    hubToastTime_ = 0.0f;
    hubToast_.clear();
    if (s == Screen::Menu) menuIndex_ = 0;
    if (s == Screen::Shuttle)
        shuttleSelected_ = clampShuttleSelection(profile_, profile_.lastShuttle);
    if (s == Screen::Hub) hubShuttle_ = clampShuttleSelection(profile_, profile_.lastShuttle);
    if (s == Screen::Play) snapCameraNext_ = true;
    if (s == Screen::Help) {
        helpScroll_ = 0.0f;
        helpMaxScroll_ = 0.0f;
    }
    if (s != Screen::Play) turretPlacement_ = -1;
    buttons_.clear();
    updateAudioMode();
}

void App::openArchive(Screen from) {
    archiveReturn_ = from;
    archiveTab_ = 0;
    archiveSelected_ = 0;
    setScreen(Screen::Archive);
    const auto newly = updateAchievements(profile_);
    if (!newly.empty()) {
        announceAchievements(newly);
        if (!options_.noSave) saveProfile(profile_, savePath_);
    }
    updateAudioMode();
}

void App::closeOverlay() {
    if (overlay_ == Overlay::Lore) {
        if (!options_.noSave) saveProfile(profile_, savePath_);
        loreModalIndex_ = -1;
    }
    overlay_ = Overlay::None;
    buttons_.clear();
    updateAudioMode();
}

void App::applyRichProfile() {
    profile_ = Profile{};
    achievementToastQueue_.clear();
    profile_.language = languageCode(language_);
    profile_.bank = 165;
    profile_.stationIntegrity = 43;
    profile_.upgrades[SH_BATH] = {2, 2, 2, 1, 1, 1, 1};
    profile_.upgrades[SH_DRAGONFLY] = {1, 1, 1, 0, 0, 1, 0};
    profile_.upgrades[SH_NAUTILUS] = {0, 1, 1, 0, 1, 0, 0};
    profile_.upgrades[SH_SYMBIONT] = {1, 0, 1, 1, 0, 0, 0};
    profile_.upgrades[SH_GEYSER] = {0, 1, 0, 0, 0, 0, 0};
    for (int i = 0; i < 16; ++i) profile_.lore[static_cast<size_t>(i)] = i < 10;
    for (int i : {E_MEDUSA, E_CRAB, E_MINNOW, E_LURKFIN, E_PROWLER, E_RAY, E_BORER, E_CTENO, E_SHADE, E_SCORPION})
        profile_.bestiary[static_cast<size_t>(i)] = true;
    profile_.runs = 6;
    profile_.deaths = 3;
    profile_.wins = 1;
    profile_.extractions = 2;
    profile_.bestDepth = 8;
    profile_.totalExtracted = 388;
    profile_.endingsMask = 1;
    profile_.lastShuttle = 0;
    updateAchievements(profile_);
}

void App::resetProfileProgress() {
    profile_ = Profile{};
    achievementToastQueue_.clear();
    profile_.language = languageCode(language_);
    // The abyssal plain is part of the expedition's records: burn the
    // persistent map together with everything else.
    if (!options_.noSave && !abyssalPath_.empty()) SDL_RemovePath(abyssalPath_.c_str());
    abyssalWorld_.newWorld();
}

void App::wipeProgress() {
    resetProfileProgress();
    // A suspended or active dive is progress too: drop it and return to the
    // main menu, where the erased profile starts from a clean slate.
    discardSavedRunSnapshot();
    Game fresh;
    game = std::move(fresh);
    contractIndex_ = -1;
    abyssalPending_ = false;
    storyPendingDive_ = -1;
    storyPendingOption_ = 0;
    storyDiveEvent_ = -1;
    storyDiveOption_ = 0;
    storyStage_ = 0;
    storySel_ = 0;
    storyEvent_ = -1;
    storyRun_ = StoryRuntime{};
    storyToast_.clear();
    storyToastTime_ = 0.0f;
    diveAnimActive_ = false;
    diveBubbles_.clear();
    diveT_ = 0.0f;
    diveBloopPlayed_ = false;
    diveSpawnAcc_ = 0.0f;
    shuttleSelected_ = 0;
    hubShuttle_ = 0;
    turretPlacement_ = -1;
    pauseNotice_.clear();
    playBannerKey_ = 0;
    playBannerTime_ = 0.0f;
    playBannerText_.clear();
    summary_ = SummaryData{};
    archiveTab_ = 0;
    archiveSelected_ = 0;
    loreModalIndex_ = -1;
    langMenuOpen_ = false;
    // A forced event clock must not restore the old profile's cooldowns.
    debugEventOverrideActive_ = false;
    debugEventPrevTimeOverride_ = -1;
    debugEventPrevAbyssalLastDive_ = 0;
    eventTimeOverride_ = -1;
    setScreen(Screen::Menu);
    if (!options_.noSave && !savePath_.empty()) saveProfile(profile_, savePath_);
}

bool App::endingAvailable(int endingIdx) const {
    const auto& defs = endingDefs();
    if (endingIdx < 0 || endingIdx >= static_cast<int>(defs.size())) return false;
    const EndingDef& d = defs[static_cast<size_t>(endingIdx)];
    if (endingIdx == 0) return true;
    if (d.needTritium > 0 && game.carriedTritium < d.needTritium) return false;
    if (d.needLore > 0 && game.countLoreTotal() < d.needLore) return false;
    return true;
}

bool App::validateRunStart() {
    if (!shuttleUnlocked(profile_, shuttleSelected_)) {
        const int count = static_cast<int>(shuttleDefs().size());
        const int safe = clampInt(shuttleSelected_, 0, count - 1);
        audio_.play(Sfx::Error, 0.7f);
        setHubToast(fmt("%s закрыт: %s.", shuttleDefs()[static_cast<size_t>(safe)].name.c_str(),
                        shuttleDefs()[static_cast<size_t>(safe)].unlockDesc.c_str()),
                    pal::Amber);
        return false;
    }
    if (storyPendingDive_ >= 0) {
        std::string reason;
        if (!storyEventReady(profile_.story, profile_, storyPendingDive_, eventNow(), &reason)) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(reason, pal::Amber);
            return false;
        }
        return true;
    }
    if (abyssalPending_) {
        // Re-check the cooldown at the moment of the dive: the hour may have
        // passed only partially since the briefing was opened.
        const int left = abyssalCooldownLeft(profile_, eventNow());
        if (left > 0) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("Лебёдка ещё не готова: до следующего погружения %d мин. %02d сек.", left / 60,
                            left % 60),
                        pal::Amber);
            return false;
        }
        return true;
    }
    if (contractIndex_ >= 0) {
        const auto& defs = contractDefs();
        if (contractIndex_ >= static_cast<int>(defs.size()) || !contractUnlocked(profile_, contractIndex_) ||
            !contractsAvailable(eventNow())) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast("Контракт недоступен.", pal::Amber);
            return false;
        }
        const ContractDef& def = defs[static_cast<size_t>(contractIndex_)];
        if (profile_.bank < def.fee) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("Недостаточно трития для фрахта: нужно %d, на складе %d.", def.fee, profile_.bank),
                        pal::Amber);
            return false;
        }
    }
    return true;
}

void App::beginDive() {
    if (!validateRunStart()) return;
    // Anchor of the shuttle sprite inside its selection card (mirrors drawShuttle).
    const int count = static_cast<int>(shuttleDefs().size());
    const int idx = clampInt(shuttleSelected_, 0, count - 1);
    const SpriteId ship = shuttleDefs()[static_cast<size_t>(idx)].shipSprite;
    diveFromCx_ = 48.0f + idx * (224.0f + 16.0f) + 224.0f * 0.5f;
    diveFromCy_ = 134.0f + 164.0f - gfx_.spriteH(ship) * 1.0f;
    diveAnimActive_ = true;
    diveT_ = 0.0f;
    diveBloopPlayed_ = false;
    diveSpawnAcc_ = 0.0f;
    diveBubbles_.clear();
    diveRng_ = RNG{nowSeed()};  // every dive sheds bubbles in its own pattern
    audio_.play(Sfx::Confirm, 0.9f);
}

App::DivePose App::diveShuttlePose(float t) const {
    const int count = static_cast<int>(shuttleDefs().size());
    const SpriteId ship = shuttleDefs()[static_cast<size_t>(clampInt(shuttleSelected_, 0, count - 1))].shipSprite;
    const float targetScale = 8.0f;
    const float cxT = SCREEN_W * 0.5f, cyT = 372.0f;
    const float mp = clampF((t - DIVE_MOVE_T0) / (DIVE_MOVE_T1 - DIVE_MOVE_T0), 0.0f, 1.0f);
    const float e = mp * mp * (3.0f - 2.0f * mp);  // smoothstep into the centre
    const float sp = clampF((t - DIVE_SINK_T0) / (DIVE_SINK_T1 - DIVE_SINK_T0), 0.0f, 1.0f);
    const float q = sp * sp;  // descent accelerates with depth
    const float sink = SCREEN_H - cyT + gfx_.spriteH(ship) * targetScale * 0.5f + 60.0f;
    DivePose p;
    p.cx = diveFromCx_ + (cxT - diveFromCx_) * e + std::sin((t - DIVE_SINK_T0) * 2.4f) * 9.0f * sp;
    p.cy = diveFromCy_ + (cyT - diveFromCy_) * e + q * sink;
    p.scale = 2.0f + (targetScale - 2.0f) * e;
    return p;
}

void App::updateDiveAnim(float dt) {
    diveT_ += dt;
    if (!diveBloopPlayed_ && diveT_ >= DIVE_SINK_T0) {
        diveBloopPlayed_ = true;
        audio_.play(Sfx::Bubbling, 0.9f);
    }
    // Exhaust bubbles stream from the hull while the shuttle sinks.
    if (diveT_ >= DIVE_SINK_T0 - 0.35f && diveT_ < DIVE_SINK_T1) {
        diveSpawnAcc_ += dt * 34.0f;
        const DivePose pose = diveShuttlePose(diveT_);
        const int count = static_cast<int>(shuttleDefs().size());
        const SpriteId ship = shuttleDefs()[static_cast<size_t>(clampInt(shuttleSelected_, 0, count - 1))].shipSprite;
        const float halfW = gfx_.spriteW(ship) * pose.scale * 0.5f;
        const float halfH = gfx_.spriteH(ship) * pose.scale * 0.5f;
        while (diveSpawnAcc_ >= 1.0f) {
            diveSpawnAcc_ -= 1.0f;
            if (diveBubbles_.size() >= 160) break;
            DiveBubble b;
            b.x = pose.cx + (diveRng_.unit() * 2.0f - 1.0f) * halfW * 0.62f;
            b.y = pose.cy - halfH * 0.1f + diveRng_.unit() * halfH * 0.55f;
            b.vx = (diveRng_.unit() - 0.5f) * 26.0f;
            b.vy = -(30.0f + diveRng_.unit() * 38.0f);
            b.r = 1.4f + diveRng_.unit() * 3.0f;
            b.maxLife = b.life = 1.1f + diveRng_.unit() * 0.9f;
            b.phase = diveRng_.unit() * 6.2831f;
            diveBubbles_.push_back(b);
        }
    } else {
        diveSpawnAcc_ = 0.0f;
    }
    for (DiveBubble& b : diveBubbles_) {
        b.life -= dt;
        b.y += b.vy * dt;
        b.x += (b.vx + std::sin(time_ * 3.2f + b.phase) * 16.0f) * dt;
    }
    diveBubbles_.erase(std::remove_if(diveBubbles_.begin(), diveBubbles_.end(),
                                      [](const DiveBubble& b) { return b.life <= 0.0f || b.y < -30.0f; }),
                       diveBubbles_.end());
    if (diveT_ >= DIVE_ANIM_T) {
        diveAnimActive_ = false;
        diveBubbles_.clear();
        startNewRun();
    }
}

bool App::startNewRun() {
    if (!validateRunStart()) return false;
    GameMode missionMode = GameMode::Campaign;
    int fee = 0;
    int storyId = -1;
    int storyOpt = 0;
    if (storyPendingDive_ >= 0) {
        missionMode = GameMode::Story;
        storyId = storyPendingDive_;
        storyOpt = storyPendingOption_;
        storyDiveEvent_ = storyId;
        storyDiveOption_ = storyOpt;
        // Orbital exits and sleeve travel are paid on launch. Optional Great
        // Ebb preparations (tide hold / lunar cutter) are spent here as well.
        const int iceCost = storyEventIceCostFor(profile_.story, storyId);
        if (iceCost > 0) profile_.story.ice = std::max(0, profile_.story.ice - iceCost);
        const int travel = storyTravelFee(storyId);
        if (travel > 0) profile_.bank = std::max(0, profile_.bank - travel);
        if (storyId == 5) {
            if (storyOpt & 1) profile_.story.tide = std::max(0, profile_.story.tide - 1);
            if (storyOpt & 2) {
                int& cutter = profile_.story.modules[static_cast<size_t>(StoryModuleId::Cutter)];
                if (cutter > 0) --cutter;
            }
        }
    } else if (abyssalPending_) {
        missionMode = GameMode::Abyssal;
    } else if (contractIndex_ >= 0) {
        const ContractDef& def = contractDefs()[static_cast<size_t>(contractIndex_)];
        missionMode = def.mode;
        fee = def.fee;
    }
    uint64_t seed = options_.hasSeed ? options_.seed : nowSeed();
    if (fee > 0) profile_.bank -= fee;
    game.world = missionMode == GameMode::Abyssal ? &abyssalWorld_ : nullptr;
    game.newRun(profile_, shuttleSelected_, seed, missionMode, storyId, storyOpt);
    if (missionMode == GameMode::Story) storyApplyDiveStart();
    if (fee > 0) game.addLog(fmt("Фрахт транспортной компании: −%d трития.", fee), pal::Amber);
    {
        // Station condition changes the starting resources of every dive.
        const int integrity = clampInt(profile_.stationIntegrity, 0, STATION_MAX_INTEGRITY);
        const StationTier tier = stationTier(integrity);
        const int oxygenDelta = stationOxygenDelta(integrity);
        if (oxygenDelta != 0) {
            game.player.maxOxygen = std::max(40, game.player.maxOxygen + oxygenDelta);
            game.player.oxygen = game.player.maxOxygen;
        }
        const int energyDelta = stationEnergyDelta(integrity);
        if (energyDelta != 0) game.player.energy = std::max(0, game.player.energy + energyDelta);
        if (tier == StationTier::Stable) {
            game.addLog(fmt("«Каллисто-II» в штатном режиме: +%d к запасу кислорода.", STATION_STABLE_OXYGEN),
                        pal::Green);
        } else if (tier == StationTier::Emergency) {
            game.addLog(fmt("Станция в аварийном режиме: запас кислорода −%d, стартовая энергия −%d.",
                            STATION_EMERGENCY_OXYGEN, STATION_EMERGENCY_ENERGY),
                        pal::Amber);
        } else if (tier == StationTier::Critical) {
            game.addLog(fmt("Станция в критическом режиме: запас кислорода −%d, стартовая энергия −%d.",
                            STATION_CRITICAL_OXYGEN, STATION_CRITICAL_ENERGY),
                        pal::Red);
        }
    }
    contractIndex_ = -1;
    abyssalPending_ = false;
    storyPendingDive_ = -1;
    storyPendingOption_ = 0;
    shuttleReturn_ = Screen::Hub;
    turretPlacement_ = -1;
    overlay_ = Overlay::None;
    // Report the shuttle's dock stock so the reserve on keys 1–4 is visible
    // from the first turn of the dive.
    {
        std::string stockText;
        const auto& stock = profile_.items[static_cast<size_t>(game.shuttleIdx)];
        for (int i = 0; i < ITEM_COUNT; ++i) {
            if (stock[static_cast<size_t>(i)] <= 0) continue;
            if (!stockText.empty()) stockText += ", ";
            stockText += fmt("%s ×%d", itemDefs()[static_cast<size_t>(i)].name.c_str(), stock[static_cast<size_t>(i)]);
        }
        if (!stockText.empty()) game.addLog(fmt("Резерв дока «Каллисто-II»: %s.", stockText.c_str()), pal::Cyan);
    }
    playBannerKey_ = 0;
    playBannerTime_ = 0.0f;
    playBannerText_.clear();
    pauseNotice_.clear();
    runSavedOnExit_ = false;
    screen_ = Screen::Play;
    snapCameraNext_ = true;
    snapCamera();
    buttons_.clear();
    updateAudioMode();
    audio_.play(Sfx::Descend, 0.9f);
    if (!options_.noSave) saveProfile(profile_, savePath_);
    if (!options_.noSave && !runPath_.empty()) persistRunSnapshot(true);
    return true;
}

void App::chooseEnding(int endingIdx) {
    if (!endingAvailable(endingIdx)) {
        audio_.play(Sfx::Error, 0.8f);
        return;
    }
    finishRun(static_cast<SummaryKind>(static_cast<int>(SummaryKind::EndingDestroy) + endingIdx), endingIdx);
}

void App::finishRun(SummaryKind kind, int endingIdx) {
    std::array<bool, SHUTTLE_COUNT> wasUnlocked{};
    for (int s = 0; s < SHUTTLE_COUNT; ++s) wasUnlocked[static_cast<size_t>(s)] = shuttleUnlocked(profile_, s);
    int carried = game.carriedTritium;
    int percent = 0;
    int ending = -1;
    SummaryData sd;
    sd.kind = kind;
    sd.carried = carried;
    sd.sector = std::max(1, game.sector);
    sd.turns = game.turnsTaken;
    sd.kills = game.kills;
    sd.loreFound = loreUnlockedCount(profile_);
    sd.mode = game.mode;
    sd.waves = game.wavesCleared;
    switch (game.mode) {
        case GameMode::Abyss:
            profile_.abyssBest = std::max(profile_.abyssBest, sd.sector);
            sd.record = profile_.abyssBest;
            break;
        case GameMode::LavaReefs:
            profile_.lavaBest = std::max(profile_.lavaBest, game.turnsTaken);
            sd.record = profile_.lavaBest;
            break;
        case GameMode::CoreDefense:
            profile_.coreBest = std::max(profile_.coreBest, game.wavesCleared);
            sd.record = profile_.coreBest;
            break;
        case GameMode::Abyssal:
            profile_.abyssalBest = std::max(profile_.abyssalBest, carried);
            sd.record = profile_.abyssalBest;
            break;
        default:
            break;
    }
    Sfx finishSfx = Sfx::Confirm;

    if (kind == SummaryKind::Death) {
        percent = game.deathSalvagePercent();
        sd.color = pal::Red;
        if (game.isAbyssal()) {
            sd.title = "РАВНИНА ЗАБРАЛА ЧЕЛНОК";
            sd.subtitle = "ЗАПЛЫВ ПРЕРВАН";
            sd.body = fmt("Корпус разрушен на мёртвой равнине после %d ходов. Ил сомкнулся над обломками, и даже "
                          "эхо больше не отвечает. Аварийный контейнер передал наверх %d%% груза — остальное "
                          "утонет здесь навсегда: ресурсы Абиссали не восстанавливаются. Лучший трофей за заплыв: "
                          "%d трития.",
                          sd.turns, percent, profile_.abyssalBest);
            sd.note = fmt("Аварийный контейнер: сохранено %d%%. Потеряно: %d. Лучший трофей: %d трития.", percent,
                          carried - (carried * percent / 100), profile_.abyssalBest);
        } else if (game.mode == GameMode::Abyss) {
            sd.title = "БЕЗДНА ПОГЛОТИЛА ПИЛОТА";
            sd.subtitle = "ПОГРУЖЕНИЕ ПРЕРВАНО";
            sd.body = fmt("Корпус разрушен на секторе %02d Бездны. Давление смыкает обломки, и сигнал маяка тонет "
                          "в гуле Вечного Крика. Аварийный контейнер успел передать наверх %d%% груза — остальное "
                          "останется на дне. Рекорд Бездны: сектор %02d.",
                          sd.sector, percent, profile_.abyssBest);
            sd.note = fmt("Аварийный контейнер: сохранено %d%%. Потеряно: %d. Рекорд Бездны: сектор %02d.", percent,
                          carried - (carried * percent / 100), profile_.abyssBest);
        } else if (game.mode == GameMode::LavaReefs) {
            sd.title = "РИФЫ СОМКНУЛИСЬ";
            sd.subtitle = "КОНТРАКТ ПРОВАЛЕН";
            sd.color = pal::Orange;
            sd.body = fmt("Корпус разрушен на Лавовых рифах. Вы продержались %d ходов, но расплав и фауна не "
                          "оставили шансов. Аварийный контейнер успел передать наверх %d%% груза — остальное "
                          "осталось в огне. Рекорд Рифов: %d ходов.",
                          sd.turns, percent, profile_.lavaBest);
            sd.note = fmt("Аварийный контейнер: сохранено %d%%. Потеряно: %d. Рекорд Рифов: %d ходов.", percent,
                          carried - (carried * percent / 100), profile_.lavaBest);
        } else if (game.mode == GameMode::CoreDefense) {
            if (game.coreHp <= 0) {
                sd.title = "ЯДРО РАЗРУШЕНО";
                sd.subtitle = "КОНТРАКТ ПРОВАЛЕН";
                sd.body = fmt("Периметр прорван, и Ядро Тритона погасло на волне %d. Вы успели отбить %d волн. "
                              "Аварийный контейнер передал наверх %d%% груза — остальное потеряно вместе с "
                              "периметром. Рекорд: %d волн.",
                              std::max(1, game.wave), game.wavesCleared, percent, profile_.coreBest);
                sd.note = fmt("Волн отбито: %d. Рекорд: %d. Аварийный контейнер: сохранено %d%%. Потеряно: %d.",
                              game.wavesCleared, profile_.coreBest, percent,
                              carried - (carried * percent / 100));
            } else {
                sd.title = "ПИЛОТ ПОГИБ";
                sd.subtitle = "ОБОРОНА ПАЛА";
                sd.body = fmt("Корпус разрушен в периметре Ядра. Без пилота оборона рассыпалась; к этому моменту "
                              "отбито волн: %d. Аварийный контейнер передал наверх %d%% груза — остальное осталось "
                              "на дне. Рекорд: %d волн.",
                              game.wavesCleared, percent, profile_.coreBest);
                sd.note = fmt("Волн отбито: %d. Рекорд: %d. Аварийный контейнер: сохранено %d%%. Потеряно: %d.",
                              game.wavesCleared, profile_.coreBest, percent,
                              carried - (carried * percent / 100));
            }
        } else if (game.mode == GameMode::Story) {
            const StoryEventDef& st =
                storyEventDefs()[static_cast<size_t>(clampInt(game.storyEvent, 0, STORY_EVENT_COUNT - 1))];
            sd.title = "ЭКСПЕДИЦИЯ ОБОРВАНА";
            sd.subtitle = "ПИЛОТ ПОГИБ";
            sd.body = fmt("Корпус разрушен во время экспедиции «%s». Течение уносит обломки в темноту, и сигнал "
                          "маяка гаснет. Аварийный контейнер успел передать наверх %d%% груза — остальное останется "
                          "на дне вместе с вами.",
                          st.name.c_str(), percent);
            sd.note = fmt("Аварийный контейнер: сохранено %d%% трития. Потеряно: %d. Экспедицию можно повторить "
                          "после перезарядки.",
                          percent, carried - (carried * percent / 100));
        } else {
            sd.title = "СИГНАЛ ПОТЕРЯН";
            sd.subtitle = "ПОГРУЖЕНИЕ ПРЕРВАНО";
            sd.body = fmt("Корпус разрушен в секторе %02d. Течение уносит обломки в темноту, и сигнал маяка гаснет. "
                          "«Каллисто-II» ещё не знает, что осталась без пилота. Аварийный контейнер успел передать "
                          "наверх %d%% груза — остальное останется на дне вместе с вами.",
                          sd.sector, percent);
            sd.note = fmt("Аварийный контейнер: сохранено %d%% трития. Потеряно: %d.", percent,
                          carried - (carried * percent / 100));
        }
        profile_.deaths++;
        finishSfx = Sfx::Death;
    } else if (kind == SummaryKind::Ascent) {
        percent = 70;
        sd.color = pal::Amber;
        if (game.isAbyssal()) {
            sd.title = "ВОЗВРАЩЕНИЕ С РАВНИНЫ";
            sd.subtitle = "ЗАПЛЫВ ЗАВЕРШЁН";
            sd.body = fmt("Лебёдка вытягивает челнок из мёртвой равнины. За %d ходов вы исследовали её безмолвные "
                          "просторы; наверх уходит %d%% груза — остальное потеряно при разгоне. Равнина запомнила "
                          "ваши ходы: всё открытое сохранится, а ресурсы — нет. Лучший трофей за заплыв: %d трития.",
                          sd.turns, percent, profile_.abyssalBest);
            sd.note = fmt("Экстренное всплытие: вынесено %d%%. Потеряно при разгоне: %d. Лучший трофей: %d трития.",
                          percent, carried - (carried * percent / 100), profile_.abyssalBest);
        } else if (game.mode == GameMode::Abyss) {
            sd.title = "ВОЗВРАЩЕНИЕ ИЗ БЕЗДНЫ";
            sd.subtitle = "ПОГРУЖЕНИЕ ЗАВЕРШЕНО";
            sd.body = fmt("Вы отдаёте команду на аварийный подъём. Челнок вырывается из сектора %02d Бездны; "
                          "обшивка стонет, но вода отпускает. Наверх уходит %d%% груза — остальное потеряно при "
                          "разгоне. Рекорд Бездны: сектор %02d.",
                          sd.sector, percent, profile_.abyssBest);
            sd.note = fmt("Экстренное всплытие: вынесено %d%%. Потеряно при разгоне: %d. Рекорд Бездны: сектор %02d.",
                          percent, carried - (carried * percent / 100), profile_.abyssBest);
        } else if (game.mode == GameMode::LavaReefs) {
            sd.title = "ВОЗВРАЩЕНИЕ С РИФОВ";
            sd.subtitle = "КОНТРАКТ ЗАВЕРШЁН";
            sd.color = pal::Orange;
            sd.body = fmt("Челнок отрывается от рифов, оставляя лаву позади. Вы продержались %d ходов; наверх "
                          "уходит %d%% груза — остальное потеряно при разгоне. Рекорд Рифов: %d ходов.",
                          sd.turns, percent, profile_.lavaBest);
            sd.note = fmt("Экстренное всплытие: вынесено %d%%. Потеряно при разгоне: %d. Рекорд Рифов: %d ходов.",
                          percent, carried - (carried * percent / 100), profile_.lavaBest);
        } else if (game.mode == GameMode::CoreDefense) {
            sd.title = "ОБОРОНА ПРЕРВАНА";
            sd.subtitle = "ЭКСТРЕННОЕ ВСПЛЫТИЕ";
            sd.body = fmt("Вы покидаете периметр Ядра, оставив оборону без пилота. Отбито волн: %d; наверх "
                          "уходит %d%% груза — остальное потеряно при разгоне. Рекорд: %d волн.",
                          game.wavesCleared, percent, profile_.coreBest);
            sd.note = fmt("Экстренное всплытие: вынесено %d%%. Потеряно при разгоне: %d. Рекорд: %d волн.",
                          percent, carried - (carried * percent / 100), profile_.coreBest);
        } else if (game.mode == GameMode::Story) {
            const StoryEventDef& st =
                storyEventDefs()[static_cast<size_t>(clampInt(game.storyEvent, 0, STORY_EVENT_COUNT - 1))];
            if (game.storyCompleted) {
                percent = 100;
                sd.color = pal::Green;
                sd.title = "ЭКСПЕДИЦИЯ ЗАВЕРШЕНА";
                sd.subtitle = "ВОЗВРАЩЕНИЕ НА «КАЛЛИСТО-II»";
                sd.body = fmt("Событие «%s» пройдено. Челнок возвращается в док; наверх уходит весь груз — %d%%. "
                              "Результат записан в журнал «Экспедиции».",
                              st.name.c_str(), percent);
                sd.note = fmt("Экспедиция засчитана. Вынесено %d%% трития. Награды — в журнале «Экспедиции».",
                              percent);
            } else {
                sd.title = "АВАРИЙНОЕ ВСПЛЫТИЕ";
                sd.subtitle = "ЭКСПЕДИЦИЯ ПРЕРВАНА";
                sd.body = fmt("Вы покидаете «%s» до выполнения задачи. Событие не засчитано; наверх уходит %d%% "
                              "груза — остальное потеряно при разгоне.",
                              st.name.c_str(), percent);
                sd.note = fmt("Экстренное всплытие: вынесено %d%%. Потеряно: %d. Экспедицию можно повторить.",
                              percent, carried - (carried * percent / 100));
            }
        } else {
            sd.title = "ЭКСТРЕННОЕ ВСПЛЫТИЕ";
            sd.subtitle = "ПОГРУЖЕНИЕ ЗАВЕРШЕНО";
            sd.body = fmt("Вы отдаёте команду на аварийный подъём. Челнок срывается с якоря, оставляя сектор %02d "
                          "позади; обшивка стонет, но вода отпускает. Наверх уходит %d%% груза — остальное потеряно "
                          "при разгоне. В доке вас встретят молчанием: трития снова меньше, чем нужно.",
                          sd.sector, percent);
            sd.note = fmt("Экстренное всплытие: вынесено %d%%. Потеряно при разгоне: %d.", percent,
                          carried - (carried * percent / 100));
        }
        profile_.extractions++;
        finishSfx = Sfx::Descend;
    } else {
        ending = static_cast<int>(kind) - static_cast<int>(SummaryKind::EndingDestroy);
        ending = clampInt(ending, 0, 2);
        const EndingDef& d = endingDefs()[static_cast<size_t>(ending)];
        percent = d.bankPercent;
        sd.ending = ending;
        sd.title = d.title;
        sd.subtitle = d.option;
        sd.body = d.epilogue;
        sd.color = d.color;
        int endingsBefore = 0;
        for (int i = 0; i < 3; ++i)
            if (profile_.endingsMask & (1 << i)) ++endingsBefore;
        profile_.wins++;
        profile_.endingsMask |= (1 << ending);
        int endingsOpen = 0;
        for (int i = 0; i < 3; ++i)
            if (profile_.endingsMask & (1 << i)) ++endingsOpen;
        sd.note = fmt("Хроник открыто: %d / 16 · Концовок открыто: %d / 3", loreUnlockedCount(profile_), endingsOpen);
        if (endingsBefore == 0 && endingsOpen > 0)
            sd.note += tr(" Транспортная компания открыла контракты.");
        if (endingsBefore < 3 && endingsOpen == 3) sd.note += tr(" Открыт контракт «БЕЗДНА».");
        finishSfx = Sfx::Confirm;
    }
    int banked = carried * percent / 100;
    sd.banked = banked;
    sd.bankPercent = percent;
    profile_.bank += banked;
    profile_.totalExtracted += banked;

    // Station wear is charged after the salvage/bank is settled, so a lucky
    // last dive can still pay for an emergency patch. The abyssal plain counts
    // as a deep dive (equivalent of sector 5).
    const int wearSector = game.isAbyssal() ? 5 : sd.sector;
    const int wear = stationWear(wearSector, kind == SummaryKind::Death);
    const int stationBefore = clampInt(profile_.stationIntegrity, 0, STATION_MAX_INTEGRITY);
    int stationAfter = std::max(0, stationBefore - wear);
    bool stationPatched = false;
    if (stationAfter <= 0 && profile_.bank >= STATION_REPAIR_COST) {
        profile_.bank -= STATION_REPAIR_COST;
        stationAfter = 1;
        stationPatched = true;
    }
    profile_.stationIntegrity = stationAfter;
    sd.stationBefore = stationBefore;
    sd.stationAfter = stationAfter;
    sd.stationWear = wear;
    sd.stationPatched = stationPatched;

    if (stationAfter <= 0) {
        // Full game over: the station is lost, and every bit of progress goes
        // with it, including the archive, endings, contracts and records.
        sd.kind = SummaryKind::StationLost;
        sd.ending = -1;
        sd.color = pal::Red;
        sd.title = "СТАНЦИЯ ПОТЕРЯНА";
        sd.subtitle = "ПОЛНЫЙ GAME OVER // ПРОГРЕСС СТЁРТ";
        sd.body =
            "Целостность «Каллисто-II» упала до нуля. Аварийные системы не выдержали: отсеки гаснут один за "
            "другим, док затапливает, а последний сигнал станции тонет в шуме. Вместе с «Каллисто-II» потеряно "
            "всё — тритий, улучшения челноков, хроники, бестиарий, концовки, контракты и рекорды. Новая "
            "экспедиция начнётся с пустого журнала и станции, которая снова на последнем издыхании.";
        sd.note = fmt("Износ за последний спуск: %d. Целостность станции: 0%%. Аварийная заклейка за %d трития "
                      "недоступна. Весь прогресс стёрт безвозвратно.",
                      wear, STATION_REPAIR_COST);
        finishSfx = Sfx::Death;
        resetProfileProgress();
    } else {
        for (int s = 0; s < SHUTTLE_COUNT; ++s) {
            if (!wasUnlocked[static_cast<size_t>(s)] && shuttleUnlocked(profile_, s)) {
                sd.note += fmt(" Открыт новый челнок: %s.", shuttleDefs()[static_cast<size_t>(s)].name.c_str());
            }
        }
        if (stationPatched) {
            sd.note += fmt(" Станция: износ %d, аварийная заклейка за %d трития (%d%% → 1%%).", wear,
                           STATION_REPAIR_COST, stationBefore);
        } else {
            sd.note += fmt(" Станция: износ %d, целостность %d%% → %d%%.", wear, stationBefore, stationAfter);
        }
        const StationTier beforeTier = stationTier(stationBefore);
        const StationTier afterTier = stationTier(stationAfter);
        if (afterTier != beforeTier) {
            sd.note += fmt(" Новый режим станции: %s.", stationTierName(afterTier));
        }
        if (game.mode == GameMode::Story && (kind == SummaryKind::Death || kind == SummaryKind::Ascent)) {
            const std::string storyNote = storyApplyDiveResult(kind);
            if (!storyNote.empty()) sd.note += " " + storyNote;
        }
        if (game.isAbyssal() && kind != SummaryKind::Death) {
            profile_.story.ceramics += 2;
            sd.note += tr(" Керамика из Абиссали: +2.");
        }
    }
    int foundArtifacts = 0;
    for (bool found : game.artifactsFound) foundArtifacts += found ? 1 : 0;
    if (stationAfter > 0) {
        const bool successfulRun = kind != SummaryKind::Death && kind != SummaryKind::StationLost;
        if (successfulRun) {
            // Only a successful extraction carries the run's artifacts home.
            commitPendingArtifacts(profile_, game.artifactsFound);
            if (foundArtifacts > 0) sd.note += fmt(" Артефакты в коллекцию: %d.", foundArtifacts);
            if (game.isAbyssal()) profile_.abyssalSurvived = true;
        } else if (foundArtifacts > 0) {
            sd.note += fmt(" Найденные артефакты потеряны: %d.", foundArtifacts);
        }
        if (game.mode == GameMode::Campaign && kind != SummaryKind::Death && kind != SummaryKind::Ascent) {
            profile_.bestClearedSector = std::max(profile_.bestClearedSector, sd.sector);
        }
        announceAchievements(updateAchievements(profile_));
    }
    summary_ = sd;
    game.inRun = false;
    overlay_ = Overlay::None;
    screen_ = Screen::Summary;
    buttons_.clear();
    discardSavedRunSnapshot();
    updateAudioMode();
    if (game.isAbyssal()) {
        // Any ending starts the one-hour winch cooldown and persists the map.
        profile_.abyssalLastDive = eventNow();
        if (game.world) game.world->flushWindow(game.level);
        if (!options_.noSave && !abyssalPath_.empty()) abyssalWorld_.save(abyssalPath_);
    }
    if (!options_.noSave) saveProfile(profile_, savePath_);
    audio_.play(finishSfx, 1.0f);
}

void App::dispatchAction(int action) {
    // The fusion result modal is modal in the literal sense: only its own
    // confirmation action is accepted while it is open.
    if (artifactFusionOpen_) {
        if (action == ACT_ARTIFACTS_FUSE_CLOSE) {
            artifactFusionOpen_ = false;
            audio_.play(Sfx::UiClick, 0.7f);
        }
        return;
    }
    if (action >= ACT_STORY_OPEN && action < 700) {
        if (storyDispatch(action)) return;
    }
    if (playControlLocked()) {
        const bool playerAction = action == ACT_PLAY_ABILITY || action == ACT_PLAY_ULTIMATE ||
                                  (action >= ACT_PLAY_HARPOON && action <= ACT_PLAY_ITEM + 3) ||
                                  (action >= ACT_PLAY_TURRET && action <= ACT_PLAY_TURRET + 1);
        if (playerAction) return;
    }
    if (action >= ACT_LANG_PICK && action < ACT_LANG_PICK + LANG_COUNT) {
        if (screen_ == Screen::Menu) {
            const Lang lang = static_cast<Lang>(action - ACT_LANG_PICK);
            applyLanguage(lang);
            langMenuOpen_ = false;
            audio_.play(Sfx::UiClick, 0.7f);
        }
        return;
    }
    if (action >= ACT_SHUTTLE_PICK && action < ACT_SHUTTLE_PICK + SHUTTLE_COUNT) {
        if (screen_ == Screen::Shuttle) {
            const int picked = action - ACT_SHUTTLE_PICK;
            if (!shuttleUnlocked(profile_, picked)) {
                const ShuttleDef& def = shuttleDefs()[static_cast<size_t>(picked)];
                audio_.play(Sfx::Error, 0.7f);
                setHubToast(fmt("%s закрыт: %s (%s).", def.name.c_str(), def.unlockDesc.c_str(),
                                shuttleUnlockProgressText(profile_, picked).c_str()),
                            pal::Amber);
            } else {
                shuttleSelected_ = picked;
                audio_.play(Sfx::UiMove);
            }
        }
        return;
    }
    if (action >= ACT_HUB_SHUTTLE && action < ACT_HUB_SHUTTLE + SHUTTLE_COUNT) {
        if (screen_ == Screen::Hub) {
            hubShuttle_ = action - ACT_HUB_SHUTTLE;
            audio_.play(Sfx::UiMove);
        }
        return;
    }
    if (action >= ACT_ARMORY_SHUTTLE && action < ACT_ARMORY_SHUTTLE + SHUTTLE_COUNT) {
        if (screen_ == Screen::Armory) {
            hubShuttle_ = action - ACT_ARMORY_SHUTTLE;
            audio_.play(Sfx::UiMove);
        }
        return;
    }
    if (action >= ACT_ARMORY_BUY && action < ACT_ARMORY_BUY + ITEM_COUNT) {
        if (screen_ != Screen::Armory) return;
        const int sh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
        const ShuttleDef& selectedDef = shuttleDefs()[static_cast<size_t>(sh)];
        if (!shuttleUnlocked(profile_, sh)) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("%s закрыт: %s (%s).", selectedDef.name.c_str(), selectedDef.unlockDesc.c_str(),
                            shuttleUnlockProgressText(profile_, sh).c_str()),
                        pal::Amber);
            return;
        }
        const int id = action - ACT_ARMORY_BUY;
        const ItemDef& def = itemDefs()[static_cast<size_t>(id)];
        if (profile_.bank < def.cost) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("Недостаточно трития: нужно %d, на складе %d.", def.cost, profile_.bank), pal::Amber);
            return;
        }
        // Unlimited purchases: every unit lands in the shuttle's own stock and
        // stays there until it is spent during a dive.
        profile_.bank -= def.cost;
        profile_.items[static_cast<size_t>(sh)][static_cast<size_t>(id)]++;
        if (!options_.noSave) saveProfile(profile_, savePath_);
        audio_.play(Sfx::Confirm, 0.9f);
        setHubToast(fmt("%s · %s: на складе %d.", selectedDef.name.c_str(), def.name.c_str(),
                        profile_.items[static_cast<size_t>(sh)][static_cast<size_t>(id)]));
        return;
    }
    if (action >= ACT_ARTIFACTS_SHUTTLE && action < ACT_ARTIFACTS_SHUTTLE + SHUTTLE_COUNT) {
        if (screen_ == Screen::Artifacts) {
            hubShuttle_ = action - ACT_ARTIFACTS_SHUTTLE;
            audio_.play(Sfx::UiMove);
        }
        return;
    }
    if (action >= ACT_ARTIFACTS_EQUIP && action < ACT_ARTIFACTS_EQUIP + ARTIFACT_COUNT) {
        if (screen_ != Screen::Artifacts) return;
        const int sh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
        const ShuttleDef& selectedDef = shuttleDefs()[static_cast<size_t>(sh)];
        if (!shuttleUnlocked(profile_, sh)) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("%s закрыт: %s (%s).", selectedDef.name.c_str(), selectedDef.unlockDesc.c_str(),
                            shuttleUnlockProgressText(profile_, sh).c_str()),
                        pal::Amber);
            return;
        }
        const int id = action - ACT_ARTIFACTS_EQUIP;
        if (id < 0 || id >= ARTIFACT_COUNT || !profile_.artifacts[static_cast<size_t>(id)]) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(tr("Этот артефакт ещё не найден."), pal::Amber);
            return;
        }
        auto& slots = profile_.artifactSlots[static_cast<size_t>(sh)];
        const int stored = id + 1;
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
            if (slots[static_cast<size_t>(slot)] == stored) {
                slots[static_cast<size_t>(slot)] = 0;
                sanitizeArtifactLoadout(profile_);
                announceAchievements(updateAchievements(profile_));
                if (!options_.noSave) saveProfile(profile_, savePath_);
                audio_.play(Sfx::UiClick, 0.7f);
                setHubToast(fmt("%s снят с «%s».", artifactDefs()[static_cast<size_t>(id)].name.c_str(),
                                selectedDef.name.c_str()),
                            pal::Cyan);
                return;
            }
        }
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
            if (slots[static_cast<size_t>(slot)] == 0) {
                slots[static_cast<size_t>(slot)] = stored;
                announceAchievements(updateAchievements(profile_));
                if (!options_.noSave) saveProfile(profile_, savePath_);
                audio_.play(Sfx::Confirm, 0.9f);
                setHubToast(fmt("%s экипирован на «%s» (слот %d).",
                                artifactDefs()[static_cast<size_t>(id)].name.c_str(), selectedDef.name.c_str(),
                                slot + 1),
                            pal::Green);
                return;
            }
        }
        audio_.play(Sfx::Error, 0.7f);
        setHubToast(tr("Все три слота заняты — снимите один артефакт."), pal::Amber);
        return;
    }
    if (action >= ACT_ARTIFACTS_SLOT && action < ACT_ARTIFACTS_SLOT + ARTIFACT_SLOTS) {
        if (screen_ != Screen::Artifacts) return;
        const int sh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
        const int slot = action - ACT_ARTIFACTS_SLOT;
        if (slot < 0 || slot >= ARTIFACT_SLOTS) return;
        int& stored = profile_.artifactSlots[static_cast<size_t>(sh)][static_cast<size_t>(slot)];
        if (stored <= 0) return;
        stored = 0;
        sanitizeArtifactLoadout(profile_);
        announceAchievements(updateAchievements(profile_));
        if (!options_.noSave) saveProfile(profile_, savePath_);
        audio_.play(Sfx::UiClick, 0.7f);
        setHubToast(fmt("Слот %d освобождён.", slot + 1), pal::Cyan);
        return;
    }
    if (action == ACT_ARTIFACTS_FUSE) {
        if (screen_ != Screen::Artifacts) return;
        if (!canFuseArtifacts(profile_)) {
            audio_.play(Sfx::Error, 0.7f);
            if (countOwnedArtifacts(profile_) != ARTIFACT_COUNT) {
                setHubToast(fmt("Для слияния нужна полная коллекция артефактов: %d / %d.",
                                countOwnedArtifacts(profile_), ARTIFACT_COUNT),
                            pal::Amber);
            } else {
                setHubToast(tr("Достигнут максимальный уровень артефактов."), pal::Amber);
            }
            return;
        }
        // Full-collection achievements are checked before the fusion shrinks
        // the collection back down.
        announceAchievements(updateAchievements(profile_));
        const ArtifactFusionResult fusion = fuseArtifacts(profile_, artifactFusionRng_);
        if (!fusion.ok) {
            audio_.play(Sfx::Error, 0.7f);
            return;
        }
        sanitizeArtifactLoadout(profile_);
        announceAchievements(updateAchievements(profile_));
        if (!options_.noSave) saveProfile(profile_, savePath_);
        artifactFusionResult_ = fusion;
        artifactFusionOpen_ = true;
        audio_.play(Sfx::Confirm, 0.9f);
        return;
    }
    if (action >= ACT_HUB_UPGRADE && action < ACT_HUB_UPGRADE + U_COUNT) {
        if (screen_ != Screen::Hub) return;
        const int sh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
        const ShuttleDef& selectedDef = shuttleDefs()[static_cast<size_t>(sh)];
        if (!shuttleUnlocked(profile_, sh)) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("%s закрыт: %s (%s).", selectedDef.name.c_str(), selectedDef.unlockDesc.c_str(),
                            shuttleUnlockProgressText(profile_, sh).c_str()),
                        pal::Amber);
            return;
        }
        int id = action - ACT_HUB_UPGRADE;
        const UpgradeDef& def = upgradeDefs()[static_cast<size_t>(id)];
        int lvl = profile_.upgrades[static_cast<size_t>(sh)][static_cast<size_t>(id)];
        int cost = upgradeCost(id, lvl);
        if (lvl >= def.maxLevel) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("%s · %s уже улучшен до предела.", selectedDef.name.c_str(), def.name.c_str()),
                        pal::Amber);
            return;
        }
        if (profile_.bank < cost) {
            audio_.play(Sfx::Error, 0.7f);
            setHubToast(fmt("Недостаточно трития: нужно %d, на складе %d.", cost, profile_.bank), pal::Amber);
            return;
        }
        profile_.bank -= cost;
        profile_.upgrades[static_cast<size_t>(sh)][static_cast<size_t>(id)]++;
        if (!options_.noSave) saveProfile(profile_, savePath_);
        audio_.play(Sfx::Confirm, 0.9f);
        setHubToast(fmt("%s · %s: уровень %d / %d.", selectedDef.name.c_str(), def.name.c_str(), lvl + 1,
                        def.maxLevel));
        return;
    }
    // The list shows 16 lore entries or E_COUNT bestiary entries. Do not use a wide range here:
    // actions >= 80 (help, pause, map, choices, summary) must fall through to the switch below.
    if (action >= ACT_ARCHIVE_ENTRY && action < ACT_ARCHIVE_ENTRY + E_COUNT) {
        if (screen_ != Screen::Archive) return;
        int count = archiveTab_ == 0 ? static_cast<int>(loreDefs().size())
                  : archiveTab_ == 1 ? static_cast<int>(enemyDefs().size())
                                     : 0;
        int idx = action - ACT_ARCHIVE_ENTRY;
        if (idx >= 0 && idx < count) {
            archiveSelected_ = idx;
            audio_.play(Sfx::UiMove);
        }
        return;
    }
    if (action >= ACT_ARCHIVE_ACHIEVEMENT && action < ACT_ARCHIVE_ACHIEVEMENT + ACH_COUNT) {
        if (screen_ != Screen::Archive || archiveTab_ != 2) return;
        const int idx = action - ACT_ARCHIVE_ACHIEVEMENT;
        if (idx >= 0 && idx < ACH_COUNT) {
            archiveSelected_ = idx;
            audio_.play(Sfx::UiMove);
        }
        return;
    }
    if (action >= ACT_CHOICE && action < ACT_CHOICE + 3) {
        if (screen_ == Screen::Play && overlay_ == Overlay::Choice) chooseEnding(action - ACT_CHOICE);
        return;
    }
    if (action >= ACT_CONTRACTS_ACCEPT && action < ACT_CONTRACTS_ACCEPT + static_cast<int>(contractDefs().size())) {
        if (screen_ == Screen::Contracts) {
            int idx = action - ACT_CONTRACTS_ACCEPT;
            const ContractDef& def = contractDefs()[static_cast<size_t>(idx)];
            if (!contractsAvailable(eventNow())) {
                audio_.play(Sfx::Error, 0.7f);
                const EventDef* ev = contractsEvent();
                setHubToast(ev ? fmt("«%s» уже завершилось.", ev->name.c_str()) : std::string("Событие не активно."),
                            pal::Amber);
                return;
            }
            if (!contractUnlocked(profile_, idx)) {
                audio_.play(Sfx::Error, 0.7f);
                setHubToast(fmt("Контракт закрыт: %s (концовок открыто: %d / %d).", def.requirement.c_str(),
                                endingsUnlockedCount(profile_), def.needEndings),
                            pal::Amber);
                return;
            }
            if (profile_.bank < def.fee) {
                audio_.play(Sfx::Error, 0.7f);
                setHubToast(fmt("Недостаточно трития для фрахта: нужно %d, на складе %d.", def.fee, profile_.bank),
                            pal::Amber);
                return;
            }
            audio_.play(Sfx::UiClick);
            contractIndex_ = idx;
            shuttleReturn_ = Screen::Contracts;
            shuttleSelected_ = clampShuttleSelection(profile_, profile_.lastShuttle);
            setScreen(Screen::Shuttle);
        }
        return;
    }

    switch (action) {
        case ACT_LANG_TOGGLE:
            if (screen_ == Screen::Menu) {
                langMenuOpen_ = !langMenuOpen_;
                audio_.play(Sfx::UiClick, 0.6f);
            }
            break;
        case ACT_MENU_DIVE:
            audio_.play(Sfx::UiClick);
            contractIndex_ = -1;
            shuttleReturn_ = Screen::Hub;
            setScreen(Screen::Hub);
            break;
        case ACT_MENU_ARCHIVE:
            audio_.play(Sfx::UiClick);
            openArchive(Screen::Menu);
            break;
        case ACT_MENU_HELP:
            audio_.play(Sfx::UiClick);
            helpReturn_ = Screen::Menu;
            setScreen(Screen::Help);
            break;
        case ACT_MENU_QUIT:
            audio_.play(Sfx::UiClick);
            if (!options_.noSave) saveProfile(profile_, savePath_);
            quitRequested_ = true;
            break;
        case ACT_SHUTTLE_START:
            if (screen_ == Screen::Shuttle) {
                beginDive();
            }
            break;
        case ACT_SHUTTLE_BACK:
            if (screen_ == Screen::Shuttle) {
                audio_.play(Sfx::UiClick);
                Screen back = shuttleReturn_;
                contractIndex_ = -1;
                abyssalPending_ = false;
                storyPendingDive_ = -1;
                storyPendingOption_ = 0;
                shuttleReturn_ = Screen::Hub;
                setScreen(back);
            }
            break;
        case ACT_HUB_DIVE:
            if (screen_ == Screen::Hub) {
                audio_.play(Sfx::UiClick);
                contractIndex_ = -1;
                shuttleReturn_ = Screen::Hub;
                const int hubPick = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
                if (shuttleUnlocked(profile_, hubPick)) profile_.lastShuttle = hubPick;
                shuttleSelected_ = clampShuttleSelection(profile_, profile_.lastShuttle);
                setScreen(Screen::Shuttle);
            }
            break;
        case ACT_HUB_MENU:
            if (screen_ == Screen::Hub) {
                audio_.play(Sfx::UiClick);
                setScreen(Screen::Menu);
            }
            break;
        case ACT_HUB_REPAIR:
            if (screen_ == Screen::Hub) repairStation();
            break;
        case ACT_HUB_ARMORY:
            if (screen_ == Screen::Hub) {
                audio_.play(Sfx::UiClick);
                setScreen(Screen::Armory);
            }
            break;
        case ACT_HUB_ARTIFACTS:
            if (screen_ == Screen::Hub) {
                audio_.play(Sfx::UiClick);
                hubShuttle_ = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
                setScreen(Screen::Artifacts);
            }
            break;
        case ACT_ARTIFACTS_BACK:
            if (screen_ == Screen::Artifacts) {
                audio_.play(Sfx::UiClick);
                setScreen(Screen::Hub);
            }
            break;
        case ACT_ARMORY_BACK:
            if (screen_ == Screen::Armory) {
                audio_.play(Sfx::UiClick);
                setScreen(Screen::Hub);
            }
            break;
        case ACT_MENU_EVENT:
            if (screen_ == Screen::Menu) {
                // The board's «ОТКРЫТЬ» button routes to the live event's
                // target screen; cooldown events open when the timer allows.
                const EventDef* ev = activeEvent(eventNow());
                if (ev && ev->screen == "abyssal") {
                    openAbyssal(Screen::Menu);
                } else if (!ev || ev->screen != "contracts") {
                    audio_.play(Sfx::Error, 0.7f);
                } else {
                    audio_.play(Sfx::UiClick);
                    contractPage_ = 0;
                    contractsReturn_ = Screen::Menu;
                    setScreen(Screen::Contracts);
                }
            }
            break;
        case ACT_MENU_CONTINUE:
            if (screen_ == Screen::Menu && savedRun_.valid) {
                audio_.play(Sfx::UiClick, 0.8f);
                if (!continueSavedRun()) {
                    // The file became unreadable since the menu was drawn.
                    discardSavedRunSnapshot();
                    audio_.play(Sfx::Error, 0.8f);
                }
            }
            break;
        case ACT_ABYSSAL_BACK:
            if (screen_ == Screen::Abyssal) {
                audio_.play(Sfx::UiClick);
                setScreen(abyssalReturn_);
            }
            break;
        case ACT_ABYSSAL_OPEN:
            if (screen_ == Screen::Menu) openAbyssal(Screen::Menu);
            break;
        case ACT_ABYSSAL_DIVE:
            if (screen_ == Screen::Abyssal) {
                if (!abyssalDiveReady(profile_, eventNow())) {
                    const int left = abyssalCooldownLeft(profile_, eventNow());
                    audio_.play(Sfx::Error, 0.7f);
                    setHubToast(fmt("Лебёдка ещё не готова: %d мин. %02d сек. до следующего погружения.",
                                    left / 60, left % 60),
                                pal::Amber);
                    break;
                }
                // Same path as the contracts: the diver first picks a hull in
                // the dock, the dive itself starts from the shuttle screen.
                audio_.play(Sfx::UiClick);
                abyssalPending_ = true;
                contractIndex_ = -1;
                shuttleReturn_ = Screen::Abyssal;
                shuttleSelected_ = clampShuttleSelection(profile_, profile_.lastShuttle);
                setScreen(Screen::Shuttle);
            }
            break;
        case ACT_CONTRACTS_BACK:
            if (screen_ == Screen::Contracts) {
                audio_.play(Sfx::UiClick);
                setScreen(contractsReturn_);
            }
            break;
        case ACT_CONTRACTS_PREV:
        case ACT_CONTRACTS_NEXT:
            if (screen_ == Screen::Contracts) {
                const int pages = (static_cast<int>(contractDefs().size()) + 2) / 3;
                int page = contractPage_;
                if (action == ACT_CONTRACTS_PREV) page = std::max(0, page - 1);
                else page = std::min(std::max(0, pages - 1), page + 1);
                if (page != contractPage_) {
                    contractPage_ = page;
                    audio_.play(Sfx::UiMove);
                } else {
                    audio_.play(Sfx::Error, 0.5f);
                }
            }
            break;
        case ACT_ARCHIVE_BACK:
            if (screen_ == Screen::Archive) {
                audio_.play(Sfx::UiClick);
                Screen back = archiveReturn_;
                archiveReturn_ = back;
                setScreen(back);
                updateAudioMode();
            }
            break;
        case ACT_ARCHIVE_TAB_LORE:
            if (screen_ == Screen::Archive) {
                archiveTab_ = 0;
                archiveSelected_ = 0;
                audio_.play(Sfx::UiClick, 0.7f);
            }
            break;
        case ACT_ARCHIVE_TAB_BESTIARY:
            if (screen_ == Screen::Archive) {
                archiveTab_ = 1;
                archiveSelected_ = 0;
                audio_.play(Sfx::UiClick, 0.7f);
            }
            break;
        case ACT_ARCHIVE_TAB_ACHIEVEMENTS:
            if (screen_ == Screen::Archive) {
                archiveTab_ = 2;
                archiveSelected_ = 0;
                audio_.play(Sfx::UiClick, 0.7f);
            }
            break;
        case ACT_HELP_BACK:
            if (screen_ == Screen::Help) {
                audio_.play(Sfx::UiClick);
                Screen back = helpReturn_;
                helpReturn_ = back;
                setScreen(back);
                updateAudioMode();
            }
            break;
        case ACT_PAUSE_RESUME:
            audio_.play(Sfx::UiClick);
            overlay_ = Overlay::None;
            pauseNotice_.clear();
            updateAudioMode();
            break;
        case ACT_PLAY_ABILITY:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting) doSignatureAbility();
            break;
        case ACT_PLAY_ULTIMATE:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting) doUltimate();
            break;
        case ACT_PLAY_HARPOON:
            if (screen_ == Screen::Play && overlay_ == Overlay::None) {
                if (game.targeting || turretPlacement_ >= 0) {
                    game.cancelAim();
                    turretPlacement_ = -1;
                    audio_.play(Sfx::UiMove);
                } else {
                    turretPlacement_ = -1;
                    if (game.beginAim()) audio_.play(Sfx::UiClick, 0.6f);
                    else audio_.play(Sfx::Error, 0.7f);
                }
            }
            break;
        case ACT_PLAY_SONAR:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting) doSonar();
            break;
        case ACT_PLAY_SHOCK:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting) doShock();
            break;
        case ACT_PLAY_WAIT:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting) doWait();
            break;
        case ACT_PLAY_INTERACT:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting) doInteract();
            break;
        case ACT_PLAY_ITEM:
        case ACT_PLAY_ITEM + 1:
        case ACT_PLAY_ITEM + 2:
        case ACT_PLAY_ITEM + 3:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting)
                doUseItem(action - ACT_PLAY_ITEM);
            break;
        case ACT_PLAY_MAP:
            if (screen_ == Screen::Play && overlay_ == Overlay::None && !game.targeting && turretPlacement_ < 0) {
                overlay_ = Overlay::Map;
                audio_.play(Sfx::UiClick, 0.6f);
            }
            break;
        case ACT_PLAY_PAUSE:
            if (screen_ == Screen::Play && overlay_ == Overlay::None) {
                overlay_ = Overlay::Pause;
                pauseNotice_.clear();
                audio_.play(Sfx::UiClick, 0.6f);
            }
            break;
        case ACT_PLAY_TURRET:
        case ACT_PLAY_TURRET + 1: {
            const int type = action - ACT_PLAY_TURRET;
            if (screen_ != Screen::Play || overlay_ != Overlay::None || !game.isDefense()) break;
            if (type < 0 || type >= static_cast<int>(turretDefs().size())) break;
            if (turretPlacement_ == type) {
                turretPlacement_ = -1;
                audio_.play(Sfx::UiMove);
                break;
            }
            const TurretDef& def = turretDefs()[static_cast<size_t>(type)];
            if (game.carriedTritium < def.cost) {
                game.addLog(fmt("Недостаточно трития для %s: нужно %d, в трюме %d.", def.name.c_str(), def.cost,
                                game.carriedTritium),
                            pal::Amber);
                audio_.play(Sfx::Error, 0.7f);
                break;
            }
            turretPlacement_ = type;
            audio_.play(Sfx::UiClick, 0.6f);
            break;
        }
        case ACT_PAUSE_ASCENT:
            overlay_ = Overlay::None;
            finishRun(SummaryKind::Ascent);
            break;
        case ACT_PAUSE_SAVE_EXIT:
            if (screen_ == Screen::Play && overlay_ == Overlay::Pause && game.inRun) {
                if (persistRunSnapshot(true)) {
                    runSavedOnExit_ = true;
                    audio_.play(Sfx::Confirm, 0.9f);
                    quitRequested_ = true;
                } else {
                    pauseNotice_ =
                        "Не удалось сохранить спуск. Убедитесь, что папка сохранений доступна для записи.";
                    audio_.play(Sfx::Error, 0.8f);
                }
            }
            break;
        case ACT_MAP_CLOSE:
            audio_.play(Sfx::UiClick, 0.6f);
            overlay_ = Overlay::None;
            updateAudioMode();
            break;
        case ACT_LORE_CLOSE:
            audio_.play(Sfx::UiClick, 0.7f);
            closeOverlay();
            break;
        case ACT_CHOICE_CANCEL:
            audio_.play(Sfx::UiClick, 0.7f);
            overlay_ = Overlay::None;
            updateAudioMode();
            break;
        case ACT_SUMMARY_CONTINUE:
            if (screen_ == Screen::Summary) {
                audio_.play(Sfx::UiClick);
                contractIndex_ = -1;
                shuttleReturn_ = Screen::Hub;
                turretPlacement_ = -1;
                if (summary_.mode == GameMode::Story && summary_.kind != SummaryKind::StationLost) {
                    storyStage_ = 0;
                    storyEvent_ = -1;
                    if (storyDiveEvent_ >= 0) storySel_ = clampInt(storyDiveEvent_, 0, STORY_EVENT_COUNT - 1);
                    setScreen(Screen::Story);
                    setStoryToast(tr("Экспедиция окончена. Журнал «Экспедиции» обновлён."), pal::CyanBright);
                } else {
                    setScreen(summary_.kind == SummaryKind::StationLost ? Screen::Menu : Screen::Hub);
                    if (screen_ == Screen::Hub) showNextAchievementToast();
                }
            }
            break;
        default:
            break;
    }
}

void App::snapCamera() {
    if (game.level.w <= 0) return;
    // Centre the player's tile in the view, then clamp to the map bounds.
    cameraTargetX_ = clampF(game.player.x + 0.5f - VIEW_COLS * 0.5f, 0.0f,
                            static_cast<float>(std::max(0, game.level.w - VIEW_COLS)));
    cameraTargetY_ = clampF(game.player.y + 0.5f - VIEW_ROWS * 0.5f, 0.0f,
                            static_cast<float>(std::max(0, game.level.h - VIEW_ROWS)));
    cameraX_ = cameraTargetX_;
    cameraY_ = cameraTargetY_;
    snapCameraNext_ = false;
}

// Moves the camera target only when the player leaves the dead zone, so small
// steps inside the centre of the view do not scroll the map at all.
void App::updateCameraTarget() {
    const float maxX = static_cast<float>(std::max(0, game.level.w - VIEW_COLS));
    const float maxY = static_cast<float>(std::max(0, game.level.h - VIEW_ROWS));
    const float halfW = VIEW_COLS * 0.5f;
    const float halfH = VIEW_ROWS * 0.5f;
    const float px = game.player.x + 0.5f;
    const float py = game.player.y + 0.5f;
    const float centerX = cameraTargetX_ + halfW;
    const float centerY = cameraTargetY_ + halfH;
    if (px < centerX - CAMERA_DEADZONE_X) cameraTargetX_ = px - halfW + CAMERA_DEADZONE_X;
    else if (px > centerX + CAMERA_DEADZONE_X) cameraTargetX_ = px - halfW - CAMERA_DEADZONE_X;
    if (py < centerY - CAMERA_DEADZONE_Y) cameraTargetY_ = py - halfH + CAMERA_DEADZONE_Y;
    else if (py > centerY + CAMERA_DEADZONE_Y) cameraTargetY_ = py - halfH - CAMERA_DEADZONE_Y;
    cameraTargetX_ = clampF(cameraTargetX_, 0.0f, maxX);
    cameraTargetY_ = clampF(cameraTargetY_, 0.0f, maxY);
}

float App::clampedCameraX() const {
    return clampF(cameraX_, 0.0f, static_cast<float>(std::max(0, game.level.w - VIEW_COLS)));
}

float App::clampedCameraY() const {
    return clampF(cameraY_, 0.0f, static_cast<float>(std::max(0, game.level.h - VIEW_ROWS)));
}

// ---------------------------------------------------------------------------
// Frame update and presentation
// ---------------------------------------------------------------------------

void App::update() {
    if (quitAfterInit_ || offscreen_) return;
    uint64_t now = SDL_GetPerformanceCounter();
    uint64_t freq = SDL_GetPerformanceFrequency();
    float dt = freq > 0 ? static_cast<float>(static_cast<double>(now - perfLast_) / static_cast<double>(freq)) : 0.016f;
    perfLast_ = now;
    dt = std::clamp(dt, 0.0f, 0.05f);
    dt_ = dt;
    time_ += dt;
    if (diveAnimActive_) updateDiveAnim(dt);
    if (hubToastTime_ > 0.0f) hubToastTime_ = std::max(0.0f, hubToastTime_ - dt);
    if (hubToastTime_ <= 0.0f) showNextAchievementToast();
    if (storyToastTime_ > 0.0f) storyToastTime_ = std::max(0.0f, storyToastTime_ - dt);
    if (screen_ == Screen::Play && game.level.w > 0) {
        game.update(dt);
        const uint64_t bannerKey =
            (static_cast<uint64_t>(static_cast<uint32_t>(game.mode)) << 56) |
            (static_cast<uint64_t>(static_cast<uint32_t>(game.sector)) << 40) |
            (static_cast<uint64_t>(game.level.seed) << 8) |
            static_cast<uint64_t>(game.level.modifierId);
        if (bannerKey != playBannerKey_) {
            playBannerKey_ = bannerKey;
            playBannerTime_ = 0.0f;
            playBannerText_.clear();
            if (game.mode == GameMode::Campaign || game.mode == GameMode::Abyss) {
                const ModifierDef& md = modDef(game.level.modifierId);
                playBannerText_ = fmt("Аномалия сектора — %s: %s", md.name.c_str(), md.desc.c_str());
                playBannerColor_ = md.color;
                playBannerTime_ = 6.5f;
            }
        }
        if (playBannerTime_ > 0.0f) playBannerTime_ = std::max(0.0f, playBannerTime_ - dt);
        if (snapCameraNext_) {
            snapCamera();
        } else {
            updateCameraTarget();
            // Frame-rate independent exponential smoothing; the rendered camera
            // is sub-tile, so the map glides instead of jumping one tile at a time.
            const float k = 1.0f - std::exp(-CAMERA_FOLLOW_RATE * dt);
            cameraX_ += (cameraTargetX_ - cameraX_) * k;
            cameraY_ += (cameraTargetY_ - cameraY_) * k;
            if (std::abs(cameraTargetX_ - cameraX_) < 0.001f) cameraX_ = cameraTargetX_;
            if (std::abs(cameraTargetY_ - cameraY_) < 0.001f) cameraY_ = cameraTargetY_;
        }
    }
    updateMouseFromState();
    // Cheap when nothing changed: it follows the sector, the biome and the danger.
    updateAudioMode();
    audio_.update();
}

void App::renderToFrame() {
    buttons_.clear();
    // The dive intro is a cutscene and the console is modal: no clickable
    // regions while either is active.
    gfx_.setButtons(consoleOpen_ || diveAnimActive_ ? nullptr : &buttons_);
    gfx_.setMouse(mouseX_, mouseY_);
    gfx_.setTime(time_);

    rebuildOutputLayout();
    if (!offscreen_) {
        // Render straight into the window backbuffer. Everything below uses
        // logical 1280x720 coordinates; the renderer scale maps them to real
        // output pixels so text and vector primitives stay sharp at any size.
        SDL_SetRenderTarget(renderer_, nullptr);
        SDL_SetRenderViewport(renderer_, nullptr);
        SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        SDL_RenderClear(renderer_);
    }
    SDL_SetRenderScale(renderer_, outScale_, outScale_);
    SDL_Rect viewport{static_cast<int>(std::lround(outDest_.x / outScale_)),
                      static_cast<int>(std::lround(outDest_.y / outScale_)), SCREEN_W, SCREEN_H};
    SDL_SetRenderViewport(renderer_, &viewport);
    gfx_.setPixelScale(outScale_);
    gfx_.clear(pal::BgDeep);
    drawCurrent();
    switch (overlay_) {
        case Overlay::Pause: drawPauseOverlay(); break;
        case Overlay::Map: drawMapOverlay(); break;
        case Overlay::Lore: drawLoreOverlay(); break;
        case Overlay::Choice: drawChoiceOverlay(); break;
        default: break;
    }
    if (consoleOpen_) drawDebugConsole();
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_SetRenderViewport(renderer_, nullptr);
    SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
    if (!offscreen_) SDL_RenderPresent(renderer_);
}

void App::render() { renderToFrame(); }

}  // namespace triton
