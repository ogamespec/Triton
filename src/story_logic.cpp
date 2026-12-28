#include "app.h"

#include "game.h"
#include "save.h"
#include "story.h"

#include <algorithm>
#include <cmath>

namespace triton {

namespace {

bool storyArtifactEquipped(const Profile& p, int artifactId) {
    for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
            if (p.artifactSlots[static_cast<size_t>(sh)][static_cast<size_t>(slot)] == artifactId + 1) return true;
        }
    }
    return false;
}

int gainSignal(StoryState& s, int amount) {
    const int before = s.signal;
    s.signal = clampInt(s.signal + amount, 0, 5);
    return s.signal - before;
}

int gainConsonance(StoryState& s, int amount) {
    const int before = s.consonance;
    s.consonance = clampInt(s.consonance + amount, 0, 5);
    return s.consonance - before;
}

int gainTide(StoryState& s, int amount) {
    const int before = s.tide;
    s.tide = clampInt(s.tide + amount, 0, 3);
    return s.tide - before;
}

bool councilCanAfford(const Profile& p, int item, int opt, std::string* why) {
    auto no = [&](const char* msg) {
        if (why) *why = tr(msg);
        return false;
    };
    const StoryState& s = p.story;
    if (item == 0) {
        if (opt == 0 && p.bank < 15) return no("Недостаточно трития.");
        if (opt == 1 && s.ceramics < 2) return no("Недостаточно керамики.");
    } else if (item == 2) {
        if (opt == 0 && s.ice < 1) return no("Нужен 1 Лёд Нерея.");
    } else if (item == 3) {
        if (s.ceramics < 3) return no("Нужно 3 Керамики.");
    }
    if (why) why->clear();
    return true;
}

std::string councilApply(Profile& p, int item, int opt) {
    StoryState& s = p.story;
    switch (item) {
        case 0:
            if (opt == 0) {
                p.bank -= 15;
                p.stationIntegrity = std::min(STATION_MAX_INTEGRITY, p.stationIntegrity + 5);
                storySet(s, StoryFlag::CouncilAirPaid);
                return fmt("Оранжерея и воздух: целостность станции +5%% (%d%%).", p.stationIntegrity);
            }
            if (opt == 1) {
                s.ceramics -= 2;
                p.stationIntegrity = std::min(STATION_MAX_INTEGRITY, p.stationIntegrity + 5);
                storySet(s, StoryFlag::CouncilAirCeramic);
                return fmt("Оранжерея и воздух: целостность станции +5%% (%d%%).", p.stationIntegrity);
            }
            p.stationIntegrity = std::max(1, p.stationIntegrity - 3);
            storySet(s, StoryFlag::CouncilAirRefused);
            return fmt("Совет отказал оранжерее: целостность станции −3%% (%d%%).", p.stationIntegrity);
        case 1:
            if (opt == 0) {
                storySet(s, StoryFlag::JournalStation);
                p.stationIntegrity = std::min(STATION_MAX_INTEGRITY, p.stationIntegrity + 3);
                return tr("Журнал «Каллисто» передан станции. Флаг финала записан.");
            }
            if (opt == 1) {
                storySet(s, StoryFlag::JournalCompany);
                p.bank += 20;
                return tr("Журнал «Каллисто» продан компании: +20 трития.");
            }
            if (opt == 2) {
                storySet(s, StoryFlag::JournalGuardians);
                gainConsonance(s, 1);
                return tr("Журнал «Каллисто» передан Стражам: Созвучие +1.");
            }
            storySet(s, StoryFlag::JournalSelf);
            return tr("Журнал «Каллисто» оставлен себе. Флаг финала записан.");
        case 2:
            if (opt == 0) {
                s.ice -= 1;
                gainConsonance(s, -1);
                storySet(s, StoryFlag::CouncilVentFixed);
                return tr("Холод в вентиляции устранён: Созвучие −1.");
            }
            p.stationIntegrity = std::max(1, p.stationIntegrity - 4);
            return fmt("Вентиляция осталась холодной: целостность станции −4%% (%d%%).", p.stationIntegrity);
        case 3:
            if (opt == 0) {
                s.ceramics -= 3;
                p.stationIntegrity = std::min(STATION_MAX_INTEGRITY, p.stationIntegrity + 8);
                storySet(s, StoryFlag::CouncilPatch);
                return fmt("Керамическая заплата: целостность станции +8%% (%d%%).", p.stationIntegrity);
            }
            s.ceramics -= 3;
            p.bank += 18;
            storySet(s, StoryFlag::CouncilPatchSold);
            return tr("Заплата продана компании: +18 трития.");
        case 4:
            if (opt == 0) {
                storySet(s, StoryFlag::CouncilWhaleLab);
                s.notesMask |= 1u << 15;
                return tr("Образец кита передан лаборатории: полевая запись и флаг финала.");
            }
            if (opt == 1) {
                storySet(s, StoryFlag::CouncilWhaleCompany);
                p.bank += 25;
                return tr("Образец кита продан компании: +25 трития.");
            }
            storySet(s, StoryFlag::CouncilWhaleForge);
            s.ceramics += 2;
            return tr("Образец кита переплавлен в Кузне: +2 Керамики.");
        case 5:
            if (opt == 0) {
                storySet(s, StoryFlag::CouncilWormLab);
                s.notesMask |= 1u << 15;
                return tr("Образец Червя передан лаборатории: полевая запись и флаг финала.");
            }
            if (opt == 1) {
                storySet(s, StoryFlag::CouncilWormCompany);
                p.bank += 20;
                return tr("Образец Червя продан компании: +20 трития.");
            }
            storySet(s, StoryFlag::CouncilWormForge);
            s.ice += 1;
            return tr("Образец Червя переплавлен в Кузне: +1 Лёд Нерея.");
        case 6:
            storySet(s, StoryFlag::ChildrenOfCry);
            s.notesMask |= 1u << 15;
            return tr("«Дети Крика» выслушаны: полевая запись и флаг финала.");
        case 7:
            if (opt == 0) {
                storySet(s, StoryFlag::CouncilRefugeeSheltered);
                p.stationIntegrity = std::max(1, p.stationIntegrity - 2);
                return tr("Беженец приютён: флаг финала, −2% целостности станции.");
            }
            if (opt == 1) {
                storySet(s, StoryFlag::CouncilRefugeeCompany);
                p.bank += 15;
                return tr("Беженец выдан компании: +15 трития.");
            }
            storySet(s, StoryFlag::CouncilRefugeeQuarantined);
            return tr("Беженец отправлен в карантин. Флаг финала записан.");
        default:
            break;
    }
    return {};
}

}  // namespace

void App::setStoryToast(const std::string& text, Color color) {
    storyToast_ = text;
    storyToastColor_ = color;
    storyToastTime_ = 3.2f;
}

void App::storyAddNote(int index) {
    if (index < 0 || index >= STORY_NOTE_COUNT) return;
    profile_.story.notesMask |= 1u << index;
}

void App::openStory() {
    storyReturn_ = Screen::Menu;
    storyStage_ = 0;
    storyEvent_ = -1;
    storyRun_ = StoryRuntime{};
    storyToastTime_ = 0.0f;
    setScreen(Screen::Story);
    audio_.play(Sfx::UiClick);
}

void App::storyOpenCarrier() {
    storyStage_ = 1;
    storyEvent_ = -1;
    storyRun_ = StoryRuntime{};
    audio_.play(Sfx::UiClick, 0.7f);
}

bool App::storyHandleKey(int sc) {
    if (screen_ != Screen::Story) return false;
    if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) {
        dispatchAction(ACT_STORY_BACK);
        return true;
    }
    if (storyStage_ == 0) {
        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W || sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
            // Only opened events are listed; arrows cycle through them, never
            // through hidden story entries.
            const std::vector<int> open = storyUnlockedEventIndices(profile_);
            if (!open.empty()) {
                int pos = 0;
                for (int k = 0; k < static_cast<int>(open.size()); ++k) {
                    if (open[static_cast<size_t>(k)] == storySel_) {
                        pos = k;
                        break;
                    }
                }
                const int n = static_cast<int>(open.size());
                pos = (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) ? (pos + n - 1) % n : (pos + 1) % n;
                storySel_ = open[static_cast<size_t>(pos)];
                audio_.play(Sfx::UiMove);
            }
        } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
            dispatchAction(ACT_STORY_ENTER);
        } else if (sc == SDL_SCANCODE_J) {
            dispatchAction(ACT_STORY_JOURNAL);
        } else if (sc == SDL_SCANCODE_F) {
            dispatchAction(ACT_STORY_CARRIER);
        }
        return true;
    }
    if (storyStage_ == 3) {
        if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
            storyJournalTab_ = clampInt(storyJournalTab_ - 1, 0, 4);
            audio_.play(Sfx::UiMove);
        } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
            storyJournalTab_ = clampInt(storyJournalTab_ + 1, 0, 4);
            audio_.play(Sfx::UiMove);
        } else if ((sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W || sc == SDL_SCANCODE_DOWN ||
                    sc == SDL_SCANCODE_S) &&
                   storyJournalTab_ == 4) {
            std::vector<int> notes;
            for (int i = 0; i < STORY_NOTE_COUNT; ++i)
                if (profile_.story.notesMask & (1u << i)) notes.push_back(i);
            if (!notes.empty()) {
                int pos = 0;
                for (int k = 0; k < static_cast<int>(notes.size()); ++k)
                    if (notes[static_cast<size_t>(k)] == storyNoteSel_) pos = k;
                const int n = static_cast<int>(notes.size());
                pos = (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) ? (pos + n - 1) % n : (pos + 1) % n;
                storyNoteSel_ = notes[static_cast<size_t>(pos)];
                audio_.play(Sfx::UiMove);
            }
        }
        return true;
    }
    if (storyStage_ == 1) {
        if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
            dispatchAction(ACT_STORY_CARRIER_ACTION + 0);
        } else if (sc == SDL_SCANCODE_J) {
            dispatchAction(ACT_STORY_JOURNAL);
        }
        return true;
    }
    if (storyStage_ == 2) {
        if (storyEvent_ == 2 && storyRun_.phase == 0) {
            if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_6)
                dispatchAction(ACT_STORY_TONE + (sc - SDL_SCANCODE_1));
        } else if (storyEvent_ == 14 && storyRun_.phase == 1) {
            if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_6)
                dispatchAction(ACT_STORY_TONE + (sc - SDL_SCANCODE_1));
        } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
            if (storyDiveEventFor(storyEvent_) >= 0 && storyRun_.phase <= 0)
                dispatchAction(ACT_STORY_START_DIVE);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Opening events
// ---------------------------------------------------------------------------

void App::storyEnterEvent(int idx) {
    if (idx < 0 || idx >= STORY_EVENT_COUNT) return;
    std::string reason;
    if (!storyEventReady(profile_.story, profile_, idx, eventNow(), &reason)) {
        audio_.play(Sfx::Error, 0.7f);
        setStoryToast(reason.empty() ? tr("Событие недоступно.") : reason, pal::Amber);
        return;
    }
    // Screen-only world expeditions are paid on entry; dive events pay their
    // orbital exit / travel fee on launch from the shuttle screen.
    if (storyDiveEventFor(idx) < 0) {
        const int fee = storyTravelFee(idx);
        if (fee > 0) profile_.bank = std::max(0, profile_.bank - fee);
    }
    storyEvent_ = idx;
    storyStage_ = 2;
    storyRun_ = StoryRuntime{};
    storyRun_.event = idx;
    storyRun_.phase = 0;
    storyRng_ = RNG(nowSeed() ^ (static_cast<uint64_t>(idx + 1) * 0x9e3779b97f4a7c15ULL));
    storyNormalize(profile_.story);

    switch (idx) {
        case 0: {
            // Радар: 7 контактов, среди них 4 настоящих и 3 ложных эха.
            std::vector<int> pool = {0, 1, 2, 3, 4, 4, 4};
            storyRng_.shuffle(pool);
            for (int t : pool) storyRun_.contacts.push_back(StoryContact{t, false});
            storyRun_.probesLeft = 3 + (storyArtifactEquipped(profile_, 7) ? 1 : 0);
            break;
        }
        case 2: {
            storyRun_.guardian = (profile_.story.guardianMask & 1) ? 1 : 0;
            storyRun_.tones.clear();
            const int length = storyRun_.guardian == 0 ? 4 : 6;
            for (int i = 0; i < length; ++i) storyRun_.tones.push_back(storyRng_.range(1, 6));
            break;
        }
        case 6: {
            storyRun_.songLayer = 0;
            storyRun_.songAnswered = -1;
            storyRun_.songEnded = false;
            break;
        }
        case 8: {
            storyBuildCouncilAgenda(profile_.story, profile_, storyRun_.agenda);
            storyRun_.agendaPos = 0;
            break;
        }
        case 9: {
            // Три дуги колец: состав и риск скрыты до пробы.
            storyRun_.arcs.clear();
            for (int i = 0; i < 3; ++i) {
                StoryRingArc a;
                a.tritium = 8 + i * 5 + storyRng_.range(0, 3);
                a.ice = 1 + (i == 2 ? 1 : 0);
                a.risk = 10 + i * 10 + storyRng_.range(0, 1) * 5;
                a.probed = false;
                storyRun_.arcs.push_back(a);
            }
            storyRun_.ringProbes = 2 + (storyArtifactEquipped(profile_, 6) ? 1 : 0);
            break;
        }
        case 10: {
            storyRun_.jumpSupports[0] = 1;
            storyRun_.jumpSupports[1] = 2;
            storyRun_.jumpSupports[2] = 0;
            storyRun_.jumpMethod = 0;
            break;
        }
        case 11: {
            // «Оставить спать» — безопасный выбор по умолчанию; «Разбудить»
            // требует Созвучия 2+ и выбирается осознанно.
            storyRun_.option = 1;
            break;
        }
        case 13: {
            storyRun_.option = 0;
            break;
        }
        case 12: {
            storyRun_.forgeCrafted = 0;
            break;
        }
        case 14: {
            storyRun_.finaleCarrier = -1;
            break;
        }
        default:
            break;
    }
    audio_.play(Sfx::UiClick, 0.6f);
    storyNormalize(profile_.story);
    if (!options_.noSave) saveProfile(profile_, savePath_);
}

void App::storyStartDive(int eventIdx, int option) {
    if (eventIdx == 11 && option == 0 && profile_.story.consonance < 2) {
        audio_.play(Sfx::Error, 0.7f);
        setStoryToast(tr("Чтобы разбудить Сад, нужно Созвучие 2+."), pal::Amber);
        return;
    }
    std::string reason;
    if (!storyEventReady(profile_.story, profile_, eventIdx, eventNow(), &reason)) {
        audio_.play(Sfx::Error, 0.7f);
        setStoryToast(reason.empty() ? tr("Событие недоступно.") : reason, pal::Amber);
        return;
    }
    storyPendingDive_ = eventIdx;
    storyPendingOption_ = option;
    contractIndex_ = -1;
    abyssalPending_ = false;
    shuttleReturn_ = Screen::Story;
    shuttleSelected_ = clampShuttleSelection(profile_, profile_.lastShuttle);
    setScreen(Screen::Shuttle);
    audio_.play(Sfx::UiClick, 0.8f);
}

void App::storyApplyDiveStart() {
    StoryState& s = profile_.story;
    // Next-dive rewards from previous screen events.
    if (storyHas(s, StoryFlag::HorizonNext)) {
        storySet(s, StoryFlag::HorizonNext, false);
        game.player.sonarRadius += 2;
        game.addLog(tr("«Ясный горизонт»: радиус сонара +2 на это погружение."), pal::CyanBright);
    }
    if (storyHas(s, StoryFlag::FalseBeaconNext)) {
        storySet(s, StoryFlag::FalseBeaconNext, false);
        game.storySpawnBeaconMimic();
    }
    bool whisper = storyHas(s, StoryFlag::WhisperNext);
    storySet(s, StoryFlag::WhisperNext, false);
    if (s.consonance >= 4) whisper = true;
    if (whisper) {
        if (s.modules[static_cast<size_t>(StoryModuleId::Dome)] > 0) {
            s.modules[static_cast<size_t>(StoryModuleId::Dome)]--;
            game.addLog(tr("Стеклянный колпак гасит «Шёпот»."), pal::Cyan);
        } else {
            game.player.fear = std::max(game.player.fear, 4);
            game.addLog(tr("Шёпот Хора: страх сжимает виски. Действуйте быстро."), pal::Magenta);
        }
    }
    if (s.consonance >= 5) {
        profile_.stationIntegrity = std::max(0, profile_.stationIntegrity - 2);
        game.addLog(tr("Карантин не снят: станция теряет 2% целостности за каждый спуск."), pal::Red);
    }
    if (game.mode == GameMode::Story) {
        if (s.modules[static_cast<size_t>(StoryModuleId::Plate)] > 0) {
            s.modules[static_cast<size_t>(StoryModuleId::Plate)]--;
            game.player.shield = std::max(game.player.shield, 25);
            game.player.shieldTurns = std::max(game.player.shieldTurns, 999);
            game.addLog(tr("Осколочная плита: щит 25 на экспедицию."), pal::CyanBright);
        }
        if (s.modules[static_cast<size_t>(StoryModuleId::Beacon)] > 0) {
            s.modules[static_cast<size_t>(StoryModuleId::Beacon)]--;
            for (Tile& t : game.level.tiles) {
                if (t.obj == ObjType::AirPocket) t.flags |= static_cast<uint8_t>(TF_KNOWN);
            }
            if (game.level.inside(game.level.exitX, game.level.exitY))
                game.level.at(game.level.exitX, game.level.exitY).flags |= static_cast<uint8_t>(TF_KNOWN);
            game.addLog(tr("Аварийный маяк «Каллисто» подсветил воздушные карманы и выход."), pal::CyanBright);
        }
    }
    storyNormalize(profile_.story);
}

std::string App::storyApplyDiveResult(SummaryKind kind) {
    StoryState& s = profile_.story;
    const int ev = game.storyEvent;
    if (ev < 0 || ev >= STORY_EVENT_COUNT) return {};
    const bool success = kind == SummaryKind::Ascent && game.storyCompleted && !game.storyFailed;
    auto finish = [&](bool complete) {
        if (complete) s.completions[static_cast<size_t>(ev)]++;
        s.lastEnded[static_cast<size_t>(ev)] = static_cast<long long>(eventNow());
    };
    std::string note;
    switch (ev) {
        case 1: {
            if (success) {
                const int got = clampInt(game.storyProgress, 0, 6);
                s.ceramics += got;
                note = fmt("Керамика: +%d (всего %d).", got, s.ceramics);
                if (game.storyOption == 2 && s.signal < 5 && storyRng_.chance(0.6f)) {
                    gainSignal(s, 1);
                    note += tr(" На «Старом шве» найден маяк «Каллисто»: Сигнал +1.");
                }
                storyAddNote(1);
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        case 2: {
            if (success) {
                s.keys = std::min(2, s.keys + 1);
                const int guardian = (s.guardianMask & 1) ? 1 : 0;
                s.guardianMask |= 1 << guardian;
                s.guardianMethod[static_cast<size_t>(guardian)] = 3;
                storySet(s, StoryFlag::GuardianForced);
                storyAddNote(2);
                note = tr("Ключ Стража вырван силой. Трофей и испорченное доверие записаны в журнал.");
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        case 3: {
            if (success) {
                const int flight = clampInt((game.storyOption / 100), 0, 2);
                const int address = clampInt((game.storyOption / 10) % 10, 0, 3);
                s.callistoFlights |= 1 << flight;
                s.journalMask |= 1 << flight;
                storyAddNote(3);
                if (flight == 0) {
                    s.modules[static_cast<size_t>(StoryModuleId::Beacon)] =
                        std::min(3, s.modules[static_cast<size_t>(StoryModuleId::Beacon)] + 1);
                    note = tr("Получена 1-я часть Журнала и модуль «Аварийный маяк «Каллисто»».");
                } else if (flight == 1) {
                    gainConsonance(s, 1);
                    note = tr("Получена 2-я часть Журнала «Каллисто». Созвучие +1.");
                } else {
                    if (address == 0) storySet(s, StoryFlag::JournalStation);
                    else if (address == 1) storySet(s, StoryFlag::JournalCompany);
                    else if (address == 2) storySet(s, StoryFlag::JournalGuardians);
                    else storySet(s, StoryFlag::JournalSelf);
                    note = tr("Получена 3-я часть Журнала «Каллисто». Адресат данных записан.");
                }
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        case 4: {
            if (success) {
                const int add = gainTide(s, 1 + (game.storyProgress >= 3 ? 1 : 0));
                storyAddNote(4);
                note = fmt("Прилив: +%d (всего %d).", add, s.tide);
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        case 5: {
            if (success) {
                storyAddNote(5);
                if (game.storyWhaleKilled) {
                    storySet(s, StoryFlag::WhaleSample);
                    note = tr("Образец Некротического кита доставлен — Совет ждёт.");
                } else {
                    note = tr("Добыча вынесена до возврата прилива.");
                }
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        case 7: {
            if (success) {
                gainConsonance(s, -3);
                storyAddNote(7);
                note = tr("Поющие узлы погашены: Созвучие −3. Очаг очищен.");
                if (!s.relics[static_cast<size_t>(StoryRelicId::SingingCrystal)] && storyRng_.chance(0.25f)) {
                    s.relics[static_cast<size_t>(StoryRelicId::SingingCrystal)] = 1;
                    note += tr(" Найдена реликвия «Поющий кристалл».");
                }
                finish(true);
            } else {
                gainConsonance(s, 1);
                profile_.stationIntegrity = std::max(1, profile_.stationIntegrity - 6);
                note = tr("Спуск в очаг провален: Созвучие +1, станция повреждена.");
                finish(false);
            }
            break;
        }
        case 11: {
            if (success) {
                const int choice = game.storyOption;
                storyAddNote(11);
                if (choice == 0) {
                    s.gardenChoice = 1;
                    storySet(s, StoryFlag::GardenWoken);
                    gainConsonance(s, 2);
                    storySet(s, StoryFlag::WhisperNext);
                    note = tr("Сад разбужен: Созвучие +2, «Шёпот» на следующее погружение.");
                } else {
                    s.gardenChoice = 2;
                    s.modules[static_cast<size_t>(StoryModuleId::Dome)] =
                        std::min(3, s.modules[static_cast<size_t>(StoryModuleId::Dome)] + 1);
                    note = tr("Голоса оставлены спать: получен модуль «Стеклянный колпак».");
                }
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        case 13: {
            if (success) {
                const int choice = game.storyOption;
                s.colonyChoice = choice + 1;
                storyAddNote(13);
                if (choice == 0) {
                    storySet(s, StoryFlag::ColonyWoken);
                    if (s.consonance >= 4 || storyRng_.chance(0.3f)) {
                        storySet(s, StoryFlag::ColonyInfected);
                        note = tr("Колония разбужена, но часть колонистов заражена Хором.");
                    } else {
                        note = tr("Колония разбужена. Маяк снова светит над куполами.");
                    }
                    gainSignal(s, 1);
                } else if (choice == 1) {
                    storySet(s, StoryFlag::ColonyReactor);
                    profile_.bank += 25;
                    profile_.stationIntegrity = std::min(STATION_MAX_INTEGRITY, profile_.stationIntegrity + 6);
                    note = tr("Реактор колонии доставлен: +25 трития и +6% целостности станции.");
                } else {
                    storySet(s, StoryFlag::ColonySilence);
                    note = tr("Колония оставлена спать. Тихие записи — в журнале «Экспедиции».");
                }
                finish(true);
            } else {
                finish(false);
            }
            break;
        }
        default:
            finish(success);
            break;
    }
    storyNormalize(s);
    if (!options_.noSave) saveProfile(profile_, savePath_);
    return note;
}

// ---------------------------------------------------------------------------
// Action dispatch
// ---------------------------------------------------------------------------

bool App::storyDispatch(int action) {
    if (action == ACT_STORY_OPEN) {
        if (screen_ == Screen::Menu) {
            langMenuOpen_ = false;
            openStory();
            return true;
        }
        return false;
    }
    if (screen_ != Screen::Story) return false;
    if (action == ACT_STORY_JOURNAL) {
        if (storyStage_ == 0 || storyStage_ == 1) {
            storyStage_ = 3;
            storyJournalTab_ = 0;
            audio_.play(Sfx::UiClick, 0.7f);
        }
        return true;
    }
    if (storyStage_ == 3) {
        if (action == ACT_STORY_BACK) {
            storyStage_ = 0;
            audio_.play(Sfx::UiClick);
        } else if (action >= ACT_STORY_JOURNAL_TAB && action < ACT_STORY_JOURNAL_TAB + 5) {
            storyJournalTab_ = clampInt(action - ACT_STORY_JOURNAL_TAB, 0, 4);
            audio_.play(Sfx::UiClick, 0.7f);
        } else if (storyJournalTab_ == 4 && action >= ACT_STORY_NOTE &&
                   action < ACT_STORY_NOTE + STORY_NOTE_COUNT) {
            const int idx = action - ACT_STORY_NOTE;
            if (idx >= 0 && idx < STORY_NOTE_COUNT && (profile_.story.notesMask & (1u << idx))) {
                storyNoteSel_ = idx;
                audio_.play(Sfx::UiClick, 0.6f);
            }
        }
        return true;
    }
    StoryState& s = profile_.story;
    auto persist = [&]() {
        storyNormalize(s);
        if (!options_.noSave) saveProfile(profile_, savePath_);
    };
    auto finishEvent = [&](int ev) {
        s.completions[static_cast<size_t>(ev)]++;
        s.lastEnded[static_cast<size_t>(ev)] = static_cast<long long>(eventNow());
    };
    auto say = [&](const std::string& text, Color color = pal::CyanBright) { setStoryToast(text, color); };

    // Board selection / navigation.
    if (action >= ACT_STORY_SELECT && action < ACT_STORY_SELECT + STORY_EVENT_COUNT) {
        if (storyStage_ == 0) {
            storySel_ = action - ACT_STORY_SELECT;
            audio_.play(Sfx::UiMove);
        }
        return true;
    }
    if (action == ACT_STORY_ENTER) {
        if (storyStage_ == 0) storyEnterEvent(storySel_);
        return true;
    }
    if (action == ACT_STORY_CARRIER) {
        storyOpenCarrier();
        return true;
    }
    if (action == ACT_STORY_BACK) {
        if (storyStage_ == 0) {
            audio_.play(Sfx::UiClick);
            setScreen(Screen::Menu);
            return true;
        }
        if (storyStage_ == 1) {
            storyStage_ = 0;
            audio_.play(Sfx::UiClick);
            return true;
        }
        // Leaving an open event screen cancels the briefing; a forge visit with
        // crafted items still counts as a completed visit.
        if (storyEvent_ == 12 && storyRun_.phase == 0 && storyRun_.forgeCrafted == 0) {
            profile_.bank += storyTravelFee(12);  // no work done — refund the shuttle
            persist();
        }
        if (storyEvent_ == 14 && storyRun_.phase == 0 && storyRun_.finaleCarrier < 0) {
            profile_.bank += storyTravelFee(14);
            persist();
        }
        if (storyEvent_ == 12 && storyRun_.phase == 0 && storyRun_.forgeCrafted > 0) {
            finishEvent(12);
            persist();
        }
        storyStage_ = 0;
        storyEvent_ = -1;
        storyRun_ = StoryRuntime{};
        audio_.play(Sfx::UiClick);
        return true;
    }

    // --- Carrier / «И'Харан» workshop screen ------------------------------
    if (action >= ACT_STORY_CARRIER_ACTION && action < ACT_STORY_CARRIER_ACTION + 5) {
        if (storyStage_ != 1) return true;
        const int step = action - ACT_STORY_CARRIER_ACTION;
        const int endings = endingsUnlockedCount(profile_);
        if (step == 0) {
            if (storyHas(s, StoryFlag::CarrierFound)) {
                say(tr("Сердце ковчега уже поднято из гнезда."), pal::TextDim);
            } else if (endings < 1 || s.signal < 2) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Гнездо носителя откроется после первой концовки и Сигнала 2."), pal::Amber);
            } else {
                storySet(s, StoryFlag::CarrierFound);
                s.hearts += 1;
                say(tr("«Гнездо носителя» вскрыто: Сердце ковчега добыто."), pal::Green);
                audio_.play(Sfx::Confirm, 0.9f);
                persist();
            }
            return true;
        }
        if (step == 1) {
            if (!storyHas(s, StoryFlag::CarrierFound)) {
                say(tr("Сначала найдите «Гнездо носителя» в Абиссали."), pal::Amber);
            } else if (storyHas(s, StoryFlag::CarrierRaised)) {
                say(tr("Корпус «И'Харана» уже поднят."), pal::TextDim);
            } else {
                const std::time_t now = eventNow();
                const long long last = s.carrierRaisedAt;
                if (last > 0 && static_cast<long long>(now) - last < 24 * 3600) {
                    say(tr("Лебёдка ещё перезаряжается."), pal::Amber);
                } else {
                    storySet(s, StoryFlag::CarrierRaised);
                    s.carrierRaisedAt = static_cast<int>(now);
                    say(tr("Лебёдка подняла корпус «И'Харана» на поверхность."), pal::Green);
                    audio_.play(Sfx::Confirm, 0.9f);
                    persist();
                }
            }
            return true;
        }
        if (step == 2) {
            if (!storyHas(s, StoryFlag::CarrierRaised)) say(tr("Сначала поднимите корпус."), pal::Amber);
            else if (storyHas(s, StoryFlag::CarrierHull)) say(tr("Обшивка уже готова."), pal::TextDim);
            else if (s.ceramics < STORY_CARRIER_COST_HULL) say(tr("Нужно 4 Керамики для обшивки."), pal::Amber);
            else {
                s.ceramics -= STORY_CARRIER_COST_HULL;
                storySet(s, StoryFlag::CarrierHull);
                say(tr("Обшивка «И'Харана» восстановлена."), pal::Green);
                audio_.play(Sfx::Confirm, 0.9f);
                persist();
            }
            return true;
        }
        if (step == 3) {
            if (!storyHas(s, StoryFlag::CarrierHull)) say(tr("Сначала восстановите обшивку."), pal::Amber);
            else if (storyHas(s, StoryFlag::CarrierScreens)) say(tr("Тепловые экраны уже установлены."), pal::TextDim);
            else if (s.ice < STORY_CARRIER_COST_SCREENS) say(tr("Нужно 2 Льда Нерея для экранов."), pal::Amber);
            else {
                s.ice -= STORY_CARRIER_COST_SCREENS;
                storySet(s, StoryFlag::CarrierScreens);
                say(tr("Тепловые экраны установлены."), pal::Green);
                audio_.play(Sfx::Confirm, 0.9f);
                persist();
            }
            return true;
        }
        if (step == 4) {
            if (!storyHas(s, StoryFlag::CarrierScreens)) say(tr("Сначала установите тепловые экраны."), pal::Amber);
            else if (storyHas(s, StoryFlag::CarrierReady)) say(tr("«И'Харан» уже готов к прыжку."), pal::TextDim);
            else if (s.hearts < 1) say(tr("Нужно Сердце ковчега."), pal::Amber);
            else if (profile_.bank < STORY_CARRIER_COST_TRITIUM)
                say(fmt("Нужно %d трития для реактора.", STORY_CARRIER_COST_TRITIUM), pal::Amber);
            else {
                s.hearts -= 1;
                profile_.bank -= STORY_CARRIER_COST_TRITIUM;
                storySet(s, StoryFlag::CarrierReactor);
                storySet(s, StoryFlag::CarrierReady);
                say(tr("Реактор запущен. «И'Харан» готов к прыжку!"), pal::Green);
                audio_.play(Sfx::Confirm, 1.0f);
                persist();
            }
            return true;
        }
        return true;
    }

    if (storyStage_ != 2) return true;
    const int ev = storyEvent_;

    // --- 0. БЕЛЫЙ ШУМ ------------------------------------------------------
    if (ev == 0) {
        if (action >= ACT_STORY_CONTACT && action < ACT_STORY_CONTACT + 7) {
            const int i = action - ACT_STORY_CONTACT;
            if (i >= static_cast<int>(storyRun_.contacts.size())) return true;
            StoryContact& c = storyRun_.contacts[static_cast<size_t>(i)];
            if (c.probed) {
                say(tr("Контакт уже вскрыт."), pal::TextDim);
            } else if (storyRun_.probesLeft <= 0) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Пробы закончились. Можно слушать шум или закончить сеанс."), pal::Amber);
            } else {
                c.probed = true;
                storyRun_.probesLeft--;
                audio_.play(Sfx::Confirm, 0.8f);
                if (c.type == 4) {
                    storyRun_.falseFound++;
                    storySet(s, StoryFlag::FalseBeaconNext);
                    say(tr("Ложное эхо: на следующее погружение — «Ложный маяк»."), pal::Amber);
                } else {
                    storyRun_.trueFound++;
                    gainSignal(s, 1);
                    if (c.type == 3) s.ice += 1;
                    if (!storyHas(s, StoryFlag::HorizonNext)) storySet(s, StoryFlag::HorizonNext);
                    if (storyRun_.trueFound == 1) storyAddNote(0);
                    if (c.type == 0) say(tr("Частота Стражей: Сигнал +1, «Ясный горизонт» на следующее погружение."));
                    else if (c.type == 1) say(tr("Маяк «Каллисто»: Сигнал +1, зацепка для журнала экспедиции."));
                    else if (c.type == 2) say(tr("Обломок ковчега: Сигнал +1, зацепка для Пояса и Стражей."));
                    else say(tr("Ледяная глыба: Сигнал +1 и +1 Лёд Нерея."));
                }
                persist();
            }
            return true;
        }
        if (action == ACT_STORY_ACTION + 0) {
            if (storyRun_.noiseHeard) {
                say(tr("Шум уже прослушан в этом сеансе."), pal::TextDim);
            } else {
                storyRun_.noiseHeard = true;
                gainConsonance(s, 1);
                say(tr("«Слушать шум»: Созвучие +1. В помехах слышен обрывок Хора."), pal::Magenta);
                audio_.play(Sfx::Lore, 0.8f);
                persist();
            }
            return true;
        }
        if (action == ACT_STORY_ACTION + 1) {
            finishEvent(0);
            persist();
            storyStage_ = 0;
            storyEvent_ = -1;
            storyRun_ = StoryRuntime{};
            setStoryToast(tr("Сеанс сканера завершён."), pal::CyanBright);
            audio_.play(Sfx::UiClick);
            return true;
        }
        return true;
    }

    // --- 1. ПОЯС ОСКОЛКОВ --------------------------------------------------
    if (ev == 1) {
        if (action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            storyRun_.option = action - ACT_STORY_OPTION;
            audio_.play(Sfx::UiMove);
            return true;
        }
        if (action == ACT_STORY_START_DIVE) {
            storyStartDive(1, storyRun_.option);
            return true;
        }
        return true;
    }

    // --- 2. СТРАЖИ ---------------------------------------------------------
    if (ev == 2) {
        if (action >= ACT_STORY_TONE && action < ACT_STORY_TONE + 6 && storyRun_.phase == 0) {
            const int tone = action - ACT_STORY_TONE + 1;
            storyRun_.input.push_back(tone);
            const size_t at = storyRun_.input.size() - 1;
            if (at >= storyRun_.tones.size() || storyRun_.input[at] != storyRun_.tones[at]) {
                storyRun_.toneErrors++;
                storyRun_.input.clear();
                audio_.play(Sfx::Error, 0.8f);
                say(tr("Неверный тон. Ошибка сбрасывает последовательность — начните сначала."), pal::Red);
            } else if (storyRun_.input.size() == storyRun_.tones.size()) {
                storyRun_.phase = 1;
                storyRun_.guardianSolved = true;
                audio_.play(Sfx::Confirm, 0.9f);
                say(tr("Мелодия повторена. Стражи ждут ответа."), pal::Green);
            } else {
                audio_.play(Sfx::UiClick, 0.5f);
            }
            return true;
        }
        if (action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 4 && storyRun_.phase == 1) {
            const int opt = action - ACT_STORY_OPTION;
            const int g = clampInt(storyRun_.guardian, 0, 1);
            if (opt == 0) {
                s.keys = std::min(2, s.keys + 1);
                gainSignal(s, 1);
                s.guardianMask |= 1 << g;
                s.guardianMethod[static_cast<size_t>(g)] = 1;
                storyAddNote(2);
                finishEvent(2);
                storyRun_.phase = 2;
                say(tr("Стражи отвечают: Сигнал +1, Ключ Стража получен."), pal::Green);
                audio_.play(Sfx::Confirm, 0.9f);
                persist();
            } else if (opt == 1) {
                if (s.consonance < 2) {
                    audio_.play(Sfx::Error, 0.7f);
                    say(tr("Для «Спеть» нужно Созвучие 2+."), pal::Amber);
                } else {
                    s.keys = std::min(2, s.keys + 1);
                    gainConsonance(s, 1);
                    s.guardianMask |= 1 << g;
                    s.guardianMethod[static_cast<size_t>(g)] = 2;
                    storySet(s, StoryFlag::GuardianSang);
                    storyAddNote(2);
                    finishEvent(2);
                    storyRun_.phase = 2;
                    say(tr("Вы поёте Стражам: Ключ Стража, Созвучие +1 и скрытая запись."), pal::Violet);
                    audio_.play(Sfx::Confirm, 0.9f);
                    persist();
                }
            } else if (opt == 2) {
                storyStartDive(2, 3);
            } else {
                s.lastEnded[2] = static_cast<long long>(eventNow());
                persist();
                storyStage_ = 0;
                storyEvent_ = -1;
                storyRun_ = StoryRuntime{};
                setStoryToast(tr("Вы уходите от Стражей без награды."), pal::TextDim);
            }
            return true;
        }
        return true;
    }

    // --- 3. «КАЛЛИСТО» -----------------------------------------------------
    if (ev == 3) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            const int f = action - ACT_STORY_OPTION;
            if (s.callistoFlights & (1 << f)) {
                say(tr("Этот вылет уже завершён."), pal::TextDim);
            } else {
                storyRun_.flight = f;
                storyRun_.approach = 0;
                storyRun_.address = -1;
                storyRun_.phase = 1;
                audio_.play(Sfx::UiClick);
            }
            return true;
        }
        if (storyRun_.phase == 1 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 2) {
            storyRun_.approach = action - ACT_STORY_OPTION;
            storyRun_.phase = storyRun_.flight == 2 ? 2 : 3;
            audio_.play(Sfx::UiClick);
            return true;
        }
        if (storyRun_.phase == 2 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 4) {
            storyRun_.address = action - ACT_STORY_OPTION;
            storyRun_.phase = 3;
            audio_.play(Sfx::UiClick);
            return true;
        }
        if (storyRun_.phase == 3 && action == ACT_STORY_ACTION + 0) {
            storyRun_.phase = 0;
            audio_.play(Sfx::UiClick);
            return true;
        }
        if (storyRun_.phase == 3 && action == ACT_STORY_START_DIVE) {
            const int f = clampInt(storyRun_.flight, 0, 2);
            const int a = clampInt(storyRun_.approach, 0, 1);
            const int addr = clampInt(std::max(0, storyRun_.address), 0, 3);
            storyStartDive(3, f * 100 + a * 10 + addr);
            return true;
        }
        return true;
    }

    // --- 4. ТАНЦУЮЩИЕ ЛУНЫ -------------------------------------------------
    if (ev == 4) {
        if (action == ACT_STORY_START_DIVE) storyStartDive(4, 0);
        return true;
    }

    // --- 5. ВЕЛИКИЙ ОТЛИВ --------------------------------------------------
    if (ev == 5) {
        if (action == ACT_STORY_OPTION + 0) {
            if (storyRun_.optionA) {
                storyRun_.optionA = 0;
            } else if (s.tide < 1) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Нет заряда Прилива."), pal::Amber);
            } else {
                storyRun_.optionA = 1;
                storyRun_.optionB = 0;
            }
            audio_.play(Sfx::UiClick, 0.6f);
            return true;
        }
        if (action == ACT_STORY_OPTION + 1) {
            if (storyRun_.optionB) {
                storyRun_.optionB = 0;
            } else if (storyModuleCount(s, static_cast<int>(StoryModuleId::Cutter)) < 1) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Нет «Лунного резца». Его куют в Пепельной кузне."), pal::Amber);
            } else {
                storyRun_.optionB = 1;
                storyRun_.optionA = 0;
            }
            audio_.play(Sfx::UiClick, 0.6f);
            return true;
        }
        if (action == ACT_STORY_START_DIVE) {
            const int option = (storyRun_.optionA ? 1 : 0) | (storyRun_.optionB ? 2 : 0);
            storyStartDive(5, option);
            return true;
        }
        return true;
    }

    // --- 6. ПЕСНЯ В ГЛУБИНАХ -----------------------------------------------
    if (ev == 6) {
        if (storyRun_.phase == 0 && action == ACT_STORY_ACTION + 0) {
            if (storyRun_.songLayer >= 4) {
                say(tr("Сигнал уже прослушан до слоя «Зов»."), pal::TextDim);
            } else {
                storyRun_.songLayer++;
                storyAddNote(6);
                const int layer = storyRun_.songLayer;
                if (layer == 1) {
                    say(tr("Слой «Шум»: подсказка и краткая запись. Созвучие не растёт."), pal::Cyan);
                } else if (layer == 2) {
                    gainConsonance(s, 1);
                    say(tr("Слой «Голоса»: обрывок записи первой экспедиции, Созвучие +1."), pal::Violet);
                } else if (layer == 3) {
                    gainSignal(s, 1);
                    gainConsonance(s, 1);
                    say(tr("Слой «Имена»: координаты видов, Сигнал +1, Созвучие +1."), pal::CyanBright);
                } else {
                    gainConsonance(s, 2);
                    s.relics[static_cast<size_t>(StoryRelicId::SingingCrystal)] = 1;
                    storySet(s, StoryFlag::WhisperNext);
                    say(tr("Слой «Зов»: Созвучие +2, реликвия «Поющий кристалл», «Шёпот» на следующее погружение."),
                        pal::Magenta);
                }
                audio_.play(Sfx::Lore, 0.8f);
                persist();
            }
            return true;
        }
        if (storyRun_.phase == 0 && action == ACT_STORY_ACTION + 1) {
            if (storyRun_.songLayer <= 0) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Сначала углубитесь в сигнал."), pal::Amber);
            } else {
                finishEvent(6);
                persist();
                storyRun_.phase = 1;
                storyRun_.songEnded = true;
                say(tr("Сигнал заглушён. Сеанс записан в журнал."), pal::Green);
                audio_.play(Sfx::UiClick);
            }
            return true;
        }
        if (storyRun_.phase == 0 && storyRun_.songLayer >= 2 && s.journalMask != 0 && storyRun_.songAnswered < 0 &&
            action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            const int opt = action - ACT_STORY_OPTION;
            storyRun_.songAnswered = opt;
            if (opt == 0) {
                gainConsonance(s, 1);
                say(tr("«Ответить» страхом: Хор слышит ваш страх. Созвучие +1."), pal::Red);
            } else if (opt == 1) {
                gainConsonance(s, 1);
                say(tr("«Ответить» гневом: Хор слышит ваш гнев. Созвучие +1."), pal::Orange);
            } else {
                gainConsonance(s, -1);
                say(tr("«Ответить» покоем: Хор слышит тишину. Созвучие −1."), pal::Cyan);
            }
            audio_.play(Sfx::Lore, 0.8f);
            persist();
            return true;
        }
        return true;
    }

    // --- 7. КАРАНТИННЫЙ ПРОТОКОЛ ------------------------------------------
    if (ev == 7) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            const int opt = action - ACT_STORY_OPTION;
            if (opt == 0) {
                if (s.antidotes < 2 || s.ice < 1) {
                    audio_.play(Sfx::Error, 0.7f);
                    say(tr("Нужно 2 антидота и 1 Лёд Нерея."), pal::Amber);
                } else {
                    s.antidotes -= 2;
                    s.ice -= 1;
                    gainConsonance(s, -2);
                    finishEvent(7);
                    storyRun_.phase = 1;
                    say(tr("Карантин заглушён: Созвучие −2."), pal::Green);
                    audio_.play(Sfx::Confirm, 0.9f);
                    persist();
                }
            } else if (opt == 1) {
                profile_.stationIntegrity = std::max(1, profile_.stationIntegrity - 12);
                gainConsonance(s, -3);
                storySet(s, StoryFlag::QuarantineBurned);
                finishEvent(7);
                storyRun_.phase = 1;
                say(fmt("Очаги выжжены: Созвучие −3, целостность станции %d%%.", profile_.stationIntegrity),
                    pal::Amber);
                audio_.play(Sfx::Confirm, 0.9f);
                persist();
            } else {
                storyStartDive(7, 0);
            }
            return true;
        }
        return true;
    }

    // --- 8. СОВЕТ ----------------------------------------------------------
    if (ev == 8) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 4) {
            const int opt = action - ACT_STORY_OPTION;
            if (storyRun_.agendaPos >= static_cast<int>(storyRun_.agenda.size())) return true;
            const int item = storyRun_.agenda[static_cast<size_t>(storyRun_.agendaPos)];
            if (opt >= storyCouncilOptionCount(item)) return true;
            std::string why;
            if (!councilCanAfford(profile_, item, opt, &why)) {
                audio_.play(Sfx::Error, 0.7f);
                say(why, pal::Amber);
                return true;
            }
            const std::string msg = councilApply(profile_, item, opt);
            setStoryToast(msg, pal::CyanBright);
            audio_.play(Sfx::Confirm, 0.85f);
            storyRun_.agendaPos++;
            if (storyRun_.agendaPos >= static_cast<int>(storyRun_.agenda.size())) {
                finishEvent(8);
                s.councilRuns++;
                storyRun_.phase = 1;
                audio_.play(Sfx::Confirm, 1.0f);
            }
            persist();
            return true;
        }
        return true;
    }

    // --- 9. КОЛЬЦА НЕРЕЯ ---------------------------------------------------
    if (ev == 9) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_ARC && action < ACT_STORY_ARC + 3) {
            storyRun_.ringArc = action - ACT_STORY_ARC;
            audio_.play(Sfx::UiMove);
            return true;
        }
        if (storyRun_.phase == 0 && action == ACT_STORY_ACTION + 0) {
            if (storyRun_.ringArc < 0) {
                say(tr("Сначала выберите дугу колец."), pal::Amber);
            } else {
                StoryRingArc& arc = storyRun_.arcs[static_cast<size_t>(storyRun_.ringArc)];
                if (arc.probed) say(tr("Эта дуга уже просканирована."), pal::TextDim);
                else if (storyRun_.ringProbes <= 0) say(tr("Пробы закончились."), pal::Amber);
                else {
                    arc.probed = true;
                    storyRun_.ringProbes--;
                    audio_.play(Sfx::Confirm, 0.7f);
                    say(fmt("Проба дуги: тритий +%d, лёд +%d, риск шторма %d%%.", arc.tritium, arc.ice, arc.risk),
                        pal::CyanBright);
                }
            }
            return true;
        }
        if (storyRun_.phase == 0 && action == ACT_STORY_ACTION + 1) {
            if (storyRun_.ringArc < 0) {
                say(tr("Сначала выберите дугу колец."), pal::Amber);
            } else {
                storyRun_.phase = 1;
                storyRun_.ringCycles = 0;
                storyRun_.ringRisk = 10;
                storyRun_.ringHaul = 0;
                storyRun_.ringIce = 0;
                storyRun_.ringStorm = false;
                storyRun_.ringOver = false;
                audio_.play(Sfx::Confirm, 0.8f);
                say(tr("Промысел начат. Первый цикл даёт тритий; риск шторма растёт."), pal::Cyan);
            }
            return true;
        }
        if (storyRun_.phase == 1 && action == ACT_STORY_ACTION + 2) {
            const int risk = clampInt(storyRun_.ringRisk, 1, 95);
            if (storyRng_.chance(static_cast<float>(risk) / 100.0f)) {
                storyRun_.ringStorm = true;
                storyRun_.ringOver = true;
                storyRun_.phase = 2;
                profile_.stationIntegrity = std::max(1, profile_.stationIntegrity - 8);
                s.lastEnded[9] = static_cast<long long>(eventNow());
                say(fmt("ШТОРМ! Жатка потеряна, добыча сгорела. Станция −8%% (%d%%).", profile_.stationIntegrity),
                    pal::Red);
                audio_.play(Sfx::Alert, 0.9f);
                persist();
            } else {
                storyRun_.ringCycles++;
                const int gain = 4 + storyRun_.ringArc * 3 + storyRun_.ringCycles;
                storyRun_.ringHaul += gain;
                storyRun_.ringRisk += 10;
                audio_.play(Sfx::Pickup, 0.7f);
                say(fmt("Цикл %d: +%d трития в жатку. Риск следующего шторма %d%%.", storyRun_.ringCycles, gain,
                        storyRun_.ringRisk),
                    pal::CyanBright);
            }
            return true;
        }
        if (storyRun_.phase == 1 && action == ACT_STORY_ACTION + 3) {
            storyRun_.phase = 2;
            storyRun_.ringOver = true;
            profile_.bank += storyRun_.ringHaul;
            const int gotIce = 1 + (storyRun_.ringArc == 2 ? 1 : 0);
            s.ice += gotIce;
            storyRun_.ringIce = gotIce;
            storyAddNote(9);
            bool clue = false;
            for (const StoryRingArc& arc : storyRun_.arcs) clue = clue || arc.probed;
            if (clue && s.signal < 5 && storyRng_.chance(0.5f)) {
                gainSignal(s, 1);
                say(fmt("Жатка поднята: +%d трития, +%d Льда Нерея. Удачное сканирование: Сигнал +1.", storyRun_.ringHaul,
                        gotIce),
                    pal::Green);
            } else {
                say(fmt("Жатка поднята: +%d трития, +%d Льда Нерея.", storyRun_.ringHaul, gotIce), pal::Green);
            }
            finishEvent(9);
            audio_.play(Sfx::Confirm, 0.9f);
            persist();
            return true;
        }
        return true;
    }

    // --- 10. СЛЕПОЙ ПРЫЖОК -------------------------------------------------
    if (ev == 10) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            const int slot = action - ACT_STORY_OPTION;
            storyRun_.jumpSupports[slot] = (storyRun_.jumpSupports[slot] + 1) % 3;
            audio_.play(Sfx::UiClick, 0.5f);
            return true;
        }
        if (storyRun_.phase == 0 && action >= ACT_STORY_ACTION && action < ACT_STORY_ACTION + 3) {
            storyRun_.jumpMethod = action - ACT_STORY_ACTION;
            audio_.play(Sfx::UiClick, 0.5f);
            return true;
        }
        if (storyRun_.phase == 0 && action == ACT_STORY_ACTION + 3) {
            const bool tuned = storyRun_.jumpSupports[0] == 0 && storyRun_.jumpSupports[1] == 1 &&
                               storyRun_.jumpSupports[2] == 2;
            const int method = storyRun_.jumpMethod;
            if (method != 2 && !tuned) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Опоры настроены неверно. Подсказки — в журнале и у Стражей."), pal::Amber);
                return true;
            }
            if (method == 0) {
                if (s.keys < 1) {
                    say(tr("Для прыжка по карте нужен Ключ Стража."), pal::Amber);
                    return true;
                }
                if (profile_.bank < 20) {
                    say(tr("Нужно 20 трития на прыжок по карте."), pal::Amber);
                    return true;
                }
                profile_.bank -= 20;
            } else if (method == 1) {
                if (s.consonance < 3) {
                    say(tr("Для прыжка по слуху нужно Созвучие 3+."), pal::Amber);
                    return true;
                }
                gainConsonance(s, 1);
            } else {
                storySet(s, StoryFlag::WhisperNext);
            }
            const bool first = !storyHas(s, StoryFlag::MapKnown);
            storySet(s, StoryFlag::MapKnown);
            storyAddNote(10);
            finishEvent(10);
            storyRun_.phase = 1;
            if (method == 2) storySet(s, StoryFlag::WhisperNext);
            persist();
            if (first) {
                say(tr("Прыжок удался! Карта Рукава открыта: Иней, Вулканар, Молчание."), pal::Green);
            } else {
                say(tr("Звёздная привязка обновлена: три направления ждут на доске."), pal::Green);
            }
            audio_.play(Sfx::Confirm, 1.0f);
            return true;
        }
        return true;
    }

    // --- 11. СТЕКЛЯННЫЙ САД ------------------------------------------------
    if (ev == 11) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 2) {
            const int opt = action - ACT_STORY_OPTION;
            if (opt == 0 && s.consonance < 2) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Чтобы разбудить Сад, нужно Созвучие 2+."), pal::Amber);
            } else {
                storyRun_.option = opt;
                audio_.play(Sfx::UiClick);
            }
            return true;
        }
        if (action == ACT_STORY_START_DIVE) {
            storyStartDive(11, storyRun_.option);
            return true;
        }
        return true;
    }

    // --- 12. ПЕПЕЛЬНАЯ КУЗНЯ ------------------------------------------------
    if (ev == 12) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 5) {
            const int recipe = action - ACT_STORY_OPTION;
            auto fail = [&](const std::string& text) {
                audio_.play(Sfx::Error, 0.7f);
                say(text, pal::Amber);
            };
            if (recipe == 0 || recipe == 1) {
                const int module = recipe == 0 ? static_cast<int>(StoryModuleId::Drill)
                                               : static_cast<int>(StoryModuleId::Cutter);
                if (s.modules[static_cast<size_t>(module)] >= 3) { fail(tr("Склад модулей заполнен (3).")); return true; }
                if (s.ceramics < 2 || s.ice < 1) { fail(tr("Нужно 2 Керамики и 1 Лёд Нерея.")); return true; }
                s.ceramics -= 2;
                s.ice -= 1;
                s.modules[static_cast<size_t>(module)]++;
                say(fmt("Выковано: %s.", storyModuleName(module)), pal::Green);
            } else if (recipe == 2) {
                if (s.modules[static_cast<size_t>(StoryModuleId::Plate)] >= 3) { fail(tr("Склад модулей заполнен (3).")); return true; }
                if (s.ceramics < 3) { fail(tr("Нужно 3 Керамики.")); return true; }
                s.ceramics -= 3;
                s.modules[static_cast<size_t>(StoryModuleId::Plate)]++;
                say(fmt("Выковано: %s.", storyModuleName(static_cast<int>(StoryModuleId::Plate))), pal::Green);
            } else if (recipe == 3) {
                if (s.ceramics < 2 || profile_.bank < 5) { fail(tr("Нужно 2 Керамики и 5 трития.")); return true; }
                s.ceramics -= 2;
                profile_.bank -= 5;
                profile_.stationIntegrity = std::min(STATION_MAX_INTEGRITY, profile_.stationIntegrity + 6);
                say(fmt("Пепельная заплата: целостность станции +6%% (%d%%).", profile_.stationIntegrity), pal::Green);
            } else {
                if (s.consonance < 3) { fail(tr("Запретный рецепт слышен только при Созвучии 3+.")); return true; }
                if (storyHas(s, StoryFlag::ForgeForbidden)) { fail(tr("Запретный рецепт уже освоен.")); return true; }
                storySet(s, StoryFlag::ForgeForbidden);
                s.relics[static_cast<size_t>(StoryRelicId::AshCrest)] = 1;
                gainConsonance(s, 1);
                storySet(s, StoryFlag::ForgeGuardians);
                say(tr("Запретный рецепт: реликвия «Пепельный гребень», Созвучие +1. Стражи пробудились!"),
                    pal::Magenta);
                audio_.play(Sfx::Alert, 0.8f);
            }
            storyRun_.forgeCrafted++;
            s.forgeCrafted++;
            storyAddNote(12);
            if (storyRun_.forgeCrafted >= 3 && !(storyRun_.optionA & 1)) {
                storyRun_.optionA = 1;
                storySet(s, StoryFlag::ForgeGuardians);
                profile_.stationIntegrity = std::max(1, profile_.stationIntegrity - 8);
                say(tr("Третья партия разбудила кузнечных стражей: станция −8% целостности."), pal::Red);
                audio_.play(Sfx::Alert, 0.9f);
            }
            persist();
            return true;
        }
        return true;
    }

    // --- 13. ТИХАЯ КОЛОНИЯ -------------------------------------------------
    if (ev == 13) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            storyRun_.option = action - ACT_STORY_OPTION;
            audio_.play(Sfx::UiClick);
            return true;
        }
        if (action == ACT_STORY_START_DIVE) {
            storyStartDive(13, storyRun_.option);
            return true;
        }
        return true;
    }

    // --- 14. ПРОБУЖДЕНИЕ СВЕТА ---------------------------------------------
    if (ev == 14) {
        if (storyRun_.phase == 0 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            storyRun_.finaleCarrier = action - ACT_STORY_OPTION;
            storyRun_.finaleTones.clear();
            storyRun_.finaleInput.clear();
            for (int i = 0; i < 6; ++i) storyRun_.finaleTones.push_back(storyRng_.range(1, 6));
            storyRun_.finaleTuned = false;
            storyRun_.phase = 1;
            audio_.play(Sfx::UiClick);
            say(tr("Несущая выбрана. Повторите мелодию Стражей и звёздную привязку."), pal::Cyan);
            return true;
        }
        if (storyRun_.phase == 1 && action >= ACT_STORY_TONE && action < ACT_STORY_TONE + 6) {
            const int tone = action - ACT_STORY_TONE + 1;
            storyRun_.finaleInput.push_back(tone);
            const size_t at = storyRun_.finaleInput.size() - 1;
            if (at >= storyRun_.finaleTones.size() || storyRun_.finaleInput[at] != storyRun_.finaleTones[at]) {
                storyRun_.finaleInput.clear();
                if (s.tide > 0) {
                    s.tide--;
                    audio_.play(Sfx::Confirm, 0.7f);
                    say(tr("Прилив отменил ошибку настройки. Попробуйте снова."), pal::CyanBright);
                } else {
                    gainConsonance(s, 1);
                    profile_.stationIntegrity = std::max(1, profile_.stationIntegrity - 4);
                    s.lastEnded[14] = static_cast<long long>(eventNow());
                    storyRun_.phase = 3;
                    say(tr("Настройка сорвана: Созвучие +1, станция −4%, перезарядка 24 часа."), pal::Red);
                    audio_.play(Sfx::Error, 0.9f);
                    persist();
                }
            } else if (storyRun_.finaleInput.size() == storyRun_.finaleTones.size()) {
                storyRun_.finaleTuned = true;
                storyRun_.phase = 2;
                audio_.play(Sfx::Confirm, 0.9f);
                say(tr("Ретранслятор настроен. Выберите, что сказать Хору."), pal::Green);
            } else {
                audio_.play(Sfx::UiClick, 0.45f);
            }
            return true;
        }
        if (storyRun_.phase == 2 && action >= ACT_STORY_OPTION && action < ACT_STORY_OPTION + 3) {
            const int opt = action - ACT_STORY_OPTION;
            bool ok = true;
            if (opt == 1 && (s.consonance < 3 || s.journalMask != 7)) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Для ветки «Ответ» нужны Созвучие 3+ и весь Журнал «Каллисто»."), pal::Amber);
                ok = false;
            } else if (opt == 2 && !storyHas(s, StoryFlag::MapKnown)) {
                audio_.play(Sfx::Error, 0.7f);
                say(tr("Для ветки «Дверь» нужна Карта Рукава."), pal::Amber);
                ok = false;
            }
            if (ok) {
                const int bit = 1 << opt;
                const bool already = (s.endingsMask & bit) != 0;
                if (opt == 0) {
                    if (!already) s.relics[static_cast<size_t>(StoryRelicId::QuietRay)] = 1;
                    storySet(s, StoryFlag::SilenceBranch);
                    s.consonance = 0;
                    storyRun_.message = already ? tr("Тишина снова передана в Хор. Эпилог «Тихий конец».")
                                           : tr("ТИШИНА: тихий луч передан. Созвучие очищено, эпилог «Тихий конец».");
                } else if (opt == 1) {
                    if (!already) s.relics[static_cast<size_t>(StoryRelicId::LucidaCrown)] = 1;
                    storySet(s, StoryFlag::AnswerBranch);
                    storyRun_.message = already ? tr("Ответ снова звучит в Хоре.")
                                           : tr("ОТВЕТ: Хор слышит новый голос. Реликвия «Венец Люциды».");
                } else {
                    if (!already) s.relics[static_cast<size_t>(StoryRelicId::SleeveBeacon)] = 1;
                    storySet(s, StoryFlag::DoorBranch);
                    storyRun_.message = already ? tr("Дверь снова открыта в эфир.")
                                           : tr("ДВЕРЬ: система открыта Рукаву. Реликвия «Маяк Рукава».");
                }
                s.endingsMask |= bit;
                storyAddNote(14);
                finishEvent(14);
                storyRun_.phase = 3;
                setStoryToast(storyRun_.message, pal::Yellow);
                audio_.play(Sfx::Confirm, 1.0f);
                persist();
            }
            return true;
        }
        if (storyRun_.phase == 3 && action == ACT_STORY_ACTION + 0) {
            storyRun_.phase = 0;
            return true;
        }
        return true;
    }

    return true;
}

}  // namespace triton
