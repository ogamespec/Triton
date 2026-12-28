#include "app.h"

#include <algorithm>
#include <cmath>

namespace triton {

namespace {

bool isNegativeBonus(int shuttleIndex, int bonusIndex) {
    // The Dragonfly's thin hull and the Geyser's higher detection radius are
    // the only drawbacks in the shuttle list. Deciding this by identity keeps
    // the colour coding stable in every interface language.
    return (shuttleIndex == SH_DRAGONFLY && bonusIndex == 2) ||
           (shuttleIndex == SH_GEYSER && bonusIndex == 1);
}

int popcount3(int mask) {
    int n = 0;
    for (int i = 0; i < 3; ++i)
        if (mask & (1 << i)) ++n;
    return n;
}

int bestiaryCount(const Profile& p) {
    int n = 0;
    for (bool b : p.bestiary) n += b ? 1 : 0;
    return n;
}

std::string clockTimeText(int secondsOfDay) {
    int sec = ((secondsOfDay % (24 * 3600)) + 24 * 3600) % (24 * 3600);
    return fmt("%02d:%02d", sec / 3600, (sec / 60) % 60);
}

std::string countdownText(int seconds) {
    int sec = std::max(0, seconds);
    return fmt("%02d:%02d:%02d", sec / 3600, (sec / 60) % 60, sec % 60);
}

std::string eventTimeRangeText(const EventDef& ev) {
    if (ev.window == EventWindow::Range) {
        return fmt("С %s ПО %s", eventDateTimeText(ev.startEpoch).c_str(), eventDateTimeText(ev.endEpoch).c_str());
    }
    int start = ((ev.startSecondsOfDay % (24 * 3600)) + 24 * 3600) % (24 * 3600);
    int end = (start + std::max(0, ev.durationSeconds)) % (24 * 3600);
    return fmt("ЕЖЕДНЕВНО %s-%s ПО МЕСТНОМУ ВРЕМЕНИ", clockTimeText(start).c_str(),
               clockTimeText(end).c_str());
}

// The per-row countdown line: remaining while live, otherwise time until the
// start (hours for the near future, days for far-away one-off events).
std::string eventTimerText(const EventDef& ev, std::time_t now, bool active, int untilStart) {
    constexpr int day = 24 * 3600;
    if (active) {
        const int left = eventDefSecondsLeft(ev, now);
        if (left > day) return fmt("ОСТАЛОСЬ %d ДН.", (left + day - 1) / day);
        return fmt("ОСТАЛОСЬ %s", countdownText(left).c_str());
    }
    if (untilStart > day) return fmt("ЧЕРЕЗ %d ДН.", (untilStart + day - 1) / day);
    return fmt("ЧЕРЕЗ %s", countdownText(untilStart).c_str());
}

// Header countdown on the contract board, event-agnostic.
std::string contractsTimerText(const EventDef& ev, std::time_t now, bool live) {
    if (live) return fmt("ОСТАЛОСЬ %s", countdownText(eventDefSecondsLeft(ev, now)).c_str());
    if (ev.window == EventWindow::Range && now >= ev.endEpoch) return "СОБЫТИЕ ЗАВЕРШИЛОСЬ";
    if (ev.window == EventWindow::Range) return fmt("НАЧАЛО %s", eventDateTimeText(ev.startEpoch).c_str());
    return fmt("СЛЕДУЮЩЕЕ ПРИБЫТИЕ ЧЕРЕЗ %s", countdownText(eventDefSecondsUntilStart(ev, now)).c_str());
}

std::string contractRecordText(const Profile& p, GameMode mode) {
    switch (mode) {
        case GameMode::Abyss:
            return p.abyssBest > 0 ? fmt("СЕКТОР %02d", p.abyssBest) : "—";
        case GameMode::LavaReefs:
            return p.lavaBest > 0 ? fmt("%d ХОДОВ", p.lavaBest) : "—";
        case GameMode::CoreDefense:
            return p.coreBest > 0 ? fmt("%d ВОЛН", p.coreBest) : "—";
        default:
            return "—";
    }
}

SpriteId contractIcon(GameMode mode) {
    switch (mode) {
        case GameMode::Abyss: return SpriteId::IconTitan;
        case GameMode::LavaReefs: return SpriteId::IconBoss;
        case GameMode::CoreDefense: return SpriteId::IconEnergy;
        default: return SpriteId::IconMap;
    }
}

SpriteId objectSprite(ObjType obj) {
    switch (obj) {
        case ObjType::Tritium: return SpriteId::ObjTritium;
        case ObjType::Repair: return SpriteId::ObjRepair;
        case ObjType::Cell: return SpriteId::ObjCell;
        case ObjType::Antidote: return SpriteId::ObjAntidote;
        case ObjType::Oxygen: return SpriteId::ObjOxygen;
        case ObjType::AirPocket: return SpriteId::ObjAirPocket;
        case ObjType::Artifact: return SpriteId::ObjArtifact;
        case ObjType::Terminal: return SpriteId::ObjTerminal;
        case ObjType::Exit: return SpriteId::ObjExit;
        case ObjType::Core: return SpriteId::ObjCore;
        default: return SpriteId::ObjTritium;
    }
}

Color objectGlow(ObjType obj) {
    switch (obj) {
        case ObjType::Tritium: return pal::Cyan;
        case ObjType::Repair: return pal::Green;
        case ObjType::Cell: return pal::Amber;
        case ObjType::Antidote: return pal::Green;
        case ObjType::Oxygen: return pal::CyanBright;
        case ObjType::AirPocket: return pal::Cyan;
        case ObjType::Artifact: return pal::Yellow;
        case ObjType::Terminal: return pal::CyanBright;
        case ObjType::Exit: return pal::Violet;
        case ObjType::Core: return pal::CyanBright;
        default: return pal::Cyan;
    }
}

TileKind tileKindFor(const Tile& t) {
    switch (t.type) {
        case TileType::Floor:
            return static_cast<TileKind>(static_cast<int>(TileKind::Floor0) + (t.variant % TILE_VARIANTS));
        case TileType::Wall:
            return static_cast<TileKind>(static_cast<int>(TileKind::Wall0) + (t.variant % TILE_VARIANTS));
        case TileType::Water: return TileKind::Water;
        case TileType::Acid: return TileKind::Acid;
        case TileType::Vent: return TileKind::Vent;
        case TileType::Lava:
            return static_cast<TileKind>(static_cast<int>(TileKind::Lava0) + (t.variant % 4));
        default: return TileKind::Void;
    }
}

std::vector<Vec2i> linePointsApp(int x0, int y0, int x1, int y1) {
    std::vector<Vec2i> pts;
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        pts.push_back({x0, y0});
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
    return pts;
}

}  // namespace

// ---------------------------------------------------------------------------
// Shared UI helpers
// ---------------------------------------------------------------------------

void App::drawCurrent() {
    switch (screen_) {
        case Screen::Menu: drawMenu(); break;
        case Screen::Shuttle: drawShuttle(); break;
        case Screen::Hub: drawHub(); break;
        case Screen::Play: drawPlay(); break;
        case Screen::Archive: drawArchive(); break;
        case Screen::Help: drawHelp(); break;
        case Screen::Summary: drawSummary(); break;
        case Screen::Contracts: drawContracts(); break;
        case Screen::Abyssal: drawAbyssal(); break;
        case Screen::Armory: drawArmory(); break;
        case Screen::Artifacts: drawArtifacts(); break;
        case Screen::Story: drawStory(); break;
    }
}

void App::drawBubbles(float x, float y, float w, float h, float intensity, float speedMul) {
    if (w <= 0 || h <= 0) return;
    for (const Bubble& b : bubbles_) {
        float yy = b.y * h - time_ * b.speed * speedMul;
        yy = std::fmod(yy, h);
        if (yy < 0) yy += h;
        float xx = b.x * w + std::sin(time_ * 0.35f + b.phase) * 14.0f;
        xx = std::fmod(xx, w);
        if (xx < 0) xx += w;
        float pulse = 0.75f + 0.25f * std::sin(time_ * 1.7f + b.phase);
        int alpha = clampInt(static_cast<int>(b.alpha * intensity * pulse), 0, 255);
        gfx_.glow(x + xx, y + yy, b.r * 4.5f, withAlpha(pal::Cyan, alpha / 2), 1.0f);
        gfx_.circle(x + xx, y + yy, b.r, rgba(150, 232, 238, std::min(210, alpha + 50)));
        gfx_.ring(x + xx, y + yy, b.r + 0.8f, withAlpha(pal::CyanBright, std::min(170, alpha / 2)));
    }
}

void App::drawHintsLine(float x, float y, float w, const std::vector<std::pair<std::string, Color>>& segments,
                        int fontSize) {
    auto totalWidth = [&](int fs) {
        float tw = 0.0f;
        for (const auto& s : segments) tw += gfx_.textWidth(FontId::Pixel, fs, s.first);
        return tw;
    };
    int fs = fontSize;
    while (fs > 11 && totalWidth(fs) > w) --fs;
    float tw = totalWidth(fs);
    float cx = x + (w - tw) * 0.5f;
    for (const auto& s : segments) {
        gfx_.text(FontId::Pixel, fs, cx, y, s.second, s.first, TextAlign::Left, false);
        cx += gfx_.textWidth(FontId::Pixel, fs, s.first);
    }
}

// On-screen action bar for touch devices: every frequent command is a button,
// while taps on the map itself step the shuttle. The panel behind the bar is
// drawn by the caller (drawPlay) — here only the buttons go.
void App::drawTouchBar(bool defense) {
    Rect bb{PLAY_BOTTOM_X, PLAY_BOTTOM_Y, PLAY_BOTTOM_W, PLAY_BOTTOM_H};
    const float pad = 10.0f, gap = 6.0f, bh = 27.0f;
    const bool aiming = game.targeting;

    struct TouchButton {
        std::string label;
        int action;
        bool enabled;
    };
    std::vector<TouchButton> row1, row2;
    row1.push_back({aiming ? "ОТМЕНА" : "ГАРПУН", ACT_PLAY_HARPOON, true});
    row1.push_back({"СОНАР", ACT_PLAY_SONAR, game.player.sonarCd <= 0});
    row1.push_back({"РАЗРЯД", ACT_PLAY_SHOCK, game.player.shockCd <= 0});
    row1.push_back({"УМЕНИЕ", ACT_PLAY_ABILITY, game.player.abilityCd <= 0 && !aiming});
    row1.push_back({"УЛЬТИМ", ACT_PLAY_ULTIMATE,
                    game.player.ultCharge >= game.ultimateChargeNeed() && !aiming});
    row1.push_back({"ВДОХ", ACT_PLAY_INTERACT, !aiming});
    row1.push_back({"ЖДАТЬ", ACT_PLAY_WAIT, !aiming});
    if (defense) {
        const auto& tdefs = turretDefs();
        for (int i = 0; i < 2 && i < static_cast<int>(tdefs.size()); ++i) {
            row2.push_back({fmt("ТУР %d", i + 1), ACT_PLAY_TURRET + i,
                            game.carriedTritium >= tdefs[static_cast<size_t>(i)].cost && !aiming});
        }
    }
    static const char* kItemLabels[] = {"РЕМ", "ЯЧ", "АНТ", "О2"};
    for (int i = 0; i < ITEM_COUNT; ++i) {
        const int total = game.player.consumables[i] + game.dockStock(i);
        row2.push_back({fmt("%s %d", kItemLabels[i], total), ACT_PLAY_ITEM + i, total > 0 && !aiming});
    }
    row2.push_back({"КАРТА", ACT_PLAY_MAP, !aiming});
    row2.push_back({"ПАУЗА", ACT_PLAY_PAUSE, true});

    auto drawRow = [&](const std::vector<TouchButton>& row, float y) {
        if (row.empty()) return;
        const float bw = (bb.w - pad * 2.0f - gap * static_cast<float>(row.size() - 1)) / row.size();
        float x = bb.x + pad;
        for (const TouchButton& b : row) {
            gfx_.button(Rect{x, y, bw, bh}, b.label, b.action, ButtonStyle::Ghost, b.enabled, 15);
            x += bw + gap;
        }
    };
    drawRow(row1, bb.y + 6.0f);
    drawRow(row2, bb.y + 6.0f + bh + gap);
}

void App::drawKeyValue(const std::string& key, const std::string& value, float x, float y, Color valueColor) {
    gfx_.text(FontId::Pixel, 19, x, y, pal::TextDim, key, TextAlign::Left);
    gfx_.text(FontId::Pixel, 20, x + 300, y, valueColor, value, TextAlign::Right);
}

static SpriteId languageFlagSprite(Lang lang) {
    switch (lang) {
        case Lang::Russian: return SpriteId::FlagRU;
        case Lang::English: return SpriteId::FlagEN;
        case Lang::German: return SpriteId::FlagDE;
        case Lang::Kazakh: return SpriteId::FlagKK;
        case Lang::Chinese: return SpriteId::FlagCN;
        default: return SpriteId::FlagEN;
    }
}

void App::drawLanguageSwitcher() {
    const Lang active = language_;
    const Rect btn{1116.0f, 17.0f, 108.0f, 32.0f};
    langButtonRect_ = btn;
    const bool btnHover = gfx_.mouseIn(btn);
    const bool open = langMenuOpen_;

    gfx_.fillRect(btn, open ? rgba(15, 59, 70, 248) : (btnHover ? pal::PanelHi : rgba(5, 19, 28, 235)));
    gfx_.rectOutline(btn, (open || btnHover) ? pal::CyanBright : pal::BorderHi, open ? 1.5f : 1.0f);
    if (btnHover || open) gfx_.glow(btn.cx(), btn.cy(), 76.0f, withAlpha(pal::Cyan, 26), 1.0f);
    gfx_.sprite(languageFlagSprite(active), btn.x + 8.0f, btn.y + 8.0f, 1.0f);
    gfx_.text(FontId::Pixel, 19, btn.x + 39.0f, btn.y + 5.0f, (open || btnHover) ? pal::White : pal::CyanBright,
              languageShortLabel(active));
    const float chx = btn.right() - 16.0f, chy = btn.cy();
    const Color chc = (open || btnHover) ? pal::White : pal::Cyan;
    if (open) {
        gfx_.line(chx - 4.0f, chy + 2.0f, chx, chy - 2.0f, chc, 1.5f);
        gfx_.line(chx, chy - 2.0f, chx + 4.0f, chy + 2.0f, chc, 1.5f);
    } else {
        gfx_.line(chx - 4.0f, chy - 2.0f, chx, chy + 2.0f, chc, 1.5f);
        gfx_.line(chx, chy + 2.0f, chx + 4.0f, chy - 2.0f, chc, 1.5f);
    }
    gfx_.hitRegion(btn, ACT_LANG_TOGGLE, true);

    if (!open) {
        langPopupRect_ = Rect{};
        return;
    }

    const float rowH = 34.0f;
    const Rect popup{btn.right() - 208.0f, btn.bottom() + 4.0f, 208.0f, rowH * LANG_COUNT + 10.0f};
    langPopupRect_ = popup;
    gfx_.panel(popup, rgba(4, 15, 23, 249), pal::BorderHi, true);
    // Swallow clicks on the popup frame so they never fall through to the
    // event board or the main menu behind it.
    gfx_.hitRegion(popup, ACT_NONE, true);
    for (int i = 0; i < LANG_COUNT; ++i) {
        const Lang lang = static_cast<Lang>(i);
        const Rect row{popup.x + 6.0f, popup.y + 5.0f + i * rowH, popup.w - 12.0f, rowH - 2.0f};
        const bool selected = active == lang;
        const bool hover = gfx_.mouseIn(row);
        if (selected) gfx_.fillRect(row, rgba(17, 73, 82, 240));
        else if (hover) gfx_.fillRect(row, pal::PanelHi);
        if (selected || hover) gfx_.fillRect(Rect{row.x, row.y, 3.0f, row.h}, selected ? pal::CyanBright : pal::Cyan);
        gfx_.sprite(languageFlagSprite(lang), row.x + 10.0f, row.y + 7.0f, 1.0f);
        gfx_.text(FontId::Regular, 18, row.x + 44.0f, row.y + 4.0f,
                  selected ? pal::White : (hover ? pal::CyanBright : pal::Text), languageNativeName(lang));
        gfx_.text(FontId::Pixel, 16, row.right() - 10.0f, row.y + 7.0f,
                  selected ? pal::CyanBright : pal::TextMuted, languageShortLabel(lang), TextAlign::Right);
        gfx_.hitRegion(row, ACT_LANG_PICK + i, true);
    }
}

// ---------------------------------------------------------------------------
// Main menu
// ---------------------------------------------------------------------------

void App::eventBoardScrollBy(float delta) {
    eventBoardScroll_ = clampF(eventBoardScroll_ + delta, 0.0f, eventBoardMaxScroll_);
}

void App::eventBoardDragTo(float mouseY) {
    if (eventBoardMaxScroll_ <= 0.0f || eventBoardTrack_.h <= 0.0f || eventBoardThumb_.h <= 0.0f) return;
    const float usable = std::max(1.0f, eventBoardTrack_.h - eventBoardThumb_.h);
    const float thumbY = mouseY - eventBoardDragGrab_;
    const float frac = clampF((thumbY - eventBoardTrack_.y) / usable, 0.0f, 1.0f);
    eventBoardScroll_ = frac * eventBoardMaxScroll_;
}

void App::drawMenu() {
    const EventDef* liveEvent = activeEvent(eventNow());
    // A live event may theme the menu; register new backgrounds here.
    SDL_Texture* themed = nullptr;
    if (liveEvent && !liveEvent->bg.empty() && liveEvent->bg == "transport") themed = gfx_.transportBg();
    SDL_Texture* menuBg = themed ? themed : gfx_.titleBg();
    gfx_.drawBackground(menuBg, liveEvent ? 0.18f : 0.14f);
    gfx_.gradientRect(Rect{0, 0, 790, SCREEN_H}, rgba(2, 7, 13, 246), rgba(2, 7, 13, 0), true);
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 74}, rgba(2, 7, 13, 220), rgba(2, 7, 13, 0), false);
    gfx_.gradientRect(Rect{0, SCREEN_H - 92, SCREEN_W, 92}, rgba(2, 7, 13, 0), rgba(2, 7, 13, 235), false);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.85f, 1.0f);
    gfx_.vignette(0.42f);

    gfx_.text(FontId::Pixel, 19, 56, 24, pal::Cyan,
              "СИСТЕМА НЕКРОПОЛИС // ПЛАНЕТА ТРИТОН // ПОЛЕВОЙ КОДЕКС 01", TextAlign::Left);
    gfx_.text(FontId::Pixel, 19, 1104, 24, pal::TextDim,
              "ГЛУБИННЫЙ СРЕЗ: 11 480 М // ДАВЛЕНИЕ: 114.6 МПА", TextAlign::Right);
    gfx_.fillRect(Rect{56, 52, 1168, 1}, withAlpha(pal::Border, 190));

    // Expedition reticle.
    float ex = 102.0f, ey = 102.0f;
    gfx_.glow(ex, ey, 52.0f, withAlpha(pal::Cyan, 65), 1.0f);
    gfx_.ring(ex, ey, 27.0f, pal::Cyan, 1.5f);
    gfx_.ring(ex, ey, 19.0f, withAlpha(pal::Cyan, 150), 1.0f);
    gfx_.circle(ex, ey, 4.2f, pal::CyanBright);
    for (int i = 0; i < 4; ++i) {
        float ang = i * 1.570796f;
        float c = std::cos(ang), s = std::sin(ang);
        gfx_.line(ex + c * 20.0f, ey + s * 20.0f, ex + c * 31.0f, ey + s * 31.0f, pal::Cyan, 2.0f);
        gfx_.line(ex - c * 20.0f, ey - s * 20.0f, ex - c * 31.0f, ey - s * 31.0f, withAlpha(pal::Cyan, 120), 1.0f);
    }
    gfx_.text(FontId::Pixel, 23, 146, 79, pal::Text, "АРХИВ ЭКСПЕДИЦИИ «КАЛЛИСТО-II»");
    gfx_.text(FontId::Pixel, 23, 146, 108, pal::Green, "СТАТУС ИЗЛУЧЕНИЯ: АКТИВНО");

    // Logo.
    gfx_.glow(300, 212, 330.0f, withAlpha(pal::Cyan, 34), 1.0f);
    gfx_.text(FontId::Bold, 146, 68, 154, rgba(26, 152, 162, 230), "ТРИТОН", TextAlign::Left, false);
    gfx_.text(FontId::Bold, 146, 64, 150, pal::White, "ТРИТОН", TextAlign::Left, true);

    gfx_.gradientRect(Rect{64, 304, 528, 44}, rgba(22, 108, 112, 244), rgba(8, 40, 50, 238), true);
    gfx_.fillRect(Rect{64, 304, 4, 44}, pal::CyanBright);
    gfx_.text(FontId::Bold, 32, 84, 309, pal::White, "ГЛУБИНЫ ТРИТИЯ", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 23, 614, 314, pal::Cyan, "// ПОГРУЖЕНИЕ", TextAlign::Left);

    // Tagline.
    gfx_.panel(Rect{64, 364, 622, 68}, rgba(5, 17, 25, 225), pal::Border, false);
    gfx_.fillRect(Rect{64, 364, 3, 68}, pal::Teal);
    gfx_.textWrapped(FontId::Regular, 19, 84, 378, 586, pal::Text,
                     "«Технологический океанический мир, где память стала топливом, а хор — вирусом.»", 4.0f);

    static const char* labels[4] = {"ВОЙТИ В ДОК «КАЛЛИСТО-II»", "АРХИВ ГЛУБИН", "КАК ИГРАТЬ", "ВЫХОД"};
    static const int actions[4] = {ACT_MENU_DIVE, ACT_MENU_ARCHIVE, ACT_MENU_HELP, ACT_MENU_QUIT};
    for (int i = 0; i < 4; ++i) {
        gfx_.button(Rect{64, 448 + i * 57, 452, 49}, labels[i], actions[i], ButtonStyle::Menu, true, 24,
                    menuIndex_ == i);
    }

    // Event board: wall-clock events (active first, soonest start next) and
    // the 15 Story Mode expeditions below them. The block is fixed-height and
    // scrolls with the mouse wheel or its draggable scrollbar.
    {
        struct BoardRow {
            const EventDef* ev;
            bool active = false;
            int untilStart = 0;
        };
        const std::time_t now = eventNow();
        std::vector<BoardRow> rows;
        for (const EventDef& ev : eventDefs()) {
            const bool active = eventDefActiveAt(ev, now);
            if (!active && ev.window == EventWindow::Range && now >= ev.endEpoch) continue;  // finished one-off
            rows.push_back(BoardRow{&ev, active, eventDefSecondsUntilStart(ev, now)});
        }
        std::sort(rows.begin(), rows.end(), [](const BoardRow& a, const BoardRow& b) {
            if (a.active != b.active) return a.active;
            return a.untilStart < b.untilStart;
        });
        const int count = static_cast<int>(rows.size());
        if (count > 0) {
            const float panelH = savedRun_.valid ? 242.0f : 360.0f;
            Rect panel{820, 84, 404, panelH};
            gfx_.panel(panel, rgba(4, 15, 23, 234), pal::Border, true);
            gfx_.text(FontId::Pixel, 21, panel.x + 16, panel.y + 9, pal::Cyan, "СОБЫТИЯ");
            gfx_.button(Rect{panel.right() - 170.0f, panel.y + 5.0f, 158.0f, 25.0f}, "ЭКСПЕДИЦИИ [E]",
                        ACT_STORY_OPEN, ButtonStyle::Small, true, 14);

            const float headerH = 38.0f;
            Rect viewport{panel.x + 2.0f, panel.y + headerH, panel.w - 2.0f, panel.h - headerH - 6.0f};
            const float globalRowH = 92.0f;
            const float gap = 8.0f;
            const float sectionH = 30.0f;
            const float storyRowH = 58.0f;
            const float storyGap = 6.0f;
            // Only expeditions that are already open are listed here; locked
            // ones stay exclusively on the «Экспедиции» board with their
            // requirements and progression.
            std::vector<int> storyRows;
            for (int i = 0; i < STORY_EVENT_COUNT; ++i)
                if (storyEventUnlocked(profile_.story, profile_, i)) storyRows.push_back(i);
            const bool storyEmpty = storyRows.empty();
            float contentH = 4.0f;
            contentH += static_cast<float>(count) * (globalRowH + gap);
            contentH += sectionH + (storyEmpty ? 26.0f : 0.0f);
            contentH += static_cast<float>(storyRows.size()) * (storyRowH + storyGap);
            eventBoardContentH_ = contentH;
            eventBoardMaxScroll_ = std::max(0.0f, contentH - viewport.h);
            eventBoardScroll_ = clampF(eventBoardScroll_, 0.0f, eventBoardMaxScroll_);
            eventBoardPanel_ = panel;
            eventBoardViewport_ = viewport;
            eventBoardTrack_ = Rect{};
            eventBoardThumb_ = Rect{};
            const float contentW = viewport.w - 16.0f;
            gfx_.pushClip(Rect{viewport.x, viewport.y, contentW, viewport.h});
            float y = viewport.y - eventBoardScroll_ + 4.0f;

            for (int i = 0; i < count; ++i) {
                const BoardRow& entry = rows[static_cast<size_t>(i)];
                const EventDef& ev = *entry.ev;
                Rect row{panel.x + 12.0f, y, panel.w - 38.0f, globalRowH};
                const bool visible = row.bottom() > viewport.y && row.y < viewport.bottom();
                if (visible) {
                    const bool active = entry.active;
                    const bool fullyVisible = row.y >= viewport.y && row.bottom() <= viewport.bottom();
                    if (active) gfx_.glow(row.cx(), row.cy(), row.w * 0.55f, withAlpha(pal::Cyan, 22), 1.0f);
                    gfx_.panel(row, active ? rgba(9, 36, 46, 238) : rgba(4, 14, 22, 228),
                               active ? pal::CyanBright : pal::Border, true);
                    if (active) gfx_.fillRect(Rect{row.x, row.y, 3, row.h}, pal::CyanBright);
                    gfx_.text(FontId::Pixel, 18, row.x + 12, row.y + 8.0f,
                              active ? pal::CyanBright : pal::TextDim, ev.name);
                    gfx_.text(FontId::Pixel, 14, row.x + 12, row.y + 30.0f, pal::TextDim, ev.company);
                    // Cooldown events read their clock from the profile, not the
                    // wall time: ready, or minutes left on the winch.
                    std::string timerText;
                    Color timerColor = active ? pal::Amber : pal::Text;
                    std::string rangeText = eventTimeRangeText(ev);
                    int buttonAction = ACT_MENU_EVENT;
                    const char* buttonLabel = active ? "ОТКРЫТЬ [B]" : "ОЖИДАНИЕ";
                    bool buttonEnabled = active;
                    if (ev.window == EventWindow::Cooldown) {
                        const int left = abyssalCooldownLeft(profile_, now);
                        if (left <= 0) {
                            timerText = tr("ГОТОВО К ПОГРУЖЕНИЮ");
                            timerColor = pal::Green;
                        } else {
                            timerText = fmt("ПЕРЕЗАРЯДКА %s", countdownText(left).c_str());
                            timerColor = pal::Amber;
                        }
                        rangeText = tr("КУЛДАУН 1 ЧАС ПОСЛЕ ЗАПЛЫВА");
                        buttonAction = ACT_ABYSSAL_OPEN;
                        buttonLabel = left <= 0 ? "ОТКРЫТЬ [B]" : "БРИФИНГ";
                        buttonEnabled = true;
                    } else {
                        timerText = eventTimerText(ev, now, active, entry.untilStart);
                    }
                    gfx_.text(FontId::Pixel, 19, row.x + 12, row.y + 50.0f, timerColor, timerText);
                    gfx_.text(FontId::Pixel, 13, row.x + 12, row.y + 74.0f, pal::TextMuted, rangeText);
                    // Only events with a target screen get the action button.
                    if (!ev.screen.empty() && fullyVisible) {
                        gfx_.button(Rect{row.right() - 136, row.y + 8.0f, 124, 32.0f}, buttonLabel, buttonAction,
                                    ButtonStyle::Primary, buttonEnabled, 16);
                    }
                }
                y += globalRowH + gap;
            }

            {
                Rect sec{panel.x + 12.0f, y, panel.w - 38.0f, sectionH};
                if (sec.bottom() > viewport.y && sec.y < viewport.bottom()) {
                    gfx_.fillRect(Rect{sec.x, sec.y + 14.0f, sec.w, 1.0f}, withAlpha(pal::Border, 180));
                    gfx_.text(FontId::Pixel, 18, sec.x + 2.0f, sec.y + 3.0f, pal::Cyan,
                              "ЭКСПЕДИЦИИ · 15 СОБЫТИЙ");
                    gfx_.text(FontId::Pixel, 14, sec.right(), sec.y + 8.0f, pal::TextDim,
                              fmt("ОТКРЫТО: %d / %d", static_cast<int>(storyRows.size()), STORY_EVENT_COUNT),
                              TextAlign::Right);
                }
                y += sectionH;
                if (storyEmpty) {
                    gfx_.text(FontId::Pixel, 14, panel.x + 14.0f, y + 2.0f, pal::TextMuted,
                              tr("Первая экспедиция откроется после первой открытой хроники."));
                    y += 26.0f;
                }
            }

            for (int i : storyRows) {
                const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(i)];
                Rect row{panel.x + 12.0f, y, panel.w - 38.0f, storyRowH};
                if (row.bottom() > viewport.y && row.y < viewport.bottom()) {
                    Color stc = pal::TextDim;
                    const bool unlocked = true;
                    const std::string status = storyEventStatusText(profile_.story, profile_, i, now, stc);
                    const Rect hit{row.x, std::max(row.y, viewport.y), row.w,
                                   std::min(row.bottom(), viewport.bottom()) - std::max(row.y, viewport.y)};
                    const bool hover = gfx_.mouseIn(hit);
                    gfx_.panel(row,
                               hover ? rgba(10, 39, 50, 242)
                                     : (unlocked ? rgba(5, 20, 29, 234) : rgba(4, 14, 22, 224)),
                               hover ? d.accent : pal::Border, true);
                    gfx_.fillRect(Rect{row.x, row.y, 3.0f, row.h},
                                  unlocked ? d.accent : withAlpha(d.accent, 80));
                    gfx_.text(FontId::Pixel, 15, row.x + 10.0f, row.y + 8.0f,
                              unlocked ? pal::Cyan : pal::TextMuted, fmt("%02d", i + 1));
                    const float stw = gfx_.textWidth(FontId::Pixel, 13, status);
                    int nameFs = 18;
                    while (nameFs > 11 &&
                           gfx_.textWidth(FontId::Pixel, nameFs, d.name) > row.w - 44.0f - stw - 12.0f)
                        --nameFs;
                    gfx_.text(FontId::Pixel, nameFs, row.x + 38.0f, row.y + 6.0f,
                              unlocked ? pal::Text : pal::TextMuted, d.name);
                    gfx_.text(FontId::Pixel, 13, row.right() - 8.0f, row.y + 10.0f, stc, status,
                              TextAlign::Right);
                    gfx_.text(FontId::Pixel, 12, row.x + 38.0f, row.y + 32.0f, pal::TextMuted, d.world);
                    if (hit.h > 6.0f) gfx_.hitRegion(hit, ACT_STORY_SELECT + i, true);
                }
                y += storyRowH + storyGap;
            }
            gfx_.popClip();

            if (eventBoardMaxScroll_ > 0.5f) {
                Rect track{panel.right() - 15.0f, viewport.y + 3.0f, 7.0f, viewport.h - 6.0f};
                float thumbH = std::max(26.0f, track.h * viewport.h / std::max(1.0f, contentH));
                thumbH = std::min(thumbH, track.h);
                const float thumbY =
                    track.y + (track.h - thumbH) * (eventBoardScroll_ / eventBoardMaxScroll_);
                Rect thumb{track.x, thumbY, track.w, thumbH};
                eventBoardTrack_ = track;
                eventBoardThumb_ = thumb;
                gfx_.fillRect(track, rgba(7, 23, 33, 235));
                gfx_.rectOutline(track, withAlpha(pal::Border, 170), 1.0f);
                const bool hot = eventBoardDragging_ || gfx_.mouseIn(thumb);
                gfx_.fillRect(thumb, hot ? pal::CyanBright : pal::Teal);
                gfx_.rectOutline(thumb, hot ? pal::White : withAlpha(pal::Cyan, 190), 1.0f);
            }
        }
    }

    // Programme summary card. A suspended dive takes over the journal block:
    // it shows a live-captured thumbnail of the level and a one-click resume.
    if (savedRun_.valid) {
        Rect info{820, 336, 404, 328};
        gfx_.panel(info, rgba(4, 15, 23, 234), pal::Border, true);
        gfx_.text(FontId::Pixel, 21, info.x + 16, info.y + 9, pal::Cyan, "ЖУРНАЛ ПРОГРАММЫ «ТРИТОН»");
        gfx_.text(FontId::Pixel, 18, info.right() - 16, info.y + 12, pal::Green, "СОХРАНЕНО", TextAlign::Right);

        const Rect thumb{info.x + 22, info.y + 36, RUN_THUMBNAIL_W, RUN_THUMBNAIL_H};
        gfx_.fillRect(thumb, rgba(2, 9, 16, 255));
        if (savedRunThumbnail_) gfx_.drawTexture(savedRunThumbnail_, thumb);
        gfx_.rectOutline(thumb, pal::BorderHi, 1.0f);
        gfx_.cornerBrackets(thumb, withAlpha(pal::CyanBright, 190), 10.0f, 1.5f);

        const Rect cont{thumb.x, thumb.bottom() + 8.0f, thumb.w, 36.0f};
        gfx_.button(cont, "ПРОДОЛЖИТЬ [C]", ACT_MENU_CONTINUE, ButtonStyle::Primary, true, 21);
        const std::string status = savedRunStatusLine(savedRun_);
        int statusFont = 17;
        while (statusFont > 11 && gfx_.textWidth(FontId::Pixel, statusFont, status) > thumb.w) --statusFont;
        gfx_.text(FontId::Pixel, statusFont, info.cx(), cont.bottom() + 5.0f, pal::TextDim, status,
                  TextAlign::Center);
    } else {
        Rect info{820, 466, 404, 198};
        gfx_.panel(info, rgba(4, 15, 23, 230), pal::Border, true);
        gfx_.text(FontId::Pixel, 21, info.x + 16, info.y + 12, pal::Cyan, "ЖУРНАЛ ПРОГРАММЫ «ТРИТОН»");
        float ly = info.y + 44;
        gfx_.text(FontId::Pixel, 21, info.x + 18, ly, pal::Text, fmt("ТРИТИЙ НА СКЛАДЕ: %d", profile_.bank));
        ly += 27;
        gfx_.text(FontId::Pixel, 20, info.x + 18, ly, pal::Text,
                  fmt("ПОГРУЖЕНИЙ: %d // ГЛУБИНА: %d / 9", profile_.runs, profile_.bestDepth));
        ly += 26;
        gfx_.text(FontId::Pixel, 20, info.x + 18, ly, pal::Text,
                  fmt("АРХИВ: %d / 16 // КОНЦОВКИ: %d / 3", loreUnlockedCount(profile_), popcount3(profile_.endingsMask)));
        ly += 27;
        const int menuIntegrity = clampInt(profile_.stationIntegrity, 0, STATION_MAX_INTEGRITY);
        const StationTier menuTier = stationTier(menuIntegrity);
        gfx_.text(FontId::Pixel, 19, info.x + 18, ly, stationTierColor(menuTier),
                  fmt("СТАНЦИЯ: %d%% // %s", menuIntegrity, stationTierName(menuTier)));
        ly += 26;
        gfx_.text(FontId::Pixel, 15, info.x + 18, ly, pal::TextDim,
                  "СИГНАЛ ПЕРЕХВАЧЕН · БАЗА 02-В · СЕКТОР НЕКРОПОЛИС");
    }

    gfx_.text(FontId::Pixel, 16, 56, 694, pal::TextMuted, "КСЕНОМОРФОЛОГИЯ / ЭКЗИСТЕНЦИАЛЬНЫЙ АНАЛИЗ · v1.0");
    gfx_.text(FontId::Pixel, 16, 1224, 694, pal::TextMuted, "F10 — ЗВУК · F11 — ПОЛНЫЙ ЭКРАН", TextAlign::Right);
    drawLanguageSwitcher();
}

// ---------------------------------------------------------------------------
// Shuttle selection
// ---------------------------------------------------------------------------

void App::drawShuttle() {
    const bool hasContract =
        contractIndex_ >= 0 && contractIndex_ < static_cast<int>(contractDefs().size());
    const ContractDef* contract =
        hasContract ? &contractDefs()[static_cast<size_t>(contractIndex_)] : nullptr;
    SDL_Texture* bg = gfx_.titleBg();
    if (contract) {
        if (contract->mode == GameMode::LavaReefs && gfx_.lavaBg()) bg = gfx_.lavaBg();
        else if (gfx_.transportBg()) bg = gfx_.transportBg();
    }
    gfx_.drawBackground(bg, 0.62f);
    // During the dive intro every dock element dissolves, leaving only the
    // water and the shuttle itself (see drawDiveOverlay).
    const bool diving = diveAnimActive_;
    if (diving) gfx_.pushAlpha(1.0f - clampF(diveT_ / DIVE_FADE_T, 0.0f, 1.0f));
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 130}, rgba(2, 7, 13, 225), rgba(2, 7, 13, 60), false);
    gfx_.gradientRect(Rect{0, 520, SCREEN_W, 200}, rgba(2, 7, 13, 0), rgba(2, 7, 13, 230), false);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.55f, 0.9f);
    gfx_.vignette(0.35f);

    gfx_.text(FontId::Bold, 52, 48, 28, pal::White, "ВЫБОР ЧЕЛНОКА", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 23, 50, 92, pal::Cyan,
              contract ? "ПОРТОВЫЙ ДОК «КАЛЛИСТО-II» // КОНТРАКТ ТРАНСПОРТНОЙ КОМПАНИИ"
                       : (abyssalPending_ ? "ПОРТОВЫЙ ДОК «КАЛЛИСТО-II» // ПОГРУЖЕНИЕ В АБИССАЛЬ"
                                          : "ПОРТОВЫЙ ДОК «КАЛЛИСТО-II» // ПОДГОТОВКА К ПОГРУЖЕНИЮ"));
    if (contract) {
        gfx_.text(FontId::Pixel, 24, 1232, 40, contract->color, fmt("КОНТРАКТ: %s", contract->name.c_str()),
                  TextAlign::Right, true);
        gfx_.text(FontId::Pixel, 18, 1232, 76, pal::TextDim,
                  fmt("ФРАХТ: %d · НА СКЛАДЕ: %d", contract->fee, profile_.bank), TextAlign::Right);
    } else if (abyssalPending_) {
        gfx_.text(FontId::Pixel, 24, 1232, 40, rgba(83, 214, 196), tr("АБИССАЛЬ // ВЫСАДКА"), TextAlign::Right, true);
        gfx_.text(FontId::Pixel, 18, 1232, 76, pal::TextDim, tr("КУЛДАУН ПОСЛЕ ЗАПЛЫВА: 1 ЧАС"), TextAlign::Right);
    }
    gfx_.fillRect(Rect{48, 124, 1184, 1}, withAlpha(pal::Border, 200));

    const auto& shuttles = shuttleDefs();
    const float cw = 224.0f, ch = 478.0f, gap = 16.0f, y0 = 134.0f, x0 = 48.0f;
    for (int i = 0; i < static_cast<int>(shuttles.size()); ++i) {
        const ShuttleDef& sh = shuttles[static_cast<size_t>(i)];
        Rect r{x0 + i * (cw + gap), y0, cw, ch};
        const bool unlocked = shuttleUnlocked(profile_, i);
        bool sel = (i == shuttleSelected_) && unlocked;
        bool hover = unlocked && gfx_.mouseIn(r);
        gfx_.fillRect(r, !unlocked ? rgba(3, 10, 16, 235)
                                  : (sel ? rgba(9, 36, 46, 246) : (hover ? pal::PanelHi : rgba(5, 20, 29, 232))));
        if (sel) gfx_.glow(r.cx(), r.y + ch * 0.36f, 200.0f, withAlpha(sh.accent, 38), 1.0f);
        gfx_.rectOutline(r, sel ? sh.accent : (!unlocked ? pal::Border : (hover ? pal::BorderHi : pal::Border)),
                         sel ? 2.0f : 1.0f);
        gfx_.fillRect(Rect{r.x, r.y, r.w, 3},
                      !unlocked ? pal::TextMuted : (sel ? sh.accent : (hover ? pal::Cyan : pal::Teal)));
        if (sel) gfx_.cornerBrackets(r, sh.accent, 12.0f, 2.0f);

        float tx = r.x + 14.0f, ty = r.y + 13.0f;
        gfx_.text(FontId::Pixel, 16, tx, ty, unlocked ? sh.accent : pal::TextMuted, fmt("%02d // КЛАСС", i + 1));
        gfx_.text(FontId::Bold, 24, tx, ty + 23, sel ? pal::White : (unlocked ? pal::Text : pal::TextMuted), sh.name,
                  TextAlign::Left, true);
        float roleH = gfx_.textWrapped(FontId::Regular, 13, tx, ty + 59, cw - 28,
                                       unlocked ? pal::TextDim : pal::TextMuted, sh.role, 1.5f);
        (void)roleH;

        float spriteBottom = r.y + 164.0f;
        const bool shipAirborne = diving && i == shuttleSelected_;
        if (!shipAirborne) {
            // During the dive intro the selected shuttle has already "cast off"
            // and is drawn by drawDiveOverlay instead.
            gfx_.glow(r.cx(), spriteBottom - 30.0f, 78.0f,
                      withAlpha(unlocked ? (sel ? sh.accent : pal::Teal) : pal::TextMuted, sel ? 80 : 38), 1.0f);
            gfx_.spriteAnchored(sh.shipSprite, r.cx(), spriteBottom, 2.0f,
                                !unlocked ? rgba(105, 125, 135, 255) : (sel ? pal::White : rgba(205, 225, 230, 255)));
        }
        gfx_.fillRect(Rect{tx, r.y + 178, cw - 28, 1}, withAlpha(pal::Border, 210));

        float descH = gfx_.textWrapped(FontId::Regular, 13, tx, r.y + 186, cw - 28,
                                       unlocked ? pal::TextDim : pal::TextMuted, sh.desc, 1.6f);
        float y = r.y + 186 + descH + 8.0f;
        if (!unlocked) {
            gfx_.fillRect(Rect{tx, y, cw - 28, 1}, withAlpha(pal::Border, 200));
            y += 12.0f;
            gfx_.text(FontId::Pixel, 18, tx, y, pal::Amber, "ЧЕЛНОК ЗАКРЫТ");
            y += 26.0f;
            float reqH = gfx_.textWrapped(FontId::Regular, 14, tx, y, cw - 28, pal::Text, sh.unlockDesc, 2.0f);
            y += reqH + 8.0f;
            gfx_.text(FontId::Pixel, 15, tx, y, pal::Amber, shuttleUnlockProgressText(profile_, i));
            y += 28.0f;
            gfx_.fillRect(Rect{tx, y, cw - 28, 1}, withAlpha(pal::Border, 180));
            y += 9.0f;
            gfx_.textWrapped(FontId::Pixel, 13, tx, y, cw - 28, pal::TextMuted,
                             fmt("ОТКРОЕТСЯ: [Q] %s · [X] %s", sh.abilityName.c_str(), sh.ultimateName.c_str()), 1.2f);
        } else {
            const std::string* bonuses[3] = {&sh.bonus1, &sh.bonus2, &sh.bonus3};
            for (int k = 0; k < 3; ++k) {
                const std::string& b = *bonuses[k];
                if (b.empty()) continue;
                Color bc = isNegativeBonus(i, k) ? pal::Red : pal::Green;
                float bh = gfx_.textWrapped(FontId::Pixel, 15, tx, y, cw - 28, bc, b, 0.8f);
                y += bh + 1.0f;
            }
            y += 5.0f;
            gfx_.fillRect(Rect{tx, y, cw - 28, 1}, withAlpha(pal::Border, 200));
            y += 8.0f;
            auto abilityBlock = [&](const char* key, const std::string& nm, const std::string& ds) {
                float h = gfx_.textWrapped(FontId::Pixel, 15, tx, y, cw - 28, sh.accent,
                                           fmt("[%s] %s", key, nm.c_str()), 0.8f);
                y += h + 1.0f;
                float dh = gfx_.textWrapped(FontId::Regular, 12, tx, y, cw - 28, pal::TextDim, ds, 1.2f);
                y += dh + 5.0f;
            };
            abilityBlock("Q", sh.abilityName, sh.abilityDesc);
            abilityBlock("X", sh.ultimateName, sh.ultimateDesc);
        }
        if (sel) {
            gfx_.circle(r.x + r.w - 22.0f, r.y + 24.0f, 8.0f, sh.accent);
            gfx_.circle(r.x + r.w - 22.0f, r.y + 24.0f, 4.0f, pal::BgDeep);
        } else if (!unlocked) {
            gfx_.sprite(SpriteId::IconLock, r.x + r.w - 30.0f, r.y + 16.0f, 0.95f, pal::Red);
        }
        gfx_.hitRegion(r, ACT_SHUTTLE_PICK + i, true);
    }

    const std::string briefText =
        contract ? fmt("%s Фрахт: %d трития.", contract->objective.c_str(), contract->fee)
                 : std::string("«У тебя один челнок, девять секторов и один шанс услышать, что поёт в глубине. Не "
                               "заставляй меня ждать ещё одну потерянную экспедицию.»");
    gfx_.text(FontId::Pixel, 15, 48, 619, pal::TextDim,
              contract ? "БРИФИНГ ТРАНСПОРТНОЙ КОМПАНИИ" : "БРИФИНГ КАПИТАНА ТОРРЕС");
    gfx_.textWrapped(FontId::Regular, 14, 286, 619, 946, pal::Text, briefText, 1.5f);

    const bool selectedUnlocked = shuttleUnlocked(profile_, shuttleSelected_);
    gfx_.button(Rect{48, 644, 340, 50}, contract ? "ПОДПИСАТЬ [Enter]" : "НАЧАТЬ ПОГРУЖЕНИЕ [Enter]",
                ACT_SHUTTLE_START, ButtonStyle::Primary, selectedUnlocked, 22);
    gfx_.button(Rect{402, 644, 150, 50}, "НАЗАД [Esc]", ACT_SHUTTLE_BACK, ButtonStyle::Ghost, true, 20);
    gfx_.text(FontId::Pixel, 20, 1232, 660, pal::TextDim,
              contract ? fmt("ВЫБРАН: %s // ГОТОВ К СТАРТУ",
                             shuttles[static_cast<size_t>(shuttleSelected_)].name.c_str())
                       : fmt("ВЫБРАН: %s // СЕКТОР 01 ЖДЁТ",
                             shuttles[static_cast<size_t>(shuttleSelected_)].name.c_str()),
              TextAlign::Right);
    if (hubToastTime_ > 0.0f && !hubToast_.empty()) {
        float tw = gfx_.textWidth(FontId::Pixel, 21, hubToast_) + 36.0f;
        Rect tr{640 - tw * 0.5f, 120, tw, 34};
        gfx_.fillRect(tr, rgba(8, 38, 46, 245));
        gfx_.rectOutline(tr, pal::BorderHi, 1.0f);
        gfx_.text(FontId::Pixel, 21, tr.cx(), tr.y + 6, hubToastColor_, hubToast_, TextAlign::Center, true);
    }
    if (diving) {
        gfx_.popAlpha();
        drawDiveOverlay();
    }
}

// ---------------------------------------------------------------------------
// Dive intro cutscene overlay
// ---------------------------------------------------------------------------

void App::drawDiveOverlay() {
    const auto& shuttles = shuttleDefs();
    const ShuttleDef& sh = shuttles[static_cast<size_t>(clampInt(shuttleSelected_, 0, static_cast<int>(shuttles.size()) - 1))];

    // The water grows darker as the shuttle sinks away from the dock lights.
    const float veil = clampF((diveT_ - DIVE_MOVE_T0) / (DIVE_SINK_T0 - DIVE_MOVE_T0), 0.0f, 1.0f);
    if (veil > 0.0f) gfx_.fillRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(1, 6, 12, static_cast<int>(veil * 70)));

    // Ambient bubbles quicken for the descent.
    const float ramp = clampF(diveT_ / DIVE_ANIM_T, 0.0f, 1.0f);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.55f + 0.45f * ramp, 0.9f + 0.7f * ramp);

    // Exhaust bubbles released by the hull while it sinks.
    for (const DiveBubble& b : diveBubbles_) {
        const float p = 1.0f - b.life / b.maxLife;
        const int alpha = clampInt(static_cast<int>(
                                       190.0f * clampF(p / 0.12f, 0.0f, 1.0f) *
                                       (1.0f - clampF((p - 0.65f) / 0.35f, 0.0f, 1.0f))),
                                   0, 255);
        if (alpha <= 0) continue;
        gfx_.glow(b.x, b.y, b.r * 4.5f, withAlpha(pal::Cyan, alpha / 2), 1.0f);
        gfx_.circle(b.x, b.y, b.r, rgba(150, 232, 238, std::min(210, alpha + 50)));
        gfx_.ring(b.x, b.y, b.r + 0.8f, withAlpha(pal::CyanBright, std::min(170, alpha / 2)));
    }

    // The shuttle itself: enlarged to the centre, then sinking below the screen.
    const DivePose pose = diveShuttlePose(diveT_);
    const float w = gfx_.spriteW(sh.shipSprite) * pose.scale;
    const float h = gfx_.spriteH(sh.shipSprite) * pose.scale;
    gfx_.glow(pose.cx, pose.cy, w * 0.8f, withAlpha(sh.accent, 40), 1.0f);
    gfx_.sprite(sh.shipSprite, pose.cx - w * 0.5f, pose.cy - h * 0.5f, pose.scale, pal::White, 255, false);
}

// ---------------------------------------------------------------------------
// Station hub
// ---------------------------------------------------------------------------

void App::drawHub() {
    gfx_.drawBackground(gfx_.stationBg(), 0.32f);
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 128}, rgba(2, 8, 14, 235), rgba(2, 8, 14, 70), false);
    gfx_.gradientRect(Rect{0, 0, 800, SCREEN_H}, rgba(2, 8, 14, 100), rgba(2, 8, 14, 0), true);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.45f, 0.75f);
    gfx_.vignette(0.35f);
    const int stationIntegrity = clampInt(profile_.stationIntegrity, 0, STATION_MAX_INTEGRITY);
    const StationTier stationState = stationTier(stationIntegrity);
    if (stationState == StationTier::Critical) {
        const float pulse = 0.5f + 0.5f * std::sin(time_ * 3.4f);
        gfx_.fillRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(150, 12, 28, 14 + static_cast<int>(pulse * 16.0f)));
    } else if (stationState == StationTier::Emergency) {
        gfx_.fillRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(120, 72, 12, 10));
    }

    gfx_.text(FontId::Bold, 36, 48, 23, pal::White, "ОРБИТАЛЬНАЯ СТАНЦИЯ «КАЛЛИСТО-II»", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 21, 50, 72, pal::Cyan,
              "ПОРТОВЫЙ ДОК // ПОСЛЕДНИЙ МАЯК ЧЕЛОВЕЧЕСТВА У КРАЯ БЕЗДНЫ");
    gfx_.text(FontId::Bold, 50, 1232, 15, pal::CyanBright, fmt("%d", profile_.bank), TextAlign::Right, true);
    gfx_.text(FontId::Pixel, 17, 1232, 76, pal::TextDim, "ТРИТИЙ НА СКЛАДЕ", TextAlign::Right);
    gfx_.fillRect(Rect{48, 108, 1184, 1}, withAlpha(pal::Border, 200));

    const int hubSh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
    const ShuttleDef& hubDef = shuttleDefs()[static_cast<size_t>(hubSh)];
    const bool hubUnlocked = shuttleUnlocked(profile_, hubSh);
    gfx_.text(FontId::Pixel, 24, 48, 124, pal::Cyan, "МОДЕРНИЗАЦИЯ ЧЕЛНОКА");
    if (hubToastTime_ > 0.0f && !hubToast_.empty()) {
        int fs = 16;
        while (fs > 11 && gfx_.textWidth(FontId::Pixel, fs, hubToast_) > 470.0f) --fs;
        gfx_.text(FontId::Pixel, fs, 808, 128, hubToastColor_, hubToast_, TextAlign::Right);
    } else {
        gfx_.text(FontId::Pixel, 15, 808, 128, pal::TextMuted,
                  "1–7 — ПОКУПКА · I — СКЛАД · T — АРТЕФАКТЫ · R — РЕМОНТ · ←→ — ЧЕЛНОК",
                  TextAlign::Right);
    }

    // Shuttle tabs: every shuttle has its own upgrade track.
    const float tabX = 48.0f, tabY = 150.0f, tabW = 146.0f, tabH = 44.0f, tabGap = 7.5f;
    for (int i = 0; i < static_cast<int>(shuttleDefs().size()); ++i) {
        const ShuttleDef& sh = shuttleDefs()[static_cast<size_t>(i)];
        const bool locked = !shuttleUnlocked(profile_, i);
        const bool sel = (i == hubSh);
        Rect r{tabX + i * (tabW + tabGap), tabY, tabW, tabH};
        bool hover = gfx_.mouseIn(r);
        gfx_.fillRect(r, sel ? rgba(9, 36, 46, 246)
                             : (locked ? rgba(4, 12, 18, 225)
                                       : (hover ? pal::PanelHi : rgba(6, 21, 30, 232))));
        gfx_.rectOutline(r, sel ? (locked ? pal::BorderHi : sh.accent)
                                : (hover ? pal::BorderHi : pal::Border),
                         sel ? 2.0f : 1.0f);
        gfx_.fillRect(Rect{r.x, r.y, r.w, 3}, locked ? pal::TextMuted : (sel ? sh.accent : pal::Teal));
        gfx_.text(FontId::Pixel, 19, r.x + 10, r.y + 6,
                  locked ? pal::TextMuted : (sel ? pal::White : pal::Text), sh.name);
        gfx_.text(FontId::Pixel, 14, r.x + 10, r.y + 26,
                  locked ? pal::Amber : (sel ? sh.accent : pal::TextDim),
                  locked ? std::string("ЗАКРЫТ") : fmt("УР. %d", totalShuttleUpgrades(profile_, i)));
        if (locked) gfx_.sprite(SpriteId::IconLock, r.x + r.w - 24.0f, r.y + 8.0f, 0.8f, pal::TextMuted);
        gfx_.hitRegion(r, ACT_HUB_SHUTTLE + i, true);
    }

    const auto& upgDefs = upgradeDefs();
    for (int i = 0; i < U_COUNT; ++i) {
        const UpgradeDef& def = upgDefs[static_cast<size_t>(i)];
        int lvl = profile_.upgrades[static_cast<size_t>(hubSh)][static_cast<size_t>(i)];
        int cost = upgradeCost(i, lvl);
        bool maxed = lvl >= def.maxLevel;
        bool canBuy = hubUnlocked && !maxed && profile_.bank >= cost;
        Rect r{48, 204 + i * 53, 760, 50};
        bool hover = gfx_.mouseIn(r);
        gfx_.fillRect(r, (hover && canBuy) ? pal::PanelHi : rgba(6, 21, 30, 228));
        gfx_.rectOutline(r, (hover && canBuy) ? pal::BorderHi : pal::Border, 1.0f);
        gfx_.fillRect(Rect{r.x, r.y, 3, r.h}, hubUnlocked ? hubDef.accent : pal::TextMuted);
        if (hover && canBuy) gfx_.fillRect(Rect{r.x, r.y, 3, r.h}, pal::CyanBright);

        Rect iconFrame{r.x + 10, r.y + 7, 36, 36};
        gfx_.fillRect(iconFrame, rgba(4, 14, 21, 242));
        gfx_.rectOutline(iconFrame, pal::Border, 1.0f);
        gfx_.glow(iconFrame.cx(), iconFrame.cy(), 30.0f, withAlpha(canBuy ? pal::Cyan : pal::TextMuted, 34), 1.0f);
        gfx_.sprite(def.icon, iconFrame.cx() - 11.9f, iconFrame.cy() - 11.9f, 1.7f,
                    canBuy ? Color{255, 255, 255, 255} : rgba(120, 140, 150, 255));

        gfx_.text(FontId::Bold, 19, r.x + 56, r.y + 5, canBuy ? pal::White : (hubUnlocked ? pal::Text : pal::TextMuted),
                  def.name, TextAlign::Left,
                  true);
        gfx_.textWrapped(FontId::Regular, 13, r.x + 56, r.y + 28, 360, hubUnlocked ? pal::TextDim : pal::TextMuted,
                         def.desc, 1.2f);

        for (int k = 0; k < def.maxLevel; ++k) {
            Rect pip{r.x + 438 + k * 16.0f, r.y + 8, 11, 11};
            gfx_.fillRect(pip, k < lvl ? pal::Cyan : rgba(12, 34, 44, 255));
            gfx_.rectOutline(pip, k < lvl ? pal::CyanBright : pal::Border, 1.0f);
        }
        gfx_.text(FontId::Pixel, 15, r.x + 438, r.y + 26, pal::TextDim, fmt("УР. %d / %d", lvl, def.maxLevel));
        std::string label = !hubUnlocked ? "ЗАКРЫТО" : (maxed ? "МАКС." : fmt("КУПИТЬ %d", cost));
        gfx_.button(Rect{r.x + 620, r.y + 8, 126, 34}, label, ACT_HUB_UPGRADE + i, ButtonStyle::Primary, canBuy, 17);
        gfx_.hitRegion(r, ACT_HUB_UPGRADE + i, hubUnlocked && !maxed);
    }

    // Station condition panel: one real integrity scale, its immediate effect
    // on the next dive, the wear forecast and an interactive repair button.
    {
        Rect st{48, 578, 760, 124};
        const Color stateColor = stationTierColor(stationState);
        gfx_.panel(st, rgba(5, 18, 27, 232), withAlpha(stateColor, 180), true);
        gfx_.fillRect(Rect{st.x, st.y, 4, st.h}, stateColor);
        gfx_.text(FontId::Pixel, 20, st.x + 16, st.y + 8, stateColor, "СОСТОЯНИЕ СТАНЦИИ");
        gfx_.text(FontId::Pixel, 19, st.right() - 16, st.y + 8, stateColor, stationTierName(stationState),
                  TextAlign::Right);

        if (stationState == StationTier::Critical) {
            const float pulse = 0.5f + 0.5f * std::sin(time_ * 4.2f);
            gfx_.glow(st.x + 110, st.y + 43, 150.0f,
                      withAlpha(pal::Red, 18 + static_cast<int>(pulse * 22.0f)), 1.0f);
        }
        gfx_.text(FontId::Pixel, 24, st.x + 16, st.y + 31, stateColor, fmt("ЦЕЛОСТНОСТЬ %d%%", stationIntegrity));

        Rect bar{st.x + 16, st.y + 61, 434, 14};
        gfx_.fillRect(bar, rgba(8, 28, 38, 255));
        gfx_.fillRect(Rect{bar.x, bar.y, bar.w * stationIntegrity / 100.0f, bar.h}, stateColor);
        for (int tick : {STATION_CRITICAL_MIN, STATION_EMERGENCY_MIN, STATION_STABLE_MIN}) {
            float tx = bar.x + bar.w * tick / 100.0f;
            gfx_.fillRect(Rect{tx, bar.y, 1.0f, bar.h}, rgba(2, 9, 15, 190));
        }
        gfx_.rectOutline(bar, pal::Border, 1.0f);

        Color effectColor = pal::TextDim;
        std::string effectText;
        switch (stationState) {
            case StationTier::Stable:
                effectColor = pal::Green;
                effectText = fmt("ЭФФЕКТ: +%d К ЗАПАСУ КИСЛОРОДА", STATION_STABLE_OXYGEN);
                break;
            case StationTier::Working:
                effectText = "ЭФФЕКТ: БЕЗ ШТРАФОВ И БОНУСОВ";
                break;
            case StationTier::Emergency:
                effectColor = pal::Amber;
                effectText = fmt("ЭФФЕКТ: −%d КИСЛОРОДА · −%d ЭНЕРГИИ", STATION_EMERGENCY_OXYGEN,
                                 STATION_EMERGENCY_ENERGY);
                break;
            case StationTier::Critical:
                effectColor = pal::Red;
                effectText = fmt("ЭФФЕКТ: −%d КИСЛОРОДА · −%d ЭНЕРГИИ", STATION_CRITICAL_OXYGEN,
                                 STATION_CRITICAL_ENERGY);
                break;
            case StationTier::Collapsed:
                effectColor = pal::Red;
                effectText = "СТАНЦИЯ УНИЧТОЖЕНА";
                break;
        }
        gfx_.text(FontId::Pixel, 17, st.x + 16, st.y + 78, effectColor, effectText);

        const bool collapseThreat = stationState == StationTier::Critical &&
                                    stationIntegrity <= stationMinWear() &&
                                    profile_.bank < STATION_REPAIR_COST;
        if (collapseThreat) {
            gfx_.text(FontId::Pixel, 16, st.x + 16, st.y + 98, pal::Red,
                      "БЕЗ РЕМОНТА СЛЕДУЮЩИЙ СПУСК МОЖЕТ СТАТЬ ПОСЛЕДНИМ");
        } else {
            gfx_.text(FontId::Pixel, 16, st.x + 16, st.y + 98, pal::TextDim,
                      fmt("ИЗНОС: %d + ГЛУБИНА (%d–%d) · ГИБЕЛЬ +%d", STATION_WEAR_BASE, 1,
                          STATION_WEAR_DEPTH_CAP, STATION_WEAR_DEATH));
        }

        const int missing = STATION_MAX_INTEGRITY - stationIntegrity;
        const int affordablePoints = std::max(0, profile_.bank) / STATION_REPAIR_COST;
        const int repairAmount =
            std::min({STATION_REPAIR_STEP, std::max(0, missing), affordablePoints});
        const int repairCost = repairAmount * STATION_REPAIR_COST;
        const bool canRepair = repairAmount > 0;
        std::string repairLabel;
        if (missing <= 0) repairLabel = "ЦЕЛОСТНОСТЬ 100%";
        else if (repairAmount <= 0) repairLabel = fmt("НУЖНО %d ТРИТИЯ", STATION_REPAIR_COST);
        else repairLabel = fmt("РЕМОНТ +%d · %d ТРИТИЯ", repairAmount, repairCost);
        gfx_.button(Rect{st.x + 476, st.y + 38, 268, 42}, repairLabel, ACT_HUB_REPAIR, ButtonStyle::Primary,
                    canRepair, 18);
        gfx_.text(FontId::Pixel, 16, st.x + 610, st.y + 87, canRepair ? pal::CyanBright : pal::TextDim,
                  fmt("%d ТРИТИЯ = +1%% · [R]", STATION_REPAIR_COST),
                  TextAlign::Center);
    }

    // Dossier panel.
    Rect pa{824, 130, 408, 204};
    gfx_.panel(pa, rgba(5, 18, 27, 230), pal::Border, true);
    gfx_.text(FontId::Pixel, 22, pa.x + 16, pa.y + 11, pal::Cyan, "АРХИВ И СТАТИСТИКА");
    int loreCount = loreUnlockedCount(profile_);
    int bestCount = bestiaryCount(profile_);
    auto progressBar = [&](float bx, float by, float bw, int value, int total, Color col) {
        gfx_.fillRect(Rect{bx, by, bw, 6}, rgba(8, 28, 38, 255));
        gfx_.fillRect(Rect{bx, by, bw * std::clamp(value, 0, total) / std::max(1, total), 6}, col);
        gfx_.rectOutline(Rect{bx, by, bw, 6}, pal::Border, 1.0f);
    };
    gfx_.text(FontId::Pixel, 19, pa.x + 16, pa.y + 45, pal::TextDim, "ХРОНИКИ И'ТАРРОВ");
    gfx_.text(FontId::Pixel, 21, pa.x + pa.w - 16, pa.y + 45, pal::CyanBright, fmt("%d / 16", loreCount),
              TextAlign::Right);
    progressBar(pa.x + 16, pa.y + 70, pa.w - 32, loreCount, 16, pal::Teal);
    gfx_.text(FontId::Pixel, 19, pa.x + 16, pa.y + 84, pal::TextDim, "БЕСТИАРИЙ");
    gfx_.text(FontId::Pixel, 21, pa.x + pa.w - 16, pa.y + 84, pal::CyanBright, fmt("%d / %d", bestCount, E_COUNT),
              TextAlign::Right);
    progressBar(pa.x + 16, pa.y + 109, pa.w - 32, bestCount, E_COUNT, pal::Green);
    gfx_.text(FontId::Pixel, 19, pa.x + 16, pa.y + 123, pal::TextDim, "КОНЦОВКИ");
    gfx_.text(FontId::Pixel, 21, pa.x + pa.w - 16, pa.y + 123, pal::CyanBright,
              fmt("%d / 3", popcount3(profile_.endingsMask)), TextAlign::Right);
    for (int e = 0; e < 3; ++e) {
        bool open = (profile_.endingsMask & (1 << e)) != 0;
        Rect pip{pa.x + 16 + e * 60.0f, pa.y + 148, 48, 7};
        gfx_.fillRect(pip, open ? pal::Cyan : rgba(10, 32, 42, 255));
        gfx_.rectOutline(pip, open ? pal::CyanBright : pal::Border, 1.0f);
    }
    gfx_.text(FontId::Pixel, 17, pa.x + 16, pa.y + 166, pal::TextDim,
              fmt("ПОГРУЖЕНИЙ: %d · ПОБЕД: %d · ГЛУБИНА: %d / 9", profile_.runs, profile_.wins, profile_.bestDepth));
    gfx_.text(FontId::Pixel, 17, pa.x + 16, pa.y + 184, pal::TextDim,
              fmt("ВСЕГО ВЫНЕСЕНО: %d ТРИТИЯ", profile_.totalExtracted));

    // Abilities of the selected shuttle.
    Rect ab{824, 342, 408, 150};
    gfx_.panel(ab, rgba(5, 18, 27, 230), pal::Border, true);
    gfx_.text(FontId::Pixel, 20, ab.x + 14, ab.y + 9, pal::Cyan, "УМЕНИЯ ЧЕЛНОКА");
    if (!hubUnlocked) {
        gfx_.text(FontId::Bold, 20, ab.x + 14, ab.y + 42, pal::Red, "ЧЕЛНОК ЗАКРЫТ");
        gfx_.textWrapped(FontId::Regular, 16, ab.x + 14, ab.y + 70, ab.w - 68, pal::Text, hubDef.unlockDesc, 2.0f);
        gfx_.text(FontId::Pixel, 17, ab.x + 14, ab.y + 116, pal::Amber, shuttleUnlockProgressText(profile_, hubSh));
        gfx_.sprite(SpriteId::IconLock, ab.right() - 48.0f, ab.y + 56.0f, 1.2f, pal::Red);
    } else {
        float y = ab.y + 34.0f;
        auto drawAbilityBlock = [&](const char* key, const std::string& nm, const std::string& ds, int rank) {
            gfx_.text(FontId::Pixel, 17, ab.x + 14, y, hubDef.accent, fmt("[%s] %s", key, nm.c_str()));
            gfx_.text(FontId::Pixel, 15, ab.right() - 14, y + 2, pal::TextDim, fmt("УР. %d / 3", rank),
                      TextAlign::Right);
            float dh = gfx_.textWrapped(FontId::Regular, 12, ab.x + 14, y + 19, ab.w - 28, pal::TextDim, ds, 1.2f);
            y += 19.0f + dh + 3.0f;
        };
        drawAbilityBlock("Q", hubDef.abilityName, hubDef.abilityDesc,
                         profile_.upgrades[static_cast<size_t>(hubSh)][U_ABILITY]);
        drawAbilityBlock("X", hubDef.ultimateName, hubDef.ultimateDesc,
                         profile_.upgrades[static_cast<size_t>(hubSh)][U_ULTIMATE]);
    }

    gfx_.button(Rect{824, 500, 408, 54}, "НОВОЕ ПОГРУЖЕНИЕ [Enter]", ACT_HUB_DIVE, ButtonStyle::Primary, true, 22);
    gfx_.button(Rect{824, 562, 132, 44}, "СКЛАД [I]", ACT_HUB_ARMORY, ButtonStyle::Ghost, true, 15);
    gfx_.button(Rect{962, 562, 132, 44}, "АРТЕФАКТЫ [T]", ACT_HUB_ARTIFACTS, ButtonStyle::Ghost, true, 15);
    gfx_.button(Rect{1100, 562, 132, 44}, "В МЕНЮ [Esc]", ACT_HUB_MENU, ButtonStyle::Ghost, true, 15);
    gfx_.text(FontId::Pixel, 16, 1232, 612, pal::TextMuted, "F10 — ЗВУК · F11 — ПОЛНЫЙ ЭКРАН", TextAlign::Right);

    Rect tip{824, 630, 408, 66};
    gfx_.panel(tip, rgba(5, 18, 27, 224), pal::Border, false);
    gfx_.text(FontId::Pixel, 18, tip.x + 14, tip.y + 7, pal::Cyan, "СОВЕТ");
    gfx_.textWrapped(FontId::Regular, 15, tip.x + 14, tip.y + 28, tip.w - 28, pal::TextDim,
                     "Улучшения и запас модулей покупаются отдельно для каждого челнока. Клавиша [I] открывает склад "
                     "снаряжения, [T] — коллекцию древних артефактов.",
                     2.0f);

}

// ---------------------------------------------------------------------------
// Dock supply stock: buy consumables for tritium, per shuttle
// ---------------------------------------------------------------------------

void App::drawArmory() {
    gfx_.drawBackground(gfx_.stationBg(), 0.32f);
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 128}, rgba(2, 8, 14, 235), rgba(2, 8, 14, 70), false);
    gfx_.gradientRect(Rect{0, 0, 800, SCREEN_H}, rgba(2, 8, 14, 100), rgba(2, 8, 14, 0), true);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.45f, 0.75f);
    gfx_.vignette(0.35f);

    gfx_.text(FontId::Bold, 40, 48, 23, pal::White, tr("СКЛАД СНАРЯЖЕНИЯ"), TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 21, 50, 74, pal::Cyan,
              tr("ПОРТОВЫЙ ДОК «КАЛЛИСТО-II» // РАСХОДНИКИ ДЛЯ ПОГРУЖЕНИЙ"));
    gfx_.text(FontId::Bold, 50, 1232, 15, pal::CyanBright, fmt("%d", profile_.bank), TextAlign::Right, true);
    gfx_.text(FontId::Pixel, 17, 1232, 76, pal::TextDim, tr("ТРИТИЙ НА СКЛАДЕ"), TextAlign::Right);
    gfx_.fillRect(Rect{48, 108, 1184, 1}, withAlpha(pal::Border, 200));

    // Shuttle tabs: the stock belongs to one specific shuttle, like upgrades.
    const int armorySh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
    const ShuttleDef& armoryDef = shuttleDefs()[static_cast<size_t>(armorySh)];
    const bool armoryUnlocked = shuttleUnlocked(profile_, armorySh);
    const float tabX = 48.0f, tabY = 150.0f, tabW = 146.0f, tabH = 44.0f, tabGap = 7.5f;
    for (int i = 0; i < static_cast<int>(shuttleDefs().size()); ++i) {
        const ShuttleDef& sh = shuttleDefs()[static_cast<size_t>(i)];
        const bool locked = !shuttleUnlocked(profile_, i);
        const bool sel = i == armorySh;
        Rect r{tabX + i * (tabW + tabGap), tabY, tabW, tabH};
        const bool hover = gfx_.mouseIn(r);
        gfx_.fillRect(r, sel ? rgba(9, 36, 46, 246)
                             : (locked ? rgba(4, 12, 18, 225)
                                       : (hover ? pal::PanelHi : rgba(6, 21, 30, 232))));
        gfx_.rectOutline(r, sel ? (locked ? pal::BorderHi : sh.accent) : (hover ? pal::BorderHi : pal::Border),
                         sel ? 2.0f : 1.0f);
        gfx_.fillRect(Rect{r.x, r.y, r.w, 3}, locked ? pal::TextMuted : (sel ? sh.accent : pal::Teal));
        gfx_.text(FontId::Pixel, 19, r.x + 10, r.y + 6, locked ? pal::TextMuted : (sel ? pal::White : pal::Text),
                  sh.name);
        int stockTotal = 0;
        for (int k = 0; k < ITEM_COUNT; ++k) stockTotal += profile_.items[static_cast<size_t>(i)][static_cast<size_t>(k)];
        gfx_.text(FontId::Pixel, 14, r.x + 10, r.y + 26, locked ? pal::Amber : (sel ? sh.accent : pal::TextDim),
                  locked ? tr("ЗАКРЫТ") : fmt("%s %d", tr("СКЛАД").c_str(), stockTotal));
        if (locked) gfx_.sprite(SpriteId::IconLock, r.x + r.w - 24.0f, r.y + 8.0f, 0.8f, pal::TextMuted);
        gfx_.hitRegion(r, ACT_ARMORY_SHUTTLE + i, true);
    }

    // Item cards: price, effect, current stock and a buy button each.
    const auto& defs = itemDefs();
    const float cardW = 284.0f, cardH = 340.0f, cardGap = 16.0f, cardY = 212.0f;
    auto itemColor = [](int id) {
        switch (id) {
            case ITEM_REPAIR: return pal::Green;
            case ITEM_CELL: return pal::Amber;
            case ITEM_ANTIDOTE: return pal::Green;
            default: return pal::CyanBright;
        }
    };
    for (int i = 0; i < static_cast<int>(defs.size()); ++i) {
        const ItemDef& def = defs[static_cast<size_t>(i)];
        const int stock = profile_.items[static_cast<size_t>(armorySh)][static_cast<size_t>(i)];
        const bool canBuy = armoryUnlocked && profile_.bank >= def.cost;
        Rect card{48.0f + i * (cardW + cardGap), cardY, cardW, cardH};
        const Color col = itemColor(i);
        const bool hover = gfx_.mouseIn(card);
        gfx_.panel(card, hover && canBuy ? rgba(8, 30, 40, 242) : rgba(5, 18, 27, 235),
                   hover && canBuy ? pal::BorderHi : pal::Border, true);
        if (hover && canBuy) gfx_.glow(card.cx(), card.y + 40.0f, 180.0f, withAlpha(col, 28), 1.0f);
        gfx_.fillRect(Rect{card.x, card.y, card.w, 3}, armoryUnlocked ? col : pal::TextMuted);

        gfx_.text(FontId::Pixel, 16, card.x + 16, card.y + 12, armoryUnlocked ? col : pal::TextDim,
                  fmt("ТОВАР %02d", i + 1));
        gfx_.text(FontId::Pixel, 16, card.right() - 16, card.y + 12, pal::Amber,
                  fmt("%s %d", tr("ЦЕНА").c_str(), def.cost), TextAlign::Right);
        int nameFs = 21;
        while (nameFs > 15 && gfx_.textWidth(FontId::Bold, nameFs, def.name) > card.w - 32) --nameFs;
        gfx_.text(FontId::Bold, nameFs, card.x + 16, card.y + 36, armoryUnlocked ? pal::White : pal::TextDim,
                  def.name, TextAlign::Left, true);

        Rect iconFrame{card.right() - 76, card.y + 68, 56, 56};
        gfx_.fillRect(iconFrame, rgba(3, 12, 18, 240));
        gfx_.rectOutline(iconFrame, armoryUnlocked ? withAlpha(col, 210) : pal::Border, 1.0f);
        gfx_.glow(iconFrame.cx(), iconFrame.cy(), 42.0f, withAlpha(canBuy ? col : pal::TextMuted, 44), 1.0f);
        gfx_.spriteAnchored(def.icon, iconFrame.cx(), iconFrame.bottom() - 10.0f, 2.2f,
                            armoryUnlocked ? Color{255, 255, 255, 255} : rgba(110, 130, 140, 255));

        const float descW = card.w - 108.0f;  // the icon frame occupies the right edge
        const float descH = gfx_.textWrapped(FontId::Regular, 14, card.x + 16, card.y + 70, descW,
                                             armoryUnlocked ? pal::TextDim : pal::TextMuted, def.desc, 1.6f);
        float y = card.y + 70.0f + descH + 12.0f;
        gfx_.fillRect(Rect{card.x + 16, y, card.w - 32, 1}, withAlpha(pal::Border, 180));
        y += 10.0f;
        gfx_.text(FontId::Pixel, 16, card.x + 16, y, pal::TextDim, tr("НА СКЛАДЕ"));
        gfx_.text(FontId::Bold, 26, card.right() - 16, y - 4.0f, stock > 0 ? pal::CyanBright : pal::TextMuted,
                  fmt("%d", stock), TextAlign::Right);
        y += 34.0f;
        gfx_.text(FontId::Pixel, 14, card.x + 16, y, pal::TextMuted,
                  i == ITEM_OXYGEN ? tr("В ОТСЕКЕ ХРАНИТСЯ ДО 3 ШТ.") : tr("В ОТСЕКЕ ХРАНИТСЯ ДО 9 ШТ."));
        y += 20.0f;
        gfx_.textWrapped(FontId::Pixel, 13, card.x + 16, y, descW, pal::TextDim,
                         tr("Тратится с клавиши, когда найденные в глубине модули кончились."), 1.2f);

        std::string buyLabel = fmt("КУПИТЬ [%d]", i + 1);
        if (!armoryUnlocked) buyLabel = tr("ЧЕЛНОК ЗАКРЫТ");
        else if (profile_.bank < def.cost) buyLabel = tr("МАЛО ТРИТИЯ");
        gfx_.button(Rect{card.x + 16, card.bottom() - 58, card.w - 32, 42}, buyLabel, ACT_ARMORY_BUY + i,
                    ButtonStyle::Primary, canBuy, 17);
        gfx_.hitRegion(card, ACT_ARMORY_BUY + i, canBuy);
    }

    // How the stock works, in three lines.
    Rect info{48, 568, 1184, 56};
    gfx_.panel(info, rgba(5, 18, 27, 224), pal::Border, false);
    gfx_.fillRect(Rect{info.x, info.y, 3, info.h}, armoryDef.accent);
    gfx_.textWrapped(FontId::Regular, 15, info.x + 16, info.y + 9, info.w - 32, pal::TextDim,
                     tr("Запас покупается отдельно для каждого челнока и хранится до использования. В погружении "
                        "клавиши [1–4] тратят найденные модули (лимит 9, баллоны — 3), а когда они кончаются — "
                        "доставляют предмет со склада. Неизрасходованный запас не пропадает."),
                     2.0f);

    gfx_.button(Rect{48, 640, 220, 44}, tr("НАЗАД [Esc]"), ACT_ARMORY_BACK, ButtonStyle::Ghost, true, 20);
    gfx_.text(FontId::Pixel, 17, 650, 652, pal::TextMuted, tr("1–4 — КУПИТЬ · ←→ — ЧЕЛНОК · ЛКМ — КАРТОЧКА"),
              TextAlign::Center);
    if (hubToastTime_ > 0.0f && !hubToast_.empty()) {
        float tw = gfx_.textWidth(FontId::Pixel, 19, hubToast_) + 32.0f;
        Rect trRect{640 - tw * 0.5f, 120, tw, 30};
        gfx_.fillRect(trRect, rgba(8, 38, 46, 245));
        gfx_.rectOutline(trRect, pal::BorderHi, 1.0f);
        gfx_.text(FontId::Pixel, 19, trRect.cx(), trRect.y + 5, hubToastColor_, hubToast_, TextAlign::Center, true);
    }
}

// ---------------------------------------------------------------------------
// Ancient artifact collection and loadout
// ---------------------------------------------------------------------------

void App::drawArtifacts() {
    gfx_.drawBackground(gfx_.stationBg(), 0.32f);
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 128}, rgba(2, 8, 14, 235), rgba(2, 8, 14, 70), false);
    gfx_.gradientRect(Rect{0, 0, 800, SCREEN_H}, rgba(2, 8, 14, 100), rgba(2, 8, 14, 0), true);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.45f, 0.75f);
    gfx_.vignette(0.35f);

    gfx_.text(FontId::Bold, 40, 48, 23, pal::White, tr("АРТЕФАКТЫ ДРЕВНИХ"), TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 21, 50, 74, pal::Cyan,
              tr("КОЛЛЕКЦИЯ И СНАРЯЖЕНИЕ // ТРИ СЛОТА НА КАЖДЫЙ ЧЕЛНОК"));
    gfx_.text(FontId::Bold, 50, 1232, 15, pal::CyanBright, fmt("%d", profile_.bank), TextAlign::Right, true);
    gfx_.text(FontId::Pixel, 17, 1232, 76, pal::TextDim, tr("ТРИТИЙ НА СКЛАДЕ"), TextAlign::Right);
    gfx_.fillRect(Rect{48, 108, 1184, 1}, withAlpha(pal::Border, 200));

    const int artSh = clampInt(hubShuttle_, 0, static_cast<int>(shuttleDefs().size()) - 1);
    const ShuttleDef& artDef = shuttleDefs()[static_cast<size_t>(artSh)];
    const bool artUnlocked = shuttleUnlocked(profile_, artSh);
    const auto& defs = artifactDefs();

    // Shuttle tabs: each hull has its own three artifact slots.
    const float tabX = 48.0f, tabY = 150.0f, tabW = 146.0f, tabH = 44.0f, tabGap = 7.5f;
    for (int i = 0; i < static_cast<int>(shuttleDefs().size()); ++i) {
        const ShuttleDef& sh = shuttleDefs()[static_cast<size_t>(i)];
        const bool locked = !shuttleUnlocked(profile_, i);
        const bool sel = (i == artSh);
        Rect r{tabX + i * (tabW + tabGap), tabY, tabW, tabH};
        const bool hover = gfx_.mouseIn(r);
        gfx_.fillRect(r, sel ? rgba(9, 36, 46, 246)
                             : (locked ? rgba(4, 12, 18, 225)
                                       : (hover ? pal::PanelHi : rgba(6, 21, 30, 232))));
        gfx_.rectOutline(r, sel ? (locked ? pal::BorderHi : sh.accent) : (hover ? pal::BorderHi : pal::Border),
                         sel ? 2.0f : 1.0f);
        gfx_.fillRect(Rect{r.x, r.y, r.w, 3}, locked ? pal::TextMuted : (sel ? sh.accent : pal::Teal));
        gfx_.text(FontId::Pixel, 19, r.x + 10, r.y + 6, locked ? pal::TextMuted : (sel ? pal::White : pal::Text),
                  sh.name);
        int equipped = 0;
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot)
            if (profile_.artifactSlots[static_cast<size_t>(i)][static_cast<size_t>(slot)] > 0) ++equipped;
        gfx_.text(FontId::Pixel, 14, r.x + 10, r.y + 26, locked ? pal::Amber : (sel ? sh.accent : pal::TextDim),
                  locked ? tr("ЗАКРЫТ") : fmt("%s %d / %d", tr("СЛОТЫ").c_str(), equipped, ARTIFACT_SLOTS));
        if (locked) gfx_.sprite(SpriteId::IconLock, r.x + r.w - 24.0f, r.y + 8.0f, 0.8f, pal::TextMuted);
        gfx_.hitRegion(r, ACT_ARTIFACTS_SHUTTLE + i, true);
    }
    gfx_.text(FontId::Pixel, 18, 1232, 152, pal::TextDim, fmt("%s %d / %d", tr("СОБРАНО").c_str(),
                                                              countOwnedArtifacts(profile_), ARTIFACT_COUNT),
              TextAlign::Right);
    gfx_.text(FontId::Pixel, 16, 1232, 172, pal::TextMuted,
              tr("ДОБЫВАЕТСЯ С БОССОВ И ЭЛИТНОЙ ФАУНЫ"), TextAlign::Right);

    // Equipped slots of the selected shuttle.
    Rect slotsPanel{48, 202, 1184, 76};
    gfx_.panel(slotsPanel, rgba(5, 18, 27, 232), pal::Border, true);
    gfx_.fillRect(Rect{slotsPanel.x, slotsPanel.y, 4, slotsPanel.h}, artUnlocked ? artDef.accent : pal::TextMuted);
    gfx_.text(FontId::Pixel, 17, slotsPanel.x + 16, slotsPanel.y + 6, artDef.accent,
              fmt("%s «%s» // ЛКМ ПО СЛОТУ — СНЯТЬ", tr("СНАРЯЖЕНИЕ").c_str(), artDef.name.c_str()));
    if (!artUnlocked) {
        gfx_.text(FontId::Pixel, 16, slotsPanel.x + 16, slotsPanel.y + 38, pal::Amber,
                  fmt("%s: %s", tr("ЧЕЛНОК ЗАКРЫТ").c_str(), artDef.unlockDesc.c_str()));
    }
    for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
        Rect r{slotsPanel.x + 14.0f + slot * 386.0f, slotsPanel.y + 26, 374, 44};
        const int stored = profile_.artifactSlots[static_cast<size_t>(artSh)][static_cast<size_t>(slot)];
        const bool has = stored > 0 && stored - 1 >= 0 && stored - 1 < ARTIFACT_COUNT;
        const bool hover = gfx_.mouseIn(r) && artUnlocked && has;
        gfx_.fillRect(r, hover ? pal::PanelHi : rgba(4, 14, 21, 236));
        gfx_.rectOutline(r, hover ? pal::BorderHi : pal::Border, 1.0f);
        gfx_.text(FontId::Pixel, 12, r.x + 6, r.y + 3, pal::TextMuted, fmt("%s %d", tr("СЛОТ").c_str(), slot + 1));
        if (has) {
            const int id = stored - 1;
            const ArtifactDef& ad = defs[static_cast<size_t>(id)];
            gfx_.sprite(artifactSpriteId(id), r.x + 36, r.y + 6, 1.0f, Color{255, 255, 255, 255});
            gfx_.text(FontId::Pixel, 14, r.x + 76, r.y + 9, ad.color, ad.name);
            gfx_.text(FontId::Pixel, 11, r.x + 76, r.y + 27, pal::TextMuted, tr("ЛКМ — СНЯТЬ"));
            gfx_.text(FontId::Pixel, 13, r.right() - 8, r.y + 25,
                      artifactLevel(profile_, id) > 1 ? pal::Amber : pal::TextDim,
                      fmt("УР. %d", artifactLevel(profile_, id)), TextAlign::Right, true);
            gfx_.hitRegion(r, ACT_ARTIFACTS_SLOT + slot, artUnlocked);
        } else {
            gfx_.text(FontId::Pixel, 14, r.x + 76, r.y + 14, pal::TextMuted, tr("ПУСТО"));
        }
    }

    // The collection grid: eight columns, four rows.
    const float gridX = 48.0f, gridY = 286.0f, cardW = 141.0f, cardH = 68.0f, gapX = 8.0f, gapY = 6.0f;
    const ArtifactDef* detail = nullptr;
    bool detailOwned = false;
    int detailLevel = 0;
    auto equippedSlotFor = [&](int id) {
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot)
            if (profile_.artifactSlots[static_cast<size_t>(artSh)][static_cast<size_t>(slot)] == id + 1) return slot + 1;
        return 0;
    };
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        const int col = i % 8, row = i / 8;
        Rect card{gridX + col * (cardW + gapX), gridY + row * (cardH + gapY), cardW, cardH};
        const ArtifactDef& ad = defs[static_cast<size_t>(i)];
        const bool owned = profile_.artifacts[static_cast<size_t>(i)];
        const int equippedSlot = equippedSlotFor(i);
        const bool equipped = equippedSlot > 0;
        const bool hover = gfx_.mouseIn(card);
        if (hover) {
            detail = &ad;
            detailOwned = owned;
            detailLevel = artifactLevel(profile_, i);
        }
        const bool canClick = owned && artUnlocked;
        gfx_.fillRect(card, hover && canClick ? rgba(10, 34, 44, 242)
                                               : (owned ? rgba(5, 18, 27, 235) : rgba(3, 10, 16, 225)));
        gfx_.rectOutline(card, equipped ? pal::Green : (hover && canClick ? pal::BorderHi : pal::Border), equipped ? 2.0f : 1.0f);
        gfx_.fillRect(Rect{card.x, card.y, card.w, 2}, owned ? ad.color : pal::Border);
        gfx_.glow(card.cx(), card.y + 22, 34.0f, withAlpha(owned ? ad.color : pal::TextMuted, owned ? 34 : 10), 1.0f);
        gfx_.sprite(artifactSpriteId(i), card.cx() - 16, card.y + 3, 1.0f,
                    owned ? Color{255, 255, 255, 255} : rgba(80, 100, 110, 255), owned ? 255 : 150);
        const std::string label = owned ? ad.name : tr("НЕ НАЙДЕН");
        int fs = 12;
        while (fs > 8 && gfx_.textWidth(FontId::Pixel, fs, label) > card.w - 8) --fs;
        gfx_.text(FontId::Pixel, fs, card.cx(), card.y + 38, owned ? (equipped ? pal::Green : pal::Text) : pal::TextMuted,
                  label, TextAlign::Center);
        if (owned) {
            const int lvl = artifactLevel(profile_, i);
            gfx_.text(FontId::Pixel, 11, card.right() - 4, card.y + 4, lvl > 1 ? pal::Amber : pal::TextMuted,
                      fmt("УР. %d", lvl), TextAlign::Right, true);
        }
        if (equipped)
            gfx_.text(FontId::Pixel, 10, card.cx(), card.y + 53, pal::Green, fmt("%s %d", tr("СЛОТ").c_str(), equippedSlot),
                      TextAlign::Center);
        else if (owned)
            gfx_.text(FontId::Pixel, 10, card.cx(), card.y + 53, pal::TextMuted, tr("ЛКМ — НАДЕТЬ"),
                      TextAlign::Center);
        gfx_.hitRegion(card, ACT_ARTIFACTS_EQUIP + i, canClick);
    }

    // Fusion: needs the complete collection. Every artifact of the lowest
    // level is merged into one random artifact one level higher; artifacts
    // that already are on higher levels survive and are never overwritten.
    const bool fuseReady = canFuseArtifacts(profile_);
    const int ownedCount = countOwnedArtifacts(profile_);
    const int lowestLevel = lowestArtifactLevel(profile_);
    const int lowestCount = lowestArtifactLevelCount(profile_);
    gfx_.button(Rect{48, 584, 300, 42}, tr("СЛИТЬ АРТЕФАКТЫ [F]"), ACT_ARTIFACTS_FUSE, ButtonStyle::Primary, fuseReady,
                19);
    if (fuseReady) {
        gfx_.text(FontId::Pixel, 16, 364, 588, pal::Amber,
                  fmt("СЛИЯНИЕ: %d АРТ. УР. %d → 1 СЛУЧАЙНЫЙ УР. %d", lowestCount, lowestLevel, lowestLevel + 1));
        gfx_.text(FontId::Pixel, 14, 364, 610, pal::TextMuted, tr("Артефакты более высоких уровней сохраняются."));
    } else if (ownedCount < ARTIFACT_COUNT) {
        gfx_.text(FontId::Pixel, 16, 364, 592, pal::TextMuted,
                  fmt("Для слияния нужна полная коллекция артефактов: %d / %d.", ownedCount, ARTIFACT_COUNT));
    } else {
        gfx_.text(FontId::Pixel, 16, 364, 592, pal::TextMuted,
                  tr("Достигнут максимальный уровень артефактов."));
    }

    // Detail/help panel and back button.
    std::string infoText;
    Color infoColor = pal::TextDim;
    if (detail) {
        if (!detailOwned) {
            infoText = tr("Артефакт ещё не найден. Боссы и элитная фауна иногда оставляют их после себя.");
            infoColor = pal::TextMuted;
        } else {
            infoText = fmt("%s — %s", detail->name.c_str(), detail->desc.c_str());
            if (detailLevel > 1) {
                infoText = fmt("%s [УР. %d] — %s", detail->name.c_str(), detailLevel, detail->desc.c_str());
                infoText += " " + fmt("Бонусы ×%d.", detailLevel);
            }
            infoColor = pal::Text;
        }
    } else {
        infoText = tr("ЛКМ по найденному артефакту — экипировать или снять его. На каждый челнок можно надеть три "
                      "артефакта; эффекты складываются. Добываются с боссов и элитной фауны.");
    }
    Rect info{284, 642, 948, 56};
    gfx_.panel(info, rgba(5, 18, 27, 224), pal::Border, false);
    gfx_.fillRect(Rect{info.x, info.y, 3, info.h}, artUnlocked ? artDef.accent : pal::TextMuted);
    gfx_.textWrapped(FontId::Regular, 15, info.x + 16, info.y + 9, info.w - 32, infoColor, infoText, 2.0f);
    gfx_.button(Rect{48, 646, 220, 44}, tr("НАЗАД [Esc]"), ACT_ARTIFACTS_BACK, ButtonStyle::Ghost, true, 20);
    if (hubToastTime_ > 0.0f && !hubToast_.empty()) {
        float tw = gfx_.textWidth(FontId::Pixel, 19, hubToast_) + 32.0f;
        Rect trRect{640 - tw * 0.5f, 120, tw, 30};
        gfx_.fillRect(trRect, rgba(8, 38, 46, 245));
        gfx_.rectOutline(trRect, pal::BorderHi, 1.0f);
        gfx_.text(FontId::Pixel, 19, trRect.cx(), trRect.y + 5, hubToastColor_, hubToast_, TextAlign::Center, true);
    }
    if (artifactFusionOpen_) drawArtifactFusionOverlay();
}

void App::drawArtifactFusionOverlay() {
    const ArtifactFusionResult& res = artifactFusionResult_;
    if (res.artifactId < 0 || res.artifactId >= ARTIFACT_COUNT) return;
    const ArtifactDef& ad = artifactDefs()[static_cast<size_t>(res.artifactId)];
    gfx_.backdrop(0.8f);
    Rect p{270, 74, 740, 572};
    gfx_.glow(p.cx(), p.cy(), 430.0f, withAlpha(ad.color, 34), 1.0f);
    gfx_.panel(p, rgba(4, 15, 23, 249), pal::BorderHi, true);
    gfx_.text(FontId::Pixel, 21, p.cx(), p.y + 20, pal::Amber, tr("СЛИЯНИЕ АРТЕФАКТОВ"), TextAlign::Center, true);
    gfx_.text(FontId::Bold, 36, p.cx(), p.y + 46, pal::White, tr("АРТЕФАКТ УСИЛЕН"), TextAlign::Center, true);
    gfx_.fillRect(Rect{p.x + 40, p.y + 98, p.w - 80, 1}, withAlpha(pal::Border, 200));
    gfx_.glow(p.cx(), p.y + 182, 160.0f, withAlpha(ad.color, 52), 1.0f);
    gfx_.sprite(artifactSpriteId(res.artifactId), p.cx() - 48, p.y + 112, 3.0f, Color{255, 255, 255, 255});
    gfx_.text(FontId::Bold, 34, p.cx(), p.y + 228, ad.color, ad.name, TextAlign::Center, true);
    gfx_.text(FontId::Pixel, 24, p.cx(), p.y + 278, pal::Amber, fmt("УРОВЕНЬ %d", res.level), TextAlign::Center,
              true);
    gfx_.text(FontId::Pixel, 16, p.cx(), p.y + 308, pal::Green, fmt("Бонусы ×%d.", res.level), TextAlign::Center);
    gfx_.textWrapped(FontId::Regular, 18, p.x + 70, p.y + 338, p.w - 140, pal::TextDim, ad.desc, 2.0f, false,
                     TextAlign::Center);
    gfx_.text(FontId::Pixel, 16, p.cx(), p.y + 446, pal::TextMuted,
              fmt("Уничтожено артефактов: %d · сохранено артефактов высших уровней: %d", res.destroyed, res.preserved),
              TextAlign::Center);
    gfx_.button(Rect{p.cx() - 150, p.y + p.h - 64, 300, 44}, tr("ПРИНЯТЬ [Enter]"), ACT_ARTIFACTS_FUSE_CLOSE,
                ButtonStyle::Primary, true, 21);
}

// ---------------------------------------------------------------------------
// Transport company contract board
// ---------------------------------------------------------------------------

void App::drawContracts() {
    const auto& defs = contractDefs();
    const EventDef* ev = contractsEvent();
    const std::time_t now = eventNow();
    const bool live = ev != nullptr && contractsAvailable(now);

    gfx_.drawBackground(gfx_.transportBg(), 0.28f);
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 150}, rgba(2, 7, 13, 232), rgba(2, 7, 13, 40), false);
    gfx_.gradientRect(Rect{0, 580, SCREEN_W, 140}, rgba(2, 7, 13, 0), rgba(2, 7, 13, 238), false);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.28f, 0.75f);
    gfx_.vignette(0.38f);

    gfx_.text(FontId::Bold, 44, 48, 20, pal::White, ev ? ev->name : "ТРАНСПОРТНЫЙ КОНВОЙ", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 21, 50, 78, pal::Cyan,
              ev ? fmt("%s // %s", ev->company.c_str(), ev->tagline.c_str()) : std::string());
    if (ev) gfx_.textWrapped(FontId::Regular, 16, 50, 106, 760, pal::Text, ev->desc, 2.0f);

    gfx_.text(FontId::Bold, 50, 1232, 10, pal::CyanBright, fmt("%d", profile_.bank), TextAlign::Right, true);
    gfx_.text(FontId::Pixel, 17, 1232, 64, pal::TextDim, "ТРИТИЙ НА СКЛАДЕ", TextAlign::Right);
    gfx_.text(FontId::Pixel, 18, 1232, 92, live ? pal::Amber : pal::TextDim,
              ev ? contractsTimerText(*ev, now, live) : std::string("—"), TextAlign::Right);
    gfx_.text(FontId::Pixel, 15, 1232, 116, pal::TextMuted, "ФРАХТ СПИСЫВАЕТСЯ ПРИ СТАРТЕ", TextAlign::Right);
    gfx_.fillRect(Rect{48, 148, 1184, 1}, withAlpha(pal::Border, 200));

    const int perPage = 3;
    const int pageCount = std::max(1, (static_cast<int>(defs.size()) + perPage - 1) / perPage);
    const int page = clampInt(contractPage_, 0, pageCount - 1);
    const float cardW = 384.0f, cardH = 432.0f, gap = 16.0f, cardY = 164.0f;
    for (int slot = 0; slot < perPage; ++slot) {
        int idx = page * perPage + slot;
        if (idx >= static_cast<int>(defs.size())) break;
        const ContractDef& def = defs[static_cast<size_t>(idx)];
        Rect card{48.0f + slot * (cardW + gap), cardY, cardW, cardH};
        const bool unlocked = contractUnlocked(profile_, idx);
        const bool enough = profile_.bank >= def.fee;
        const bool hover = gfx_.mouseIn(card);
        const Color col = def.color;

        gfx_.panel(card, unlocked ? (hover ? rgba(8, 30, 40, 242) : rgba(5, 18, 27, 235)) : rgba(4, 12, 18, 225),
                   unlocked ? (hover ? pal::CyanBright : pal::BorderHi) : pal::Border, true);
        if (unlocked && hover) gfx_.glow(card.cx(), card.y + 40.0f, 200.0f, withAlpha(col, 30), 1.0f);
        gfx_.fillRect(Rect{card.x, card.y, card.w, 3}, unlocked ? col : pal::TextMuted);
        if (unlocked && hover) gfx_.fillRect(Rect{card.x, card.y, 3, card.h}, col);

        gfx_.text(FontId::Pixel, 17, card.x + 16, card.y + 12, unlocked ? col : pal::TextDim,
                  fmt("КОНТРАКТ %02d", idx + 1));
        gfx_.text(FontId::Pixel, 18, card.right() - 16, card.y + 12, unlocked ? pal::Amber : pal::TextMuted,
                  fmt("ФРАХТ %d", def.fee), TextAlign::Right);
        gfx_.text(FontId::Bold, 27, card.x + 16, card.y + 36, unlocked ? pal::White : pal::TextDim, def.name,
                  TextAlign::Left, true);
        gfx_.text(FontId::Pixel, 17, card.x + 16, card.y + 74, unlocked ? pal::Cyan : pal::TextMuted, def.role);

        Rect iconFrame{card.right() - 72, card.y + 36, 56, 56};
        gfx_.fillRect(iconFrame, rgba(3, 12, 18, 240));
        gfx_.rectOutline(iconFrame, unlocked ? withAlpha(col, 210) : pal::Border, 1.0f);
        gfx_.glow(iconFrame.cx(), iconFrame.cy(), 40.0f, withAlpha(unlocked ? col : pal::TextMuted, 40), 1.0f);
        gfx_.spriteAnchored(contractIcon(def.mode), iconFrame.cx(), iconFrame.bottom() - 9.0f, 2.0f,
                            unlocked ? Color{255, 255, 255, 255} : rgba(110, 130, 140, 255));
        gfx_.fillRect(Rect{card.x + 16, card.y + 104, card.w - 32, 1}, withAlpha(pal::Border, 180));

        const float yDesc = card.y + 116.0f;
        const float descH = gfx_.textWrapped(FontId::Regular, 15, card.x + 16, yDesc, card.w - 32,
                                             unlocked ? pal::TextDim : pal::TextMuted, def.desc, 2.2f);
        const float yGoal = yDesc + descH + 12.0f;
        gfx_.text(FontId::Pixel, 17, card.x + 16, yGoal, unlocked ? pal::Cyan : pal::TextDim, "ЦЕЛЬ");
        const float goalH = gfx_.textWrapped(FontId::Regular, 14, card.x + 16, yGoal + 20.0f, card.w - 32,
                                             unlocked ? pal::Text : pal::TextMuted, def.objective, 1.6f);
        const float yReq = yGoal + 20.0f + goalH + 10.0f;
        const std::string reqText =
            unlocked ? std::string("УСЛОВИЕ ВЫПОЛНЕНО")
                     : fmt("ЗАКРЫТО: %s (%d / %d)", def.requirement.c_str(), endingsUnlockedCount(profile_),
                           def.needEndings);
        const float reqH = gfx_.textWrapped(FontId::Pixel, 16, card.x + 16, yReq, card.w - 32,
                                            unlocked ? pal::Green : pal::Red, reqText, 1.2f);
        const float yRecord = yReq + reqH + 6.0f;
        gfx_.text(FontId::Pixel, 16, card.x + 16, yRecord, pal::TextDim, "РЕКОРД");
        gfx_.text(FontId::Pixel, 18, card.right() - 16, yRecord - 1.0f, unlocked ? pal::Amber : pal::TextMuted,
                  contractRecordText(profile_, def.mode), TextAlign::Right);
        gfx_.text(FontId::Pixel, 15, card.x + 16, card.y + card.h - 82, pal::TextMuted,
                  "ФРАХТ СПИСЫВАЕТСЯ ПРИ СТАРТЕ");

        const bool canStart = live && unlocked && enough;
        std::string buttonLabel;
        if (!live) buttonLabel = "КОНВОЙ УШЁЛ";
        else if (!unlocked) buttonLabel = "ЗАКРЫТО";
        else if (!enough) buttonLabel = fmt("НУЖНО %d ТРИТИЯ", def.fee);
        else buttonLabel = fmt("ПОДПИСАТЬ [%d]", slot + 1);
        gfx_.button(Rect{card.x + 16, card.y + card.h - 58, card.w - 32, 42}, buttonLabel,
                    ACT_CONTRACTS_ACCEPT + idx, ButtonStyle::Primary, canStart, 18);
    }

    gfx_.button(Rect{48, 636, 220, 44}, "НАЗАД [Esc]", ACT_CONTRACTS_BACK, ButtonStyle::Ghost, true, 20);
    gfx_.text(FontId::Pixel, 17, 650, 648, pal::TextMuted, "1–3 / ЛКМ — выбрать контракт", TextAlign::Center);
    if (pageCount > 1) {
        gfx_.button(Rect{1000, 636, 100, 44}, "<", ACT_CONTRACTS_PREV, ButtonStyle::Ghost, page > 0, 20);
        gfx_.button(Rect{1112, 636, 120, 44}, ">", ACT_CONTRACTS_NEXT, ButtonStyle::Ghost,
                    page + 1 < pageCount, 20);
    }

    if (hubToastTime_ > 0.0f && !hubToast_.empty()) {
        float tw = gfx_.textWidth(FontId::Pixel, 19, hubToast_) + 32.0f;
        Rect tr{640 - tw * 0.5f, 602, tw, 30};
        gfx_.fillRect(tr, rgba(8, 38, 46, 245));
        gfx_.rectOutline(tr, pal::BorderHi, 1.0f);
        gfx_.text(FontId::Pixel, 19, tr.cx(), tr.y + 5, hubToastColor_, hubToast_, TextAlign::Center, true);
    }
}

// ---------------------------------------------------------------------------
// «АБИССАЛЬ» briefing: the persistent open plain behind the event board
// ---------------------------------------------------------------------------

void App::drawAbyssal() {
    gfx_.drawBackground(gfx_.abyssalBg(), 0.42f);
    gfx_.backdrop(0.22f);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.5f, 0.8f);
    gfx_.vignette(0.45f);

    gfx_.text(FontId::Bold, 46, 48, 26, pal::White, "АБИССАЛЬ", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 22, 50, 84, pal::TextDim, "ЗАКРЫТАЯ АКВАТОРИЯ // МЁРТВАЯ РАВНИНА");
    gfx_.fillRect(Rect{48, 120, 1184, 1}, withAlpha(pal::Border, 200));

    // --- Left: what waits on the plain (art from the design sheets). --------
    Rect art{48, 140, 460, 430};
    gfx_.panel(art, rgba(3, 10, 17, 235), pal::Border, true);
    gfx_.glow(art.cx(), art.cy(), 190.0f, withAlpha(rgba(83, 214, 196), 28), 1.0f);
    gfx_.text(FontId::Pixel, 18, art.x + 16, art.y + 10, pal::Cyan, "ПЕЩЕРЫ И КОВЧЕГИ-СЕМЕНА");
    Rect caveRect{art.x + 16, art.y + 38, 428, 180};
    Rect arkRect{art.x + 16, art.y + 226, 428, 180};
    gfx_.drawTexture(gfx_.abyssalCave(), caveRect);
    gfx_.drawTexture(gfx_.abyssalArk(), arkRect);
    gfx_.rectOutline(caveRect, withAlpha(pal::Cyan, 150), 1.0f);
    gfx_.rectOutline(arkRect, withAlpha(pal::Amber, 150), 1.0f);
    gfx_.fillRect(Rect{caveRect.x, caveRect.bottom() - 24, caveRect.w, 24}, rgba(3, 10, 17, 205));
    gfx_.fillRect(Rect{arkRect.x, arkRect.bottom() - 24, arkRect.w, 24}, rgba(3, 10, 17, 205));
    gfx_.text(FontId::Pixel, 15, caveRect.x + 10, caveRect.bottom() - 21, pal::Cyan,
              "5 ТИПОВ · У КАЖДОЙ ПЕЩЕРЫ СВОЯ ДОБЫЧА");
    gfx_.text(FontId::Pixel, 15, arkRect.x + 10, arkRect.bottom() - 21, pal::Amber,
              "4 ТИПА · АРХИВЫ, АРСЕНАЛЫ, ИНКУБАТОРЫ, РЕАКТОРЫ");

    // --- Right: mission brief. ----------------------------------------------
    Rect brief{528, 140, 704, 430};
    gfx_.drawTexture(gfx_.abyssalSchool(), brief);
    gfx_.panel(brief, rgba(4, 15, 23, 212), pal::Border, true);
    float by = brief.y + 14;
    float briefH = gfx_.textWrapped(
        FontId::Regular, 19, brief.x + 20, by, brief.w - 40, pal::Text,
        tr("За границами карт «Каллисто-II» лежит мёртвая равнина: открытый ил, пещеры в базальте и разбитые "
           "ковчеги-семена И'Тарров с боссами внутри. У каждой пещеры и каждого ковчега своя специализация: "
           "кристальные гроты, затопленные водоносы, реликварии, гнёздовья и термальные кузни; ковчеги — "
           "архивы, арсеналы, инкубаторы и реакторы. Внутри — редкие осколки, терминалы, кислород и тритий. "
           "С боссов и элитной фауны падают древние артефакты: до трёх можно экипировать в доке [T]. "
           "Эхо назовёт ориентир, а карта [M] покажет его тип и расстояние."),
        3.0f);
    by += briefH + 12.0f;
    gfx_.fillRect(Rect{brief.x + 20, by, brief.w - 40, 1}, withAlpha(pal::Border, 160));
    by += 12;
    const int foundArks = abyssalWorld_.discoveredCount(LandmarkKind::Ark);
    const int foundCaves = abyssalWorld_.discoveredCount(LandmarkKind::Cave);
    const int explored = abyssalWorld_.totalChunks() > 0
                             ? abyssalWorld_.visitedChunks() * 100 / abyssalWorld_.totalChunks()
                             : 0;
    gfx_.text(FontId::Pixel, 20, brief.x + 20, by, pal::Text,
              fmt("ЗАПЛЫВОВ: %d // ЛУЧШИЙ ТРОФЕЙ: %d ТРИТИЯ", profile_.abyssalRuns, profile_.abyssalBest));
    by += 27;
    gfx_.text(FontId::Pixel, 20, brief.x + 20, by, pal::Text,
              fmt("РАЗВЕДАНО: %d%% // КОВЧЕГИ НАЙДЕНЫ: %d // ПЕЩЕРЫ: %d", explored, foundArks, foundCaves));
    by += 27;
    const int left = abyssalCooldownLeft(profile_, eventNow());
    if (left > 0) {
        gfx_.text(FontId::Pixel, 20, brief.x + 20, by, pal::Amber,
                  fmt("ЛЕБЁДКА: ПЕРЕЗАРЯДКА %d МИН %02d СЕК", left / 60, left % 60));
    } else {
        gfx_.text(FontId::Pixel, 20, brief.x + 20, by, pal::Green,
                  tr("ЛЕБЁДКА ГОТОВА: ПОГРУЖЕНИЕ РАЗРЕШЕНО"));
    }
    by += 34;
    gfx_.textWrapped(FontId::Pixel, 16, brief.x + 20, by, brief.w - 40, pal::TextDim,
                     tr("Сонар [G] и время от времени само гидроэхо подсказывают направление к ковчегам и "
                        "пещерам. Кислород — таймер заплыва: ищите баллоны и воздушные карманы. Всплытие — "
                        "через меню паузы [Esc], сохраняется 70% трития. Червь не любит тесноту: пещеры и "
                        "ковчеги — убежище."),
                     2.0f);

    // --- Buttons. ------------------------------------------------------------
    const bool ready = left <= 0;
    gfx_.button(Rect{528, 590, 340, 52}, ready ? tr("ПОГРУЗИТЬСЯ [Enter]") : tr("ПЕРЕЗАРЯДКА..."), ACT_ABYSSAL_DIVE,
                ButtonStyle::Primary, ready, 20);
    gfx_.button(Rect{892, 590, 340, 52}, "НАЗАД [Esc]", ACT_ABYSSAL_BACK, ButtonStyle::Ghost, true, 20);
    gfx_.text(FontId::Pixel, 16, 48, 694, pal::TextMuted,
              "ВЫСАДКА: СЛУЧАЙНАЯ ТОЧКА · КАРТА: 10 000 × 10 000 · СОХРАНЕНИЕ: ПРОФИЛЬ");
}

// ---------------------------------------------------------------------------
// Archive / codex
// ---------------------------------------------------------------------------

void App::drawArchive() {
    gfx_.drawBackground(gfx_.titleBg(), 0.62f);
    gfx_.backdrop(0.22f);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.4f, 0.75f);
    gfx_.vignette(0.35f);

    gfx_.text(FontId::Bold, 46, 48, 26, pal::White, "АРХИВ ГЛУБИН", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 22, 50, 84, pal::Cyan, "УЛИКИ, ЗАПИСИ И ОБИТАТЕЛИ ТРИТОНА");
    gfx_.fillRect(Rect{48, 120, 1184, 1}, withAlpha(pal::Border, 200));

    int loreCount = loreUnlockedCount(profile_);
    int bestCount = bestiaryCount(profile_);
    int achCount = achievementUnlockedCount(profile_);
    gfx_.button(Rect{48, 134, 320, 38}, fmt("ХРОНИКИ И'ТАРРОВ  %d/16", loreCount), ACT_ARCHIVE_TAB_LORE,
                ButtonStyle::Small, true, 22, archiveTab_ == 0);
    gfx_.button(Rect{380, 134, 300, 38}, fmt("БЕСТИАРИЙ  %d/%d", bestCount, E_COUNT), ACT_ARCHIVE_TAB_BESTIARY,
                ButtonStyle::Small, true, 22, archiveTab_ == 1);
    gfx_.button(Rect{692, 134, 410, 38}, fmt("ДОСТИЖЕНИЯ  %d/%d", achCount, ACH_COUNT),
                ACT_ARCHIVE_TAB_ACHIEVEMENTS, ButtonStyle::Small, true, 22, archiveTab_ == 2);
    gfx_.button(Rect{1114, 134, 118, 38}, "НАЗАД", ACT_ARCHIVE_BACK, ButtonStyle::Ghost, true, 18);

    if (archiveTab_ < 0 || archiveTab_ > 2) archiveTab_ = 0;
    const auto& adefs = achievementDefs();
    const int count = archiveTab_ == 0 ? static_cast<int>(loreDefs().size())
                      : archiveTab_ == 1 ? static_cast<int>(enemyDefs().size())
                                         : static_cast<int>(adefs.size());
    archiveSelected_ = clampInt(archiveSelected_, 0, std::max(0, count - 1));
    const bool compact = archiveTab_ == 2;

    Rect list{48, 184, 404, 502};
    gfx_.panel(list, rgba(4, 15, 23, 232), pal::Border, true);
    const float rowTop = compact ? 190.0f : 196.0f;
    const float rowStride = compact ? 22.0f : 26.0f;
    const float rowHeight = compact ? 22.0f : 24.0f;
    for (int i = 0; i < count; ++i) {
        Rect row{56, rowTop + i * rowStride, 388, rowHeight};
        bool sel = (i == archiveSelected_);
        bool hover = gfx_.mouseIn(row);
        bool unlocked = archiveTab_ == 0   ? profile_.lore[static_cast<size_t>(i)]
                        : archiveTab_ == 1 ? profile_.bestiary[static_cast<size_t>(i)]
                                           : profile_.achievements[static_cast<size_t>(i)];
        if (sel) gfx_.fillRect(row, rgba(17, 73, 82, 235));
        else if (hover) gfx_.fillRect(row, pal::PanelHi);
        if (sel) gfx_.fillRect(Rect{row.x, row.y, 3, row.h}, pal::CyanBright);
        Color col = !unlocked ? pal::TextMuted : (sel ? pal::White : (hover ? pal::CyanBright : pal::Text));
        Color numCol = sel ? pal::Cyan : (archiveTab_ == 2 && unlocked ? pal::Green : pal::TextMuted);
        gfx_.text(FontId::Pixel, compact ? 17 : 19, row.x + 8, row.y + (compact ? 3 : 2), numCol,
                  fmt("%02d", i + 1));
        std::string label;
        if (archiveTab_ == 0) label = unlocked ? loreDefs()[static_cast<size_t>(i)].title : "ФРАГМЕНТ НЕ РАСШИФРОВАН";
        else if (archiveTab_ == 1) label = unlocked ? enemyDefs()[static_cast<size_t>(i)].name : "ОРГАНИЗМ НЕ ОБНАРУЖЕН";
        else label = adefs[static_cast<size_t>(i)].name;
        if (compact) {
            int fontSize = 18;
            while (fontSize > 13 && gfx_.textWidth(FontId::Pixel, fontSize, label) > 278.0f) --fontSize;
            gfx_.text(FontId::Pixel, fontSize, row.x + 40, row.y + 2, col, label);
            gfx_.text(FontId::Pixel, 15, row.right() - 8, row.y + 3,
                      unlocked ? pal::Amber : pal::TextMuted, fmt("+%d", adefs[static_cast<size_t>(i)].score),
                      TextAlign::Right);
        } else {
            gfx_.text(FontId::Pixel, 20, row.x + 40, row.y + 1, col, label);
        }
        gfx_.hitRegion(row, compact ? ACT_ARCHIVE_ACHIEVEMENT + i : ACT_ARCHIVE_ENTRY + i, true);
    }

    Rect detail{464, 184, 768, 502};
    gfx_.panel(detail, rgba(4, 15, 23, 232), pal::Border, true);
    float dx = detail.x + 24.0f;
    float dw = detail.w - 48.0f;

    if (archiveTab_ == 0) {
        const LoreDef& ld = loreDefs()[static_cast<size_t>(archiveSelected_)];
        if (profile_.lore[static_cast<size_t>(archiveSelected_)]) {
            gfx_.text(FontId::Bold, 34, dx, detail.y + 20, pal::CyanBright, ld.title, TextAlign::Left, true);
            float sy = detail.y + 66;
            float sh = gfx_.textWrapped(FontId::Pixel, 22, dx, sy, dw, pal::Cyan, ld.source, 2.0f);
            float lineY = sy + sh + 10;
            gfx_.fillRect(Rect{dx, lineY, dw, 1}, withAlpha(pal::Border, 200));
            gfx_.textWrapped(FontId::Regular, 21, dx, lineY + 16, dw, pal::Text, ld.text, 8.0f);
            gfx_.text(FontId::Pixel, 18, dx, detail.bottom() - 30, pal::TextMuted,
                      fmt("ЗАПИСЬ %02d / 16", archiveSelected_ + 1));
        } else {
            gfx_.glow(detail.cx(), detail.y + 190, 150.0f, withAlpha(pal::Cyan, 24), 1.0f);
            gfx_.sprite(SpriteId::IconLock, detail.cx() - 30.0f, detail.y + 110, 4.0f, rgba(135, 160, 170, 255));
            gfx_.text(FontId::Bold, 28, detail.cx(), detail.y + 200, pal::TextDim, "ФРАГМЕНТ НЕ РАСШИФРОВАН",
                      TextAlign::Center, true);
            gfx_.textWrapped(FontId::Regular, 19, detail.x + 100, detail.y + 252, detail.w - 200, pal::TextDim,
                             "Информация всё ещё ждёт своего исследователя. Найдите терминал Древних в одном из "
                             "секторов Тритона и активируйте его.",
                             6.0f, false, TextAlign::Center);
        }
    } else if (archiveTab_ == 1) {
        const EnemyDef& ed = enemyDefs()[static_cast<size_t>(archiveSelected_)];
        if (profile_.bestiary[static_cast<size_t>(archiveSelected_)]) {
            gfx_.text(FontId::Bold, 32, dx, detail.y + 20, pal::CyanBright, ed.name, TextAlign::Left, true);
            gfx_.text(FontId::Pixel, 22, dx, detail.y + 62, pal::Amber, ed.role);
            Rect portrait{detail.x + detail.w - 180, detail.y + 16, 160, 146};
            gfx_.fillRect(portrait, rgba(3, 11, 18, 235));
            gfx_.rectOutline(portrait, pal::Border, 1.0f);
            gfx_.glow(portrait.cx(), portrait.cy(), 78.0f, withAlpha(ed.glow, 70), 1.0f);
            gfx_.spriteAnchored(ed.sprite, portrait.cx(), portrait.bottom() - 14.0f, 3.5f);
            float descH = gfx_.textWrapped(FontId::Regular, 19, dx, detail.y + 106, 530, pal::Text, ed.desc, 4.0f);
            (void)descH;
            float fy = detail.y + 228;
            gfx_.text(FontId::Pixel, 18, dx, fy, pal::TextMuted, "СРЕДА ОБИТАНИЯ");
            gfx_.textWrapped(FontId::Regular, 18, dx, fy + 23, dw, pal::Text, ed.habitat, 2.0f);
            fy += 66;
            gfx_.text(FontId::Pixel, 18, dx, fy, pal::TextMuted, "ПОВЕДЕНИЕ");
            gfx_.textWrapped(FontId::Regular, 18, dx, fy + 23, dw, pal::Text, ed.behavior, 2.0f);
            fy += 66;
            gfx_.text(FontId::Pixel, 18, dx, fy, pal::TextMuted, "РОЛЬ НА ТРИТОНЕ");
            gfx_.textWrapped(FontId::Regular, 18, dx, fy + 23, dw, pal::Text, ed.role, 2.0f);
            gfx_.text(FontId::Pixel, 18, dx, detail.bottom() - 30, pal::TextMuted,
                      fmt("ЗАПИСЬ БЕСТИАРИЯ %02d / %d", archiveSelected_ + 1, E_COUNT));
        } else {
            gfx_.glow(detail.cx(), detail.y + 190, 150.0f, withAlpha(pal::Cyan, 24), 1.0f);
            gfx_.sprite(SpriteId::IconLock, detail.cx() - 30.0f, detail.y + 110, 4.0f, rgba(135, 160, 170, 255));
            gfx_.text(FontId::Bold, 28, detail.cx(), detail.y + 200, pal::TextDim, "ОРГАНИЗМ НЕ ОБНАРУЖЕН",
                      TextAlign::Center, true);
            gfx_.textWrapped(FontId::Regular, 19, detail.x + 100, detail.y + 252, detail.w - 200, pal::TextDim,
                             "Встретьте это существо в глубинах Тритона, и бестиарий пополнится его досье.",
                             6.0f, false, TextAlign::Center);
        }
    } else {
        const AchievementDef& ad = adefs[static_cast<size_t>(archiveSelected_)];
        const bool unlocked = profile_.achievements[static_cast<size_t>(archiveSelected_)];
        const Color stateColor = unlocked ? pal::Green : pal::TextMuted;
        const float titleW = dw - 188.0f;
        int titleSize = 34;
        while (titleSize > 22 && gfx_.textWidth(FontId::Bold, titleSize, ad.name) > titleW) --titleSize;
        gfx_.text(FontId::Bold, titleSize, dx, detail.y + 20, unlocked ? pal::CyanBright : pal::TextDim, ad.name,
                  TextAlign::Left, true);
        gfx_.text(FontId::Pixel, 22, dx, detail.y + 66, pal::Amber,
                  fmt("НАГРАДА: +%d ОЧКОВ", ad.score));
        const std::string status = unlocked ? tr("ДОСТИЖЕНИЕ ПОЛУЧЕНО") : tr("ДОСТИЖЕНИЕ НЕ ПОЛУЧЕНО");
        int statusSize = 20;
        while (statusSize > 14 && gfx_.textWidth(FontId::Pixel, statusSize, status) > titleW) --statusSize;
        gfx_.text(FontId::Pixel, statusSize, dx, detail.y + 102, stateColor, status);

        Rect emblem{detail.right() - 178, detail.y + 20, 148, 122};
        gfx_.fillRect(emblem, rgba(3, 11, 18, 235));
        gfx_.rectOutline(emblem, withAlpha(stateColor, 150), 1.0f);
        gfx_.glow(emblem.cx(), emblem.cy(), 74.0f,
                  withAlpha(unlocked ? pal::Green : pal::Cyan, unlocked ? 64 : 24), 1.0f);
        gfx_.spriteAnchored(unlocked ? SpriteId::IconCheck : SpriteId::IconLock, emblem.cx(),
                            emblem.bottom() - 13.0f, 4.0f, unlocked ? pal::Green : pal::TextMuted);

        gfx_.fillRect(Rect{dx, detail.y + 146, dw, 1}, withAlpha(pal::Border, 200));
        gfx_.textWrapped(FontId::Regular, 23, dx, detail.y + 166, dw, unlocked ? pal::Text : pal::TextDim,
                         ad.desc, 7.0f);

        const float progressY = detail.bottom() - 112.0f;
        gfx_.fillRect(Rect{dx, progressY, dw, 1}, withAlpha(pal::Border, 160));
        gfx_.text(FontId::Pixel, 19, dx, progressY + 12, pal::TextMuted, "ОБЩИЙ ПРОГРЕСС");
        const std::string progressText =
            fmt("%d / %d · %d ОЧКОВ", achCount, ACH_COUNT, achievementScore(profile_));
        int progressSize = 22;
        while (progressSize > 14 && gfx_.textWidth(FontId::Pixel, progressSize, progressText) > 360.0f) {
            --progressSize;
        }
        gfx_.text(FontId::Pixel, progressSize, dx + dw, progressY + 9, pal::CyanBright, progressText,
                  TextAlign::Right);
        Rect bar{dx, progressY + 42, dw, 10};
        gfx_.fillRect(bar, rgba(8, 28, 38, 255));
        gfx_.fillRect(Rect{bar.x, bar.y, bar.w * static_cast<float>(achCount) / static_cast<float>(ACH_COUNT),
                           bar.h},
                      pal::Green);
        gfx_.rectOutline(bar, pal::Border, 1.0f);
        gfx_.text(FontId::Pixel, 18, dx, detail.bottom() - 30, pal::TextMuted,
                  fmt("ЗАПИСЬ ДОСТИЖЕНИЯ %02d / %d", archiveSelected_ + 1, ACH_COUNT));
    }

    gfx_.text(FontId::Pixel, 18, SCREEN_W * 0.5f, 694, pal::TextMuted,
              "TAB — СМЕНИТЬ РАЗДЕЛ · ↑↓ — ВЫБОР · ESC — НАЗАД", TextAlign::Center);
}

// ---------------------------------------------------------------------------
// Field manual
// ---------------------------------------------------------------------------

void App::drawHelp() {
    gfx_.drawBackground(gfx_.titleBg(), 0.64f);
    gfx_.backdrop(0.22f);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.35f, 0.7f);
    gfx_.vignette(0.38f);
    Rect panel{60, 34, 1160, 650};
    gfx_.panel(panel, rgba(4, 15, 23, 238), pal::Border, true);
    gfx_.text(FontId::Bold, 44, 88, 50, pal::White, "ПОЛЕВОЙ УСТАВ", TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 22, 90, 99, pal::Cyan, "КАК ВЫЖИТЬ НА ТРИТОНЕ");
    gfx_.fillRect(Rect{88, 130, 1104, 1}, withAlpha(pal::Border, 200));

    gfx_.text(FontId::Pixel, 24, 88, 146, pal::Cyan, "УПРАВЛЕНИЕ");
    struct CtlRow {
        const char* key;
        const char* desc;
    };
    static const CtlRow rows[] = {
        {"WASD / СТРЕЛКИ", "шаг на клетку; атака — шаг во врага"},
        {"YUBN / NUMPAD", "движение по диагонали"},
        {"F", "прицельный гарпун (1 энергия)"},
        {"G", "сонар: карта, скрытые враги, глушение механизмов"},
        {"R", "электрический разряд по соседям (3 энергии)"},
        {"Q", "особое умение выбранного челнока"},
        {"X", "ульта челнока после полного заряда"},
        {"E", "действие: терминал, разлом, Сердце Тритона, воздушный карман"},
        {"1–4", "ремкомплект / энергоячейка / антидот / кислородный баллон"},
        {"5 / 6", "турели «Защиты Ядра»; ЛКМ — установка"},
        {"SPACE", "пропустить ход"},
        {"M / TAB", "карта сектора"},
        {"ESC", "пауза и экстренное всплытие"},
        {"F10 / F11", "звук / полноэкранный режим"},
    };
    float y = 186.0f;
    for (const auto& row : rows) {
        gfx_.text(FontId::Pixel, 20, 88, y, pal::CyanBright, row.key);
        float dh = gfx_.textWrapped(FontId::Regular, 15, 292, y + 2, 346, pal::TextDim, row.desc, 1.5f);
        y += std::max(29.0f, dh + 7.0f);
    }

    gfx_.text(FontId::Pixel, 24, 668, 146, pal::Cyan, "ЗАКОНЫ ГЛУБИНЫ");
    static const char* rules[] = {
        "Девять секторов. В каждом — случайная планировка, аномалия и своя фауна. Найдите разлом и нажмите E, "
        "чтобы погрузиться глубже.",
        "Тритий — топливо, валюта и ключ к финалу. Залежи светятся, а враги оставляют тритий после гибели.",
        "Кислород — таймер погружения: −1 каждый ход и ещё −2 за умение [Q] или [X]. Ниже 25% — гипоксия "
        "(обзор −1), на нуле удушье отнимает корпус каждый ход. Кислородный баллон подбирается в отсек (до 3 шт.) "
        "и по клавише [4] даёт +35; воздушный карман (E) — +20 за вдох. В новом секторе резервуар снова полон.",
        "Терминалы Древних открывают хроники. Четыре открытые хроники нужны для сигнала бедствия.",
        "Гибель сохраняет 20% трития (плюс 15% за каждый уровень аварийного контейнера). Экстренное всплытие "
        "сохраняет 70%.",
        "Кислота и выбросы термальных жерл обжигают корпус. Мимики травят при укусе — антидот снимает яд и страх.",
        "Сонар (G) подсвечивает врагов сквозь стены на несколько ходов и отключает механических стражей.",
        "У каждого челнока свои [Q] и [X]: щит, рывок, маскировка, лечение или термозалп. Ульта требует полного "
        "заряда, который растёт каждый ход, за убийства, полученный урон и применение [Q].",
        "На девятом секторе Пожиратель Глубин охраняет Сердце Тритона. Победите его и сделайте выбор.",
        "Улучшения в доке «Каллисто-II» покупаются отдельно для каждого челнока и сохраняются до гибели станции. "
        "Новые челноки открываются за глубину, хроники, завершённые погружения и концовки.",
        "Склад снаряжения (клавиша I в доке): за тритий покупаются ремкомплекты, ячейки, антидоты и кислородные "
        "баллоны — без ограничений, отдельно для каждого челнока. В погружении [1–4] тратят найденные модули, а "
        "когда они кончаются — доставляют со склада. Неизрасходованный запас не пропадает.",
        "Целостность станции падает каждым погружением: износ = 5 + глубина (до 9), гибель добавляет +3. В доке "
        "чините станцию клавишей R: 3 трития = +1%. Ниже 50% начинаются штрафы к кислороду и энергии, ниже 25% — "
        "критический режим. На нуле «Каллисто-II» гибнет и стирает весь прогресс.",
        "«Бездна» — контракт транспортного конвоя, доступный после всех трёх концовок: биомы повторяются бесконечно, "
        "каждый круг опаснее, а рекорд глубины хранится в профиле.",
        "Транспортный конвой приходит в док ежедневно на полчаса. Его событие и таймеры — на главной справа вверху; "
        "контракты: Бездна, Лавовые рифы, Защита Ядра.",
        "«Экспедиции» (клавиша E в главном меню) — Story Mode из 15 событий: Белый шум, Пояс осколков, Стражи, "
        "«Каллисто», Танцующие луны, Великий отлив, Песня в глубинах, Карантин, Совет, Кольца Нерея, Слепой прыжок, "
        "Стеклянный сад, Пепельная кузня, Тихая колония и Пробуждение света. Нити Сигнал, Созвучие, Прилив, Ключи "
        "Стражей и Журнал «Каллисто» открывают следующие события.",
        "На доске «Экспедиций» клавиша F открывает верфь «И'Харан»: найдите Гнездо носителя в Абиссали, поднимите "
        "корпус лебёдкой и отремонтируйте его — 4 Керамики, 2 Льда Нерея, Сердце ковчега и 30 трития. Готовый "
        "носитель открывает Слепой прыжок и три мира Рукава.",
        "Событийные погружения используют те же тайлы и челноки, но получают свой модификатор: ШРАПНЕЛЬ в Поясе, "
        "ЛУННОЕ ТЕЧЕНИЕ, ОТЛИВ, ТИШИНА и шкала «Треск», СВЕТ и ШЁПОТ Карантина. Награды и последствия записываются "
        "в профиль, а не в основную сюжетную линию.",
    };
    const Rect rulesView{660, 176, 536, 438};
    const float rulesTextX = 684.0f;
    const float rulesTextW = 500.0f;
    const float rulesTop = rulesView.y + 8.0f;
    const float rulesBottom = rulesView.bottom() - 6.0f;
    float contentH = 0.0f;
    for (const char* r : rules) {
        contentH += gfx_.wrappedHeight(FontId::Regular, 16, r, rulesTextW, 4.0f) + 8.0f;
    }
    helpMaxScroll_ = std::max(0.0f, contentH - (rulesBottom - rulesTop));
    helpScroll_ = clampF(helpScroll_, 0.0f, helpMaxScroll_);

    gfx_.panel(rulesView, rgba(3, 12, 19, 135), withAlpha(pal::Border, 150), false);
    gfx_.pushClip(rulesView);
    float ry = rulesTop - helpScroll_;
    for (const char* r : rules) {
        float h = gfx_.wrappedHeight(FontId::Regular, 16, r, rulesTextW, 4.0f);
        if (ry + h >= rulesView.y && ry <= rulesBottom) {
            gfx_.fillRect(Rect{668, ry + 6, 5, 5}, pal::Cyan);
            gfx_.textWrapped(FontId::Regular, 16, rulesTextX, ry, rulesTextW, pal::Text, r, 4.0f);
        }
        ry += h + 8.0f;
        if (ry > rulesBottom + 4.0f) break;
    }
    gfx_.popClip();

    if (helpMaxScroll_ > 0.5f) {
        const float trackX = rulesView.right() - 10.0f;
        const float trackY = rulesView.y + 6.0f;
        const float trackH = rulesView.h - 12.0f;
        gfx_.fillRect(Rect{trackX, trackY, 4.0f, trackH}, rgba(15, 42, 54, 210));
        const float visibleH = rulesBottom - rulesTop;
        const float thumbH = std::max(26.0f, trackH * visibleH / std::max(1.0f, contentH));
        const float thumbY = trackY + (trackH - thumbH) * (helpScroll_ / helpMaxScroll_);
        gfx_.fillRect(Rect{trackX, thumbY, 4.0f, thumbH}, pal::Cyan);
        gfx_.text(FontId::Pixel, 15, rulesView.right(), 646.0f, pal::TextMuted,
                  "КОЛЕСО / PgUp PgDn — ПРОКРУТКА", TextAlign::Right);
    }

    gfx_.button(Rect{SCREEN_W * 0.5f - 140, 632, 280, 42}, "ПОНЯТНО [Esc]", ACT_HELP_BACK, ButtonStyle::Primary, true,
                21);
}

// ---------------------------------------------------------------------------
// Play screen
// ---------------------------------------------------------------------------

// The abyssal plain: the sidebar follows the diver through the scroll window
// (downsampled ×4), while the full overlay draws the whole 10000×10000 world
// at chunk resolution plus every landmark the sonar has discovered.
void App::drawAbyssalMinimap(const Rect& area, bool detailed) {
    gfx_.fillRect(area, rgba(3, 11, 18, 240));
    gfx_.rectOutline(area, pal::Border, 1.0f);
    const Level& lv = game.level;
    if (lv.w <= 0 || lv.h <= 0 || !abyssalWorld_.valid()) return;
    Rect inner = area.inset(6);
    const int pwx = lv.originX + game.player.x, pwy = lv.originY + game.player.y;
    struct DiscoveredMark {
        uint64_t key = 0;
        Vec2i pos{0, 0};
        int rx = 0, ry = 0;
        bool ark = false;
        bool cleared = false;
        int dist = 0;
    };
    std::vector<DiscoveredMark> marks;
    for (const auto& lm : abyssalWorld_.discoveredLandmarks()) {
        DiscoveredMark m;
        m.key = lm.first;
        m.pos = lm.second;
        m.rx = static_cast<int>(lm.first >> 16);
        m.ry = static_cast<int>(lm.first & 0xffff);
        m.ark = abyssalWorld_.discoveredKind(lm.first) == LandmarkKind::Ark;
        m.cleared = abyssalWorld_.arkCleared(m.rx, m.ry);
        m.dist = std::abs(m.pos.x - pwx) + std::abs(m.pos.y - pwy);
        marks.push_back(m);
    }
    std::sort(marks.begin(), marks.end(), [](const DiscoveredMark& a, const DiscoveredMark& b) {
        if (a.dist != b.dist) return a.dist < b.dist;
        return a.key < b.key;
    });
    auto drawDiamond = [&](float cx, float cy, float radius, Color c) {
        const int r = static_cast<int>(std::ceil(radius));
        for (int dy = -r; dy <= r; ++dy) {
            const float half = radius - std::abs(static_cast<float>(dy));
            if (half <= 0.0f) continue;
            gfx_.fillRect(Rect{cx - half, cy + dy, half * 2.0f, 1.0f}, c);
        }
    };
    auto drawMarker = [&](float x, float y, bool isArk, Color c) {
        gfx_.glow(x, y, 16.0f, withAlpha(c, 85), 1.0f);
        if (isArk) {
            drawDiamond(x, y, 8.0f, rgba(3, 11, 18, 245));
            drawDiamond(x, y, 6.4f, c);
            drawDiamond(x - 1.0f, y - 1.0f, 2.2f, withAlpha(pal::White, 150));
        } else {
            gfx_.circle(x, y, 7.0f, rgba(3, 11, 18, 245));
            gfx_.circle(x, y, 5.4f, c);
            gfx_.circle(x - 1.3f, y - 1.3f, 1.6f, withAlpha(pal::White, 150));
        }
    };
    gfx_.pushClip(inner);
    if (!detailed) {
        // Sidebar: a zoomed local slice around the diver, one cell per 2×2
        // tiles. Showing the whole 256×192 window made the diver's starting FOV
        // a few pixels wide; a 96×72 slice is compact but actually readable.
        constexpr int step = 2;
        const int viewW = std::min(lv.w, 96), viewH = std::min(lv.h, 72);
        const int viewX = clampInt(game.player.x - viewW / 2, 0, std::max(0, lv.w - viewW));
        const int viewY = clampInt(game.player.y - viewH / 2, 0, std::max(0, lv.h - viewH));
        const int cols = (viewW + step - 1) / step, rows = (viewH + step - 1) / step;
        float cell = std::min(inner.w / cols, inner.h / rows);
        if (cell < 2.0f) cell = 2.0f;
        const float ox = std::floor(inner.x + (inner.w - cols * cell) * 0.5f);
        const float oy = std::floor(inner.y + (inner.h - rows * cell) * 0.5f);
        for (int by = 0; by < rows; ++by) {
            for (int bx = 0; bx < cols; ++bx) {
                // Sample the whole 4×4 block: a single central sample can miss
                // the diver's narrow starting FOV and leave the sidebar blank.
                int visFloor = 0, knownFloor = 0, visWall = 0, knownWall = 0;
                int water = 0, acid = 0;
                for (int dy = 0; dy < step; ++dy) {
                    for (int dx = 0; dx < step; ++dx) {
                        const int sx = viewX + std::min(bx * step + dx, viewW - 1);
                        const int sy = viewY + std::min(by * step + dy, viewH - 1);
                        const Tile& t = lv.at(sx, sy);
                        if (!t.known() && !t.visible()) continue;
                        const bool vis = t.visible();
                        switch (t.type) {
                            case TileType::Floor:
                                if (vis) ++visFloor;
                                else ++knownFloor;
                                break;
                            case TileType::Wall:
                                if (vis) ++visWall;
                                else ++knownWall;
                                break;
                            case TileType::Water: ++water; break;
                            case TileType::Acid: ++acid; break;
                            default: break;
                        }
                    }
                }
                Color c;
                if (acid > 0) c = rgba(79, 160, 72, 255);
                else if (water > 0) c = rgba(20, 74, 120, 255);
                else if (visFloor > 0) c = rgba(34, 88, 98, 255);
                else if (knownFloor > 0) c = rgba(21, 56, 68, 255);
                else if (visWall > 0) c = rgba(24, 46, 60, 255);
                else if (knownWall > 0) c = rgba(18, 38, 50, 255);
                else continue;
                gfx_.fillRect(Rect{ox + bx * cell, oy + by * cell, cell, cell}, c);
            }
        }
        // Emerged giants blot the map; buried ones are mercifully absent.
        for (const Enemy& e : game.enemies) {
            if (e.hp <= 0 || e.burrowed || !game.isEnemyVisible(e)) continue;
            const float w = e.w * cell / step, h = e.h * cell / step;
            gfx_.fillRect(
                Rect{ox + (e.x - viewX - 3) * cell / step, oy + (e.y - viewY - 3) * cell / step, w, h},
                withAlpha(pal::Red, 220));
        }
        // Discovered landmarks inside the scroll window are drawn in place;
        // the nearest ones outside it become edge markers pointing the way.
        const float pmx = ox + (game.player.x - viewX + 0.5f) * cell / step;
        const float pmy = oy + (game.player.y - viewY + 0.5f) * cell / step;
        const Rect edge = inner.inset(4.0f);
        for (size_t i = 0; i < marks.size() && i < 4; ++i) {
            const DiscoveredMark& m = marks[i];
            const float tx = ox + (m.pos.x - lv.originX - viewX + 0.5f) * cell / step;
            const float ty = oy + (m.pos.y - lv.originY - viewY + 0.5f) * cell / step;
            const Color c = m.cleared ? pal::Green : (m.ark ? pal::Amber : pal::Cyan);
            if (tx >= edge.x && tx <= edge.right() && ty >= edge.y && ty <= edge.bottom()) {
                drawMarker(tx, ty, m.ark, c);
                continue;
            }
            float t = 1.0f;
            if (tx < edge.x && tx < pmx) t = std::min(t, (edge.x - pmx) / (tx - pmx));
            if (tx > edge.right() && tx > pmx) t = std::min(t, (edge.right() - pmx) / (tx - pmx));
            if (ty < edge.y && ty < pmy) t = std::min(t, (edge.y - pmy) / (ty - pmy));
            if (ty > edge.bottom() && ty > pmy) t = std::min(t, (edge.bottom() - pmy) / (ty - pmy));
            const float ex = pmx + (tx - pmx) * t;
            const float ey = pmy + (ty - pmy) * t;
            drawMarker(ex, ey, m.ark, c);
        }
        float blink = 0.5f + 0.5f * std::sin(time_ * 6.0f);
        Color pc = mixColor(game.currentShuttle().accent, pal::White, blink);
        gfx_.ring(pmx, pmy, 5.0f + blink * 2.0f, withAlpha(pc, 150), 1.0f);
        gfx_.fillRect(Rect{pmx - 2.0f, pmy - 2.0f, 4.0f, 4.0f}, pc);
        gfx_.popClip();
        return;
    }

    // Full overlay: the whole world at chunk resolution. Unexplored space is
    // just that — space; visited chunks render their revealed terrain.
    const float scale =
        (std::min(inner.w, inner.h) - 12.0f) / static_cast<float>(ABYSSAL_WORLD_SIZE);
    const float ox = inner.x + (inner.w - ABYSSAL_WORLD_SIZE * scale) * 0.5f;
    const float oy = inner.y + (inner.h - ABYSSAL_WORLD_SIZE * scale) * 0.5f;
    const float worldPx = ABYSSAL_WORLD_SIZE * scale;
    const float chunkPx = ABYSSAL_CHUNK * scale;
    Color floorC = rgba(30, 82, 94, 235);
    Color wallC = rgba(22, 44, 58, 235);
    // A thousand-tile grid gives the eye a scale for distances.
    for (int g = 1; g < 10; ++g) {
        const float gp = static_cast<float>(g) * (ABYSSAL_WORLD_SIZE / 10.0f) * scale;
        const Color lineC = withAlpha(pal::Border, g % 5 == 0 ? 150 : 70);
        gfx_.line(ox + gp, oy, ox + gp, oy + worldPx, lineC, 1.0f);
        gfx_.line(ox, oy + gp, ox + worldPx, oy + gp, lineC, 1.0f);
    }
    gfx_.rectOutline(Rect{ox, oy, worldPx, worldPx}, withAlpha(pal::BorderHi, 170), 1.0f);
    for (uint64_t key : abyssalWorld_.visitedChunkKeys()) {
        const int cx = static_cast<int>(key >> 16), cy = static_cast<int>(key & 0xffff);
        const Rect block{ox + cx * chunkPx, oy + cy * chunkPx, std::max(2.0f, chunkPx), std::max(2.0f, chunkPx)};
        // Dominant terrain of a sparse sample decides the block's colour.
        int floors = 0, knowns = 0;
        for (int i = 0; i < 16; ++i) {
            const Tile* t = abyssalWorld_.worldTileIfVisited(cx * ABYSSAL_CHUNK + (i % 4) * 16 + 8,
                                                             cy * ABYSSAL_CHUNK + (i / 4) * 16 + 8);
            if (!t || !(t->flags & TF_KNOWN)) continue;
            ++knowns;
            if (t->type != TileType::Wall) ++floors;
        }
        if (knowns == 0) continue;
        gfx_.fillRect(block, floors * 2 >= knowns ? floorC : wallC);
    }
    const float playerX = ox + pwx * scale, playerY = oy + pwy * scale;
    // A thin line to the nearest known landmark answers «куда плыть?» at a glance.
    if (!marks.empty()) {
        const float tx = ox + marks[0].pos.x * scale, ty = oy + marks[0].pos.y * scale;
        gfx_.line(playerX, playerY, tx, ty, withAlpha(pal::CyanBright, 70), 1.0f);
    }
    // Discovered landmarks: amber diamonds for seed-arks, cyan dots for caves,
    // green for cleared arks. Numbered badges match the list beside the map.
    for (size_t i = 0; i < marks.size(); ++i) {
        const DiscoveredMark& m = marks[i];
        const float x = ox + m.pos.x * scale, y = oy + m.pos.y * scale;
        const Color c = m.cleared ? pal::Green : (m.ark ? pal::Amber : pal::Cyan);
        drawMarker(x, y, m.ark, c);
        const std::string num = fmt("%d", static_cast<int>(i) + 1);
        Rect badge{x + 5.0f, y - 15.0f, 15.0f, 13.0f};
        gfx_.fillRect(badge, rgba(3, 12, 18, 235));
        gfx_.rectOutline(badge, withAlpha(c, 210), 1.0f);
        gfx_.text(FontId::Pixel, 12, badge.cx(), badge.y + 1, c, num, TextAlign::Center);
    }
    float blink = 0.5f + 0.5f * std::sin(time_ * 6.0f);
    gfx_.ring(playerX, playerY, 6.0f + blink * 2.0f, withAlpha(pal::White, 140), 1.0f);
    gfx_.fillRect(Rect{playerX - 2.0f, playerY - 2.0f, 4.0f, 4.0f}, mixColor(pal::White, pal::CyanBright, blink));
    // Compass labels in the side margins: +Y is south.
    gfx_.text(FontId::Pixel, 14, ox - 19.0f, oy - 2.0f, pal::TextMuted, "С");
    gfx_.text(FontId::Pixel, 14, ox - 19.0f, oy + worldPx - 14.0f, pal::TextMuted, "Ю");
    gfx_.text(FontId::Pixel, 14, ox - 19.0f, oy + worldPx * 0.5f - 7.0f, pal::TextMuted, "З");
    gfx_.text(FontId::Pixel, 14, ox + worldPx + 4.0f, oy + worldPx * 0.5f - 7.0f, pal::TextMuted, "В");
    gfx_.popClip();
}

void App::drawMiniMap(const Rect& area, bool detailed) {
    if (game.isAbyssal()) {
        drawAbyssalMinimap(area, detailed);
        return;
    }
    gfx_.fillRect(area, rgba(3, 11, 18, 240));
    gfx_.rectOutline(area, pal::Border, 1.0f);
    const Level& lv = game.level;
    if (lv.w <= 0 || lv.h <= 0) return;
    Rect inner = area.inset(6);
    int cell = std::min(static_cast<int>(inner.w / lv.w), static_cast<int>(inner.h / lv.h));
    if (cell < 2) cell = 2;
    int mapW = lv.w * cell, mapH = lv.h * cell;
    float ox = std::floor(inner.x + (inner.w - mapW) * 0.5f);
    float oy = std::floor(inner.y + (inner.h - mapH) * 0.5f);
    // Huge or endless maps (Lava Reefs) stay readable by following the diver.
    if (mapW > inner.w) {
        ox = std::floor(inner.x + inner.w * 0.5f - (game.player.x + 0.5f) * cell);
        ox = clampF(ox, inner.x + inner.w - mapW, inner.x);
    }
    if (mapH > inner.h) {
        oy = std::floor(inner.y + inner.h * 0.5f - (game.player.y + 0.5f) * cell);
        oy = clampF(oy, inner.y + inner.h - mapH, inner.y);
    }
    gfx_.pushClip(inner);
    for (int y = 0; y < lv.h; ++y) {
        for (int x = 0; x < lv.w; ++x) {
            const Tile& t = lv.at(x, y);
            if (!t.known() && !t.visible()) continue;
            Color c = rgba(24, 64, 78, 255);
            switch (t.type) {
                case TileType::Wall: c = rgba(27, 54, 72, 255); break;
                case TileType::Floor: c = t.visible() ? rgba(36, 98, 110, 255) : rgba(23, 62, 76, 255); break;
                case TileType::Water: c = rgba(20, 74, 120, 255); break;
                case TileType::Acid: c = rgba(79, 160, 72, 255); break;
                case TileType::Vent: c = rgba(204, 112, 50, 255); break;
                case TileType::Lava: c = rgba(238, 92, 28, 255); break;
            }
            if (t.sonar() && !t.visible()) c = mixColor(c, pal::Magenta, 0.30f);
            gfx_.fillRect(Rect{ox + x * cell, oy + y * cell, static_cast<float>(cell - (cell >= 4 ? 1 : 0)),
                               static_cast<float>(cell - (cell >= 4 ? 1 : 0))},
                          c);
            if (t.obj != ObjType::None) {
                Color oc = pal::Yellow;
                switch (t.obj) {
                    case ObjType::Tritium: oc = pal::Cyan; break;
                    case ObjType::Terminal: oc = pal::Magenta; break;
                    case ObjType::Exit: oc = pal::Green; break;
                    case ObjType::Core: oc = pal::Yellow; break;
                    case ObjType::Oxygen: oc = pal::CyanBright; break;
                    case ObjType::AirPocket: oc = pal::Teal; break;
                    case ObjType::Artifact: oc = pal::Amber; break;
                    default: oc = pal::Green; break;
                }
                float dotSize = std::max(2.0f, cell - 2.0f);
                gfx_.fillRect(Rect{ox + x * cell + (cell - dotSize) * 0.5f, oy + y * cell + (cell - dotSize) * 0.5f,
                                   dotSize, dotSize},
                              oc);
            }
        }
    }
    for (const Enemy& e : game.enemies) {
        if (e.hp <= 0 || e.disguised || !game.isEnemyVisible(e)) continue;
        float s = e.boss ? std::max(4.0f, cell + 1.0f) : static_cast<float>(std::max(2, cell - 1));
        gfx_.fillRect(Rect{ox + e.x * cell + (cell - s) * 0.5f, oy + e.y * cell + (cell - s) * 0.5f, s, s},
                      e.boss ? pal::Yellow : pal::Red);
    }
    {
        float blink = 0.5f + 0.5f * std::sin(time_ * 6.0f);
        Color pc = mixColor(game.currentShuttle().accent, pal::White, blink);
        float s = static_cast<float>(std::max(3, cell));
        gfx_.fillRect(Rect{ox + game.player.x * cell + (cell - s) * 0.5f,
                           oy + game.player.y * cell + (cell - s) * 0.5f, s, s},
                      pc);
    }
    gfx_.popClip();
}

}  // namespace triton
