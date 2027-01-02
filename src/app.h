#pragma once

#include "achievements.h"
#include "audio.h"
#include "core.h"
#include "data.h"
#include "events.h"
#include "game.h"
#include "gfx.h"
#include "save.h"
#include "savedrun.h"
#include "story.h"

namespace triton {

constexpr int VIEW_COLS = 28;
constexpr int VIEW_ROWS = 17;
// The camera only starts scrolling once the player leaves this invisible box
// around the centre of the view (in tiles, measured from the view centre).
constexpr float CAMERA_DEADZONE_X = 4.0f;
constexpr float CAMERA_DEADZONE_Y = 3.0f;
// Exponential follow rate for the smooth (frame-rate independent) camera lerp.
constexpr float CAMERA_FOLLOW_RATE = 13.0f;
constexpr float PLAY_FRAME_X = 16.0f;
constexpr float PLAY_FRAME_Y = 76.0f;
constexpr float PLAY_FRAME_W = 904.0f;
constexpr float PLAY_FRAME_H = 552.0f;
constexpr float PLAY_MAP_X = 20.0f;
constexpr float PLAY_MAP_Y = 80.0f;
constexpr float PLAY_MAP_W = static_cast<float>(VIEW_COLS * TILE);
constexpr float PLAY_MAP_H = static_cast<float>(VIEW_ROWS * TILE);
constexpr float PLAY_SIDEBAR_X = 932.0f;
constexpr float PLAY_SIDEBAR_Y = 76.0f;
constexpr float PLAY_SIDEBAR_W = 332.0f;
constexpr float PLAY_SIDEBAR_H = 628.0f;
constexpr float PLAY_BOTTOM_X = 16.0f;
constexpr float PLAY_BOTTOM_Y = 636.0f;
constexpr float PLAY_BOTTOM_W = 904.0f;
constexpr float PLAY_BOTTOM_H = 68.0f;

// Dive intro timeline (seconds). The dock UI dissolves, the selected shuttle
// glides to the centre of the screen, then sinks below the screen while
// releasing bubbles; only afterwards does the run itself start.
constexpr float DIVE_FADE_T = 1.0f;    // menus have fully faded out
constexpr float DIVE_MOVE_T0 = 0.55f;  // shuttle starts gliding to the centre
constexpr float DIVE_MOVE_T1 = 1.85f;  // shuttle settled at the centre
constexpr float DIVE_SINK_T0 = 1.85f;  // descent begins (bubbling sound)
constexpr float DIVE_SINK_T1 = 4.15f;  // fully submerged → switch to Play
constexpr float DIVE_ANIM_T = DIVE_SINK_T1;

enum class Screen : int {
    Menu = 0, Shuttle, Hub, Play, Archive, Help, Summary, Contracts, Abyssal, Armory, Artifacts, Story
};
enum class Overlay : int { None = 0, Pause, Map, Lore, Choice };
enum class SummaryKind : int { Death = 0, Ascent, EndingDestroy, EndingControl, EndingSignal, StationLost };

enum Action : int {
    ACT_NONE = 0,
    ACT_MENU_DIVE = 1,
    ACT_MENU_ARCHIVE,
    ACT_MENU_HELP,
    ACT_MENU_QUIT,
    ACT_MENU_EVENT,
    ACT_MENU_CONTINUE,

    ACT_SHUTTLE_PICK = 10,  // + 0..4
    ACT_SHUTTLE_START = 20,
    ACT_SHUTTLE_BACK,

    ACT_HUB_DIVE = 30,
    ACT_HUB_MENU,
    ACT_HUB_SHUTTLE = 34,  // + 0..4 (inspect a shuttle in the dock)
    ACT_HUB_UPGRADE = 40,  // + 0..U_COUNT-1
    ACT_HUB_REPAIR = 48,
    ACT_HUB_ARMORY = 49,   // open the dock supply stock screen
    ACT_HUB_ARTIFACTS = 127,  // open the ancient artifact collection / loadout

    ACT_ARTIFACTS_BACK = 400,
    ACT_ARTIFACTS_SHUTTLE = 401,  // + 0..4 (pick a shuttle whose loadout to edit)
    ACT_ARTIFACTS_EQUIP = 410,    // + 0..ARTIFACT_COUNT-1 (toggle artifact on the shuttle)
    ACT_ARTIFACTS_SLOT = 450,     // + 0..ARTIFACT_SLOTS-1 (unequip a slot)
    ACT_ARTIFACTS_FUSE = 460,     // fuse the lowest-level tier of the collection
    ACT_ARTIFACTS_FUSE_CLOSE = 461,  // close the fusion result modal

    ACT_ARMORY_BACK = 140,
    ACT_ARMORY_BUY = 141,     // + 0..ITEM_COUNT-1
    ACT_ARMORY_SHUTTLE = 145, // + 0..4 (pick a shuttle on the stock screen)

    ACT_ARCHIVE_BACK = 50,
    ACT_ARCHIVE_TAB_LORE,
    ACT_ARCHIVE_TAB_BESTIARY,
    ACT_ARCHIVE_TAB_ACHIEVEMENTS,
    ACT_ARCHIVE_ENTRY = 60,  // + entry
    ACT_ARCHIVE_ACHIEVEMENT = 170,  // + achievement index

    ACT_HELP_BACK = 80,
    ACT_PLAY_ABILITY = 84,
    ACT_PLAY_ULTIMATE = 85,

    ACT_PAUSE_RESUME = 90,
    ACT_PAUSE_ASCENT,
    ACT_PAUSE_SAVE_EXIT = 92,
    ACT_MAP_CLOSE = 95,
    ACT_LORE_CLOSE = 96,
    ACT_CHOICE = 100,  // + 0..2
    ACT_CHOICE_CANCEL = 104,
    ACT_SUMMARY_CONTINUE = 110,
    ACT_CONTRACTS_BACK = 120,
    ACT_CONTRACTS_ACCEPT = 121,  // + contract index
    ACT_ABYSSAL_BACK = 124,
    ACT_ABYSSAL_DIVE = 125,
    ACT_ABYSSAL_OPEN = 126,  // event board row → the abyssal briefing

    // Touch UI actions (android/touchscreen action bar in the play screen).
    ACT_PLAY_HARPOON = 150,  // F — begin/cancel aimed harpoon
    ACT_PLAY_SONAR,          // G — sonar pulse
    ACT_PLAY_SHOCK,          // R — electric discharge
    ACT_PLAY_WAIT,           // SPACE — skip a turn
    ACT_PLAY_INTERACT,       // E — air pocket / terminal / Heart / hatch
    ACT_PLAY_ITEM = 155,     // + 0..ITEM_COUNT-1 — use a consumable
    ACT_PLAY_MAP = 160,      // M — sector map overlay
    ACT_PLAY_PAUSE,          // ESC — pause overlay
    ACT_PLAY_TURRET = 162,   // + 0..1 — Core Defense turret placement
    ACT_CONTRACTS_PREV = 300,
    ACT_CONTRACTS_NEXT = 301,

    ACT_LANG_TOGGLE = 130,
    ACT_LANG_PICK = 131,  // + language index

    // Story Mode «Экспедиции» (story_screens.cpp). All story actions live in
    // their own id block above the existing ranges.
    ACT_STORY_OPEN = 500,          // main menu → event board
    ACT_STORY_BACK = 501,          // sub-screen → board, board → menu
    ACT_STORY_CARRIER = 502,       // board → carrier («И'Харан») screen
    ACT_STORY_JOURNAL = 503,       // board → expedition journal (threads / inventory)
    ACT_STORY_SELECT = 510,        // + 0..STORY_EVENT_COUNT-1
    ACT_STORY_ENTER = 525,         // open selected event
    ACT_STORY_START_DIVE = 526,    // start the dive from the event briefing
    ACT_STORY_ACTION = 530,        // + 0..9 generic event buttons
    ACT_STORY_CONTACT = 550,       // + 0..6 white noise contacts
    ACT_STORY_TONE = 560,          // + 0..5 guardian / finale tones
    ACT_STORY_OPTION = 570,        // + 0..9 event choices
    ACT_STORY_ARC = 580,           // + 0..2 Nerey Rings arcs
    ACT_STORY_CARRIER_ACTION = 590, // + 0..4 winch / repair stages
    ACT_STORY_NOTE = 600,          // + 0..STORY_NOTE_COUNT-1 field note in the journal
    ACT_STORY_JOURNAL_TAB = 620    // + 0..4 journal tabs
};

static_assert(ACT_SHUTTLE_PICK + 5 <= ACT_SHUTTLE_START, "Action range collision: shuttle pick");
static_assert(ACT_HUB_SHUTTLE + SHUTTLE_COUNT <= ACT_HUB_UPGRADE, "Action range collision: hub shuttle");
static_assert(ACT_HUB_UPGRADE + U_COUNT <= ACT_ARCHIVE_BACK, "Action range collision: hub upgrade");
static_assert(ACT_HUB_ARMORY < ACT_ARCHIVE_BACK, "Action range collision: hub armory");
static_assert(ACT_ARCHIVE_ENTRY + E_COUNT <= ACT_HELP_BACK, "Action range collision: archive entries");
static_assert(ACT_ARCHIVE_ACHIEVEMENT + ACH_COUNT <= ACT_CONTRACTS_PREV,
              "Action range collision: archive achievements");
static_assert(ACT_CHOICE + 3 <= ACT_CHOICE_CANCEL, "Action range collision: ending choice");
static_assert(ACT_ARMORY_SHUTTLE + SHUTTLE_COUNT <= ACT_CONTRACTS_PREV, "Action range collision: armory shuttle");
static_assert(ACT_ARMORY_BUY + ITEM_COUNT <= ACT_ARMORY_SHUTTLE, "Action range collision: armory buy");
static_assert(ACT_LANG_PICK + LANG_COUNT <= ACT_PLAY_HARPOON, "Action range collision: language picker");
static_assert(ACT_PLAY_TURRET + 2 <= ACT_CONTRACTS_PREV, "Action range collision: touch turret");

struct SummaryData {
    SummaryKind kind = SummaryKind::Death;
    int ending = -1;
    std::string title;
    std::string subtitle;
    std::string body;
    std::string note;
    Color color = pal::CyanBright;
    int carried = 0;
    int banked = 0;
    int bankPercent = 0;
    int sector = 1;
    int turns = 0;
    int kills = 0;
    int loreFound = 0;
    GameMode mode = GameMode::Campaign;
    int record = 0;
    int waves = 0;
    int stationBefore = 0;
    int stationAfter = 0;
    int stationWear = 0;
    bool stationPatched = false;
};

struct AppOptions {
    bool noSave = false;
    bool richProfile = false;
    bool shots = false;
    float shotsScale = 1.0f;
    bool hasSeed = false;
    uint64_t seed = 0;
    bool mute = false;
    bool console = false;
    std::vector<std::string> consoleCommands;
    std::string shotsDir;
    std::string language;
};

class App {
public:
    App();
    ~App();

    bool init(int argc, char** argv);
    void cleanup();
    bool handleEvent(const SDL_Event& ev);
    void update();
    void render();
    void renderToFrame();
    bool saveScreenshot(const std::string& path);
    bool shouldQuit() const { return quitRequested_ || quitAfterInit_; }

    Screen screen() const { return screen_; }
    // The authoritative "now" for the event schedule, in epoch seconds.
    std::time_t eventNow() const;

    // State (kept public so the built-in screenshot tour and tests can drive the app).
    AppOptions options_;
    Gfx gfx_;
    Audio audio_;
    Profile profile_;
    Lang language_ = Lang::Russian;
    Game game;
    std::vector<UIButton> buttons_;

    Screen screen_ = Screen::Menu;
    Overlay overlay_ = Overlay::None;
    Screen archiveReturn_ = Screen::Menu;
    Screen helpReturn_ = Screen::Menu;

    int menuIndex_ = 0;
    int shuttleSelected_ = 0;
    int hubShuttle_ = 0;
    int contractIndex_ = -1;
    int contractPage_ = 0;
    Screen shuttleReturn_ = Screen::Hub;
    Screen contractsReturn_ = Screen::Menu;
    Screen abyssalReturn_ = Screen::Menu;
    // --- Story Mode «Экспедиции» -------------------------------------------
    Screen storyReturn_ = Screen::Menu;
    int storyStage_ = 0;   // 0 = board, 1 = carrier, 2 = opened event, 3 = journal
    int storySel_ = 0;     // highlighted event on the board
    int storyEvent_ = -1;  // opened event (0..STORY_EVENT_COUNT-1)
    int storyJournalTab_ = 0;  // 0 threads, 1 resources, 2 modules, 3 relics, 4 notes
    int storyNoteSel_ = -1;    // selected unlocked field note in the journal
    StoryRuntime storyRun_;
    RNG storyRng_{0x570B1E5ULL};
    std::string storyToast_;
    Color storyToastColor_ = pal::CyanBright;
    float storyToastTime_ = 0.0f;
    // Dive pending confirmation on the shuttle screen (mirrors abyssalPending_).
    int storyPendingDive_ = -1;
    int storyPendingOption_ = 0;
    int storyDiveEvent_ = -1;
    int storyDiveOption_ = 0;
    // Main-menu «СОБЫТИЯ» board: shared scrolling state for the wheel and the
    // draggable scrollbar. Geometry is captured during drawMenu() and consumed
    // by the mouse handlers.
    float eventBoardScroll_ = 0.0f;
    float eventBoardMaxScroll_ = 0.0f;
    float eventBoardContentH_ = 0.0f;
    bool eventBoardDragging_ = false;
    float eventBoardDragGrab_ = 0.0f;
    Rect eventBoardPanel_{};
    Rect eventBoardViewport_{};
    Rect eventBoardTrack_{};
    Rect eventBoardThumb_{};
    // The «АБИССАЛЬ» briefing queued a dive for the next startNewRun().
    bool abyssalPending_ = false;
    // Persistent 10000×10000 map of the «АБИССАЛЬ» event (next to the profile).
    AbyssalWorld abyssalWorld_;
    std::time_t eventTimeOverride_ = -1;  // epoch seconds; tests fake the clock with it
    int turretPlacement_ = -1;
    int archiveTab_ = 0;
    int archiveSelected_ = 0;
    int loreModalIndex_ = -1;
    SummaryData summary_;
    int choiceHover_ = -1;
    bool langMenuOpen_ = false;
    Rect langButtonRect_{};
    Rect langPopupRect_{};

    float hubToastTime_ = 0.0f;
    std::string hubToast_;
    Color hubToastColor_ = pal::CyanBright;
    // Result of the last «fuse all» and whether its modal is open. The modal
    // is drawn on top of the artifact screen and swallows all other actions.
    ArtifactFusionResult artifactFusionResult_{};
    bool artifactFusionOpen_ = false;
    RNG artifactFusionRng_{nowSeed()};
    // Unlock messages wait for the current dock toast to finish so they never
    // hide a purchase/repair confirmation. update() advances the queue.
    std::deque<std::string> achievementToastQueue_;
    float playBannerTime_ = 0.0f;
    std::string playBannerText_;
    Color playBannerColor_ = pal::CyanBright;
    uint64_t playBannerKey_ = 0;
    float helpScroll_ = 0.0f;
    float helpMaxScroll_ = 0.0f;
    float time_ = 0.0f;
    float dt_ = 0.05f;
    float mouseX_ = -1000.0f, mouseY_ = -1000.0f;

    // Debug console state (see debug.cpp). Kept public so tests and the
    // screenshot tour can drive the console directly.
    bool consoleOpen_ = false;
    std::string consoleInput_;
    std::vector<std::string> consoleHistory_;
    int consoleHistoryPos_ = -1;
    std::string consoleHistoryDraft_;
    int consoleScrollLines_ = 0;
    uint64_t consoleSeenRevision_ = 0;
    uint64_t consoleIgnoreTextUntil_ = 0;
    // Snapshot of the event clock/profile cooldown taken when the console
    // forces an event; restored by `event off`.
    bool debugEventOverrideActive_ = false;
    std::time_t debugEventPrevTimeOverride_ = -1;
    std::time_t debugEventPrevAbyssalLastDive_ = 0;

    // Dive intro animation (shuttle screen → play). Kept public so the
    // screenshot tour and tests can drive the timeline directly.
    struct DiveBubble {
        float x = 0, y = 0, vx = 0, vy = 0, r = 0, life = 0, maxLife = 0, phase = 0;
    };
    struct DivePose {
        float cx = 0, cy = 0, scale = 0;
    };
    bool diveAnimActive_ = false;
    float diveT_ = 0.0f;
    float diveFromCx_ = 0.0f, diveFromCy_ = 0.0f;
    bool diveBloopPlayed_ = false;
    float diveSpawnAcc_ = 0.0f;
    RNG diveRng_{0xD16E1B1A5EEDULL};
    std::vector<DiveBubble> diveBubbles_;

    // Runtime / render state.
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Surface* offscreenSurface_ = nullptr;
    bool offscreen_ = false;
    bool quitRequested_ = false;
    bool quitAfterInit_ = false;
    bool active_ = false;
    // On-screen action bar for touch devices (Android, tablets): the game is
    // fully playable without a keyboard — see drawTouchBar().
    bool touchUI_ = false;
    float outScale_ = 1.0f;
    Rect outDest_{0, 0, SCREEN_W, SCREEN_H};
    int outW_ = SCREEN_W, outH_ = SCREEN_H;
    uint64_t perfLast_ = 0;
    std::string assetDir_;
    std::string savePath_;
    std::string lastLoadedSavePath_;
    // Persistent abyssal map (abyssal.dat next to the profile).
    std::string abyssalPath_;
    // Resumable single-player dive. `savedRun_` is the lightweight menu
    // preview; the full state lives in runPath_ (resume.dat next to profile).
    std::string runPath_;
    SavedRunPreview savedRun_;
    SDL_Texture* savedRunThumbnail_ = nullptr;
    bool runSavedOnExit_ = false;
    std::string pauseNotice_;

    // Camera.
    float cameraX_ = 0.0f, cameraY_ = 0.0f;
    float cameraTargetX_ = 0.0f, cameraTargetY_ = 0.0f;
    bool snapCameraNext_ = true;

    // UI helpers and actions.
    void setScreen(Screen s);
    void applyLanguage(Lang lang, bool save = true);
    void applyRichProfile();
    // Erase the profile and the persistent abyssal map, keeping the interface
    // language. Shared by the station-loss game over and the console `wipe`.
    void resetProfileProgress();
    // Full reset for the console `wipe`: erase the profile, the abyssal map,
    // the suspended dive and any active expedition, then return to the menu.
    void wipeProgress();
    void dispatchAction(int action);
    bool captureRunThumbnail(std::vector<uint8_t>& rgba, int& width, int& height);
    void installSavedRunPreview(SavedRunPreview preview);
    void refreshSavedRunPreview();
    void destroySavedRunTexture();
    void discardSavedRunSnapshot();
    bool persistRunSnapshot(bool updatePreview = true);
    bool continueSavedRun();
    bool validateRunStart();
    void beginDive();
    void updateDiveAnim(float dt);
    DivePose diveShuttlePose(float t) const;
    bool startNewRun();
    void finishRun(SummaryKind kind, int endingIdx = -1);
    void afterGameAction(int prevHp, int prevTritium, int prevKills, int prevSector, int prevOxygen);
    bool endingAvailable(int endingIdx) const;
    void chooseEnding(int endingIdx);
    void openArchive(Screen from);
    void closeOverlay();
    void snapCamera();
    void updateCameraTarget();
    float clampedCameraX() const;
    float clampedCameraY() const;
    void setHubToast(const std::string& text, Color color = pal::CyanBright);
    void announceAchievements(const std::vector<int>& ids);
    void showNextAchievementToast();
    void repairStation();
    void openAbyssal(Screen from);  // «АБИССАЛЬ» briefing from the event board
    // Story Mode screens and actions (story_screens.cpp).
    void openStory();
    void eventBoardScrollBy(float delta);
    void eventBoardDragTo(float mouseY);
    void drawStory();
    void drawStoryBoard();
    void drawStoryCarrier();
    void drawStoryEvent();
    void drawStoryJournal();
    bool storyDispatch(int action);
    bool storyHandleKey(int scancode);
    void storyEnterEvent(int idx);
    void storyStartDive(int eventIdx, int option);
    void storyApplyDiveStart();
    std::string storyApplyDiveResult(SummaryKind kind);
    void setStoryToast(const std::string& text, Color color = pal::CyanBright);
    void storyAddNote(int index);
    void storyOpenCarrier();
    void doMove(int dx, int dy);
    void doSignatureAbility();
    void doUltimate();
    void doAimAt(int tx, int ty);
    void doFireHarpoon(int tx, int ty);
    void doSonar();
    void doShock();
    void doInteract();
    void doWait();
    void doUseItem(int idx);
    void doMoveToward(int tx, int ty);
    void handlePlayKey(int scancode);
    bool playControlLocked() const;
    void handleKey(const SDL_Keycode& key, int scancode);

    // Debug console (implemented in debug.cpp).
    void openConsole();
    void closeConsole();
    void toggleConsole();
    void handleConsoleText(const std::string& text);
    void handleConsoleKey(const SDL_Event& ev);
    void submitConsole();
    void runConsoleCommand(const std::string& line);
    void consoleScrollBy(int deltaLines);

private:
    struct Bubble {
        float x, y, r, speed, phase, alpha;
    };

    bool initWindow();
    bool initOffscreen();
    bool initCommon(const std::string& assetDir);
    void rebuildOutputLayout();
    void updateMouseFromWindow(float wx, float wy);
    void updateMouseFromState();
    void updateAudioMode();
    DiveScene diveScene() const;
    float musicTension() const;

    void drawCurrent();
    void drawLanguageSwitcher();
    void drawMenu();
    void drawShuttle();
    void drawDiveOverlay();
    void drawHub();
    void drawArmory();
    void drawArtifacts();
    void drawArtifactFusionOverlay();
    void drawArchive();
    void drawHelp();
    void drawPlay();
    void drawTouchBar(bool defense);
    void drawSummary();
    void drawContracts();
    void drawAbyssal();
    void drawPauseOverlay();
    void drawMapOverlay();
    void drawLoreOverlay();
    void drawChoiceOverlay();
    void drawDebugConsole();
    void drawBubbles(float x, float y, float w, float h, float intensity, float speedMul);
    void drawHintsLine(float x, float y, float w,
                       const std::vector<std::pair<std::string, Color>>& segments, int fontSize);
    void drawMiniMap(const Rect& area, bool detailed);
    void drawAbyssalMinimap(const Rect& area, bool detailed);
    void drawPlayMap(float camX, float camY, float shakeX, float shakeY);
    void drawPlayAtmosphere(float ox, float oy, float camX, float camY, bool foreground);
    void drawTooltip();
    void drawKeyValue(const std::string& key, const std::string& value, float x, float y, Color valueColor);
    SDL_Texture* cursorTex_ = nullptr;
    SDL_Cursor* cursor_ = nullptr;

    std::vector<Bubble> bubbles_;
    int hoverCursor_ = 0;
    std::string hoverTitle_, hoverBody_;
    bool hoverActive_ = false;
    float hoverX_ = 0, hoverY_ = 0;
};

}  // namespace triton
