#include "debug.h"

#include "app.h"
#include "data.h"
#include "events.h"
#include "level.h"
#include "save.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

namespace triton {

// ---------------------------------------------------------------------------
// Diagnostic ring buffer
// ---------------------------------------------------------------------------

namespace {

constexpr size_t kDebugLogLimit = 2000;

}  // namespace

DebugLog& DebugLog::get() {
    static DebugLog instance;
    return instance;
}

Color DebugLog::levelColor(DebugLevel level) {
    switch (level) {
        case DebugLevel::Trace: return pal::TextMuted;
        case DebugLevel::Info: return pal::Text;
        case DebugLevel::Success: return pal::Green;
        case DebugLevel::Warn: return pal::Amber;
        case DebugLevel::Error: return pal::Red;
        case DebugLevel::Game: return pal::Text;
    }
    return pal::Text;
}

const char* DebugLog::levelName(DebugLevel level) {
    switch (level) {
        case DebugLevel::Trace: return "TRACE";
        case DebugLevel::Info: return "INFO";
        case DebugLevel::Success: return "OK";
        case DebugLevel::Warn: return "WARN";
        case DebugLevel::Error: return "ERR";
        case DebugLevel::Game: return "GAME";
    }
    return "INFO";
}

void DebugLog::add(DebugLevel level, const std::string& text) {
    addColored(level, text, levelColor(level));
}

void DebugLog::addColored(DebugLevel level, const std::string& text, Color color) {
    DebugEntry entry;
    entry.time = dbgClock();
    entry.text = text;
    entry.level = level;
    entry.color = color;
    entries_.push_back(std::move(entry));
    while (entries_.size() > kDebugLogLimit) entries_.pop_front();
    ++revision_;
}

void DebugLog::clear() {
    entries_.clear();
    ++revision_;
}

double dbgClock() {
    return static_cast<double>(SDL_GetTicksNS()) / 1000000000.0;
}

void dbgLog(DebugLevel level, const char* format, ...) {
    va_list args;
    va_start(args, format);
    va_list copy;
    va_copy(copy, args);
    const int needed = std::vsnprintf(nullptr, 0, format, copy);
    va_end(copy);
    std::string text;
    if (needed > 0) {
        text.resize(static_cast<size_t>(needed) + 1);
        std::vsnprintf(text.data(), text.size(), format, args);
        text.resize(static_cast<size_t>(needed));
    }
    va_end(args);
    DebugLog::get().add(level, text);
}

void dbgGameLog(const std::string& text, Color color) {
    DebugLog::get().addColored(DebugLevel::Game, text, color);
}

// ---------------------------------------------------------------------------
// Console helpers
// ---------------------------------------------------------------------------

namespace {

std::string trimCopy(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> splitArgs(const std::string& line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        size_t start = i;
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        out.push_back(line.substr(start, i - start));
    }
    return out;
}

bool parseInteger(const std::string& s, long long& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0') return false;
    out = v;
    return true;
}

bool parseUnsigned(const std::string& s, uint64_t& out) {
    if (s.empty() || s[0] == '-') return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0') return false;
    out = static_cast<uint64_t>(v);
    return true;
}

bool parseToggleArg(const std::string& arg, bool& value) {
    if (arg.empty()) {
        value = !value;
        return true;
    }
    const std::string v = lowerCopy(arg);
    if (v == "on" || v == "1" || v == "true" || v == "yes") {
        value = true;
        return true;
    }
    if (v == "off" || v == "0" || v == "false" || v == "no") {
        value = false;
        return true;
    }
    return false;
}

std::string formatDebugTime(double t) {
    if (t < 0.0) t = 0.0;
    long long ms = static_cast<long long>(std::llround(t * 1000.0));
    const long long m = ms / 60000;
    ms %= 60000;
    const long long s = ms / 1000;
    ms %= 1000;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02lld:%02lld.%03lld", m, s, ms);
    return buf;
}

std::string formatDuration(long long seconds) {
    if (seconds <= 0) return "0s";
    const long long h = seconds / 3600;
    const long long m = (seconds % 3600) / 60;
    const long long s = seconds % 60;
    char buf[64];
    if (h > 0) std::snprintf(buf, sizeof(buf), "%lldh %02lldm %02llds", h, m, s);
    else if (m > 0) std::snprintf(buf, sizeof(buf), "%lldm %02llds", m, s);
    else std::snprintf(buf, sizeof(buf), "%llds", s);
    return buf;
}

const char* screenDebugName(Screen s) {
    switch (s) {
        case Screen::Menu: return "Menu";
        case Screen::Shuttle: return "Shuttle";
        case Screen::Hub: return "Hub";
        case Screen::Play: return "Play";
        case Screen::Archive: return "Archive";
        case Screen::Help: return "Help";
        case Screen::Summary: return "Summary";
        case Screen::Contracts: return "Contracts";
        case Screen::Abyssal: return "Abyssal";
        case Screen::Armory: return "Armory";
        case Screen::Artifacts: return "Artifacts";
    }
    return "?";
}

const char* overlayDebugName(Overlay o) {
    switch (o) {
        case Overlay::None: return "None";
        case Overlay::Pause: return "Pause";
        case Overlay::Map: return "Map";
        case Overlay::Lore: return "Lore";
        case Overlay::Choice: return "Choice";
    }
    return "?";
}

const char* modeDebugName(GameMode m) {
    switch (m) {
        case GameMode::Campaign: return "campaign";
        case GameMode::Abyss: return "abyss";
        case GameMode::LavaReefs: return "lava";
        case GameMode::CoreDefense: return "defense";
        case GameMode::Abyssal: return "abyssal";
        case GameMode::Story: return "story";
    }
    return "?";
}

void popUtf8Back(std::string& s) {
    if (s.empty()) return;
    size_t i = s.size() - 1;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    s.erase(i);
}

std::string flagsSummary(const App& app) {
    std::string s;
    auto add = [&](const std::string& flag) {
        if (!s.empty()) s += "  ";
        s += flag;
    };
    if (app.game.debugInfiniteItems) add("ITEMS:INF");
    if (app.game.debugGodMode) add("GOD");
    if (app.debugEventOverrideActive_) add("EVENT:FORCED");
    if (app.consoleScrollLines_ > 0) add("SCROLL-" + std::to_string(app.consoleScrollLines_));
    return s;
}

struct HelpEntry {
    const char* name;
    const char* usage;
    const char* description;
};

const HelpEntry kConsoleHelp[] = {
    {"help", "help [command]", "show this help or detail one command"},
    {"clear", "clear", "clear the console output"},
    {"wipe", "wipe", "erase all progress: profile, abyssal map and suspended dive"},
    {"state", "state", "dump screen, run, level and timing diagnostics"},
    {"fov", "fov", "print vision and visibility diagnostics"},
    {"items", "items [on|off]", "toggle infinite consumables (modules are not spent)"},
    {"touchui", "touchui [on|off]", "toggle the on-screen touch action bar (default: on for Android)"},
    {"god", "god [on|off]", "toggle invulnerability and no oxygen drain"},
    {"heal", "heal", "restore hull, energy and oxygen, clear statuses"},
    {"hp", "hp [n]", "set hull (default: maximum)"},
    {"energy", "energy [n]", "set energy (default: maximum)"},
    {"oxygen", "oxygen [n]", "set oxygen (default: maximum)"},
    {"give", "give <repair|cell|antidote|oxygen|all> [n]", "add consumables to the bay"},
    {"tritium", "tritium [n]", "add tritium: carried in a dive, station bank otherwise"},
    {"bank", "bank [n]", "add tritium to the station bank"},
    {"carry", "carry [n]", "add tritium to the current dive"},
    {"event", "event [list|id|all|force|off]", "list events, force one active now, or restore timing"},
    {"story", "story [list|unlock|open <n|id>]", "Story Mode diagnostics: list, unlock all gates, open an event"},
    {"reveal", "reveal", "reveal the whole sector map"},
    {"kill", "kill", "kill all enemies in the level"},
    {"sector", "sector [n]", "jump to a sector (campaign / abyss)"},
    {"seed", "seed [n]", "show the seeds or set the next run seed"},
};

// Console wrapping keeps leading indentation and runs of spaces (unlike
// Gfx::wrapText, which is tuned for prose paragraphs). Help columns and the
// level diagnostics rely on that.
std::vector<std::string> wrapConsoleText(Gfx& gfx, FontId font, int size, const std::string& text, float maxWidth) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t nl = text.find('\n', start);
        const std::string para = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (para.empty()) {
            lines.push_back("");
        } else if (gfx.textWidth(font, size, para) <= maxWidth) {
            // Fast path: the overwhelming majority of console lines fit as is.
            lines.push_back(para);
        } else {
            std::string indent;
            size_t k = 0;
            while (k < para.size() && (para[k] == ' ' || para[k] == '\t')) {
                indent.push_back(' ');
                ++k;
            }
            std::string cur;
            size_t i = 0;
            while (i < para.size()) {
                size_t j = i + 1;
                const unsigned char c = static_cast<unsigned char>(para[i]);
                if ((c & 0xE0) == 0xC0) j = i + 2;
                else if ((c & 0xF0) == 0xE0) j = i + 3;
                else if ((c & 0xF8) == 0xF0) j = i + 4;
                j = std::min(para.size(), j);
                const std::string chunk = para.substr(i, j - i);
                if (cur.empty()) {
                    cur = chunk;
                    i = j;
                    continue;
                }
                if (gfx.textWidth(font, size, cur + chunk) > maxWidth) {
                    const size_t br = cur.rfind(' ');
                    if (br != std::string::npos && br > indent.size()) {
                        std::string emit = cur.substr(0, br);
                        while (!emit.empty() && emit.back() == ' ') emit.pop_back();
                        if (!emit.empty()) lines.push_back(emit);
                        cur = indent + cur.substr(br + 1);
                        continue;  // retry the same chunk on the new line
                    }
                    if (cur == indent) {
                        // A single token wider than the whole panel: hard-break it.
                        cur += chunk;
                        i = j;
                        continue;
                    }
                    lines.push_back(cur);
                    cur = indent;
                    continue;  // retry the same chunk on the new line
                }
                cur += chunk;
                i = j;
            }
            while (!cur.empty() && cur.back() == ' ') cur.pop_back();
            if (!cur.empty() || lines.empty()) lines.push_back(cur);
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
        if (start == text.size()) {
            lines.push_back("");
            break;
        }
    }
    if (lines.empty()) lines.push_back("");
    return lines;
}

}  // namespace

// ---------------------------------------------------------------------------
// Console lifecycle and input
// ---------------------------------------------------------------------------

void App::openConsole() {
    if (consoleOpen_) return;
    consoleOpen_ = true;
    consoleInput_.clear();
    consoleHistoryPos_ = -1;
    consoleHistoryDraft_.clear();
    consoleScrollLines_ = 0;
    consoleSeenRevision_ = DebugLog::get().revision();
    if (!offscreen_ && window_) SDL_StartTextInput(window_);
}

void App::closeConsole() {
    if (!consoleOpen_) return;
    consoleOpen_ = false;
    consoleInput_.clear();
    consoleHistoryPos_ = -1;
    consoleHistoryDraft_.clear();
    consoleScrollLines_ = 0;
    if (!offscreen_ && window_) SDL_StopTextInput(window_);
}

void App::toggleConsole() {
    if (consoleOpen_) {
        closeConsole();
        return;
    }
    openConsole();
    // The key press that opened the console can still produce a text input
    // event for '`' or '~'; swallow input briefly so it does not leak into the
    // command line.
    consoleIgnoreTextUntil_ = SDL_GetTicksNS() + 100000000ULL;
}

void App::handleConsoleText(const std::string& text) {
    if (!consoleOpen_) return;
    constexpr size_t kMaxInput = 512;
    size_t i = 0;
    while (i < text.size() && consoleInput_.size() < kMaxInput) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len > text.size()) len = 1;
        if (consoleInput_.size() + len > kMaxInput) break;
        for (size_t k = 0; k < len; ++k) {
            const unsigned char ch = static_cast<unsigned char>(text[i + k]);
            if (ch == '\n' || ch == '\r' || ch == '\t') consoleInput_.push_back(' ');
            else if (ch >= 0x20) consoleInput_.push_back(static_cast<char>(ch));
        }
        i += len;
    }
}

void App::consoleScrollBy(int deltaLines) {
    // The upper bound depends on the wrapped line count, so it is resolved by
    // the renderer; here only the lower bound is known.
    consoleScrollLines_ = std::max(0, consoleScrollLines_ + deltaLines);
}

void App::submitConsole() {
    const std::string line = trimCopy(consoleInput_);
    consoleInput_.clear();
    consoleHistoryPos_ = -1;
    consoleHistoryDraft_.clear();
    consoleScrollLines_ = 0;
    if (line.empty()) return;
    if (consoleHistory_.empty() || consoleHistory_.back() != line) consoleHistory_.push_back(line);
    if (consoleHistory_.size() > 200) consoleHistory_.erase(consoleHistory_.begin());
    runConsoleCommand(line);
}

void App::handleConsoleKey(const SDL_Event& ev) {
    const SDL_KeyboardEvent& k = ev.key;
    const bool ctrl = (k.mod & SDL_KMOD_CTRL) != 0;
    if (ctrl && k.scancode == SDL_SCANCODE_V) {
        if (char* clip = SDL_GetClipboardText()) {
            handleConsoleText(clip);
            SDL_free(clip);
        }
        return;
    }
    if (ctrl && k.scancode == SDL_SCANCODE_L) {
        DebugLog::get().clear();
        consoleScrollLines_ = 0;
        consoleSeenRevision_ = DebugLog::get().revision();
        return;
    }
    auto historyMove = [&](int dir) {
        if (consoleHistory_.empty()) return;
        if (consoleHistoryPos_ < 0) {
            consoleHistoryDraft_ = consoleInput_;
            consoleHistoryPos_ = static_cast<int>(consoleHistory_.size());
        }
        const int pos = clampInt(consoleHistoryPos_ + dir, 0, static_cast<int>(consoleHistory_.size()));
        consoleHistoryPos_ = pos;
        if (pos == static_cast<int>(consoleHistory_.size())) consoleInput_ = consoleHistoryDraft_;
        else consoleInput_ = consoleHistory_[static_cast<size_t>(pos)];
    };
    switch (k.scancode) {
        case SDL_SCANCODE_ESCAPE:
            closeConsole();
            return;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
            if (!k.repeat) submitConsole();
            return;
        case SDL_SCANCODE_BACKSPACE:
            popUtf8Back(consoleInput_);
            return;
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_KP_8:
            historyMove(-1);
            return;
        case SDL_SCANCODE_DOWN:
        case SDL_SCANCODE_KP_2:
            historyMove(1);
            return;
        case SDL_SCANCODE_PAGEUP:
            consoleScrollBy(20);
            return;
        case SDL_SCANCODE_PAGEDOWN:
            consoleScrollBy(-20);
            return;
        case SDL_SCANCODE_HOME:
            consoleScrollBy(1000000);
            return;
        case SDL_SCANCODE_END:
            consoleScrollLines_ = 0;
            return;
        default:
            return;
    }
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

void App::runConsoleCommand(const std::string& raw) {
    const std::string line = trimCopy(raw);
    if (line.empty()) return;
    dbgLog(DebugLevel::Trace, "> %s", line.c_str());
    const std::vector<std::string> args = splitArgs(line);
    if (args.empty()) return;
    const std::string cmd = lowerCopy(args[0]);
    auto arg = [&](size_t i) -> std::string { return i < args.size() ? args[i] : std::string(); };
    auto requireDive = [&]() -> bool {
        if (!game.inRun || game.level.w <= 0) {
            dbgLog(DebugLevel::Error, "%s: no active dive", cmd.c_str());
            return false;
        }
        return true;
    };

    if (cmd == "help" || cmd == "?") {
        if (args.size() >= 2) {
            const HelpEntry* found = nullptr;
            for (const HelpEntry& h : kConsoleHelp) {
                if (lowerCopy(arg(1)) == h.name) found = &h;
            }
            if (!found) dbgLog(DebugLevel::Error, "help: unknown command '%s'", args[1].c_str());
            else dbgLog(DebugLevel::Info, "%s - %s", found->usage, found->description);
        } else {
            std::string out = "Commands (use 'help <command>' for details):";
            for (const HelpEntry& h : kConsoleHelp) {
                out += "\n  ";
                out += h.usage;
                out += " - ";
                out += h.description;
            }
            out += "\nKeys: ~ or Esc close, Enter run, Up/Down history, PgUp/PgDn scroll, wheel scroll, Ctrl+V paste, Ctrl+L clear.";
            out += "\nTritium targets the current dive while in Play and the station bank otherwise; numbers default to 50.";
            dbgLog(DebugLevel::Info, "%s", out.c_str());
        }
        return;
    }

    if (cmd == "clear" || cmd == "cls") {
        DebugLog::get().clear();
        consoleScrollLines_ = 0;
        consoleSeenRevision_ = DebugLog::get().revision();
        return;
    }

    if (cmd == "wipe") {
        const bool hadDive = game.inRun || savedRun_.valid;
        wipeProgress();
        dbgLog(DebugLevel::Success, "wipe: progress erased%s%s", hadDive ? ", active dive aborted" : "",
               options_.noSave ? " (--no-save: files untouched)" : "");
        return;
    }

    if (cmd == "state" || cmd == "status") {
        std::string out;
        char buf[640];
        std::snprintf(buf, sizeof(buf), "screen=%s overlay=%s time=%.1fs dt=%.2fms (%.0f fps)\n",
                      screenDebugName(screen_), overlayDebugName(overlay_), time_, dt_ * 1000.0f,
                      dt_ > 0.0f ? 1.0f / dt_ : 0.0f);
        out += buf;
        std::snprintf(buf, sizeof(buf),
                      "mode=%s inRun=%d sector=%d turn=%d kills=%d seed=%d options.seed=%llu (fixed=%d)\n",
                      modeDebugName(game.mode), game.inRun ? 1 : 0, game.sector, game.turn, game.kills,
                      game.seedValue, static_cast<unsigned long long>(options_.seed), options_.hasSeed ? 1 : 0);
        out += buf;
        std::snprintf(buf, sizeof(buf), "level=%dx%d rooms=%zu biome=%d modifier=%d seed=%u enemies=%zu bossAlive=%d\n",
                      game.level.w, game.level.h, game.level.rooms.size(), game.level.biomeId,
                      game.level.modifierId, game.level.seed, game.enemies.size(), game.countBossesAlive());
        out += buf;
        std::snprintf(buf, sizeof(buf),
                      "player pos=(%d,%d) hp=%d/%d energy=%d/%d oxygen=%d/%d tritium=%d items=[%d,%d,%d,%d]\n",
                      game.player.x, game.player.y, game.player.hp, game.player.maxHp, game.player.energy,
                      game.player.maxEnergy, game.player.oxygen, game.player.maxOxygen, game.carriedTritium,
                      game.player.consumables[0], game.player.consumables[1], game.player.consumables[2],
                      game.player.consumables[3]);
        out += buf;
        std::snprintf(buf, sizeof(buf), "profile bank=%d station=%d endings=%d lore=%d/%d\n", profile_.bank,
                      profile_.stationIntegrity, profile_.endingsMask, loreUnlockedCount(profile_),
                      static_cast<int>(profile_.lore.size()));
        out += buf;
        std::snprintf(buf, sizeof(buf), "flags infiniteItems=%d god=%d eventOverride=%d eventTimeOverride=%lld\n",
                      game.debugInfiniteItems ? 1 : 0, game.debugGodMode ? 1 : 0,
                      debugEventOverrideActive_ ? 1 : 0, static_cast<long long>(eventTimeOverride_));
        out += buf;
        std::snprintf(buf, sizeof(buf), "output=%dx%d scale=%.2f assets=%s", outW_, outH_, outScale_,
                      assetDir_.c_str());
        out += buf;
        dbgLog(DebugLevel::Info, "%s", out.c_str());
        return;
    }

    if (cmd == "fov") {
        if (!requireDive()) return;
        int visible = 0, known = 0, sonar = 0;
        for (const Tile& t : game.level.tiles) {
            if (t.visible()) ++visible;
            if (t.known()) ++known;
            if (t.sonar()) ++sonar;
        }
        int visibleEnemies = 0;
        for (const Enemy& e : game.enemies) {
            if (game.isEnemyVisible(e)) ++visibleEnemies;
        }
        dbgLog(DebugLevel::Info,
               "fov: radius=%d sonarRadius=%d visibleTiles=%d knownTiles=%d sonarTiles=%d visibleEnemies=%d "
               "oxygenLow=%d",
               game.effectiveFov(), game.effectiveSonarRadius(), visible, known, sonar, visibleEnemies,
               game.oxygenLow() ? 1 : 0);
        return;
    }

    if (cmd == "touchui") {
        bool value = touchUI_;
        if (!arg(1).empty() && !parseToggleArg(arg(1), value)) {
            dbgLog(DebugLevel::Error, "touchui: expected on or off");
            return;
        }
        touchUI_ = value;
        dbgLog(DebugLevel::Success, "touchui: on-screen action bar %s", value ? "ON" : "OFF");
        return;
    }

    if (cmd == "items" || cmd == "infitems") {
        bool value = game.debugInfiniteItems;
        if (!parseToggleArg(arg(1), value)) {
            dbgLog(DebugLevel::Error, "items: expected on or off");
            return;
        }
        game.debugInfiniteItems = value;
        dbgLog(DebugLevel::Success, "items: infinite consumables %s", value ? "ON" : "OFF");
        return;
    }

    if (cmd == "god" || cmd == "invuln") {
        bool value = game.debugGodMode;
        if (!parseToggleArg(arg(1), value)) {
            dbgLog(DebugLevel::Error, "god: expected on or off");
            return;
        }
        game.debugGodMode = value;
        dbgLog(DebugLevel::Success, "god: invulnerability and no oxygen drain %s", value ? "ON" : "OFF");
        return;
    }

    if (cmd == "heal") {
        if (!requireDive()) return;
        game.player.hp = game.player.maxHp;
        game.player.energy = game.player.maxEnergy;
        game.player.oxygen = game.player.maxOxygen;
        game.player.poison = game.player.fear = game.player.blind = 0;
        dbgLog(DebugLevel::Success, "heal: hull=%d energy=%d oxygen=%d statuses cleared", game.player.hp,
               game.player.energy, game.player.oxygen);
        return;
    }

    if (cmd == "hp" || cmd == "health") {
        if (!requireDive()) return;
        long long value = game.player.maxHp;
        if (args.size() >= 2 && !parseInteger(arg(1), value)) {
            dbgLog(DebugLevel::Error, "hp: expected a number");
            return;
        }
        game.player.hp = static_cast<int>(std::clamp<long long>(value, 1, game.player.maxHp));
        dbgLog(DebugLevel::Success, "hp: %d/%d", game.player.hp, game.player.maxHp);
        return;
    }

    if (cmd == "energy") {
        if (!requireDive()) return;
        long long value = game.player.maxEnergy;
        if (args.size() >= 2 && !parseInteger(arg(1), value)) {
            dbgLog(DebugLevel::Error, "energy: expected a number");
            return;
        }
        game.player.energy = static_cast<int>(std::clamp<long long>(value, 0, game.player.maxEnergy));
        dbgLog(DebugLevel::Success, "energy: %d/%d", game.player.energy, game.player.maxEnergy);
        return;
    }

    if (cmd == "oxygen" || cmd == "o2") {
        if (!requireDive()) return;
        long long value = game.player.maxOxygen;
        if (args.size() >= 2 && !parseInteger(arg(1), value)) {
            dbgLog(DebugLevel::Error, "oxygen: expected a number");
            return;
        }
        game.player.oxygen = static_cast<int>(std::clamp<long long>(value, 0, game.player.maxOxygen));
        dbgLog(DebugLevel::Success, "oxygen: %d/%d", game.player.oxygen, game.player.maxOxygen);
        return;
    }

    if (cmd == "give" || cmd == "item") {
        if (!requireDive()) return;
        if (args.size() < 2) {
            dbgLog(DebugLevel::Error, "give: usage: give <repair|cell|antidote|oxygen|all> [n]");
            return;
        }
        long long count = 1;
        if (args.size() >= 3 && !parseInteger(arg(2), count)) {
            dbgLog(DebugLevel::Error, "give: expected a number of items");
            return;
        }
        count = std::clamp<long long>(count, 1, 99);
        const std::string item = lowerCopy(arg(1));
        int slot = -1;
        if (item == "repair" || item == "kit" || item == "0") slot = ITEM_REPAIR;
        else if (item == "cell" || item == "battery" || item == "energy" || item == "1") slot = ITEM_CELL;
        else if (item == "antidote" || item == "2") slot = ITEM_ANTIDOTE;
        else if (item == "oxygen" || item == "o2" || item == "canister" || item == "3") slot = ITEM_OXYGEN;
        if (slot < 0 && item != "all") {
            dbgLog(DebugLevel::Error, "give: unknown item '%s' (repair, cell, antidote, oxygen, all)",
                   args[1].c_str());
            return;
        }
        if (slot >= 0) {
            game.player.consumables[slot] = std::min(999, game.player.consumables[slot] + static_cast<int>(count));
        } else {
            for (int i = 0; i < ITEM_COUNT; ++i) {
                game.player.consumables[i] =
                    std::min(999, game.player.consumables[i] + static_cast<int>(count));
            }
        }
        dbgLog(DebugLevel::Success, "give: bay now [%d,%d,%d,%d]", game.player.consumables[0],
               game.player.consumables[1], game.player.consumables[2], game.player.consumables[3]);
        return;
    }

    if (cmd == "tritium" || cmd == "tri") {
        long long amount = 50;
        if (args.size() >= 2 && !parseInteger(arg(1), amount)) {
            dbgLog(DebugLevel::Error, "tritium: expected a number");
            return;
        }
        if (amount < 0) {
            dbgLog(DebugLevel::Error, "tritium: amount must be positive");
            return;
        }
        amount = std::min<long long>(amount, 1000000);
        if (game.inRun && screen_ == Screen::Play) {
            game.carriedTritium += static_cast<int>(amount);
            dbgLog(DebugLevel::Success, "tritium: carried +%lld (now %d)", amount, game.carriedTritium);
        } else {
            profile_.bank += static_cast<int>(amount);
            dbgLog(DebugLevel::Success, "tritium: station bank +%lld (now %d)", amount, profile_.bank);
        }
        return;
    }

    if (cmd == "bank") {
        long long amount = 50;
        if (args.size() >= 2 && !parseInteger(arg(1), amount)) {
            dbgLog(DebugLevel::Error, "bank: expected a number");
            return;
        }
        if (amount < 0) {
            dbgLog(DebugLevel::Error, "bank: amount must be positive");
            return;
        }
        amount = std::min<long long>(amount, 1000000);
        profile_.bank += static_cast<int>(amount);
        dbgLog(DebugLevel::Success, "bank: +%lld (now %d)", amount, profile_.bank);
        return;
    }

    if (cmd == "carry") {
        if (!requireDive()) return;
        long long amount = 50;
        if (args.size() >= 2 && !parseInteger(arg(1), amount)) {
            dbgLog(DebugLevel::Error, "carry: expected a number");
            return;
        }
        if (amount < 0) {
            dbgLog(DebugLevel::Error, "carry: amount must be positive");
            return;
        }
        amount = std::min<long long>(amount, 1000000);
        game.carriedTritium += static_cast<int>(amount);
        dbgLog(DebugLevel::Success, "carry: +%lld (now %d)", amount, game.carriedTritium);
        return;
    }

    if (cmd == "event" || cmd == "events") {
        const std::time_t now = eventNow();
        auto listEvents = [&]() {
            const auto& defs = eventDefs();
            std::string out = "Events at " + eventDateTimeText(now) + ":";
            for (size_t i = 0; i < defs.size(); ++i) {
                const EventDef& ev = defs[i];
                out += "\n  [" + std::to_string(i) + "] " + ev.id + " (" + ev.name + ")";
                if (ev.window == EventWindow::Cooldown) {
                    const int left = abyssalCooldownLeft(profile_, now);
                    out += left <= 0 ? ": ready" : ": cooldown " + formatDuration(left) + " left";
                } else if (ev.window == EventWindow::Range) {
                    out += ": range " + eventDateTimeText(ev.startEpoch) + " - " + eventDateTimeText(ev.endEpoch);
                    out += eventDefActiveAt(ev, now) ? " [ACTIVE]" : " [idle]";
                } else {
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), ": daily %02d:%02d +%ds", ev.startSecondsOfDay / 3600,
                                  (ev.startSecondsOfDay % 3600) / 60, ev.durationSeconds);
                    out += buf;
                    if (eventDefActiveAt(ev, now)) {
                        out += " [ACTIVE, " + formatDuration(eventDefSecondsLeft(ev, now)) + " left]";
                    } else {
                        out += " [idle, next in " + formatDuration(eventDefSecondsUntilStart(ev, now)) + "]";
                    }
                }
                if (!ev.screen.empty()) out += " -> " + ev.screen;
            }
            out += "\nUse 'event <id>' or 'event all' to force, 'event off' to restore.";
            dbgLog(DebugLevel::Info, "%s", out.c_str());
        };
        auto saveEventSnapshot = [&]() {
            if (debugEventOverrideActive_) return;
            debugEventOverrideActive_ = true;
            debugEventPrevTimeOverride_ = eventTimeOverride_;
            debugEventPrevAbyssalLastDive_ = profile_.abyssalLastDive;
        };
        auto forceEvent = [&](const EventDef& ev) -> bool {
            if (ev.window == EventWindow::Cooldown) {
                if (ev.screen == "abyssal") {
                    profile_.abyssalLastDive = 0;
                    return abyssalDiveReady(profile_, eventNow());
                }
                dbgLog(DebugLevel::Warn, "event %s: this cooldown event cannot be forced", ev.id.c_str());
                return false;
            }
            if (ev.window == EventWindow::Range) {
                if (ev.startEpoch <= 0 || ev.endEpoch <= ev.startEpoch) return false;
                const long long span = static_cast<long long>(ev.endEpoch - ev.startEpoch);
                const long long offset = std::min<long long>(60, std::max<long long>(1, span / 2));
                eventTimeOverride_ = ev.startEpoch + offset;
                return eventDefActiveAt(ev, eventNow());
            }
            const int day = 24 * 3600;
            const int start = ((ev.startSecondsOfDay % day) + day) % day;
            const int duration = clampInt(ev.durationSeconds, 1, day);
            const int offset = std::min(60, std::max(1, duration / 2));
            eventTimeOverride_ = localEpochAt(start + offset);
            return eventDefActiveAt(ev, eventNow());
        };
        auto findEvent = [&](const std::string& text) -> int {
            const auto& defs = eventDefs();
            const std::string want = lowerCopy(text);
            long long index = -1;
            if (parseInteger(want, index) && index >= 0 && index < static_cast<long long>(defs.size())) {
                return static_cast<int>(index);
            }
            for (size_t i = 0; i < defs.size(); ++i) {
                if (lowerCopy(defs[i].id) == want) return static_cast<int>(i);
            }
            return -1;
        };
        auto reportForce = [&](int idx) {
            if (idx < 0) return;
            const EventDef& ev = eventDefs()[static_cast<size_t>(idx)];
            if (forceEvent(ev)) dbgLog(DebugLevel::Success, "event: %s is active now", ev.id.c_str());
            else dbgLog(DebugLevel::Warn, "event: could not force %s", ev.id.c_str());
        };
        const std::string a0 = args.size() >= 2 ? lowerCopy(args[1]) : std::string();
        if (a0.empty() || a0 == "list") {
            listEvents();
        } else if (a0 == "off" || a0 == "reset" || a0 == "clear" || a0 == "none") {
            if (!debugEventOverrideActive_) {
                dbgLog(DebugLevel::Info, "event: no console override is active");
            } else {
                eventTimeOverride_ = debugEventPrevTimeOverride_;
                profile_.abyssalLastDive = debugEventPrevAbyssalLastDive_;
                debugEventOverrideActive_ = false;
                dbgLog(DebugLevel::Success, "event: override cleared, normal schedule restored");
            }
        } else if (a0 == "force" || a0 == "all") {
            std::string target = a0 == "all" ? "all" : (args.size() >= 3 ? lowerCopy(args[2]) : std::string());
            if (target.empty()) {
                for (const EventDef& ev : eventDefs()) {
                    if (ev.window != EventWindow::Cooldown) {
                        target = lowerCopy(ev.id);
                        break;
                    }
                }
                if (target.empty()) target = "all";
            }
            if (target == "all") {
                saveEventSnapshot();
                int forced = 0;
                for (const EventDef& ev : eventDefs()) {
                    if (forceEvent(ev)) ++forced;
                }
                dbgLog(forced > 0 ? DebugLevel::Success : DebugLevel::Warn,
                       "event: forced %d of %zu events active", forced, eventDefs().size());
            } else {
                const int idx = findEvent(target);
                if (idx < 0) dbgLog(DebugLevel::Error, "event: unknown event '%s'", target.c_str());
                else {
                    saveEventSnapshot();
                    reportForce(idx);
                }
            }
        } else if (a0 == "on") {
            // Convenience alias: force the first timed event.
            int idx = -1;
            for (size_t i = 0; i < eventDefs().size(); ++i) {
                if (eventDefs()[i].window != EventWindow::Cooldown) {
                    idx = static_cast<int>(i);
                    break;
                }
            }
            if (idx >= 0) {
                saveEventSnapshot();
                reportForce(idx);
            } else {
                dbgLog(DebugLevel::Warn, "event: no timed event is registered");
            }
        } else {
            const int idx = findEvent(args[1]);
            if (idx < 0) {
                dbgLog(DebugLevel::Error, "event: unknown event '%s' (try 'event list')", args[1].c_str());
            } else {
                saveEventSnapshot();
                reportForce(idx);
            }
        }
        return;
    }

    if (cmd == "reveal" || cmd == "map") {
        if (!requireDive()) return;
        int added = 0;
        for (Tile& t : game.level.tiles) {
            if ((t.flags & TF_KNOWN) == 0) {
                t.flags |= TF_KNOWN;
                ++added;
            }
        }
        dbgLog(DebugLevel::Success, "reveal: %d tile(s) newly known (total %zu)", added, game.level.tiles.size());
        return;
    }

    if (cmd == "story") {
        auto& st = profile_.story;
        const std::string sub = args.size() >= 2 ? lowerCopy(args[1]) : std::string();
        if (sub.empty() || sub == "list") {
            std::string out = "Story events:";
            const std::time_t now = eventNow();
            for (int i = 0; i < STORY_EVENT_COUNT; ++i) {
                Color c = pal::TextDim;
                const std::string status = storyEventStatusText(st, profile_, i, now, c);
                const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(i)];
                out += "\n  [" + std::to_string(i) + "] " + d.id + " (" + d.name + "): " + status;
                if (!storyEventUnlocked(st, profile_, i)) out += " [" + storyEventLockReason(st, profile_, i) + "]";
            }
            out += "\nthreads: signal=" + std::to_string(st.signal) + " consonance=" + std::to_string(st.consonance) +
                   " tide=" + std::to_string(st.tide) + " keys=" + std::to_string(st.keys) +
                   " journal=" + std::to_string(st.journalMask) + " map=" + (storyHas(st, StoryFlag::MapKnown) ? "1" : "0");
            dbgLog(DebugLevel::Info, "%s", out.c_str());
            return;
        }
        if (sub == "unlock") {
            for (size_t i = 0; i < profile_.lore.size(); ++i) profile_.lore[i] = true;
            profile_.endingsMask |= 7;
            st.signal = 5;
            st.consonance = 3;
            st.tide = 3;
            st.keys = 2;
            st.journalMask = 7;
            st.ceramics = std::max(st.ceramics, 20);
            st.ice = std::max(st.ice, 10);
            st.antidotes = std::max(st.antidotes, 4);
            for (int& m : st.modules) m = std::max(m, 1);
            storySet(st, StoryFlag::MapKnown);
            for (StoryFlag f : {StoryFlag::CarrierFound, StoryFlag::CarrierRaised, StoryFlag::CarrierHull,
                                StoryFlag::CarrierScreens, StoryFlag::CarrierReactor, StoryFlag::CarrierReady})
                storySet(st, f);
            profile_.bank = std::max(profile_.bank, 500);
            storyNormalize(st);
            dbgLog(DebugLevel::Success, "story: gates unlocked (signal=5 consonance=3 tide=3 keys=2 journal=3 map=1)");
            return;
        }
        if (sub == "open" && args.size() >= 3) {
            int idx = -1;
            long long num = -1;
            if (parseInteger(args[2], num) && num >= 0 && num < STORY_EVENT_COUNT) idx = static_cast<int>(num);
            for (int i = 0; i < STORY_EVENT_COUNT && idx < 0; ++i)
                if (lowerCopy(storyEventDefs()[static_cast<size_t>(i)].id) == lowerCopy(args[2])) idx = i;
            if (idx < 0) {
                dbgLog(DebugLevel::Error, "story: unknown event '%s'", args[2].c_str());
                return;
            }
            std::string reason;
            if (!storyEventReady(st, profile_, idx, eventNow(), &reason)) {
                dbgLog(DebugLevel::Warn, "story: event %d is not ready: %s", idx, reason.c_str());
                return;
            }
            openStory();
            storySel_ = idx;
            storyEnterEvent(idx);
            dbgLog(DebugLevel::Success, "story: opened %s (stage=%d)",
                   storyEventDefs()[static_cast<size_t>(idx)].id.c_str(), storyStage_);
            return;
        }
        dbgLog(DebugLevel::Error, "story: usage 'story [list|unlock|open <n|id>]'");
        return;
    }

    if (cmd == "kill") {
        if (!requireDive()) return;
        const int killed = game.debugKillAllEnemies();
        dbgLog(DebugLevel::Success, "kill: %d enemies removed", killed);
        return;
    }

    if (cmd == "sector") {
        if (!requireDive()) return;
        if (game.mode != GameMode::Campaign && game.mode != GameMode::Abyss) {
            dbgLog(DebugLevel::Error, "sector: jumps are only available in campaign and abyss");
            return;
        }
        long long target = game.sector + 1;
        if (args.size() >= 2 && !parseInteger(arg(1), target)) {
            dbgLog(DebugLevel::Error, "sector: expected a number");
            return;
        }
        target = std::clamp<long long>(target, 1, ABYSS_MAX_SECTOR);
        const double t0 = dbgClock();
        game.loadSector(static_cast<int>(target));
        snapCameraNext_ = true;
        snapCamera();
        playBannerKey_ = 0;
        playBannerTime_ = 0.0f;
        dbgLog(DebugLevel::Success, "sector: now %d (%dx%d, %zu enemies, %.1f ms)", game.sector, game.level.w,
               game.level.h, game.enemies.size(), (dbgClock() - t0) * 1000.0);
        return;
    }

    if (cmd == "seed") {
        if (args.size() >= 2) {
            uint64_t value = 0;
            if (!parseUnsigned(arg(1), value)) {
                dbgLog(DebugLevel::Error, "seed: expected an unsigned integer");
                return;
            }
            options_.hasSeed = true;
            options_.seed = value;
            dbgLog(DebugLevel::Success, "seed: next run will use %llu", static_cast<unsigned long long>(value));
        } else {
            dbgLog(DebugLevel::Info, "seed: current run=%d level=%u next=%llu (fixed=%d)", game.seedValue,
                   game.level.seed, static_cast<unsigned long long>(options_.seed), options_.hasSeed ? 1 : 0);
        }
        return;
    }

    dbgLog(DebugLevel::Error, "unknown command: %s (type 'help')", cmd.c_str());
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void App::drawDebugConsole() {
    const Rect panel{14.0f, 170.0f, static_cast<float>(SCREEN_W) - 28.0f, static_cast<float>(SCREEN_H) - 184.0f};
    const Rect logRect{panel.x + 12.0f, panel.y + 38.0f, panel.w - 24.0f, panel.h - 38.0f - 54.0f};
    const Rect inputRect{panel.x + 12.0f, panel.bottom() - 46.0f, panel.w - 24.0f, 34.0f};

    // Soft shadow, then a translucent panel so the game stays visible behind it.
    gfx_.fillRect(Rect{panel.x + 4.0f, panel.y + 6.0f, panel.w, panel.h}, rgba(0, 0, 0, 80));
    gfx_.panel(panel, rgba(3, 12, 19, 208), withAlpha(pal::CyanDim, 210), true);
    gfx_.fillRect(Rect{panel.x + 1.0f, panel.y + 1.0f, panel.w - 2.0f, 31.0f}, rgba(7, 26, 36, 226));
    gfx_.fillRect(Rect{panel.x + 1.0f, panel.y + 32.0f, panel.w - 2.0f, 1.0f}, withAlpha(pal::CyanDim, 150));

    gfx_.text(FontId::Pixel, 23, panel.x + 16.0f, panel.y + 4.0f, pal::CyanBright, "DEBUG CONSOLE");
    const float titleW = gfx_.textWidth(FontId::Pixel, 23, "DEBUG CONSOLE");
    gfx_.text(FontId::Regular, 15, panel.x + 16.0f + titleW + 18.0f, panel.y + 8.0f, pal::TextDim,
              "~ / Esc close | Enter run | Up/Down history | PgUp/PgDn scroll");

    // --- Log area ---------------------------------------------------------
    const FontId logFont = FontId::Regular;
    const int logSize = 18;
    const float lineH = gfx_.lineStep(logFont, logSize) + 1.0f;
    const int fitLines = std::max(1, static_cast<int>(logRect.h / lineH));
    struct ConsoleLine {
        std::string prefix;
        std::string text;
        Color prefixColor;
        Color textColor;
    };
    const Color prefixColor = rgba(104, 140, 150, 210);
    auto addEntryLines = [&](const DebugEntry& e, std::vector<ConsoleLine>& dst) {
        const std::string prefix = "[" + formatDebugTime(e.time) + "] " + DebugLog::levelName(e.level) + " ";
        size_t start = 0;
        bool firstParagraph = true;
        while (start <= e.text.size()) {
            const size_t nl = e.text.find('\n', start);
            const std::string para = e.text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
            const std::string source = firstParagraph ? prefix + para : para;
            const std::vector<std::string> wrapped = wrapConsoleText(gfx_, logFont, logSize, source, logRect.w);
            for (size_t k = 0; k < wrapped.size(); ++k) {
                ConsoleLine line;
                line.textColor = e.color;
                line.prefixColor = prefixColor;
                const std::string& l = wrapped[k];
                if (firstParagraph && k == 0 && l.rfind(prefix, 0) == 0) {
                    line.prefix = prefix;
                    line.text = l.substr(prefix.size());
                } else {
                    line.text = l;
                }
                dst.push_back(std::move(line));
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
            firstParagraph = false;
        }
    };

    const auto& entries = DebugLog::get().entries();

    // Keep a scrolled viewport anchored while new lines arrive below it.
    {
        const uint64_t rev = DebugLog::get().revision();
        if (rev != consoleSeenRevision_) {
            const uint64_t delta = rev > consoleSeenRevision_ ? rev - consoleSeenRevision_ : 0;
            if (consoleScrollLines_ > 0 && delta > 0 && !entries.empty()) {
                const size_t count = static_cast<size_t>(std::min<uint64_t>(delta, entries.size()));
                int addedLines = 0;
                for (size_t k = entries.size() - count; k < entries.size(); ++k) {
                    std::vector<ConsoleLine> block;
                    addEntryLines(entries[k], block);
                    addedLines += static_cast<int>(block.size());
                }
                consoleScrollLines_ += addedLines;
            }
            consoleSeenRevision_ = rev;
        }
    }

    // Scroll by visual lines, not by entries: a single multiline entry (help,
    // state) can be taller than the panel and its top must stay reachable.
    // `visible` is collected bottom-up.
    std::vector<ConsoleLine> visible;
    for (int attempt = 0; attempt < 2; ++attempt) {
        visible.clear();
        int skip = consoleScrollLines_;
        int processed = 0;
        bool stoppedEarly = false;
        for (int idx = static_cast<int>(entries.size()) - 1; idx >= 0 && !stoppedEarly; --idx) {
            std::vector<ConsoleLine> block;
            addEntryLines(entries[static_cast<size_t>(idx)], block);
            for (auto it = block.rbegin(); it != block.rend(); ++it) {
                ++processed;
                if (skip > 0) {
                    --skip;
                    continue;
                }
                visible.push_back(*it);
                if (static_cast<int>(visible.size()) >= fitLines) {
                    stoppedEarly = true;
                    break;
                }
            }
        }
        if (stoppedEarly) break;
        // Reached the oldest line: clamp an over-scroll to the top of the log.
        if (consoleScrollLines_ > 0) {
            const int maxSkip = std::max(0, processed - fitLines);
            if (consoleScrollLines_ > maxSkip) {
                consoleScrollLines_ = maxSkip;
                continue;
            }
        }
        break;
    }

    const std::string flags = flagsSummary(*this);
    gfx_.text(FontId::Regular, 15, panel.right() - 16.0f, panel.y + 8.0f,
              flags.empty() ? pal::TextMuted : pal::Amber, flags, TextAlign::Right);

    gfx_.pushClip(logRect);
    if (visible.empty()) {
        gfx_.text(logFont, logSize, logRect.x, logRect.y, pal::TextMuted,
                  "No console output yet. Type 'help' for commands.");
    } else {
        float y = logRect.y;
        for (auto it = visible.rbegin(); it != visible.rend(); ++it) {
            float x = logRect.x;
            if (!it->prefix.empty()) {
                gfx_.text(logFont, logSize, x, y, it->prefixColor, it->prefix);
                x += gfx_.textWidth(logFont, logSize, it->prefix);
            }
            if (!it->text.empty()) gfx_.text(logFont, logSize, x, y, it->textColor, it->text);
            y += lineH;
        }
    }
    gfx_.popClip();

    // --- Input line -------------------------------------------------------
    gfx_.fillRect(inputRect, rgba(8, 28, 38, 232));
    gfx_.rectOutline(inputRect, withAlpha(pal::CyanDim, 200), 1.0f);
    const FontId inputFont = FontId::Regular;
    const int inputSize = 19;
    const float inputY = inputRect.y + 4.0f;
    gfx_.text(inputFont, inputSize, inputRect.x + 10.0f, inputY, pal::CyanBright, ">");
    const float promptW = gfx_.textWidth(inputFont, inputSize, ">") + 8.0f;
    const float textX = inputRect.x + 10.0f + promptW;
    const float availableW = inputRect.right() - 10.0f - textX;
    std::string shown = consoleInput_;
    while (!shown.empty() && gfx_.textWidth(inputFont, inputSize, shown) > availableW) {
        size_t len = 1;
        const unsigned char c = static_cast<unsigned char>(shown[0]);
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        shown.erase(0, std::min(len, shown.size()));
    }
    if (!shown.empty()) gfx_.text(inputFont, inputSize, textX, inputY, pal::White, shown);
    const float typedW = shown.empty() ? 0.0f : gfx_.textWidth(inputFont, inputSize, shown);
    if (std::fmod(time_, 1.06f) < 0.53f) {
        gfx_.fillRect(Rect{textX + typedW + 2.0f, inputRect.y + 7.0f, 2.0f, inputRect.h - 14.0f},
                      pal::CyanBright);
    }
}

}  // namespace triton
