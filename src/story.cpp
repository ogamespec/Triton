#include "story.h"

#include "events.h"
#include "events/story_white_noise.h"
#include "events/story_asteroid_belt.h"
#include "events/story_guardians.h"
#include "events/story_callisto.h"
#include "events/story_dancing_moons.h"
#include "events/story_great_ebb.h"
#include "events/story_song_in_depths.h"
#include "events/story_quarantine.h"
#include "events/story_council.h"
#include "events/story_nerey_rings.h"
#include "events/story_blind_jump.h"
#include "events/story_glass_garden.h"
#include "events/story_ash_forge.h"
#include "events/story_silent_colony.h"
#include "events/story_awakening.h"
#include "save.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace triton {

namespace {

constexpr int SECONDS_PER_DAY = 24 * 3600;

std::vector<std::string> splitText(const std::string& text, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

long long toNumber(const std::string& s, long long fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (end == s.c_str()) return fallback;
    return v;
}

unsigned long long toUNumber(const std::string& s, unsigned long long fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if (end == s.c_str()) return fallback;
    return v;
}

std::vector<int> parseNumberList(const std::string& s) {
    std::vector<int> out;
    for (const std::string& part : splitText(s, ',')) out.push_back(static_cast<int>(toNumber(part, 0)));
    return out;
}

std::vector<long long> parseLongList(const std::string& s) {
    std::vector<long long> out;
    for (const std::string& part : splitText(s, ',')) out.push_back(toNumber(part, 0));
    return out;
}

std::string joinNumbers(const int* values, int count) {
    std::string out;
    for (int i = 0; i < count; ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(values[i]);
    }
    return out;
}

// Localized copies of the event text tables, rebuilt when the language changes.
template <typename Container, typename Localizer>
const Container& localized(const Container& base, Container& cache, unsigned& cacheRevision, Localizer localize) {
    const unsigned revision = i18nRevision();
    if (cacheRevision != revision) {
        cache = base;
        for (auto& entry : cache) localize(entry);
        cacheRevision = revision;
    }
    return cache;
}

std::string clockText(int secondsOfDay) {
    const int sec = ((secondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return fmt("%02d:%02d", sec / 3600, (sec / 60) % 60);
}

struct StoryNoteDef {
    const char* title;
    const char* text;
};

const StoryNoteDef kStoryNotes[STORY_NOTE_COUNT] = {
    {"Окно сканера", "Шум складывается в окно на несколько минут. Сканер не лжёт — он просто не говорит, что видит."},
    {"Шрапнель пояса", "Залп приходит по разметке сонара. Один ход — чтобы уйти с отмеченной области 2×2."},
    {"Мелодия Стражей", "Немой и Поющий отвечают дугами тонов. Повтори — и реликт услышит."},
    {"Последний полёт", "Курс, борт, голос. Последние сорок часов «Каллисто» оборвались на «пробуждении света»."},
    {"Лунное течение", "Толчок каждые четыре хода; направление меняется по часовой стрелке. Якорные клетки держат."},
    {"Великий отлив", "Сорок ходов до возврата воды. Сухие залы дают воздух и лучшую добычу."},
    {"Песня в глубинах", "Четыре слоя сигнала: шум, голоса, имена, зов. Чем глубже слушаешь — тем громче он в голове."},
    {"Карантинный протокол", "Созвучие 4+ — и станция начинает слышать Хор в вентиляции."},
    {"Заседание штаба", "Капитан Торрес ведёт совет. Каждое решение — цена сейчас и следствие потом."},
    {"Кольца Нерея", "Три дуги, две пробы и растущий риск шторма. Жадность — главный враг."},
    {"Карта рукава", "Иней, Вулканар, Молчание. Слепой прыжок открыл три направления."},
    {"Тишина во льду", "Шум будит спящее. Шкала «Треск» решает, что проснётся."},
    {"Пепельная кузня", "Арсенал всё ещё штампует детали. Вопрос — для кого."},
    {"Ни одного сигнала", "Колония научилась не шуметь. Свет будит её — и охрану."},
    {"Пробуждение света", "Ретранслятор Люциды всё ещё ждёт, кто ответит."},
    {"Дети Крика", "Кит и Червь — оба порождения Крика. Совет выслушал обоих."},
};

}  // namespace

const std::vector<StoryEventDef>& storyEventDefs() {
    // --- Story event registry ------------------------------------------
    // One line per event; the definitions live in src/events/story_<id>.
    // Add an event: create its story_<id>.h/.cpp pair, include the header
    // above and add the factory call below (and a case in story_logic.cpp
    // / story_ui.cpp if it has its own screen).
    static const std::vector<StoryEventDef> base = {
        storyWhiteNoiseDef(),
        storyAsteroidBeltDef(),
        storyGuardiansDef(),
        storyCallistoDef(),
        storyDancingMoonsDef(),
        storyGreatEbbDef(),
        storySongInDepthsDef(),
        storyQuarantineDef(),
        storyCouncilDef(),
        storyNereyRingsDef(),
        storyBlindJumpDef(),
        storyGlassGardenDef(),
        storyAshForgeDef(),
        storySilentColonyDef(),
        storyAwakeningDef(),
    };
    static std::vector<StoryEventDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](StoryEventDef& d) {
        d.name = tr(d.name);
        d.subtitle = tr(d.subtitle);
        d.world = tr(d.world);
        d.desc = tr(d.desc);
        d.rules = tr(d.rules);
        d.reward = tr(d.reward);
    });
}

const char* storyModuleName(int id) {
    static const char* names[STORY_MODULE_COUNT] = {
        "ОСКОЛОЧНАЯ ПЛИТА", "ТИХИЙ БУР", "ЛУННЫЙ РЕЗЕЦ", "СТЕКЛЯННЫЙ КОЛПАК", "АВАРИЙНЫЙ МАЯК «КАЛЛИСТО»",
    };
    if (id < 0 || id >= STORY_MODULE_COUNT) return "?";
    return trc(names[id]);
}

std::string storyModuleDesc(int id) {
    static const char* descs[STORY_MODULE_COUNT] = {
        "Щит 25 в начале следующего событийного погружения.",
        "Одно разрушение стены или льда без шума.",
        "Открывает один приливный свод без траты Прилива.",
        "Блокирует один «шёпот» или приступ страха.",
        "Подсвечивает воздушные карманы и ближайший выход в начале событийного погружения.",
    };
    if (id < 0 || id >= STORY_MODULE_COUNT) return {};
    return tr(descs[id]);
}

const char* storyRelicName(int id) {
    static const char* names[STORY_RELIC_COUNT] = {
        "ПОЮЩИЙ КРИСТАЛЛ", "ТИХИЙ ЛУЧ", "ВЕНЕЦ ЛЮЦИДЫ", "МАЯК РУКАВА", "ПЕПЕЛЬНЫЙ ГРЕБЕНЬ",
    };
    if (id < 0 || id >= STORY_RELIC_COUNT) return "?";
    return trc(names[id]);
}

std::string storyRelicDesc(int id) {
    static const char* descs[STORY_RELIC_COUNT] = {
        "Реликвия слоя «Зов». Хранится в витрине «Экспедиции».",
        "Тишина, переданная в Хор. Финальная ветка «Тишина».",
        "Новый голос Хору. Финальная ветка «Ответ».",
        "Открытая Бездна. Финальная ветка «Дверь».",
        "Запретный рецепт Пепельной кузни.",
    };
    if (id < 0 || id >= STORY_RELIC_COUNT) return {};
    return tr(descs[id]);
}

std::string storyNoteTitle(int index) {
    if (index < 0 || index >= STORY_NOTE_COUNT) return {};
    return tr(kStoryNotes[index].title);
}

std::string storyNoteText(int index) {
    if (index < 0 || index >= STORY_NOTE_COUNT) return {};
    return tr(kStoryNotes[index].text);
}

// ---------------------------------------------------------------------------
// Persistent state helpers
// ---------------------------------------------------------------------------

bool storyHas(const StoryState& s, StoryFlag flag) {
    const int bit = static_cast<int>(flag);
    if (bit < 0 || bit >= STORY_FLAG_BITS) return false;
    return (s.flags & (1ULL << bit)) != 0;
}

void storySet(StoryState& s, StoryFlag flag, bool value) {
    const int bit = static_cast<int>(flag);
    if (bit < 0 || bit >= STORY_FLAG_BITS) return;
    if (value) s.flags |= (1ULL << bit);
    else s.flags &= ~(1ULL << bit);
}

int storyJournalCount(const StoryState& s) {
    int n = 0;
    for (int i = 0; i < 3; ++i)
        if (s.journalMask & (1 << i)) ++n;
    return n;
}

int storyRelicCount(const StoryState& s) {
    int n = 0;
    for (int i = 0; i < STORY_RELIC_COUNT; ++i) n += s.relics[static_cast<size_t>(i)] ? 1 : 0;
    return n;
}

int storyNoteCount(const StoryState& s) {
    int n = 0;
    for (int i = 0; i < STORY_NOTE_COUNT; ++i)
        if (s.notesMask & (1u << i)) ++n;
    return n;
}

int storyModuleCount(const StoryState& s, int moduleId) {
    if (moduleId < 0 || moduleId >= STORY_MODULE_COUNT) return 0;
    return s.modules[static_cast<size_t>(moduleId)];
}

void storyNormalize(StoryState& s) {
    s.signal = clampInt(s.signal, 0, 5);
    s.consonance = clampInt(s.consonance, 0, 5);
    s.tide = clampInt(s.tide, 0, 3);
    s.keys = clampInt(s.keys, 0, 2);
    s.journalMask &= 7;
    s.ceramics = std::max(0, s.ceramics);
    s.ice = std::max(0, s.ice);
    s.hearts = std::max(0, s.hearts);
    s.antidotes = std::max(0, s.antidotes);
    for (int& m : s.modules) m = clampInt(m, 0, 3);
    for (int& r : s.relics) r = r ? 1 : 0;
    s.notesMask &= (1u << STORY_NOTE_COUNT) - 1u;
    for (int& c : s.completions) c = std::max(0, c);
    s.guardianMask &= 3;
    for (int& m : s.guardianMethod) m = clampInt(m, 0, 3);
    s.callistoFlights &= 7;
    s.councilRuns = std::max(0, s.councilRuns);
    s.endingsMask &= 7;
    s.colonyChoice = clampInt(s.colonyChoice, 0, 3);
    s.gardenChoice = clampInt(s.gardenChoice, 0, 2);
    s.forgeCrafted = std::max(0, s.forgeCrafted);
    if (s.carrierRaisedAt < 0) s.carrierRaisedAt = 0;
    if (storyHas(s, StoryFlag::CarrierReady)) storySet(s, StoryFlag::CarrierFound, true);
}

std::string storySerialize(const StoryState& s) {
    std::string out = "v1";
    auto add = [&](const char* key, long long value) {
        out.push_back(';');
        out += key;
        out.push_back('=');
        out += std::to_string(value);
    };
    add("signal", s.signal);
    add("cons", s.consonance);
    add("tide", s.tide);
    add("keys", s.keys);
    add("journal", s.journalMask);
    add("cer", s.ceramics);
    add("ice", s.ice);
    add("heart", s.hearts);
    add("anti", s.antidotes);
    add("mod", 0);  // replaced below
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.modules.data(), STORY_MODULE_COUNT);
    add("rel", 0);
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.relics.data(), STORY_RELIC_COUNT);
    add("notes", static_cast<long long>(s.notesMask));
    add("flags", 0);
    out.resize(out.size() - 2);
    out += "=" + std::to_string(s.flags);
    add("gm", s.guardianMask);
    add("gmet", 0);
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.guardianMethod.data(), 2);
    add("comp", 0);
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.completions.data(), STORY_EVENT_COUNT);
    add("last", 0);
    out.resize(out.size() - 2);
    out.push_back('=');
    for (int i = 0; i < STORY_EVENT_COUNT; ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(s.lastEnded[static_cast<size_t>(i)]);
    }
    add("flights", s.callistoFlights);
    add("council", s.councilRuns);
    add("endings", s.endingsMask);
    add("colony", s.colonyChoice);
    add("garden", s.gardenChoice);
    add("forge", s.forgeCrafted);
    add("raise", s.carrierRaisedAt);
    return out;
}

bool storyDeserialize(const std::string& text, StoryState& out) {
    if (text.empty()) return false;
    StoryState s;
    bool sawAnything = false;
    for (const std::string& part : splitText(text, ';')) {
        if (part.empty()) continue;
        if (part == "v1") {
            sawAnything = true;
            continue;
        }
        const size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = part.substr(0, eq);
        const std::string val = part.substr(eq + 1);
        sawAnything = true;
        if (key == "signal") s.signal = static_cast<int>(toNumber(val));
        else if (key == "cons") s.consonance = static_cast<int>(toNumber(val));
        else if (key == "tide") s.tide = static_cast<int>(toNumber(val));
        else if (key == "keys") s.keys = static_cast<int>(toNumber(val));
        else if (key == "journal") s.journalMask = static_cast<int>(toNumber(val));
        else if (key == "cer") s.ceramics = static_cast<int>(toNumber(val));
        else if (key == "ice") s.ice = static_cast<int>(toNumber(val));
        else if (key == "heart") s.hearts = static_cast<int>(toNumber(val));
        else if (key == "anti") s.antidotes = static_cast<int>(toNumber(val));
        else if (key == "mod") {
            auto v = parseNumberList(val);
            for (int i = 0; i < STORY_MODULE_COUNT && i < static_cast<int>(v.size()); ++i)
                s.modules[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "rel") {
            auto v = parseNumberList(val);
            for (int i = 0; i < STORY_RELIC_COUNT && i < static_cast<int>(v.size()); ++i)
                s.relics[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "notes") s.notesMask = static_cast<unsigned int>(toUNumber(val));
        else if (key == "flags") s.flags = toUNumber(val);
        else if (key == "gm") s.guardianMask = static_cast<int>(toNumber(val));
        else if (key == "gmet") {
            auto v = parseNumberList(val);
            for (int i = 0; i < 2 && i < static_cast<int>(v.size()); ++i)
                s.guardianMethod[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "comp") {
            auto v = parseNumberList(val);
            for (int i = 0; i < STORY_EVENT_COUNT && i < static_cast<int>(v.size()); ++i)
                s.completions[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "last") {
            auto v = parseLongList(val);
            for (int i = 0; i < STORY_EVENT_COUNT && i < static_cast<int>(v.size()); ++i)
                s.lastEnded[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "flights") s.callistoFlights = static_cast<int>(toNumber(val));
        else if (key == "council") s.councilRuns = static_cast<int>(toNumber(val));
        else if (key == "endings") s.endingsMask = static_cast<int>(toNumber(val));
        else if (key == "colony") s.colonyChoice = static_cast<int>(toNumber(val));
        else if (key == "garden") s.gardenChoice = static_cast<int>(toNumber(val));
        else if (key == "forge") s.forgeCrafted = static_cast<int>(toNumber(val));
        else if (key == "raise") s.carrierRaisedAt = static_cast<int>(toNumber(val));
    }
    if (!sawAnything) return false;
    storyNormalize(s);
    out = s;
    return true;
}

// ---------------------------------------------------------------------------
// Availability
// ---------------------------------------------------------------------------

bool storyEventUnlocked(const StoryState& s, const Profile& profile, int eventIndex) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return false;
    const int endings = endingsUnlockedCount(profile);
    const int lore = loreUnlockedCount(profile);
    switch (eventIndex) {
        case 0: return lore >= 1;
        case 1: return s.signal >= 1;
        case 2:
            if (endings < 1 || s.signal < 2) return false;
            if ((s.guardianMask & 3) == 3) return false;
            if ((s.guardianMask & 1) == 0) return true;
            return s.keys >= 1 && s.journalMask != 0;
        case 3: return s.keys >= 1 && s.signal >= 3 && s.journalMask != 7;
        case 4: return endings >= 1;
        case 5: return endings >= 1;
        case 6: return lore >= 1;
        case 7: return s.consonance >= 4;
        case 8: return endings >= 1;
        case 9: return endings >= 1;
        case 10:
            return s.keys >= 1 && storyJournalCount(s) >= 1 && s.signal >= 4 &&
                   storyHas(s, StoryFlag::CarrierReady);
        case 11:
        case 12:
        case 13: return storyHas(s, StoryFlag::MapKnown);
        case 14:
            return s.signal >= 5 && s.keys >= 2 && storyJournalCount(s) >= 3 && storyHas(s, StoryFlag::MapKnown);
        default: break;
    }
    return false;
}

std::string storyEventLockReason(const StoryState& s, const Profile& profile, int eventIndex) {
    if (storyEventUnlocked(s, profile, eventIndex)) return {};
    const int endings = endingsUnlockedCount(profile);
    const int lore = loreUnlockedCount(profile);
    switch (eventIndex) {
        case 0: return tr("НУЖНА ХОТЯ БЫ ОДНА ОТКРЫТАЯ ХРОНИКА");
        case 1: return tr("НУЖЕН СИГНАЛ 1+");
        case 2: {
            if (endings < 1) return tr("НУЖНА ХОТЯ БЫ ОДНА КОНЦОВКА");
            if (s.signal < 2) return tr("НУЖЕН СИГНАЛ 2+");
            if ((s.guardianMask & 3) == 3) return tr("ОБА СТРАЖА УЖЕ ОТВЕТИЛИ");
            return tr("ВТОРОЙ СТРАЖ ЖДЁТ НАЧАЛА ИСТОРИИ «КАЛЛИСТО»");
        }
        case 3: {
            if (s.keys < 1) return tr("НУЖЕН КЛЮЧ СТРАЖА");
            if (s.signal < 3) return tr("НУЖЕН СИГНАЛ 3+");
            return tr("ЖУРНАЛ «КАЛЛИСТО» УЖЕ СОБРАН");
        }
        case 4:
        case 5:
        case 8:
        case 9: return tr("НУЖНА ХОТЯ БЫ ОДНА КОНЦОВКА");
        case 6: return tr("НУЖНА ОТКРЫТАЯ ХРОНИКА");
        case 7: return tr("ТРЕВОГА ТОЛЬКО ПРИ СОЗВУЧИИ 4+");
        case 10: {
            if (s.keys < 1) return tr("НУЖЕН КЛЮЧ СТРАЖА");
            if (storyJournalCount(s) < 1) return tr("НУЖНА ХОТЯ БЫ ОДНА ЧАСТЬ ЖУРНАЛА «КАЛЛИСТО»");
            if (s.signal < 4) return tr("НУЖЕН СИГНАЛ 4+");
            if (!storyHas(s, StoryFlag::CarrierReady))
                return tr("НУЖЕН ГОТОВЫЙ КОВЧЕГ «И'ХАРАН» — ОТКРОЙТЕ ВЕРФЬ [F]");
            return tr("НЕДОСТУПНО");
        }
        case 11:
        case 12:
        case 13: return tr("НУЖНА КАРТА РУКАВА — СОВЕРШИТЕ СЛЕПОЙ ПРЫЖОК");
        case 14: {
            if (s.signal < 5) return tr("НУЖЕН СИГНАЛ 5");
            if (s.keys < 2) return tr("НУЖНЫ ОБА КЛЮЧА СТРАЖЕЙ");
            if (storyJournalCount(s) < 3) return tr("НУЖЕН ВЕСЬ ЖУРНАЛ «КАЛЛИСТО» — 3 ЧАСТИ");
            if (!storyHas(s, StoryFlag::MapKnown)) return tr("НУЖНА КАРТА РУКАВА");
            return tr("НЕДОСТУПНО");
        }
        default: break;
    }
    return tr("НЕДОСТУПНО");
}

std::vector<int> storyUnlockedEventIndices(const Profile& profile) {
    std::vector<int> out;
    for (int i = 0; i < STORY_EVENT_COUNT; ++i)
        if (storyEventUnlocked(profile.story, profile, i)) out.push_back(i);
    return out;
}

int storyTravelFee(int eventIndex) {
    switch (eventIndex) {
        case 11: return STORY_TRAVEL_FEE;
        case 12: return STORY_TRAVEL_FEE;
        case 13: return STORY_TRAVEL_FEE;
        case 14: return STORY_TRAVEL_FEE * 2;
        default: return 0;
    }
}

int storyCooldownLeft(const StoryState& s, int eventIndex, std::time_t now) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return 0;
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (d.daily || d.cooldownSeconds <= 0) return 0;
    const long long last = s.lastEnded[static_cast<size_t>(eventIndex)];
    if (last <= 0) return 0;
    const long long ready = last + d.cooldownSeconds;
    if (static_cast<long long>(now) >= ready) return 0;
    return clampInt(static_cast<int>(ready - static_cast<long long>(now)), 0, d.cooldownSeconds);
}

bool storyDailyWindowOpen(int eventIndex, std::time_t now) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return false;
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (!d.daily) return true;
    const int sec = localSecondsOfDayAt(now);
    const int start = ((d.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return (sec - start + SECONDS_PER_DAY) % SECONDS_PER_DAY < d.durationSeconds;
}

int storyDailySecondsLeft(int eventIndex, std::time_t now) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return 0;
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (!d.daily || !storyDailyWindowOpen(eventIndex, now)) return 0;
    const int sec = localSecondsOfDayAt(now);
    const int start = ((d.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return std::max(0, d.durationSeconds - (sec - start + SECONDS_PER_DAY) % SECONDS_PER_DAY);
}

namespace {

std::string clockFromSeconds(long long seconds) {
    const long long sec = std::max<long long>(0, seconds);
    if (sec >= 86400) return fmt("%lld ДН.", (sec + 86399) / 86400);
    return fmt("%02lld:%02lld:%02lld", sec / 3600, (sec / 60) % 60, sec % 60);
}

// Orbital exits consume one Nerey ice; the daily ocean dives do not.
int storyIceCost(int eventIndex) {
    switch (eventIndex) {
        case 1:
        case 2:
        case 3:
        case 9: return 1;
        default: return 0;
    }
}

}  // namespace

std::string storyEventStatusText(const StoryState& s, const Profile& profile, int eventIndex, std::time_t now,
                                 Color& color) {
    if (!storyEventUnlocked(s, profile, eventIndex)) {
        color = pal::TextMuted;
        return tr("ЗАКРЫТО");
    }
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (d.daily && !storyDailyWindowOpen(eventIndex, now)) {
        color = pal::TextDim;
        return fmt("ОКНО %s–%s", clockText(d.startSecondsOfDay).c_str(),
                   clockText(d.startSecondsOfDay + d.durationSeconds).c_str());
    }
    const int cd = storyCooldownLeft(s, eventIndex, now);
    if (cd > 0) {
        color = pal::Amber;
        return fmt("ПЕРЕЗАРЯДКА %s", clockFromSeconds(cd).c_str());
    }
    if (eventIndex == 9 && s.ice < 1) {
        color = pal::CyanBright;
        return tr("АВАНС: ВЫЛЕТ БЕСПЛАТНЫЙ");
    }
    const int iceCost = storyEventIceCostFor(s, eventIndex);
    if (iceCost > 0 && s.ice < iceCost) {
        color = pal::Amber;
        return fmt("НУЖЕН ЛЁД НЕРЕЯ: %d", iceCost);
    }
    const int fee = storyTravelFee(eventIndex);
    if (fee > 0 && profile.bank < fee) {
        color = pal::Amber;
        return fmt("НУЖНО %d ТРИТИЯ НА РЕЙС", fee);
    }
    if (eventIndex == 7 && s.consonance >= 4) {
        color = pal::Magenta;
        return tr("ТРЕВОГА АКТИВНА");
    }
    color = pal::Green;
    return tr("ГОТОВО");
}

int storyEventIceCost(int eventIndex) { return storyIceCost(eventIndex); }

int storyEventIceCostFor(const StoryState& s, int eventIndex) {
    if (eventIndex == 9 && s.ice < 1) return 0;
    return storyIceCost(eventIndex);
}

bool storyEventReady(const StoryState& s, const Profile& profile, int eventIndex, std::time_t now,
                     std::string* reason) {
    auto fail = [&](const std::string& why) {
        if (reason) *reason = why;
        return false;
    };
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return fail(tr("НЕДОСТУПНО"));
    if (!storyEventUnlocked(s, profile, eventIndex)) return fail(storyEventLockReason(s, profile, eventIndex));
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (d.daily && !storyDailyWindowOpen(eventIndex, now)) {
        return fail(fmt("ОКНО %s–%s ПО МЕСТНОМУ ВРЕМЕНИ", clockText(d.startSecondsOfDay).c_str(),
                        clockText(d.startSecondsOfDay + d.durationSeconds).c_str()));
    }
    const int cd = storyCooldownLeft(s, eventIndex, now);
    if (cd > 0) return fail(fmt("ПЕРЕЗАРЯДКА %s", clockFromSeconds(cd).c_str()));
    const int iceCost = storyEventIceCostFor(s, eventIndex);
    if (iceCost > 0 && s.ice < iceCost) {
        return fail(fmt("НУЖЕН ЛЁД НЕРЕЯ: %d ШТ. (НА СКЛАДЕ %d)", iceCost, s.ice));
    }
    const int fee = storyTravelFee(eventIndex);
    if (fee > 0 && profile.bank < fee) {
        return fail(fmt("НУЖНО %d ТРИТИЯ НА РЕЙС (НА СКЛАДЕ %d)", fee, profile.bank));
    }
    if (reason) reason->clear();
    return true;
}

int storyDiveEventFor(int eventIndex) {
    switch (eventIndex) {
        case 1:
        case 2:
        case 3:
        case 4:
        case 5:
        case 7:
        case 11:
        case 13: return eventIndex;
        default: return -1;
    }
}

int storyDiveBiome(int eventIndex) {
    switch (eventIndex) {
        case 0: return 3;   // сканер: руины
        case 1: return 3;   // пояс: обломки
        case 2: return 7;   // стражи: последний ковчег
        case 3: return 7;
        case 4: return 4;   // приливный пояс
        case 5: return 4;   // великий отлив
        case 6: return 5;   // песня: коралловый риф
        case 7: return 2;   // карантин: ковчег-семя (станция)
        case 8: return 0;
        case 9: return 4;
        case 10: return 3;
        case 11: return 3;  // Иней: кристальный ковчег
        case 12: return 1;  // Вулканар: вулканические оазисы
        case 13: return 6;  // Молчание: сердце аномалии
        case 14: return 6;
        default: return 0;
    }
}

int storyDiveSector(int eventIndex) {
    switch (eventIndex) {
        case 1: return 4;
        case 2: return 8;
        case 3: return 8;
        case 4: return 5;
        case 5: return 5;
        case 7: return 3;
        case 11: return 4;
        case 13: return 7;
        default: return 3;
    }
}

std::string storyDiveGoalText(int eventIndex) {
    switch (eventIndex) {
        case 1: return tr("Соберите минимум три керамические жилы и дойдите до шлюза.");
        case 2: return tr("Одолейте двух варденов и вынесите ключ из глыбы Стража.");
        case 3: return tr("Выполните задачу вылета и вернитесь к разлому.");
        case 4: return tr("Активируйте лунные желоба в их фазы и дойдите до разлома.");
        case 5: return tr("Вынесите добычу до возврата прилива и дойдите до разлома.");
        case 7: return tr("Погасите три поющих узла и дойдите до разлома.");
        case 11: return tr("Найдите три замёрзших голоса и дойдите до разлома.");
        case 13: return tr("Включите узел питания, найдите выход и решите судьбу колонии.");
        default: return tr("Дойдите до разлома.");
    }
}

// ---------------------------------------------------------------------------
// Council «Каллисто-II» agenda
// ---------------------------------------------------------------------------

int storyCouncilOptionCount(int item) {
    switch (item) {
        case 0: return 3;
        case 1: return 4;
        case 2: return 2;
        case 3: return 2;
        case 4: return 3;
        case 5: return 3;
        case 6: return 1;
        case 7: return 3;
        default: return 0;
    }
}

std::string storyCouncilTitle(int item) {
    static const char* titles[8] = {
        "ОРАНЖЕРЕЯ И ВОЗДУХ",
        "СУДЬБА ЖУРНАЛА «КАЛЛИСТО»",
        "ХОЛОД В ВЕНТИЛЯЦИИ",
        "КЕРАМИЧЕСКАЯ ЗАПЛАТА",
        "ОБРАЗЕЦ КИТА",
        "ОБРАЗЕЦ ЧЕРВЯ",
        "ДЕТИ КРИКА",
        "БЕЖЕНЕЦ",
    };
    if (item < 0 || item >= 8) return {};
    return tr(titles[item]);
}

std::string storyCouncilBody(int item) {
    static const char* bodies[8] = {
        "Капитан Торрес просит закрыть контур оранжереи: станции нужен воздух.",
        "Каждая часть журнала — рычаг. Кому доверить данные экспедиции?",
        "Созвучие 2+: вентиляция начинает петь. Совет требует решения.",
        "Три керамики закроют прореху в своде станции.",
        "Некротический кит из Великого отлива ждёт решения Совета.",
        "Образец Абиссального Червя можно изучить, продать или переплавить.",
        "Кит и Червь — оба порождения Крика. Совет слушает обоих.",
        "Из колонии «Молчание» вышел беженец. Что с ним делать?",
    };
    if (item < 0 || item >= 8) return {};
    return tr(bodies[item]);
}

std::string storyCouncilOptionLabel(int item, int opt) {
    static const char* labels[8][4] = {
        {"15 ТРИТИЯ", "2 КЕРАМИКИ", "ОТКАЗ", ""},
        {"СТАНЦИИ", "КОМПАНИИ", "СТРАЖАМ", "СЕБЕ"},
        {"1 ЛЁД", "ОТЛОЖИТЬ", "", ""},
        {"РЕМОНТ", "ПРОДАТЬ КОМПАНИИ", "", ""},
        {"ЛАБОРАТОРИИ", "КОМПАНИИ", "КУЗНЕ", ""},
        {"ЛАБОРАТОРИИ", "КОМПАНИИ", "КУЗНЕ", ""},
        {"ВЫСЛУШАТЬ ОБОИХ", "", "", ""},
        {"ПРИЮТИТЬ", "ВЫДАТЬ КОМПАНИИ", "КАРАНТИН", ""},
    };
    if (item < 0 || item >= 8 || opt < 0 || opt >= 4) return {};
    if (!labels[item][opt][0]) return {};
    return tr(labels[item][opt]);
}

std::string storyCouncilOptionDesc(int item, int opt) {
    static const char* descs[8][4] = {
        {"Целостность станции +5%.", "Целостность станции +5%.", "Целостность станции −3%.", ""},
        {"Целостность станции +3%, флаг финала.", "+20 трития на склад.", "+1 Созвучие.", "Флаг финала."},
        {"Созвучие −1.", "Целостность станции −4%.", "", ""},
        {"Целостность станции +8%.", "+18 трития на склад.", "", ""},
        {"Полевая запись и флаг финала.", "+25 трития на склад.", "+2 Керамики.", ""},
        {"Полевая запись и флаг финала.", "+20 трития на склад.", "+1 Лёд Нерея.", ""},
        {"Полевая запись «Дети Крика» и флаг финала.", "", "", ""},
        {"Флаг финала, целостность станции −2%.", "+15 трития на склад.", "Флаг финала.", ""},
    };
    if (item < 0 || item >= 8 || opt < 0 || opt >= 4) return {};
    if (!descs[item][opt][0]) return {};
    return tr(descs[item][opt]);
}

void storyBuildCouncilAgenda(const StoryState& s, const Profile& profile, std::vector<int>& out) {
    (void)profile;
    out.clear();
    auto has = [&](std::initializer_list<StoryFlag> flags) {
        for (StoryFlag f : flags)
            if (storyHas(s, f)) return true;
        return false;
    };
    out.push_back(0);
    auto tryAdd = [&](int id, bool cond) {
        if (!cond || static_cast<int>(out.size()) >= 3) return;
        for (int existing : out)
            if (existing == id) return;
        out.push_back(id);
    };
    const bool journalDecided =
        has({StoryFlag::JournalStation, StoryFlag::JournalCompany, StoryFlag::JournalGuardians, StoryFlag::JournalSelf});
    const bool whaleDecided =
        has({StoryFlag::CouncilWhaleLab, StoryFlag::CouncilWhaleCompany, StoryFlag::CouncilWhaleForge});
    const bool wormDecided =
        has({StoryFlag::CouncilWormLab, StoryFlag::CouncilWormCompany, StoryFlag::CouncilWormForge});
    const bool childrenDecided = storyHas(s, StoryFlag::ChildrenOfCry);
    const bool refugeeDecided = has({StoryFlag::CouncilRefugeeSheltered, StoryFlag::CouncilRefugeeCompany,
                                     StoryFlag::CouncilRefugeeQuarantined});
    const bool colonyVisited = s.colonyChoice != 0 || storyHas(s, StoryFlag::ColonyWoken) ||
                               storyHas(s, StoryFlag::ColonyReactor) || storyHas(s, StoryFlag::ColonySilence);

    tryAdd(1, s.journalMask != 0 && !journalDecided);
    tryAdd(6, storyHas(s, StoryFlag::WhaleSample) && storyHas(s, StoryFlag::WormSample) && !childrenDecided);
    tryAdd(4, storyHas(s, StoryFlag::WhaleSample) && !whaleDecided);
    tryAdd(5, storyHas(s, StoryFlag::WormSample) && !wormDecided);
    tryAdd(7, colonyVisited && !refugeeDecided);
    tryAdd(2, s.consonance >= 2);
    tryAdd(3, true);
    tryAdd(2, true);
}

}  // namespace triton
