#include "events.h"

#include "events/abyssal.h"
#include "events/transport.h"

#include <algorithm>
#include <cstdio>
#include <limits>

namespace triton {

namespace {

constexpr int SECONDS_PER_DAY = 24 * 3600;
// Authoring guard for range events; a longer window is a data error.
constexpr std::time_t MAX_RANGE_SPAN = 366 * 20 * SECONDS_PER_DAY;
constexpr std::time_t SCAN_STEP = 30;  // overlap scan resolution, seconds

bool localTm(std::time_t now, std::tm& out) {
#ifdef _WIN32
    return localtime_s(&out, &now) == 0;
#else
    return localtime_r(&now, &out) != nullptr;
#endif
}

// Every definition table is authored once in Russian and mirrored into the
// active language. The cache is rebuilt whenever the language changes.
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

int clampSeconds(std::time_t v) {
    return v <= 0 ? 0 : static_cast<int>(std::min<std::time_t>(v, std::numeric_limits<int>::max()));
}

}  // namespace

std::time_t parseEventDateTime(const std::string& text) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    if (std::sscanf(text.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5) return 0;
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return 0;
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_isdst = -1;
    return std::mktime(&tm);
}

std::time_t localEpochAt(int secondsOfDay) {
    const int sec = ((secondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    if (!localTm(now, tm)) return 0;
    tm.tm_hour = sec / 3600;
    tm.tm_min = (sec / 60) % 60;
    tm.tm_sec = sec % 60;
    tm.tm_isdst = -1;
    return std::mktime(&tm);
}

int localSecondsOfDayAt(std::time_t now) {
    std::tm tm{};
    if (!localTm(now, tm)) return 0;
    return tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
}

int currentLocalSecondsOfDay() { return localSecondsOfDayAt(std::time(nullptr)); }

std::string eventDateTimeText(std::time_t t) {
    std::tm tm{};
    if (!localTm(t, tm)) return "—";
    return fmt("%02d.%02d.%04d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900, tm.tm_hour, tm.tm_min);
}

const std::vector<EventDef>& eventDefs() {
    // --- Event registry -----------------------------------------------------
    // One line per event; the definitions themselves live in src/events/<id>.
    // Add an event: create src/events/<id>.h/.cpp with an EventDef factory,
    // include the header above, add its factory call here, and if the module
    // introduces new Russian strings, add the .cpp to SOURCE_FILES in
    // tools/i18n_check.py and the strings to assets/i18n/strings.tsv.
    // Remove an event: delete its files and its line below.
    static const std::vector<EventDef> base = {
        transportConvoy(),
        abyssalEvent(),
    };
    static std::vector<EventDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](EventDef& d) {
        d.name = tr(d.name);
        d.company = tr(d.company);
        d.tagline = tr(d.tagline);
        d.desc = tr(d.desc);
    });
}

bool eventDefActiveAt(const EventDef& ev, std::time_t now) {
    if (ev.window == EventWindow::Cooldown) return true;  // always listed; readiness is per-profile
    if (ev.window == EventWindow::Range) {
        return ev.startEpoch > 0 && ev.endEpoch > ev.startEpoch && now >= ev.startEpoch && now < ev.endEpoch;
    }
    const int duration = clampInt(ev.durationSeconds, 0, SECONDS_PER_DAY);
    if (duration <= 0) return false;
    const int start = ((ev.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    const int sec = localSecondsOfDayAt(now);
    return (sec - start + SECONDS_PER_DAY) % SECONDS_PER_DAY < duration;
}

int eventDefSecondsLeft(const EventDef& ev, std::time_t now) {
    if (ev.window == EventWindow::Cooldown) return 0;  // readiness lives in the profile, not the clock
    if (!eventDefActiveAt(ev, now)) return 0;
    if (ev.window == EventWindow::Range) return clampSeconds(ev.endEpoch - now);
    const int duration = clampInt(ev.durationSeconds, 0, SECONDS_PER_DAY);
    const int start = ((ev.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    const int sec = localSecondsOfDayAt(now);
    const int rel = (sec - start + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return std::max(0, duration - rel);
}

int eventDefSecondsUntilStart(const EventDef& ev, std::time_t now) {
    if (ev.window == EventWindow::Cooldown) return 0;
    if (eventDefActiveAt(ev, now)) return 0;
    if (ev.window == EventWindow::Range) {
        if (ev.endEpoch > 0 && now >= ev.endEpoch) return 0;  // finished one-off
        return clampSeconds(ev.startEpoch - now);
    }
    const int start = ((ev.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    const int sec = localSecondsOfDayAt(now);
    const int delta = (start - sec + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return delta == 0 ? SECONDS_PER_DAY : delta;
}

const EventDef* activeEvent(std::time_t now) {
    for (const EventDef& ev : eventDefs())
        if (eventDefActiveAt(ev, now)) return &ev;
    return nullptr;
}

const EventDef* contractsEvent() {
    for (const EventDef& ev : eventDefs())
        if (ev.screen == "contracts") return &ev;
    return nullptr;
}

bool contractsAvailable(std::time_t now) {
    const EventDef* ev = activeEvent(now);
    return ev != nullptr && ev->screen == "contracts";
}

const EventDef* cooldownEventByScreen(const std::string& screen) {
    for (const EventDef& ev : eventDefs())
        if (ev.window == EventWindow::Cooldown && ev.screen == screen) return &ev;
    return nullptr;
}

bool eventScheduleValidFor(const std::vector<EventDef>& defs) {
    for (const EventDef& ev : defs) {
        if (ev.id.empty() || ev.name.empty()) return false;
        if (ev.window == EventWindow::Cooldown) {
            if (ev.cooldownSeconds <= 0) return false;
        } else if (ev.window == EventWindow::Range) {
            if (ev.startEpoch <= 0 || ev.endEpoch <= ev.startEpoch) return false;
            if (ev.endEpoch - ev.startEpoch > MAX_RANGE_SPAN) return false;
        } else if (clampInt(ev.durationSeconds, 0, SECONDS_PER_DAY) <= 0) {
            return false;
        }
    }
    return true;
}

bool eventScheduleValid() { return eventScheduleValidFor(eventDefs()); }

bool eventWindowsOverlap(const std::vector<EventDef>& defs) {
    // Daily windows are scanned across two adjacent local days (every daily
    // overlap manifests there), range events extend the scan around their own
    // span. The check reuses the exact active test the game runs on. Cooldown
    // events are always live by definition, so counting them would flag every
    // combination — they are skipped here and can never be hidden anyway.
    std::vector<EventDef> timed;
    timed.reserve(defs.size());
    for (const EventDef& ev : defs)
        if (ev.window != EventWindow::Cooldown) timed.push_back(ev);
    std::time_t lo = localEpochAt(0) - SECONDS_PER_DAY;
    std::time_t hi = lo + 3 * SECONDS_PER_DAY;
    for (const EventDef& ev : timed) {
        if (ev.window == EventWindow::Range && ev.endEpoch > ev.startEpoch) {
            lo = std::min(lo, ev.startEpoch - SECONDS_PER_DAY);
            hi = std::max(hi, ev.endEpoch + SECONDS_PER_DAY);
        }
    }
    for (std::time_t t = lo; t < hi; t += SCAN_STEP) {
        int live = 0;
        for (const EventDef& ev : timed) {
            if (eventDefActiveAt(ev, t) && ++live > 1) return true;
        }
    }
    return false;
}

}  // namespace triton
