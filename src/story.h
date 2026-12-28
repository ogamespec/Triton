#pragma once

#include "core.h"

#include <array>
#include <ctime>

namespace triton {

struct Profile;

// ---------------------------------------------------------------------------
// STORY MODE «ГЛУБИНЫ ТРИТИЯ» — the Necropolis expedition chain.
//
// The 15 story events from events_necropolis.md share a persistent state
// (threads, resources, modules, relics, field notes) stored inside the
// profile. Each event definition is a separate module in
// src/events/story_<id>.cpp (the same convention as the timed transport and
// abyssal events); story.cpp only holds their registry. Screens and
// interactions live in story_ui.cpp / story_logic.cpp; dive modifiers and
// objectives are handled by story_dive.cpp. Event indices are stable and
// follow the design document:
//   0 белый шум            1 пояс осколков        2 стражи
//   3 «Каллисто»           4 танцующие луны       5 великий отлив
//   6 песня в глубинах     7 карантинный протокол 8 совет
//   9 кольца нерея         10 слепой прыжок       11 стеклянный сад
//   12 пепельная кузня     13 тихая колония       14 пробуждение света
// ---------------------------------------------------------------------------

constexpr int STORY_EVENT_COUNT = 15;
constexpr int STORY_MODULE_COUNT = 5;
constexpr int STORY_RELIC_COUNT = 5;
constexpr int STORY_NOTE_COUNT = 16;
constexpr int STORY_CARRIER_COST_HULL = 4;    // Керамика
constexpr int STORY_CARRIER_COST_SCREENS = 2; // Лёд Нерея
constexpr int STORY_CARRIER_COST_TRITIUM = 30000;
constexpr int STORY_TRAVEL_FEE = 15;

// Stable order of the storyEventDefs() registry (the design document order).
enum class StoryEventId : int {
    WhiteNoise = 0,
    AsteroidBelt,
    Guardians,
    Callisto,
    DancingMoons,
    GreatEbb,
    SongInDepths,
    Quarantine,
    Council,
    NereyRings,
    BlindJump,
    GlassGarden,
    AshForge,
    SilentColony,
    Awakening,
    Count
};
static_assert(static_cast<int>(StoryEventId::Count) == STORY_EVENT_COUNT,
              "StoryEventId must match the registered event count");

enum class StoryModuleId : int { Plate = 0, Drill, Cutter, Dome, Beacon, Count };
enum class StoryRelicId : int { SingingCrystal = 0, QuietRay, LucidaCrown, SleeveBeacon, AshCrest, Count };

// Node kinds stored in `Tile::amount` for StoryNode tiles (ObjType::Terminal).
enum class StoryNodeKind : int {
    None = 0,
    CeramicVein,     // Пояс осколков: керамическая жила
    LunarGroove,     // Танцующие луны: лунный желоб (amount 1..3 = фаза+1)
    WhaleCarcass,    // Великий отлив: туша кита
    SingingNode,     // Карантин: поющий узел
    FrozenVoice,     // Стеклянный сад: замёрзший голос
    LightNode,       // Тихая колония: узел питания
    CallistoTerminal,// «Каллисто»: терминал борта
    Vault,           // Великий отлив: свод
    Count
};

enum class StoryFlag : int {
    MapKnown = 0,
    FalseBeaconNext,   // Белый шум: ложное эхо → «Ложный маяк» на следующее погружение
    WhisperNext,       // следующее погружение получает «Шёпот»
    HorizonNext,       // «Ясный горизонт»: +2 к радиусу сонара на следующее погружение
    CarrierFound,      // «Гнездо носителя» найдено, Сердце ковчега добыто
    CarrierRaised,     // корпус «И'Харана» поднят лебёдкой
    CarrierHull,       // обшивка отремонтирована
    CarrierScreens,    // тепловые экраны установлены
    CarrierReactor,    // реактор запущен
    CarrierReady,      // «И'Харан» готов к прыжку
    GardenWoken,       // Стеклянный сад разбужен
    ColonyWoken,       // Тихая колония разбужена
    ColonyReactor,     // реактор колонии забран
    ColonySilence,     // колония оставлена спать
    ColonyInfected,    // часть колонистов заражена при пробуждении
    QuarantineBurned,  // протокол «Выжечь» применён
    GuardianForced,    // ключ вырван силой
    GuardianSang,      // Стражам спели
    AnswerBranch,      // финальная ветка «Ответ»
    SilenceBranch,     // финальная ветка «Тишина»
    DoorBranch,        // финальная ветка «Дверь»
    WhaleSample,       // образец Некротического кита
    WormSample,        // образец Абиссального Червя
    ChildrenOfCry,     // Совет: пункт «Дети Крика» открыт
    ForgeGuardians,    // разбужены кузнечные стражи
    ForgeForbidden,    // запретный рецепт освоен
    JournalStation,    // журнал «Каллисто» передан станции
    JournalCompany,    // журнал передан компании
    JournalGuardians,  // журнал передан Стражам
    JournalSelf,       // журнал оставлен себе
    CouncilAirPaid,    // Совет: оранжерея оплачена тритием
    CouncilAirCeramic, // Совет: оранжерея оплачена керамикой
    CouncilAirRefused, // Совет: отказ от оранжереи
    CouncilVentFixed,  // Совет: холод в вентиляции устранён
    CouncilPatch,      // Совет: керамическая заплата
    CouncilPatchSold,  // Совет: заплата продана компании
    CouncilWhaleLab,   // Совет: образец кита — лаборатория
    CouncilWhaleCompany,
    CouncilWhaleForge,
    CouncilWormLab,
    CouncilWormCompany,
    CouncilWormForge,
    CouncilRefugeeSheltered,
    CouncilRefugeeCompany,
    CouncilRefugeeQuarantined,
    JumpPaid,          // Слепой прыжок оплачен по карте
    FlagCount
};

constexpr int STORY_FLAG_BITS = 64;

struct StoryState {
    int signal = 0;      // Сигнал 0..5
    int consonance = 0;  // Созвучие 0..5
    int tide = 0;        // Прилив 0..3
    int keys = 0;        // Ключи Стражей 0..2
    int journalMask = 0; // Журнал «Каллисто», биты 0..2
    int ceramics = 0;
    int ice = 1;         // стартовый запас: первый орбитальный выход возможен
    int hearts = 0;      // Сердце ковчега
    int antidotes = 2;   // антидоты станции (Совет, Карантин)
    std::array<int, STORY_MODULE_COUNT> modules{};
    std::array<int, STORY_RELIC_COUNT> relics{};
    unsigned int notesMask = 0;
    std::array<int, STORY_EVENT_COUNT> completions{};
    std::array<long long, STORY_EVENT_COUNT> lastEnded{};
    unsigned long long flags = 0;
    int guardianMask = 0;            // какие Стражи уже ответили (биты 0..1)
    std::array<int, 2> guardianMethod{};  // 0 — нет, 1 «Спросить», 2 «Спеть», 3 «Взять»
    int callistoFlights = 0;         // биты завершённых вылетов 0..2
    int councilRuns = 0;
    int endingsMask = 0;             // финальные ветки: 1 Тишина, 2 Ответ, 4 Дверь
    int colonyChoice = 0;            // 1 разбудить, 2 реактор, 3 тишина
    int gardenChoice = 0;            // 1 разбудить, 2 оставить спать
    int forgeCrafted = 0;            // всего предметов выковано
    int carrierRaisedAt = 0;         // epoch подъёма корпуса (кулдаун лебёдки)
};

bool storyHas(const StoryState& s, StoryFlag flag);
void storySet(StoryState& s, StoryFlag flag, bool value = true);
int storyJournalCount(const StoryState& s);
int storyRelicCount(const StoryState& s);
int storyNoteCount(const StoryState& s);
int storyModuleCount(const StoryState& s, int moduleId);
void storyNormalize(StoryState& s);

// --- Persistent serialization (one line inside profile.txt). ----------------
std::string storySerialize(const StoryState& s);
bool storyDeserialize(const std::string& text, StoryState& out);

// --- Event definitions -------------------------------------------------------

struct StoryEventDef {
    std::string id;
    std::string name;      // «БЕЛЫЙ ШУМ»
    std::string subtitle;  // «ОКНО СКАНЕРА»
    std::string world;     // «ОРБИТА СТАНЦИИ» и т.п.
    std::string desc;      // лор
    std::string rules;     // механика кратко
    std::string reward;    // награда
    std::string art;       // префикс файлов в assets/images/story (01_white_noise)
    Color accent = pal::Cyan;
    Color backdrop = pal::Bg;
    Color accent2 = pal::CyanDim;
    bool daily = false;
    int startSecondsOfDay = 0;
    int durationSeconds = 0;
    int cooldownSeconds = 0;
    bool repeatable = true;
};

const std::vector<StoryEventDef>& storyEventDefs();

const char* storyModuleName(int id);
const char* storyRelicName(int id);
std::string storyNoteTitle(int index);
std::string storyNoteText(int index);
std::string storyModuleDesc(int id);
std::string storyRelicDesc(int id);

// --- Council agenda (shared by the logic and the UI) -----------------------
int storyCouncilOptionCount(int item);
std::string storyCouncilOptionLabel(int item, int opt);
std::string storyCouncilOptionDesc(int item, int opt);
std::string storyCouncilTitle(int item);
std::string storyCouncilBody(int item);
void storyBuildCouncilAgenda(const StoryState& s, const Profile& profile, std::vector<int>& out);

// --- Availability queries ----------------------------------------------------

bool storyEventUnlocked(const StoryState& s, const Profile& profile, int eventIndex);
// Indices of the events that are already unlocked, in registry order. Locked
// events stay hidden from the main-menu block and from the expedition list
// until their conditions are met.
std::vector<int> storyUnlockedEventIndices(const Profile& profile);
std::string storyEventLockReason(const StoryState& s, const Profile& profile, int eventIndex);
int storyCooldownLeft(const StoryState& s, int eventIndex, std::time_t now);
bool storyDailyWindowOpen(int eventIndex, std::time_t now);
int storyDailySecondsLeft(int eventIndex, std::time_t now);
int storyTravelFee(int eventIndex);
int storyEventIceCost(int eventIndex);
// The effective ice cost for the current profile: orbital exits cost one
// Nerey ice, but with an empty hold the station advances the Rings flight
// (the ice source) so the player can never be locked out of ice entirely.
int storyEventIceCostFor(const StoryState& s, int eventIndex);
// A short localized status line for the board ("ГОТОВО", "ЧЕРЕЗ 02:00:00" ...).
std::string storyEventStatusText(const StoryState& s, const Profile& profile, int eventIndex, std::time_t now,
                                 Color& color);
// Full readiness test used by the 'open event' button. `reason` gets the
// localized explanation when the event cannot be opened right now.
bool storyEventReady(const StoryState& s, const Profile& profile, int eventIndex, std::time_t now,
                     std::string* reason = nullptr);

// --- Dive configuration ------------------------------------------------------

int storyDiveEventFor(int eventIndex);  // true when the event starts a tile dive
// Biome index (0..8) and preferred forced modifier used when building the
// level for a story dive.
int storyDiveBiome(int eventIndex);
int storyDiveSector(int eventIndex);
std::string storyDiveGoalText(int eventIndex);

// Runtime-only state of an opened story event (not persisted in the profile;
// dive events store their choice here until the dive ends).
struct StoryContact {
    int type = 0;  // 0 частота Стражей, 1 маяк «Каллисто», 2 обломок ковчега, 3 ледяная глыба, 4 ложное эхо
    bool probed = false;
};

struct StoryRingArc {
    int tritium = 0;
    int ice = 0;
    int risk = 0;
    bool probed = false;
};

struct StoryRuntime {
    int event = -1;
    int phase = 0;
    int option = 0;
    int optionA = 0;
    int optionB = 0;
    // Белый шум
    std::vector<StoryContact> contacts;
    int probesLeft = 0;
    bool noiseHeard = false;
    int trueFound = 0;
    int falseFound = 0;
    int whiteSignal = 0;
    // Стражи
    std::vector<int> tones;
    std::vector<int> input;
    int toneErrors = 0;
    int guardian = 0;
    bool guardianSolved = false;
    // «Каллисто»
    int flight = -1;
    int approach = 0;
    int address = -1;
    // Песня в глубинах
    int songLayer = 0;
    int songAnswered = -1;
    bool songEnded = false;
    // Кольца Нерея
    std::vector<StoryRingArc> arcs;
    int ringProbes = 2;
    int ringArc = -1;
    int ringCycles = 0;
    int ringRisk = 10;
    int ringHaul = 0;
    int ringIce = 0;
    bool ringOver = false;
    bool ringStorm = false;
    // Слепой прыжок
    int jumpSupports[3] = {0, 0, 0};
    int jumpMethod = 0;  // 0 карта, 1 слух, 2 наугад
    int jumpDirection = 0;
    // Совет
    std::vector<int> agenda;
    int agendaPos = 0;
    // Кузня
    int forgeCrafted = 0;
    // Пробуждение света
    int finaleCarrier = -1;
    std::vector<int> finaleTones;
    std::vector<int> finaleInput;
    bool finaleTuned = false;
    // Общий тост/сообщение под экраном события
    std::string message;
    Color messageColor = pal::Cyan;
    float messageTime = 0.0f;
};

}  // namespace triton
