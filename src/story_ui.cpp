#include "app.h"

#include "game.h"
#include "save.h"
#include "story.h"

#include <algorithm>
#include <cmath>

namespace triton {

namespace {

void storyBackdrop(App& app, int eventIndex, float dim) {
    Gfx& g = app.gfx_;
    SDL_Texture* tex = g.storyArt(eventIndex, 0);
    if (tex) {
        // The concept-pack crops are low-resolution placeholders: stretch them
        // over the whole logical frame and darken for readable UI on top.
        g.drawTexture(tex, Rect{0, 0, SCREEN_W, SCREEN_H});
    } else {
        g.drawBackground(g.titleBg(), dim);
    }
    g.backdrop(dim);
    g.gradientRect(Rect{0, 0, SCREEN_W, 118}, rgba(2, 7, 13, 210), rgba(2, 7, 13, 0), false);
    g.gradientRect(Rect{0, SCREEN_H - 96, SCREEN_W, 96}, rgba(2, 7, 13, 0), rgba(2, 7, 13, 220), false);
    g.vignette(0.35f);
}

void storyHeader(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    int titleSize = 44;
    // The right side of the header carries the shared threads and resources,
    // so leave it some room and shrink unusually long event names instead.
    while (titleSize > 22 && g.textWidth(FontId::Bold, titleSize, d.name) > 580.0f) --titleSize;
    g.text(FontId::Bold, titleSize, 44, 16, pal::White, d.name, TextAlign::Left, true);
    g.text(FontId::Pixel, 20, 46, 72, d.accent, d.subtitle, TextAlign::Left);
    const float sw = g.textWidth(FontId::Pixel, 20, d.subtitle);
    g.text(FontId::Pixel, 18, 46 + sw + 22, 74, pal::TextDim, fmt("// %s", d.world.c_str()), TextAlign::Left);
    g.fillRect(Rect{44, 104, 1192, 1}, withAlpha(pal::Border, 200));
}

// Shared header block: threads and shared resources are profile-wide, not
// tied to the selected event, so they live in the screen header on every
// Story Mode screen.
void storyHeaderStats(App& app) {
    Gfx& g = app.gfx_;
    const StoryState& s = app.profile_.story;
    const std::string mapWord = storyHas(s, StoryFlag::MapKnown) ? tr("ЕСТЬ") : tr("НЕТ");
    const std::string threads =
        fmt("СИГНАЛ %d/5 · СОЗВУЧИЕ %d/5 · ПРИЛИВ %d/3 · КЛЮЧИ %d/2 · ЖУРНАЛ %d/3 · КАРТА: %s",
            s.signal, s.consonance, s.tide, s.keys, storyJournalCount(s), mapWord.c_str());
    g.text(FontId::Pixel, 16, 1236, 14, pal::TextDim, threads, TextAlign::Right);
    int modules = 0;
    for (int i = 0; i < STORY_MODULE_COUNT; ++i) modules += s.modules[static_cast<size_t>(i)];
    const std::string line =
        fmt("КЕРАМИКА %d · ЛЁД НЕРЕЯ %d · СЕРДЦЕ КОВЧЕГА %d · АНТИДОТЫ %d · МОДУЛИ %d · РЕЛИКВИИ %d/5 · ЗАПИСИ %d/16",
            s.ceramics, s.ice, s.hearts, s.antidotes, modules, storyRelicCount(s), storyNoteCount(s));
    int fs = 15;
    while (fs > 9 && g.textWidth(FontId::Pixel, fs, line) > 580.0f) --fs;
    g.text(FontId::Pixel, fs, 1236, 38, pal::TextDim, line, TextAlign::Right);
}

void storyToastDraw(App& app) {
    if (app.storyToastTime_ <= 0.0f || app.storyToast_.empty()) return;
    Gfx& g = app.gfx_;
    const std::string& text = app.storyToast_;
    int fs = 19;
    while (fs > 11 && g.textWidth(FontId::Pixel, fs, text) > 860.0f) --fs;
    const float w = std::min(920.0f, g.textWidth(FontId::Pixel, fs, text) + 48.0f);
    Rect r{SCREEN_W * 0.5f - w * 0.5f, 92.0f, w, 34.0f};
    g.fillRect(r, rgba(4, 15, 23, 244));
    g.rectOutline(r, withAlpha(app.storyToastColor_, 220), 1.0f);
    g.fillRect(Rect{r.x, r.y, 4.0f, r.h}, app.storyToastColor_);
    g.text(FontId::Pixel, fs, r.cx(), r.y + 6.0f, app.storyToastColor_, text, TextAlign::Center, true);
}

// A big clickable card with a title, description and a highlighted state.
bool storyCard(App& app, const Rect& r, const std::string& title, const std::string& desc, Color accent,
               bool selected, bool enabled, int action, const std::string& footer = std::string(),
               int fontTitle = 25) {
    Gfx& g = app.gfx_;
    const bool hover = g.mouseIn(r);
    const Color base = enabled ? (hover ? rgba(11, 40, 50, 248) : rgba(6, 23, 32, 240))
                               : rgba(6, 16, 22, 232);
    g.fillRect(r, base);
    g.rectOutline(r, !enabled ? rgba(38, 50, 58, 255) : (selected || hover ? accent : pal::Border),
                  selected || hover ? 2.0f : 1.0f);
    if (enabled) g.fillRect(Rect{r.x, r.y, 4.0f, r.h}, selected ? accent : withAlpha(accent, 130));
    if (hover && enabled) g.glow(r.cx(), r.cy(), r.w * 0.5f, withAlpha(accent, 24), 1.0f);
    int ts = fontTitle;
    while (ts > 13 && g.textWidth(FontId::Bold, ts, title) > r.w - 36.0f) --ts;
    g.text(FontId::Bold, ts, r.x + 18.0f, r.y + 12.0f, enabled ? (selected || hover ? pal::White : accent)
                                                                : pal::TextMuted,
           title, TextAlign::Left, true);
    float ty = r.y + 16.0f + static_cast<float>(ts) + 6.0f;
    if (!desc.empty()) {
        ty += g.textWrapped(FontId::Regular, 16, r.x + 18.0f, ty, r.w - 36.0f,
                            enabled ? pal::Text : pal::TextMuted, desc, 2.0f);
    }
    if (!footer.empty()) {
        g.text(FontId::Pixel, 17, r.x + 18.0f, r.bottom() - 30.0f, enabled ? accent : pal::TextMuted, footer);
    }
    g.hitRegion(r, action, enabled);
    return hover;
}

// ---------------------------------------------------------------------------
// Event-specific screens
// ---------------------------------------------------------------------------

const char* kContactTypeName(int type) {
    static const char* names[5] = {
        "ЧАСТОТА СТРАЖЕЙ", "МАЯК «КАЛЛИСТО»", "ОБЛОМОК КОВЧЕГА", "ЛЕДЯНАЯ ГЛЫБА", "ЛОЖНОЕ ЭХО",
    };
    if (type < 0 || type > 4) return "?";
    return trc(names[type]);
}

void drawWhiteNoise(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    storyBackdrop(app, 0, 0.62f);
    storyHeader(app, d);
    storyHeaderStats(app);

    Rect panel{44, 132, 1192, 510};
    g.panel(panel, rgba(4, 15, 23, 220), pal::Border, true);
    const float cx = 320.0f, cy = 388.0f;
    for (int ring : {70, 120, 170, 210}) g.ring(cx, cy, static_cast<float>(ring), withAlpha(pal::Cyan, ring == 210 ? 180 : 70), 1.5f);
    g.line(cx - 220, cy, cx + 220, cy, withAlpha(pal::Cyan, 70), 1.0f);
    g.line(cx, cy - 220, cx, cy + 220, withAlpha(pal::Cyan, 70), 1.0f);
    const float sweep = app.time_ * 0.55f;
    g.line(cx, cy, cx + std::cos(sweep) * 210.0f, cy + std::sin(sweep) * 210.0f, withAlpha(pal::Cyan, 150), 2.0f);
    g.glow(cx + std::cos(sweep) * 130.0f, cy + std::sin(sweep) * 130.0f, 60.0f, withAlpha(pal::Cyan, 70), 1.0f);
    StoryState& s = app.profile_.story;
    const int count = static_cast<int>(app.storyRun_.contacts.size());
    for (int i = 0; i < count; ++i) {
        const StoryContact& c = app.storyRun_.contacts[static_cast<size_t>(i)];
        const float ang = -1.5707963f + i * (6.2831853f / static_cast<float>(std::max(1, count))) + 0.22f;
        const float rad = 80.0f + static_cast<float>(i % 3) * 46.0f;
        const float px = cx + std::cos(ang) * rad, py = cy + std::sin(ang) * rad;
        Color col = pal::CyanBright;
        if (c.probed) col = c.type == 4 ? pal::Red : pal::Green;
        const float pulse = 0.5f + 0.5f * std::sin(app.time_ * 3.0f + i * 1.4f);
        g.glow(px, py, 28.0f + pulse * 8.0f, withAlpha(col, c.probed ? 80 : 45), 1.0f);
        g.circle(px, py, c.probed ? 6.5f : 5.0f, col);
        g.ring(px, py, 11.0f + pulse * 2.0f, withAlpha(col, 170), 1.2f);
        g.text(FontId::Pixel, 16, px, py + 14.0f, col, fmt("%d", i + 1), TextAlign::Center);
        Rect hit{px - 26.0f, py - 26.0f, 52.0f, 52.0f};
        if (g.mouseIn(hit) && !c.probed) g.rectOutline(hit, pal::CyanBright, 1.0f);
        g.hitRegion(hit, ACT_STORY_CONTACT + i, !c.probed && app.storyRun_.probesLeft > 0);
    }
    g.text(FontId::Pixel, 18, cx, cy + 222.0f, pal::Cyan, tr("СЕКТОР НЕКРОПОЛИС // РАДАРНОЕ ОКНО"), TextAlign::Center);

    Rect info{590, 152, 622, 466};
    g.panel(info, rgba(5, 18, 27, 230), pal::Border, true);
    g.text(FontId::Pixel, 25, info.x + 20, info.y + 12, d.accent, tr("КОНТАКТЫ СЕАНСА"));
    g.text(FontId::Pixel, 21, info.x + 20, info.y + 50, pal::Text,
           fmt("ПРОБЫ: %d · ВЕРНЫХ: %d · ЛОЖНЫХ: %d", app.storyRun_.probesLeft, app.storyRun_.trueFound,
               app.storyRun_.falseFound));
    g.text(FontId::Pixel, 17, info.x + 20, info.y + 80, pal::TextDim,
           tr("Проба вскрывает контакт. Слушайте шум — или закончите сеанс."));
    for (int i = 0; i < count; ++i) {
        const StoryContact& c = app.storyRun_.contacts[static_cast<size_t>(i)];
        const float ry = info.y + 112.0f + i * 37.0f;
        const Color col = !c.probed ? pal::TextMuted : (c.type == 4 ? pal::Red : pal::Green);
        g.fillRect(Rect{info.x + 16, ry, info.w - 32, 32}, i % 2 == 0 ? rgba(7, 24, 33, 140) : rgba(4, 16, 24, 120));
        g.text(FontId::Pixel, 19, info.x + 26, ry + 4, col, fmt("%02d", i + 1));
        g.text(FontId::Pixel, 19, info.x + 72, ry + 4, col,
               c.probed ? tr(kContactTypeName(c.type)) : tr("НЕ ВСКРЫТ"));
        if (c.probed) g.text(FontId::Pixel, 16, info.right() - 22, ry + 6, col, fmt("+%s", c.type == 4 ? "0" : "1"),
                             TextAlign::Right);
    }
    g.text(FontId::Pixel, 17, info.x + 20, info.bottom() - 34,
           app.storyRun_.noiseHeard ? pal::TextDim : pal::Magenta,
           app.storyRun_.noiseHeard ? tr("ШУМ ПРОСЛУШАН") : tr("«СЛУШАТЬ ШУМ»: +1 СОЗВУЧИЕ, ОДИН РАЗ"));

    g.button(Rect{560, 654, 250, 44}, tr("СЛУШАТЬ ШУМ"), ACT_STORY_ACTION + 0, ButtonStyle::Primary,
             !app.storyRun_.noiseHeard, 20);
    g.button(Rect{822, 654, 240, 44}, tr("ЗАКОНЧИТЬ"), ACT_STORY_ACTION + 1, ButtonStyle::Primary, true, 20);
    g.button(Rect{1074, 654, 162, 44}, tr("ПРЕРВАТЬ"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawAsteroidBelt(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    storyBackdrop(app, 1, 0.66f);
    storyHeader(app, d);
    storyHeaderStats(app);
    static const char* titles[3] = {"ТИХИЙ КРАЙ", "СЕРДЦЕ ПОЯСА", "СТАРЫЙ ШОВ"};
    static const char* descs[3] = {
        "Мало залпов, мало керамики. Тихий край для осторожного пилота.",
        "Богаче керамикой, но залпы чаще.",
        "Средний риск. Шанс найти обломок с маяком «Каллисто»: +1 Сигнал.",
    };
    for (int i = 0; i < 3; ++i) {
        Rect card{64.0f + i * 392.0f, 182, 372, 330};
        storyCard(app, card, tr(titles[i]), tr(descs[i]), d.accent, app.storyRun_.option == i, true,
                  ACT_STORY_OPTION + i, i == 0 ? tr("ЗАЛПЫ РЕДКО · КЕРАМИКА МАЛО")
                                               : (i == 1 ? tr("ЗАЛПЫ ЧАСТО · КЕРАМИКА МНОГО")
                                                         : tr("СРЕДНИЙ РИСК · ШАНС МАЯКА")));
    }
    g.panel(Rect{64, 524, 1152, 86}, rgba(4, 15, 23, 220), pal::Border, true);
    g.textWrapped(FontId::Regular, 17, 84, 538, 1112, pal::Text, d.rules, 2.0f);
    g.text(FontId::Pixel, 19, 84, 640, pal::Amber,
           fmt("ВЫХОД В ПОЯС: 1 ЛЁД НЕРЕЯ · НА СКЛАДЕ: %d · ЦЕЛЬ: 3+ ЖИЛЫ", app.profile_.story.ice));
    g.button(Rect{884, 654, 310, 44}, tr("ВЫЙТИ В ПОЯС [Enter]"), ACT_STORY_START_DIVE, ButtonStyle::Primary, true, 21);
    g.button(Rect{64, 654, 190, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 20);
}

void drawToneRow(App& app, const std::vector<int>& tones, const std::vector<int>& input, float x, float y,
                 float step, bool showInput) {
    Gfx& g = app.gfx_;
    for (int i = 0; i < static_cast<int>(tones.size()); ++i) {
        const float cx = x + i * step;
        const bool filled = showInput && i < static_cast<int>(input.size());
        const Color col = filled ? pal::Green : pal::Yellow;
        g.circle(cx, y, 24.0f, withAlpha(col, filled ? 90 : 30));
        g.ring(cx, y, 26.0f, col, 2.0f);
        g.text(FontId::Bold, 27, cx, y - 18.0f, filled ? pal::White : pal::Yellow,
               filled ? fmt("%d", input[static_cast<size_t>(i)]) : fmt("%d", tones[static_cast<size_t>(i)]),
               TextAlign::Center, true);
    }
}

void drawGuardianTones(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    const StoryRuntime& r = app.storyRun_;
    const int gidx = clampInt(r.guardian, 0, 1);
    g.panel(Rect{82, 150, 1116, 388}, rgba(4, 15, 23, 220), pal::Border, true);
    g.text(FontId::Pixel, 23, 110, 168, d.accent, gidx == 0 ? tr("СТРАЖ «НЕМОЙ»") : tr("СТРАЖ «ПОЮЩИЙ»"));
    g.text(FontId::Pixel, 19, 110, 202, pal::TextDim,
           gidx == 0 ? tr("Повторите четыре тона. Клавиши 1–6 или клик по тону.")
                     : tr("Мелодия длиннее: шесть тонов. Клавиши 1–6 или клик по тону."));
    g.text(FontId::Pixel, 21, 110, 244, pal::Yellow, tr("МЕЛОДИЯ СТРАЖА"));
    drawToneRow(app, r.tones, r.input, 160.0f, 300.0f, 92.0f, false);
    g.text(FontId::Pixel, 21, 110, 354, pal::Cyan, tr("ВАШ ОТВЕТ"));
    drawToneRow(app, r.tones, r.input, 160.0f, 406.0f, 92.0f, true);
    g.text(FontId::Pixel, 19, 110, 454, r.toneErrors > 0 ? pal::Red : pal::TextDim,
           fmt("ОШИБОК: %d · ВВЕДЕНО: %d / %d", r.toneErrors, static_cast<int>(r.input.size()),
               static_cast<int>(r.tones.size())));
    for (int i = 0; i < 6; ++i) {
        Rect b{142.0f + i * 164.0f, 530, 140, 56};
        const bool hover = g.mouseIn(b);
        g.fillRect(b, hover ? rgba(25, 70, 80, 250) : rgba(8, 30, 40, 240));
        g.rectOutline(b, hover ? pal::CyanBright : pal::BorderHi, 1.5f);
        g.text(FontId::Bold, 30, b.cx(), b.y + 8, hover ? pal::White : pal::Yellow, fmt("%d", i + 1),
               TextAlign::Center, true);
        g.hitRegion(b, ACT_STORY_TONE + i, true);
    }
    g.text(FontId::Pixel, 17, 110, 604, pal::TextMuted, tr("Ошибка сбрасывает введённую последовательность."));
}

void drawGuardianChoice(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    const StoryState& s = app.profile_.story;
    g.panel(Rect{82, 140, 1116, 130}, rgba(4, 15, 23, 220), pal::Border, true);
    g.text(FontId::Bold, 30, 110, 154, pal::Green, tr("МЕЛОДИЯ ПОВТОРЕНА"));
    g.textWrapped(FontId::Regular, 19, 110, 200, 1060, pal::Text,
                  tr("Реликт слушает. Выберите, как говорить со Стражем. Помните: второй Страж доступен после "
                     "первого ключа и начала истории «Каллисто»."),
                  3.0f);
    static const char* titles[4] = {"СПРОСИТЬ", "СПЕТЬ", "ВЗЯТЬ", "УЙТИ"};
    static const char* descs[4] = {
        "Безопасно: +1 Сигнал и Ключ Стража. Открывает «Каллисто».",
        "Созвучие 2+: Ключ Стража, +1 Созвучие и скрытая запись. Открывает ветку «Ответ».",
        "Вырвать ключ силой: бой с двумя варденами и испорченное доверие.",
        "Без награды; вернуться можно после перезарядки.",
    };
    for (int i = 0; i < 4; ++i) {
        Rect card{82.0f + (i % 2) * 564.0f, 294.0f + (i / 2) * 172.0f, 548, 152};
        const bool enabled = i != 1 || s.consonance >= 2;
        storyCard(app, card, tr(titles[i]), tr(descs[i]), d.accent, false, enabled, ACT_STORY_OPTION + i,
                  i == 1 ? fmt("СОЗВУЧИЕ %d / 2", s.consonance) : std::string());
    }
}

void drawGuardianDone(App& app) {
    Gfx& g = app.gfx_;
    g.panel(Rect{240, 260, 800, 210}, rgba(4, 15, 23, 230), pal::BorderHi, true);
    g.text(FontId::Bold, 34, 640, 288, pal::Green, tr("СТРАЖ ОТВЕТИЛ"), TextAlign::Center, true);
    g.textWrapped(FontId::Regular, 20, 280, 352, 720, pal::Text,
                  tr("Ключ Стража записан в журнал экспедиции. Вернитесь на доску событий — следующий шаг "
                     "откроется по нитям Сигнала и Журнала."),
                  4.0f, false, TextAlign::Center);
    g.button(Rect{500, 520, 280, 46}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Primary, true, 21);
}

void drawCallisto(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    const StoryState& s = app.profile_.story;
    StoryRuntime& r = app.storyRun_;
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 220), pal::Border, true);
    // Three journal cells.
    for (int i = 0; i < 3; ++i) {
        Rect jr{70.0f + i * 150.0f, 150, 136, 38};
        const bool have = (s.journalMask & (1 << i)) != 0;
        g.fillRect(jr, have ? rgba(14, 55, 48, 240) : rgba(8, 20, 26, 230));
        g.rectOutline(jr, have ? pal::Green : pal::Border, 1.0f);
        g.text(FontId::Pixel, 19, jr.cx(), jr.y + 8, have ? pal::Green : pal::TextMuted,
               fmt("%d / 3", i + 1), TextAlign::Center);
    }
    g.text(FontId::Pixel, 22, 1220, 156, d.accent, fmt("ЖУРНАЛ «КАЛЛИСТО»: %d / 3", storyJournalCount(s)),
           TextAlign::Right);

    if (r.phase == 0) {
        static const char* titles[3] = {"ВЫЛЕТ 1 · КУРС", "ВЫЛЕТ 2 · ПОСЛЕДНИЙ СЕАНС",
                                        "ВЫЛЕТ 3 · ПРОБУЖДЕНИЕ СВЕТА"};
        static const char* descs[3] = {
            "Найти и поднять носовой самописец. Награда: 1-я часть Журнала и модуль «Аварийный маяк «Каллисто»».",
            "Борт. Три терминала: слушать или стереть. Нужно прослушать хотя бы один, чтобы получить 2-ю часть.",
            "Последний самописец. После активации — погоня и эвакуация; на выходе выберите адресата данных.",
        };
        for (int i = 0; i < 3; ++i) {
            const bool done = (s.callistoFlights & (1 << i)) != 0;
            Rect card{70.0f, 214.0f + i * 128.0f, 1140, 112};
            storyCard(app, card, tr(titles[i]), tr(descs[i]), d.accent, false, !done, ACT_STORY_OPTION + i,
                      done ? tr("ВЫЛЕТ ЗАВЕРШЁН") : tr("ВЫБРАТЬ ВЫЛЕТ"), 24);
        }
        g.text(FontId::Pixel, 19, 70, 606, pal::Amber,
               fmt("КЛЮЧ СТРАЖА ЕСТЬ · СИГНАЛ %d / 3 · ВЫЛЕТ СТОИТ 1 ЛЁД НЕРЕЯ", s.signal));
        g.button(Rect{1074, 646, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
        return;
    }
    if (r.phase == 1) {
        const int f = clampInt(r.flight, 0, 2);
        static const char* titles[3] = {"ВЫЛЕТ 1 · КУРС", "ВЫЛЕТ 2 · ПОСЛЕДНИЙ СЕАНС",
                                        "ВЫЛЕТ 3 · ПРОБУЖДЕНИЕ СВЕТА"};
        g.text(FontId::Bold, 29, 74, 210, d.accent, tr(titles[f]), TextAlign::Left, true);
        g.text(FontId::Pixel, 20, 74, 254, pal::TextDim, tr("ВЫБЕРИТЕ ПОДХОД К ОБЛОМКАМ"));
        static const char* at[2] = {"ТИХО", "НАПРЯМИК"};
        static const char* ad[2] = {"Дольше, меньше эха, больше кислорода (+20 к запасу).",
                                    "Быстрее, но можно разбудить охрану."};
        for (int i = 0; i < 2; ++i) {
            Rect card{74.0f + i * 576.0f, 304, 566, 208};
            storyCard(app, card, tr(at[i]), tr(ad[i]), d.accent, r.approach == i, true, ACT_STORY_OPTION + i);
        }
        g.button(Rect{1074, 646, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
        return;
    }
    if (r.phase == 2) {
        g.text(FontId::Bold, 29, 74, 210, d.accent, tr("ВЫЛЕТ 3 · КОМУ ПЕРЕДАТЬ ДАННЫЕ?"), TextAlign::Left, true);
        g.text(FontId::Pixel, 20, 74, 254, pal::TextDim,
               tr("Адресат определит решения Совета, доступ к прыжку и ветки финала."));
        static const char* at[4] = {"СТАНЦИИ", "КОМПАНИИ", "СТРАЖАМ", "СЕБЕ"};
        static const char* ad[4] = {"Лор, память экипажа. +3% целостности станции.",
                                    "Тритий и скидка на дальний рейс: +20 трития.",
                                    "Сигнал и Созвучие: +1 Созвучие.",
                                    "Ветка финала «Ответ»."};
        for (int i = 0; i < 4; ++i) {
            Rect card{74.0f + (i % 2) * 576.0f, 296.0f + (i / 2) * 152.0f, 566, 134};
            storyCard(app, card, tr(at[i]), tr(ad[i]), d.accent, r.address == i, true, ACT_STORY_OPTION + i);
        }
        g.button(Rect{1074, 646, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
        return;
    }
    // phase 3: launch confirmation
    const int f = clampInt(r.flight, 0, 2);
    g.text(FontId::Bold, 32, 74, 220, d.accent, tr("ВЫЛЕТ ГОТОВ"), TextAlign::Left, true);
    const std::string approachWord = r.approach == 0 ? tr("ТИХО") : tr("НАПРЯМИК");
    std::string addressPart;
    if (f == 2) {
        const char* addrKey = r.address == 0 ? "СТАНЦИИ"
                            : (r.address == 1 ? "КОМПАНИИ"
                            : (r.address == 2 ? "СТРАЖАМ" : "СЕБЕ"));
        addressPart = fmt(" · АДРЕСАТ: %s", tr(addrKey).c_str());
    }
    g.text(FontId::Pixel, 22, 74, 280, pal::Text,
           fmt("ВЫЛЕТ: %d / 3 · ПОДХОД: %s%s", f + 1, approachWord.c_str(), addressPart.c_str()));
    g.textWrapped(FontId::Regular, 19, 74, 334, 1120, pal::Text,
                  tr("Стоимость вылета: 1 Лёд Нерея. Смерть или аварийное всплытие не засчитывают вылет, но "
                     "полученные части журнала не исчезают."),
                  3.0f);
    g.button(Rect{74, 560, 360, 48}, tr("НАЧАТЬ ВЫЛЕТ [Enter]"), ACT_STORY_START_DIVE, ButtonStyle::Primary, true, 21);
    g.button(Rect{450, 560, 240, 48}, tr("ИЗМЕНИТЬ"), ACT_STORY_ACTION + 0, ButtonStyle::Ghost, true, 20);
    g.button(Rect{1074, 646, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawSimpleBriefing(App& app, const StoryEventDef& d, const std::string& body, const std::string& extra,
                        bool canStart, const std::string& startLabel) {
    Gfx& g = app.gfx_;
    g.panel(Rect{80, 150, 1120, 420}, rgba(4, 15, 23, 224), pal::Border, true);
    g.textWrapped(FontId::Regular, 21, 110, 176, 1060, pal::Text, body, 5.0f);
    if (!extra.empty()) {
        g.textWrapped(FontId::Pixel, 19, 110, 386, 1060, pal::TextDim, extra, 3.0f);
    }
    g.text(FontId::Pixel, 20, 110, 530, pal::Amber, d.reward);
    if (canStart) g.button(Rect{80, 650, 400, 46}, startLabel, ACT_STORY_START_DIVE, ButtonStyle::Primary, true, 21);
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawMoonsBriefing(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    const int left = storyDailySecondsLeft(4, app.eventNow());
    const std::string extra = fmt("ОКНО 18:00–18:40 · ДО КОНЦА ОКНА %02d:%02d\n"
                                  "ПРИЛИВ В ЗАПАСЕ: %d / 3 · НАГРАДА: 1–2 ЗАРЯДА ПРИЛИВА\n"
                                  "%s",
                                  left / 60, left % 60, app.profile_.story.tide,
                                  "АКТИВНЫЙ МОДИФИКАТОР: ЛУННОЕ ТЕЧЕНИЕ");
    drawSimpleBriefing(app, d, d.desc + "\n\n" + d.rules, extra, true, tr("ПОГРУЗИТЬСЯ [Enter]"));
}

void drawEbbBriefing(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    const StoryState& s = app.profile_.story;
    const int left = storyDailySecondsLeft(5, app.eventNow());
    g.panel(Rect{80, 146, 1120, 480}, rgba(4, 15, 23, 224), pal::Border, true);
    g.text(FontId::Pixel, 20, 108, 164, d.accent,
           fmt("ОКНО 06:00–06:40 · ДО КОНЦА ОКНА %02d:%02d · ПРИЛИВ %d / 3", left / 60, left % 60, s.tide));
    g.textWrapped(FontId::Regular, 20, 108, 202, 1060, pal::Text, d.rules, 4.0f);
    g.textWrapped(FontId::Regular, 18, 108, 330, 1060, pal::TextDim, d.reward, 3.0f);
    const int cutters = storyModuleCount(s, static_cast<int>(StoryModuleId::Cutter));
    Rect cardA{108, 394, 500, 120};
    storyCard(app, cardA, tr("УДЕРЖАТЬ ОТЛИВ · 1 ПРИЛИВ"),
              tr("+10 ходов и центральный свод открыт. Прилив будет списан при старте."), d.accent,
              app.storyRun_.optionA != 0, s.tide >= 1, ACT_STORY_OPTION + 0);
    Rect cardB{630, 394, 522, 120};
    storyCard(app, cardB, tr("ЛУННЫЙ РЕЗЕЦ"),
              tr("Открыть свод без траты Прилива. Расходуется 1 резец из запаса."), d.accent,
              app.storyRun_.optionB != 0, cutters >= 1, ACT_STORY_OPTION + 1,
              fmt("РЕЗЦОВ В ЗАПАСЕ: %d", cutters), 23);
    g.text(FontId::Pixel, 19, 108, 528, pal::Amber,
           fmt("ВЫБРАНО: %s%s · ДЛИТЕЛЬНОСТЬ: %d ХОДОВ", app.storyRun_.optionA ? "+10 ХОДОВ " : "",
               app.storyRun_.optionB ? "ЛУННЫЙ РЕЗЕЦ" : "", 40 + (app.storyRun_.optionA ? 10 : 0)));
    g.button(Rect{108, 572, 390, 46}, tr("ПОГРУЗИТЬСЯ [Enter]"), ACT_STORY_START_DIVE, ButtonStyle::Primary, true, 21);
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawSong(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    const StoryState& s = app.profile_.story;
    static const char* layerNames[4] = {"ШУМ", "ГОЛОСА", "ИМЕНА", "ЗОВ"};
    static const char* layerDescs[4] = {
        "Подсказка и краткая запись. Созвучие не растёт.",
        "Обрывок записи первой экспедиции: Созвучие +1.",
        "Координаты и имена видов, вплетённых в Хор: Сигнал +1, Созвучие +1.",
        "Скрытая запись и реликвия «Поющий кристалл»: Созвучие +2, «Шёпот» на следующее погружение.",
    };
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 222), pal::Border, true);
    const float cx = 320.0f, cy = 382.0f;
    for (int i = 0; i < 4; ++i) {
        const float rad = 58.0f + i * 48.0f;
        const bool lit = r.songLayer > i;
        g.ring(cx, cy, rad, lit ? d.accent : withAlpha(pal::BorderHi, 120), lit ? 3.0f : 1.5f);
        if (lit) g.glow(cx, cy, rad * 0.6f, withAlpha(d.accent2, 30), 1.0f);
        const float ang = -1.5707963f + i * 1.5707963f;
        g.text(FontId::Pixel, 20, cx + std::cos(ang) * rad, cy + std::sin(ang) * rad - 10,
               lit ? d.accent : pal::TextMuted, tr(layerNames[i]), TextAlign::Center);
    }
    g.circle(cx, cy, 20.0f + 4.0f * std::sin(app.time_ * 2.0f), withAlpha(d.accent, 70));
    g.text(FontId::Pixel, 23, cx, cy - 12, pal::White, fmt("%d / 4", r.songLayer), TextAlign::Center, true);

    Rect info{600, 152, 612, 460};
    g.panel(info, rgba(5, 18, 27, 230), pal::Border, true);
    g.text(FontId::Pixel, 25, info.x + 20, info.y + 12, d.accent, tr("ПЕРЕХВАТ СИГНАЛА"));
    const std::string layerWord = r.songLayer > 0 ? tr(layerNames[clampInt(r.songLayer - 1, 0, 3)]) : tr("—");
    g.text(FontId::Pixel, 19, info.x + 20, info.y + 50, pal::TextDim, fmt("СЛОЙ: %s", layerWord.c_str()));
    float ty = info.y + 84;
    for (int i = 0; i < 4; ++i) {
        const bool lit = r.songLayer > i;
        g.text(FontId::Pixel, 20, info.x + 20, ty, lit ? pal::CyanBright : pal::TextMuted,
               fmt("%d · %s", i + 1, tr(layerNames[i]).c_str()));
        ty += 25;
        ty += g.textWrapped(FontId::Regular, 15, info.x + 34, ty, info.w - 62,
                            lit ? pal::Text : pal::TextDim, tr(layerDescs[i]), 1.5f);
        ty += 8;
    }
    if (r.phase == 0) {
        const std::string quarantineTag = s.consonance >= 4 ? tr(" · КАРАНТИН!") : std::string();
        g.text(FontId::Pixel, 18, info.x + 20, info.bottom() - 92, pal::Magenta,
               fmt("СОЗВУЧИЕ %d / 5%s", s.consonance, quarantineTag.c_str()));
        if (r.songLayer >= 2 && s.journalMask != 0 && r.songAnswered < 0) {
            g.text(FontId::Pixel, 17, info.x + 20, info.bottom() - 66, pal::Yellow,
                   tr("ЕСТЬ ЖУРНАЛ «КАЛЛИСТО» — МОЖНО «ОТВЕТИТЬ»"));
        } else if (r.songAnswered >= 0) {
            g.text(FontId::Pixel, 17, info.x + 20, info.bottom() - 66, pal::TextDim, tr("ОТВЕТ ЗАПИСАН"));
        }
        g.button(Rect{600, 650, 240, 44}, tr("ГЛУБЖЕ"), ACT_STORY_ACTION + 0, ButtonStyle::Primary,
                 r.songLayer < 4, 21);
        g.button(Rect{852, 650, 240, 44}, tr("ЗАГЛУШИТЬ"), ACT_STORY_ACTION + 1, ButtonStyle::Primary,
                 r.songLayer > 0, 21);
        if (r.songLayer >= 2 && s.journalMask != 0 && r.songAnswered < 0) {
            g.button(Rect{600, 598, 150, 38}, tr("СТРАХ"), ACT_STORY_OPTION + 0, ButtonStyle::Ghost, true, 18);
            g.button(Rect{760, 598, 150, 38}, tr("ГНЕВ"), ACT_STORY_OPTION + 1, ButtonStyle::Ghost, true, 18);
            g.button(Rect{920, 598, 150, 38}, tr("ПОКОЙ"), ACT_STORY_OPTION + 2, ButtonStyle::Ghost, true, 18);
        }
    } else {
        g.text(FontId::Bold, 30, info.x + 20, info.bottom() - 100, pal::Green, tr("СЕАНС ЗАВЕРШЁН"));
        g.textWrapped(FontId::Regular, 18, info.x + 20, info.bottom() - 62, info.w - 40,
                      pal::Text, tr("Сигнал заглушён. Полученные слои и реликвии сохранены в журнале экспедиции."),
                      2.0f);
        g.button(Rect{600, 650, 300, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Primary, true, 21);
    }
    g.button(Rect{1074, 650, 162, 44}, tr("ПРЕРВАТЬ"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawQuarantine(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    const StoryState& s = app.profile_.story;
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 220), pal::Border, true);
    g.text(FontId::Pixel, 22, 70, 152, pal::Magenta, fmt("СОЗВУЧИЕ %d / 5 · ТРЕВОГА", s.consonance));
    g.textWrapped(FontId::Regular, 18, 70, 186, 600, pal::Text, d.desc, 3.0f);
    static const char* bays[3] = {"ОРАНЖЕРЕЯ", "ЖИЛОЙ БЛОК", "ЛАБОРАТОРИЯ"};
    for (int i = 0; i < 3; ++i) {
        const float bx = 760.0f + i * 160.0f, by = 200.0f;
        const float pulse = 0.5f + 0.5f * std::sin(app.time_ * 2.4f + i);
        g.glow(bx, by, 46.0f + pulse * 10.0f, withAlpha(pal::Magenta, 50), 1.0f);
        g.circle(bx, by, 16.0f, withAlpha(pal::Magenta, 160));
        g.ring(bx, by, 30.0f + pulse * 4.0f, pal::Magenta, 1.5f);
        g.text(FontId::Pixel, 16, bx, by + 38, pal::TextDim, tr(bays[i]), TextAlign::Center);
    }
    g.textWrapped(FontId::Pixel, 17, 70, 306, 1090, pal::TextDim, d.rules, 2.0f);
    if (r.phase == 0) {
        Rect cardA{70, 404, 370, 190};
        storyCard(app, cardA, tr("ЗАГЛУШИТЬ"), tr("2 антидота + 1 Лёд → Созвучие −2. Без боя."), d.accent, false,
                  s.antidotes >= 2 && s.ice >= 1, ACT_STORY_OPTION + 0,
                  fmt("АНТИДОТЫ %d/2 · ЛЁД %d/1", s.antidotes, s.ice), 24);
        Rect cardB{452, 404, 370, 190};
        storyCard(app, cardB, tr("ВЫЖЕЧЬ"), tr("Станция теряет 12% целостности. Созвучие −3."), d.accent, false, true,
                  ACT_STORY_OPTION + 1, fmt("ЦЕЛОСТНОСТЬ %d%%", app.profile_.stationIntegrity), 24);
        Rect cardC{834, 404, 370, 190};
        storyCard(app, cardC, tr("СПУСТИТЬСЯ В ОЧАГ"),
                  tr("Рейд к трём поющим узлам. Успех: Созвучие −3 и запись. Провал: +1 Созвучие и урон станции."),
                  d.accent, false, true, ACT_STORY_OPTION + 2, tr("КОРОТКИЙ РЕЙД"), 24);
    } else {
        g.text(FontId::Bold, 34, 640, 420, pal::Green, tr("ТРЕВОГА СНЯТА"), TextAlign::Center, true);
        g.textWrapped(FontId::Regular, 20, 360, 478, 560, pal::Text,
                      tr("Созвучие снижено. Уже полученные награды остаются в журнале «Экспедиции»."), 3.0f, false,
                      TextAlign::Center);
    }
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawCouncil(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 222), pal::Border, true);
    if (r.phase == 1) {
        g.text(FontId::Bold, 36, 640, 250, pal::Green, tr("ЗАСЕДАНИЕ ЗАВЕРШЕНО"), TextAlign::Center, true);
        g.textWrapped(FontId::Regular, 20, 260, 330, 760, pal::Text,
                      tr("Решения Совета записаны. Старые постановления остаются флагами и всплывут в финале."), 4.0f,
                      false, TextAlign::Center);
        g.button(Rect{520, 500, 300, 46}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Primary, true, 21);
        return;
    }
    if (r.agendaPos >= static_cast<int>(r.agenda.size())) return;
    const int item = r.agenda[static_cast<size_t>(r.agendaPos)];
    g.text(FontId::Pixel, 21, 70, 152, d.accent,
           fmt("ПОВЕСТКА %d / %d · КАПИТАН ТОРРЕС ВЕДЁТ ЗАСЕДАНИЕ", r.agendaPos + 1,
               static_cast<int>(r.agenda.size())));
    g.text(FontId::Bold, 31, 70, 196, pal::White, storyCouncilTitle(item), TextAlign::Left, true);
    g.textWrapped(FontId::Regular, 20, 70, 246, 1080, pal::Text, storyCouncilBody(item), 3.0f);
    const int count = storyCouncilOptionCount(item);
    const float gap = 16.0f;
    const float cw = (1140.0f - gap * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count));
    for (int i = 0; i < count; ++i) {
        Rect card{70.0f + i * (cw + gap), 326, cw, 230};
        storyCard(app, card, storyCouncilOptionLabel(item, i), storyCouncilOptionDesc(item, i), d.accent, false, true,
                  ACT_STORY_OPTION + i);
    }
    g.text(FontId::Pixel, 18, 70, 590, pal::TextDim,
           tr("Каждый пункт — цена сейчас и отложенное следствие, которое всплывёт позже."));
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawRings(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 222), pal::Border, true);
    static const char* arcNames[3] = {"ВНЕШНЯЯ ДУГА", "СРЕДНЯЯ ДУГА", "ВНУТРЕННЯЯ ДУГА"};
    for (int i = 0; i < 3; ++i) {
        const StoryRingArc& a = r.arcs[static_cast<size_t>(i)];
        Rect card{70.0f + i * 392.0f, 160, 372, 220};
        std::string desc;
        if (a.probed) {
            desc = fmt("ТРИТИЙ +%d · ЛЁД +%d · РИСК ШТОРМА %d%%", a.tritium, a.ice, a.risk);
        } else {
            desc = tr("Состав и риск шторма скрыты. Сделайте пробу дуги.");
        }
        const bool enabled = r.phase == 0;
        storyCard(app, card, tr(arcNames[i]), desc, d.accent, r.ringArc == i, enabled, ACT_STORY_ARC + i,
                  a.probed ? tr("ПРОБА ЕСТЬ") : tr("СОСТАВ СКРЫТ"), 24);
    }
    g.text(FontId::Pixel, 20, 70, 400, pal::Text,
           fmt("ПРОБЫ: %d · В ЖАТКЕ: %d ТРИТИЯ · ЛЁД: %d · РИСК ШТОРМА: %d%%", r.ringProbes, r.ringHaul, r.ringIce,
               r.phase == 1 ? r.ringRisk : 0));
    if (r.phase == 0) {
        g.textWrapped(FontId::Regular, 18, 70, 440, 1100, pal::TextDim, d.rules, 3.0f);
        g.button(Rect{70, 560, 330, 46}, tr("ПРОБА ДУГИ"), ACT_STORY_ACTION + 0, ButtonStyle::Ghost,
                 r.ringArc >= 0 && r.ringProbes > 0 && !r.arcs[static_cast<size_t>(std::max(0, r.ringArc))].probed &&
                     r.ringArc >= 0,
                 20);
        g.button(Rect{412, 560, 360, 46}, tr("НАЧАТЬ ПРОМЫСЕЛ"), ACT_STORY_ACTION + 1, ButtonStyle::Primary,
                 r.ringArc >= 0, 21);
    } else if (r.phase == 1) {
        g.text(FontId::Pixel, 22, 70, 444, pal::Cyan,
               fmt("ЦИКЛОВ ПРОЙДЕНО: %d · СЛЕДУЮЩИЙ ШТОРМ: %d%%", r.ringCycles, r.ringRisk));
        g.button(Rect{70, 560, 330, 46}, tr("ЕЩЁ ЦИКЛ"), ACT_STORY_ACTION + 2, ButtonStyle::Primary, true, 21);
        g.button(Rect{412, 560, 360, 46}, tr("ПОДНЯТЬ ЖАТКУ"), ACT_STORY_ACTION + 3, ButtonStyle::Primary, true, 21);
    } else {
        g.text(FontId::Bold, 30, 640, 450, r.ringStorm ? pal::Red : pal::Green,
               r.ringStorm ? tr("ЖАТКА ПОТЕРЯНА В ШТОРМЕ") : tr("ЖАТКА ПОДНЯТА"),
               TextAlign::Center, true);
        g.text(FontId::Pixel, 21, 640, 504, pal::Text,
               fmt("ДОБЫЧА: %d ТРИТИЯ · %d ЛЬДА НЕРЕЯ", r.ringStorm ? 0 : r.ringHaul, r.ringStorm ? 0 : r.ringIce),
               TextAlign::Center);
    }
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawBlindJump(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    const StoryState& s = app.profile_.story;
    static const char* slotNames[3] = {"СВЕТ ЛЮЦИДЫ", "ТЕНЬ НЕРЕЯ", "ЭХО"};
    static const char* slotHints[3] = {"Опора 1", "Опора 2", "Опора 3"};
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 222), pal::Border, true);
    g.text(FontId::Pixel, 22, 70, 152, d.accent, tr("НАСТРОЙКА ТРЁХ ОПОР"));
    if (r.phase == 1) {
        g.text(FontId::Bold, 34, 640, 300, pal::Green, tr("ПРЫЖОК СОВЕРШЁН"), TextAlign::Center, true);
        g.textWrapped(FontId::Regular, 21, 260, 376, 760, pal::Text,
                      tr("Карта Рукава открыта. Три направления — Иней, Вулканар и Молчание — ждут на доске событий. "
                         "Слепой прыжок остаётся способом выбрать направление и оплатить рейс."),
                      4.0f, false, TextAlign::Center);
        g.button(Rect{520, 540, 300, 46}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Primary, true, 21);
        return;
    }
    for (int i = 0; i < 3; ++i) {
        Rect slot{70.0f + i * 392.0f, 190, 372, 96};
        const bool hover = g.mouseIn(slot);
        g.fillRect(slot, hover ? rgba(12, 42, 55, 245) : rgba(6, 23, 32, 240));
        g.rectOutline(slot, hover ? d.accent : pal::Border, hover ? 2.0f : 1.0f);
        g.text(FontId::Pixel, 17, slot.x + 16, slot.y + 10, pal::TextDim, tr(slotHints[i]));
        g.text(FontId::Bold, 27, slot.x + 16, slot.y + 38, d.accent, tr(slotNames[r.jumpSupports[i]]));
        g.text(FontId::Pixel, 16, slot.right() - 16, slot.y + 12, pal::TextMuted, tr("КЛИК — СМЕНИТЬ"),
               TextAlign::Right);
        g.hitRegion(slot, ACT_STORY_OPTION + i, true);
    }
    g.text(FontId::Pixel, 20, 70, 312, pal::Yellow, tr("ПОДСКАЗКИ"));
    float hy = 342;
    if (s.keys >= 1) {
        g.text(FontId::Pixel, 19, 70, hy, pal::Text, tr("КЛЮЧ СТРАЖА: опора 1 — Свет Люциды, опора 2 — Тень Нерея."));
        hy += 26;
    }
    if (s.journalMask != 0) {
        g.text(FontId::Pixel, 19, 70, hy, pal::Text, tr("ЖУРНАЛ «КАЛЛИСТО»: опора 3 — Эхо."));
        hy += 26;
    }
    if (s.signal >= 4) {
        g.text(FontId::Pixel, 19, 70, hy, pal::Text, tr("СИГНАЛ 4: все три опоры сходятся."));
        hy += 26;
    }
    if (hy == 342) g.text(FontId::Pixel, 19, 70, hy, pal::TextMuted, tr("Подсказок пока нет."));

    static const char* methods[3] = {"ПО КАРТЕ · 20 ТРИТИЯ", "ПО СЛУХУ · СОЗВУЧИЕ 3+", "НАУГАД"};
    static const char* mdesc[3] = {"Безопасно и платно. Нужен Ключ Стража.",
                                   "+1 Созвучие, но на новом мире открывается хоровой диалог.",
                                   "Случайный мир и штраф к старту: «Шёпот» на следующее погружение."};
    for (int i = 0; i < 3; ++i) {
        Rect card{70.0f + i * 392.0f, 452, 372, 106};
        storyCard(app, card, tr(methods[i]), tr(mdesc[i]), d.accent, r.jumpMethod == i, true,
                  ACT_STORY_ACTION + i, "", 20);
    }
    g.button(Rect{70, 578, 372, 46}, tr("СОВЕРШИТЬ ПРЫЖОК"), ACT_STORY_ACTION + 3, ButtonStyle::Primary, true, 21);
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawGarden(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    const StoryState& s = app.profile_.story;
    g.panel(Rect{80, 146, 1120, 480}, rgba(4, 15, 23, 224), pal::Border, true);
    g.textWrapped(FontId::Regular, 20, 108, 166, 1060, pal::Text, d.desc, 4.0f);
    g.textWrapped(FontId::Regular, 18, 108, 270, 1060, pal::TextDim, d.rules, 3.0f);
    g.textWrapped(FontId::Pixel, 17, 108, 374, 1060, pal::Amber, d.reward, 2.0f);
    Rect cardA{108, 458, 520, 120};
    storyCard(app, cardA, tr("РАЗБУДИТЬ"), tr("Созвучие 2+: +2 Созвучия, запись и «Шёпот» на следующее погружение."),
              d.accent, app.storyRun_.option == 0, s.consonance >= 2, ACT_STORY_OPTION + 0,
              fmt("СОЗВУЧИЕ %d / 2", s.consonance), 24);
    Rect cardB{650, 458, 520, 120};
    storyCard(app, cardB, tr("ОСТАВИТЬ СПАТЬ"), tr("Запись и модуль «Стеклянный колпак». Без всплеска Созвучия."),
              d.accent, app.storyRun_.option == 1, true, ACT_STORY_OPTION + 1, "", 24);
    g.text(FontId::Pixel, 18, 108, 592, pal::TextDim,
           fmt("РЕЙС ОПЛАЧЕН: %d ТРИТИЯ · ВЫБОР СДЕЛАН ДО ПОГРУЖЕНИЯ", storyTravelFee(11)));
    g.button(Rect{108, 626, 420, 46}, tr("ПОГРУЗИТЬСЯ [Enter]"), ACT_STORY_START_DIVE, ButtonStyle::Primary, true, 21);
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawForge(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    const StoryState& s = app.profile_.story;
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 222), pal::Border, true);
    g.text(FontId::Pixel, 22, 70, 152, d.accent,
           fmt("КОВКА · СДЕЛАНО ЗА ВИЗИТ: %d / 2 · СОЗВУЧИЕ %d", r.forgeCrafted, s.consonance));
    g.textWrapped(FontId::Regular, 18, 70, 186, 1120, pal::TextDim, d.rules, 3.0f);
    struct Recipe {
        const char* name;
        const char* cost;
        const char* desc;
        bool locked;
    };
    const Recipe recipes[5] = {
        {"ТИХИЙ БУР", "2 КЕРАМИКИ + 1 ЛЁД", "Одно разрушение стены или льда без шума — в Стеклянном саду.", false},
        {"ЛУННЫЙ РЕЗЕЦ", "2 КЕРАМИКИ + 1 ЛЁД", "Открывает приливный свод в Великом отливе без траты Прилива.", false},
        {"ОСКОЛОЧНАЯ ПЛИТА", "3 КЕРАМИКИ", "Щит 25 в начале следующего событийного погружения.", false},
        {"ПЕПЕЛЬНАЯ ЗАПЛАТА", "2 КЕРАМИКИ + 5 ТРИТИЯ", "Ремонт станции: +6% целостности.", false},
        {"ЗАПРЕТНЫЙ РЕЦЕПТ", "СОЗВУЧИЕ 3+", "Реликвия «Пепельный гребень», но +1 Созвучие и пробуждение стражей.",
         true},
    };
    for (int i = 0; i < 5; ++i) {
        Rect card{62.0f + i * 234.0f, 256, 222, 302};
        const bool locked = recipes[i].locked && (s.consonance < 3 || storyHas(s, StoryFlag::ForgeForbidden));
        storyCard(app, card, tr(recipes[i].name), tr(recipes[i].desc), d.accent, false, !locked,
                  ACT_STORY_OPTION + i, tr(recipes[i].cost), 21);
    }
    g.text(FontId::Pixel, 18, 70, 584, pal::Amber,
           tr("Третья партия за визит разбудит кузнечных стражей: станция потеряет 8% целостности."));
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawColony(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    g.panel(Rect{80, 146, 1120, 480}, rgba(4, 15, 23, 224), pal::Border, true);
    g.textWrapped(FontId::Regular, 20, 108, 166, 1060, pal::Text, d.desc, 4.0f);
    g.textWrapped(FontId::Regular, 18, 108, 270, 1060, pal::TextDim, d.rules, 3.0f);
    g.textWrapped(FontId::Pixel, 17, 108, 370, 1060, pal::Amber, d.reward, 2.0f);
    static const char* titles[3] = {"РАЗБУДИТЬ КОЛОНИЮ", "ЗАБРАТЬ РЕАКТОР", "ОСТАВИТЬ ТИШИНУ"};
    static const char* descs[3] = {
        "Включить реактор и маяк. Риск зависит от Созвучия и Карантина; возможна инфекция.",
        "Тритий и ремонт станции: +25 трития и +6% целостности. Колонисты остаются спать.",
        "Записи и уход. Колония остаётся скрытой; флаг финала.",
    };
    for (int i = 0; i < 3; ++i) {
        Rect card{108.0f + i * 350.0f, 430, 336, 152};
        storyCard(app, card, tr(titles[i]), tr(descs[i]), d.accent, app.storyRun_.option == i, true,
                  ACT_STORY_OPTION + i);
    }
    g.text(FontId::Pixel, 18, 108, 590, pal::TextDim,
           fmt("РЕЙС ОПЛАЧЕН: %d ТРИТИЯ · ВЫБОР СДЕЛАН ДО ПОГРУЖЕНИЯ", storyTravelFee(13)));
    g.button(Rect{108, 622, 420, 46}, tr("ПОГРУЗИТЬСЯ [Enter]"), ACT_STORY_START_DIVE, ButtonStyle::Primary, true, 21);
    g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
}

void drawAwakening(App& app, const StoryEventDef& d) {
    Gfx& g = app.gfx_;
    StoryRuntime& r = app.storyRun_;
    const StoryState& s = app.profile_.story;
    g.panel(Rect{44, 132, 1192, 500}, rgba(4, 15, 23, 222), pal::Border, true);
    if (r.phase == 0) {
        g.text(FontId::Pixel, 22, 70, 152, d.accent, tr("1 · СБОРКА — ВЫБЕРИТЕ НЕСУЩУЮ"));
        static const char* names[3] = {"КЛЮЧИ СТРАЖЕЙ", "ЖУРНАЛ «КАЛЛИСТО»", "СОЗВУЧИЕ"};
        static const char* descs[3] = {
            "Опора на силу Стражей. Открывает ветку «Тишина» и «Ответ».",
            "Опора на голос экспедиции. Открывает ветку «Дверь».",
            "Опора на то, что ты слышишь. Открывает ветку «Ответ».",
        };
        for (int i = 0; i < 3; ++i) {
            Rect card{70.0f + i * 392.0f, 220, 372, 250};
            storyCard(app, card, tr(names[i]), tr(descs[i]), d.accent, r.finaleCarrier == i, true,
                      ACT_STORY_OPTION + i);
        }
        g.textWrapped(FontId::Regular, 19, 70, 510, 1100, pal::Text,
                      tr("Выбор определяет, какие финальные реплики и награды доступны. «Ответ» требует Созвучия 3+ и "
                         "всего Журнала «Каллисто»; «Дверь» — Карты Рукава; «Тишина» доступна всегда."),
                      3.0f);
        g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
        return;
    }
    if (r.phase == 1) {
        g.text(FontId::Pixel, 22, 70, 152, d.accent,
               tr("2 · НАСТРОЙКА — ПОВТОРИТЕ МЕЛОДИЮ СТРАЖЕЙ И ЗВЁЗДНУЮ ПРИВЯЗКУ"));
        g.text(FontId::Pixel, 19, 70, 188, pal::TextDim,
               fmt("ПРИЛИВ ОТМЕНИТ ОДНУ ОШИБКУ: %d · ПРЕСС-КЛАВИШИ 1–6 ИЛИ КЛИК", s.tide));
        g.text(FontId::Pixel, 21, 70, 238, pal::Yellow, tr("МЕЛОДИЯ РЕТРАНСЛЯТОРА"));
        drawToneRow(app, r.finaleTones, r.finaleInput, 152.0f, 296.0f, 112.0f, false);
        g.text(FontId::Pixel, 21, 70, 350, pal::Cyan, tr("ВАШ ОТВЕТ"));
        drawToneRow(app, r.finaleTones, r.finaleInput, 152.0f, 406.0f, 112.0f, true);
        g.text(FontId::Pixel, 19, 70, 450, pal::TextDim,
               fmt("ВВЕДЕНО: %d / %d", static_cast<int>(r.finaleInput.size()),
                   static_cast<int>(r.finaleTones.size())));
        for (int i = 0; i < 6; ++i) {
            Rect b{142.0f + i * 164.0f, 500, 140, 52};
            const bool hover = g.mouseIn(b);
            g.fillRect(b, hover ? rgba(35, 55, 75, 248) : rgba(10, 24, 34, 240));
            g.rectOutline(b, hover ? d.accent : pal::BorderHi, 1.5f);
            g.text(FontId::Bold, 29, b.cx(), b.y + 7, hover ? pal::White : pal::Yellow, fmt("%d", i + 1),
                   TextAlign::Center, true);
            g.hitRegion(b, ACT_STORY_TONE + i, true);
        }
        g.text(FontId::Pixel, 17, 70, 574, pal::TextMuted,
               tr("Ошибка без Прилива: Созвучие +1, станция −4%, перезарядка 24 часа."));
        g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
        return;
    }
    if (r.phase == 2) {
        g.text(FontId::Pixel, 22, 70, 152, d.accent, tr("3 · ВЫБОР — ЧТО СКАЗАТЬ ХОРУ"));
        static const char* names[3] = {"ТИШИНА", "ОТВЕТ", "ДВЕРЬ"};
        static const char* descs[3] = {
            "Передать в Хор тишину и закрыть ретранслятор. Реликвия «Тихий луч», очистка Созвучия.",
            "Добавить Хору новый голос. Нужны Созвучие 3+ и Журнал 3. Реликвия «Венец Люциды».",
            "Открыть систему для Рукава и передать карту в эфир. Реликвия «Маяк Рукава».",
        };
        for (int i = 0; i < 3; ++i) {
            bool enabled = true;
            if (i == 1) enabled = s.consonance >= 3 && s.journalMask == 7;
            if (i == 2) enabled = storyHas(s, StoryFlag::MapKnown);
            const bool done = (s.endingsMask & (1 << i)) != 0;
            Rect card{70.0f + i * 392.0f, 206, 372, 286};
            storyCard(app, card, tr(names[i]), tr(descs[i]), d.accent, false, enabled, ACT_STORY_OPTION + i,
                      done ? tr("ВЕТКА УЖЕ ПРОЙДЕНА · ЗАПИСЬ") : tr("ВЫБРАТЬ ВЕТКУ"), 28);
        }
        g.textWrapped(FontId::Regular, 18, 70, 520, 1100, pal::TextDim,
                      tr("Событие повторяемо: награда за ветку выдаётся один раз, дальше — запись и эпилог. Ветки не "
                         "заменяют три основные концовки."),
                      3.0f);
        g.button(Rect{1074, 650, 162, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 19);
        return;
    }
    // phase 3: result / failure
    g.text(FontId::Bold, 34, 640, 260, pal::Yellow, tr("ПОСЛЕДНИЙ СЕАНС ЗАВЕРШЁН"), TextAlign::Center, true);
    g.textWrapped(FontId::Regular, 21, 240, 330, 800, pal::Text,
                  r.message.empty() ? tr("Ретранслятор Люциды замолчал. Эпилог записан в архив.") : r.message, 4.0f,
                  false, TextAlign::Center);
    g.text(FontId::Pixel, 20, 640, 470, pal::TextDim,
           fmt("РЕЛИКВИЙ СОБРАНО: %d / %d · ВЕТОК ФИНАЛА: %d / 3", storyRelicCount(s), STORY_RELIC_COUNT,
               ((s.endingsMask & 1) ? 1 : 0) + ((s.endingsMask & 2) ? 1 : 0) + ((s.endingsMask & 4) ? 1 : 0)),
           TextAlign::Center);
    g.button(Rect{520, 530, 300, 46}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Primary, true, 21);
}

}  // namespace

// ---------------------------------------------------------------------------
// Public story screens
// ---------------------------------------------------------------------------

void App::drawStory() {
    if (storyStage_ == 0) drawStoryBoard();
    else if (storyStage_ == 1) drawStoryCarrier();
    else if (storyStage_ == 3) drawStoryJournal();
    else drawStoryEvent();
    storyToastDraw(*this);
}

void App::drawStoryBoard() {
    Gfx& g = gfx_;
    const std::vector<int> open = storyUnlockedEventIndices(profile_);
    int sel = -1;
    for (int i : open)
        if (i == storySel_) sel = i;
    if (sel < 0 && !open.empty()) sel = open.front();
    storySel_ = sel;
    if (sel >= 0) {
        storyBackdrop(*this, sel, 0.68f);
        storyHeader(*this, storyEventDefs()[static_cast<size_t>(sel)]);
    } else {
        // Nothing is open yet: do not reveal any event art or title in advance.
        g.drawBackground(g.titleBg(), 0.68f);
        g.backdrop(0.25f);
        g.gradientRect(Rect{0, 0, SCREEN_W, 118}, rgba(2, 7, 13, 210), rgba(2, 7, 13, 0), false);
        g.vignette(0.35f);
        g.text(FontId::Bold, 44, 44, 16, pal::White, tr("ЭКСПЕДИЦИИ"), TextAlign::Left, true);
        g.text(FontId::Pixel, 20, 46, 72, pal::Cyan, "STORY MODE", TextAlign::Left);
        g.fillRect(Rect{44, 104, 1192, 1}, withAlpha(pal::Border, 200));
    }
    storyHeaderStats(*this);
    // Two Expedition tools live in the header, independent of the selected
    // event: the journal (threads / resources / inventory) and the workshop.
    g.button(Rect{866.0f, 66.0f, 142.0f, 28.0f}, tr("ЖУРНАЛ [J]"), ACT_STORY_JOURNAL, ButtonStyle::Ghost, true, 16);
    g.button(Rect{1016.0f, 66.0f, 220.0f, 28.0f}, tr("ВЕРФЬ «И'ХАРАН» [F]"), ACT_STORY_CARRIER,
             ButtonStyle::Ghost, true, 16);

    // Left column: only already opened events, in registry order, without
    // numbers or any spoilers about what is still hidden.
    Rect list{22, 116, 500, 578};
    g.panel(list, rgba(4, 15, 23, 236), pal::Border, true);
    const std::time_t now = eventNow();
    if (open.empty()) {
        g.text(FontId::Bold, 92, list.cx(), list.y + 168.0f, withAlpha(pal::Cyan, 110), "?", TextAlign::Center, true);
        g.text(FontId::Pixel, 21, list.cx(), list.y + 300.0f, pal::TextDim,
               tr("ЭКСПЕДИЦИИ ПОКА НЕ ОТКРЫТЫ"), TextAlign::Center);
        g.textWrapped(FontId::Regular, 17, list.x + 40.0f, list.y + 338.0f, list.w - 80.0f, pal::TextMuted,
                      tr("Первая экспедиция откроется после первой открытой хроники."), 3.0f, false,
                      TextAlign::Center);
    } else {
        for (int k = 0; k < static_cast<int>(open.size()); ++k) {
            const int i = open[static_cast<size_t>(k)];
            const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(i)];
            Rect row{list.x + 8.0f, list.y + 8.0f + k * 36.0f, list.w - 16.0f, 33.0f};
            const bool chosen = i == sel;
            const bool hover = g.mouseIn(row);
            Color stc = pal::TextDim;
            const std::string status = storyEventStatusText(profile_.story, profile_, i, now, stc);
            if (chosen) g.fillRect(row, rgba(15, 57, 68, 244));
            else if (hover) g.fillRect(row, rgba(9, 34, 45, 235));
            if (chosen) g.rectOutline(row, d.accent, 1.2f);
            g.fillRect(Rect{row.x, row.y, 3.0f, row.h}, chosen ? d.accent : withAlpha(d.accent, 100));
            const float stw = g.textWidth(FontId::Pixel, 13, status);
            int nameFs = 19;
            while (nameFs > 12 && g.textWidth(FontId::Pixel, nameFs, d.name) > row.w - 28.0f - stw - 12.0f)
                --nameFs;
            g.text(FontId::Pixel, nameFs, row.x + 14.0f, row.y + 6.0f, chosen ? pal::White : pal::Text, d.name);
            g.text(FontId::Pixel, 13, row.right() - 8.0f, row.y + 10.0f, stc, status, TextAlign::Right);
            g.hitRegion(row, ACT_STORY_SELECT + i, true);
        }
    }

    // Right column: selected event details.
    Rect pane{534, 116, 724, 578};
    g.panel(pane, rgba(4, 15, 23, 236), pal::Border, true);
    const float px = pane.x + 22.0f, pw = pane.w - 44.0f;
    const float by = pane.bottom() - 54.0f;
    if (sel < 0) {
        g.text(FontId::Bold, 56, pane.cx(), pane.y + 154.0f, withAlpha(pal::Cyan, 140), "?", TextAlign::Center,
               true);
        g.text(FontId::Pixel, 26, pane.cx(), pane.y + 242.0f, pal::Text,
               tr("ЭКСПЕДИЦИИ ПОКА НЕ ОТКРЫТЫ"), TextAlign::Center, true);
        g.textWrapped(FontId::Regular, 19, pane.x + 80.0f, pane.y + 294.0f, pane.w - 160.0f, pal::TextDim,
                      tr("Открывайте хроники и развивайте нити — новые экспедиции появятся, когда придёт время."),
                      4.0f, false, TextAlign::Center);
        g.button(Rect{px, by, 152, 42}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 18);
        return;
    }

    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(sel)];
    g.fillRect(Rect{pane.x, pane.y, 4.0f, pane.h}, d.accent);
    int titleFs = 31;
    while (titleFs > 18 && g.textWidth(FontId::Bold, titleFs, d.name) > pw) --titleFs;
    g.text(FontId::Bold, titleFs, px, pane.y + 12, d.accent, d.name, TextAlign::Left, true);
    g.text(FontId::Pixel, 19, px, pane.y + 52, pal::TextDim, d.subtitle);
    g.text(FontId::Pixel, 15, px, pane.y + 78, pal::TextMuted, d.world);

    Rect card{pane.right() - 304.0f, pane.y + 104.0f, 280.0f, 175.0f};
    SDL_Texture* cardTex = g.storyArt(sel, 1);
    if (cardTex) g.drawTexture(cardTex, card);
    g.rectOutline(card, withAlpha(d.accent, 200), 1.0f);
    g.fillRect(Rect{card.x, card.y, 3.0f, card.h}, d.accent);

    float ty = pane.y + 104.0f;
    ty += g.textWrapped(FontId::Regular, 17, px, ty, 374.0f, pal::Text, d.desc, 3.0f);
    ty = std::max(ty, pane.y + 288.0f);
    g.text(FontId::Pixel, 17, px, ty, d.accent, tr("МЕХАНИКА"));
    ty += 23;
    ty += g.textWrapped(FontId::Regular, 15, px, ty, pw, pal::Text, d.rules, 2.0f);
    ty += 8;
    g.text(FontId::Pixel, 17, px, ty, d.accent, tr("НАГРАДА"));
    ty += 23;
    ty += g.textWrapped(FontId::Regular, 15, px, ty, pw, pal::TextDim, d.reward, 2.0f);
    ty += 8;

    Color statusColor = pal::Green;
    const std::string status = storyEventStatusText(profile_.story, profile_, sel, now, statusColor);
    std::string why = storyEventLockReason(profile_.story, profile_, sel);
    if (why.empty()) {
        std::string readyWhy;
        if (!storyEventReady(profile_.story, profile_, sel, now, &readyWhy)) why = readyWhy;
    }
    g.text(FontId::Pixel, 18, px, ty, statusColor, fmt("СТАТУС: %s", status.c_str()));
    ty += 24;
    if (!why.empty()) {
        ty += g.textWrapped(FontId::Pixel, 15, px, ty, pw, pal::Amber, why, 2.0f);
    } else {
        g.text(FontId::Pixel, 15, px, ty, pal::TextDim,
               tr("Все условия выполнены — событие можно открыть."));
        ty += 22;
    }

    const bool ready = storyEventReady(profile_.story, profile_, sel, now, nullptr);
    g.button(Rect{px, by, 152, 42}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 18);
    g.button(Rect{pane.right() - 22.0f - 196.0f, by, 196, 42}, tr("ОТКРЫТЬ [Enter]"), ACT_STORY_ENTER,
             ButtonStyle::Primary, ready, 20);
}

void App::drawStoryCarrier() {
    Gfx& g = gfx_;
    g.drawBackground(g.titleBg(), 0.55f);
    g.backdrop(0.3f);
    g.vignette(0.4f);
    const StoryState& s = profile_.story;
    const int endings = endingsUnlockedCount(profile_);
    g.text(FontId::Bold, 44, 44, 18, pal::White, tr("ВЕРФЬ «И'ХАРАН»"), TextAlign::Left, true);
    g.text(FontId::Pixel, 20, 46, 74, pal::Cyan,
           tr("КОВЧЕГ-НОСИТЕЛЬ // РЕМОНТНЫЙ ДОК «ЯКОРЬ»"));
    storyHeaderStats(*this);
    g.fillRect(Rect{44, 104, 1192, 1}, withAlpha(pal::Border, 200));

    Rect left{44, 128, 520, 520};
    g.panel(left, rgba(4, 15, 23, 228), pal::Border, true);
    g.textWrapped(FontId::Regular, 19, left.x + 20, left.y + 16, left.w - 40, pal::Text,
                  tr("Ковчег-носитель «И'Харан» лежит в «Гнезде носителя» на дне Абиссали. Его поднимают лебёдкой, "
                     "ремонтируют в доке «Якоря» и швартуют к орбитальному ядру. Готовый «И'Харан» открывает "
                     "«Слепой прыжок»."),
                  3.0f);
    float ly = left.y + 132;
    g.text(FontId::Pixel, 18, left.x + 20, ly, pal::Cyan, tr("РЕСУРСЫ РЕМОНТА"));
    ly += 28;
    g.text(FontId::Pixel, 19, left.x + 20, ly, pal::Text,
           fmt("КЕРАМИКА: %d / %d · ЛЁД НЕРЕЯ: %d / %d", s.ceramics, STORY_CARRIER_COST_HULL, s.ice,
               STORY_CARRIER_COST_SCREENS));
    ly += 28;
    g.text(FontId::Pixel, 19, left.x + 20, ly, pal::Text,
           fmt("СЕРДЦЕ КОВЧЕГА: %d / 1 · ТРИТИЙ НА СКЛАДЕ: %d / %d", s.hearts, profile_.bank,
               STORY_CARRIER_COST_TRITIUM));
    ly += 34;
    g.fillRect(Rect{left.x + 20, ly, left.w - 40, 1}, withAlpha(pal::Border, 160));
    ly += 14;
    const std::string statusLine = storyHas(s, StoryFlag::CarrierReady)
                                       ? tr("«И'ХАРАН» ОТРЕМОНТИРОВАН И ПРИШВАРТОВАН")
                                       : (storyHas(s, StoryFlag::CarrierRaised) ? tr("КОРПУС В ДОКЕ — ИДЁТ РЕМОНТ")
                                                                                : tr("КОРПУС ЕЩЁ НЕ ПОДНЯТ"));
    g.text(FontId::Pixel, 21, left.x + 20, ly, storyHas(s, StoryFlag::CarrierReady) ? pal::Green : pal::Amber,
           statusLine);
    ly += 40;
    g.textWrapped(FontId::Pixel, 16, left.x + 20, ly, left.w - 40, pal::TextDim,
                  tr("Гнездо носителя открывается после первой концовки и Сигнала 2. Там же лежит гарантированный "
                     "трофей — Сердце ковчега."),
                  2.5f);

    Rect right{584, 128, 674, 520};
    g.panel(right, rgba(4, 15, 23, 228), pal::Border, true);
    struct Step {
        const char* title;
        const char* desc;
        std::string cost;
    };
    const Step steps[5] = {
        {"НАЙТИ «ГНЕЗДО НОСИТЕЛЯ»", "Абиссаль: навигационное ядро, терминал-калибровка и Сердце ковчега.",
         "НУЖНЫ: КОНЦОВКА 1+ · СИГНАЛ 2+"},
        {"ПОДНЯТЬ КОРПУС ЛЕБЁДКОЙ", "Корпус «И'Харана» — на поверхности, в ремонтном доке «Якоря».",
         "КУЛДАУН ЛЕБЁДКИ: 24 ЧАСА"},
        {"ОБШИВКА", "Керамико-металлический сплав закрывает пробоины корпуса.", "4 КЕРАМИКИ"},
        {"ТЕПЛОВЫЕ ЭКРАНЫ", "Лёд Нерея удерживает тепло при прыжке через нить Стражей.", "2 ЛЬДА НЕРЕЯ"},
        {"РЕАКТОР", "Сердце ковчега запускает реактор; «И'Харан» готов к прыжку.",
         fmt("1 СЕРДЦЕ КОВЧЕГА + %d ТРИТИЯ", STORY_CARRIER_COST_TRITIUM)},
    };
    for (int i = 0; i < 5; ++i) {
        const float ry = right.y + 14.0f + i * 97.0f;
        Rect row{right.x + 14.0f, ry, right.w - 28.0f, 88.0f};
        const bool done = (i == 0 && storyHas(s, StoryFlag::CarrierFound)) ||
                          (i == 1 && storyHas(s, StoryFlag::CarrierRaised)) ||
                          (i == 2 && storyHas(s, StoryFlag::CarrierHull)) ||
                          (i == 3 && storyHas(s, StoryFlag::CarrierScreens)) ||
                          (i == 4 && storyHas(s, StoryFlag::CarrierReactor));
        const bool active = (i == 0 && !done) || (i == 1 && !done && storyHas(s, StoryFlag::CarrierFound)) ||
                            (i == 2 && !done && storyHas(s, StoryFlag::CarrierRaised)) ||
                            (i == 3 && !done && storyHas(s, StoryFlag::CarrierHull)) ||
                            (i == 4 && !done && storyHas(s, StoryFlag::CarrierScreens));
        g.fillRect(row, done ? rgba(10, 46, 38, 238) : (active ? rgba(9, 32, 43, 238) : rgba(5, 17, 24, 228)));
        g.rectOutline(row, done ? pal::Green : (active ? pal::CyanBright : pal::Border), 1.0f);
        g.fillRect(Rect{row.x, row.y, 3.0f, row.h}, done ? pal::Green : (active ? pal::CyanBright : pal::Border));
        g.text(FontId::Pixel, 20, row.x + 14, row.y + 7, done ? pal::Green : (active ? pal::White : pal::TextDim),
               fmt("%d · %s", i + 1, tr(steps[i].title).c_str()));
        g.textWrapped(FontId::Regular, 14, row.x + 14, row.y + 28, row.w - 190, pal::TextDim, tr(steps[i].desc),
                      1.5f);
        g.text(FontId::Pixel, 15, row.x + 14, row.bottom() - 20, pal::Amber, steps[i].cost);
        if (done) {
            g.text(FontId::Pixel, 18, row.right() - 16, row.y + 30, pal::Green, tr("ГОТОВО"), TextAlign::Right);
        } else if (active) {
            g.button(Rect{row.right() - 160, row.y + 28, 146, 34}, tr("ВЫПОЛНИТЬ"), ACT_STORY_CARRIER_ACTION + i,
                     ButtonStyle::Primary, true, 17);
        } else {
            g.text(FontId::Pixel, 16, row.right() - 16, row.y + 34, pal::TextMuted, tr("ЗАКРЫТО"), TextAlign::Right);
        }
    }
    g.button(Rect{44, 660, 200, 44}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 20);
    g.button(Rect{256, 660, 200, 44}, tr("ЖУРНАЛ [J]"), ACT_STORY_JOURNAL, ButtonStyle::Ghost, true, 20);
    (void)endings;
}

void App::drawStoryJournal() {
    Gfx& g = gfx_;
    const StoryState& s = profile_.story;
    g.drawBackground(g.titleBg(), 0.62f);
    g.backdrop(0.24f);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.35f, 0.7f);
    g.vignette(0.35f);
    g.gradientRect(Rect{0, 0, SCREEN_W, 118}, rgba(2, 7, 13, 210), rgba(2, 7, 13, 0), false);
    g.text(FontId::Bold, 44, 44, 14, pal::White, tr("ЖУРНАЛ ЭКСПЕДИЦИЙ"), TextAlign::Left, true);
    g.text(FontId::Pixel, 20, 46, 70, pal::Cyan,
           tr("НИТИ · РЕСУРСЫ · МОДУЛИ · РЕЛИКВИИ · ЗАПИСИ"), TextAlign::Left);
    g.fillRect(Rect{44, 104, 1192, 1}, withAlpha(pal::Border, 200));
    storyHeaderStats(*this);

    static const char* tabNames[5] = {"НИТИ", "РЕСУРСЫ", "МОДУЛИ", "РЕЛИКВИИ", "ЗАПИСИ"};
    storyJournalTab_ = clampInt(storyJournalTab_, 0, 4);
    for (int i = 0; i < 5; ++i) {
        g.button(Rect{44.0f + i * 240.0f, 114.0f, 232.0f, 36.0f}, tr(tabNames[i]), ACT_STORY_JOURNAL_TAB + i,
                 ButtonStyle::Ghost, true, 20, storyJournalTab_ == i);
    }

    Rect body{44, 160, 1192, 488};
    g.panel(body, rgba(4, 15, 23, 224), pal::Border, true);

    auto card = [&](const Rect& r, const std::string& title, const std::string& value, const std::string& desc,
                    Color accent, bool dim) {
        g.fillRect(r, rgba(6, 23, 32, 238));
        g.rectOutline(r, dim ? pal::Border : withAlpha(accent, 210), 1.0f);
        g.fillRect(Rect{r.x, r.y, 3.0f, r.h}, dim ? withAlpha(accent, 80) : accent);
        g.text(FontId::Pixel, 22, r.x + 18.0f, r.y + 12.0f, dim ? pal::TextDim : accent, title);
        if (!value.empty())
            g.text(FontId::Bold, 25, r.right() - 18.0f, r.y + 8.0f, dim ? pal::TextMuted : accent, value,
                   TextAlign::Right, true);
        g.textWrapped(FontId::Regular, 16, r.x + 18.0f, r.y + 48.0f, r.w - 36.0f,
                      dim ? pal::TextMuted : pal::Text, desc, 2.5f);
    };

    if (storyJournalTab_ == 0) {
        struct ThreadInfo {
            const char* name;
            const char* desc;
        };
        static const ThreadInfo threads[6] = {
            {"СИГНАЛ",
             "Сила сигнала вашего маяка. Растёт от верных контактов, расшифрованных имён и находок в глубинах; "
             "открывает новые экспедиции и нужен для финала."},
            {"СОЗВУЧИЕ",
             "Насколько вы слышите Хор. Нужно для песен, разговоров со Стражами и ветки «Ответ»; при 4+ "
             "начинается Карантин."},
            {"ПРИЛИВ",
             "Заряд приливного течения. Пополняется в «Танцующих лунах»; тратится в «Великом отливе» и в финале, "
             "чтобы удержать воду или отменить ошибку."},
            {"КЛЮЧИ СТРАЖЕЙ",
             "Ключи Немого и Поющего. Их дают Стражи; открывают историю «Каллисто» и нужны для «Слепого прыжка» "
             "и финального ретранслятора."},
            {"ЖУРНАЛ «КАЛЛИСТО»",
             "Три части последнего полёта: курс, борт и голос. Собираются в трёх вылетах; журнал открывает "
             "второго Стража, финал и решения Совета."},
            {"КАРТА РУКАВА",
             "Звёздная привязка после первого «Слепого прыжка». Открывает Иней, Вулканар и Молчание."},
        };
        const std::string mapWord = storyHas(s, StoryFlag::MapKnown) ? tr("ЕСТЬ") : tr("НЕТ");
        const std::string values[6] = {
            fmt("%d / 5", s.signal), fmt("%d / 5", s.consonance), fmt("%d / 3", s.tide),
            fmt("%d / 2", s.keys), fmt("%d / 3", storyJournalCount(s)), mapWord,
        };
        const Color colors[6] = {pal::Cyan, pal::Violet, pal::CyanBright,
                                 pal::Amber, pal::Green, pal::Violet};
        for (int i = 0; i < 6; ++i) {
            const int col = i % 2, row = i / 2;
            Rect r{body.x + 16.0f + col * 586.0f, body.y + 16.0f + row * 156.0f, 574.0f, 144.0f};
            card(r, tr(threads[i].name), values[i], tr(threads[i].desc), colors[i], false);
        }
    } else if (storyJournalTab_ == 1) {
        struct ResourceInfo {
            const char* name;
            const char* desc;
            int value;
        };
        const ResourceInfo resources[4] = {
            {"КЕРАМИКА",
             "Керамико-металлический сплав из Пояса осколков. Нужен для обшивки «И'Харана», пепельной заплаты и "
             "решений Совета.", s.ceramics},
            {"ЛЁД НЕРЕЯ",
             "Ледяные глыбы из Колец Нерея. Оплачивают орбитальные выходы, тепловые экраны «И'Харана» и "
             "карантинные протоколы. Если льда нет, станция даёт аванс на вылет в Кольца.", s.ice},
            {"СЕРДЦЕ КОВЧЕГА",
             "Живое ядро ковчега-семени из «Гнезда носителя». Одно на реактор «И'Харана».", s.hearts},
            {"АНТИДОТЫ",
             "Запас станции для Карантина: 2 антидота и 1 Лёд Нерея глушат тревогу. Пополняются решениями Совета.",
             s.antidotes},
        };
        const Color colors[4] = {pal::Amber, pal::Cyan, pal::Green, pal::Green};
        for (int i = 0; i < 4; ++i) {
            const int col = i % 2, row = i / 2;
            Rect r{body.x + 16.0f + col * 586.0f, body.y + 16.0f + row * 236.0f, 574.0f, 222.0f};
            card(r, tr(resources[i].name), fmt("%d", resources[i].value), tr(resources[i].desc), colors[i], false);
        }
    } else if (storyJournalTab_ == 2) {
        const Color colors[STORY_MODULE_COUNT] = {pal::Text, pal::Cyan, pal::CyanBright, pal::Cyan, pal::Amber};
        for (int i = 0; i < STORY_MODULE_COUNT; ++i) {
            const int col = i % 2, row = i / 2;
            Rect r{body.x + 16.0f + col * 586.0f, body.y + 16.0f + row * 156.0f, 574.0f, 144.0f};
            const int count = s.modules[static_cast<size_t>(i)];
            card(r, tr(storyModuleName(i)), fmt("%d / 3", count), storyModuleDesc(i), colors[i], count <= 0);
        }
    } else if (storyJournalTab_ == 3) {
        const Color colors[STORY_RELIC_COUNT] = {pal::Violet, pal::Cyan, pal::Amber, pal::Violet, pal::Orange};
        for (int i = 0; i < STORY_RELIC_COUNT; ++i) {
            const int col = i % 2, row = i / 2;
            Rect r{body.x + 16.0f + col * 586.0f, body.y + 16.0f + row * 156.0f, 574.0f, 144.0f};
            const bool owned = s.relics[static_cast<size_t>(i)] != 0;
            card(r, owned ? tr(storyRelicName(i)) : std::string("???"), owned ? tr("ЕСТЬ") : std::string(),
                 owned ? storyRelicDesc(i) : tr("Реликвия ещё не найдена."), colors[i], !owned);
        }
    } else {
        std::vector<int> notes;
        for (int i = 0; i < STORY_NOTE_COUNT; ++i)
            if (s.notesMask & (1u << i)) notes.push_back(i);
        if (notes.empty()) {
            g.text(FontId::Bold, 28, body.cx(), body.y + 170.0f, pal::TextDim,
                   tr("ПОЛЕВЫХ ЗАПИСЕЙ ПОКА НЕТ"), TextAlign::Center, true);
            g.textWrapped(FontId::Regular, 19, body.x + 200.0f, body.y + 222.0f, body.w - 400.0f, pal::TextMuted,
                          tr("Полевые записи появляются, когда вы узнаёте что-то новое об экспедициях."), 4.0f,
                          false, TextAlign::Center);
        } else {
            bool selectedValid = false;
            for (int n : notes)
                if (n == storyNoteSel_) selectedValid = true;
            if (!selectedValid) storyNoteSel_ = notes.front();
            Rect lp{body.x + 12.0f, body.y + 12.0f, 352.0f, body.h - 24.0f};
            g.fillRect(lp, rgba(4, 16, 24, 220));
            g.rectOutline(lp, pal::Border, 1.0f);
            for (int k = 0; k < static_cast<int>(notes.size()); ++k) {
                const int idx = notes[static_cast<size_t>(k)];
                Rect row{lp.x + 6.0f, lp.y + 4.0f + k * 28.0f, lp.w - 12.0f, 26.0f};
                const bool selected = idx == storyNoteSel_;
                if (selected) g.fillRect(row, rgba(15, 57, 68, 244));
                else if (g.mouseIn(row)) g.fillRect(row, rgba(9, 34, 45, 235));
                g.text(FontId::Pixel, 16, row.x + 8.0f, row.y + 4.0f, selected ? pal::CyanBright : pal::Text,
                       storyNoteTitle(idx));
                g.hitRegion(row, ACT_STORY_NOTE + idx, true);
            }
            Rect rp{body.x + 372.0f, body.y + 12.0f, body.w - 384.0f, body.h - 24.0f};
            g.fillRect(rp, rgba(5, 18, 27, 230));
            g.rectOutline(rp, pal::Border, 1.0f);
            if (storyNoteSel_ >= 0 && storyNoteSel_ < STORY_NOTE_COUNT) {
                g.text(FontId::Pixel, 15, rp.x + 28.0f, rp.y + 18.0f, pal::Cyan, tr("ПОЛЕВАЯ ЗАПИСЬ"));
                g.text(FontId::Bold, 30, rp.x + 28.0f, rp.y + 46.0f, pal::White, storyNoteTitle(storyNoteSel_),
                       TextAlign::Left, true);
                g.fillRect(Rect{rp.x + 28.0f, rp.y + 92.0f, rp.w - 56.0f, 1.0f}, withAlpha(pal::Border, 200));
                g.textWrapped(FontId::Regular, 21, rp.x + 28.0f, rp.y + 110.0f, rp.w - 56.0f, pal::Text,
                              storyNoteText(storyNoteSel_), 5.0f);
            }
        }
    }

    g.button(Rect{44, 658, 200, 42}, tr("НАЗАД [Esc]"), ACT_STORY_BACK, ButtonStyle::Ghost, true, 20);
    g.text(FontId::Pixel, 16, 1236, 672, pal::TextMuted, tr("← → — разделы · клик — выбор записи"),
           TextAlign::Right);
}

void App::drawStoryEvent() {
    if (storyEvent_ < 0 || storyEvent_ >= STORY_EVENT_COUNT) {
        storyStage_ = 0;
        drawStoryBoard();
        return;
    }
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(storyEvent_)];
    switch (storyEvent_) {
        case 0: drawWhiteNoise(*this, d); break;
        case 1: drawAsteroidBelt(*this, d); break;
        case 2:
            storyBackdrop(*this, 2, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            if (storyRun_.phase == 0) drawGuardianTones(*this, d);
            else if (storyRun_.phase == 1) drawGuardianChoice(*this, d);
            else drawGuardianDone(*this);
            break;
        case 3:
            storyBackdrop(*this, 3, 0.64f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawCallisto(*this, d);
            break;
        case 4:
            storyBackdrop(*this, 4, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawMoonsBriefing(*this, d);
            break;
        case 5:
            storyBackdrop(*this, 5, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawEbbBriefing(*this, d);
            break;
        case 6:
            storyBackdrop(*this, 6, 0.64f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawSong(*this, d);
            break;
        case 7:
            storyBackdrop(*this, 7, 0.64f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawQuarantine(*this, d);
            break;
        case 8:
            storyBackdrop(*this, 8, 0.64f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawCouncil(*this, d);
            break;
        case 9:
            storyBackdrop(*this, 9, 0.64f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawRings(*this, d);
            break;
        case 10:
            storyBackdrop(*this, 10, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawBlindJump(*this, d);
            break;
        case 11:
            storyBackdrop(*this, 11, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawGarden(*this, d);
            break;
        case 12:
            storyBackdrop(*this, 12, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawForge(*this, d);
            break;
        case 13:
            storyBackdrop(*this, 13, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawColony(*this, d);
            break;
        case 14:
            storyBackdrop(*this, 14, 0.62f);
            storyHeader(*this, d);
            storyHeaderStats(*this);
            drawAwakening(*this, d);
            break;
        default:
            break;
    }
}

}  // namespace triton
