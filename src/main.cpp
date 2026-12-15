#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "app.h"
#include "selftest.h"

#include <cstring>
#include <string>

namespace {

struct AppState {
    triton::App* app = nullptr;
};

}  // namespace

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    *appstate = nullptr;

    // --selftest runs before any window or renderer is created, so it also works in a headless session.
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--selftest") == 0) {
            std::string report = "selftest_report.txt";
            if (i + 1 < argc && argv[i + 1][0] != '-') report = argv[i + 1];
            int rc = triton::runSelfTestMode(report);
            return rc == 0 ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
        }
    }

    auto* state = new AppState();
    state->app = new triton::App();
    *appstate = state;
    if (!state->app->init(argc, argv)) {
        delete state->app;
        state->app = nullptr;
        delete state;
        *appstate = nullptr;
        return SDL_APP_FAILURE;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto* state = static_cast<AppState*>(appstate);
    if (!state || !state->app) return SDL_APP_CONTINUE;
    if (!state->app->handleEvent(*event)) return SDL_APP_SUCCESS;
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto* state = static_cast<AppState*>(appstate);
    if (!state || !state->app) return SDL_APP_SUCCESS;
    state->app->update();
    if (state->app->shouldQuit()) return SDL_APP_SUCCESS;
    state->app->render();
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult result) {
    (void)result;
    auto* state = static_cast<AppState*>(appstate);
    if (!state) return;
    if (state->app) {
        state->app->cleanup();
        delete state->app;
    }
    delete state;
}
