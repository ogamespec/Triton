#pragma once

#include "core.h"

#include <ctime>

namespace triton {

// Modular station events (the «СОБЫТИЯ» board on the main menu). Every event
// lives in its own file pair under src/events/<id>.h/.cpp and is registered in
// src/events.cpp, so adding or removing one never touches the game code.
//
// To add an event: create src/events/<id>.h/.cpp exposing an EventDef factory,
// include the header in src/events.cpp and add one line to the registry list.
// To remove an event: delete its files and its registry line.

// How the event window recurs.
enum class EventWindow : int {
    Daily,  // startSecondsOfDay..+durationSeconds, repeats every local day
    Range,  // [startEpoch, endEpoch) in absolute local time; one-off events
    // Always listed on the board; availability is governed by a per-profile
    // cooldown clock (see cooldownSeconds) rather than by wall time alone.
    // The game resolves readiness from Profile state at the call site.
    Cooldown,
};

struct EventDef {
    std::string id;  // stable identifier, used for logs and tests
    std::string name;
    std::string company;
    std::string tagline;
    std::string desc;
    EventWindow window = EventWindow::Daily;
    // Daily window: local seconds since midnight and its length.
    int startSecondsOfDay = 20 * 3600;
    int durationSeconds = 30 * 60;
    // Range window: absolute local time, authored through parseEventDateTime.
    // An expired range event simply stops being listed on the board.
    std::time_t startEpoch = 0;
    std::time_t endEpoch = 0;
    // Cooldown window: seconds the player must wait after a run ends before
    // the event can be opened again (stored per profile, e.g. abyssalLastDive).
    int cooldownSeconds = 3600;
    // Effects. screen: what the board's «ОТКРЫТЬ» button opens ("contracts"
    // opens the transport company board; "abyssal" opens the abyssal briefing;
    // empty — no button). bg: menu background swap while the event is live
    // ("transport", empty — none).
    std::string screen;
    std::string bg;
};

// Parses "YYYY-MM-DD HH:MM" (local time) into epoch seconds; 0 on failure.
std::time_t parseEventDateTime(const std::string& text);
// Today's local date at the given seconds-since-midnight, as epoch seconds.
// Tests use it to place the daily-window overrides on the real calendar.
std::time_t localEpochAt(int secondsOfDay);
int localSecondsOfDayAt(std::time_t now);  // local wall-clock seconds since midnight
int currentLocalSecondsOfDay();
// "DD.MM.YYYY HH:MM" in local time (range event displays).
std::string eventDateTimeText(std::time_t t);

// --- Schedule queries. "now" is epoch seconds (see App::eventNow). ----------

const std::vector<EventDef>& eventDefs();
bool eventDefActiveAt(const EventDef& ev, std::time_t now);  // pure, per-definition
int eventDefSecondsLeft(const EventDef& ev, std::time_t now);
int eventDefSecondsUntilStart(const EventDef& ev, std::time_t now);
// The first live event in registry order; overlapping events are allowed and
// the earlier registry line takes priority (board order, menu bg, «ОТКРЫТЬ»).
const EventDef* activeEvent(std::time_t now);  // null when nothing is live
// True when every window is individually sane (durations, date ranges).
bool eventScheduleValid();
bool eventScheduleValidFor(const std::vector<EventDef>& defs);
// True when any two of the definitions are ever live at the same moment.
// Overlaps are legal (registry order resolves them) — this is an authoring
// helper so modules can flag accidental collisions.
bool eventWindowsOverlap(const std::vector<EventDef>& defs);
// The event that opens the transport company contract board, if registered.
const EventDef* contractsEvent();
bool contractsAvailable(std::time_t now);
// The cooldown-window event whose «ОТКРЫТЬ» opens the given screen
// ("abyssal" → the abyssal briefing), if registered.
const EventDef* cooldownEventByScreen(const std::string& screen);

}  // namespace triton
