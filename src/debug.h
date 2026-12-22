#pragma once

#include "core.h"

namespace triton {

// Severity of an in-game debug console line. The console is a developer tool:
// its interface, commands and technical diagnostics are intentionally written
// in English and are not part of the localized player-facing catalog.
enum class DebugLevel : uint8_t { Trace = 0, Info, Success, Warn, Error, Game };

struct DebugEntry {
    double time = 0.0;  // seconds since SDL was initialized
    std::string text;
    DebugLevel level = DebugLevel::Info;
    Color color = pal::Text;
};

// Process-wide ring buffer of diagnostic lines. Level generation, game setup
// and the game's own journal all feed it, so opening the console after a level
// has loaded still shows how that level was built.
class DebugLog {
public:
    static DebugLog& get();

    void add(DebugLevel level, const std::string& text);
    void addColored(DebugLevel level, const std::string& text, Color color);
    void clear();

    const std::deque<DebugEntry>& entries() const { return entries_; }
    // Bumped on every mutation so the console can preserve its scroll anchor
    // when new lines arrive.
    uint64_t revision() const { return revision_; }

    static Color levelColor(DebugLevel level);
    static const char* levelName(DebugLevel level);

private:
    DebugLog() = default;
    std::deque<DebugEntry> entries_;
    uint64_t revision_ = 0;
};

// Appends a printf-formatted diagnostic line to the debug console buffer.
void dbgLog(DebugLevel level, const char* format, ...);
// Mirrors a player-facing, already localized journal line into the console.
void dbgGameLog(const std::string& text, Color color);

// Seconds since SDL was initialized (safe to call before SDL_Init).
double dbgClock();

}  // namespace triton
