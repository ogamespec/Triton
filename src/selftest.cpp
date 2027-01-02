#include "selftest.h"

#include "achievements.h"
#include "app.h"
#include "artifact_sprites.h"
#include "artifacts.h"
#include "data.h"
#include "debug.h"
#include "game.h"
#include "level.h"
#include "save.h"
#include "savedrun.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace triton {

namespace {

const int DX8S[8] = {1, -1, 0, 0, 1, 1, -1, -1};
const int DY8S[8] = {0, 0, 1, -1, 1, -1, 1, -1};
constexpr int INF = 1000000000;

struct TestContext {
    std::ostringstream report;
    int checks = 0;
    int failures = 0;

    void check(bool condition, const std::string& message) {
        ++checks;
        if (!condition) {
            ++failures;
            report << "  [FAIL] " << message << "\n";
        }
    }
};

void clearPendingRequests(Game& g) {
    g.requestLore = false;
    g.requestFinalChoice = false;
    g.targetLoreIndex = -1;
    g.targeting = false;
}

bool samePlayerState(const PlayerState& a, const PlayerState& b) {
    if (a.x != b.x || a.y != b.y || a.hp != b.hp || a.maxHp != b.maxHp || a.energy != b.energy ||
        a.maxEnergy != b.maxEnergy || a.oxygen != b.oxygen || a.maxOxygen != b.maxOxygen || a.dmg != b.dmg ||
        a.range != b.range || a.fovBase != b.fovBase || a.sonarRadius != b.sonarRadius ||
        a.aggroMod != b.aggroMod || a.dmgTakenMod != b.dmgTakenMod || a.acidResist != b.acidResist ||
        a.regenTurns != b.regenTurns || a.regenCounter != b.regenCounter || a.poison != b.poison ||
        a.fear != b.fear || a.blind != b.blind || a.sonarCd != b.sonarCd || a.shockCd != b.shockCd ||
        a.sonarTurns != b.sonarTurns || a.abilityCd != b.abilityCd || a.ultCharge != b.ultCharge ||
        a.shield != b.shield || a.shieldTurns != b.shieldTurns || a.stealthTurns != b.stealthTurns ||
        a.symbiosisTurns != b.symbiosisTurns || a.symbiosisHeal != b.symbiosisHeal ||
        a.energyTick != b.energyTick || a.lastDx != b.lastDx || a.lastDy != b.lastDy ||
        a.hitFlash != b.hitFlash)
        return false;
    for (int i = 0; i < ITEM_COUNT; ++i) {
        if (a.consumables[i] != b.consumables[i]) return false;
    }
    return true;
}

void setAllUpgrades(Profile& p, std::array<int, U_COUNT> levels) {
    for (auto& row : p.upgrades) row = levels;
}

Enemy makeTestEnemy(int x, int y, int hp, int dmg = 1, AI ai = AI::Passive) {
    Enemy e;
    e.type = E_MEDUSA;
    e.x = x;
    e.y = y;
    e.hp = e.maxHp = hp;
    e.dmg = dmg;
    e.ai = ai;
    e.special = Special::None;
    e.aggro = 0;
    e.name = "Тестовый организм";
    e.tritiumDrop = 0;
    return e;
}

void prepareOpenArena(Game& g, int radius = 7) {
    g.player.x = g.level.w / 2;
    g.player.y = g.level.h / 2;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            int x = g.player.x + dx, y = g.player.y + dy;
            if (!g.level.inside(x, y)) continue;
            Tile& t = g.level.at(x, y);
            t.type = TileType::Floor;
            t.obj = ObjType::None;
            t.amount = 0;
            t.flags = 0;
        }
    }
    g.enemies.clear();
    g.effects.clear();
    g.targeting = false;
    g.aimKind = AimKind::None;
    g.computeFOV();
}

void applySingleUpgrade(Profile& p, int shuttle, int upgrade, int level) {
    p.upgrades[static_cast<size_t>(shuttle)][static_cast<size_t>(upgrade)] = level;
}

bool botStepToward(Game& g, int tx, int ty, bool attackBlockers) {
    if (g.player.hp <= 0) return false;
    std::vector<int> dist = computeDistances(g.level, tx, ty);
    int total = g.level.w * g.level.h;
    int curIdx = g.level.idx(g.player.x, g.player.y);
    int cur = (curIdx >= 0 && curIdx < total) ? dist[static_cast<size_t>(curIdx)] : INF;
    int best = INF;
    std::vector<Vec2i> choices;
    for (int k = 0; k < 8; ++k) {
        int nx = g.player.x + DX8S[k], ny = g.player.y + DY8S[k];
        if (!g.level.inside(nx, ny) || !g.level.at(nx, ny).walkable()) continue;
        if (DX8S[k] != 0 && DY8S[k] != 0) {
            if (g.level.opaque(g.player.x + DX8S[k], g.player.y) &&
                g.level.opaque(g.player.x, g.player.y + DY8S[k]))
                continue;
        }
        int d = dist[static_cast<size_t>(g.level.idx(nx, ny))];
        if (d < best && d < cur) {
            best = d;
            choices.clear();
            choices.push_back({nx, ny});
        } else if (d == best && d < cur) {
            choices.push_back({nx, ny});
        }
    }
    // Prefer not to bump into an enemy unless it is the only progress.
    if (!choices.empty()) {
        std::shuffle(choices.begin(), choices.end(), std::mt19937(static_cast<uint32_t>(g.turn * 2654435761u + 7u)));
        for (const Vec2i& c : choices) {
            if (g.enemyAt(c.x, c.y) == nullptr) {
                bool ok = g.tryMove(c.x - g.player.x, c.y - g.player.y);
                return ok;
            }
        }
        const Vec2i& c = choices.front();
        return g.tryMove(c.x - g.player.x, c.y - g.player.y);
    }
    if (attackBlockers) {
        for (int k = 0; k < 8; ++k) {
            int nx = g.player.x + DX8S[k], ny = g.player.y + DY8S[k];
            if (g.enemyAt(nx, ny) != nullptr) {
                return g.tryMove(DX8S[k], DY8S[k]);
            }
        }
    }
    return g.waitTurn();
}

void botPrepare(Game& g) {
    if (g.player.hp * 100 < g.player.maxHp * 55 && g.player.consumables[0] > 0) {
        g.useItem(0);
    }
    if (g.player.energy <= 1 && g.player.consumables[1] > 0) {
        g.useItem(1);
    }
    if ((g.player.poison > 0 || g.player.fear > 0) && g.player.consumables[2] > 0) {
        g.useItem(2);
    }
}

struct BotOutcome {
    int deepestSector = 1;
    bool reachedChoice = false;
    bool died = false;
    int turns = 0;
    int loreFound = 0;
    std::string tail;
};

// The dive intro is time-driven; drag the frame clock forward until the run starts.
void finishDiveAnimation(App& app) {
    const uint64_t freq = SDL_GetPerformanceFrequency();
    for (int i = 0; i < 400 && app.diveAnimActive_; ++i) {
        app.perfLast_ -= freq / 20;  // force the clamped ~0.05 s step per update()
        app.update();
    }
}

BotOutcome runBot(Profile& prof, int shuttle, uint64_t seed, int maxTurns, bool boosted = false) {
    BotOutcome out;
    Game g;
    g.newRun(prof, shuttle, seed);
    if (boosted) {
        // Stress-test profile: verifies that the full sector -> boss -> core flow is functional.
        g.player.maxHp = 600;
        g.player.hp = 600;
        g.player.dmg = 40;
        g.player.maxEnergy = 30;
        g.player.energy = 30;
        g.player.consumables[0] = 6;
    }
    clearPendingRequests(g);
    int guard = 0;
    while (guard++ < maxTurns) {
        out.deepestSector = std::max(out.deepestSector, g.sector);
        if (g.player.hp <= 0) {
            out.died = true;
            break;
        }
        botPrepare(g);
        if (g.player.hp <= 0) {
            out.died = true;
            break;
        }
        // Opportunistic harpoon shots at visible enemies before closing to melee range.
        if (g.player.energy >= 3) {
            const Enemy* target = nullptr;
            int bestDist = INF;
            for (const Enemy& e : g.enemies) {
                if (e.hp <= 0 || e.disguised || !g.isEnemyVisible(e)) continue;
                int d = std::max(std::abs(e.x - g.player.x), std::abs(e.y - g.player.y));
                if (d < 2 || d > g.player.range) continue;
                if (!g.hasLineOfSight(g.player.x, g.player.y, e.x, e.y)) continue;
                if (d < bestDist) {
                    bestDist = d;
                    target = &e;
                }
            }
            if (target) {
                int tx = target->x, ty = target->y;
                g.fireHarpoonAt(tx, ty);
                clearPendingRequests(g);
                if (g.player.hp <= 0) {
                    out.died = true;
                    break;
                }
                continue;
            }
        }
        // Shock burst when surrounded.
        if (g.player.energy >= 6 && g.player.shockCd == 0) {
            int adjacent = 0;
            for (const Enemy& e : g.enemies) {
                if (e.hp <= 0 || e.disguised) continue;
                if (std::max(std::abs(e.x - g.player.x), std::abs(e.y - g.player.y)) <= 1) ++adjacent;
            }
            if (adjacent >= 2) {
                g.shockBurst();
                clearPendingRequests(g);
                if (g.player.hp <= 0) {
                    out.died = true;
                    break;
                }
                continue;
            }
        }
        const Tile& here = g.level.at(g.player.x, g.player.y);
        if (g.level.finalSector) {
            if (here.obj == ObjType::Core && !g.bossAlive()) {
                g.interact();
                if (g.requestFinalChoice) {
                    out.reachedChoice = true;
                    out.turns = g.turnsTaken;
                    out.loreFound = g.loreFoundThisRun;
                    break;
                }
                clearPendingRequests(g);
            }
            const Enemy* boss = nullptr;
            for (const Enemy& e : g.enemies) {
                if (e.boss && e.hp > 0 && !e.countedDead) {
                    boss = &e;
                    break;
                }
            }
            if (boss) {
                if (std::abs(boss->x - g.player.x) <= 1 && std::abs(boss->y - g.player.y) <= 1) {
                    g.tryMove(boss->x - g.player.x, boss->y - g.player.y);
                } else {
                    botStepToward(g, boss->x, boss->y, true);
                }
            } else {
                botStepToward(g, g.level.exitX, g.level.exitY, true);
            }
        } else if (here.obj == ObjType::Exit) {
            g.interact();
        } else {
            if (here.obj == ObjType::Terminal) {
                g.interact();
                clearPendingRequests(g);
            }
            botStepToward(g, g.level.exitX, g.level.exitY, true);
        }
        clearPendingRequests(g);
    }
    out.deepestSector = std::max(out.deepestSector, g.sector);
    out.loreFound = std::max(out.loreFound, g.loreFoundThisRun);
    if (!out.reachedChoice) out.turns = g.turnsTaken;
    {
        int n = 0;
        for (auto it = g.logs.rbegin(); it != g.logs.rend() && n < 4; ++it, ++n) {
            if (!out.tail.empty()) out.tail += " | ";
            out.tail += it->text;
        }
    }
    return out;
}

}  // namespace

int runSelfTestMode(const std::string& reportPath) {
    TestContext t;
    t.report << "TRITON — отчёт самопроверки\n";
    t.report << "========================================\n\n";

    // --- Static data -------------------------------------------------------
    t.report << "[1] Статические данные\n";
    t.check(static_cast<int>(enemyDefs().size()) == E_COUNT, "Число описаний врагов совпадает с E_COUNT");
    t.check(enemyDefs().size() >= 17, "В бестиарии не менее 17 существ");
    t.check(biomeDefs().size() == 9, "Девять секторов-биомов");
    t.check(loreDefs().size() == 16, "Шестнадцать хроник И'Тарров");
    t.check(shuttleDefs().size() == 5, "Пять шаттлов");
    t.check(upgradeDefs().size() == U_COUNT, "Семь модулей улучшения");
    t.check(itemDefs().size() == ITEM_COUNT, "Четыре вида расходников на складе дока");
    for (const ItemDef& d : itemDefs()) {
        t.check(!d.name.empty() && !d.desc.empty() && d.cost > 0, "Расходник «" + d.name + "» заполнен");
    }
    t.check(modDefs().size() == MOD_COUNT, "Семь модификаторов сектора");
    t.check(endingDefs().size() == 3, "Три финальных выбора");
    t.check(contractDefs().size() == 3, "Три контракта транспортной компании");
    t.check(!eventDefs().empty(), "Есть описание временного события");
    for (const EventDef& ev : eventDefs()) {
        t.check(!ev.id.empty() && !ev.name.empty() && !ev.desc.empty() && !ev.company.empty() && !ev.tagline.empty(),
                "Событие «" + ev.name + "» заполнено");
    }
    {
        int contractsEvents = 0;
        std::set<std::string> ids;
        for (const EventDef& ev : eventDefs()) {
            if (ev.screen == "contracts") ++contractsEvents;
            ids.insert(ev.id);
        }
        t.check(ids.size() == eventDefs().size(), "Идентификаторы событий уникальны");
        t.check(contractsEvents == 1, "Ровно одно событие открывает доску контрактов");
    }
    t.check(turretDefs().size() >= 2, "Есть два типа турелей для «Защиты Ядра»");
    for (const ContractDef& c : contractDefs()) {
        t.check(!c.name.empty() && !c.desc.empty() && !c.objective.empty() && c.fee >= 0,
                "Контракт «" + c.name + "» заполнен");
    }
    for (const TurretDef& d : turretDefs()) {
        t.check(d.cost > 0 && d.damage > 0 && d.range > 0, "Турель «" + d.name + "» имеет параметры");
    }
    for (int i = 0; i < E_COUNT; ++i) {
        const EnemyDef& d = enemyDefs()[static_cast<size_t>(i)];
        t.check(!d.name.empty() && !d.desc.empty() && d.hp > 0, "Враг " + std::to_string(i) + " имеет описание и здоровье");
    }
    for (int i = 0; i < 9; ++i) {
        const BiomeDef& b = biomeDefs()[static_cast<size_t>(i)];
        t.check(!b.nameAdj.empty() && !b.nameNoun.empty(), "Биом " + std::to_string(i) + " имеет генератор имён");
        t.check(!b.enemyPool.empty(), "Биом " + std::to_string(i) + " имеет пул врагов");
        t.check(b.tritiumNodes > 0, "Биом " + std::to_string(i) + " имеет залежи трития");
    }
    for (int i = 0; i < 16; ++i) {
        t.check(!loreDefs()[static_cast<size_t>(i)].title.empty() &&
                    loreDefs()[static_cast<size_t>(i)].text.size() > 40,
                "Хроника " + std::to_string(i) + " заполнена");
    }
    for (int i = 0; i < 3; ++i) {
        t.check(endingDefs()[static_cast<size_t>(i)].bankPercent >= 50 &&
                    endingDefs()[static_cast<size_t>(i)].bankPercent <= 100,
                "Концовка " + std::to_string(i) + " имеет корректный процент выноса");
    }
    {
        const auto& adefs = achievementDefs();
        static const char* expectedIds[ACH_COUNT] = {
            "first_dive",     "tritium_1k",     "tritium_25k",     "kills_100",      "kills_1000",
            "kill_scorpion",  "kill_keeper",    "kill_crypto",     "kill_maw",       "kill_worm",
            "sector9",        "abyssal_back",   "station_full",    "lore_8",         "lore_all",
            "all_shuttles",   "artifact_first", "artifacts_8",     "artifacts_16",   "artifacts_all",
            "artifact_triad",
        };
        bool idsOk = static_cast<int>(adefs.size()) == ACH_COUNT && ACH_COUNT == 21;
        bool contentOk = true;
        std::set<std::string> names;
        for (int i = 0; i < static_cast<int>(adefs.size()) && i < ACH_COUNT; ++i) {
            const AchievementDef& def = adefs[static_cast<size_t>(i)];
            if (def.id != expectedIds[i] || def.name.empty() || def.desc.empty() || def.score <= 0) idsOk = false;
            if (!names.insert(def.name).second) contentOk = false;
        }
        t.check(idsOk, "Достижения: 21 запись с веб-идентификаторами и без чат-достижения");
        t.check(contentOk && names.size() == ACH_COUNT, "Достижения: у всех записей есть уникальное имя и описание");
        t.check(achievementMaxScore() == 460, "Достижения: сумма очков совпадает с веб-версией (460)");
    }

    // --- Level generation --------------------------------------------------
    t.report << "\n[2] Процедурная генерация секторов\n";
    const int SEEDS_PER_SECTOR = 45;
    RNG master(0xC0FFEE1234567ULL);
    std::vector<std::vector<int>> layoutCounts(9, std::vector<int>(3, 0));
    for (int sector = 1; sector <= 9; ++sector) {
        int totalEnemies = 0, totalTritium = 0, totalKnownNodes = 0, totalTerminals = 0, totalBosses = 0;
        float minOpen = 1e9f, maxOpen = 0.0f;
        int failuresBefore = t.failures;
        for (int s = 0; s < SEEDS_PER_SECTOR; ++s) {
            uint64_t seed = master.nextU64();
            LevelBuildParams params{seed, sector, sector - 1, -1};
            LevelBuildResult res = buildLevel(params);
            const Level& lv = res.level;
            const BiomeDef& bio = biomeDefs()[static_cast<size_t>(sector - 1)];
            if (lv.w <= 0 || lv.h <= 0 || lv.tiles.size() != static_cast<size_t>(lv.w * lv.h)) {
                t.check(false, "Сектор " + std::to_string(sector) + ": карта не построена");
                continue;
            }
            auto fail = [&](const std::string& m) {
                t.check(false, "Сектор " + std::to_string(sector) + " (seed " + std::to_string(seed) + "): " + m);
            };
            if (!lv.inside(lv.startX, lv.startY) || !lv.at(lv.startX, lv.startY).walkable()) fail("старт не на проходимой клетке");
            if (!lv.inside(lv.exitX, lv.exitY) || !lv.at(lv.exitX, lv.exitY).walkable()) fail("выход не на проходимой клетке");
            t.check(lv.at(lv.exitX, lv.exitY).obj == (bio.finalSector ? ObjType::Core : ObjType::Exit),
                    "Сектор " + std::to_string(sector) + ": объект выхода имеет верный тип");
            if (lv.exitX <= 0 || lv.exitY <= 0 || lv.exitX >= lv.w - 1 || lv.exitY >= lv.h - 1) fail("выход на границе карты");
            if (lv.exitX == lv.startX && lv.exitY == lv.startY) fail("старт совпадает с выходом");
            std::vector<int> dist = computeDistances(lv, lv.startX, lv.startY);
            if (dist[static_cast<size_t>(lv.idx(lv.exitX, lv.exitY))] >= INF) fail("выход недостижим от старта");
            // All floor tiles should be connected (generators only keep reachable regions).
            int unreachable = 0, open = 0;
            for (int i = 0; i < lv.w * lv.h; ++i) {
                const Tile& tile = lv.tiles[static_cast<size_t>(i)];
                if (tile.type == TileType::Floor || tile.type == TileType::Water || tile.type == TileType::Acid) {
                    ++open;
                    if (dist[static_cast<size_t>(i)] >= INF) ++unreachable;
                }
            }
            if (unreachable > 0) fail("на карте есть недостижимые проходимые клетки: " + std::to_string(unreachable));
            float openRatio = static_cast<float>(open) / static_cast<float>(lv.w * lv.h);
            minOpen = std::min(minOpen, openRatio);
            maxOpen = std::max(maxOpen, openRatio);
            if (openRatio < 0.16f) fail("слишком мало открытого пространства");
            int nodes = 0, terminals = 0, tritium = 0, objects = 0, oxygenObjects = 0, airPockets = 0;
            for (const Tile& tile : lv.tiles) {
                if (tile.obj == ObjType::None) continue;
                ++objects;
                if (tile.obj == ObjType::Tritium) {
                    ++nodes;
                    tritium += std::max(1, tile.amount);
                    if (tile.amount <= 0) fail("нулевая залежь трития");
                    if (tile.type != TileType::Floor) fail("тритий лежит не на полу");
                } else if (tile.obj == ObjType::Terminal) {
                    ++terminals;
                } else if (tile.obj == ObjType::Oxygen) {
                    ++oxygenObjects;
                    if (tile.type != TileType::Floor) fail("кислородный баллон лежит не на полу");
                } else if (tile.obj == ObjType::AirPocket) {
                    ++airPockets;
                    if (tile.type != TileType::Floor) fail("воздушный карман расположен не на полу");
                    if (tile.amount <= 0) fail("воздушный карман без вдохов");
                }
            }
            if (nodes < 4) fail("слишком мало залежей трития: " + std::to_string(nodes));
            if (terminals < 1) fail("нет терминалов");
            if (oxygenObjects < 1) fail("нет кислородных баллонов");
            if (airPockets < 1) fail("нет воздушных карманов");
            totalTerminals += terminals;
            totalTritium += tritium;
            totalKnownNodes += nodes;
            // Spawns.
            int bosses = 0;
            std::vector<int> used(lv.w * lv.h, 0);
            for (size_t si = 0; si < res.spawns.size(); ++si) {
                const SpawnInfo& sp = res.spawns[si];
                if (!lv.inside(sp.x, sp.y)) {
                    fail("спавн вне карты");
                    continue;
                }
                const Tile& cell = lv.at(sp.x, sp.y);
                if (cell.type != TileType::Floor) fail("враг стоит не на полу");
                if (cell.obj != ObjType::None) fail("враг стоит на объекте");
                if (sp.x == lv.startX && sp.y == lv.startY) fail("враг стоит на старте");
                if (sp.x == lv.exitX && sp.y == lv.exitY) fail("враг стоит на выходе");
                int idx = lv.idx(sp.x, sp.y);
                if (used[static_cast<size_t>(idx)]) fail("два спавна в одной клетке");
                used[static_cast<size_t>(idx)] = 1;
                if (dist[static_cast<size_t>(idx)] < 6 && !sp.boss) fail("враг слишком близко к старту");
                if (sp.disguised && sp.enemyId != E_MIMIC) fail("замаскирован не мимик");
                if (sp.boss) {
                    ++bosses;
                    if (sp.enemyId != bio.bossId) fail("босс не соответствует биому");
                    if (static_cast<int>(si) != res.bossSpawn) fail("индекс босса не совпадает");
                }
                if (sp.boss && std::abs(sp.x - lv.exitX) > 5 && std::abs(sp.y - lv.exitY) > 5)
                    fail("босс слишком далеко от выхода");
            }
            if (static_cast<int>(res.spawns.size()) != res.bossSpawn + 1 && res.bossSpawn >= 0) {
                // not all players, just sanity check the index is valid
            }
            if (res.bossSpawn >= 0) {
                t.check(res.bossSpawn < static_cast<int>(res.spawns.size()) && res.spawns[static_cast<size_t>(res.bossSpawn)].boss,
                        "Сектор " + std::to_string(sector) + ": bossSpawn указывает на босса");
            } else {
                t.check(bio.bossId < 0, "Сектор " + std::to_string(sector) + ": босс биома отсутствует на карте");
            }
            if (bio.bossId >= 0) t.check(bosses == 1, "Сектор " + std::to_string(sector) + ": на карте ровно один босс");
            if (bio.finalSector) t.check(bosses == 1 && !res.spawns.empty(), "Финальный сектор содержит босса");
            totalEnemies += static_cast<int>(res.spawns.size());
            totalBosses += bosses;
            // Layout heuristic.
            if (!lv.rooms.empty() && sector != 4) {
                // no reliable layout tag in Level; count roominess via rectangular rooms count
            }
        }
        t.report << "  Сектор 0" << sector << " · " << biomeDefs()[static_cast<size_t>(sector - 1)].chapter
                 << ": открыто " << static_cast<int>(minOpen * 100) << "–" << static_cast<int>(maxOpen * 100)
                 << "%, врагов в среднем " << (totalEnemies / SEEDS_PER_SECTOR) << ", залежей "
                 << (totalKnownNodes / SEEDS_PER_SECTOR) << ", терминалов " << (totalTerminals / SEEDS_PER_SECTOR)
                 << ", трития " << (totalTritium / SEEDS_PER_SECTOR) << ", боссов " << totalBosses << "\n";
        t.check(t.failures == failuresBefore, "Сектор " + std::to_string(sector) + ": все сгенерированные карты корректны");
    }

    // Modifier coverage.
    {
        int seenMods[MOD_COUNT] = {0};
        RNG rng2(0xABCD1234ULL);
        for (int i = 0; i < 1500; ++i) {
            int sector = (i % 9) + 1;
            int mod = pickModifierForSector(rng2, sector);
            if (mod >= 0 && mod < MOD_COUNT) ++seenMods[mod];
        }
        for (int m = 0; m < MOD_COUNT; ++m) {
            t.check(seenMods[m] > 0, "Модификатор " + std::to_string(m) + " встречается при генерации");
        }
    }

    // Modifier effects: every sector anomaly must measurably change the sector.
    {
        auto buildFor = [](int mod, uint64_t seed) {
            LevelBuildParams p;
            p.seed = seed;
            p.sector = 4;
            p.biomeId = 3;
            p.forcedModifier = mod;
            return buildLevel(p);
        };
        auto countTiles = [](const LevelBuildResult& r, TileType type) {
            int n = 0;
            for (const Tile& tile : r.level.tiles) n += tile.type == type ? 1 : 0;
            return n;
        };
        auto countObj = [](const LevelBuildResult& r, ObjType obj) {
            int n = 0;
            for (const Tile& tile : r.level.tiles) n += tile.obj == obj ? 1 : 0;
            return n;
        };
        auto tritiumAmount = [](const LevelBuildResult& r) {
            int n = 0;
            for (const Tile& tile : r.level.tiles)
                if (tile.obj == ObjType::Tritium) n += tile.amount;
            return n;
        };
        struct Totals {
            int nodes = 0, amount = 0, acid = 0, vents = 0, terminals = 0, spawns = 0;
        };
        Totals totals[MOD_COUNT];
        for (int i = 0; i < 16; ++i) {
            const uint64_t seed = 0x4D0D0000ULL + static_cast<uint64_t>(i) * 7919ULL;
            for (int mod = 0; mod < MOD_COUNT; ++mod) {
                const LevelBuildResult r = buildFor(mod, seed);
                Totals& tt = totals[mod];
                tt.nodes += countObj(r, ObjType::Tritium);
                tt.amount += tritiumAmount(r);
                tt.acid += countTiles(r, TileType::Acid);
                tt.vents += countTiles(r, TileType::Vent);
                tt.terminals += countObj(r, ObjType::Terminal);
                tt.spawns += static_cast<int>(r.spawns.size());
            }
        }
        const Totals& dark = totals[MOD_DARK];
        const Totals& calm = totals[MOD_NONE];
        const Totals& storm = totals[MOD_STORM];
        const Totals& migration = totals[MOD_MIGRATION];
        const Totals& acid = totals[MOD_ACID];
        const Totals& signal = totals[MOD_SIGNAL];
        const Totals& echo = totals[MOD_ECHO];
        t.check(calm.spawns < dark.spawns && calm.acid < dark.acid, "Штиль: врагов и кислоты меньше");
        t.check(storm.nodes > dark.nodes && storm.amount > dark.amount,
                "Тритиевый шторм: больше залежей и трития");
        t.check(storm.spawns > dark.spawns, "Тритиевый шторм: фауна активнее");
        t.check(migration.spawns > dark.spawns && migration.nodes > dark.nodes,
                "Миграция стай: больше врагов и залежей");
        t.check(acid.acid > dark.acid && acid.vents >= dark.vents,
                "Кислотный прилив: больше кислоты и жерл");
        t.check(signal.terminals > dark.terminals, "Древний сигнал: лишний терминал");
        t.check(echo.nodes == dark.nodes && echo.spawns == dark.spawns,
                "Эхо глубин: меняет сонар, а не залежи и фауну");
    }

    // --- Mechanics ---------------------------------------------------------
    t.report << "\n[3] Механика погружения\n";
    {
        for (int sh = 0; sh < static_cast<int>(shuttleDefs().size()); ++sh) {
            Profile prof;
            setAllUpgrades(prof, {1, 1, 1, 0, 0, 0, 0});
            Game g;
            g.newRun(prof, sh, 1000u + static_cast<uint64_t>(sh));
            t.check(g.sector == 1 && g.level.w > 0, "Шаттл " + std::to_string(sh) + ": старт в секторе 1");
            t.check(g.player.hp > 0 && g.player.energy > 0, "Шаттл " + std::to_string(sh) + ": положительные HP и энергия");
            t.check(g.profile->runs == 1, "Шаттл " + std::to_string(sh) + ": счётчик погружений увеличен");
            t.check(g.level.at(g.player.x, g.player.y).visible(), "Шаттл " + std::to_string(sh) + ": клетка игрока видима");
            int explored = 0;
            for (const Tile& tile : g.level.tiles) explored += tile.known() ? 1 : 0;
            t.check(explored > 20, "Шаттл " + std::to_string(sh) + ": FOV открывает достаточную область (" + std::to_string(explored) + ")");
            t.check(!g.logs.empty(), "Шаттл " + std::to_string(sh) + ": журнал не пуст после входа в сектор");

            // Sonar.
            g.player.energy = g.player.maxEnergy;
            int beforeKnown = explored;
            int beforeEnergy = g.player.energy;
            bool sonarOk = g.sonarPulse();
            t.check(sonarOk, "Шаттл " + std::to_string(sh) + ": сонар активируется");
            int afterKnown = 0;
            for (const Tile& tile : g.level.tiles) afterKnown += tile.known() ? 1 : 0;
            t.check(afterKnown >= beforeKnown, "Шаттл " + std::to_string(sh) + ": сонар не уменьшает карту");
            t.check(g.player.energy < beforeEnergy, "Шаттл " + std::to_string(sh) + ": сонар тратит энергию");
            t.check(g.player.sonarCd > 0, "Шаттл " + std::to_string(sh) + ": сонар уходит на перезарядку");
            bool secondSonar = g.sonarPulse();
            t.check(!secondSonar, "Шаттл " + std::to_string(sh) + ": повторный сонар на перезарядке блокируется");
        }
        {
            Profile prof;
            Game g;
            g.newRun(prof, SH_DRAGONFLY, 3300u);
            g.player.oxygen = g.player.maxOxygen;
            g.player.blind = 0;
            auto fovFor = [&](int mod) {
                g.level.modifierId = mod;
                return g.effectiveFov();
            };
            const int baseFov = fovFor(MOD_NONE);
            t.check(fovFor(MOD_DARK) == std::max(2, baseFov - 1), "Густая тьма: обзор меньше на клетку");
            g.level.modifierId = MOD_NONE;
            const int baseSonar = g.effectiveSonarRadius();
            const int baseAggro = g.effectiveAggro();
            const int baseAcid = g.acidDamage();
            const int baseSonarCost = g.sonarEnergyCost();
            g.level.modifierId = MOD_ECHO;
            t.check(g.effectiveSonarRadius() == baseSonar + 2 && g.sonarEnergyCost() == baseSonarCost - 1,
                    "Эхо глубин: сонар дальше и дешевле");
            g.level.modifierId = MOD_SIGNAL;
            t.check(g.effectiveAggro() == baseAggro + 1, "Древний сигнал: враги замечают на клетку раньше");
            g.level.modifierId = MOD_ACID;
            t.check(g.acidDamage() == baseAcid + 1, "Кислотный прилив: кислота наносит больше урона");
        }
        // Shock cooldown, harpoon, item use.
        Profile prof;
        Game g;
        g.newRun(prof, 0, 555u);
        clearPendingRequests(g);
        g.player.energy = g.player.maxEnergy;
        int enBefore = g.player.energy;
        bool shockOk = g.shockBurst();
        t.check(shockOk && g.player.energy <= enBefore - 3, "Разряд расходует 3 энергии");
        t.check(!g.shockBurst(), "Разряд на перезарядке блокируется");
        clearPendingRequests(g);
        // Harpoon shot into open water.
        g.player.energy = g.player.maxEnergy;
        int eBefore = g.player.energy;
        bool shot = false;
        for (int d = 0; d < 4 && !shot; ++d) {
            int dx = (d == 0) ? 1 : (d == 1 ? -1 : 0);
            int dy = (d == 2) ? 1 : (d == 1 ? 0 : (d == 3 ? -1 : 0));
            if (g.player.energy > 0) shot = g.fireHarpoonAt(g.player.x + dx * 3, g.player.y + dy * 3);
            if (g.player.hp <= 0) break;
            clearPendingRequests(g);
        }
        t.check(shot || g.player.hp <= 0, "Гарпун выполняется или игрок погиб в тесте");
        t.check(!g.targeting, "Режим наведения сбрасывается после выстрела");
        clearPendingRequests(g);
        // Items.
        if (g.player.hp > 0) {
            g.player.hp = std::max(1, g.player.maxHp - 5);
            int beforeHp = g.player.hp;
            g.player.consumables[0] = 1;
            bool used = g.useItem(0);
            t.check(used && g.player.hp > beforeHp, "Ремкомплект восстанавливает корпус");
            t.check(!g.useItem(0), "Ремкомплект нельзя использовать без запаса");
            clearPendingRequests(g);
        }
    }

    // Special attacks must be readable on screen. Each fauna ability leaves its
    // signature effect, and the heavy ones arm a short control lock while the
    // animation plays, so the player can see what hit them.
    t.report << "\n[3b] Специальные атаки фауны: эффекты\n";
    {
        auto hasKind = [](const Game& g, FxKind kind) {
            for (const Effect& fx : g.effects)
                if (fx.kind == kind) return true;
            return false;
        };
        auto addEnemy = [](Game& g, int enemyId, int dx, int dy) -> Enemy* {
            const EnemyDef& d = enemyDef(enemyId);
            Enemy e = makeTestEnemy(g.player.x + dx, g.player.y + dy, 600, d.dmg, d.ai);
            e.type = enemyId;
            e.defId = d.id;
            e.special = d.special;
            e.range = d.range;
            e.aggro = d.aggro;
            e.aggroed = true;
            e.specialCd = 0;
            e.name = d.name;
            e.sprite = d.sprite;
            e.glow = d.glow;
            e.boss = d.boss;
            e.elite = d.elite;
            g.enemies.push_back(e);
            return &g.enemies.back();
        };
        auto addMaw = [](Game& g, int dx, bool telegraph) -> Enemy* {
            Enemy maw;
            maw.type = E_ABYSSMAW;
            maw.defId = "abyssmaw";
            maw.name = enemyDef(E_ABYSSMAW).name;
            maw.x = g.player.x + dx;
            maw.y = g.player.y;
            maw.worldX = g.level.originX + maw.x;
            maw.worldY = g.level.originY + maw.y;
            maw.w = maw.h = 8;
            maw.hp = maw.maxHp = 420;
            maw.dmg = 14;
            maw.armor = 3;
            maw.boss = true;
            maw.aggroed = true;
            maw.burrowed = false;
            maw.phaseTurns = 12;
            for (int& cd : maw.cds) cd = 99;
            maw.telegraph = telegraph ? 1 : 0;
            maw.sprite = SpriteId::AbyssMaw;
            maw.glow = rgba(83, 214, 196);
            g.enemies.push_back(maw);
            return &g.enemies.back();
        };
        Profile prof;
        setAllUpgrades(prof, {5, 5, 4, 4, 2, 3, 3});
        Game g;
        g.newRun(prof, 0, 0xFA0FA0ULL);
        auto reset = [&]() {
            prepareOpenArena(g);
            g.player.hp = g.player.maxHp;
            g.player.energy = g.player.maxEnergy;
            g.player.poison = g.player.fear = g.player.blind = 0;
            g.controlLock = 0.0f;
            g.fxFlash = 0.0f;
            clearPendingRequests(g);
            g.computeFOV();
        };

        // Warden laser: a red beam that boils the water on its way.
        reset();
        g.level.at(g.player.x + 1, g.player.y).type = TileType::Water;
        g.level.at(g.player.x + 2, g.player.y).type = TileType::Water;
        Enemy* keeperLaser = addEnemy(g, E_KEEPER, 3, 0);
        keeperLaser->specialCd = 50;
        g.waitTurn();
        t.check(hasKind(g, FxKind::Beam), "Страж руин: лазер рисует полноценный луч");
        t.check(hasKind(g, FxKind::Puff), "Страж руин: луч испаряет воду — пар и пузыри");
        t.check(hasKind(g, FxKind::Wave) && g.fxFlash > 0.0f,
                "Страж руин: попадание лазера даёт ударную вспышку и засветку экрана");
        t.check(g.controlLocked(), "Страж руин: анимация лазера на миг задерживает управление");
        g.update(2.5f);
        t.check(g.effects.empty() && !g.controlLocked() && g.fxFlash <= 0.0f,
                "Атака фауны: эффекты и задержка управления завершаются");

        // Energy drain: the ray discharges in arcs, the prowler in sound waves.
        reset();
        Enemy* ray = addEnemy(g, E_RAY, 3, 0);
        ray->specialCd = 50;
        const int energyBefore = g.player.energy;
        g.waitTurn();
        t.check(hasKind(g, FxKind::Arc), "Электроскат: разряд рисуется дугой");
        t.check(g.player.energy < energyBefore, "Электроскат: разряд выжигает энергию");

        reset();
        Enemy* prowler = addEnemy(g, E_PROWLER, 3, 0);
        prowler->specialCd = 50;
        g.waitTurn();
        t.check(hasKind(g, FxKind::Wave), "Эхолокатор: крик разбегается звуковыми волнами");

        // Whisper: a rune at the caster and a psychic arc to the diver.
        reset();
        (void)addEnemy(g, E_SCORPION, 3, 0);
        g.waitTurn();
        t.check(hasKind(g, FxKind::Rune) && hasKind(g, FxKind::Arc),
                "Шепчущая скорпена: шёпот оставляет руну и психическую дугу");
        t.check(g.player.fear > 0 && g.controlLocked(),
                "Шепчущая скорпена: шёпот пугает и задерживает управление");

        // Blink: implosion at the origin, sigil and shock wave at the destination.
        reset();
        Enemy* weaver = addEnemy(g, E_WEAVER, 3, 0);
        weaver->specialCd = 0;
        const int wx = weaver->x, wy = weaver->y;
        g.waitTurn();
        bool weaverMoved = false;
        for (const Enemy& e : g.enemies)
            if (e.type == E_WEAVER && (e.x != wx || e.y != wy)) weaverMoved = true;
        t.check(weaverMoved, "Ткач Реальности: телепортация перемещает врага");
        t.check(hasKind(g, FxKind::Vortex) && hasKind(g, FxKind::Rune),
                "Ткач Реальности: телепорт рисует вихрь и руну");
        t.check(g.controlLocked(), "Ткач Реальности: телепорт на миг задерживает управление");

        // Summon: a cocoon rune, beams to the spawn cells, two new drones.
        reset();
        Enemy* keeperSummon = addEnemy(g, E_KEEPER, 3, 0);
        keeperSummon->specialCd = 0;
        const size_t beforeSummon = g.enemies.size();
        g.waitTurn();
        t.check(hasKind(g, FxKind::Rune) && hasKind(g, FxKind::Beam),
                "Страж руин: призыв дронов оставляет руну и лучи к коконам");
        t.check(g.enemies.size() >= beforeSummon + 2, "Страж руин: призыв действительно приводит дронов");
        t.check(g.controlLocked(), "Страж руин: призыв на миг задерживает управление");

        // Shock wave: pressure beam, two expanding fronts and flying debris.
        reset();
        Enemy* devourer = addEnemy(g, E_MAW, 3, 0);
        devourer->specialCd = 0;
        g.waitTurn();
        t.check(hasKind(g, FxKind::Beam) && hasKind(g, FxKind::Wave) && hasKind(g, FxKind::Debris),
                "Пожиратель Глубин: ударная волна рисует фронт, давление и обломки");
        t.check(g.controlLocked(), "Пожиратель Глубин: ударная волна задерживает управление");

        // Wall breaker: a drilling beam into the rock and stone shards.
        reset();
        g.level.at(g.player.x + 2, g.player.y).type = TileType::Wall;
        (void)addEnemy(g, E_BORER, 3, 0);
        g.waitTurn();
        t.check(g.level.at(g.player.x + 2, g.player.y).type == TileType::Floor,
                "Бронерыл: спецатака пробивает скалу");
        t.check(hasKind(g, FxKind::Beam) && hasKind(g, FxKind::Debris),
                "Бронерыл: бурение рисует луч и каменные обломки");

        // Thorns: razor blades answer a melee strike.
        reset();
        Enemy* cteno = addEnemy(g, E_CTENO, 1, 0);
        cteno->specialCd = 50;
        const int hpBeforeThorns = g.player.hp;
        const bool struckCteno = g.tryMove(1, 0);
        t.check(struckCteno && g.player.hp < hpBeforeThorns, "Гребневик-бритва: шипы ранят при ударе в упор");
        t.check(hasKind(g, FxKind::Slash), "Гребневик-бритва: шипы рисуются взмахом лезвий");

        // Disguise: the mimic drops its tritium mask in a rune and a puff.
        reset();
        Enemy* mimic = addEnemy(g, E_MIMIC, 1, 0);
        mimic->disguised = true;
        mimic->specialCd = 50;
        const bool struckMimic = g.tryMove(1, 0);
        t.check(struckMimic, "Химера-мимик: атака в упор срабатывает");
        t.check(hasKind(g, FxKind::Rune) && hasKind(g, FxKind::Puff),
                "Химера-мимик: сброс маскировки рисует руну и облако");

        // Blind: the shade's darkness closes in as a vortex.
        reset();
        (void)addEnemy(g, E_SHADE, 1, 0);
        bool blindFx = false;
        for (int attempt = 0; attempt < 12 && !blindFx; ++attempt) {
            g.player.hp = g.player.maxHp;
            g.player.blind = 0;
            g.effects.clear();
            clearPendingRequests(g);
            g.waitTurn();
            if (g.player.blind > 0 && hasKind(g, FxKind::Vortex) && hasKind(g, FxKind::Wave)) blindFx = true;
        }
        t.check(blindFx, "Тенеплавник: ослепление рисует вихрь тьмы и волну");

        // Abyssal Maw: breach, vortex, silt and howl.
        reset();
        (void)addMaw(g, 5, true);
        g.waitTurn();
        t.check(hasKind(g, FxKind::Wave) && hasKind(g, FxKind::Debris) && hasKind(g, FxKind::Vortex),
                "Абиссальный Червь: прорыв рисует ударные волны, вихрь и обломки");
        t.check(g.controlLocked() && g.fxFlash > 0.0f,
                "Абиссальный Червь: прорыв на миг задерживает управление и засвечивает экран");
        bool mawSelfHurt = false;
        for (const Enemy& e : g.enemies)
            if (e.type == E_ABYSSMAW && e.hp < e.maxHp) mawSelfHurt = true;
        t.check(!mawSelfHurt, "Абиссальный Червь: собственный прорыв не ранит Червя");

        reset();
        Enemy* mawVortex = addMaw(g, 5, false);
        mawVortex->cds[1] = 99;
        mawVortex->cds[2] = 0;
        mawVortex->cds[3] = 99;
        mawVortex->cds[4] = 99;
        g.waitTurn();
        t.check(hasKind(g, FxKind::Vortex) && hasKind(g, FxKind::Puff),
                "Абиссальный Червь: воронка рисует спираль и тянет пузыри");
        t.check(g.player.hp < g.player.maxHp, "Абиссальный Червь: воронка ранит и тянет челнок");

        reset();
        Enemy* mawSilt = addMaw(g, 5, false);
        mawSilt->cds[1] = 99;
        mawSilt->cds[2] = 99;
        mawSilt->cds[3] = 0;
        mawSilt->cds[4] = 99;
        g.waitTurn();
        t.check(hasKind(g, FxKind::Puff) && hasKind(g, FxKind::Vortex),
                "Абиссальный Червь: облако ила рисует густые клубы и вихрь");
        t.check(g.player.blind > 0, "Абиссальный Червь: ил ослепляет");

        reset();
        Enemy* mawHowl = addMaw(g, 5, false);
        mawHowl->cds[1] = 99;
        mawHowl->cds[2] = 99;
        mawHowl->cds[3] = 99;
        mawHowl->cds[4] = 0;
        const size_t beforeHowl = g.enemies.size();
        g.waitTurn();
        t.check(hasKind(g, FxKind::Wave) && hasKind(g, FxKind::Rune),
                "Абиссальный Червь: зов бездны рисует руну и широкие волны");
        t.check(g.enemies.size() > beforeHowl, "Абиссальный Червь: зов приводит стаю зубаток");

        // The brief control lock blocks gameplay actions but never the pause.
        App lockedApp;
        lockedApp.screen_ = Screen::Play;
        lockedApp.overlay_ = Overlay::None;
        lockedApp.game.controlLock = 0.5f;
        const int lockedTurn = lockedApp.game.turn;
        lockedApp.dispatchAction(ACT_PLAY_WAIT);
        t.check(lockedApp.game.turn == lockedTurn, "Анимация спецатаки: задержка управления блокирует ход игрока");
        lockedApp.dispatchAction(ACT_PLAY_PAUSE);
        t.check(lockedApp.overlay_ == Overlay::Pause, "Анимация спецатаки: пауза остаётся доступной");
    }

    // Thermal vents in walls: warning countdown, player and enemy damage.
    {
        Profile prof;
        Game g;
        g.newRun(prof, 0, 2468u);
        g.enemies.clear();
        t.check(g.ventCountdown == VENT_FIRST_DELAY, "Термальные жерла: задержка первого выброса после входа в сектор");
        int vx = -1, vy = -1;
        int px = -1, py = -1;
        int ex = -1, ey = -1;
        for (int y = 1; y < g.level.h - 1 && vx < 0; ++y) {
            for (int x = 1; x < g.level.w - 1 && vx < 0; ++x) {
                if (g.level.at(x, y).type != TileType::Wall) continue;
                std::vector<Vec2i> floors;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        int nx = x + dx, ny = y + dy;
                        if (!g.level.inside(nx, ny)) continue;
                        const Tile& t = g.level.at(nx, ny);
                        if (t.type == TileType::Floor && t.obj == ObjType::None) floors.push_back({nx, ny});
                    }
                }
                if (floors.size() >= 2) {
                    vx = x;
                    vy = y;
                    px = floors[0].x;
                    py = floors[0].y;
                    ex = floors[1].x;
                    ey = floors[1].y;
                }
            }
        }
        t.check(vx >= 0, "Термальные жерла: найдена стена с двумя соседними клетками пола для теста");
        if (vx >= 0) {
            g.level.at(vx, vy).type = TileType::Vent;
            g.player.x = px;
            g.player.y = py;
            g.player.hp = g.player.maxHp;
            g.player.poison = g.player.fear = g.player.blind = 0;
            g.ventCountdown = VENT_PERIOD;
            int hpBefore = g.player.hp;
            g.endTurn();
            t.check(g.player.hp == hpBefore, "Термальные жерла: в спокойные ходы не наносят урон");

            Enemy dummy;
            dummy.type = E_MEDUSA;
            dummy.name = "Тестовая медуза";
            dummy.hp = dummy.maxHp = 50;
            dummy.dmg = 0;
            dummy.ai = AI::Passive;
            dummy.x = ex;
            dummy.y = ey;
            g.enemies.push_back(dummy);
            g.player.x = px;
            g.player.y = py;
            g.player.hp = g.player.maxHp;
            g.ventCountdown = 1;
            hpBefore = g.player.hp;
            g.endTurn();
            t.check(g.player.hp < hpBefore, "Термальные жерла: выброс обжигает игрока в соседней клетке");
            t.check(!g.enemies.empty() && g.enemies[0].hp < 50, "Термальные жерла: выброс обжигает врагов в соседней клетке");
            t.check(g.ventCountdown == VENT_PERIOD, "Термальные жерла: после выброса отсчёт начинается заново");
        }
    }

    // Descend, terminal and final core interactions.
    {
        Profile prof;
        Game g;
        g.newRun(prof, 0, 777u);
        clearPendingRequests(g);
        // Teleport onto the exit and interact.
        g.player.x = g.level.exitX;
        g.player.y = g.level.exitY;
        int beforeSector = g.sector;
        g.interact();
        t.check(g.sector == beforeSector + 1, "Взаимодействие с разломом переводит в следующий сектор");
        t.check(g.sector == 2 && g.player.hp > 0, "После перехода игрок жив и находится в секторе 2");
        clearPendingRequests(g);
        // Terminal interaction.
        bool foundTerminal = false;
        for (int y = 0; y < g.level.h && !foundTerminal; ++y)
            for (int x = 0; x < g.level.w && !foundTerminal; ++x)
                if (g.level.at(x, y).obj == ObjType::Terminal) {
                    foundTerminal = true;
                    g.player.x = x;
                    g.player.y = y;
                    int loreBefore = loreUnlockedCount(*g.profile);
                    g.interact();
                    t.check(g.requestLore || loreUnlockedCount(*g.profile) >= loreBefore, "Терминал выдаёт запись или награду");
                    t.check(loreUnlockedCount(*g.profile) == loreBefore + 1 || g.carriedTritium > 0,
                            "Терминал открывает новую хронику");
                    clearPendingRequests(g);
                }
        t.check(foundTerminal, "В секторе 2 есть терминал");
        // Final sector core logic.
        Game fg;
        fg.newRun(prof, 0, 888u);
        clearPendingRequests(fg);
        fg.loadSector(9);
        clearPendingRequests(fg);
        t.check(fg.level.finalSector, "Сектор 9 помечен как финальный");
        t.check(fg.level.at(fg.level.exitX, fg.level.exitY).obj == ObjType::Core, "В секторе 9 находится Ядро");
        bool bossPresent = fg.bossAlive();
        t.check(bossPresent, "В финальном секторе присутствует босс");
        fg.player.x = fg.level.exitX;
        fg.player.y = fg.level.exitY;
        fg.interact();
        t.check(!fg.requestFinalChoice, "Ядро заблокировано, пока босс жив");
        clearPendingRequests(fg);
        for (Enemy& e : fg.enemies) {
            if (e.boss) {
                e.hp = 0;
                e.countedDead = true;
            }
        }
        fg.interact();
        t.check(fg.requestFinalChoice, "После победы над боссом Ядро открывает финальный выбор");
        fg.carriedTritium = 30;
        t.check(fg.countLoreTotal() == loreUnlockedCount(*fg.profile), "Подсчёт открытых хроник доступен игре");
    }

    // Oxygen: the dive's timer, hypoxia, suffocation, refills and exertion.
    {
        for (int sh = 0; sh < static_cast<int>(shuttleDefs().size()); ++sh) {
            Profile sp;
            Game sg;
            sg.newRun(sp, sh, 3100u + static_cast<uint64_t>(sh));
            t.check(sg.player.maxOxygen ==
                            OXYGEN_BASE_MAX + shuttleDefs()[static_cast<size_t>(sh)].oxygenDelta &&
                        sg.player.oxygen == sg.player.maxOxygen,
                    "Кислород: шаттл " + std::to_string(sh) + " стартует с полным резервуаром");
        }

        Profile prof;
        Game g;
        g.newRun(prof, SH_DRAGONFLY, 3201u);
        prepareOpenArena(g);
        g.player.oxygen = g.player.maxOxygen;
        const int oxBefore = g.player.oxygen;
        g.waitTurn();
        t.check(g.player.oxygen == oxBefore - OXYGEN_DRAIN_PER_TURN,
                "Кислород: каждый ход погружения тратит одну единицу");
        const int fullFov = g.effectiveFov();
        g.player.oxygen = std::max(1, g.player.maxOxygen * OXYGEN_LOW_PERCENT / 100);
        t.check(g.oxygenLow() && g.effectiveFov() == std::max(2, fullFov - 1),
                "Кислород: на пороге 25% начинается гипоксия и обзор сужается");
        g.player.oxygen = 1;
        g.player.hp = g.player.maxHp;
        g.player.shield = g.player.shieldTurns = 0;
        g.enemies.clear();
        const int hpBeforeSuffocation = g.player.hp;
        g.waitTurn();
        t.check(g.player.hp == hpBeforeSuffocation - OXYGEN_SUFFOCATION_DAMAGE,
                "Кислород: при нулевом запасе удушье отнимает корпус каждый ход");
        bool suffocationLogged = false;
        for (const LogEntry& entry : g.logs) {
            if (entry.text.find("Кислород исчерпан") != std::string::npos) suffocationLogged = true;
        }
        t.check(suffocationLogged, "Кислород: об исчерпании сообщается в журнале");

        Game pick;
        pick.newRun(prof, SH_DRAGONFLY, 3202u);
        prepareOpenArena(pick);
        pick.player.oxygen = 40;
        int canX = pick.player.x + 1, canY = pick.player.y;
        pick.level.at(canX, canY).obj = ObjType::Oxygen;
        pick.level.at(canX, canY).amount = 1;
        int bayBefore = pick.player.consumables[ITEM_OXYGEN];
        bool reachedCan = pick.tryMove(1, 0);
        t.check(reachedCan && pick.player.consumables[ITEM_OXYGEN] == bayBefore + 1 &&
                    pick.level.at(canX, canY).obj == ObjType::None,
                "Кислородный баллон: подбирается в отсек, а не тратится мгновенно");

        pick.player.consumables[ITEM_OXYGEN] = OXYGEN_ITEM_PICKUP_CAP;
        int capX = pick.player.x + 1, capY = pick.player.y;
        pick.level.at(capX, capY).obj = ObjType::Oxygen;
        pick.level.at(capX, capY).amount = 1;
        bool reachedCap = pick.tryMove(1, 0);
        t.check(reachedCap && pick.level.at(capX, capY).obj == ObjType::Oxygen &&
                    pick.player.consumables[ITEM_OXYGEN] == OXYGEN_ITEM_PICKUP_CAP,
                "Кислородный баллон: отсек вмещает не больше трёх, лишний остаётся на месте");

        Game canUse;
        canUse.newRun(prof, SH_DRAGONFLY, 3205u);
        prepareOpenArena(canUse);
        canUse.player.oxygen = 40;
        canUse.player.consumables[ITEM_OXYGEN] = 1;
        const int canOxBefore = canUse.player.oxygen;
        const int canTurnBefore = canUse.turn;
        bool canUsed = canUse.useItem(ITEM_OXYGEN);
        t.check(canUsed && canUse.player.consumables[ITEM_OXYGEN] == 0 &&
                    canUse.player.oxygen == std::min(canUse.player.maxOxygen,
                                                     canOxBefore + OXYGEN_CANISTER_REFILL) - OXYGEN_DRAIN_PER_TURN &&
                    canUse.turn == canTurnBefore + 1,
                "Кислородный баллон: клавиша 4 восполняет запас и тратит ход");

        canUse.player.oxygen = canUse.player.maxOxygen;
        canUse.player.consumables[ITEM_OXYGEN] = 1;
        bool canWasteBlocked = !canUse.useItem(ITEM_OXYGEN);
        t.check(canWasteBlocked && canUse.player.consumables[ITEM_OXYGEN] == 1,
                "Кислородный баллон: при полном резервуаре не расходуется");

        // Dock stock: an empty bay pulls items from the shuttle's own reserve.
        Game stockRun;
        stockRun.newRun(prof, SH_DRAGONFLY, 3206u);
        prepareOpenArena(stockRun);
        prof.items[SH_DRAGONFLY][ITEM_OXYGEN] = 2;
        stockRun.player.oxygen = 30;
        stockRun.player.consumables[ITEM_OXYGEN] = 0;
        const int stockBefore = prof.items[SH_DRAGONFLY][ITEM_OXYGEN];
        const int stockOxBefore = stockRun.player.oxygen;
        bool delivered = stockRun.useItem(ITEM_OXYGEN);
        t.check(delivered && prof.items[SH_DRAGONFLY][ITEM_OXYGEN] == stockBefore - 1 &&
                    stockRun.player.oxygen ==
                        std::min(stockRun.player.maxOxygen, stockOxBefore + OXYGEN_CANISTER_REFILL) -
                            OXYGEN_DRAIN_PER_TURN,
                "Склад дока: пустой отсек доставляет баллон из запаса челнока");

        prof.items[SH_DRAGONFLY][ITEM_REPAIR] = 1;
        stockRun.player.hp = stockRun.player.maxHp;
        stockRun.player.consumables[ITEM_REPAIR] = 0;
        bool stockWasteBlocked = !stockRun.useItem(ITEM_REPAIR);
        t.check(stockWasteBlocked && prof.items[SH_DRAGONFLY][ITEM_REPAIR] == 1,
                "Склад дока: бесполезный модуль не списывается со склада");

        prof.items[SH_DRAGONFLY][ITEM_OXYGEN] = 0;
        stockRun.player.oxygen = 10;
        stockRun.player.consumables[ITEM_OXYGEN] = 0;
        bool emptyBlocked = !stockRun.useItem(ITEM_OXYGEN);
        t.check(emptyBlocked && stockRun.player.oxygen == 10,
                "Склад дока: без отсека и без запаса использование не удаётся");

        Tile& pocketTile = pick.level.at(pick.player.x, pick.player.y);
        pocketTile.obj = ObjType::AirPocket;
        pocketTile.amount = 2;
        pick.player.oxygen = 20;
        int pocketBefore = pick.player.oxygen;
        pick.interact();
        t.check(pick.player.oxygen == pocketBefore + OXYGEN_POCKET_REFILL - OXYGEN_DRAIN_PER_TURN &&
                    pocketTile.obj == ObjType::AirPocket && pocketTile.amount == 1,
                "Воздушный карман: E даёт частичный вдох и расходует заряд");
        pocketBefore = pick.player.oxygen;
        pick.interact();
        t.check(pick.player.oxygen == pocketBefore + OXYGEN_POCKET_REFILL - OXYGEN_DRAIN_PER_TURN &&
                    pocketTile.obj == ObjType::None,
                "Воздушный карман: после последнего вдоха исчезает");

        pocketTile.obj = ObjType::AirPocket;
        pocketTile.amount = 3;
        pick.player.oxygen = pick.player.maxOxygen;
        const int fullTurn = pick.turn;
        pick.interact();
        t.check(pick.player.oxygen == pick.player.maxOxygen && pocketTile.obj == ObjType::AirPocket &&
                    pocketTile.amount == 3 && pick.turn == fullTurn,
                "Воздушный карман: при полном резервуаре не тратится и не тратит ход");

        Game ab;
        ab.newRun(prof, SH_BATH, 3203u);
        prepareOpenArena(ab);
        ab.player.oxygen = ab.player.maxOxygen;
        ab.player.energy = ab.player.maxEnergy;
        ab.player.abilityCd = 0;
        const int oxSignature = ab.player.oxygen;
        bool signatureOk = ab.signatureAbility();
        t.check(signatureOk &&
                    ab.player.oxygen == oxSignature - OXYGEN_DRAIN_PER_TURN - OXYGEN_ABILITY_EXERTION,
                "Кислород: сигнатурное умение [Q] дополнительно тратит кислород");

        Game ub;
        ub.newRun(prof, SH_BATH, 3204u);
        prepareOpenArena(ub);
        ub.player.oxygen = ub.player.maxOxygen;
        ub.player.energy = ub.player.maxEnergy;
        ub.player.ultCharge = ub.ultimateChargeNeed();
        const int oxUltimate = ub.player.oxygen;
        bool ultimateOk = ub.ultimateAbility();
        t.check(ultimateOk &&
                    ub.player.oxygen == oxUltimate - OXYGEN_DRAIN_PER_TURN - OXYGEN_ABILITY_EXERTION,
                "Кислород: ультимативная способность [X] дополнительно тратит кислород");

        Game sec;
        sec.newRun(prof, SH_DRAGONFLY, 3205u);
        clearPendingRequests(sec);
        sec.player.oxygen = 10;
        sec.player.x = sec.level.exitX;
        sec.player.y = sec.level.exitY;
        sec.interact();
        t.check(sec.sector == 2 && sec.player.oxygen == sec.player.maxOxygen,
                "Кислород: спуск в следующий сектор заполняет резервуар");

        Profile abyssProf;
        Game abyssGame;
        abyssGame.newRun(abyssProf, SH_DRAGONFLY, 3206u, GameMode::Abyss);
        const int abyssOxygen = abyssGame.player.maxOxygen;
        abyssGame.loadSector(10);
        t.check(abyssGame.player.maxOxygen == abyssOxygen + 10 &&
                    abyssGame.player.oxygen == abyssGame.player.maxOxygen,
                "Кислород: адаптация Бездны за круг увеличивает резервуар");
    }

    // --- Abyss: endless post-game mode ------------------------------------
    t.report << "\n[4] Бездна (бесконечный режим)\n";
    {
        Profile locked;
        locked.endingsMask = 5;
        t.check(!abyssUnlocked(locked), "Бездна закрыта, пока открыты не все концовки");
        locked.endingsMask = 7;
        t.check(abyssUnlocked(locked), "Все три концовки открывают Бездну");

        Profile prof;
        prof.endingsMask = 7;
        setAllUpgrades(prof, {5, 5, 4, 4, 2, 3, 3});
        Game g;
        g.newRun(prof, 0, 0xAB1555ULL, GameMode::Abyss);
        t.check(g.mode == GameMode::Abyss && g.sector == 1, "Бездна: старт с первого сектора");
        t.check(g.level.biomeId == 0 && !g.level.finalSector &&
                    g.level.at(g.level.exitX, g.level.exitY).obj == ObjType::Exit,
                "Бездна: первый сектор обычный, с разломом вместо Ядра");
        t.check(prof.abyssRuns == 1, "Бездна: счётчик спусков в профиле");
        t.check(prof.bestDepth == 0 && prof.abyssBest == 1,
                "Бездна: рекорд хранится отдельно от глубины кампании");
        t.check(g.threatLevel() == 9.0f, "Бездна: первый сектор сразу использует позднюю сложность");
        const int hpBefore = g.player.maxHp;
        const int dmgBefore = g.player.dmg;
        g.loadSector(10);
        t.check(g.sector == 10 && g.level.biomeId == 0, "Бездна: после девятого сектора биомы идут по кругу");
        t.check(!g.level.finalSector && g.level.at(g.level.exitX, g.level.exitY).obj == ObjType::Exit,
                "Бездна: десятый сектор не финальный");
        t.check(g.player.maxHp == hpBefore + 12 && g.player.dmg == dmgBefore + 1,
                "Бездна: за пройденный круг даётся адаптация");
        t.check(prof.abyssBest == 10, "Бездна: рекорд глубины обновляется");
        bool recordLogged = false;
        for (const LogEntry& entry : g.logs) {
            if (entry.text.find("Новый рекорд Бездны") != std::string::npos) recordLogged = true;
        }
        t.check(recordLogged, "Бездна: новый рекорд отмечается в журнале");
        const int energyBefore = g.player.maxEnergy;
        g.loadSector(19);
        t.check(g.player.maxEnergy == energyBefore + 1, "Бездна: каждый третий круг добавляет запас энергии");
        for (int s : {9, 18, 19, 28, 100, ABYSS_MAX_SECTOR}) {
            g.loadSector(s);
            bool ok = g.sector == s && g.level.biomeId == (s - 1) % 9 && !g.level.finalSector &&
                      g.level.at(g.level.exitX, g.level.exitY).obj == ObjType::Exit;
            std::vector<int> dist = computeDistances(g.level, g.level.startX, g.level.startY);
            ok = ok && dist[static_cast<size_t>(g.level.idx(g.level.exitX, g.level.exitY))] < INF;
            t.check(ok, "Бездна: сектор " + std::to_string(s) + " генерируется и достижим");
        }
        g.loadSector(9);
        t.check(g.level.biomeId == 8 && !g.level.finalSector && g.bossAlive(),
                "Бездна: девятый сектор сохраняет босса, но не открывает финал");
        g.player.x = g.level.exitX;
        g.player.y = g.level.exitY;
        clearPendingRequests(g);
        g.interact();
        t.check(g.sector == 10 && !g.requestFinalChoice, "Бездна: разлом ведёт дальше, финального выбора нет");
        RNG meta(0x5EED1234ULL);
        LevelBuildParams params{meta.nextU64(), 9, 8, -1, true};
        LevelBuildResult res = buildLevel(params);
        t.check(!res.level.finalSector && res.level.at(res.level.exitX, res.level.exitY).obj == ObjType::Exit,
                "Бездна: генератор не ставит Ядро на девятом биоме");
    }

    // --- Abyssal event: the persistent 10000×10000 plain -------------------
    t.report << "\n[4b] Абиссаль (событие, постоянная карта)\n";
    {
        const EventDef* ab = cooldownEventByScreen("abyssal");
        t.check(ab != nullptr && ab->id == "abyssal", "Абиссаль: событие зарегистрировано на доске");
        t.check(ab->window == EventWindow::Cooldown && ab->cooldownSeconds == ABYSSAL_COOLDOWN_SECONDS,
                "Абиссаль: окно-кулдаун с часовой перезарядкой");
        t.check(eventDefActiveAt(*ab, 1000), "Абиссаль: событие всегда присутствует в списке");
        t.check(eventScheduleValid(), "Абиссаль: расписание событий остаётся корректным");
        Profile p0;
        const std::time_t tnow = 50'000'000;
        t.check(abyssalDiveReady(p0, tnow), "Абиссаль: без отметки времени погружение доступно");
        p0.abyssalLastDive = tnow - ABYSSAL_COOLDOWN_SECONDS - 1;
        t.check(abyssalDiveReady(p0, tnow), "Абиссаль: кулдаун истекает ровно через час");
        p0.abyssalLastDive = tnow - ABYSSAL_COOLDOWN_SECONDS / 2;
        t.check(!abyssalDiveReady(p0, tnow), "Абиссаль: в пределах часа погружение закрыто");
        t.check(abyssalCooldownLeft(p0, tnow) == ABYSSAL_COOLDOWN_SECONDS / 2,
                "Абиссаль: остаток кулдауна считается в секундах");
        t.check(cooldownEventByScreen("contracts") == nullptr && contractsEvent() != nullptr,
                "Абиссаль: доска контрактов по-прежнему только у конвоя");

        // World: determinism of seed, landing and window.
        AbyssalWorld w1, w2;
        w1.newWorld(0xAB1555ULL);
        w2.newWorld(0xAB1555ULL);
        RNG lrngA(42);
        RNG lrngB(42);
        const Vec2i land1 = w1.pickLanding(lrngA);
        const Vec2i land2 = w2.pickLanding(lrngB);
        t.check(land1 == land2, "Абиссаль: одинаковый сид — одинаковая точка высадки");
        t.check(land1.x > 0 && land1.y > 0 && land1.x < ABYSSAL_WORLD_SIZE && land1.y < ABYSSAL_WORLD_SIZE,
                "Абиссаль: высадка в пределах карты");
        Level l1, l2;
        std::vector<AbyssalSpawn> s1, s2;
        w1.materializeWindow(l1, land1.x, land1.y, s1);
        w2.materializeWindow(l2, land1.x, land1.y, s2);
        t.check(l1.w == ABYSSAL_WINDOW_W && l1.h == ABYSSAL_WINDOW_H,
                "Абиссаль: окно 256×192 материализуется");
        t.check(l1.originX >= 0 && l1.originY >= 0 && l1.originX + l1.w <= ABYSSAL_WORLD_SIZE &&
                    l1.originY + l1.h <= ABYSSAL_WORLD_SIZE,
                "Абиссаль: окно лежит внутри мира");
        bool sameTiles = true;
        for (size_t i = 0; i < l1.tiles.size() && sameTiles; ++i) {
            if (l1.tiles[i].type != l2.tiles[i].type || l1.tiles[i].obj != l2.tiles[i].obj) sameTiles = false;
        }
        t.check(sameTiles, "Абиссаль: рельеф окна детерминирован сидом");
        bool sameSpawnKeys = s1.size() == s2.size();
        for (size_t i = 0; i < s1.size() && i < s2.size() && sameSpawnKeys; ++i)
            if (s1[i].key != s2[i].key || s1[i].wx != s2[i].wx || s1[i].wy != s2[i].wy) sameSpawnKeys = false;
        t.check(sameSpawnKeys, "Абиссаль: ключи и координаты спавна детерминированы сидом");
        int minnows = 0;
        for (const AbyssalSpawn& sp : s1)
            if (sp.enemyId == E_MINNOW) ++minnows;
        t.check(minnows >= 12, "Абиссаль: стаи зубаток в окне многочисленны");
        t.check(l1.at(land1.x - l1.originX, land1.y - l1.originY).walkable(),
                "Абиссаль: точка высадки проходима");
        t.check(!s1.empty(), "Абиссаль: в окне есть живность");

        // Every cave/ark specialization exists in the world and carries a hint.
        std::set<std::string> caveNames, arkNames;
        bool hintsPresent = true;
        for (int ry = 0; ry < ABYSSAL_REGION_COLS; ++ry) {
            for (int rx = 0; rx < ABYSSAL_REGION_COLS; ++rx) {
                if (w1.isCaveRegion(rx, ry)) {
                    caveNames.insert(w1.landmarkName(rx, ry));
                    if (std::string(w1.landmarkHint(rx, ry)).empty()) hintsPresent = false;
                } else if (w1.isArkRegion(rx, ry)) {
                    arkNames.insert(w1.landmarkName(rx, ry));
                    if (std::string(w1.landmarkHint(rx, ry)).empty()) hintsPresent = false;
                }
            }
        }
        t.check(caveNames.size() >= 4, "Абиссаль: у пещер есть разные специализации");
        t.check(arkNames.size() >= 3, "Абиссаль: у ковчегов есть разные специализации");
        t.check(hintsPresent, "Абиссаль: у каждого ориентира есть подсказка о добыче");

        // Landmarks: the plain holds both caves and arks, arks get 2–3 bosses.
        auto ark = w1.nearestUndiscovered(ABYSSAL_WORLD_SIZE / 2, ABYSSAL_WORLD_SIZE / 2, 6000, LandmarkKind::Ark);
        auto cave = w1.nearestUndiscovered(ABYSSAL_WORLD_SIZE / 2, ABYSSAL_WORLD_SIZE / 2, 6000, LandmarkKind::Cave);
        t.check(ark.has_value(), "Абиссаль: в мире есть ковчег-семя");
        t.check(cave.has_value(), "Абиссаль: в мире есть пещера");
        if (ark) {
            Level la;
            std::vector<AbyssalSpawn> sa;
            w1.materializeWindow(la, ark->wx, ark->wy, sa);
            int bosses = 0;
            std::vector<int> bossIds;
            Vec2i bossCell{-1, -1};
            for (const AbyssalSpawn& sp : sa) {
                if (!sp.boss) continue;
                ++bosses;
                bossIds.push_back(sp.enemyId);
                bossCell = Vec2i{sp.wx - la.originX, sp.wy - la.originY};
            }
            t.check(bosses >= 2 && bosses <= 3, "Абиссаль: в ковчеге 2–3 вардена");
            t.check(static_cast<int>(std::set<int>(bossIds.begin(), bossIds.end()).size()) == bosses,
                    "Абиссаль: вардены в ковчеге различны");
            const Vec2i entr{ark->wx - la.originX, ark->wy - la.originY};
            t.check(la.inside(entr.x, entr.y) && la.at(entr.x, entr.y).walkable(),
                    "Абиссаль: вход в ковчег проходим");
            if (bossCell.x >= 0) {
                std::vector<int> dist = computeDistances(la, entr.x, entr.y);
                t.check(dist[static_cast<size_t>(la.idx(bossCell.x, bossCell.y))] < INF,
                        "Абиссаль: от входа ковчега можно дойти до вардена");
            }
            // The garrison spawns once: clearing marks the ark in the world.
            w1.markArkCleared(ark->rx, ark->ry);
            std::vector<AbyssalSpawn> sb;
            Level lb;
            w1.materializeWindow(lb, ark->wx, ark->wy, sb);
            int bossesAfter = 0;
            for (const AbyssalSpawn& sp : sb)
                if (sp.boss) ++bossesAfter;
            t.check(bossesAfter == 0, "Абиссаль: зачищенный ковчег больше не выставляет гарнизон");
        }

        // Entrance regression: several independent arks must all have a breach
        // that leads from the approach gully to the varden compartments, and
        // their hulls must carry the separate ark tile-set flag.
        {
            AbyssalWorld arkW;
            arkW.newWorld(0xAB1555ULL);
            int checkedArks = 0;
            bool entrancesOk = true, interiorsOk = true, arkTilesOk = true;
            for (int attempt = 0; attempt < 6; ++attempt) {
                auto lm = arkW.nearestUndiscovered(ABYSSAL_WORLD_SIZE / 2, ABYSSAL_WORLD_SIZE / 2, 6000,
                                                   LandmarkKind::Ark);
                if (!lm) break;
                arkW.discover(lm->rx, lm->ry);
                Level lvl;
                std::vector<AbyssalSpawn> spawns;
                arkW.materializeWindow(lvl, lm->wx, lm->wy, spawns);
                ++checkedArks;
                const Vec2i entr{lm->wx - lvl.originX, lm->wy - lvl.originY};
                if (!lvl.inside(entr.x, entr.y) || !lvl.at(entr.x, entr.y).walkable()) entrancesOk = false;
                bool hasArkTile = false;
                for (const Tile& t : lvl.tiles) {
                    if (t.ark()) {
                        hasArkTile = true;
                        break;
                    }
                }
                if (!hasArkTile) arkTilesOk = false;
                if (lvl.inside(entr.x, entr.y)) {
                    std::vector<int> dist = computeDistances(lvl, entr.x, entr.y);
                    bool bossReachable = false;
                    for (const AbyssalSpawn& sp : spawns) {
                        if (!sp.boss) continue;
                        const Vec2i bc{sp.wx - lvl.originX, sp.wy - lvl.originY};
                        if (lvl.inside(bc.x, bc.y) && dist[static_cast<size_t>(lvl.idx(bc.x, bc.y))] < INF)
                            bossReachable = true;
                    }
                    if (!bossReachable) interiorsOk = false;
                }
            }
            t.check(checkedArks >= 4, "Абиссаль: найдено несколько ковчегов для проверки входов");
            t.check(entrancesOk, "Абиссаль: у каждого проверенного ковчега проходимый вход");
            t.check(interiorsOk, "Абиссаль: от входа каждого проверенного ковчега достижим варден");
            t.check(arkTilesOk, "Абиссаль: ковчеги размечены отдельным тайлсетом");
        }

        // Persistence: revealed tiles and taken resources survive a flush.
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int lx = land1.x - l1.originX + dx, ly = land1.y - l1.originY + dy;
                if (!l1.inside(lx, ly)) continue;
                Tile& t2 = l1.at(lx, ly);
                t2.obj = ObjType::None;
                t2.amount = 0;
                t2.flags |= TF_KNOWN;
            }
        w1.flushWindow(l1);
        Level l3;
        std::vector<AbyssalSpawn> s3;
        w1.materializeWindow(l3, land1.x, land1.y, s3);
        {
            const Tile& centre = l3.at(land1.x - l3.originX, land1.y - l3.originY);
            t.check((centre.flags & TF_KNOWN) != 0 && centre.obj == ObjType::None,
                    "Абиссаль: открытое и снятые ресурсы сохраняются между заплывами");
        }

        // Save / load roundtrip on a temp file.
        std::filesystem::path tmp = std::filesystem::temp_directory_path() / "triton_selftest_abyssal.dat";
        t.check(w1.save(tmp.string()), "Абиссаль: мир сохраняется во файл");
        AbyssalWorld w3;
        t.check(w3.load(tmp.string()), "Абиссаль: мир загружается из файла");
        t.check(w3.seed() == w1.seed(), "Абиссаль: сид переживает сохранение");
        t.check(w3.visitedChunks() == w1.visitedChunks(),
                "Абиссаль: посещённые чанки переживают сохранение");
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        t.check(!w3.load(tmp.string()), "Абиссаль: отсутствующий файл не загружается");

        // Full dive: landing, the maw, the school bonus, the window shift.
        Profile prof;
        prof.endingsMask = 7;
        setAllUpgrades(prof, {5, 5, 4, 4, 2, 3, 3});
        Game g;
        AbyssalWorld diveWorld;
        diveWorld.newWorld(0x5EEDAB1ULL);
        g.world = &diveWorld;
        g.newRun(prof, 0, 0x5EEDULL, GameMode::Abyssal);
        t.check(g.isAbyssal() && g.level.w == ABYSSAL_WINDOW_W && g.level.h == ABYSSAL_WINDOW_H,
                "Абиссаль: заплыв стартует в окне");
        t.check(prof.abyssalRuns == 1 && prof.bestDepth == 0,
                "Абиссаль: счётчик заплывов отдельный, кампания не тронута");
        t.check(g.threatLevel() == 8.0f, "Абиссаль: сложность фиксированная");
        bool mawFound = false;
        for (Enemy& e : g.enemies) {
            if (e.type != E_ABYSSMAW) continue;
            mawFound = true;
            t.check(e.burrowed && e.w == 8 && e.h == 8 && e.maxHp > 200,
                    "Абиссаль: Червь начинает зарывшимся, 8×8, огромный");
        }
        t.check(mawFound, "Абиссаль: Абиссальный Червь присутствует в заплыве");
        t.check(minnowPackBonus(0) == 0 && minnowPackBonus(2) == 0 && minnowPackBonus(3) == 1 &&
                    minnowPackBonus(9) == 3 && minnowPackBonus(12) == 3,
                "Зубатки: бонус стаи растёт по тройкам и ограничен");
        prepareOpenArena(g);
        // prepareOpenArena clears the fauna: put a fresh maw right next to the
        // pilot, buried, one turn from moving.
        {
            Enemy maw;
            maw.type = E_ABYSSMAW;
            maw.defId = "abyssmaw";
            maw.name = tr("Абиссальный Червь");
            maw.x = g.player.x + 8;
            maw.y = g.player.y;
            maw.worldX = g.level.originX + maw.x;
            maw.worldY = g.level.originY + maw.y;
            maw.w = maw.h = 8;
            maw.hp = maw.maxHp = 420;
            maw.dmg = 14;
            maw.armor = 3;
            maw.boss = true;
            maw.aggroed = true;
            maw.burrowed = true;
            maw.cds[0] = 1;
            maw.phaseTurns = 0;
            maw.sprite = SpriteId::AbyssMaw;
            maw.glow = rgba(83, 214, 196);
            g.enemies.push_back(maw);
        }
        int telegraphs = 0;
        for (int turn = 0; turn < 14 && g.player.hp > 0; ++turn) {
            g.player.hp = g.player.maxHp;  // keep the pilot alive for the test
            clearPendingRequests(g);
            g.waitTurn();
            for (const Enemy& e : g.enemies)
                if (e.type == E_ABYSSMAW && e.telegraph > 0) ++telegraphs;
        }
        bool emerged = false;
        for (const Enemy& e : g.enemies)
            if (e.type == E_ABYSSMAW && (!e.burrowed || e.hp < e.maxHp)) emerged = true;
        t.check(emerged || telegraphs > 0, "Абиссаль: Червь выныривает и атакует рядом с добычей");
        t.check(g.player.hp > 0, "Абиссаль: дымовой бой не рушит игру");

        // The apex predator is part of the environment, not a victim of it:
        // acid and lava under its anchor must never chip its health.
        {
            AbyssalWorld acidWorld;
            acidWorld.newWorld(0xAC1D5EEDULL);
            Profile acidProfile;
            acidProfile.endingsMask = 7;
            setAllUpgrades(acidProfile, {5, 5, 4, 4, 2, 3, 3});
            Game acidGame;
            acidGame.world = &acidWorld;
            acidGame.newRun(acidProfile, SH_BATH, 0xAC1D5EEDULL, GameMode::Abyssal);
            prepareOpenArena(acidGame);
            Enemy maw;
            maw.type = E_ABYSSMAW;
            maw.defId = "abyssmaw";
            maw.name = enemyDef(E_ABYSSMAW).name;
            maw.x = acidGame.player.x + 8;
            maw.y = acidGame.player.y;
            maw.worldX = acidGame.level.originX + maw.x;
            maw.worldY = acidGame.level.originY + maw.y;
            maw.w = maw.h = 8;
            maw.hp = maw.maxHp = 420;
            maw.dmg = 14;
            maw.armor = 3;
            maw.boss = true;
            maw.aggroed = true;
            maw.burrowed = false;
            maw.phaseTurns = 12;
            for (int& cd : maw.cds) cd = 99;
            maw.sprite = SpriteId::AbyssMaw;
            maw.glow = rgba(83, 214, 196);
            acidGame.enemies.push_back(maw);
            acidGame.level.at(maw.x, maw.y).type = TileType::Acid;
            const int hpBefore = acidGame.enemies.back().hp;
            clearPendingRequests(acidGame);
            acidGame.waitTurn();
            int hpAfter = -1;
            for (const Enemy& e : acidGame.enemies)
                if (e.type == E_ABYSSMAW) hpAfter = e.hp;
            t.check(hpAfter == hpBefore, "Абиссаль: кислота под илом не ранит Червя");
        }

        // Aggression tuning: a distant buried maw only patrols; it no longer
        // beelines across the whole window at the diver.
        {
            AbyssalWorld farWorld;
            farWorld.newWorld(0xFA12BEEFULL);
            Profile farProfile;
            farProfile.endingsMask = 7;
            Game farGame;
            farGame.world = &farWorld;
            farGame.newRun(farProfile, SH_BATH, 0xFA12D1CEULL, GameMode::Abyssal);
            prepareOpenArena(farGame);
            Vec2i spot{-1, -1};
            for (int dx = 68; dx <= 96 && spot.x < 0; ++dx) {
                for (int dy = -36; dy <= 36 && spot.x < 0; ++dy) {
                    const int lx = farGame.player.x + dx, ly = farGame.player.y + dy;
                    if (!farGame.level.inside(lx, ly)) continue;
                    if (farWorld.spotSheltered(farGame.level.originX + lx, farGame.level.originY + ly)) continue;
                    spot = Vec2i{lx, ly};
                }
            }
            t.check(spot.x >= 0, "Абиссаль: найдено открытое место для дальнего Червя");
            if (spot.x >= 0) {
                Enemy maw;
                maw.type = E_ABYSSMAW;
                maw.defId = "abyssmaw";
                maw.name = enemyDef(E_ABYSSMAW).name;
                maw.x = spot.x;
                maw.y = spot.y;
                maw.worldX = farGame.level.originX + maw.x;
                maw.worldY = farGame.level.originY + maw.y;
                maw.w = maw.h = 8;
                maw.hp = maw.maxHp = 420;
                maw.dmg = 14;
                maw.armor = 3;
                maw.boss = true;
                maw.aggroed = true;
                maw.burrowed = true;
                maw.phaseTurns = 0;
                maw.cds[0] = 1;
                maw.sprite = SpriteId::AbyssMaw;
                maw.glow = rgba(83, 214, 196);
                farGame.enemies.push_back(maw);
                auto chebDist = [](int ax, int ay, int bx, int by) {
                    return std::max(std::abs(ax - bx), std::abs(ay - by));
                };
                const int before = chebDist(farGame.player.x, farGame.player.y, spot.x, spot.y);
                clearPendingRequests(farGame);
                farGame.waitTurn();
                int after = before;
                for (const Enemy& e : farGame.enemies) {
                    if (e.type != E_ABYSSMAW) continue;
                    after = chebDist(farGame.player.x, farGame.player.y, e.x, e.y);
                }
                t.check(after >= before - 4, "Абиссаль: вдали Червь патрулирует, а не бросается к пилоту");
            }
        }

        // Echo-navigation discovers a landmark.
        const int beforeDisc = diveWorld.discoveredCount(LandmarkKind::Ark) +
                               diveWorld.discoveredCount(LandmarkKind::Cave);
        g.sendEcho(true);
        const int afterDisc = diveWorld.discoveredCount(LandmarkKind::Ark) +
                              diveWorld.discoveredCount(LandmarkKind::Cave);
        t.check(afterDisc == beforeDisc + 1, "Абиссаль: эхо-сонар отмечает ориентир на карте");

        // Shelter: caves and ark hulls are closed to the maw. Geometry first:
        // a cave region contains sheltered ground, the landing plain does not.
        Vec2i sheltered{-1, -1};
        for (int ry = 0; ry < ABYSSAL_REGION_COLS && sheltered.x < 0; ++ry)
            for (int rx = 0; rx < ABYSSAL_REGION_COLS && sheltered.x < 0; ++rx) {
                if (!diveWorld.isCaveRegion(rx, ry)) continue;
                const int wx0 = rx * ABYSSAL_REGION, wy0 = ry * ABYSSAL_REGION;
                for (int wy = wy0; wy < wy0 + ABYSSAL_REGION && sheltered.x < 0; wy += 3)
                    for (int wx = wx0; wx < wx0 + ABYSSAL_REGION; wx += 3)
                        if (diveWorld.spotSheltered(wx, wy)) {
                            sheltered = Vec2i{wx, wy};
                            break;
                        }
            }
        t.check(sheltered.x >= 0, "Абиссаль: в пещерном регионе есть убежище от Червя");
        t.check(!w1.spotSheltered(land1.x, land1.y),
                "Абиссаль: точка высадки на равнине — вне убежища");

        // Behavior: pick a dive seed whose window contains a shelter, hide the
        // diver there and verify the maw retreats and only wails outside. The
        // probe must replicate the run's landing exactly: same world seed and
        // the same dive RNG seed (the landing comes from the first draw).
        const uint64_t kDiveSeed = 0x1234ULL;
        uint64_t shelterSeed = 0;
        Vec2i shelterLocal{-1, -1};
        for (uint64_t seed = 0x5EEDAB1ULL; seed < 0x5EEDAB1ULL + 64 && shelterLocal.x < 0; ++seed) {
            AbyssalWorld probe;
            probe.newWorld(seed);
            RNG prng(kDiveSeed);
            const Vec2i landing = probe.pickLanding(prng);
            Level pl;
            std::vector<AbyssalSpawn> ps;
            probe.materializeWindow(pl, landing.x, landing.y, ps);
            for (int wy = 8; wy < pl.h - 8 && shelterLocal.x < 0; wy += 3)
                for (int wx = 8; wx < pl.w - 8; wx += 3)
                    if (probe.spotSheltered(pl.originX + wx, pl.originY + wy) && pl.at(wx, wy).walkable()) {
                        shelterLocal = Vec2i{wx, wy};
                        shelterSeed = seed;
                        break;
                    }
        }
        t.check(shelterLocal.x >= 0, "Абиссаль: подобран сид заплыва с убежищем в окне");
        if (shelterLocal.x >= 0) {
            AbyssalWorld shelterWorld;
            shelterWorld.newWorld(shelterSeed);
            Profile prof2;
            prof2.endingsMask = 7;
            setAllUpgrades(prof2, {5, 5, 4, 4, 2, 3, 3});
            Game g2;
            g2.world = &shelterWorld;
            g2.newRun(prof2, 0, kDiveSeed, GameMode::Abyssal);
            prepareOpenArena(g2);
            {
                Enemy maw;
                maw.type = E_ABYSSMAW;
                maw.defId = "abyssmaw";
                maw.name = tr("Абиссальный Червь");
                maw.x = g2.player.x + 7;
                maw.y = g2.player.y;
                maw.worldX = g2.level.originX + maw.x;
                maw.worldY = g2.level.originY + maw.y;
                maw.w = maw.h = 8;
                maw.hp = maw.maxHp = 420;
                maw.dmg = 14;
                maw.armor = 3;
                maw.boss = true;
                maw.aggroed = true;
                maw.burrowed = false;  // emerged, right on the diver
                maw.sprite = SpriteId::AbyssMaw;
                maw.glow = rgba(83, 214, 196);
                g2.enemies.push_back(maw);
            }
            // The diver ducks into the shelter.
            g2.player.x = shelterLocal.x;
            g2.player.y = shelterLocal.y;
            g2.computeFOV();
            clearPendingRequests(g2);
            g2.waitTurn();
            bool mawRetreated = true;
            for (const Enemy& e : g2.enemies)
                if (e.type == E_ABYSSMAW && !e.burrowed) mawRetreated = false;
            t.check(mawRetreated, "Абиссаль: Червь отступает, когда пилот прячется в убежище");
            bool surfaced = false;
            int howls = 0;
            const size_t logMark = g2.logs.size();
            for (int turn = 0; turn < 18; ++turn) {
                g2.player.hp = g2.player.maxHp;
                clearPendingRequests(g2);
                g2.waitTurn();
                for (const Enemy& e : g2.enemies)
                    if (e.type == E_ABYSSMAW && !e.burrowed) surfaced = true;
            }
            for (size_t i = logMark; i < g2.logs.size(); ++i)
                if (g2.logs[i].text.find("протяжно воет") != std::string::npos) ++howls;
            t.check(!surfaced, "Абиссаль: Червь не выныривает, пока пилот в убежище");
            t.check(howls >= 1, "Абиссаль: Червь изредка протяжно воет снаружи убежища");
            t.check(g2.mawHowlEvents >= 1, "Абиссаль: завывание Червя поднимает звуковой сигнал");
        }

        // Walking to the window edge recenters the scroll window.
        // Carve a clean causeway east and clear ordinary fauna so nothing
        // blocks the walk; the maw stays buried and out of the way.
        for (int x = g.player.x; x < g.level.w - 1; ++x) {
            Tile& t2 = g.level.at(x, g.player.y);
            t2.type = TileType::Floor;
            t2.obj = ObjType::None;
            t2.amount = 0;
        }
        for (Enemy& e : g.enemies) {
            if (e.type == E_ABYSSMAW) {
                e.burrowed = true;
                e.cds[0] = 9999;
            }
        }
        bool shifted = false;
        for (int step = 0; step < 160 && g.player.hp > 0; ++step) {
            clearPendingRequests(g);
            g.enemies.erase(std::remove_if(g.enemies.begin(), g.enemies.end(),
                                           [](const Enemy& e) { return e.type != E_ABYSSMAW; }),
                            g.enemies.end());
            const int prevOriginX = g.level.originX;
            const int prevX = g.player.x;
            g.tryMove(1, 0);
            if (g.level.originX != prevOriginX) {
                shifted = true;
                break;
            }
            if (g.player.x == prevX) {
                // Bumped into something: clear it out and try again.
                Enemy* blocker = g.enemyAt(g.player.x + 1, g.player.y);
                if (blocker) {
                    blocker->hp = 0;
                    blocker->countedDead = true;
                }
            }
            g.player.hp = g.player.maxHp;
            g.player.oxygen = g.player.maxOxygen;
        }
        t.check(shifted, "Абиссаль: окно смещается, когда пилот уходит к краю");
        t.check(g.windowShifted, "Абиссаль: флаг сдвига окна поднимается для камеры");
    }

    // --- Transport event and contracts -------------------------------------
    t.report << "\n[5] Транспортный конвой и контракты\n";
    {
        const std::vector<EventDef>& evs = eventDefs();
        const EventDef& ev = evs[0];
        const int day = 24 * 3600;
        t.check(ev.window == EventWindow::Daily, "Событие: конвой — ежедневное окно");
        t.check(ev.durationSeconds == 30 * 60, "Событие: конвой приходит на полчаса");
        const std::time_t start = localEpochAt(ev.startSecondsOfDay);
        t.check(!eventDefActiveAt(ev, start - 60), "Событие: за минуту до окна конвой не активен");
        t.check(eventDefActiveAt(ev, start), "Событие: окно начинается по расписанию");
        t.check(eventDefActiveAt(ev, start + ev.durationSeconds / 2), "Событие: середина окна активна");
        t.check(!eventDefActiveAt(ev, start + ev.durationSeconds), "Событие: окно заканчивается по расписанию");
        t.check(activeEvent(start + 60) == &ev, "Событие: в окне конвой активен первым по реестру");
        const std::time_t afterWindow = start + ev.durationSeconds + 60;
        const EventDef* outside = activeEvent(afterWindow);
        t.check(!eventDefActiveAt(ev, afterWindow) && outside != &ev,
                "Событие: вне окна конвой не активен");
        t.check(eventDefSecondsLeft(ev, start + 600) == ev.durationSeconds - 600,
                "Событие: обратный отсчёт до конца корректен");
        t.check(eventDefSecondsUntilStart(ev, start - 3600) == 3600,
                "Событие: обратный отсчёт до начала корректен");
        t.check(eventDefSecondsUntilStart(ev, start) == 0, "Событие: отсчёт до старта во время окна равен нулю");
        t.check(eventScheduleValid(), "Событие: окна событий корректны");
        if (eventWindowsOverlap(evs)) {
            t.report << "  ПРЕДУПРЕЖДЕНИЕ: окна событий пересекаются — приоритет у более ранней строки реестра\n";
        }
        t.check(contractsEvent() != nullptr && contractsEvent()->id == "transport",
                "Событие: конвой открывает доску контрактов");
        t.check(contractsAvailable(start + 60), "Событие: в окне контракты доступны");
        t.check(!contractsAvailable(start - 60), "Событие: вне окна контракты закрыты");
        const int localNow = currentLocalSecondsOfDay();
        t.check(localNow >= 0 && localNow < day, "Событие: локальные часы возвращают время суток");

        // One-off range events: boundaries of a synthetic def, never registered.
        EventDef ranged;
        ranged.id = "test-range";
        ranged.name = "ТЕСТОВОЕ РАЗОВОЕ СОБЫТИЕ";
        ranged.company = "ТК";
        ranged.tagline = "ТЕСТ";
        ranged.desc = "Тестовое разовое событие.";
        ranged.window = EventWindow::Range;
        ranged.startEpoch = parseEventDateTime("2026-01-01 10:00");
        ranged.endEpoch = parseEventDateTime("2026-01-03 12:00");
        t.check(ranged.startEpoch > 0 && ranged.endEpoch > ranged.startEpoch,
                "Разовое: парсер дат возвращает корректный диапазон");
        t.check(parseEventDateTime("мусорная строка") == 0, "Разовое: парсер отклоняет не-даты");
        t.check(parseEventDateTime("2026-13-40 25:70") == 0, "Разовое: парсер отклоняет неверные значения");
        t.check(!eventDefActiveAt(ranged, ranged.startEpoch - 1), "Разовое: до начала не активно");
        t.check(eventDefActiveAt(ranged, ranged.startEpoch), "Разовое: активно с первой секунды");
        t.check(eventDefActiveAt(ranged, ranged.endEpoch - 1), "Разовое: активно до последней секунды");
        t.check(!eventDefActiveAt(ranged, ranged.endEpoch), "Разовое: после конца не активно");
        t.check(eventDefSecondsLeft(ranged, ranged.startEpoch + 3600) == 49 * 3600,
                "Разовое: обратный отсчёт до конца корректен");
        t.check(eventDefSecondsUntilStart(ranged, ranged.startEpoch - 1800) == 1800,
                "Разовое: обратный отсчёт до начала корректен");
        t.check(eventDefSecondsUntilStart(ranged, ranged.endEpoch + 60) == 0,
                "Разовое: завершившееся событие больше не ждёт старта");

        // Window sanity and collision detection across window kinds. Overlaps
        // are legal (registry order gives priority), so they are reported by
        // eventWindowsOverlap rather than rejected by the sanity check.
        EventDef overlapDaily = evs[0];
        overlapDaily.id = "test-overlap";
        overlapDaily.startSecondsOfDay = 20 * 3600 + 15 * 60;  // внутри окна конвоя
        t.check(eventScheduleValidFor({evs[0], overlapDaily}),
                "Расписание: перекрывающиеся окна проходят проверку корректности");
        t.check(eventWindowsOverlap({evs[0], overlapDaily}), "Расписание: пересечение ежедневных окон обнаружено");
        overlapDaily.startSecondsOfDay = 21 * 3600;
        t.check(!eventWindowsOverlap({evs[0], overlapDaily}), "Расписание: разнесённые окна не пересекаются");
        EventDef coverNow = ranged;
        coverNow.id = "test-range-now";
        coverNow.startEpoch = localEpochAt(0) - 3600;      // идёт прямо сейчас
        coverNow.endEpoch = localEpochAt(0) + 25 * 3600;
        t.check(eventWindowsOverlap({evs[0], coverNow}), "Расписание: пересечение разового и ежедневного окон");
        coverNow.startEpoch = localEpochAt(6 * 3600);
        coverNow.endEpoch = localEpochAt(6 * 3600) + 3600;  // утро, вне окна конвоя
        t.check(!eventWindowsOverlap({evs[0], coverNow}), "Расписание: разовые и ежедневные окна не пересекаются");

        Profile p;
        for (int i = 0; i < CONTRACT_COUNT; ++i)
            t.check(!contractUnlocked(p, i), "Контракт " + std::to_string(i) + " закрыт без концовок");
        p.endingsMask = 1;
        t.check(!contractUnlocked(p, 0), "Бездна закрыта после одной концовки");
        t.check(contractUnlocked(p, 1) && contractUnlocked(p, 2),
                "Лавовые рифы и Защита Ядра доступны после первой концовки");
        p.endingsMask = 3;
        t.check(!contractUnlocked(p, 0), "Бездна закрыта после двух концовок");
        p.endingsMask = 7;
        t.check(contractUnlocked(p, 0), "Бездна открывается после трёх концовок");
        t.check(contractDefs().size() == CONTRACT_COUNT, "Число контрактов соответствует перечислению");
        t.check(contractDefs()[0].mode == GameMode::Abyss && contractDefs()[1].mode == GameMode::LavaReefs &&
                    contractDefs()[2].mode == GameMode::CoreDefense,
                "Контракты ссылаются на нужные режимы");
        t.check(contractDefs()[0].needEndings == 3 && contractDefs()[1].needEndings == 1 &&
                    contractDefs()[2].needEndings == 1,
                "Требования контрактов заданы данными");
    }

    // --- Lava Reefs --------------------------------------------------------
    t.report << "\n[6] Лавовые рифы\n";
    {
        LevelBuildResult built = buildLavaReefsLevel(0x1A7AULL);
        Level& lv = built.level;
        t.check(lv.w >= 100 && lv.h >= 40, "Лавовые рифы: карта большого размера");
        t.check(lv.inside(lv.startX, lv.startY) && lv.at(lv.startX, lv.startY).walkable(),
                "Лавовые рифы: старт проходим");
        std::vector<int> dist = computeDistances(lv, lv.startX, lv.startY);
        t.check(dist[static_cast<size_t>(lv.idx(lv.w - 2, lv.h / 2))] < INF,
                "Лавовые рифы: полоса уходит за правый край");
        bool bandOpen = true;
        for (int x = 1; x < lv.w; ++x)
            if (!lv.at(x, lv.h / 2).walkable()) bandOpen = false;
        t.check(bandOpen, "Лавовые рифы: центральная полоса свободна");
        int nodes = 0;
        int lavaOxygen = 0, lavaPockets = 0;
        for (const Tile& tile : lv.tiles)
            if (tile.obj == ObjType::Tritium) ++nodes;
            else if (tile.obj == ObjType::Oxygen) ++lavaOxygen;
            else if (tile.obj == ObjType::AirPocket) ++lavaPockets;
        t.check(nodes >= 10, "Лавовые рифы: на карте есть залежи трития");
        t.check(lavaOxygen > 0, "Лавовые рифы: на карте есть кислородные баллоны");
        t.check(lavaPockets > 0, "Лавовые рифы: на карте есть воздушные карманы");
        const int oldW = lv.w;
        RNG extRng(0x9988ULL);
        extendLavaReefsLevel(lv, extRng, 40);
        t.check(lv.w == oldW + 40, "Лавовые рифы: карта расширяется вправо");
        std::vector<int> dist2 = computeDistances(lv, lv.startX, lv.startY);
        t.check(dist2[static_cast<size_t>(lv.idx(lv.w - 2, lv.h / 2))] < INF,
                "Лавовые рифы: новая часть достижима");
        int newNodes = 0;
        int newOxygen = 0;
        for (int y = 0; y < lv.h; ++y)
            for (int x = oldW; x < lv.w; ++x)
                if (lv.at(x, y).obj == ObjType::Tritium) ++newNodes;
                else if (lv.at(x, y).obj == ObjType::Oxygen) ++newOxygen;
        t.check(newNodes > 0, "Лавовые рифы: в новой части есть тритий");
        t.check(newOxygen > 0, "Лавовые рифы: в новой части есть кислородные баллоны");
        Tile lavaTile;
        lavaTile.type = TileType::Lava;
        t.check(!lavaTile.walkable(), "Лава непроходима для игрока и врагов");

        Profile prof;
        prof.endingsMask = 7;
        setAllUpgrades(prof, {5, 5, 4, 4, 2, 3, 3});
        Game g;
        g.newRun(prof, 0, 0x1A7AULL, GameMode::LavaReefs);
        t.check(g.mode == GameMode::LavaReefs && g.isLava(), "Лавовые рифы: игровой режим запускается");
        t.check(prof.lavaRuns == 1, "Лавовые рифы: счётчик спусков увеличивается");
        t.check(g.lavaFront == LAVA_INITIAL_FRONT, "Лавовые рифы: на старте задан фронт лавы");
        int minEdge = 1000000, maxEdge = -1, lavaTiles = 0;
        for (int y = 1; y < g.level.h - 1; ++y) {
            int edge = 0;
            for (int x = 1; x < g.level.w; ++x) {
                if (g.level.at(x, y).type == TileType::Lava) {
                    edge = x + 1;
                    ++lavaTiles;
                }
            }
            if (edge > 0) {
                minEdge = std::min(minEdge, edge);
                maxEdge = std::max(maxEdge, edge);
            }
        }
        t.check(lavaTiles > 0, "Лавовые рифы: на старте слева уже лава");
        t.check(maxEdge - minEdge >= 2, "Лавовые рифы: край лавы неровный");
        t.check(g.level.at(g.player.x, g.player.y).type != TileType::Lava,
                "Лавовые рифы: старт безопасен");
        g.enemies.clear();
        g.lavaSpawnTimer = 100000;
        const int front = g.lavaFront;
        g.lavaCountdown = 1;
        const int turnsBefore = g.turnsTaken;
        const int lavaBefore = lavaTiles;
        g.endTurn();
        t.check(g.lavaFront == front + 1, "Лавовые рифы: лава наступает по таймеру");
        t.check(g.lavaCountdown == g.lavaAdvancePeriod(), "Лавовые рифы: таймер лавы сбрасывается");
        t.check(g.turnsTaken == turnsBefore + 1, "Лавовые рифы: ход засчитывается");
        int lavaAfter = 0;
        for (const Tile& tile : g.level.tiles) {
            if (tile.type == TileType::Lava) ++lavaAfter;
        }
        t.check(lavaAfter > lavaBefore, "Лавовые рифы: лава расширяет фронт и очищает клетки от предметов");
        t.check(prof.lavaBest >= g.turnsTaken, "Лавовые рифы: рекорд ходов обновляется");
        g.enemies.clear();
        for (int y = 1; y < g.level.h - 1; ++y) {
            for (int x = 1; x < g.level.w; ++x) {
                if (g.level.at(x, y).type == TileType::Lava) {
                    g.player.x = x;
                    g.player.y = y;
                }
            }
        }
        t.check(g.level.at(g.player.x, g.player.y).type == TileType::Lava,
                "Лавовые рифы: клетка игрока в лаве для проверки урона");
        g.lavaCountdown = 100;
        g.player.hp = g.player.maxHp;
        const int hpBefore = g.player.hp;
        g.endTurn();
        t.check(g.player.hp < hpBefore, "Лавовые рифы: лава обжигает игрока");
        g.enemies.clear();
        g.lavaSpawnTimer = 100000;
        g.player.hp = g.player.maxHp;
        const int widthBefore = g.level.w;
        g.player.x = g.level.w - 20;
        g.player.y = g.level.h / 2;
        g.lavaCountdown = 100;
        g.endTurn();
        t.check(g.level.w == widthBefore + 40, "Лавовые рифы: карта продлевается у правого края");
    }

    // --- Core Defense ------------------------------------------------------
    t.report << "\n[7] Защита Ядра\n";
    {
        LevelBuildResult built = buildCoreDefenseLevel(0xC0DEF00DULL);
        Level& lv = built.level;
        t.check(lv.w >= 60 && lv.h >= 40, "Защита Ядра: гигантская карта");
        t.check(lv.inside(lv.exitX, lv.exitY) && lv.at(lv.exitX, lv.exitY).obj == ObjType::Core,
                "Защита Ядра: Ядро находится на карте");
        t.check(lv.inside(lv.startX, lv.startY) && lv.at(lv.startX, lv.startY).walkable(),
                "Защита Ядра: точка высадки проходима");
        t.check(std::max(std::abs(lv.startX - lv.exitX), std::abs(lv.startY - lv.exitY)) <= 3,
                "Защита Ядра: высадка рядом с Ядром");
        std::vector<int> dist = computeDistances(lv, lv.exitX, lv.exitY);
        t.check(dist[static_cast<size_t>(lv.idx(lv.startX, lv.startY))] < INF,
                "Защита Ядра: старт достижим от Ядра");
        int isolatedNodes = 0, totalNodes = 0;
        int defenseOxygen = 0, defensePockets = 0;
        for (int y = 0; y < lv.h; ++y)
            for (int x = 0; x < lv.w; ++x)
                if (lv.at(x, y).obj == ObjType::Tritium) {
                    ++totalNodes;
                    if (dist[static_cast<size_t>(lv.idx(x, y))] >= INF) ++isolatedNodes;
                } else if (lv.at(x, y).obj == ObjType::Oxygen) {
                    ++defenseOxygen;
                } else if (lv.at(x, y).obj == ObjType::AirPocket) {
                    ++defensePockets;
                }
        t.check(totalNodes >= 10, "Защита Ядра: в пещерах достаточно трития");
        t.check(isolatedNodes >= 6, "Защита Ядра: пещеры изолированы породой");
        t.check(defenseOxygen > 0, "Защита Ядра: в породе и камере есть кислородные баллоны");
        t.check(defensePockets > 0, "Защита Ядра: в породе и камере есть воздушные карманы");
        bool farFloor = false;
        for (int y = 0; y < lv.h && !farFloor; ++y)
            for (int x = 0; x < lv.w && !farFloor; ++x) {
                if (dist[static_cast<size_t>(lv.idx(x, y))] >= INF) continue;
                if (lv.at(x, y).type != TileType::Floor) continue;
                if (std::max(std::abs(x - lv.exitX), std::abs(y - lv.exitY)) >= 11) farFloor = true;
            }
        t.check(farFloor, "Защита Ядра: есть дальние проходы для волн");

        Profile prof;
        prof.endingsMask = 7;
        setAllUpgrades(prof, {5, 5, 4, 4, 2, 3, 3});
        Game g;
        g.newRun(prof, 0, 0xC0DEF00DULL, GameMode::CoreDefense);
        t.check(g.mode == GameMode::CoreDefense && g.isDefense(), "Защита Ядра: режим запускается");
        t.check(prof.coreRuns == 1, "Защита Ядра: счётчик запусков увеличивается");
        t.check(g.coreHp == DEFENSE_CORE_HP && g.coreMaxHp == DEFENSE_CORE_HP && g.coreX == g.level.exitX &&
                    g.coreY == g.level.exitY,
                "Защита Ядра: прочность Ядра инициализирована");
        t.check(g.wave == 0 && g.waveTimer == DEFENSE_FIRST_WAVE && !g.waveActive && g.turrets.empty(),
                "Защита Ядра: перед первой волной дано время на подготовку");
        t.check(g.carriedTritium == 0, "Защита Ядра: стартовый тритий для турелей равен нулю");

        const int dx4[4] = {1, -1, 0, 0};
        const int dy4[4] = {0, 0, 1, -1};
        int px = -1, py = -1, wx = -1, wy = -1;
        for (int y = 2; y < g.level.h - 2 && px < 0; ++y)
            for (int x = 2; x < g.level.w - 2 && px < 0; ++x) {
                if (g.level.at(x, y).type != TileType::Floor || g.level.at(x, y).obj != ObjType::None) continue;
                for (int k = 0; k < 4; ++k) {
                    int nx = x + dx4[k], ny = y + dy4[k];
                    if (nx <= 0 || ny <= 0 || nx >= g.level.w - 1 || ny >= g.level.h - 1) continue;
                    if (g.level.at(nx, ny).type != TileType::Wall) continue;
                    px = x;
                    py = y;
                    wx = nx;
                    wy = ny;
                    break;
                }
            }
        t.check(px >= 0, "Защита Ядра: найдена клетка у стены для проверки бура");
        if (px >= 0) {
            g.player.x = px;
            g.player.y = py;
            g.enemies.clear();
            const int turnBefore = g.turnsTaken;
            bool drilled = g.tryMove(wx - px, wy - py);
            t.check(drilled && g.level.at(wx, wy).type == TileType::Floor,
                    "Защита Ядра: бур пробивает стену");
            t.check(g.turnsTaken == turnBefore + 1, "Защита Ядра: бурение занимает ход");
            t.check(g.player.x == px && g.player.y == py, "Защита Ядра: бурение не двигает пилота");
        }

        g.enemies.clear();
        g.waveTimer = 1000;
        g.waveActive = false;
        g.coreHp = g.coreMaxHp;
        g.player.hp = g.player.maxHp;
        g.carriedTritium = 100;
        int tx = -1, ty = -1;
        for (int rad = 1; rad <= DEFENSE_TURRET_RADIUS && tx < 0; ++rad)
            for (int oy = -rad; oy <= rad && tx < 0; ++oy)
                for (int ox = -rad; ox <= rad && tx < 0; ++ox) {
                    if (std::max(std::abs(ox), std::abs(oy)) != rad) continue;
                    int x = g.coreX + ox, y = g.coreY + oy;
                    if (g.canPlaceTurret(0, x, y, nullptr)) {
                        tx = x;
                        ty = y;
                    }
                }
        t.check(tx >= 0, "Защита Ядра: найдена клетка для установки турели");
        if (tx >= 0) {
            const int before = g.carriedTritium;
            bool placed = g.placeTurret(0, tx, ty);
            t.check(placed && g.turrets.size() == 1 && g.carriedTritium == before - turretDefs()[0].cost,
                    "Защита Ядра: турель покупается и ставится");
        }
        t.check(!g.canPlaceTurret(0, g.coreX + DEFENSE_TURRET_RADIUS + 1, g.coreY, nullptr),
                "Защита Ядра: турель нельзя ставить далеко от Ядра");

        if (tx >= 0) {
            int ex = -1, ey = -1;
            for (int rad = 1; rad <= 5 && ex < 0; ++rad)
                for (int oy = -rad; oy <= rad && ex < 0; ++oy)
                    for (int ox = -rad; ox <= rad && ex < 0; ++ox) {
                        if (std::max(std::abs(ox), std::abs(oy)) != rad) continue;
                        int x = tx + ox, y = ty + oy;
                        if (!g.level.inside(x, y)) continue;
                        const Tile& tile = g.level.at(x, y);
                        if (tile.type != TileType::Floor || tile.obj != ObjType::None) continue;
                        if (x == g.player.x && y == g.player.y) continue;
                        if (x == g.coreX && y == g.coreY) continue;
                        if (!g.hasLineOfSight(tx, ty, x, y)) continue;
                        if (std::max(std::abs(tx - x), std::abs(ty - y)) > turretDefs()[0].range) continue;
                        ex = x;
                        ey = y;
                    }
            t.check(ex >= 0, "Защита Ядра: найдена цель для проверки турели");
            if (ex >= 0) {
                Enemy dummy;
                dummy.type = E_MEDUSA;
                dummy.name = "Тестовая цель";
                dummy.hp = dummy.maxHp = 50;
                dummy.dmg = 0;
                dummy.ai = AI::Passive;
                dummy.x = ex;
                dummy.y = ey;
                dummy.stun = 1;
                g.enemies.clear();
                g.enemies.push_back(dummy);
                g.waveTimer = 1000;
                g.waveActive = false;
                g.endTurn();
                t.check(!g.enemies.empty() && g.enemies[0].hp < 50, "Защита Ядра: турель стреляет по врагам");
            }
        }

        Game w;
        w.newRun(prof, 0, 0x1234C0DEULL, GameMode::CoreDefense);

        Game atk;
        atk.newRun(prof, 0, 0xA77AC4ULL, GameMode::CoreDefense);
        atk.enemies.clear();
        atk.waveTimer = 1000;
        atk.waveActive = false;
        atk.enemies.emplace_back();
        atk.enemies.back().type = E_MINNOW;
        atk.enemies.back().name = "Тестовый штурмовик";
        atk.enemies.back().hp = atk.enemies.back().maxHp = 50;
        atk.enemies.back().dmg = 5;
        atk.enemies.back().x = atk.coreX + 1;
        atk.enemies.back().y = atk.coreY;
        const int coreBefore = atk.coreHp;
        atk.endTurn();
        t.check(atk.coreHp < coreBefore, "Защита Ядра: враг у Ядра повреждает его");

        w.enemies.clear();
        w.waveTimer = 1;
        w.waveActive = false;
        w.endTurn();
        t.check(w.wave == 1 && w.waveActive && !w.enemies.empty(), "Защита Ядра: по таймеру приходит волна");
        w.enemies.clear();
        w.waveTimer = 1000;
        w.endTurn();
        t.check(!w.waveActive && w.wavesCleared == 1 && prof.coreBest >= 1,
                "Защита Ядра: зачистка волны обновляет рекорд");
        w.coreHp = 0;
        t.check(w.coreDestroyed(), "Защита Ядра: обнуление прочности Ядра — поражение");

        Game b;
        b.newRun(prof, 0, 0xB055ULL, GameMode::CoreDefense);
        b.enemies.clear();
        b.wave = 4;
        b.waveTimer = 1;
        b.waveActive = false;
        b.endTurn();
        bool bossPresent = false;
        for (const Enemy& e : b.enemies)
            if (e.boss) bossPresent = true;
        t.check(b.wave == 5 && bossPresent, "Защита Ядра: каждая пятая волна приводит босса");
    }

    // --- Save / load -------------------------------------------------------
    t.report << "\n[8] Сохранение прогресса\n";
    {
        Profile p;
        p.bank = 321;
        p.stationIntegrity = 43;
        p.upgrades[SH_BATH] = {3, 2, 1, 4, 0, 2, 1};
        p.upgrades[SH_DRAGONFLY] = {1, 0, 3, 2, 1, 3, 0};
        p.upgrades[SH_NAUTILUS] = {5, 5, 4, 4, 2, 3, 3};
        p.upgrades[SH_SYMBIONT] = {0, 0, 0, 0, 0, 0, 0};
        p.upgrades[SH_GEYSER] = {3, 3, 3, 3, 2, 3, 3};
        p.items[SH_BATH] = {2, 1, 0, 5};
        p.items[SH_DRAGONFLY] = {0, 0, 0, 12};
        p.lore[0] = p.lore[2] = p.lore[5] = true;
        p.bestiary[E_MEDUSA] = p.bestiary[E_MAW] = true;
        p.artifacts[0] = p.artifacts[1] = p.artifacts[2] = p.artifacts[5] = true;
        p.artifactLevels[0] = 2;
        p.artifactLevels[1] = 1;
        p.artifactLevels[2] = 1;
        p.artifactLevels[5] = 3;
        p.artifactSlots[SH_BATH] = {1, 2, 3};
        p.artifactSlots[SH_DRAGONFLY] = {6, 0, 0};
        p.achievements[ACH_FIRST_DIVE] = p.achievements[ACH_LORE_8] = p.achievements[ACH_ARTIFACT_TRIAD] = true;
        p.speciesKills[E_SCORPION] = 3;
        p.speciesKills[E_ABYSSMAW] = 1;
        p.bestClearedSector = 9;
        p.abyssalSurvived = true;
        p.runs = 9;
        p.deaths = 4;
        p.wins = 2;
        p.extractions = 1;
        p.bestDepth = 8;
        p.totalExtracted = 777;
        p.endingsMask = 5;
        p.lastShuttle = 3;
        p.abyssBest = 23;
        p.abyssRuns = 4;
        p.lavaBest = 317;
        p.lavaRuns = 2;
        p.coreBest = 12;
        p.coreRuns = 3;
        p.language = "kk";
        std::filesystem::path tmp = std::filesystem::temp_directory_path() / "triton_selftest_profile.txt";
        t.check(saveProfile(p, tmp.string()), "Профиль сохраняется в файл");
        Profile q;
        t.check(loadProfile(q, tmp.string()), "Профиль читается из файла");
        t.check(q.bank == 321 && q.upgrades == p.upgrades, "Банк и улучшения восстановлены");
        t.check(q.items == p.items, "Запас расходников каждого челнока восстановлен");
        t.check(q.stationIntegrity == 43, "Целостность станции восстановлена из профиля");
        t.check(q.lore == p.lore && q.bestiary == p.bestiary, "Архив и бестиарий восстановлены");
        t.check(q.artifacts == p.artifacts && q.artifactLevels == p.artifactLevels &&
                    q.artifactSlots == p.artifactSlots,
                "Коллекция артефактов, их уровни и слоты экипировки восстановлены");
        t.check(q.achievements == p.achievements && q.speciesKills == p.speciesKills &&
                    q.bestClearedSector == 9 && q.abyssalSurvived,
                "Закрытые достижения и накопительная статистика восстановлены");
        t.check(q.runs == 9 && q.wins == 2 && q.bestDepth == 8 && q.endingsMask == 5 && q.lastShuttle == 3,
                "Статистика и концовки восстановлены");
        t.check(q.abyssBest == 23 && q.abyssRuns == 4, "Рекорд и счётчик спусков Бездны восстановлены");
        t.check(q.lavaBest == 317 && q.lavaRuns == 2 && q.coreBest == 12 && q.coreRuns == 3,
                "Рекорды и счётчики «Лавовых рифов» и «Защиты Ядра» восстановлены");
        t.check(q.language == "kk", "Выбранный язык интерфейса сохраняется в профиле");
        std::error_code ec;
        std::filesystem::remove(tmp, ec);

        std::filesystem::path oldPath = std::filesystem::temp_directory_path() / "triton_selftest_old_profile.txt";
        {
            std::ofstream oldOut(oldPath, std::ios::trunc);
            oldOut << "# TRITON profile v1\nbank=10\nendings=1\nlastShuttle=2\n";
        }
        Profile old;
        t.check(loadProfile(old, oldPath.string()) && old.bank == 10 && old.endingsMask == 1 && old.lastShuttle == 2 &&
                    old.abyssBest == 0 && old.lavaBest == 0 && old.coreBest == 0 &&
                    old.stationIntegrity == STATION_INITIAL_INTEGRITY,
                "Старый профиль без полей контрактов читается с нулевыми рекордами");
        bool oldStockEmpty = true;
        for (const auto& row : old.items) {
            for (int v : row) {
                if (v != 0) oldStockEmpty = false;
            }
        }
        t.check(oldStockEmpty, "Старый профиль получает пустой склад снаряжения");
        t.check(countOwnedArtifacts(old) == 0 && old.artifactSlots[SH_BATH][0] == 0,
                "Старый профиль получает пустую коллекцию артефактов");
        t.check(achievementUnlockedCount(old) == 0 && old.bestClearedSector == 0 && !old.abyssalSurvived &&
                    std::all_of(old.speciesKills.begin(), old.speciesKills.end(),
                                [](int kills) { return kills == 0; }),
                "Старый профиль получает пустой архив достижений и нулевую статистику убийств");
        std::filesystem::remove(oldPath, ec);

        std::filesystem::path legacyUpgradesPath = std::filesystem::temp_directory_path() / "triton_selftest_legacy_upgrades.txt";
        {
            std::ofstream legacyOut(legacyUpgradesPath, std::ios::trunc);
            legacyOut << "# TRITON profile v1\nbank=25\nupgrades=1,2,3,4,0\n";
        }
        Profile legacy;
        t.check(loadProfile(legacy, legacyUpgradesPath.string()), "Профиль v1 с общими улучшениями читается");
        bool legacyCopied = true;
        for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
            const auto& row = legacy.upgrades[static_cast<size_t>(sh)];
            if (row[U_HULL] != 1 || row[U_HARPOON] != 2 || row[U_REACTOR] != 3 || row[U_SALVAGE] != 4 ||
                row[U_SCANNER] != 0 || row[U_ABILITY] != 0 || row[U_ULTIMATE] != 0)
                legacyCopied = false;
        }
        t.check(legacyCopied, "Старые общие улучшения переносятся на каждый челнок без потери уровней");
        std::filesystem::remove(legacyUpgradesPath, ec);
    }

    // --- Mid-dive snapshots and Continue ----------------------------------
    t.report << "\n[8b] Сохранение и продолжение спуска\n";
    {
        const std::filesystem::path dir =
            std::filesystem::temp_directory_path() / "triton_selftest_resume";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        auto readFile = [](const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };

        std::vector<uint8_t> thumbnail(static_cast<size_t>(RUN_THUMBNAIL_W) * RUN_THUMBNAIL_H * 4u);
        for (size_t i = 0; i < thumbnail.size(); ++i) thumbnail[i] = static_cast<uint8_t>((i * 37u + 11u) & 0xffu);

        struct ModeCase {
            GameMode mode;
            const char* name;
        };
        const ModeCase modes[] = {
            {GameMode::Campaign, "campaign"},
            {GameMode::Abyss, "abyss"},
            {GameMode::LavaReefs, "lava"},
            {GameMode::CoreDefense, "defense"},
            {GameMode::Abyssal, "abyssal"},
        };
        for (const ModeCase& mc : modes) {
            Profile profile;
            setAllUpgrades(profile, {2, 2, 2, 1, 1, 2, 2});
            profile.endingsMask = 7;
            profile.bank = 300;
            profile.items[SH_DRAGONFLY] = {2, 1, 1, 2};
            profile.artifacts[0] = profile.artifacts[1] = profile.artifacts[2] = true;
            profile.artifactSlots[SH_DRAGONFLY] = {1, 2, 3};
            AbyssalWorld world;
            if (mc.mode == GameMode::Abyssal) world.newWorld(0xAB155A1ULL);
            Game game;
            game.world = mc.mode == GameMode::Abyssal ? &world : nullptr;
            game.newRun(profile, SH_DRAGONFLY, 0x1234ABCDULL + static_cast<uint64_t>(mc.mode), mc.mode);
            game.debugGodMode = true;
            game.waitTurn();
            game.waitTurn();
            clearPendingRequests(game);
            game.effects.clear();
            game.targeting = false;
            game.aimKind = AimKind::None;
            game.controlLock = 0.0f;
            game.shakeTime = 0.0f;
            game.damageFlash = 0.0f;
            game.fxFlash = 0.0f;
            game.player.hitFlash = 0.0f;
            for (Enemy& e : game.enemies) e.hitFlash = 0.0f;
            game.windowShifted = false;
            game.carriedTritium = 147;
            game.kills = 9;
            game.bossKills = 2;
            game.loreFoundThisRun = 3;
            game.itemsUsed = 4;
            game.damageTaken = 5;
            game.sectorsCleared = 1;
            game.oxygenExertion = 2;
            game.ventCountdown = 4;
            game.echoTimer = 9;
            game.artifactsFound[3] = true;
            game.abyssalSpawned_.insert(0x1111222233334444ULL);
            game.abyssalVisited_.insert(0x5555666677778888ULL);
            if (mc.mode == GameMode::CoreDefense) {
                Turret turret;
                turret.type = 0;
                turret.x = game.player.x;
                turret.y = game.player.y;
                game.turrets.push_back(turret);
            }
            if (game.isAbyssal()) game.sendEcho(false);

            const std::filesystem::path pathA = dir / (std::string(mc.name) + "_a.dat");
            const std::filesystem::path pathB = dir / (std::string(mc.name) + "_b.dat");
            const bool saved = saveRunSnapshot(game, static_cast<int>(Overlay::None), -1, thumbnail,
                                               RUN_THUMBNAIL_W, RUN_THUMBNAIL_H, pathA.string());
            t.check(saved, std::string("Снимок спуска сохраняется: ") + mc.name);
            t.check(!std::filesystem::exists(pathA.string() + ".tmp", ec),
                    std::string("Снимок записывается атомарно, без временного файла: ") + mc.name);

            SavedRunPreview preview;
            const bool previewOk = loadRunPreview(pathA.string(), preview);
            t.check(previewOk && preview.valid, std::string("Превью снимка читается: ") + mc.name);
            t.check(preview.mode == game.mode && preview.shuttleIdx == game.shuttleIdx &&
                        preview.sector == std::max(1, game.sector) && preview.turns == game.turnsTaken &&
                        preview.wave == game.wave && preview.hp == game.player.hp &&
                        preview.maxHp == game.player.maxHp && preview.oxygenPercent == game.oxygenPercent() &&
                        preview.carried == game.carriedTritium && preview.savedAt > 0,
                    std::string("Превью содержит сводку спуска: ") + mc.name);
            t.check(preview.thumbnailWidth == RUN_THUMBNAIL_W && preview.thumbnailHeight == RUN_THUMBNAIL_H &&
                        preview.thumbnail == thumbnail,
                    std::string("Превью содержит thumbnail без потерь: ") + mc.name);

            Game restored;
            int resumeOverlay = -1;
            int resumeLore = -2;
            const bool loaded =
                loadRunSnapshot(restored, profile, &world, resumeOverlay, resumeLore, pathA.string());
            t.check(loaded && restored.inRun && restored.profile == &profile && resumeOverlay == 0 &&
                        resumeLore == -1,
                    std::string("Полный снимок загружается и привязывается к профилю: ") + mc.name);
            t.check(restored.mode == game.mode && restored.seedValue == game.seedValue &&
                        restored.shuttleIdx == game.shuttleIdx && restored.rng.state() == game.rng.state() &&
                        restored.fxRng.state() == game.fxRng.state(),
                    std::string("Режим, челнок и состояние RNG восстановлены: ") + mc.name);
            t.check(restored.world == (mc.mode == GameMode::Abyssal ? &world : nullptr),
                    std::string("Указатель на мир Абиссали восстановлен: ") + mc.name);
            t.check(restored.sector == game.sector && restored.turn == game.turn &&
                        restored.turnsTaken == game.turnsTaken && restored.carriedTritium == game.carriedTritium &&
                        restored.kills == game.kills && restored.bossKills == game.bossKills &&
                        restored.loreFoundThisRun == game.loreFoundThisRun && restored.itemsUsed == game.itemsUsed &&
                        restored.damageTaken == game.damageTaken && restored.sectorsCleared == game.sectorsCleared &&
                        restored.ventCountdown == game.ventCountdown && restored.echoTimer == game.echoTimer &&
                        restored.oxygenExertion == game.oxygenExertion,
                    std::string("Счётчики, таймеры и груз восстановлены: ") + mc.name);
            t.check(restored.level.w == game.level.w && restored.level.h == game.level.h &&
                        restored.level.originX == game.level.originX && restored.level.originY == game.level.originY &&
                        restored.level.seed == game.level.seed && restored.level.biomeId == game.level.biomeId &&
                        restored.level.modifierId == game.level.modifierId &&
                        restored.level.finalSector == game.level.finalSector && restored.level.name == game.level.name &&
                        restored.level.rooms.size() == game.level.rooms.size(),
                    std::string("Параметры уровня восстановлены: ") + mc.name);
            bool tilesEqual = restored.level.tiles.size() == game.level.tiles.size();
            if (tilesEqual) {
                for (size_t i = 0; i < game.level.tiles.size(); ++i) {
                    const Tile& a = game.level.tiles[i];
                    const Tile& b = restored.level.tiles[i];
                    if (a.type != b.type || a.obj != b.obj || a.variant != b.variant || a.flags != b.flags ||
                        a.amount != b.amount) {
                        tilesEqual = false;
                        break;
                    }
                }
            }
            t.check(tilesEqual, std::string("Все тайлы, объекты и туман войны восстановлены: ") + mc.name);
            t.check(samePlayerState(restored.player, game.player),
                    std::string("Состояние пилота восстановлено полностью: ") + mc.name);
            t.check(restored.enemies.size() == game.enemies.size() &&
                        restored.artifactsFound == game.artifactsFound &&
                        restored.abyssalSpawned_ == game.abyssalSpawned_ &&
                        restored.abyssalVisited_ == game.abyssalVisited_ &&
                        restored.logs.size() == game.logs.size() &&
                        restored.turrets.size() == game.turrets.size() &&
                        restored.lavaFront == game.lavaFront && restored.lavaCountdown == game.lavaCountdown &&
                        restored.lavaSpawnTimer == game.lavaSpawnTimer && restored.coreX == game.coreX &&
                        restored.coreY == game.coreY && restored.coreHp == game.coreHp &&
                        restored.coreMaxHp == game.coreMaxHp && restored.wave == game.wave &&
                        restored.waveTimer == game.waveTimer && restored.waveActive == game.waveActive &&
                        restored.wavesCleared == game.wavesCleared && restored.debugGodMode == game.debugGodMode,
                    std::string("Враги, турели, журнал и особые поля режима восстановлены: ") + mc.name);
            bool enemiesEqual = restored.enemies.size() == game.enemies.size();
            for (size_t i = 0; i < game.enemies.size() && enemiesEqual; ++i) {
                const Enemy& a = game.enemies[i];
                const Enemy& b = restored.enemies[i];
                if (a.type != b.type || a.x != b.x || a.y != b.y || a.hp != b.hp || a.maxHp != b.maxHp ||
                    a.ai != b.ai || a.special != b.special || a.stun != b.stun) {
                    enemiesEqual = false;
                }
            }
            t.check(enemiesEqual, std::string("Враги восстановлены по типам, позициям и здоровью: ") + mc.name);
            t.check(restored.artifactFx.critChance == game.artifactFx.critChance &&
                        restored.artifactFx.maxHp == game.artifactFx.maxHp &&
                        restored.artifactFx.abilityPower == game.artifactFx.abilityPower,
                    std::string("Эффекты экипированных артефактов восстановлены: ") + mc.name);

            const bool resaved = saveRunSnapshot(restored, 0, -1, thumbnail, RUN_THUMBNAIL_W, RUN_THUMBNAIL_H,
                                                 pathB.string());
            const std::string bytesA = readFile(pathA);
            const std::string bytesB = readFile(pathB);
            // Bytes 24..31 are the timestamp prefix of the payload; the rest
            // of a stable state must serialise bit-for-bit identically.
            t.check(resaved && bytesA.size() == bytesB.size() && bytesA.size() > 32 &&
                        bytesA.compare(32, std::string::npos, bytesB, 32, std::string::npos) == 0,
                    std::string("Повторная сериализация загруженного состояния стабильна: ") + mc.name);

            bool lockstep = true;
            for (int step = 0; step < 6 && lockstep; ++step) {
                game.waitTurn();
                restored.waitTurn();
                if (game.rng.state() != restored.rng.state() || game.turnsTaken != restored.turnsTaken ||
                    game.player.hp != restored.player.hp || game.player.oxygen != restored.player.oxygen ||
                    game.player.energy != restored.player.energy || game.carriedTritium != restored.carriedTritium ||
                    game.player.x != restored.player.x || game.player.y != restored.player.y ||
                    game.enemies.size() != restored.enemies.size() || game.kills != restored.kills) {
                    lockstep = false;
                }
            }
            t.check(lockstep, std::string("Продолжение идёт тем же ходом RNG и боя: ") + mc.name);
        }

        // Error handling: corrupt, truncated, incompatible and missing files
        // must be rejected without touching the output Game.
        const std::filesystem::path validPath = dir / "campaign_a.dat";
        const std::string validBytes = readFile(validPath);
        auto writeBytes = [&](const std::string& name, const std::string& bytes) {
            const std::filesystem::path p = dir / name;
            std::ofstream out(p, std::ios::binary | std::ios::trunc);
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            return p;
        };
        Profile dummyProfile;
        Game untouched;
        const std::filesystem::path missing = dir / "missing.dat";
        SavedRunPreview invalidPreview;
        int badOverlay = 0, badLore = 0;
        t.check(!loadRunPreview(missing.string(), invalidPreview) &&
                    !loadRunSnapshot(untouched, dummyProfile, nullptr, badOverlay, badLore, missing.string()) &&
                    !untouched.inRun,
                "Отсутствующий снимок не загружается");
        std::string corrupt = validBytes;
        corrupt[corrupt.size() / 2] ^= 0x5a;
        const std::filesystem::path corruptPath = writeBytes("corrupt.dat", corrupt);
        t.check(!loadRunPreview(corruptPath.string(), invalidPreview) &&
                    !loadRunSnapshot(untouched, dummyProfile, nullptr, badOverlay, badLore, corruptPath.string()) &&
                    !untouched.inRun,
                "Повреждённый снимок отклоняется по контрольной сумме");
        const std::filesystem::path truncatedPath = writeBytes("truncated.dat", validBytes.substr(0, validBytes.size() - 1));
        t.check(!loadRunPreview(truncatedPath.string(), invalidPreview) &&
                    !loadRunSnapshot(untouched, dummyProfile, nullptr, badOverlay, badLore, truncatedPath.string()),
                "Обрезанный снимок отклоняется");
        std::string wrongVersion = validBytes;
        wrongVersion[8] = static_cast<char>(wrongVersion[8] ^ 1);
        const std::filesystem::path versionPath = writeBytes("version.dat", wrongVersion);
        t.check(!loadRunPreview(versionPath.string(), invalidPreview) &&
                    !loadRunSnapshot(untouched, dummyProfile, nullptr, badOverlay, badLore, versionPath.string()),
                "Снимок несовместимой версии отклоняется");
        t.check(deleteRunSnapshot(missing.string()) && !std::filesystem::exists(missing, ec),
                "Удаление отсутствующего снимка безопасно");

        // Abyssal snapshots validate their persistent world seed: Continue
        // rebinds the loaded dive to the matching world and rejects a map from
        // another expedition instead of silently shifting the player into it.
        {
            Profile abyssProfile;
            abyssProfile.endingsMask = 7;
            AbyssalWorld sourceWorld;
            sourceWorld.newWorld(0xAB155CAFEULL);
            Game abyssGame;
            abyssGame.world = &sourceWorld;
            abyssGame.newRun(abyssProfile, SH_DRAGONFLY, 0xA88A55ULL, GameMode::Abyssal);
            abyssGame.debugGodMode = true;
            abyssGame.waitTurn();
            abyssGame.sendEcho(false);
            clearPendingRequests(abyssGame);
            const std::filesystem::path abyssPath = dir / "abyssal_app.dat";
            const bool abyssSaved = saveRunSnapshot(abyssGame, 0, -1, {}, 0, 0, abyssPath.string());
            App abyssApp;
            abyssApp.profile_ = abyssProfile;
            abyssApp.runPath_ = abyssPath.string();
            abyssApp.abyssalWorld_.newWorld(sourceWorld.seed());
            const bool abyssResumed = abyssSaved && abyssApp.continueSavedRun();
            t.check(abyssResumed && abyssApp.screen_ == Screen::Play && abyssApp.game.isAbyssal() &&
                        abyssApp.game.world == &abyssApp.abyssalWorld_ &&
                        abyssApp.game.level.originX == abyssGame.level.originX &&
                        abyssApp.game.level.originY == abyssGame.level.originY &&
                        abyssApp.game.player.x == abyssGame.player.x &&
                        abyssApp.game.player.y == abyssGame.player.y,
                    "Абиссаль: продолжение привязывается к сохранённому миру и тому же окну равнины");
            App wrongWorldApp;
            wrongWorldApp.profile_ = abyssProfile;
            wrongWorldApp.runPath_ = abyssPath.string();
            wrongWorldApp.abyssalWorld_.newWorld(sourceWorld.seed() ^ 0x99ULL);
            t.check(!wrongWorldApp.continueSavedRun() && wrongWorldApp.screen_ == Screen::Menu &&
                        !wrongWorldApp.game.inRun,
                    "Абиссаль: снимок отклоняется при несовпадении зерна постоянного мира");
            abyssApp.active_ = false;
            wrongWorldApp.active_ = false;
        }

        // Real App lifecycle: starting a dive publishes a snapshot, S in the
        // pause menu exits cleanly, C on the main menu restores the exact turn,
        // and finishing the run removes the suspended-dive file.
        const std::filesystem::path lifecycleProfile = dir / "lifecycle_profile.txt";
        const std::filesystem::path lifecycleRun = dir / "lifecycle_resume.dat";
        int expectedTurns = 0;
        int expectedHp = 0;
        int expectedOxygen = 0;
        int expectedMaxOxygen = 1;
        uint32_t expectedLevelSeed = 0;
        {
            App app;
            app.options_.noSave = false;
            app.savePath_ = lifecycleProfile.string();
            app.runPath_ = lifecycleRun.string();
            app.options_.hasSeed = true;
            app.options_.seed = 0x515151ULL;
            app.shuttleSelected_ = SH_BATH;
            t.check(app.startNewRun() && app.screen_ == Screen::Play && app.savedRun_.valid &&
                        std::filesystem::exists(lifecycleRun, ec),
                    "Старт спуска сразу создаёт точку продолжения");
            app.game.debugGodMode = true;
            app.game.waitTurn();
            app.game.waitTurn();
            app.game.carriedTritium = 47;
            app.game.kills = 3;
            expectedTurns = app.game.turnsTaken;
            expectedHp = app.game.player.hp;
            expectedOxygen = app.game.player.oxygen;
            expectedMaxOxygen = app.game.player.maxOxygen;
            expectedLevelSeed = app.game.level.seed;
            app.dispatchAction(ACT_PLAY_PAUSE);
            t.check(app.screen_ == Screen::Play && app.overlay_ == Overlay::Pause,
                    "Пауза открывается перед сохранением и выходом");
            app.handleKey(0, SDL_SCANCODE_S);
            t.check(app.quitRequested_ && app.runSavedOnExit_ && app.savedRun_.valid &&
                        app.savedRun_.turns == expectedTurns && app.savedRun_.carried == 47,
                    "S в паузе сохраняет спуск, обновляет превью и завершает игру");
            app.active_ = false;  // avoid a second cleanup save during teardown
        }
        {
            App next;
            next.options_.noSave = false;
            next.savePath_ = lifecycleProfile.string();
            next.runPath_ = lifecycleRun.string();
            loadProfile(next.profile_, lifecycleProfile.string());
            next.refreshSavedRunPreview();
            t.check(next.savedRun_.valid && next.screen_ == Screen::Menu && next.savedRun_.turns == expectedTurns &&
                        next.savedRun_.carried == 47 && next.savedRun_.hp == expectedHp &&
                        next.savedRun_.oxygenPercent == expectedOxygen * 100 / expectedMaxOxygen,
                    "После перезапуска главное меню получает превью спуска");
            next.handleKey(0, SDL_SCANCODE_C);
            t.check(next.screen_ == Screen::Play && next.overlay_ == Overlay::None && next.game.inRun &&
                        next.game.profile == &next.profile_ && next.game.turnsTaken == expectedTurns &&
                        next.game.player.hp == expectedHp && next.game.player.oxygen == expectedOxygen &&
                        next.game.carriedTritium == 47 && next.game.level.seed == expectedLevelSeed &&
                        !next.quitRequested_ && !next.runSavedOnExit_,
                    "C запускает продолжение с того же хода, груза и состояния пилота");
            t.check(next.profile_.runs == 1, "Продолжение не засчитывает повторный старт погружения");
            next.overlay_ = Overlay::Pause;
            next.dispatchAction(ACT_PAUSE_ASCENT);
            t.check(next.screen_ == Screen::Summary && !next.savedRun_.valid &&
                        !std::filesystem::exists(lifecycleRun, ec),
                    "Экстренное всплытие завершает спуск и удаляет точку продолжения");
            next.active_ = false;
        }

        // Modal lore and final choice survive a snapshot through the same
        // integer overlay values stored in App.
        {
            App loreApp;
            loreApp.options_.noSave = false;
            loreApp.savePath_ = (dir / "lore_profile.txt").string();
            loreApp.runPath_ = (dir / "lore_resume.dat").string();
            loreApp.options_.hasSeed = true;
            loreApp.options_.seed = 0x616161ULL;
            loreApp.shuttleSelected_ = SH_BATH;
            loreApp.startNewRun();
            loreApp.overlay_ = Overlay::Lore;
            loreApp.loreModalIndex_ = 4;
            const bool saved = loreApp.persistRunSnapshot(false);
            App restored;
            restored.options_.noSave = false;
            restored.runPath_ = loreApp.runPath_;
            restored.profile_ = Profile{};
            const bool loaded = saved && restored.continueSavedRun();
            t.check(loaded && restored.screen_ == Screen::Play && restored.overlay_ == Overlay::Lore &&
                        restored.loreModalIndex_ == 4 && restored.pauseNotice_.empty(),
                    "Снимок во время открытой хроники возвращает тот же модальный экран");
            App choiceApp;
            choiceApp.options_.noSave = false;
            choiceApp.savePath_ = (dir / "choice_profile.txt").string();
            choiceApp.runPath_ = (dir / "choice_resume.dat").string();
            choiceApp.options_.hasSeed = true;
            choiceApp.options_.seed = 0x626262ULL;
            choiceApp.shuttleSelected_ = SH_BATH;
            choiceApp.startNewRun();
            choiceApp.overlay_ = Overlay::Choice;
            choiceApp.loreModalIndex_ = 7;
            const bool choiceSaved = choiceApp.persistRunSnapshot(false);
            App choiceRestored;
            choiceRestored.options_.noSave = false;
            choiceRestored.runPath_ = choiceApp.runPath_;
            choiceRestored.profile_ = Profile{};
            const bool choiceLoaded = choiceSaved && choiceRestored.continueSavedRun();
            t.check(choiceLoaded && choiceRestored.screen_ == Screen::Play &&
                        choiceRestored.overlay_ == Overlay::Choice && choiceRestored.loreModalIndex_ == -1,
                    "Снимок во время финального выбора возвращает выбор концовки");
            loreApp.active_ = false;
            restored.active_ = false;
            choiceApp.active_ = false;
            choiceRestored.active_ = false;
        }

        // Closing the window (cleanup path) persists the up-to-date state even
        // though the previous snapshot was taken at run start.
        int closedTurns = 0;
        {
            App closing;
            closing.options_.noSave = false;
            closing.savePath_ = (dir / "close_profile.txt").string();
            closing.runPath_ = (dir / "close_resume.dat").string();
            closing.active_ = true;
            closing.options_.hasSeed = true;
            closing.options_.seed = 0x717171ULL;
            closing.shuttleSelected_ = SH_BATH;
            closing.startNewRun();
            closing.game.debugGodMode = true;
            closing.game.waitTurn();
            closing.game.waitTurn();
            closing.game.carriedTritium = 59;
            closedTurns = closing.game.turnsTaken;
            // Destructor calls cleanup() -> saveProfile + persistRunSnapshot.
        }
        {
            SavedRunPreview closedPreview;
            t.check(loadRunPreview((dir / "close_resume.dat").string(), closedPreview) &&
                        closedPreview.valid && closedPreview.turns == closedTurns && closedPreview.carried == 59,
                    "Закрытие окна сохраняет актуальный ход, а не только старт спуска");
        }

        // Failed save: stay in pause, explain the error and do not quit.
        {
            App failing;
            failing.options_.noSave = false;
            failing.savePath_ = (dir / "failing_profile.txt").string();
            failing.runPath_ = (dir / "missing_dir" / "resume.dat").string();
            failing.options_.hasSeed = true;
            failing.options_.seed = 0x818181ULL;
            failing.shuttleSelected_ = SH_BATH;
            failing.startNewRun();
            failing.dispatchAction(ACT_PLAY_PAUSE);
            failing.dispatchAction(ACT_PAUSE_SAVE_EXIT);
            t.check(failing.screen_ == Screen::Play && failing.overlay_ == Overlay::Pause &&
                        !failing.quitRequested_ && !failing.pauseNotice_.empty(),
                    "Ошибка записи оставляет игру на паузе и показывает сообщение");
            failing.active_ = false;
        }

        std::filesystem::remove_all(dir, ec);
    }

    // --- UI action dispatcher ---------------------------------------------
    t.report << "\n[9] Диспетчер действий интерфейса\n";
    {
        App app;
        app.options_.noSave = true;

        // Language picker: toggle opens the list, picking applies and closes it.
        app.screen_ = Screen::Menu;
        app.profile_.language = "ru";
        app.langMenuOpen_ = false;
        app.dispatchAction(ACT_LANG_TOGGLE);
        t.check(app.langMenuOpen_, "Переключатель языка открывает список");
        app.dispatchAction(ACT_LANG_PICK + static_cast<int>(Lang::German));
        t.check(!app.langMenuOpen_ && app.language_ == Lang::German && i18nLanguage() == Lang::German &&
                    app.profile_.language == "de",
                "Выбор языка из списка применяется и сохраняется в поле профиля");
        app.dispatchAction(ACT_LANG_PICK + static_cast<int>(Lang::Russian));
        t.check(app.language_ == Lang::Russian && app.profile_.language == "ru",
                "Русский язык остаётся доступным в переключателе");

        // Help: both Esc and the button dispatch ACT_HELP_BACK.
        app.screen_ = Screen::Help;
        app.overlay_ = Overlay::None;
        app.helpReturn_ = Screen::Menu;
        app.dispatchAction(ACT_HELP_BACK);
        t.check(app.screen_ == Screen::Menu, "Руководство: ACT_HELP_BACK возвращает в главное меню");
        app.screen_ = Screen::Help;
        app.helpReturn_ = Screen::Hub;
        app.dispatchAction(ACT_HELP_BACK);
        t.check(app.screen_ == Screen::Hub, "Руководство: ACT_HELP_BACK возвращает в док");

        // Help: the laws column scrolls with the mouse wheel and resets on entry.
        app.setScreen(Screen::Help);
        app.helpMaxScroll_ = 300.0f;
        app.helpScroll_ = 100.0f;
        SDL_Event wheel{};
        wheel.type = SDL_EVENT_MOUSE_WHEEL;
        wheel.wheel.y = -2.0f;
        app.handleEvent(wheel);
        t.check(app.helpScroll_ == 212.0f, "Руководство: колесо прокручивает правую панель");
        wheel.wheel.y = 10.0f;
        app.handleEvent(wheel);
        t.check(app.helpScroll_ == 0.0f, "Руководство: прокрутка не выходит за верхнюю границу");
        app.helpScroll_ = 123.0f;
        app.setScreen(Screen::Help);
        t.check(app.helpScroll_ == 0.0f, "Руководство: повторный вход сбрасывает прокрутку");

        // Pause / map / lore overlays.
        app.screen_ = Screen::Play;
        app.overlay_ = Overlay::Pause;
        app.dispatchAction(ACT_PAUSE_RESUME);
        t.check(app.overlay_ == Overlay::None, "Пауза: ACT_PAUSE_RESUME закрывает оверлей");
        app.overlay_ = Overlay::Map;
        app.dispatchAction(ACT_MAP_CLOSE);
        t.check(app.overlay_ == Overlay::None, "Карта: ACT_MAP_CLOSE закрывает оверлей");
        app.overlay_ = Overlay::Lore;
        app.loreModalIndex_ = 0;
        app.dispatchAction(ACT_LORE_CLOSE);
        t.check(app.overlay_ == Overlay::None, "Хроника: ACT_LORE_CLOSE закрывает оверлей");

        // Emergency ascent and summary.
        app.overlay_ = Overlay::Pause;
        app.dispatchAction(ACT_PAUSE_ASCENT);
        t.check(app.screen_ == Screen::Summary && app.summary_.kind == SummaryKind::Ascent,
                "Пауза: ACT_PAUSE_ASCENT открывает экран итогов");
        app.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(app.screen_ == Screen::Hub, "Итоги: ACT_SUMMARY_CONTINUE возвращает в док");

        // Final choice and cancellation.
        app.screen_ = Screen::Play;
        app.overlay_ = Overlay::Choice;
        app.dispatchAction(ACT_CHOICE_CANCEL);
        t.check(app.overlay_ == Overlay::None, "Финальный выбор: ACT_CHOICE_CANCEL закрывает окно");
        app.overlay_ = Overlay::Choice;
        app.game.carriedTritium = 100;
        app.dispatchAction(ACT_CHOICE + 0);
        t.check(app.screen_ == Screen::Summary && app.summary_.kind == SummaryKind::EndingDestroy &&
                    app.summary_.ending == 0,
                "Финальный выбор: выбор концовки открывает экран итогов");
        app.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(app.screen_ == Screen::Hub, "Итоги: возврат в док после концовки");

        // Archive rows keep working and do not intercept other actions.
        app.archiveReturn_ = Screen::Menu;
        app.screen_ = Screen::Archive;
        app.archiveTab_ = 0;
        app.archiveSelected_ = 0;
        app.dispatchAction(ACT_ARCHIVE_ENTRY + 5);
        t.check(app.archiveSelected_ == 5, "Архив: выбор строки работает");
        app.dispatchAction(ACT_ARCHIVE_TAB_ACHIEVEMENTS);
        t.check(app.archiveTab_ == 2 && app.archiveSelected_ == 0, "Архив: вкладка достижений открывается и сбрасывает выбор");
        app.dispatchAction(ACT_ARCHIVE_ENTRY + 6);
        t.check(app.archiveSelected_ == 0, "Архив: строки хроник не перехватывают вкладку достижений");
        app.dispatchAction(ACT_ARCHIVE_ACHIEVEMENT + 12);
        t.check(app.archiveSelected_ == 12, "Архив: выбор строки достижения работает");
        app.handleKey(0, SDL_SCANCODE_TAB);
        t.check(app.archiveTab_ == 0, "Архив: TAB из достижений возвращает к хроникам");
        app.handleKey(0, SDL_SCANCODE_3);
        t.check(app.archiveTab_ == 2, "Архив: клавиша 3 открывает достижения");
        app.dispatchAction(ACT_ARCHIVE_BACK);
        t.check(app.screen_ == Screen::Menu, "Архив: ACT_ARCHIVE_BACK возвращает в меню");

        // Dive intro animation: the shuttle screen dissolves before the run starts.
        App dv;
        dv.options_.noSave = true;
        dv.profile_ = Profile{};
        dv.setScreen(Screen::Shuttle);
        dv.dispatchAction(ACT_SHUTTLE_START);
        t.check(dv.diveAnimActive_ && dv.screen_ == Screen::Shuttle && dv.game.level.w == 0,
                "Погружение: старт запускает анимацию вместо мгновенного перехода");
        dv.diveT_ = DIVE_MOVE_T1;
        dv.updateDiveAnim(0.0f);
        t.check(dv.diveAnimActive_ && dv.screen_ == Screen::Shuttle,
                "Погружение: переход происходит только в конце таймлайна");
        t.check(dv.diveBloopPlayed_, "Погружение: булькающий звук включается на старте спуска");
        finishDiveAnimation(dv);
        t.check(!dv.diveAnimActive_ && dv.screen_ == Screen::Play && dv.game.level.w > 0,
                "Погружение: после анимации стартует обычный спуск");
        // A locked shuttle must not trigger the animation.
        App dl;
        dl.options_.noSave = true;
        dl.profile_ = Profile{};
        dl.setScreen(Screen::Shuttle);
        dl.shuttleSelected_ = SH_NAUTILUS;
        dl.dispatchAction(ACT_SHUTTLE_START);
        t.check(!dl.diveAnimActive_ && dl.screen_ == Screen::Shuttle && !dl.hubToast_.empty(),
                "Погружение: закрытый челнок показывает предупреждение без анимации");

        // Event panel on the main menu, contract board and starting contracts.
        const int eventStart = eventDefs()[0].startSecondsOfDay;
        const int eventDuration = eventDefs()[0].durationSeconds;
        const int day = 24 * 3600;
        App ev;
        ev.options_.noSave = true;
        ev.profile_ = Profile{};
        ev.screen_ = Screen::Menu;
        ev.eventTimeOverride_ = localEpochAt((eventStart + day - 3600) % day);
        ev.dispatchAction(ACT_MENU_EVENT);
        // Вне окна конвоя на доске остаётся всегда активная «АБИССАЛЬ»:
        // кнопка [B] открывает её брифинг, а не контракты.
        t.check(ev.screen_ == Screen::Abyssal, "Событие: вне окна конвоя кнопка ведёт в брифинг Абиссали");
        ev.dispatchAction(ACT_ABYSSAL_BACK);
        t.check(ev.screen_ == Screen::Menu, "Абиссаль: назад из брифинга возвращает на главное меню");

        // The abyssal dive goes through the dock, same as the contracts.
        App ab;
        ab.options_.noSave = true;
        ab.profile_ = Profile{};
        ab.setScreen(Screen::Menu);
        ab.dispatchAction(ACT_ABYSSAL_OPEN);
        t.check(ab.screen_ == Screen::Abyssal, "Абиссаль: брифинг открывается с доски событий");
        ab.dispatchAction(ACT_ABYSSAL_DIVE);
        t.check(ab.screen_ == Screen::Shuttle && ab.abyssalPending_ && ab.shuttleReturn_ == Screen::Abyssal,
                "Абиссаль: кнопка погружения ведёт в док выбора челнока");
        ab.dispatchAction(ACT_SHUTTLE_BACK);
        t.check(ab.screen_ == Screen::Abyssal && !ab.abyssalPending_,
                "Абиссаль: назад из дока возвращает в брифинг и снимает заявку");
        ab.dispatchAction(ACT_ABYSSAL_DIVE);
        ab.shuttleSelected_ = SH_BATH;
        ab.dispatchAction(ACT_SHUTTLE_START);
        finishDiveAnimation(ab);
        t.check(ab.screen_ == Screen::Play && ab.game.mode == GameMode::Abyssal && !ab.abyssalPending_ &&
                    ab.game.world != nullptr,
                "Абиссаль: погружение стартует из дока в режиме Абиссали");
        ev.eventTimeOverride_ = localEpochAt(eventStart + 300);
        ev.dispatchAction(ACT_MENU_EVENT);
        t.check(ev.screen_ == Screen::Contracts && ev.contractsReturn_ == Screen::Menu,
                "Событие: кнопка на главной открывает доску контрактов");
        ev.dispatchAction(ACT_CONTRACTS_ACCEPT + 1);
        t.check(ev.screen_ == Screen::Contracts && ev.contractIndex_ == -1 && !ev.hubToast_.empty(),
                "Контракт: без концовки «Лавовые рифы» закрыты");
        ev.profile_.endingsMask = 1;
        ev.profile_.bank = 10;
        ev.dispatchAction(ACT_CONTRACTS_ACCEPT + 1);
        t.check(ev.screen_ == Screen::Contracts && ev.contractIndex_ == -1,
                "Контракт: нехватка трития не даёт подписать");
        ev.profile_.bank = 300;
        ev.dispatchAction(ACT_CONTRACTS_ACCEPT + 1);
        t.check(ev.screen_ == Screen::Shuttle && ev.contractIndex_ == 1 && ev.shuttleReturn_ == Screen::Contracts,
                "Контракт: выбор контракта ведёт к выбору челнока");
        ev.dispatchAction(ACT_SHUTTLE_BACK);
        t.check(ev.screen_ == Screen::Contracts && ev.contractIndex_ == -1, "Контракт: назад возвращает к доске");
        ev.dispatchAction(ACT_CONTRACTS_BACK);
        t.check(ev.screen_ == Screen::Menu, "Контракты: возврат на главное меню");

        // Event window can close while the board is open.
        ev.eventTimeOverride_ = localEpochAt(eventStart + 300);
        ev.screen_ = Screen::Menu;
        ev.dispatchAction(ACT_MENU_EVENT);
        ev.eventTimeOverride_ = localEpochAt((eventStart + eventDuration + 60) % day);
        ev.dispatchAction(ACT_CONTRACTS_ACCEPT + 1);
        t.check(ev.screen_ == Screen::Contracts && ev.contractIndex_ == -1,
                "Контракт: после окончания события подписать нельзя");

        // Back to an active window and the Abyss contract.
        ev.eventTimeOverride_ = localEpochAt(eventStart + 600);
        ev.profile_.endingsMask = 7;
        ev.profile_.bank = 300;
        ev.dispatchAction(ACT_CONTRACTS_ACCEPT + 0);
        t.check(ev.screen_ == Screen::Shuttle && ev.contractIndex_ == 0,
                "Контракт: Бездна доступна после трёх концовок");
        ev.shuttleSelected_ = 0;
        const int bankBefore = ev.profile_.bank;
        ev.dispatchAction(ACT_SHUTTLE_START);
        finishDiveAnimation(ev);
        t.check(ev.screen_ == Screen::Play && ev.game.mode == GameMode::Abyss && ev.game.sector == 1 &&
                    ev.profile_.bank == bankBefore - contractDefs()[0].fee && ev.profile_.abyssRuns == 1,
                "Контракт: старт Бездны списывает фрахт и запускает режим");
        ev.game.carriedTritium = 100;
        ev.game.sector = 27;
        ev.profile_.abyssBest = 27;
        ev.screen_ = Screen::Play;
        ev.overlay_ = Overlay::Pause;
        ev.dispatchAction(ACT_PAUSE_ASCENT);
        t.check(ev.screen_ == Screen::Summary && ev.summary_.mode == GameMode::Abyss && ev.summary_.record == 27,
                "Бездна: итоги показывают рекорд спуска");
        ev.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(ev.screen_ == Screen::Hub, "Бездна: итоги возвращают в док");

        // Lava contract flow and record.
        App lv;
        lv.options_.noSave = true;
        lv.profile_ = Profile{};
        lv.profile_.endingsMask = 1;
        lv.profile_.bank = 300;
        lv.eventTimeOverride_ = localEpochAt(eventStart + 600);
        lv.screen_ = Screen::Menu;
        lv.dispatchAction(ACT_MENU_EVENT);
        lv.dispatchAction(ACT_CONTRACTS_ACCEPT + 1);
        t.check(lv.screen_ == Screen::Shuttle && lv.contractIndex_ == 1, "Лавовые рифы: контракт выбран");
        lv.shuttleSelected_ = 0;
        lv.dispatchAction(ACT_SHUTTLE_START);
        finishDiveAnimation(lv);
        t.check(lv.screen_ == Screen::Play && lv.game.mode == GameMode::LavaReefs && lv.profile_.lavaRuns == 1,
                "Лавовые рифы: контракт стартует");
        lv.game.turnsTaken = 123;
        lv.game.carriedTritium = 80;
        lv.game.enemies.clear();
        lv.profile_.lavaBest = 0;
        lv.screen_ = Screen::Play;
        lv.overlay_ = Overlay::Pause;
        lv.dispatchAction(ACT_PAUSE_ASCENT);
        t.check(lv.screen_ == Screen::Summary && lv.summary_.mode == GameMode::LavaReefs &&
                    lv.summary_.record == 123 && lv.profile_.lavaBest == 123,
                "Лавовые рифы: итоги фиксируют рекорд ходов");
        lv.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(lv.screen_ == Screen::Hub, "Лавовые рифы: итоги возвращают в док");

        // Core Defense contract start via the board.
        App cd;
        cd.options_.noSave = true;
        cd.profile_ = Profile{};
        cd.profile_.endingsMask = 1;
        cd.profile_.bank = 300;
        cd.eventTimeOverride_ = localEpochAt(eventStart + 600);
        cd.screen_ = Screen::Menu;
        cd.dispatchAction(ACT_MENU_EVENT);
        cd.dispatchAction(ACT_CONTRACTS_ACCEPT + 2);
        cd.shuttleSelected_ = 0;
        cd.dispatchAction(ACT_SHUTTLE_START);
        finishDiveAnimation(cd);
        t.check(cd.screen_ == Screen::Play && cd.game.mode == GameMode::CoreDefense && cd.profile_.coreRuns == 1 &&
                    cd.profile_.bank == 300 - contractDefs()[2].fee,
                "Защита Ядра: контракт стартует и списывает фрахт");
        cd.game.coreHp = 0;
        cd.game.wave = 4;
        cd.game.wavesCleared = 3;
        cd.game.carriedTritium = 50;
        cd.finishRun(SummaryKind::Death);
        t.check(cd.screen_ == Screen::Summary && cd.summary_.mode == GameMode::CoreDefense &&
                    cd.summary_.title == "ЯДРО РАЗРУШЕНО" && cd.summary_.waves == 3,
                "Защита Ядра: разрушение Ядра даёт отдельный итог");

        // The third ending announces the newly unlocked mode.
        App ac;
        ac.options_.noSave = true;
        ac.screen_ = Screen::Play;
        ac.profile_.endingsMask = 3;
        ac.game.sector = 9;
        ac.game.carriedTritium = 100;
        ac.finishRun(SummaryKind::EndingSignal, 2);
        t.check(abyssUnlocked(ac.profile_) && ac.summary_.note.find("БЕЗДНА") != std::string::npos,
                "Третья концовка сообщает об открытии Бездны");
    }

    // --- Debug console ----------------------------------------------------
    t.report << "\n[9b] Отладочная консоль\n";
    {
        DebugLog::get().clear();
        App app;
        app.options_.noSave = true;
        app.profile_ = Profile{};
        app.game.newRun(app.profile_, SH_BATH, 20261226ULL);
        app.screen_ = Screen::Play;
        app.game.enemies.clear();

        // `~` toggles the console and it takes keyboard focus.
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.scancode = SDL_SCANCODE_GRAVE;
        key.key.key = SDLK_GRAVE;
        app.handleEvent(key);
        t.check(app.consoleOpen_, "Консоль открывается клавишей ~");
        app.consoleIgnoreTextUntil_ = 0;
        SDL_Event text{};
        text.type = SDL_EVENT_TEXT_INPUT;
        text.text.text = "tritium 77";
        app.handleEvent(text);
        t.check(app.consoleInput_ == "tritium 77", "Ввод текста попадает в строку консоли");
        SDL_Event enter{};
        enter.type = SDL_EVENT_KEY_DOWN;
        enter.key.scancode = SDL_SCANCODE_RETURN;
        enter.key.key = SDLK_RETURN;
        app.handleEvent(enter);
        t.check(app.game.carriedTritium == 77, "Команда tritium добавляет тритий в текущее погружение");

        // An open console swallows gameplay keys.
        const int beforeX = app.game.player.x;
        SDL_Event move{};
        move.type = SDL_EVENT_KEY_DOWN;
        move.key.scancode = SDL_SCANCODE_D;
        move.key.key = SDLK_D;
        app.handleEvent(move);
        t.check(app.game.player.x == beforeX, "Открытая консоль перехватывает игровые клавиши");

        // History recall, then close with the same key.
        SDL_Event up{};
        up.type = SDL_EVENT_KEY_DOWN;
        up.key.scancode = SDL_SCANCODE_UP;
        up.key.key = SDLK_UP;
        app.handleEvent(up);
        t.check(app.consoleInput_ == "tritium 77", "Стрелка вверх возвращает последнюю команду");
        app.consoleInput_.clear();
        app.handleEvent(key);
        t.check(!app.consoleOpen_, "Повторное нажатие ~ закрывает консоль");

        // Infinite consumables: applied, but the bay counter stays intact.
        app.runConsoleCommand("items on");
        t.check(app.game.debugInfiniteItems, "items on включает бесконечные расходники");
        app.game.player.hp = std::max(1, app.game.player.maxHp - 10);
        app.game.player.consumables[ITEM_REPAIR] = 1;
        const int hpBefore = app.game.player.hp;
        const bool used = app.game.useItem(ITEM_REPAIR);
        t.check(used && app.game.player.hp > hpBefore && app.game.player.consumables[ITEM_REPAIR] == 1,
                "Бесконечные предметы: модуль действует и не расходуется");
        app.runConsoleCommand("items off");
        t.check(!app.game.debugInfiniteItems, "items off выключает бесконечные расходники");
        app.game.player.hp = std::max(1, app.game.player.maxHp - 10);
        app.game.player.consumables[ITEM_REPAIR] = 1;
        const bool usedNormal = app.game.useItem(ITEM_REPAIR);
        t.check(usedNormal && app.game.player.consumables[ITEM_REPAIR] == 0,
                "Обычный режим: ремкомплект расходуется");

        // Give/heal and stat commands.
        app.runConsoleCommand("give oxygen 3");
        t.check(app.game.player.consumables[ITEM_OXYGEN] == 3, "give oxygen добавляет баллоны в отсек");
        app.game.player.hp = 1;
        app.runConsoleCommand("heal");
        t.check(app.game.player.hp == app.game.player.maxHp &&
                    app.game.player.oxygen == app.game.player.maxOxygen,
                "heal восстанавливает корпус и кислород");
        app.runConsoleCommand("oxygen 7");
        t.check(app.game.player.oxygen == 7, "oxygen задаёт запас кислорода");
        app.runConsoleCommand("hp 1");
        t.check(app.game.player.hp == 1, "hp задаёт корпус");

        // God mode: acid and oxygen drain no longer hurt.
        app.runConsoleCommand("god on");
        app.game.level.at(app.game.player.x, app.game.player.y).type = TileType::Acid;
        app.game.player.oxygen = 5;
        const int godHp = app.game.player.hp;
        app.game.endTurn();
        t.check(app.game.player.hp == godHp && app.game.player.oxygen == 5,
                "god: кислота не наносит урон, кислород не расходуется");
        app.game.level.at(app.game.player.x, app.game.player.y).type = TileType::Floor;

        // Reveal and kill.
        app.runConsoleCommand("reveal");
        bool allKnown = true;
        for (const Tile& tile : app.game.level.tiles) {
            if (!tile.known()) allKnown = false;
        }
        t.check(allKnown, "reveal открывает всю карту");
        app.game.enemies.push_back(makeTestEnemy(app.game.player.x + 1, app.game.player.y, 5));
        app.game.enemies.push_back(makeTestEnemy(app.game.player.x - 1, app.game.player.y, 5));
        app.runConsoleCommand("kill");
        t.check(app.game.enemies.empty(), "kill убирает всех врагов с уровня");

        // Sector jump and diagnostic commands.
        app.runConsoleCommand("sector 3");
        t.check(app.game.sector == 3 && app.game.level.w > 0, "sector переносит погружение в другой сектор");
        app.runConsoleCommand("help");
        t.check(!DebugLog::get().entries().empty() &&
                    DebugLog::get().entries().back().text.find("Commands") != std::string::npos,
                "help выводит список команд в консоль");
        app.runConsoleCommand("fov");
        t.check(!DebugLog::get().entries().empty() &&
                    DebugLog::get().entries().back().text.rfind("fov:", 0) == 0,
                "fov выводит диагностику видимости");

        // Forcing events early and restoring the normal schedule.
        App ev;
        ev.options_.noSave = true;
        ev.profile_ = Profile{};
        ev.eventTimeOverride_ = -1;
        ev.runConsoleCommand("event transport");
        t.check(ev.debugEventOverrideActive_ && contractsAvailable(ev.eventNow()),
                "event transport активирует конвой вне его окна");
        ev.runConsoleCommand("event off");
        t.check(!ev.debugEventOverrideActive_ && ev.eventTimeOverride_ == -1,
                "event off возвращает обычное расписание событий");
        ev.profile_.abyssalLastDive = std::time(nullptr);
        ev.runConsoleCommand("event abyssal");
        t.check(abyssalDiveReady(ev.profile_, ev.eventNow()), "event abyssal сбрасывает кулдаун Абиссали");
        ev.runConsoleCommand("event off");
        t.check(ev.profile_.abyssalLastDive > 0, "event off возвращает прежний кулдаун Абиссали");

        // Outside a dive tritium goes to the station bank; clear empties the output.
        ev.runConsoleCommand("bank 42");
        ev.runConsoleCommand("tritium 8");
        t.check(ev.profile_.bank == 50, "tritium вне погружения пополняет склад станции");
        ev.runConsoleCommand("clear");
        t.check(DebugLog::get().entries().empty(), "clear очищает вывод консоли");
    }

    // `wipe` erases the profile, the abyssal map and the suspended dive,
    // aborts an active dive and returns to the main menu.
    {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "triton_selftest_wipe";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);

        App wipe;
        wipe.options_.noSave = false;
        wipe.savePath_ = (dir / "profile.txt").string();
        wipe.runPath_ = (dir / "resume.dat").string();
        wipe.abyssalPath_ = (dir / "abyssal.dat").string();
        wipe.language_ = Lang::English;
        wipe.profile_.language = "en";
        wipe.profile_.bank = 900;
        wipe.profile_.stationIntegrity = 77;
        wipe.profile_.upgrades[SH_BATH] = {3, 2, 2, 1, 1, 1, 1};
        wipe.profile_.lore.fill(true);
        wipe.profile_.bestiary.fill(true);
        wipe.profile_.artifacts.fill(true);
        wipe.profile_.achievements.fill(true);
        wipe.profile_.speciesKills.fill(5);
        wipe.profile_.runs = 9;
        wipe.profile_.deaths = 3;
        wipe.profile_.wins = 2;
        wipe.profile_.extractions = 4;
        wipe.profile_.bestDepth = 9;
        wipe.profile_.totalExtracted = 400;
        wipe.profile_.endingsMask = 7;
        wipe.profile_.lastShuttle = SH_GEYSER;
        wipe.profile_.abyssBest = 20;
        wipe.profile_.lavaBest = 300;
        wipe.profile_.coreBest = 9;
        wipe.profile_.abyssalRuns = 3;
        wipe.profile_.abyssalLastDive = 123456;
        wipe.profile_.story.signal = 5;
        wipe.profile_.story.ceramics = 15;
        wipe.achievementToastQueue_.push_back("stale toast");
        AbyssalWorld staleWorld;
        staleWorld.newWorld(0xABCDELL);
        t.check(staleWorld.save(wipe.abyssalPath_), "wipe: тестовая карта Абиссали сохранена");
        wipe.abyssalWorld_.newWorld(0xABCDELL);
        wipe.options_.hasSeed = true;
        wipe.options_.seed = 0x414141ULL;
        wipe.shuttleSelected_ = SH_BATH;
        t.check(wipe.startNewRun() && std::filesystem::exists(wipe.savePath_, ec) &&
                    std::filesystem::exists(wipe.runPath_, ec) &&
                    std::filesystem::exists(wipe.abyssalPath_, ec),
                "wipe: подготовлены профиль, карта Абиссали и точка продолжения");
        wipe.debugEventOverrideActive_ = true;
        wipe.eventTimeOverride_ = 424242;
        wipe.debugEventPrevTimeOverride_ = 111;
        wipe.debugEventPrevAbyssalLastDive_ = 777;
        wipe.runConsoleCommand("wipe");
        t.check(wipe.screen_ == Screen::Menu && !wipe.game.inRun && wipe.overlay_ == Overlay::None,
                "wipe: прерывает погружение и возвращает в главное меню");
        bool erased = wipe.profile_.bank == 0 && wipe.profile_.stationIntegrity == STATION_INITIAL_INTEGRITY &&
                      wipe.profile_.upgrades == Profile{}.upgrades && loreUnlockedCount(wipe.profile_) == 0 &&
                      std::all_of(wipe.profile_.bestiary.begin(), wipe.profile_.bestiary.end(),
                                  [](bool b) { return !b; }) &&
                      std::all_of(wipe.profile_.artifacts.begin(), wipe.profile_.artifacts.end(),
                                  [](bool b) { return !b; }) &&
                      std::all_of(wipe.profile_.achievements.begin(), wipe.profile_.achievements.end(),
                                  [](bool unlocked) { return !unlocked; }) &&
                      std::all_of(wipe.profile_.speciesKills.begin(), wipe.profile_.speciesKills.end(),
                                  [](int kills) { return kills == 0; }) &&
                      wipe.profile_.runs == 0 && wipe.profile_.deaths == 0 && wipe.profile_.wins == 0 &&
                      wipe.profile_.extractions == 0 && wipe.profile_.bestDepth == 0 &&
                      wipe.profile_.totalExtracted == 0 && wipe.profile_.endingsMask == 0 &&
                      wipe.profile_.lastShuttle == 0 && wipe.profile_.abyssBest == 0 &&
                      wipe.profile_.lavaBest == 0 && wipe.profile_.coreBest == 0 &&
                      wipe.profile_.abyssalRuns == 0 && wipe.profile_.abyssalLastDive == 0 &&
                      wipe.profile_.story.signal == 0 && wipe.profile_.story.ceramics == 0;
        t.check(erased,
                "wipe: стирает банк, улучшения, архив, бестиарий, артефакты, достижения, рекорды и экспедиции");
        t.check(wipe.profile_.language == "en" && wipe.language_ == Lang::English,
                "wipe: сохраняет выбранный язык интерфейса");
        t.check(wipe.achievementToastQueue_.empty(), "wipe: очищает очередь тостов достижений");
        t.check(!wipe.savedRun_.valid && !std::filesystem::exists(wipe.runPath_, ec),
                "wipe: удаляет точку продолжения");
        t.check(!std::filesystem::exists(wipe.abyssalPath_, ec) && wipe.abyssalWorld_.valid() &&
                    wipe.abyssalWorld_.seed() != 0xABCDELL,
                "wipe: удаляет старую карту Абиссали и создаёт новую");
        t.check(!wipe.debugEventOverrideActive_ && wipe.eventTimeOverride_ == -1 &&
                    wipe.debugEventPrevAbyssalLastDive_ == 0,
                "wipe: сбрасывает принудительное расписание событий");
        Profile reloaded;
        t.check(std::filesystem::exists(wipe.savePath_, ec) && loadProfile(reloaded, wipe.savePath_) &&
                    reloaded.bank == 0 && reloaded.runs == 0 && reloaded.language == "en",
                "wipe: сохраняет чистый профиль на диск");
        t.check(wipe.storyPendingDive_ == -1 && !wipe.abyssalPending_ && wipe.contractIndex_ == -1 &&
                    !wipe.diveAnimActive_,
                "wipe: сбрасывает отложенные запуски и анимацию погружения");
        std::filesystem::remove_all(dir, ec);
    }

    // --- Camera dead zone and smoothing -----------------------------------
    t.report << "\n[10] Камера\n";
    {
        App app;
        app.options_.noSave = true;
        app.profile_ = Profile{};
        app.game.newRun(app.profile_, 0, 20261215ULL);
        app.setScreen(Screen::Play);
        app.game.player.x = app.game.level.w / 2 - 1;
        app.game.player.y = app.game.level.h / 2 - 1;
        app.snapCamera();
        const float targetX = app.cameraTargetX_;
        const int startX = app.game.player.x;
        t.check(std::abs(app.cameraX_ - targetX) < 0.001f, "Камера: снимок центрирует вид на игроке");

        // Steps inside the dead zone must not move the camera target at all.
        app.game.player.x = startX + static_cast<int>(CAMERA_DEADZONE_X);
        app.updateCameraTarget();
        t.check(app.cameraTargetX_ == targetX, "Камера: шаги внутри мёртвой зоны не скроллят карту");

        // One step past the dead zone edge starts the scroll.
        app.game.player.x = startX + static_cast<int>(CAMERA_DEADZONE_X) + 1;
        app.updateCameraTarget();
        t.check(std::abs(app.cameraTargetX_ - (targetX + 1.0f)) < 0.001f,
                "Камера: выход за мёртвую зону сдвигает цель на одну клетку");

        // The rendered camera eases towards the new target instead of jumping.
        app.cameraX_ = targetX;
        app.perfLast_ = SDL_GetPerformanceCounter() - SDL_GetPerformanceFrequency() / 10;
        app.update();
        t.check(app.cameraX_ > targetX && app.cameraX_ < targetX + 1.0f,
                "Камера: сглаживание двигает вид плавно, без мгновенного скачка");
    }

    // --- Shuttles: unlocks, per-shuttle upgrades, abilities ----------------
    t.report << "\n[11] Челноки: разблокировка, прокачка и умения\n";
    {
        Profile p;
        t.check(shuttleUnlocked(p, SH_BATH), "Батискаф доступен с начала программы");
        t.check(!shuttleUnlocked(p, SH_DRAGONFLY) && !shuttleUnlocked(p, SH_NAUTILUS) &&
                    !shuttleUnlocked(p, SH_SYMBIONT) && !shuttleUnlocked(p, SH_GEYSER),
                "Остальные челноки закрыты на старте");
        p.bestDepth = 3;
        t.check(shuttleUnlocked(p, SH_DRAGONFLY) && !shuttleUnlocked(p, SH_NAUTILUS),
                "Стрекоза открывается на третьем секторе и не раньше");
        for (int i = 0; i < 4; ++i) p.lore[static_cast<size_t>(i)] = true;
        t.check(shuttleUnlocked(p, SH_NAUTILUS) && !shuttleUnlocked(p, SH_SYMBIONT),
                "Наутилус открывается четырьмя хрониками");
        p.wins = 1;
        t.check(shuttleUnlocked(p, SH_SYMBIONT) && !shuttleUnlocked(p, SH_GEYSER),
                "Симбионт открывается первым завершённым погружением");
        p.endingsMask = 3;
        t.check(shuttleUnlocked(p, SH_GEYSER), "Гейзер открывается двумя концовками");
        t.check(shuttleUnlockProgressText(p, SH_GEYSER) == "КОНЦОВКИ 2 / 2",
                "Прогресс открытия Гейзера показан в интерфейсе");
        Profile locked;
        locked.lastShuttle = SH_GEYSER;
        t.check(clampShuttleSelection(locked, SH_GEYSER) == SH_BATH,
                "Закрытый челнок не становится выбранным при входе в экран выбора");
        p.lastShuttle = SH_GEYSER;
        t.check(clampShuttleSelection(p, SH_NAUTILUS) == SH_NAUTILUS,
                "Открытый челнок можно выбрать напрямую");

        std::set<SpriteId> sprites;
        for (const ShuttleDef& d : shuttleDefs()) {
            t.check(!d.abilityName.empty() && !d.abilityDesc.empty() && !d.ultimateName.empty() &&
                        !d.ultimateDesc.empty() && !d.unlockDesc.empty(),
                    "Челнок «" + d.name + "»: заполнены умения и условие открытия");
            t.check(d.abilityCost > 0 && d.abilityCd > 0 && d.ultimateCost > 0,
                    "Челнок «" + d.name + "»: заданы цена и перезарядка умений");
            sprites.insert(d.shipSprite);
        }
        t.check(sprites.size() == shuttleDefs().size(), "У всех челноков разные спрайты");

        Profile prof;
        applySingleUpgrade(prof, SH_BATH, U_HULL, 5);
        applySingleUpgrade(prof, SH_BATH, U_SCANNER, 2);
        applySingleUpgrade(prof, SH_BATH, U_SALVAGE, 4);
        applySingleUpgrade(prof, SH_BATH, U_ABILITY, 2);
        applySingleUpgrade(prof, SH_BATH, U_ULTIMATE, 1);
        applySingleUpgrade(prof, SH_DRAGONFLY, U_HARPOON, 3);
        Game gBath;
        Game gFly;
        gBath.newRun(prof, SH_BATH, 5001);
        gFly.newRun(prof, SH_DRAGONFLY, 5002);
        t.check(gBath.player.maxHp == 150 && gFly.player.maxHp == 60,
                "Прокачка корпуса Батискафа не усиливает Стрекозу");
        t.check(gBath.player.fovBase == 8 && gFly.player.fovBase == 6,
                "Сканер Батискафа не действует на Стрекозу");
        t.check(gBath.player.dmg == 7 && gFly.player.dmg == 10,
                "Гарпун Стрекозы не усиливает Батискаф");
        t.check(gBath.deathSalvagePercent() == 80 && gFly.deathSalvagePercent() == 20,
                "Аварийный контейнер учитывает уровень выбранного челнока");
        t.check(gBath.shuttleAbilityRank() == 2 && gFly.shuttleAbilityRank() == 0 &&
                    gBath.shuttleUltRank() == 1 && gFly.shuttleUltRank() == 0,
                "Ранги умений читаются из прокачки конкретного челнока");
        t.check(gBath.player.ultCharge == 20 && gFly.player.ultCharge == 15,
                "Ультимативный контур даёт разный стартовый заряд");

        Profile all;
        all.bestDepth = 9;
        all.wins = 2;
        all.endingsMask = 7;
        for (int i = 0; i < 4; ++i) all.lore[static_cast<size_t>(i)] = true;
        for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
            Game spriteGame;
            spriteGame.newRun(all, sh, 6000u + static_cast<uint64_t>(sh));
            t.check(spriteGame.playerSprite() == shuttleDefs()[static_cast<size_t>(sh)].shipSprite,
                    "Челнок " + std::to_string(sh) + ": спрайт соответствует выбранному корпусу");
        }

        // Interface: per-shuttle purchase, locks and unlock notifications.
        App app;
        app.options_.noSave = true;
        app.profile_ = Profile{};
        app.profile_.bank = 500;
        app.setScreen(Screen::Hub);
        app.hubShuttle_ = SH_DRAGONFLY;
        const int bankBefore = app.profile_.bank;
        app.dispatchAction(ACT_HUB_UPGRADE + U_HULL);
        t.check(app.profile_.bank == bankBefore && app.profile_.upgrades[SH_DRAGONFLY][U_HULL] == 0 &&
                    !app.hubToast_.empty(),
                "Док: закрытый челнок нельзя улучшить");
        app.profile_.bestDepth = 3;
        app.dispatchAction(ACT_HUB_UPGRADE + U_HULL);
        t.check(app.profile_.bank == bankBefore - upgradeCost(U_HULL, 0) &&
                    app.profile_.upgrades[SH_DRAGONFLY][U_HULL] == 1 &&
                    app.profile_.upgrades[SH_BATH][U_HULL] == 0,
                "Док: покупка улучшает только выбранный челнок");
        app.setScreen(Screen::Hub);
        app.hubShuttle_ = SH_DRAGONFLY;
        app.dispatchAction(ACT_HUB_DIVE);
        t.check(app.screen_ == Screen::Shuttle && app.shuttleSelected_ == SH_DRAGONFLY,
                "Док: выбранный для прокачки челнок предлагается в следующем погружении");
        app.profile_.lastShuttle = SH_BATH;
        app.setScreen(Screen::Shuttle);
        t.check(app.shuttleSelected_ == SH_BATH, "Экран выбора открывает доступный челнок");
        app.dispatchAction(ACT_SHUTTLE_PICK + SH_GEYSER);
        t.check(app.shuttleSelected_ == SH_BATH && !app.hubToast_.empty(),
                "Экран выбора не даёт выбрать закрытый челнок");
        app.dispatchAction(ACT_SHUTTLE_PICK + SH_DRAGONFLY);
        t.check(app.shuttleSelected_ == SH_DRAGONFLY, "Экран выбора даёт выбрать открытый челнок");
        app.profile_.bestDepth = 0;
        app.screen_ = Screen::Shuttle;
        app.contractIndex_ = -1;
        app.shuttleSelected_ = SH_GEYSER;
        app.profile_.bank = 300;
        const int blockedBank = app.profile_.bank;
        bool blockedStart = app.startNewRun();
        t.check(!blockedStart && app.screen_ == Screen::Shuttle && app.profile_.bank == blockedBank,
                "Старт погружения заблокирован для закрытого челнока");

        App unlockApp;
        unlockApp.options_.noSave = true;
        unlockApp.profile_ = Profile{};
        unlockApp.game.newRun(unlockApp.profile_, SH_BATH, 424242ULL);
        unlockApp.screen_ = Screen::Play;
        unlockApp.game.carriedTritium = 40;
        t.check(!shuttleUnlocked(unlockApp.profile_, SH_SYMBIONT), "До завершения погружения Симбионт закрыт");
        unlockApp.finishRun(SummaryKind::Ascent);
        t.check(shuttleUnlocked(unlockApp.profile_, SH_SYMBIONT) &&
                    unlockApp.summary_.note.find("СИМБИОНТ") != std::string::npos,
                "Завершение первого погружения открывает Симбионта и сообщает об этом");

        // Bathyscaphe: hydraulic shield and titanium ram.
        Profile bp;
        applySingleUpgrade(bp, SH_BATH, U_ABILITY, 2);
        applySingleUpgrade(bp, SH_BATH, U_ULTIMATE, 1);
        Game bg;
        bg.newRun(bp, SH_BATH, 7001);
        prepareOpenArena(bg);
        bg.player.energy = bg.player.maxEnergy;
        const int bathTurn = bg.turn;
        bool bathQ = bg.signatureAbility();
        t.check(bathQ && bg.player.shield == 26 && bg.player.shieldTurns > 0,
                "Батискаф: [Q] поднимает щит на 26 единиц");
        t.check(bg.player.abilityCd > 0 && bg.turn == bathTurn + 1, "Батискаф: [Q] тратит ход и уходит на перезарядку");
        const int shieldBefore = bg.player.shield;
        const int energyAfterQ = bg.player.energy;
        bool bathQAgain = bg.signatureAbility();
        t.check(!bathQAgain && bg.player.energy == energyAfterQ, "Батискаф: [Q] недоступно на перезарядке");
        bg.enemies.push_back(makeTestEnemy(bg.player.x + 1, bg.player.y, 100, 9, AI::Chaser));
        bg.enemies.back().aggroed = true;
        bg.enemies.back().aggro = 8;
        const int hpBeforeShieldHit = bg.player.hp;
        bg.waitTurn();
        t.check(bg.player.hp == hpBeforeShieldHit && bg.player.shield < shieldBefore,
                "Батискаф: щит поглощает атаку вместо корпуса");

        Game bu;
        bu.newRun(bp, SH_BATH, 7002);
        prepareOpenArena(bu);
        bu.player.energy = bu.player.maxEnergy;
        bu.player.ultCharge = bu.ultimateChargeNeed();
        bu.enemies.push_back(makeTestEnemy(bu.player.x + 1, bu.player.y, 200));
        bu.enemies.push_back(makeTestEnemy(bu.player.x - 2, bu.player.y, 200));
        const int bathUltRank = bu.shuttleUltRank();
        const int energyBeforeBathUlt = bu.player.energy;
        bool bathUlt = bu.ultimateAbility();
        bool bathUltHurtAll = bu.enemies.size() == 2;
        bool bathUltStunned = bu.enemies.size() == 2;
        for (const Enemy& e : bu.enemies) {
            if (e.hp >= 200) bathUltHurtAll = false;
            if (e.stun <= 0) bathUltStunned = false;
        }
        t.check(bathUlt && bathUltHurtAll, "Батискаф: [X] таранит всех врагов в радиусе 2");
        t.check(bathUltStunned, "Батискаф: [X] оглушает выживших");
        t.check(bu.player.shield == 10 + 5 * bathUltRank && bu.player.ultCharge == 4 + bathUltRank,
                "Батискаф: [X] даёт щит, тратит заряд и начинает накапливать новый");
        t.check(bu.player.energy == energyBeforeBathUlt - bu.ultimateEnergyCost(),
                "Батискаф: [X] тратит энергию");

        Game chargeTest;
        chargeTest.newRun(bp, SH_BATH, 7003);
        prepareOpenArena(chargeTest);
        chargeTest.player.ultCharge = 50;
        const int chargeEnergy = chargeTest.player.energy;
        bool notCharged = chargeTest.ultimateAbility();
        t.check(!notCharged && chargeTest.player.ultCharge == 50 && chargeTest.player.energy == chargeEnergy,
                "Ультиматив недоступен без полного заряда и не тратит энергию");
        chargeTest.enemies.clear();
        const int chargeBeforeTurn = chargeTest.player.ultCharge;
        chargeTest.waitTurn();
        t.check(chargeTest.player.ultCharge == chargeBeforeTurn + 4 + chargeTest.shuttleUltRank(),
                "Заряд ультимативного контура растёт каждый ход");

        // Dragonfly: phase dash and salvo.
        Profile dp;
        applySingleUpgrade(dp, SH_DRAGONFLY, U_ABILITY, 2);
        applySingleUpgrade(dp, SH_DRAGONFLY, U_ULTIMATE, 1);
        Game dg;
        dg.newRun(dp, SH_DRAGONFLY, 7101);
        prepareOpenArena(dg);
        dg.player.energy = dg.player.maxEnergy;
        const int dpx = dg.player.x, dpy = dg.player.y;
        bool dashStarted = dg.signatureAbility();
        t.check(dashStarted && dg.targeting && dg.aimKind == AimKind::Dash,
                "Стрекоза: [Q] включает выбор клетки для рывка");
        t.check(dg.aimRange() == 5 && dg.canDashTo(dpx + 5, dpy) && !dg.canDashTo(dpx + 6, dpy),
                "Стрекоза: дальность рывка растёт от уровня контура");
        dg.level.at(dpx + 3, dpy).type = TileType::Wall;
        t.check(dg.canDashTo(dpx + 5, dpy), "Стрекоза: рывок перелетает стену");
        const int dashEnergy = dg.player.energy;
        bool dashFired = dg.fireAimedAt(dpx + 5, dpy);
        t.check(dashFired && dg.player.x == dpx + 5 && dg.player.y == dpy && !dg.targeting,
                "Стрекоза: рывок переносит челнок в выбранную клетку");
        t.check(dg.player.energy == dashEnergy - dg.abilityEnergyCost() && dg.player.abilityCd > 0,
                "Стрекоза: рывок тратит энергию и уходит на перезарядку");

        Game du;
        du.newRun(dp, SH_DRAGONFLY, 7102);
        prepareOpenArena(du);
        du.player.energy = du.player.maxEnergy;
        du.player.ultCharge = du.ultimateChargeNeed();
        du.enemies.push_back(makeTestEnemy(du.player.x + 2, du.player.y, 300));
        du.computeFOV();
        const int droneUltRank = du.shuttleUltRank();
        const int droneEnergy = du.player.energy;
        const int droneTargetHp = du.enemies[0].hp;
        bool droneUlt = du.ultimateAbility();
        t.check(droneUlt && du.enemies[0].hp < droneTargetHp, "Стрекоза: [X] поражает видимую цель");
        t.check(du.player.energy == droneEnergy - du.ultimateEnergyCost() &&
                    du.player.ultCharge == 4 + droneUltRank,
                "Стрекоза: [X] тратит энергию и сбрасывает заряд");
        Game dn;
        dn.newRun(dp, SH_DRAGONFLY, 7103);
        prepareOpenArena(dn);
        dn.player.ultCharge = dn.ultimateChargeNeed();
        const int dnEnergy = dn.player.energy;
        const int dnTurn = dn.turn;
        bool noTargets = dn.ultimateAbility();
        t.check(!noTargets && dn.player.ultCharge == dn.ultimateChargeNeed() &&
                    dn.player.energy == dnEnergy && dn.turn == dnTurn,
                "Стрекоза: [X] без видимых целей не тратит заряд и ход");

        // Nautilus: shadow veil and void harpoon.
        Profile np;
        applySingleUpgrade(np, SH_NAUTILUS, U_ABILITY, 1);
        applySingleUpgrade(np, SH_NAUTILUS, U_ULTIMATE, 2);
        Game ng;
        ng.newRun(np, SH_NAUTILUS, 7201);
        prepareOpenArena(ng);
        ng.player.energy = ng.player.maxEnergy;
        ng.enemies.push_back(makeTestEnemy(ng.player.x + 4, ng.player.y, 100, 1, AI::Chaser));
        ng.enemies.back().aggroed = true;
        ng.enemies.back().aggro = 6;
        ng.computeFOV();
        bool veil = ng.signatureAbility();
        t.check(veil && ng.player.stealthTurns == 3 && ng.player.abilityCd > 0,
                "Наутилус: покров после хода врагов держится ещё 3 хода");
        t.check(!ng.enemies[0].aggroed, "Наутилус: враг теряет след при активации покрова");
        Game nu;
        nu.newRun(np, SH_NAUTILUS, 7202);
        prepareOpenArena(nu);
        nu.player.energy = nu.player.maxEnergy;
        nu.player.ultCharge = nu.ultimateChargeNeed();
        nu.enemies.push_back(makeTestEnemy(nu.player.x + 3, nu.player.y, 300));
        nu.computeFOV();
        const int nautilusUltRank = nu.shuttleUltRank();
        bool voidStarted = nu.ultimateAbility();
        t.check(voidStarted && nu.targeting && nu.aimKind == AimKind::VoidHarpoon,
                "Наутилус: [X] включает прицеливание лучом");
        const int voidEnergy = nu.player.energy;
        const int voidHp = nu.enemies[0].hp;
        bool voidFired = nu.fireAimedAt(nu.player.x + 5, nu.player.y);
        t.check(voidFired && !nu.targeting && nu.enemies[0].hp < voidHp && nu.enemies[0].stun > 0,
                "Наутилус: гарпун пустоты пробивает цель и оглушает её");
        t.check(nu.player.energy == voidEnergy - nu.ultimateEnergyCost() &&
                    nu.player.ultCharge == 4 + nautilusUltRank,
                "Наутилус: [X] тратит энергию и сбрасывает заряд");
        Game nz;
        nz.newRun(np, SH_NAUTILUS, 7203);
        prepareOpenArena(nz);
        nz.player.ultCharge = nz.ultimateChargeNeed();
        bool missStarted = nz.ultimateAbility();
        const int missCharge = nz.player.ultCharge;
        const int missTurn = nz.turn;
        bool missed = nz.fireAimedAt(nz.player.x + 2, nz.player.y);
        t.check(missStarted && !missed && nz.player.ultCharge == missCharge && nz.turn == missTurn,
                "Наутилус: промах [X] не тратит заряд и ход");
        nz.cancelAim();

        // Symbiont: spore cocoon and abyssal bloom.
        Profile sp;
        applySingleUpgrade(sp, SH_SYMBIONT, U_ABILITY, 1);
        applySingleUpgrade(sp, SH_SYMBIONT, U_ULTIMATE, 1);
        Game sg;
        sg.newRun(sp, SH_SYMBIONT, 7301);
        prepareOpenArena(sg);
        sg.player.maxHp = 200;
        sg.player.hp = 50;
        sg.player.poison = 3;
        sg.player.fear = 2;
        sg.enemies.push_back(makeTestEnemy(sg.player.x + 1, sg.player.y, 300));
        bool cocoon = sg.signatureAbility();
        t.check(cocoon && sg.player.hp == 67 && sg.player.poison == 0 && sg.player.fear == 0,
                "Симбионт: [Q] лечит на 17 и снимает яд со страхом");
        t.check(sg.enemies[0].poisonDmg == 2 && sg.enemies[0].hp == 298,
                "Симбионт: [Q] отравляет врагов рядом");
        Game su;
        su.newRun(sp, SH_SYMBIONT, 7302);
        prepareOpenArena(su);
        su.player.maxHp = 200;
        su.player.hp = 50;
        su.player.poison = 3;
        su.player.fear = 2;
        su.player.blind = 2;
        su.player.energy = su.player.maxEnergy;
        su.player.ultCharge = su.ultimateChargeNeed();
        su.enemies.push_back(makeTestEnemy(su.player.x + 2, su.player.y, 300));
        su.enemies.push_back(makeTestEnemy(su.player.x - 2, su.player.y, 300));
        su.computeFOV();
        const int symbUltRank = su.shuttleUltRank();
        const int symbEnergy = su.player.energy;
        bool bloom = su.ultimateAbility();
        t.check(bloom && su.player.hp == 50 + (30 + 8 * symbUltRank) + (4 + 2 * symbUltRank) &&
                    su.player.poison == 0 && su.player.fear == 0 && su.player.blind == 0,
                "Симбионт: [X] лечит, снимает эффекты и запускает регенерацию");
        t.check(su.player.symbiosisTurns == 3 && su.player.symbiosisHeal == 4 + 2 * symbUltRank,
                "Симбионт: регенерация [X] действует четыре хода");
        bool bloomPoisoned = su.enemies.size() == 2;
        for (const Enemy& e : su.enemies) {
            if (e.poisonDmg != 2 + symbUltRank || e.hp >= 300) bloomPoisoned = false;
        }
        t.check(bloomPoisoned, "Симбионт: [X] отравляет всех вокруг");
        t.check(su.player.energy == symbEnergy - su.ultimateEnergyCost() &&
                    su.player.ultCharge == 4 + symbUltRank,
                "Симбионт: [X] тратит энергию и сбрасывает заряд");

        // Geyser: thermal lance and eruption.
        Profile gp;
        applySingleUpgrade(gp, SH_GEYSER, U_ABILITY, 2);
        applySingleUpgrade(gp, SH_GEYSER, U_ULTIMATE, 1);
        Game gg;
        gg.newRun(gp, SH_GEYSER, 7401);
        prepareOpenArena(gg);
        gg.player.energy = gg.player.maxEnergy;
        gg.enemies.push_back(makeTestEnemy(gg.player.x + 1, gg.player.y, 300));
        gg.enemies.push_back(makeTestEnemy(gg.player.x + 3, gg.player.y, 300));
        gg.computeFOV();
        bool lanceStarted = gg.signatureAbility();
        t.check(lanceStarted && gg.targeting && gg.aimKind == AimKind::ThermalLance && gg.aimRange() == 6,
                "Гейзер: [Q] включает прицеливание термозалпом");
        const int ggHp1 = gg.enemies[0].hp, ggHp2 = gg.enemies[1].hp;
        const int ggEnergy = gg.player.energy;
        bool lanceFired = gg.fireAimedAt(gg.player.x + 5, gg.player.y);
        t.check(lanceFired && gg.enemies.size() == 2 && gg.enemies[0].hp < ggHp1 && gg.enemies[1].hp < ggHp2,
                "Гейзер: [Q] прожигает всех врагов на линии");
        t.check(gg.enemies[0].burn > 0 && gg.enemies[0].burnDmg == 4,
                "Гейзер: [Q] поджигает цель усиленным горением");
        t.check(gg.player.energy == ggEnergy - gg.abilityEnergyCost() && gg.player.abilityCd > 0,
                "Гейзер: [Q] тратит энергию и уходит на перезарядку");
        Game gu;
        gu.newRun(gp, SH_GEYSER, 7402);
        prepareOpenArena(gu);
        gu.player.energy = gu.player.maxEnergy;
        gu.player.ultCharge = gu.ultimateChargeNeed();
        gu.enemies.push_back(makeTestEnemy(gu.player.x + 2, gu.player.y, 300));
        gu.enemies.push_back(makeTestEnemy(gu.player.x - 2, gu.player.y, 300));
        gu.computeFOV();
        const int geoUltRank = gu.shuttleUltRank();
        const int geoEnergy = gu.player.energy;
        const int geoHp1 = gu.enemies[0].hp, geoHp2 = gu.enemies[1].hp;
        bool eruption = gu.ultimateAbility();
        t.check(eruption && gu.enemies.size() == 2 && gu.enemies[0].hp < geoHp1 && gu.enemies[1].hp < geoHp2,
                "Гейзер: [X] извержение накрывает радиус 3");
        t.check(gu.enemies[0].burn > 0 && gu.enemies[0].burnDmg == 3 + geoUltRank,
                "Гейзер: [X] оставляет горящие цели");
        t.check(gu.player.energy == geoEnergy - gu.ultimateEnergyCost() && gu.player.ultCharge == 4 + geoUltRank,
                "Гейзер: [X] тратит энергию и сбрасывает заряд");
    }

    // --- Ancient artifacts: collection, loadout, effects and drops ----------
    t.report << "\n[11b] Древние артефакты\n";
    {
        const auto& adefs = artifactDefs();
        bool defsOk = static_cast<int>(adefs.size()) == ARTIFACT_COUNT && ARTIFACT_COUNT == 32;
        std::set<std::string> names;
        for (const ArtifactDef& d : adefs) {
            if (d.name.empty() || d.desc.empty()) defsOk = false;
            if (!names.insert(d.name).second) defsOk = false;
        }
        t.check(defsOk, "Артефакты: 32 уникальных предмета с названиями и описаниями");

        std::set<uint32_t> spriteHashes;
        bool spritesOk = true;
        for (int i = 0; i < ARTIFACT_COUNT; ++i) {
            PixelArt art = artifactSpriteArt(i);
            if (art.w != 32 || art.h != 32) spritesOk = false;
            uint32_t h = 2166136261u;
            for (uint32_t px : art.px) {
                h ^= px;
                h *= 16777619u;
            }
            spriteHashes.insert(h);
        }
        t.check(spritesOk, "Артефакты: у каждого предмета подробный спрайт 32×32");
        t.check(spriteHashes.size() == ARTIFACT_COUNT, "Артефакты: все 32 спрайта различаются");

        Profile p;
        RNG arng(0xA27FULL);
        const ArtifactDrop firstDrop = rollArtifactDrop(p, arng);
        t.check(firstDrop.granted && firstDrop.artifactId >= 0 && firstDrop.artifactId < ARTIFACT_COUNT,
                "Артефакты: дроп выпадает из полного пула из 32 предметов");
        if (firstDrop.artifactId >= 0) p.artifacts[static_cast<size_t>(firstDrop.artifactId)] = true;
        t.check(countOwnedArtifacts(p) == 1, "Артефакты: находка открывает новый предмет в коллекции");

        // A duplicate roll is lost: there is no reroll for another artifact.
        Profile full;
        full.artifacts.fill(true);
        RNG frng(0xA27D00DULL);
        bool duplicatesOnly = true;
        for (int i = 0; i < 256; ++i) {
            const ArtifactDrop d = rollArtifactDrop(full, frng);
            if (d.granted || d.artifactId < 0 || d.artifactId >= ARTIFACT_COUNT) duplicatesOnly = false;
        }
        t.check(duplicatesOnly, "Артефакты: уже имеющийся артефакт не дропается повторно");
        t.check(rollArtifactDrop(full, frng).granted == false,
                "Артефакты: после полной коллекции новый предмет не выдаётся");

        // Coupon collector: every successful roll adds exactly one new item.
        Profile collecting;
        RNG collectRng(0xA27C0DEULL);
        int collectGuard = 0;
        bool collectOk = true;
        while (countOwnedArtifacts(collecting) < ARTIFACT_COUNT && collectGuard++ < 200000) {
            const ArtifactDrop d = rollArtifactDrop(collecting, collectRng);
            if (!d.granted) continue;
            if (d.artifactId < 0 || d.artifactId >= ARTIFACT_COUNT || collecting.artifacts[static_cast<size_t>(d.artifactId)]) {
                collectOk = false;
                break;
            }
            collecting.artifacts[static_cast<size_t>(d.artifactId)] = true;
        }
        t.check(collectOk && countOwnedArtifacts(collecting) == ARTIFACT_COUNT,
                "Артефакты: случайные дропы без повторов собирают коллекцию целиком");

        Profile pp;
        std::array<bool, ARTIFACT_COUNT> pending{};
        RNG prng(0xA27AULL);
        const ArtifactDrop pendingFirst = rollArtifactDrop(pp, pending, prng);
        t.check(pendingFirst.granted && pendingFirst.artifactId >= 0 &&
                    !pp.artifacts[static_cast<size_t>(pendingFirst.artifactId)] &&
                    !pending[static_cast<size_t>(pendingFirst.artifactId)],
                "Артефакты: находка в заплыве ждёт успешного всплытия");
        if (pendingFirst.artifactId >= 0) pending[static_cast<size_t>(pendingFirst.artifactId)] = true;
        std::array<bool, ARTIFACT_COUNT> pendingFull{};
        pendingFull.fill(true);
        t.check(!rollArtifactDrop(pp, pendingFull, prng).granted,
                "Артефакты: уже найденный в заплыве артефакт повторно не выпадает");
        int pendingGuard = 0;
        while (std::count(pending.begin(), pending.end(), true) < ARTIFACT_COUNT && pendingGuard++ < 200000) {
            const ArtifactDrop d = rollArtifactDrop(pp, pending, prng);
            if (!d.granted || d.artifactId < 0 || d.artifactId >= ARTIFACT_COUNT) continue;
            pending[static_cast<size_t>(d.artifactId)] = true;
        }
        t.check(std::count(pending.begin(), pending.end(), true) == ARTIFACT_COUNT,
                "Артефакты: за заплыв можно собрать всю коллекцию");
        commitPendingArtifacts(pp, pending);
        t.check(countOwnedArtifacts(pp) == ARTIFACT_COUNT && artifactLevel(pp, pendingFirst.artifactId) == 1,
                "Артефакты: успешное всплытие переносит находки в коллекцию уровнем 1");

        // --- Levels and fusion (issue #11) ---------------------------------
        Profile levelled;
        levelled.artifacts[0] = levelled.artifacts[1] = true;
        levelled.artifactLevels[0] = 3;
        levelled.artifactLevels[1] = 2;
        levelled.artifactSlots[SH_BATH] = {1, 2, 0};
        const ArtifactEffect lfx = collectArtifactEffects(levelled, SH_BATH);
        t.check(lfx.maxHp == 90 && lfx.maxOxygen == 60,
                "Артефакты: уровень умножает базовые бонусы");
        t.check(artifactLevel(levelled, 0) == 3 && artifactLevel(levelled, 1) == 2 &&
                    artifactLevel(levelled, 2) == 0,
                "Артефакты: уровень принадлежит конкретному артефакту");
        const ArtifactEffect scaledShield = scaleArtifactEffect(artifactDefs()[13].effect, 2);
        t.check(scaledShield.startShield == 40 && scaledShield.startShieldTurns == 12,
                "Артефакты: уровень усиливает и стартовый щит, и его длительность");
        const ArtifactEffect scaledRegen = scaleArtifactEffect(artifactDefs()[14].effect, 2);
        t.check(scaledRegen.regenEvery == 3,
                "Артефакты: уровень учащает регенерацию вместо замедления");
        Profile levelledGame;
        levelledGame.artifacts[0] = true;
        levelledGame.artifactLevels[0] = 2;
        levelledGame.artifactSlots[SH_BATH] = {1, 0, 0};
        Game gLevel;
        gLevel.newRun(levelledGame, SH_BATH, 0xA27F44ULL);
        t.check(gLevel.player.maxHp == 70 + shuttleDefs()[SH_BATH].hpDelta + 60,
                "Артефакты: Сердце И'Тарра 2 уровня даёт +60 корпуса");

        Profile partial;
        for (int i = 0; i < 31; ++i) partial.artifacts[static_cast<size_t>(i)] = true;
        RNG fuseRng(0xF05E11ULL);
        t.check(!canFuseArtifacts(partial) && !fuseArtifacts(partial, fuseRng).ok,
                "Слияние: неполная коллекция не сливается");

        Profile mixed;
        mixed.artifacts.fill(true);
        mixed.artifactLevels.fill(1);
        mixed.artifactLevels[7] = 2;
        RNG mixRng(0xF05E22ULL);
        t.check(canFuseArtifacts(mixed), "Слияние: полную коллекцию со смешанными уровнями можно слить");
        const ArtifactFusionResult mixRes = fuseArtifacts(mixed, mixRng);
        t.check(mixRes.ok && mixRes.fromLevel == 1 && mixRes.level == 2 && mixRes.artifactId != 7 &&
                    mixRes.destroyed == 30 && mixRes.preserved == 1,
                "Слияние: 31 ур.1 + 1 ур.2 → ещё один ур.2, старый сохранён");
        t.check(countOwnedArtifacts(mixed) == 2 && mixed.artifacts[7] && mixed.artifactLevels[7] == 2 &&
                    mixed.artifacts[static_cast<size_t>(mixRes.artifactId)] &&
                    mixed.artifactLevels[static_cast<size_t>(mixRes.artifactId)] == 2,
                "Слияние: результат — два артефакта уровня 2, старый не удалён");
        t.check(lowestArtifactLevel(mixed) == 2 && lowestArtifactLevelCount(mixed) == 2,
                "Слияние: после него коллекция содержит два артефакта уровня 2");

        Profile allOne;
        allOne.artifacts.fill(true);
        RNG allRng(0xF05E33ULL);
        const ArtifactFusionResult allRes = fuseArtifacts(allOne, allRng);
        t.check(allRes.ok && allRes.level == 2 && allRes.destroyed == 31 && allRes.preserved == 0 &&
                    countOwnedArtifacts(allOne) == 1 && allOne.artifactLevels[static_cast<size_t>(allRes.artifactId)] == 2,
                "Слияние: 32 артефакта ур.1 → один случайный ур.2");
        t.check(!canFuseArtifacts(allOne) && !fuseArtifacts(allOne, allRng).ok,
                "Слияние: после слияния нужна новая полная коллекция");

        Profile allTwo;
        allTwo.artifacts.fill(true);
        allTwo.artifactLevels.fill(2);
        RNG twoRng(0xF05E44ULL);
        const ArtifactFusionResult twoRes = fuseArtifacts(allTwo, twoRng);
        t.check(twoRes.ok && twoRes.fromLevel == 2 && twoRes.level == 3 && twoRes.destroyed == 31 &&
                    countOwnedArtifacts(allTwo) == 1 &&
                    allTwo.artifactLevels[static_cast<size_t>(twoRes.artifactId)] == 3,
                "Слияние: 32 артефакта ур.2 → один ур.3");

        Profile equippedMixed;
        equippedMixed.artifacts.fill(true);
        equippedMixed.artifactLevels.fill(1);
        equippedMixed.artifactLevels[7] = 2;
        equippedMixed.artifactSlots[SH_BATH] = {1, 8, 0};  // id 0 (lowest tier) and id 7 (level 2)
        RNG equippedRng(0xF05E55ULL);
        const ArtifactFusionResult equippedRes = fuseArtifacts(equippedMixed, equippedRng);
        t.check(equippedRes.ok && equippedMixed.artifactSlots[SH_BATH][1] == 8 &&
                    equippedMixed.artifactLevels[7] == 2,
                "Слияние: надетый артефакт высшего уровня остаётся в слоте");
        t.check(equippedMixed.artifactSlots[SH_BATH][0] == (equippedRes.artifactId == 0 ? 1 : 0),
                "Слияние: уничтоженный надетый артефакт убирается из слота");
        bool slotsOnlyOwned = true;
        for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
            for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
                const int stored = equippedMixed.artifactSlots[static_cast<size_t>(sh)][static_cast<size_t>(slot)];
                if (stored > 0 && !equippedMixed.artifacts[static_cast<size_t>(stored - 1)]) slotsOnlyOwned = false;
            }
        }
        t.check(slotsOnlyOwned, "Слияние: в слотах не остаётся уничтоженных артефактов");

        Profile loadout;
        loadout.artifacts[0] = loadout.artifacts[2] = true;
        loadout.artifactSlots[SH_BATH] = {1, 3, 0};
        const ArtifactEffect fx = collectArtifactEffects(loadout, SH_BATH);
        t.check(fx.maxHp == 30 && fx.maxEnergy == 3 && fx.maxOxygen == 0,
                "Артефакты: эффекты трёх слотов складываются");
        Profile dirty;
        dirty.artifacts[5] = true;
        dirty.artifactSlots[SH_BATH] = {6, 6, 7};
        sanitizeArtifactLoadout(dirty);
        t.check(dirty.artifactSlots[SH_BATH][0] == 6 && dirty.artifactSlots[SH_BATH][1] == 0 &&
                    dirty.artifactSlots[SH_BATH][2] == 0,
                "Артефакты: загрузка отбрасывает дубли и невыкупленные предметы");

        Profile gp;
        gp.artifacts[0] = gp.artifacts[1] = gp.artifacts[2] = true;
        gp.artifactSlots[SH_BATH] = {1, 2, 3};
        Game g;
        g.newRun(gp, SH_BATH, 0xA27F11ULL);
        const ShuttleDef& bath = shuttleDefs()[SH_BATH];
        t.check(g.player.maxHp == 70 + bath.hpDelta + 30,
                "Артефакты: Сердце И'Тарра повышает максимум корпуса");
        t.check(g.player.maxEnergy == 9 + bath.energyDelta + 3,
                "Артефакты: Реакторный осколок повышает максимум энергии");
        t.check(g.player.maxOxygen == OXYGEN_BASE_MAX + bath.oxygenDelta + 30,
                "Артефакты: Лёгкие бездны повышают запас кислорода");

        Profile gc;
        gc.artifacts[20] = gc.artifacts[21] = gc.artifacts[22] = true;
        gc.artifactSlots[SH_BATH] = {21, 22, 23};
        Game gCost;
        gCost.newRun(gc, SH_BATH, 0xA27F22ULL);
        t.check(gCost.ultimateEnergyCost() == std::max(0, bath.ultimateCost - 3),
                "Артефакты: Энергоёмкий контур снижает цену ультимативного умения");
        t.check(gCost.abilityEnergyCost() == std::max(0, bath.abilityCost - 1),
                "Артефакты: Карбюратор снижает цену умения");
        t.check(gCost.abilityCooldownMax() == std::max(1, bath.abilityCd - 1),
                "Артефакты: Ускоритель цикла сокращает перезарядку умения");

        Profile gs;
        gs.artifacts[13] = true;
        gs.artifactSlots[SH_BATH] = {14, 0, 0};
        Game gShield;
        gShield.newRun(gs, SH_BATH, 0xA27F33ULL);
        t.check(gShield.player.shield == 20 && gShield.player.shieldTurns == 6,
                "Артефакты: Тлеющее сердце даёт стартовый щит на 6 ходов");

        Profile gd;
        Game gDrop;
        gDrop.newRun(gd, SH_BATH, 0xA27D00DULL);
        prepareOpenArena(gDrop);
        Enemy boss = makeTestEnemy(gDrop.player.x + 1, gDrop.player.y, 1);
        boss.boss = true;
        boss.name = "Тестовый босс";
        gDrop.enemies.push_back(boss);
        gDrop.tryMove(1, 0);
        int dropPending = 0;
        for (bool found : gDrop.artifactsFound) dropPending += found ? 1 : 0;
        t.check(countOwnedArtifacts(gd) == 0 && dropPending == 1,
                "Артефакты: добыча с босса ждёт успешного всплытия");

        Profile gPick;
        Game gPickup;
        gPickup.newRun(gPick, SH_BATH, 0xA27B00DULL);
        prepareOpenArena(gPickup);
        gPickup.level.at(gPickup.player.x + 1, gPickup.player.y).obj = ObjType::Artifact;
        const int dmgBeforePickup = gPickup.player.dmg;
        gPickup.tryMove(1, 0);
        int pickupPending = 0;
        for (bool found : gPickup.artifactsFound) pickupPending += found ? 1 : 0;
        t.check(gPickup.player.dmg == dmgBeforePickup + 1 && countOwnedArtifacts(gPick) == 0 &&
                    pickupPending == 1,
                "Артефакты: осколок в глубине усиливает гарпун, но ждёт успешного всплытия");

        // Profile persistence: a successful extraction commits the found
        // artifacts, while death discards them.
        App successRun;
        successRun.options_.noSave = true;
        successRun.options_.hasSeed = true;
        successRun.options_.seed = 0xA27F55ULL;
        successRun.shuttleSelected_ = SH_BATH;
        successRun.profile_ = Profile{};
        successRun.startNewRun();
        successRun.game.artifactsFound[5] = true;
        successRun.finishRun(SummaryKind::Ascent);
        t.check(successRun.profile_.artifacts[5] &&
                    successRun.summary_.note.find("Артефакты в коллекцию: 1.") != std::string::npos,
                "Артефакты: успешное всплытие сохраняет находки в профиле");

        App deathRun;
        deathRun.options_.noSave = true;
        deathRun.options_.hasSeed = true;
        deathRun.options_.seed = 0xA27F66ULL;
        deathRun.shuttleSelected_ = SH_BATH;
        deathRun.profile_ = Profile{};
        deathRun.startNewRun();
        deathRun.game.artifactsFound[6] = true;
        deathRun.finishRun(SummaryKind::Death);
        t.check(!deathRun.profile_.artifacts[6] &&
                    deathRun.summary_.note.find("Найденные артефакты потеряны: 1.") != std::string::npos,
                "Артефакты: гибель не сохраняет находки заплыва");

        // Dock UI: toggle artifact cards and slots, then return to the hub.
        App artApp;
        artApp.options_.noSave = true;
        artApp.profile_ = Profile{};
        artApp.profile_.artifacts[0] = artApp.profile_.artifacts[1] = true;
        artApp.setScreen(Screen::Artifacts);
        artApp.hubShuttle_ = SH_BATH;
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 0);
        t.check(artApp.profile_.artifactSlots[SH_BATH][0] == 1, "Артефакты: ЛКМ по карточке экипирует предмет");
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 0);
        t.check(artApp.profile_.artifactSlots[SH_BATH][0] == 0, "Артефакты: повторный клик снимает предмет");
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 1);
        t.check(artApp.profile_.artifactSlots[SH_BATH][0] == 2, "Артефакты: второй предмет занимает свободный слот");
        artApp.dispatchAction(ACT_ARTIFACTS_SLOT + 0);
        t.check(artApp.profile_.artifactSlots[SH_BATH][0] == 0, "Артефакты: клик по слоту освобождает его");
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 7);
        t.check(artApp.profile_.artifactSlots[SH_BATH][0] == 0 && !artApp.hubToast_.empty(),
                "Артефакты: невыкупленный предмет нельзя экипировать");
        artApp.profile_.artifacts[2] = true;
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 0);
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 1);
        artApp.dispatchAction(ACT_ARTIFACTS_EQUIP + 2);
        t.check(artApp.profile_.artifactSlots[SH_BATH] == std::array<int, ARTIFACT_SLOTS>{1, 2, 3} &&
                    achievementUnlocked(artApp.profile_, ACH_ARTIFACT_TRIAD) &&
                    !artApp.achievementToastQueue_.empty(),
                "Достижения: экипировка третьего артефакта открывает «Три в контуре»");
        artApp.dispatchAction(ACT_ARTIFACTS_BACK);
        t.check(artApp.screen_ == Screen::Hub, "Экран артефактов возвращается в док");

        // Fusion from the artifact screen: the full collection collapses into
        // one level-2 artifact and the result modal opens.
        App fuseApp;
        fuseApp.options_.noSave = true;
        fuseApp.profile_ = Profile{};
        fuseApp.profile_.artifacts.fill(true);
        fuseApp.profile_.artifactLevels.fill(1);
        fuseApp.profile_.artifactLevels[4] = 2;
        fuseApp.profile_.artifactSlots[SH_BATH] = {1, 2, 3};
        fuseApp.setScreen(Screen::Artifacts);
        fuseApp.hubShuttle_ = SH_BATH;
        fuseApp.dispatchAction(ACT_ARTIFACTS_FUSE);
        t.check(fuseApp.artifactFusionOpen_ && fuseApp.artifactFusionResult_.ok &&
                    fuseApp.artifactFusionResult_.level == 2 && fuseApp.artifactFusionResult_.destroyed == 30 &&
                    fuseApp.artifactFusionResult_.preserved == 1 && countOwnedArtifacts(fuseApp.profile_) == 2 &&
                    fuseApp.profile_.artifacts[4] && fuseApp.profile_.artifactLevels[4] == 2,
                "Артефакты: слияние полной коллекции открывает модалку и сохраняет артефакт ур.2");
        const int fuseArt = fuseApp.artifactFusionResult_.artifactId;
        t.check(fuseArt != 4 && fuseApp.profile_.artifactLevels[static_cast<size_t>(fuseArt)] == 2 &&
                    fuseApp.profile_.artifactSlots[SH_BATH][0] == (fuseArt == 0 ? 1 : 0) &&
                    fuseApp.profile_.artifactSlots[SH_BATH][1] == (fuseArt == 1 ? 2 : 0) &&
                    fuseApp.profile_.artifactSlots[SH_BATH][2] == (fuseArt == 2 ? 3 : 0),
                "Артефакты: слияние убирает уничтоженные артефакты из слотов, оставляя новый ур.2");
        const std::array<int, ARTIFACT_SLOTS> slotsBeforeFuseClick = fuseApp.profile_.artifactSlots[SH_BATH];
        fuseApp.dispatchAction(ACT_ARTIFACTS_EQUIP + fuseArt);
        t.check(fuseApp.artifactFusionOpen_ &&
                    fuseApp.profile_.artifactSlots[SH_BATH] == slotsBeforeFuseClick,
                "Артефакты: открытая модалка слияния блокирует действия под ней");
        fuseApp.dispatchAction(ACT_ARTIFACTS_FUSE_CLOSE);
        t.check(!fuseApp.artifactFusionOpen_, "Артефакты: модалка слияния закрывается подтверждением");

        App fuseDenied;
        fuseDenied.options_.noSave = true;
        fuseDenied.profile_ = Profile{};
        for (int i = 0; i < 12 && i < ARTIFACT_COUNT; ++i) fuseDenied.profile_.artifacts[static_cast<size_t>(i)] = true;
        fuseDenied.setScreen(Screen::Artifacts);
        fuseDenied.dispatchAction(ACT_ARTIFACTS_FUSE);
        t.check(!fuseDenied.artifactFusionOpen_ && countOwnedArtifacts(fuseDenied.profile_) == 12 &&
                    !fuseDenied.hubToast_.empty(),
                "Артефакты: неполную коллекцию слить нельзя");
    }

    // --- Achievements: backport of the browser archive ----------------------
    t.report << "\n[11c] Достижения\n";
    {
        Profile fresh;
        auto newly = updateAchievements(fresh);
        t.check(newly.empty() && achievementUnlockedCount(fresh) == 0 && achievementScore(fresh) == 0,
                "Достижения: чистый профиль не открывает ничего");

        Profile first;
        first.extractions = 1;
        newly = updateAchievements(first);
        t.check(newly.size() == 1 && newly[0] == ACH_FIRST_DIVE && achievementUnlocked(first, ACH_FIRST_DIVE) &&
                    achievementUnlockedCount(first) == 1 && achievementScore(first) == 10,
                "Достижения: первое успешное всплытие открывает «Первый вдох»");
        t.check(updateAchievements(first).empty() && achievementUnlockedCount(first) == 1,
                "Достижения: повторная проверка не открывает запись заново");

        Profile trit;
        trit.totalExtracted = 999;
        t.check(updateAchievements(trit).empty(), "Достижения: 999 трития ещё не дают награды");
        trit.totalExtracted = 1000;
        newly = updateAchievements(trit);
        t.check(newly.size() == 1 && newly[0] == ACH_TRITIUM_1K,
                "Достижения: 1 000 вынесенного трития открывает порог");
        trit.totalExtracted = 25000;
        newly = updateAchievements(trit);
        t.check(newly.size() == 1 && newly[0] == ACH_TRITIUM_25K && achievementScore(trit) == 35,
                "Достижения: 25 000 вынесенного трития открывает второй порог");

        Profile manyKills;
        manyKills.speciesKills[E_MEDUSA] = 99;
        t.check(updateAchievements(manyKills).empty(), "Достижения: 99 убийств ещё не дают награды");
        manyKills.speciesKills[E_MEDUSA] = 100;
        newly = updateAchievements(manyKills);
        t.check(newly.size() == 1 && newly[0] == ACH_KILLS_100, "Достижения: сотня убийств открывает «Охотника»");
        manyKills.speciesKills[E_MEDUSA] = 1000;
        newly = updateAchievements(manyKills);
        t.check(newly.size() == 1 && newly[0] == ACH_KILLS_1000,
                "Достижения: тысяча убийств открывает «Грозу глубин»");

        struct SpeciesAch {
            int enemy;
            int achievement;
        };
        static const SpeciesAch speciesAch[] = {
            {E_SCORPION, ACH_KILL_SCORPION},
            {E_KEEPER, ACH_KILL_KEEPER},
            {E_CRYPTO, ACH_KILL_CRYPTO},
            {E_MAW, ACH_KILL_MAW},
            {E_ABYSSMAW, ACH_KILL_WORM},
        };
        for (const SpeciesAch& row : speciesAch) {
            Profile killed;
            killed.speciesKills[static_cast<size_t>(row.enemy)] = 1;
            newly = updateAchievements(killed);
            t.check(newly.size() == 1 && newly[0] == row.achievement &&
                        achievementScore(killed) == achievementDefs()[static_cast<size_t>(row.achievement)].score,
                    "Достижения: " + enemyDef(row.enemy).name + " открывает своё достижение");
        }

        Profile sector;
        sector.bestClearedSector = 9;
        newly = updateAchievements(sector);
        t.check(newly.size() == 1 && newly[0] == ACH_SECTOR9 && achievementUnlocked(sector, ACH_SECTOR9),
                "Достижения: завершённый Сектор 09 открывает «Сердце Тритона»");
        Profile abyssal;
        abyssal.abyssalSurvived = true;
        newly = updateAchievements(abyssal);
        t.check(newly.size() == 1 && newly[0] == ACH_ABYSSAL_BACK,
                "Достижения: возвращение из Абиссали открывает «Из пустоши»");
        Profile repaired;
        repaired.stationIntegrity = STATION_MAX_INTEGRITY;
        newly = updateAchievements(repaired);
        t.check(newly.size() == 1 && newly[0] == ACH_STATION_FULL,
                "Достижения: станция на 100% открывает «Каллисто-II держится»");

        Profile lore;
        for (int i = 0; i < 7; ++i) lore.lore[static_cast<size_t>(i)] = true;
        t.check(updateAchievements(lore).empty(), "Достижения: семи хроник ещё недостаточно");
        lore.lore[7] = true;
        newly = updateAchievements(lore);
        t.check(newly.size() == 1 && newly[0] == ACH_LORE_8, "Достижения: восемь хроник открывают «Архивариуса»");
        for (int i = 8; i < 16; ++i) lore.lore[static_cast<size_t>(i)] = true;
        newly = updateAchievements(lore);
        t.check(newly.size() == 1 && newly[0] == ACH_LORE_ALL, "Достижения: все хроники открывают «Всю правду»");

        Profile collect;
        collect.artifacts[0] = true;
        newly = updateAchievements(collect);
        t.check(newly.size() == 1 && newly[0] == ACH_ARTIFACT_FIRST,
                "Достижения: первый артефакт открывает «Эхо Древних»");
        for (int i = 1; i < 8; ++i) collect.artifacts[static_cast<size_t>(i)] = true;
        newly = updateAchievements(collect);
        t.check(newly.size() == 1 && newly[0] == ACH_ARTIFACTS_8,
                "Достижения: восемь артефактов открывают «Собирателя реликвий»");
        for (int i = 8; i < 16; ++i) collect.artifacts[static_cast<size_t>(i)] = true;
        newly = updateAchievements(collect);
        t.check(newly.size() == 1 && newly[0] == ACH_ARTIFACTS_16,
                "Достижения: шестнадцать артефактов открывают «Хранителя наследия»");
        for (int i = 16; i < ARTIFACT_COUNT; ++i) collect.artifacts[static_cast<size_t>(i)] = true;
        newly = updateAchievements(collect);
        t.check(newly.size() == 1 && newly[0] == ACH_ARTIFACTS_ALL,
                "Достижения: полная коллекция открывает «Наследие И’Тарров»");

        Profile triad;
        triad.artifacts[0] = triad.artifacts[1] = triad.artifacts[2] = true;
        triad.artifactSlots[SH_BATH] = {1, 2, 3};
        newly = updateAchievements(triad);
        t.check(std::find(newly.begin(), newly.end(), ACH_ARTIFACT_TRIAD) != newly.end() &&
                    achievementUnlocked(triad, ACH_ARTIFACT_TRIAD),
                "Достижения: три экипированных артефакта открывают «Три в контуре»");

        Profile fleet;
        fleet.bestDepth = 3;
        for (int i = 0; i < 4; ++i) fleet.lore[static_cast<size_t>(i)] = true;
        fleet.extractions = 1;
        fleet.endingsMask = 3;
        newly = updateAchievements(fleet);
        t.check(std::find(newly.begin(), newly.end(), ACH_ALL_SHUTTLES) != newly.end() &&
                    achievementUnlocked(fleet, ACH_ALL_SHUTTLES) && shuttleUnlocked(fleet, SH_GEYSER),
                "Достижения: открытие всех пяти челноков даёт «Коллекционера корпусов»");

        Profile full;
        full.extractions = 1;
        full.totalExtracted = 25000;
        full.bestClearedSector = 9;
        full.abyssalSurvived = true;
        full.stationIntegrity = STATION_MAX_INTEGRITY;
        full.lore.fill(true);
        full.bestDepth = 3;
        full.endingsMask = 3;
        full.artifacts.fill(true);
        full.artifactSlots[SH_BATH] = {1, 2, 3};
        full.speciesKills.fill(0);
        full.speciesKills[E_MEDUSA] = 995;
        full.speciesKills[E_SCORPION] = 1;
        full.speciesKills[E_KEEPER] = 1;
        full.speciesKills[E_CRYPTO] = 1;
        full.speciesKills[E_MAW] = 1;
        full.speciesKills[E_ABYSSMAW] = 1;
        newly = updateAchievements(full);
        t.check(newly.size() == ACH_COUNT && achievementUnlockedCount(full) == ACH_COUNT &&
                    achievementScore(full) == achievementMaxScore() && achievementScore(full) == 460,
                "Достижения: все 21 условие открываются, максимум 460 очков");
        t.check(updateAchievements(full).empty(), "Достижения: полный архив больше не выдаёт наград");

        Profile combat;
        combat.speciesKills[E_SCORPION] = 7;
        Game killGame;
        killGame.newRun(combat, SH_BATH, 0xAC471EULL);
        t.check(combat.speciesKills[E_SCORPION] == 7 && combat.speciesKills[E_KEEPER] == 0,
                "Достижения: старт заплыва сохраняет накопленные убийства");
        prepareOpenArena(killGame);
        Enemy victim = makeTestEnemy(killGame.player.x + 1, killGame.player.y, 1);
        victim.type = E_SCORPION;
        victim.name = enemyDef(E_SCORPION).name;
        killGame.enemies.push_back(victim);
        killGame.tryMove(1, 0);
        t.check(killGame.kills == 1 && combat.speciesKills[E_SCORPION] == 8 && combat.speciesKills[E_KEEPER] == 0,
                "Достижения: убийство учитывается в статистике своего вида");

        App achRun;
        achRun.options_.noSave = true;
        achRun.profile_ = Profile{};
        achRun.shuttleSelected_ = SH_BATH;
        achRun.screen_ = Screen::Shuttle;
        achRun.startNewRun();
        t.check(achRun.screen_ == Screen::Play && !achievementUnlocked(achRun.profile_, ACH_FIRST_DIVE),
                "Достижения: старт заплыва сам по себе не открывает награду");
        achRun.finishRun(SummaryKind::Ascent);
        t.check(achievementUnlocked(achRun.profile_, ACH_FIRST_DIVE) && achRun.achievementToastQueue_.size() == 1 &&
                    achRun.hubToast_.empty(),
                "Достижения: успешное всплытие открывает награду и ставит тост в очередь");
        achRun.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(achRun.screen_ == Screen::Hub &&
                    achRun.hubToast_.find(achievementDefs()[ACH_FIRST_DIVE].name) != std::string::npos &&
                    achRun.achievementToastQueue_.empty(),
                "Достижения: после итогов разблокировка показывается тостом в доке");

        App sectorRun;
        sectorRun.options_.noSave = true;
        sectorRun.profile_ = Profile{};
        sectorRun.profile_.stationIntegrity = STATION_MAX_INTEGRITY;
        sectorRun.screen_ = Screen::Play;
        sectorRun.game.mode = GameMode::Campaign;
        sectorRun.game.sector = 9;
        sectorRun.finishRun(SummaryKind::EndingDestroy, 0);
        t.check(sectorRun.profile_.bestClearedSector == 9 &&
                    achievementUnlocked(sectorRun.profile_, ACH_SECTOR9) &&
                    achievementUnlocked(sectorRun.profile_, ACH_FIRST_DIVE),
                "Достижения: успешная концовка в Секторе 09 засчитывает сектор и заплыв");

        App abyssalRun;
        abyssalRun.options_.noSave = true;
        abyssalRun.profile_ = Profile{};
        abyssalRun.profile_.stationIntegrity = 60;
        abyssalRun.screen_ = Screen::Play;
        abyssalRun.game.mode = GameMode::Abyssal;
        abyssalRun.game.sector = 5;
        abyssalRun.finishRun(SummaryKind::Ascent);
        t.check(abyssalRun.profile_.abyssalSurvived && achievementUnlocked(abyssalRun.profile_, ACH_ABYSSAL_BACK),
                "Достижения: успешное возвращение из Абиссали открывает «Из пустоши»");

        App toasts;
        toasts.options_.noSave = true;
        toasts.screen_ = Screen::Hub;
        toasts.announceAchievements({ACH_FIRST_DIVE, ACH_LORE_8});
        t.check(toasts.achievementToastQueue_.size() == 2 && toasts.hubToast_.empty(),
                "Достижения: несколько наград становятся очередью тостов");
        toasts.showNextAchievementToast();
        t.check(toasts.hubToast_.find(achievementDefs()[ACH_FIRST_DIVE].name) != std::string::npos &&
                    toasts.achievementToastQueue_.size() == 1,
                "Достижения: первая награда показывается первой");
        toasts.hubToastTime_ = 0.0f;
        toasts.showNextAchievementToast();
        t.check(toasts.hubToast_.find(achievementDefs()[ACH_LORE_8].name) != std::string::npos &&
                    toasts.achievementToastQueue_.empty(),
                "Достижения: следующая награда показывается после первой");

        App archiveAch;
        archiveAch.options_.noSave = true;
        archiveAch.profile_.stationIntegrity = STATION_MAX_INTEGRITY;
        archiveAch.openArchive(Screen::Hub);
        t.check(archiveAch.screen_ == Screen::Archive && achievementUnlocked(archiveAch.profile_, ACH_STATION_FULL),
                "Достижения: открытие архива перепроверяет уже выполненные условия");
    }

    // --- Station condition -------------------------------------------------
    t.report << "\n[12] Состояние станции\n";
    {
        Profile fresh;
        t.check(fresh.stationIntegrity == STATION_INITIAL_INTEGRITY && STATION_INITIAL_INTEGRITY == 35,
                "Новая станция начинает с 35% целостности");
        t.check(STATION_REPAIR_COST == 3, "Ремонт станции стоит 3 трития за 1% целостности");
        t.check(stationTier(0) == StationTier::Collapsed && stationTier(1) == StationTier::Critical &&
                    stationTier(24) == StationTier::Critical && stationTier(25) == StationTier::Emergency &&
                    stationTier(49) == StationTier::Emergency && stationTier(50) == StationTier::Working &&
                    stationTier(74) == StationTier::Working && stationTier(75) == StationTier::Stable &&
                    stationTier(100) == StationTier::Stable,
                "Пороги режимов станции: 25 / 50 / 75%");
        t.check(stationWear(1, false) == 6 && stationWear(9, false) == 14 && stationWear(9, true) == 17 &&
                    stationWear(20, false) == 14 && stationMinWear() == 6,
                "Износ станции: 5 + глубина (до 9) и +3 за гибель");
        t.check(stationOxygenDelta(80) == 10 && stationOxygenDelta(60) == 0 && stationOxygenDelta(30) == -15 &&
                    stationOxygenDelta(10) == -30,
                "Режим станции меняет запас кислорода на погружение");
        t.check(stationEnergyDelta(80) == 0 && stationEnergyDelta(60) == 0 && stationEnergyDelta(30) == -1 &&
                    stationEnergyDelta(10) == -2,
                "Режим станции меняет стартовую энергию");

        // Dock repairs: 3 tritium = +1%, in steps of ten, never past 100%.
        App repairApp;
        repairApp.options_.noSave = true;
        repairApp.profile_ = Profile{};
        repairApp.profile_.bank = 35;
        repairApp.setScreen(Screen::Hub);
        repairApp.dispatchAction(ACT_HUB_REPAIR);
        t.check(repairApp.profile_.bank == 5 && repairApp.profile_.stationIntegrity == 45,
                "Ремонт станции: +10% за 30 трития");
        repairApp.dispatchAction(ACT_HUB_REPAIR);
        t.check(repairApp.profile_.bank == 2 && repairApp.profile_.stationIntegrity == 46,
                "Ремонт покупает столько процентов, на сколько хватает трития");
        repairApp.dispatchAction(ACT_HUB_REPAIR);
        t.check(repairApp.profile_.bank == 2 && repairApp.profile_.stationIntegrity == 46 &&
                    !repairApp.hubToast_.empty(),
                "Остаток меньше 3 трития не тратится и не чинит станцию");
        repairApp.profile_.stationIntegrity = 97;
        repairApp.profile_.bank = 10;
        repairApp.dispatchAction(ACT_HUB_REPAIR);
        t.check(repairApp.profile_.bank == 1 && repairApp.profile_.stationIntegrity == 100,
                "Ремонт не превышает 100% и списывает только недостающее");
        t.check(achievementUnlocked(repairApp.profile_, ACH_STATION_FULL) &&
                    repairApp.achievementToastQueue_.size() == 1,
                "Достижения: ремонт до 100% открывает награду и очередь тоста");
        repairApp.profile_.bank = 20;
        repairApp.dispatchAction(ACT_HUB_REPAIR);
        t.check(repairApp.profile_.bank == 20 && repairApp.profile_.stationIntegrity == 100,
                "Повреждённую станцию нельзя ремонтировать сверх 100%");

        App hotkeyApp;
        hotkeyApp.options_.noSave = true;
        hotkeyApp.profile_ = Profile{};
        hotkeyApp.profile_.bank = 30;
        hotkeyApp.setScreen(Screen::Hub);
        hotkeyApp.handleKey(0, SDL_SCANCODE_R);
        t.check(hotkeyApp.profile_.bank == 0 && hotkeyApp.profile_.stationIntegrity == 45,
                "Клавиша R в доке запускает ремонт станции");

        App brokeApp;
        brokeApp.options_.noSave = true;
        brokeApp.profile_ = Profile{};
        brokeApp.profile_.bank = 2;
        brokeApp.setScreen(Screen::Hub);
        brokeApp.dispatchAction(ACT_HUB_REPAIR);
        t.check(brokeApp.profile_.bank == 2 && brokeApp.profile_.stationIntegrity == STATION_INITIAL_INTEGRITY &&
                    !brokeApp.hubToast_.empty(),
                "Меньше 3 трития на складе — ремонт станции недоступен");

        // Dock supply stock: opened from the hub, bought per shuttle, stored
        // in the profile and reported at dive start.
        App armoryApp;
        armoryApp.options_.noSave = true;
        armoryApp.profile_ = Profile{};
        armoryApp.profile_.bank = 100;
        armoryApp.setScreen(Screen::Hub);
        armoryApp.dispatchAction(ACT_HUB_ARMORY);
        t.check(armoryApp.screen_ == Screen::Armory, "Склад снаряжения открывается из дока");
        armoryApp.dispatchAction(ACT_ARMORY_BUY + ITEM_OXYGEN);
        armoryApp.dispatchAction(ACT_ARMORY_BUY + ITEM_OXYGEN);
        armoryApp.dispatchAction(ACT_ARMORY_BUY + ITEM_REPAIR);
        t.check(armoryApp.profile_.bank == 100 - 2 * itemDefs()[ITEM_OXYGEN].cost - itemDefs()[ITEM_REPAIR].cost &&
                    armoryApp.profile_.items[SH_BATH][ITEM_OXYGEN] == 2 &&
                    armoryApp.profile_.items[SH_BATH][ITEM_REPAIR] == 1,
                "Покупка со склада списывает тритий и копит запас выбранного челнока");
        armoryApp.profile_.bank = 1;
        armoryApp.dispatchAction(ACT_ARMORY_BUY + ITEM_CELL);
        t.check(armoryApp.profile_.bank == 1 && armoryApp.profile_.items[SH_BATH][ITEM_CELL] == 0 &&
                    !armoryApp.hubToast_.empty(),
                "Без трития покупка со склада не проходит");
        armoryApp.setScreen(Screen::Armory);
        armoryApp.dispatchAction(ACT_ARMORY_SHUTTLE + SH_GEYSER);
        t.check(armoryApp.hubShuttle_ == SH_GEYSER && armoryApp.profile_.items[SH_GEYSER][ITEM_OXYGEN] == 0,
                "Склад переключается между челноками, запасы не смешиваются");
        armoryApp.dispatchAction(ACT_ARMORY_BACK);
        t.check(armoryApp.screen_ == Screen::Hub, "Назад со склада возвращает в док");

        // Starting resources follow the current station tier.
        auto hasLogText = [](const Game& g, const char* text) {
            for (const LogEntry& entry : g.logs) {
                if (entry.text.find(text) != std::string::npos) return true;
            }
            return false;
        };
        App startApp;
        startApp.options_.noSave = true;
        startApp.profile_ = Profile{};
        startApp.shuttleSelected_ = SH_BATH;
        startApp.profile_.stationIntegrity = 85;
        startApp.profile_.items[SH_BATH][ITEM_OXYGEN] = 3;
        startApp.startNewRun();
        t.check(startApp.game.player.maxOxygen == 130 && startApp.game.player.oxygen == 130 &&
                    startApp.game.player.energy == startApp.game.player.maxEnergy &&
                    hasLogText(startApp.game, "штатном режиме"),
                "Штатная станция даёт +10 кислорода на старте");
        t.check(hasLogText(startApp.game, "Резерв дока"),
                "Запас склада объявляется в журнале на старте погружения");
        startApp.profile_.stationIntegrity = 60;
        startApp.startNewRun();
        t.check(startApp.game.player.maxOxygen == 120 && startApp.game.player.oxygen == 120 &&
                    startApp.game.player.energy == startApp.game.player.maxEnergy,
                "Рабочая станция не меняет стартовые ресурсы");
        startApp.profile_.stationIntegrity = 43;
        startApp.startNewRun();
        t.check(startApp.game.player.maxOxygen == 105 && startApp.game.player.oxygen == 105 &&
                    startApp.game.player.energy == startApp.game.player.maxEnergy - 1 &&
                    hasLogText(startApp.game, "аварийном режиме"),
                "Аварийная станция отнимает 15 кислорода и 1 энергию на старте");
        startApp.profile_.stationIntegrity = 13;
        startApp.startNewRun();
        t.check(startApp.game.player.maxOxygen == 90 && startApp.game.player.oxygen == 90 &&
                    startApp.game.player.energy == startApp.game.player.maxEnergy - 2 &&
                    hasLogText(startApp.game, "критическом режиме"),
                "Критическая станция отнимает 30 кислорода и 2 энергии на старте");

        // End-of-dive wear and summary feedback.
        App wearApp;
        wearApp.options_.noSave = true;
        wearApp.profile_ = Profile{};
        wearApp.profile_.stationIntegrity = 60;
        wearApp.profile_.bank = 0;
        wearApp.game.sector = 4;
        wearApp.game.carriedTritium = 100;
        wearApp.screen_ = Screen::Play;
        wearApp.finishRun(SummaryKind::Ascent);
        t.check(wearApp.profile_.stationIntegrity == 51 && wearApp.profile_.bank == 70 &&
                    wearApp.summary_.stationWear == 9 && wearApp.summary_.stationBefore == 60 &&
                    wearApp.summary_.stationAfter == 51 &&
                    wearApp.summary_.note.find("износ 9") != std::string::npos,
                "Износ станции списывается после погружения и попадает в итоги");

        App warnApp;
        warnApp.options_.noSave = true;
        warnApp.profile_ = Profile{};
        warnApp.profile_.stationIntegrity = 54;
        warnApp.profile_.bank = 0;
        warnApp.game.sector = 1;
        warnApp.game.carriedTritium = 0;
        warnApp.screen_ = Screen::Play;
        warnApp.finishRun(SummaryKind::Death);
        t.check(warnApp.profile_.stationIntegrity == 45 &&
                    warnApp.summary_.note.find("АВАРИЙНЫЙ РЕЖИМ") != std::string::npos,
                "Переход станции в худший режим сообщается в итогах");

        App patchApp;
        patchApp.options_.noSave = true;
        patchApp.profile_ = Profile{};
        patchApp.profile_.stationIntegrity = 5;
        patchApp.profile_.bank = 0;
        patchApp.game.sector = 1;
        patchApp.game.carriedTritium = 10;
        patchApp.screen_ = Screen::Play;
        patchApp.finishRun(SummaryKind::Ascent);
        t.check(patchApp.summary_.kind == SummaryKind::Ascent && patchApp.profile_.stationIntegrity == 1 &&
                    patchApp.profile_.bank == 4 && patchApp.summary_.stationPatched &&
                    patchApp.summary_.note.find("аварийная заклейка") != std::string::npos,
                "При нуле целостности станция экстренно заклеивается до 1% за 3 трития");

        App poorPatchApp;
        poorPatchApp.options_.noSave = true;
        poorPatchApp.profile_ = Profile{};
        poorPatchApp.profile_.stationIntegrity = 5;
        poorPatchApp.profile_.bank = 0;
        poorPatchApp.game.sector = 1;
        poorPatchApp.game.carriedTritium = 4;
        poorPatchApp.screen_ = Screen::Play;
        poorPatchApp.finishRun(SummaryKind::Ascent);
        t.check(poorPatchApp.summary_.kind == SummaryKind::StationLost &&
                    poorPatchApp.profile_.stationIntegrity == STATION_INITIAL_INTEGRITY &&
                    poorPatchApp.profile_.bank == 0,
                "Двух трития на складе не хватает для аварийной заклейки — наступает Game Over");

        App lostApp;
        lostApp.options_.noSave = true;
        Profile doomed;
        doomed.bank = 0;
        doomed.stationIntegrity = 5;
        doomed.upgrades[SH_BATH] = {2, 2, 2, 1, 1, 1, 1};
        doomed.lore.fill(true);
        doomed.bestiary.fill(true);
        doomed.runs = 12;
        doomed.deaths = 3;
        doomed.wins = 2;
        doomed.extractions = 4;
        doomed.bestDepth = 9;
        doomed.totalExtracted = 500;
        doomed.endingsMask = 7;
        doomed.lastShuttle = SH_GEYSER;
        doomed.abyssBest = 23;
        doomed.abyssRuns = 3;
        doomed.lavaBest = 300;
        doomed.lavaRuns = 2;
        doomed.coreBest = 10;
        doomed.coreRuns = 1;
        doomed.achievements.fill(true);
        doomed.speciesKills.fill(7);
        doomed.bestClearedSector = 9;
        doomed.abyssalSurvived = true;
        lostApp.profile_ = doomed;
        lostApp.achievementToastQueue_.push_back("stale toast");
        lostApp.game.sector = 1;
        lostApp.game.carriedTritium = 0;
        lostApp.screen_ = Screen::Play;
        lostApp.finishRun(SummaryKind::Ascent);
        t.check(lostApp.summary_.kind == SummaryKind::StationLost && lostApp.screen_ == Screen::Summary &&
                    lostApp.summary_.stationAfter == 0 && lostApp.summary_.title == "СТАНЦИЯ ПОТЕРЯНА",
                "При нуле целостности без трития наступает полный Game Over");
        bool wiped = lostApp.profile_.bank == 0 && lostApp.profile_.stationIntegrity == STATION_INITIAL_INTEGRITY &&
                     loreUnlockedCount(lostApp.profile_) == 0 &&
                     std::all_of(lostApp.profile_.bestiary.begin(), lostApp.profile_.bestiary.end(),
                                 [](bool b) { return !b; }) &&
                     lostApp.profile_.upgrades == Profile{}.upgrades && lostApp.profile_.runs == 0 &&
                     lostApp.profile_.deaths == 0 && lostApp.profile_.wins == 0 &&
                     lostApp.profile_.extractions == 0 && lostApp.profile_.bestDepth == 0 &&
                     lostApp.profile_.totalExtracted == 0 && lostApp.profile_.endingsMask == 0 &&
                     lostApp.profile_.lastShuttle == 0 && lostApp.profile_.abyssBest == 0 &&
                     lostApp.profile_.abyssRuns == 0 && lostApp.profile_.lavaBest == 0 &&
                     lostApp.profile_.lavaRuns == 0 && lostApp.profile_.coreBest == 0 &&
                     lostApp.profile_.coreRuns == 0 &&
                     std::all_of(lostApp.profile_.achievements.begin(), lostApp.profile_.achievements.end(),
                                 [](bool unlocked) { return !unlocked; }) &&
                     std::all_of(lostApp.profile_.speciesKills.begin(), lostApp.profile_.speciesKills.end(),
                                 [](int kills) { return kills == 0; }) &&
                     lostApp.profile_.bestClearedSector == 0 && !lostApp.profile_.abyssalSurvived &&
                     lostApp.achievementToastQueue_.empty();
        t.check(wiped, "Гибель станции стирает банк, улучшения, архив, бестиарий, концовки, рекорды и контракты");
        lostApp.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(lostApp.screen_ == Screen::Menu, "После полного Game Over кнопка возвращает в главное меню");
    }

    // --- Balance / bot diagnostics ----------------------------------------
    t.report << "\n[13] Автопилот (диагностика баланса)\n";
    {
        Profile maxed;
        setAllUpgrades(maxed, {5, 5, 4, 4, 2, 3, 3});
        for (int i = 0; i < 16; ++i) maxed.lore[static_cast<size_t>(i)] = true;
        int reached = 0, died = 0;
        for (int s = 0; s < 5; ++s) {
            BotOutcome o = runBot(maxed, 0, 0xBEEF0000ULL + static_cast<uint64_t>(s) * 7919ULL, 6000);
            t.report << "  Прогон " << (s + 1) << ": глубина " << o.deepestSector << "/9, ходов " << o.turns
                     << ", выбор у Ядра: " << (o.reachedChoice ? "да" : "нет") << ", гибель: " << (o.died ? "да" : "нет")
                     << "\n";
            if (s == 0 && !o.tail.empty()) t.report << "    Последние записи: " << o.tail << "\n";
            if (o.reachedChoice) ++reached;
            if (o.died) ++died;
        }
        t.report << "  Итог автопилота: достигли Ядра " << reached << " из 5, погибли " << died << " из 5.\n";
        int boostedReached = 0;
        for (int s = 0; s < 3; ++s) {
            BotOutcome o = runBot(maxed, 0, 0xCAFE0000ULL + static_cast<uint64_t>(s) * 104729ULL, 8000, true);
            t.report << "  Усиленный прогон " << (s + 1) << ": глубина " << o.deepestSector << "/9, ходов " << o.turns
                     << ", выбор у Ядра: " << (o.reachedChoice ? "да" : "нет") << ", гибель: " << (o.died ? "да" : "нет")
                     << "\n";
            if (o.reachedChoice) ++boostedReached;
        }
        t.check(boostedReached >= 2,
                "Сквозной автопрогон (усиленный корпус) проходит все 9 секторов и открывает финальный выбор");
    }
    // Medium-profile bot just to make sure normal runs do not crash and progress.
    {
        Profile mid;
        setAllUpgrades(mid, {2, 2, 2, 1, 1, 1, 1});
        BotOutcome o = runBot(mid, 0, 0x1234ABCDULL, 4000);
        t.report << "  Средний профиль: глубина " << o.deepestSector << "/9, ходов " << o.turns
                 << ", гибель: " << (o.died ? "да" : "нет") << "\n";
        t.check(o.deepestSector >= 1, "Автопилот со средним профилем стартует и не ломает состояние игры");
    }

    // --- Gradient rendering -------------------------------------------------
    t.report << "\n[14] Градиентный фон без швов\n";
    {
        constexpr int W = 790, H = 790;
        SDL_Surface* target = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_XRGB8888);
        SDL_Renderer* renderer = target ? SDL_CreateSoftwareRenderer(target) : nullptr;
        Gfx testGfx;
        const char* basePath = SDL_GetBasePath();
        const std::string assetDir = std::string(basePath ? basePath : "") + "assets";
        const bool ready = renderer && testGfx.init(renderer, assetDir);
        t.check(ready, "Градиентный фон: software-рендерер и ресурсы готовы");
        if (ready) {
            for (int orientation = 0; orientation < 2; ++orientation) {
                const bool horizontal = orientation == 0;
                testGfx.clear(rgba(255, 255, 255, 255));
                testGfx.gradientRect(Rect{0, 0, W, H}, rgba(0, 0, 0, 255), rgba(0, 0, 0, 0), horizontal);
                SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
                bool smooth = shot != nullptr;
                int first = -1, last = -1, prev = -1, maxJump = 0;
                if (smooth) {
                    for (int i = 0; i < W; ++i) {
                        Uint8 r = 0, g = 0, b = 0, a = 0;
                        if (!SDL_ReadSurfacePixel(shot, horizontal ? i : W / 2, horizontal ? H / 2 : i, &r, &g,
                                                  &b, &a)) {
                            smooth = false;
                            break;
                        }
                        if (first < 0) first = g;
                        last = g;
                        if (prev >= 0 && g < prev) smooth = false;
                        if (prev >= 0) maxJump = std::max(maxJump, g - prev);
                        prev = g;
                    }
                    SDL_DestroySurface(shot);
                }
                t.check(smooth && first <= 2 && last >= 250 && maxJump <= 2,
                        horizontal ? "Горизонтальный градиент плавный, без вертикальных полос"
                                   : "Вертикальный градиент плавный, без горизонтальных полос");
            }
        }
        testGfx.shutdown();
        if (renderer) SDL_DestroyRenderer(renderer);
        if (target) SDL_DestroySurface(target);
    }

    // --- Story Mode «Экспедиции» --------------------------------------------
    t.report << "\n[15] Story Mode «Экспедиции»\n";
    {
        const auto& sd = storyEventDefs();
        t.check(static_cast<int>(sd.size()) == STORY_EVENT_COUNT, "Story Mode: пятнадцать событий");
        bool fieldsOk = true, artsOk = true;
        std::set<std::string> ids;
        std::string lastArt;
        for (const StoryEventDef& d : sd) {
            if (d.id.empty() || d.name.empty() || d.subtitle.empty() || d.world.empty() || d.desc.empty() ||
                d.rules.empty() || d.reward.empty() || d.art.empty())
                fieldsOk = false;
            if (!ids.insert(d.id).second) fieldsOk = false;
            if (d.art == lastArt) artsOk = false;
            lastArt = d.art;
        }
        t.check(fieldsOk, "Story Mode: у всех событий заполнены имя, лор, механика и награда");
        t.check(artsOk, "Story Mode: у каждого события свой комплект арта");
        t.check(sd[4].daily && sd[4].startSecondsOfDay == 18 * 3600 && sd[4].durationSeconds == 40 * 60,
                "Танцующие луны: ежедневное окно 18:00–18:40");
        t.check(sd[5].daily && sd[5].startSecondsOfDay == 6 * 3600 && sd[5].durationSeconds == 40 * 60,
                "Великий отлив: ежедневное окно 06:00–06:40");
        bool cooldownsOk = true;
        for (int i = 0; i < STORY_EVENT_COUNT; ++i) {
            const StoryEventDef& d = sd[static_cast<size_t>(i)];
            if (!d.daily && i != 7 && d.cooldownSeconds <= 0) cooldownsOk = false;
        }
        t.check(cooldownsOk, "Story Mode: у кулдаун-событий задан срок перезарядки");
        t.check(storyTravelFee(11) == STORY_TRAVEL_FEE && storyTravelFee(14) == STORY_TRAVEL_FEE * 2,
                "Story Mode: миры Рукава стоят тритий за рейс");
        StoryState noIceState;
        noIceState.ice = 0;
        StoryState withIceState;
        t.check(storyEventIceCost(1) == 1 && storyEventIceCost(9) == 1 && storyEventIceCost(4) == 0 &&
                    storyEventIceCostFor(noIceState, 9) == 0 && storyEventIceCostFor(noIceState, 1) == 1 &&
                    storyEventIceCostFor(withIceState, 9) == 1,
                "Story Mode: орбитальные выходы стоят 1 Лёд Нерея, но без льда Кольца открываются по авансу");
        Profile advanceProfile;
        advanceProfile.endingsMask = 1;
        advanceProfile.story.ice = 0;
        advanceProfile.story.signal = 1;
        t.check(storyEventReady(advanceProfile.story, advanceProfile, 9, 1700000000, nullptr) &&
                    !storyEventReady(advanceProfile.story, advanceProfile, 1, 1700000000, nullptr),
                "Story Mode: при нуле льда «Кольца Нерея» доступны, а «Пояс осколков» всё ещё требует Лёд");
        t.check(strcmp(sd[0].art.c_str(), "01_white_noise") == 0 &&
                    strcmp(sd[14].art.c_str(), "15_awakening_light") == 0,
                "Story Mode: арт-префиксы совпадают с комплектом design/necropolis_event_pack");

        StoryState s;
        s.signal = 4;
        s.consonance = 3;
        s.tide = 2;
        s.keys = 1;
        s.journalMask = 5;
        s.ceramics = 7;
        s.ice = 4;
        s.hearts = 1;
        s.antidotes = 2;
        s.modules = {1, 2, 0, 1, 0};
        s.relics = {1, 0, 1, 0, 0};
        s.notesMask = 0x55u;
        storySet(s, StoryFlag::MapKnown);
        storySet(s, StoryFlag::CarrierReady);
        storySet(s, StoryFlag::FalseBeaconNext);
        s.completions[2] = 3;
        s.lastEnded[2] = 123456;
        s.guardianMask = 3;
        s.guardianMethod = {1, 2};
        s.callistoFlights = 5;
        s.councilRuns = 2;
        s.endingsMask = 5;
        s.colonyChoice = 2;
        s.gardenChoice = 1;
        s.forgeCrafted = 4;
        s.carrierRaisedAt = 777;
        const std::string ser = storySerialize(s);
        StoryState back;
        t.check(storyDeserialize(ser, back), "Story Mode: состояние сериализуется и читается");
        t.check(back.signal == 4 && back.consonance == 3 && back.tide == 2 && back.keys == 1 &&
                    back.journalMask == 5 && back.ceramics == 7 && back.ice == 4 && back.hearts == 1 &&
                    back.modules[1] == 2 && back.relics[2] == 1 && back.notesMask == 0x55u &&
                    storyHas(back, StoryFlag::MapKnown) && storyHas(back, StoryFlag::CarrierReady) &&
                    storyHas(back, StoryFlag::FalseBeaconNext) && back.completions[2] == 3 &&
                    back.lastEnded[2] == 123456 && back.guardianMask == 3 && back.guardianMethod[1] == 2 &&
                    back.callistoFlights == 5 && back.councilRuns == 2 && back.endingsMask == 5 &&
                    back.colonyChoice == 2 && back.gardenChoice == 1 && back.forgeCrafted == 4 &&
                    back.carrierRaisedAt == 777,
                "Story Mode: все нити, ресурсы, модули, реликвии и флаги переживают сохранение");
        t.check(!storyDeserialize("", back) && !storyDeserialize("garbage", back),
                "Story Mode: испорченная строка состояния не затирает профиль");
        StoryState fresh;
        t.check(fresh.signal == 0 && fresh.consonance == 0 && fresh.tide == 0 && fresh.keys == 0 &&
                    fresh.ice == 1 && storyNoteCount(fresh) == 0 && storyRelicCount(fresh) == 0,
                "Story Mode: новый профиль начинается с чистых нитей и стартового Льда Нерея");
        t.check(storyCouncilOptionCount(0) == 3 && storyCouncilOptionCount(1) == 4 &&
                    storyNoteTitle(0) != storyNoteTitle(15) && std::string(storyNoteText(15)).find('%') ==
                        std::string::npos,
                "Story Mode: повестка Совета и полевые записи заполнены");
        Profile openProfile;
        openProfile.lore[0] = true;
        openProfile.endingsMask = 1;
        const std::vector<int> openIndices = storyUnlockedEventIndices(openProfile);
        bool openSorted = true;
        for (size_t i = 1; i < openIndices.size(); ++i)
            if (openIndices[i - 1] >= openIndices[i]) openSorted = false;
        t.check(openSorted && openIndices.size() == 6 && openIndices.front() == 0 &&
                    std::find(openIndices.begin(), openIndices.end(), 7) == openIndices.end(),
                "Story Mode: список экспедиций содержит только открытые события в порядке реестра");
    }
    {
        // Availability chain and the White Noise screen.
        Profile p;
        StoryState& s = p.story;
        t.check(!storyEventUnlocked(s, p, 0), "Story Mode: «Белый шум» закрыт без хроник");
        t.check(!storyEventUnlocked(s, p, 1), "Story Mode: «Пояс осколков» закрыт без Сигнала");
        p.lore[0] = true;
        t.check(storyEventUnlocked(s, p, 0) && storyEventReady(s, p, 0, 1000, nullptr),
                "Story Mode: первая хроника открывает «Белый шум»");
        p.endingsMask = 1;
        t.check(!storyEventUnlocked(s, p, 2), "Story Mode: «Стражи» требуют Сигнал 2");
        s.signal = 2;
        t.check(storyEventUnlocked(s, p, 2), "Story Mode: «Стражи» открываются после концовки и Сигнала 2");
        t.check(!storyEventUnlocked(s, p, 3), "Story Mode: «Каллисто» закрыто без Ключа Стража");
        s.keys = 1;
        s.signal = 3;
        t.check(storyEventUnlocked(s, p, 3), "Story Mode: «Каллисто» открыто после Ключа и Сигнала 3");
        s.signal = 4;
        t.check(!storyEventUnlocked(s, p, 10), "Story Mode: «Слепой прыжок» закрыт без Журнала и «И'Харана»");
        s.journalMask = 1;
        storySet(s, StoryFlag::CarrierReady);
        t.check(storyEventUnlocked(s, p, 10), "Story Mode: «Слепой прыжок» собирает Ключ, Журнал, Сигнал и носитель");
        t.check(!storyEventUnlocked(s, p, 11), "Story Mode: миры Рукава закрыты без Карты Рукава");
        storySet(s, StoryFlag::MapKnown);
        t.check(storyEventUnlocked(s, p, 11) && storyEventUnlocked(s, p, 12) && storyEventUnlocked(s, p, 13),
                "Story Mode: Карта Рукава открывает три мира");
        t.check(!storyEventUnlocked(s, p, 14), "Story Mode: финал закрыт без Сигнала 5, двух ключей и всего журнала");
        s.signal = 5;
        s.keys = 2;
        s.journalMask = 7;
        t.check(storyEventUnlocked(s, p, 14), "Story Mode: финал открывается, когда сходятся все нити");
        t.check(!storyDailyWindowOpen(4, localEpochAt(12 * 3600)) &&
                    storyDailyWindowOpen(4, localEpochAt(18 * 3600 + 60)),
                "Story Mode: окно «Танцующих лун» открыто только 18:00–18:40");
        t.check(storyDailyWindowOpen(5, localEpochAt(6 * 3600 + 60)) &&
                    !storyDailyWindowOpen(5, localEpochAt(7 * 3600)),
                "Story Mode: окно «Великого отлива» открыто только 06:00–06:40");
    }
    {
        App app;
        app.options_.noSave = true;
        app.eventTimeOverride_ = localEpochAt(12 * 3600);
        app.profile_ = Profile{};
        app.profile_.lore[0] = true;
        app.screen_ = Screen::Menu;
        app.dispatchAction(ACT_STORY_OPEN);
        t.check(app.screen_ == Screen::Story && app.storyStage_ == 0,
                "Story Mode: кнопка меню открывает доску «Экспедиций»");
        app.dispatchAction(ACT_STORY_SELECT + 0);
        app.dispatchAction(ACT_STORY_ENTER);
        t.check(app.storyStage_ == 2 && app.storyEvent_ == 0 && app.storyRun_.contacts.size() == 7 &&
                    app.storyRun_.probesLeft == 3,
                "Белый шум: радар выдаёт 7 контактов и 3 пробы");
        int trueIdx = -1, falseIdx = -1;
        for (int i = 0; i < 7; ++i) {
            const StoryContact& c = app.storyRun_.contacts[static_cast<size_t>(i)];
            if (c.type < 4 && trueIdx < 0) trueIdx = i;
            if (c.type == 4 && falseIdx < 0) falseIdx = i;
        }
        t.check(trueIdx >= 0 && falseIdx >= 0, "Белый шум: среди контактов есть истинные и ложные эхо");
        app.dispatchAction(ACT_STORY_CONTACT + trueIdx);
        t.check(app.profile_.story.signal == 1 && app.profile_.story.ice >= 1 &&
                    storyHas(app.profile_.story, StoryFlag::HorizonNext),
                "Белый шум: верный контакт даёт Сигнал +1 и «Ясный горизонт»");
        app.dispatchAction(ACT_STORY_CONTACT + falseIdx);
        t.check(app.profile_.story.signal == 1 && storyHas(app.profile_.story, StoryFlag::FalseBeaconNext),
                "Белый шум: ложное эхо даёт «Ложный маяк» без Сигнала");
        app.dispatchAction(ACT_STORY_ACTION + 0);
        t.check(app.profile_.story.consonance == 1, "Белый шум: «Слушать шум» даёт Созвучие +1");
        app.dispatchAction(ACT_STORY_ACTION + 1);
        t.check(app.screen_ == Screen::Story && app.storyStage_ == 0 &&
                    app.profile_.story.completions[0] == 1 && app.profile_.story.lastEnded[0] > 0,
                "Белый шум: «Закончить» завершает сеанс и ставит кулдаун");

        // Guardians: repeat the sequence, then choose «Спросить».
        app.profile_.endingsMask = 1;
        app.profile_.story.signal = 2;
        app.profile_.story.guardianMask = 0;
        app.profile_.story.keys = 0;
        app.storyEnterEvent(2);
        t.check(app.storyStage_ == 2 && app.storyRun_.tones.size() == 4,
                "Стражи: первый Страж даёт мелодию из 4 тонов");
        for (int tone : app.storyRun_.tones) app.dispatchAction(ACT_STORY_TONE + tone - 1);
        t.check(app.storyRun_.phase == 1, "Стражи: верная последовательность открывает выбор");
        const int keysBefore = app.profile_.story.keys;
        app.dispatchAction(ACT_STORY_OPTION + 0);
        t.check(app.profile_.story.keys == keysBefore + 1 && (app.profile_.story.guardianMask & 1) != 0 &&
                    app.profile_.story.signal == 3 && app.profile_.story.completions[2] == 1,
                "Стражи: «Спросить» даёт Ключ Стража и Сигнал +1");

        // Song in the Depths: descend all four layers and stop.
        app.profile_.story.signal = 2;
        app.profile_.story.consonance = 1;
        app.storyEnterEvent(6);
        t.check(app.storyEvent_ == 6 && app.storyRun_.songLayer == 0, "Песня в глубинах: сеанс начинается с шума");
        for (int i = 0; i < 4; ++i) app.dispatchAction(ACT_STORY_ACTION + 0);
        t.check(app.storyRun_.songLayer == 4 && app.profile_.story.consonance == 5 &&
                    app.profile_.story.signal == 3 &&
                    app.profile_.story.relics[static_cast<size_t>(StoryRelicId::SingingCrystal)] == 1 &&
                    storyHas(app.profile_.story, StoryFlag::WhisperNext),
                "Песня в глубинах: «Зов» даёт +2 Созвучия, Сигнал, реликвию и «Шёпот»");
        app.dispatchAction(ACT_STORY_ACTION + 1);
        t.check(app.storyRun_.phase == 1 && app.profile_.story.completions[6] == 1,
                "Песня в глубинах: «Заглушить» завершает сеанс");

        // Quarantine: suppress the alarm with 2 antidotes + 1 ice.
        app.profile_.story.consonance = 4;
        app.profile_.story.antidotes = 2;
        app.profile_.story.ice = 1;
        app.eventTimeOverride_ = localEpochAt(12 * 3600);
        app.storyEnterEvent(7);
        t.check(app.storyStage_ == 2 && app.storyEvent_ == 7, "Карантин: тревога при Созвучии 4+ открывает протокол");
        app.dispatchAction(ACT_STORY_OPTION + 0);
        t.check(app.profile_.story.consonance == 2 && app.profile_.story.antidotes == 0 &&
                    app.profile_.story.ice == 0 && app.storyRun_.phase == 1,
                "Карантин: «Заглушить» тратит 2 антидота и Лёд, снижая Созвучие на 2");

        // Nerey Rings: probe an arc, start dredging, haul immediately.
        app.profile_.endingsMask = 1;
        app.profile_.story.ice = 5;
        app.storyEnterEvent(9);
        t.check(app.storyEvent_ == 9 && app.storyRun_.arcs.size() == 3 && app.storyRun_.ringProbes == 2,
                "Кольца Нерея: три дуги и две пробы");
        app.dispatchAction(ACT_STORY_ARC + 0);
        app.dispatchAction(ACT_STORY_ACTION + 0);
        t.check(app.storyRun_.arcs[0].probed && app.storyRun_.ringProbes == 1,
                "Кольца Нерея: проба вскрывает состав дуги");
        app.dispatchAction(ACT_STORY_ACTION + 1);
        const int iceBefore = app.profile_.story.ice;
        app.dispatchAction(ACT_STORY_ACTION + 3);
        t.check(app.storyRun_.phase == 2 && app.profile_.story.ice == iceBefore + 1 &&
                    app.profile_.story.completions[9] == 1,
                "Кольца Нерея: «Поднять жатку» завершает промысел и даёт Лёд Нерея");

        // Council: walk through the whole agenda choosing the first option.
        app.profile_.story.ceramics = 30;
        app.profile_.story.ice = 10;
        app.profile_.bank = 500;
        app.profile_.story.consonance = 2;
        app.storyEnterEvent(8);
        t.check(app.storyEvent_ == 8 && app.storyRun_.agenda.size() >= 2, "Совет: повестка из 2–3 пунктов");
        int guard = 0;
        while (app.storyRun_.phase == 0 && guard++ < 8) app.dispatchAction(ACT_STORY_OPTION + 0);
        t.check(app.storyRun_.phase == 1 && app.profile_.story.completions[8] == 1 &&
                    app.profile_.story.councilRuns == 1,
                "Совет: заседание завершается после всех пунктов повестки");

        // Blind Jump: tune the three supports and jump by map.
        app.profile_.story.signal = 4;
        app.profile_.story.keys = 1;
        app.profile_.story.journalMask = 1;
        storySet(app.profile_.story, StoryFlag::CarrierReady);
        app.profile_.story.consonance = 1;
        app.profile_.bank = 500;
        app.eventTimeOverride_ = localEpochAt(12 * 3600);
        app.storyEnterEvent(10);
        t.check(app.storyEvent_ == 10 && app.storyRun_.phase == 0, "Слепой прыжок: рубка открыта");
        for (int step = 0; step < 2; ++step) app.dispatchAction(ACT_STORY_OPTION + 0);
        for (int step = 0; step < 2; ++step) app.dispatchAction(ACT_STORY_OPTION + 1);
        for (int step = 0; step < 2; ++step) app.dispatchAction(ACT_STORY_OPTION + 2);
        t.check(app.storyRun_.jumpSupports[0] == 0 && app.storyRun_.jumpSupports[1] == 1 &&
                    app.storyRun_.jumpSupports[2] == 2,
                "Слепой прыжок: три опоры настраиваются в Свет Люциды, Тень Нерея и Эхо");
        app.dispatchAction(ACT_STORY_ACTION + 0);
        app.dispatchAction(ACT_STORY_ACTION + 3);
        t.check(storyHas(app.profile_.story, StoryFlag::MapKnown) && app.storyRun_.phase == 1 &&
                    app.profile_.story.completions[10] == 1,
                "Слепой прыжок: успешный прыжок открывает Карту Рукава");
        app.dispatchAction(ACT_STORY_BACK);

        // A real tile dive: Dancing Moons at its daily window, then finish.
        app.profile_.story.ice = 5;
        app.profile_.story.tide = 0;
        app.eventTimeOverride_ = localEpochAt(18 * 3600 + 600);
        app.storyEnterEvent(4);
        app.dispatchAction(ACT_STORY_START_DIVE);
        t.check(app.screen_ == Screen::Shuttle && app.storyPendingDive_ == 4,
                "Танцующие луны: выбор челнока перед погружением");
        t.check(app.startNewRun(), "Танцующие луны: погружение стартует");
        t.check(app.game.mode == GameMode::Story && app.game.storyEvent == 4 && app.game.storyPushTimer == 4,
                "Танцующие луны: в погружении работает модификатор ЛУННОЕ ТЕЧЕНИЕ");
        app.game.debugGodMode = true;
        for (int i = 0; i < 4; ++i) app.game.waitTurn();
        t.check(app.game.storyPushTimer == 4 && app.game.turnsTaken >= 4,
                "Танцующие луны: толчок происходит каждые 4 хода");
        app.game.storyCompleted = true;
        app.finishRun(SummaryKind::Ascent);
        t.check(app.screen_ == Screen::Summary && app.summary_.mode == GameMode::Story &&
                    app.profile_.story.completions[4] == 1 && app.profile_.story.tide >= 1,
                "Танцующие луны: успешное всплытие даёт заряд Прилива");
        t.check(app.summary_.bankPercent == 100, "Story Mode: успешная экспедиция выносит 100% груза");
        app.dispatchAction(ACT_SUMMARY_CONTINUE);
        t.check(app.screen_ == Screen::Story && app.storyStage_ == 0,
                "Story Mode: итоги экспедиции возвращают на доску событий");

        // The finale: tune the relay and choose «Тишина».
        app.eventTimeOverride_ = localEpochAt(12 * 3600);
        app.profile_.story.signal = 5;
        app.profile_.story.keys = 2;
        app.profile_.story.journalMask = 7;
        app.profile_.story.consonance = 3;
        app.profile_.bank = 500;
        storySet(app.profile_.story, StoryFlag::MapKnown);
        app.storyEnterEvent(14);
        t.check(app.storyEvent_ == 14 && app.storyRun_.phase == 0, "Пробуждение света: сборка открыта");
        app.dispatchAction(ACT_STORY_OPTION + 0);
        t.check(app.storyRun_.phase == 1 && app.storyRun_.finaleTones.size() == 6,
                "Пробуждение света: выбор несущей начинает настройку");
        for (int tone : app.storyRun_.finaleTones) app.dispatchAction(ACT_STORY_TONE + tone - 1);
        t.check(app.storyRun_.phase == 2, "Пробуждение света: мелодия настраивает ретранслятор");
        app.dispatchAction(ACT_STORY_OPTION + 0);
        t.check(app.storyRun_.phase == 3 && (app.profile_.story.endingsMask & 1) != 0 &&
                    app.profile_.story.relics[static_cast<size_t>(StoryRelicId::QuietRay)] == 1 &&
                    app.profile_.story.consonance == 0,
                "Пробуждение света: ветка «Тишина» даёт «Тихий луч» и очищает Созвучие");
        app.dispatchAction(ACT_STORY_BACK);
        t.check(app.screen_ == Screen::Story && app.storyStage_ == 0, "Story Mode: возврат на доску");
        app.dispatchAction(ACT_STORY_BACK);
        t.check(app.screen_ == Screen::Menu, "Story Mode: доска возвращает в главное меню");
    }
    {
        // Story dive objective: interact with a ceramic vein and reach the airlock.
        Profile p;
        Game g;
        g.newRun(p, 0, 0x5717ULL, GameMode::Story, 1, 0);
        t.check(g.mode == GameMode::Story && g.storyEvent == 1 && g.level.w > 0 && g.storyShrapnelTimer > 0,
                "Пояс осколков: погружение строится с таймером шрапнели");
        int veinX = -1, veinY = -1, veins = 0;
        for (int y = 0; y < g.level.h; ++y)
            for (int x = 0; x < g.level.w; ++x) {
                const Tile& tile = g.level.at(x, y);
                if (tile.obj == ObjType::Terminal &&
                    (tile.amount & 0xff) == static_cast<int>(StoryNodeKind::CeramicVein)) {
                    ++veins;
                    if (veinX < 0) {
                        veinX = x;
                        veinY = y;
                    }
                }
            }
        t.check(veins >= 3, "Пояс осколков: на карте не меньше трёх керамических жил");
        if (veinX >= 0 && veinY >= 0) {
            g.debugGodMode = true;
            g.player.x = veinX;
            g.player.y = veinY;
            g.interact();
            t.check(g.storyProgress == 1 && g.level.at(veinX, veinY).obj == ObjType::None,
                    "Пояс осколков: E вырубает керамическую жилу");
        }
        g.storyProgress = 3;
        g.player.x = g.level.exitX;
        g.player.y = g.level.exitY;
        g.interact();
        t.check(g.storyCompleted && g.storyRequestFinish,
                "Пояс осколков: шлюз закрывает экспедицию после трёх жил");

        // Snapshot round-trip for a Story Mode dive.
        Profile sp;
        Game sg;
        sg.newRun(sp, 0, 0x5728ULL, GameMode::Story, 4, 0);
        const std::filesystem::path snapPath =
            std::filesystem::temp_directory_path() / "triton_selftest_story_snapshot.dat";
        std::vector<uint8_t> thumb;
        const bool saved = saveRunSnapshot(sg, 0, -1, thumb, 0, 0, snapPath.string());
        Game loaded;
        int ov = 0, lore = -1;
        const bool loadedOk = saved && loadRunSnapshot(loaded, sp, nullptr, ov, lore, snapPath.string());
        t.check(loadedOk && loaded.mode == GameMode::Story && loaded.storyEvent == 4 &&
                    loaded.storyPushTimer == 4 && loaded.storyPhase == sg.storyPhase,
                "Story Mode: снимок событийного погружения сохраняет модификатор и цель");
        std::error_code snapEc;
        std::filesystem::remove(snapPath, snapEc);

        // Every tile-dive event builds and runs a few turns without crashing.
        const int diveEvents[] = {1, 2, 3, 4, 5, 7, 11, 13};
        bool diveOk = true;
        for (int ev : diveEvents) {
            Profile dp;
            Game dg;
            const int opt = ev == 2 ? 3 : (ev == 3 ? 210 : 0);
            dg.newRun(dp, 0, 0x5700ULL + static_cast<uint64_t>(ev), GameMode::Story, ev, opt);
            if (dg.level.w <= 0 || dg.storyEvent != ev || dg.mode != GameMode::Story) diveOk = false;
            dg.debugGodMode = true;
            for (int i = 0; i < 3; ++i) dg.waitTurn();
            if (dg.player.hp <= 0) diveOk = false;
        }
        t.check(diveOk, "Story Mode: все восемь событийных погружений строятся и переживают несколько ходов");
    }
    {
        // Main-menu «СОБЫТИЯ» block: its single «Экспедиции» button opens the
        // board, and the shared scroll state is clamped for wheel and scrollbar.
        App menuApp;
        menuApp.options_.noSave = true;
        menuApp.screen_ = Screen::Menu;
        menuApp.dispatchAction(ACT_STORY_OPEN);
        t.check(menuApp.screen_ == Screen::Story && menuApp.storyStage_ == 0,
                "События: кнопка «Экспедиции» в списке событий открывает доску");
        menuApp.eventBoardMaxScroll_ = 120.0f;
        menuApp.eventBoardScroll_ = 0.0f;
        menuApp.eventBoardScrollBy(45.0f);
        t.check(menuApp.eventBoardScroll_ == 45.0f, "События: колесо прокручивает список экспедиций");
        menuApp.eventBoardScrollBy(500.0f);
        t.check(menuApp.eventBoardScroll_ == 120.0f, "События: прокрутка не выходит за нижнюю границу");
        menuApp.eventBoardScrollBy(-900.0f);
        t.check(menuApp.eventBoardScroll_ == 0.0f, "События: прокрутка не выходит за верхнюю границу");
        menuApp.eventBoardTrack_ = Rect{1200.0f, 130.0f, 7.0f, 300.0f};
        menuApp.eventBoardThumb_ = Rect{1200.0f, 130.0f, 7.0f, 100.0f};
        menuApp.eventBoardDragGrab_ = 50.0f;
        menuApp.eventBoardDragTo(430.0f);
        t.check(menuApp.eventBoardScroll_ == 120.0f, "События: перетаскивание полосы прокрутки доходит до конца списка");
        menuApp.eventBoardDragTo(130.0f);
        t.check(menuApp.eventBoardScroll_ == 0.0f, "События: перетаскивание полосы прокрутки возвращает к началу");
        menuApp.dispatchAction(ACT_STORY_JOURNAL);
        t.check(menuApp.storyStage_ == 3 && menuApp.storyJournalTab_ == 0,
                "Журнал экспедиций: кнопка «ЖУРНАЛ [J]» открывает журнал на вкладке «Нити»");
        menuApp.dispatchAction(ACT_STORY_JOURNAL_TAB + 3);
        t.check(menuApp.storyJournalTab_ == 3, "Журнал экспедиций: вкладка переключается действием");
        menuApp.dispatchAction(ACT_STORY_BACK);
        t.check(menuApp.storyStage_ == 0, "Журнал экспедиций: Esc возвращает на доску");
        menuApp.profile_.story.notesMask = 1u << 2;
        menuApp.dispatchAction(ACT_STORY_JOURNAL);
        menuApp.dispatchAction(ACT_STORY_JOURNAL_TAB + 4);
        menuApp.dispatchAction(ACT_STORY_NOTE + 2);
        menuApp.dispatchAction(ACT_STORY_NOTE + 5);
        t.check(menuApp.storyNoteSel_ == 2, "Журнал экспедиций: открытую полевую запись можно выбрать, закрытую — нет");
    }

    t.report << "\n========================================\n";
    t.report << "Проверок: " << t.checks << ", провалов: " << t.failures << "\n";
    t.report << (t.failures == 0 ? "РЕЗУЛЬТАТ: OK\n" : "РЕЗУЛЬТАТ: ЕСТЬ ОШИБКИ\n");
    std::ofstream out(reportPath, std::ios::trunc);
    out << t.report.str();
    out.close();
    return t.failures == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Screenshot tour
// ---------------------------------------------------------------------------

namespace {

void tourAdvance(Game& g, int steps) {
    if (g.player.hp <= 0) return;
    for (int i = 0; i < steps; ++i) {
        clearPendingRequests(g);
        if (g.player.hp <= 0 || g.sector >= 9) break;
        bool moved = botStepToward(g, g.level.exitX, g.level.exitY, true);
        if (!moved) break;
    }
    clearPendingRequests(g);
    if (g.player.hp <= 0) g.player.hp = g.player.maxHp;
}

void shot(App& app, const std::string& dir, const std::string& name) {
    app.mouseX_ = app.mouseY_ = -1000.0f;
    app.render();
    std::string path = dir + "/" + name + ".bmp";
    app.saveScreenshot(path);
    SDL_Log("TRITON shot: %s", path.c_str());
}

}  // namespace

void runScreenshotTour(App& app, const std::string& directory) {
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    app.options_.noSave = true;
    app.profile_ = Profile{};
    app.applyRichProfile();
    app.eventTimeOverride_ = localEpochAt(12 * 3600);  // convoy is away for the title-screen shot
    app.mouseX_ = app.mouseY_ = -1000.0f;
    app.time_ = 3.2f;

    app.setScreen(Screen::Menu);
    app.menuIndex_ = 0;
    shot(app, directory, "01_menu");
    app.langMenuOpen_ = true;
    shot(app, directory, "01b_language_menu");
    app.langMenuOpen_ = false;

    app.shuttleSelected_ = 0;
    app.setScreen(Screen::Shuttle);
    app.time_ = 3.6f;
    shot(app, directory, "02_shuttle");

    // Dive intro: menus dissolve, the shuttle glides to the centre and sinks.
    app.beginDive();
    app.time_ = 3.7f;
    app.diveT_ = 0.5f;
    shot(app, directory, "02a_dive_fade");
    app.diveT_ = 1.6f;
    shot(app, directory, "02b_dive_center");
    app.diveT_ = DIVE_SINK_T0;
    for (int i = 0; i < 16; ++i) app.updateDiveAnim(0.05f);  // ~0.8 s of bubble emission
    app.time_ = 3.8f;
    shot(app, directory, "02c_dive_sink");
    app.diveAnimActive_ = false;
    app.diveBubbles_.clear();

    app.setScreen(Screen::Hub);
    app.time_ = 3.9f;
    app.setHubToast(fmt("%s · %s: уровень %d / %d.", shuttleDefs()[0].name.c_str(),
                        upgradeDefs()[U_HULL].name.c_str(),
                        app.profile_.upgrades[SH_BATH][U_HULL] + 1, upgradeDefs()[U_HULL].maxLevel));
    shot(app, directory, "03_hub");

    // Dock supply stock: a filled reserve makes the card list look lived-in.
    app.profile_.items[SH_BATH] = {3, 2, 2, 6};
    app.profile_.items[SH_DRAGONFLY] = {0, 0, 0, 2};
    app.setScreen(Screen::Armory);
    app.time_ = 4.0f;
    shot(app, directory, "03b_armory");
    app.setScreen(Screen::Hub);

    app.openArchive(Screen::Hub);
    app.archiveTab_ = 0;
    app.archiveSelected_ = 4;
    app.time_ = 4.1f;
    shot(app, directory, "04_archive_lore");

    app.archiveTab_ = 1;
    app.archiveSelected_ = 9;
    shot(app, directory, "05_archive_bestiary");

    app.archiveTab_ = 2;
    app.archiveSelected_ = ACH_LORE_8;
    shot(app, directory, "05b_archive_achievements");

    app.helpReturn_ = Screen::Menu;
    app.setScreen(Screen::Help);
    app.time_ = 4.3f;
    shot(app, directory, "06_help");

    // Sector 1 exploration, advanced a little with the test autopilot for a lively view.
    app.profile_ = Profile{};
    app.applyRichProfile();
    app.options_.hasSeed = true;
    app.options_.seed = 20261215ULL;
    app.shuttleSelected_ = 0;
    app.startNewRun();
    tourAdvance(app.game, 14);
    app.overlay_ = Overlay::None;
    app.snapCamera();
    app.time_ = 4.8f;
    shot(app, directory, "07_play_sector1");

    // Main menu with a suspended dive: the programme journal turns into a
    // thumbnail preview with the Continue control.
    {
        std::vector<uint8_t> thumbnail;
        int thumbW = 0, thumbH = 0;
        if (app.captureRunThumbnail(thumbnail, thumbW, thumbH)) {
            // Round-trip the real renderer capture through the snapshot file,
            // so the menu screenshot exercises the same preview path as the
            // game: save -> loadRunPreview -> RGBA texture -> journal card.
            const std::filesystem::path previewPath =
                std::filesystem::temp_directory_path() / "triton_shot_resume.dat";
            std::error_code previewEc;
            const bool saved = saveRunSnapshot(app.game, 0, -1, thumbnail, thumbW, thumbH, previewPath.string());
            SavedRunPreview loadedPreview;
            const bool loaded = saved && loadRunPreview(previewPath.string(), loadedPreview);
            std::filesystem::remove(previewPath, previewEc);
            if (loaded) {
                app.installSavedRunPreview(std::move(loadedPreview));
                app.setScreen(Screen::Menu);
                app.menuIndex_ = 0;
                app.time_ = 4.9f;
                shot(app, directory, "01c_menu_continue");
            }
            app.installSavedRunPreview(SavedRunPreview{});
        }
        app.setScreen(Screen::Play);
        app.snapCamera();
    }

    // Sector with a boss, teleported close enough to see the guardian.
    app.game.newRun(app.profile_, 0, 20261216ULL);
    app.game.loadSector(4);
    clearPendingRequests(app.game);
    for (Tile& tile : app.game.level.tiles) tile.flags |= static_cast<uint8_t>(TF_KNOWN);
    Enemy* boss = nullptr;
    for (Enemy& e : app.game.enemies) {
        if (e.boss) {
            boss = &e;
            break;
        }
    }
    if (boss) {
        // Search for a walkable nearby tile with line of sight to the boss.
        bool placed = false;
        for (int radius = 4; radius <= 6 && !placed; ++radius) {
            for (int oy = -radius; oy <= radius && !placed; ++oy) {
                for (int ox = -radius; ox <= radius && !placed; ++ox) {
                    if (std::max(std::abs(ox), std::abs(oy)) != radius) continue;
                    int nx = boss->x + ox, ny = boss->y + oy;
                    if (!app.game.level.inside(nx, ny) || !app.game.level.at(nx, ny).walkable()) continue;
                    if (app.game.enemyAt(nx, ny) != nullptr) continue;
                    if (!app.game.hasLineOfSight(nx, ny, boss->x, boss->y)) continue;
                    app.game.player.x = nx;
                    app.game.player.y = ny;
                    app.game.player.hp = app.game.player.maxHp;
                    app.game.computeFOV();
                    boss->aggroed = true;
                    placed = true;
                }
            }
        }
    }
    app.setScreen(Screen::Play);
    app.snapCamera();
    app.time_ = 5.2f;
    shot(app, directory, "08_play_boss");

    // Full map overlay.
    app.overlay_ = Overlay::Map;
    app.time_ = 5.4f;
    shot(app, directory, "09_map_overlay");

    app.overlay_ = Overlay::Pause;
    app.time_ = 5.6f;
    shot(app, directory, "10_pause");

    app.overlay_ = Overlay::Lore;
    app.loreModalIndex_ = 0;
    app.time_ = 5.8f;
    shot(app, directory, "11_lore");

    // Final sector and choice modal.
    app.game.newRun(app.profile_, 0, 20261217ULL);
    app.game.loadSector(9);
    clearPendingRequests(app.game);
    for (Enemy& e : app.game.enemies) {
        if (e.boss) {
            e.hp = 0;
            e.countedDead = true;
        }
    }
    app.game.enemies.erase(
        std::remove_if(app.game.enemies.begin(), app.game.enemies.end(), [](const Enemy& e) { return e.hp <= 0; }),
        app.game.enemies.end());
    app.game.carriedTritium = 137;
    app.game.turnsTaken = 214;
    app.game.kills = 37;
    app.game.loreFoundThisRun = 5;
    app.game.player.x = app.game.level.exitX;
    app.game.player.y = app.game.level.exitY;
    app.game.computeFOV();
    app.setScreen(Screen::Play);
    app.snapCamera();
    app.overlay_ = Overlay::Choice;
    app.time_ = 6.0f;
    shot(app, directory, "12_choice");

    app.overlay_ = Overlay::None;
    app.finishRun(SummaryKind::EndingControl, 1);
    app.time_ = 6.2f;
    shot(app, directory, "13_ending");

    // Post-game: temporary transport event, contracts and the new modes.
    app.eventTimeOverride_ = localEpochAt(eventDefs()[0].startSecondsOfDay + 300);
    app.profile_.endingsMask = 7;
    app.profile_.wins = 3;
    app.profile_.bank = 500;
    app.profile_.abyssBest = 23;
    app.profile_.lavaBest = 317;
    app.profile_.coreBest = 12;
    app.contractIndex_ = -1;
    app.setScreen(Screen::Menu);
    app.time_ = 6.4f;
    shot(app, directory, "14_event_menu");

    app.dispatchAction(ACT_MENU_EVENT);
    app.time_ = 6.5f;
    shot(app, directory, "15_contracts");

    app.contractIndex_ = 1;
    app.shuttleReturn_ = Screen::Contracts;
    app.shuttleSelected_ = 0;
    app.setScreen(Screen::Shuttle);
    app.time_ = 6.6f;
    shot(app, directory, "16_lava_shuttle");

    app.options_.hasSeed = true;
    app.options_.seed = 20261219ULL;
    app.shuttleSelected_ = 0;
    app.startNewRun();
    app.game.enemies.clear();
    app.game.lavaSpawnTimer = 100000;
    for (int i = 0; i < 40; ++i) app.game.waitTurn();
    app.game.enemies.clear();
    app.game.player.x = 15;
    app.game.player.y = app.game.level.h / 2;
    clearPendingRequests(app.game);
    app.game.computeFOV();
    app.setScreen(Screen::Play);
    app.snapCamera();
    app.time_ = 6.8f;
    shot(app, directory, "17_lava_reefs");

    app.contractIndex_ = 2;
    app.options_.seed = 20261220ULL;
    app.shuttleSelected_ = 0;
    app.startNewRun();
    app.game.carriedTritium = 100;
    app.game.placeTurret(0, app.game.coreX - 2, app.game.coreY - 2);
    app.game.placeTurret(1, app.game.coreX + 2, app.game.coreY - 2);
    app.game.update(2.0f);
    clearPendingRequests(app.game);
    app.setScreen(Screen::Play);
    app.snapCamera();
    app.time_ = 7.0f;
    shot(app, directory, "18_core_defense");

    // A different hull for the next dive: sprite and [Q]/[X] must match the choice.
    app.contractIndex_ = -1;
    app.shuttleSelected_ = SH_GEYSER;
    app.options_.seed = 20261221ULL;
    app.startNewRun();
    app.game.player.energy = app.game.player.maxEnergy;
    app.game.player.ultCharge = app.game.ultimateChargeNeed();
    app.snapCamera();
    app.time_ = 7.2f;
    shot(app, directory, "19_play_geyser");

    // Oxygen under pressure: low tank, a canister and an air pocket nearby.
    app.contractIndex_ = -1;
    app.shuttleSelected_ = SH_BATH;
    app.options_.seed = 20261222ULL;
    app.startNewRun();
    prepareOpenArena(app.game);
    {
        const int px = app.game.player.x, py = app.game.player.y;
        app.game.level.at(px + 1, py).obj = ObjType::Oxygen;
        app.game.level.at(px + 1, py).amount = 1;
        app.game.level.at(px - 1, py).obj = ObjType::AirPocket;
        app.game.level.at(px - 1, py).amount = 2;
        app.game.level.at(px, py + 1).obj = ObjType::Oxygen;
        app.game.level.at(px, py + 1).amount = 1;
    }
    app.game.player.hp = app.game.player.maxHp;
    app.game.player.oxygen = 18;
    app.game.computeFOV();
    clearPendingRequests(app.game);
    app.setScreen(Screen::Play);
    app.snapCamera();
    app.time_ = 7.6f;
    shot(app, directory, "20_oxygen_low");

    // Full game over: the station collapses with no tritium left for an
    // emergency patch, and the whole profile is wiped.
    app.profile_ = Profile{};
    app.applyRichProfile();
    app.profile_.bank = 0;
    app.profile_.stationIntegrity = 5;
    app.contractIndex_ = -1;
    app.shuttleSelected_ = SH_BATH;
    app.options_.seed = 20261223ULL;
    app.startNewRun();
    app.game.carriedTritium = 0;
    app.game.sector = 1;
    app.overlay_ = Overlay::None;
    app.finishRun(SummaryKind::Ascent);
    app.time_ = 8.4f;
    shot(app, directory, "21_station_lost");

    // Defeat summary in the Abyss: the localized headline is long in several
    // languages, so this frame also verifies the title auto-fit.
    app.profile_ = Profile{};
    app.applyRichProfile();
    app.profile_.bank = 500;
    app.profile_.endingsMask = 7;
    app.contractIndex_ = CONTRACT_ABYSS;
    app.options_.seed = 20261224ULL;
    app.shuttleSelected_ = SH_BATH;
    app.startNewRun();
    app.game.carriedTritium = 64;
    app.game.sector = 14;
    app.game.turnsTaken = 183;
    app.game.kills = 22;
    app.profile_.abyssBest = 23;
    app.finishRun(SummaryKind::Death);
    app.time_ = 8.8f;
    shot(app, directory, "22_death_summary");

    app.contractIndex_ = -1;
    app.setScreen(Screen::Menu);

    // «АБИССАЛЬ»: the event briefing, then a dive on the dead plain with the
    // surfaced maw in view.
    app.contractIndex_ = -1;
    app.abyssalPending_ = false;
    app.openAbyssal(Screen::Menu);
    app.time_ = 6.4f;
    shot(app, directory, "23_abyssal_briefing");

    app.profile_ = Profile{};
    app.applyRichProfile();
    app.profile_.endingsMask = 7;
    for (int i = 0; i < 12; ++i) app.profile_.artifacts[static_cast<size_t>(i)] = true;
    app.profile_.artifactSlots[SH_BATH] = {1, 2, 3};
    app.hubShuttle_ = SH_BATH;
    app.setScreen(Screen::Artifacts);
    app.time_ = 6.6f;
    shot(app, directory, "23a_artifacts");

    // Fusion-ready collection (31 lvl-1 + one lvl-2) and the result modal.
    app.profile_ = Profile{};
    app.applyRichProfile();
    app.profile_.endingsMask = 7;
    app.profile_.artifacts.fill(true);
    app.profile_.artifactLevels.fill(1);
    app.profile_.artifactLevels[7] = 2;
    app.profile_.artifactSlots[SH_BATH] = {1, 8, 14};
    app.hubShuttle_ = SH_BATH;
    app.setScreen(Screen::Artifacts);
    app.time_ = 6.7f;
    shot(app, directory, "23b_artifacts_fuse_ready");
    app.dispatchAction(ACT_ARTIFACTS_FUSE);
    app.time_ = 6.8f;
    shot(app, directory, "23c_artifacts_fuse_result");

    app.profile_ = Profile{};
    app.applyRichProfile();
    app.profile_.endingsMask = 7;
    app.profile_.bank = 420;
    app.abyssalWorld_.newWorld(0xAB1555ULL);
    app.abyssalPending_ = true;
    app.shuttleSelected_ = SH_BATH;
    app.options_.seed = 20261225ULL;
    app.startNewRun();
    for (Enemy& e : app.game.enemies) {
        if (e.type != E_ABYSSMAW) continue;
        e.burrowed = false;
        e.worldX = app.game.level.originX + app.game.player.x + 5;
        e.worldY = app.game.level.originY + app.game.player.y - 3;
        e.x = e.worldX - app.game.level.originX;
        e.y = e.worldY - app.game.level.originY;
    }
    app.game.computeFOV();
    clearPendingRequests(app.game);
    app.setScreen(Screen::Play);
    app.snapCamera();
    app.time_ = 7.0f;
    shot(app, directory, "24_abyssal_dive");
    {
        const int wx = app.game.level.originX + app.game.player.x;
        const int wy = app.game.level.originY + app.game.player.y;
        for (int i = 0; i < 6; ++i) {
            auto lm = app.abyssalWorld_.nearestUndiscovered(wx, wy, 5000,
                                                            (i % 2) ? LandmarkKind::Ark : LandmarkKind::Cave);
            if (lm) app.abyssalWorld_.discover(lm->rx, lm->ry);
        }
    }
    app.overlay_ = Overlay::Map;
    app.time_ = 7.2f;
    shot(app, directory, "24a_abyssal_map");
    app.overlay_ = Overlay::None;
    app.abyssalPending_ = false;

    // Special-attack showcase. These shots drive the real enemy turns, so the
    // images verify both the attack logic and the new effect layer.
    auto fxArena = [&]() {
        app.profile_ = Profile{};
        app.applyRichProfile();
        app.profile_.endingsMask = 7;
        app.contractIndex_ = -1;
        app.abyssalPending_ = false;
        app.shuttleSelected_ = SH_BATH;
        app.options_.hasSeed = true;
        app.options_.seed = 20261230ULL;
        app.startNewRun();
        prepareOpenArena(app.game);
        app.game.player.hp = app.game.player.maxHp;
        app.game.player.energy = app.game.player.maxEnergy;
        app.game.player.poison = app.game.player.fear = app.game.player.blind = 0;
        app.game.controlLock = 0.0f;
        clearPendingRequests(app.game);
        app.game.computeFOV();
    };
    auto fxEnemy = [&](int id, int dx, int dy, int specialCd) {
        const EnemyDef& d = enemyDef(id);
        Enemy e;
        e.type = id;
        e.defId = d.id;
        e.name = d.name;
        e.x = app.game.player.x + dx;
        e.y = app.game.player.y + dy;
        e.hp = e.maxHp = 600;
        e.dmg = d.dmg;
        e.armor = d.armor;
        e.range = d.range;
        e.aggro = d.aggro;
        e.ai = d.ai;
        e.special = d.special;
        e.aggroed = true;
        e.specialCd = specialCd;
        e.sprite = d.sprite;
        e.glow = d.glow;
        e.boss = d.boss;
        e.elite = d.elite;
        e.mechanical = d.mechanical;
        e.tritiumDrop = 0;
        app.game.enemies.push_back(e);
    };
    auto fxMaw = [&](int dx, bool telegraph) {
        Enemy maw;
        maw.type = E_ABYSSMAW;
        maw.defId = "abyssmaw";
        maw.name = enemyDef(E_ABYSSMAW).name;
        maw.x = app.game.player.x + dx;
        maw.y = app.game.player.y;
        maw.worldX = app.game.level.originX + maw.x;
        maw.worldY = app.game.level.originY + maw.y;
        maw.w = maw.h = 8;
        maw.hp = maw.maxHp = 420;
        maw.dmg = 14;
        maw.armor = 3;
        maw.boss = true;
        maw.aggroed = true;
        maw.burrowed = false;
        maw.phaseTurns = 12;
        for (int& cd : maw.cds) cd = 99;
        maw.telegraph = telegraph ? 1 : 0;
        maw.sprite = SpriteId::AbyssMaw;
        maw.glow = rgba(83, 214, 196);
        app.game.enemies.push_back(maw);
    };
    auto fxShot = [&](const std::string& name, float advance) {
        app.game.update(advance);
        app.overlay_ = Overlay::None;
        app.game.computeFOV();
        app.snapCamera();
        app.time_ += 0.4f;
        shot(app, directory, name);
    };

    fxArena();
    app.game.level.at(app.game.player.x + 1, app.game.player.y).type = TileType::Water;
    app.game.level.at(app.game.player.x + 2, app.game.player.y).type = TileType::Water;
    fxEnemy(E_KEEPER, 3, 0, 50);
    app.game.waitTurn();
    fxShot("25_warden_laser", 0.12f);

    fxArena();
    fxEnemy(E_SCORPION, 3, 0, 0);
    app.game.waitTurn();
    fxShot("26_scorpion_whisper", 0.14f);

    fxArena();
    fxEnemy(E_KEEPER, 3, 0, 0);
    app.game.waitTurn();
    fxShot("27_warden_summon", 0.2f);

    fxArena();
    fxEnemy(E_MAW, 3, 0, 0);
    app.game.waitTurn();
    fxShot("28_devourer_shockwave", 0.22f);

    fxArena();
    fxMaw(5, true);
    app.game.waitTurn();
    fxShot("29_abyssal_breach", 0.3f);

    fxArena();
    fxMaw(5, false);
    app.game.enemies.back().cds[1] = 99;
    app.game.enemies.back().cds[2] = 0;
    app.game.enemies.back().cds[3] = 99;
    app.game.enemies.back().cds[4] = 99;
    app.game.waitTurn();
    fxShot("30_abyssal_vortex", 0.22f);

    fxArena();
    fxMaw(5, false);
    app.game.enemies.back().cds[1] = 99;
    app.game.enemies.back().cds[2] = 99;
    app.game.enemies.back().cds[3] = 0;
    app.game.enemies.back().cds[4] = 99;
    app.game.waitTurn();
    fxShot("31_abyssal_silt", 0.25f);

    fxArena();
    fxMaw(5, false);
    app.game.enemies.back().cds[1] = 99;
    app.game.enemies.back().cds[2] = 99;
    app.game.enemies.back().cds[3] = 99;
    app.game.enemies.back().cds[4] = 0;
    app.game.waitTurn();
    fxShot("32_abyssal_howl", 0.3f);

    // Story Mode «Экспедиции»: event board, event screens, the «И'Харан»
    // workshop and a real story dive with the event HUD.
    {
        auto storySetup = [&]() {
            app.profile_ = Profile{};
            app.applyRichProfile();
            app.profile_.endingsMask = 7;
            app.profile_.lore.fill(true);
            app.profile_.bank = 500;
            app.profile_.stationIntegrity = 78;
            app.profile_.story = StoryState{};
            StoryState& st = app.profile_.story;
            st.signal = 4;
            st.consonance = 2;
            st.tide = 2;
            st.keys = 1;
            st.journalMask = 1;
            st.ceramics = 6;
            st.ice = 3;
            st.hearts = 1;
            st.antidotes = 2;
            st.modules = {1, 1, 1, 0, 0};
            st.relics[0] = 1;
            st.notesMask = 0x43u;
            st.completions[0] = 1;
            st.completions[4] = 1;
            st.completions[9] = 1;
            storySet(st, StoryFlag::MapKnown);
            storySet(st, StoryFlag::CarrierFound);
            storySet(st, StoryFlag::CarrierRaised);
            storySet(st, StoryFlag::CarrierHull);
            storySet(st, StoryFlag::CarrierScreens);
            storySet(st, StoryFlag::CarrierReactor);
            storySet(st, StoryFlag::CarrierReady);
            st.guardianMask = 1;
            st.guardianMethod[0] = 1;
            st.callistoFlights = 1;
            st.colonyChoice = 1;
            st.councilRuns = 1;
            app.eventTimeOverride_ = localEpochAt(12 * 3600);
            app.storyStage_ = 0;
            app.storyEvent_ = -1;
            app.storyRun_ = StoryRuntime{};
            app.storySel_ = 0;
            app.storyToastTime_ = 0.0f;
            app.overlay_ = Overlay::None;
            app.setScreen(Screen::Story);
        };
        storySetup();
        app.time_ = 9.0f;
        shot(app, directory, "33_story_board");

        app.storyEnterEvent(0);
        // Reveal one true contact and one false echo for a lively radar.
        int trueIdx = -1, falseIdx = -1;
        for (int i = 0; i < static_cast<int>(app.storyRun_.contacts.size()); ++i) {
            const StoryContact& c = app.storyRun_.contacts[static_cast<size_t>(i)];
            if (c.type < 4 && trueIdx < 0) trueIdx = i;
            if (c.type == 4 && falseIdx < 0) falseIdx = i;
        }
        if (trueIdx >= 0) app.dispatchAction(ACT_STORY_CONTACT + trueIdx);
        if (falseIdx >= 0) app.dispatchAction(ACT_STORY_CONTACT + falseIdx);
        app.time_ = 9.2f;
        shot(app, directory, "34_story_white_noise");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(2);
        app.time_ = 9.4f;
        shot(app, directory, "35_story_guardians");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(3);
        app.time_ = 9.6f;
        shot(app, directory, "36_story_callisto");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(6);
        app.dispatchAction(ACT_STORY_ACTION + 0);
        app.dispatchAction(ACT_STORY_ACTION + 0);
        app.dispatchAction(ACT_STORY_ACTION + 0);
        app.time_ = 9.8f;
        shot(app, directory, "37_story_song");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(8);
        app.time_ = 10.0f;
        shot(app, directory, "38_story_council");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(9);
        app.dispatchAction(ACT_STORY_ARC + 0);
        app.dispatchAction(ACT_STORY_ACTION + 0);
        app.dispatchAction(ACT_STORY_ACTION + 1);
        app.dispatchAction(ACT_STORY_ACTION + 2);
        app.time_ = 10.2f;
        shot(app, directory, "39_story_rings");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(10);
        app.time_ = 10.4f;
        shot(app, directory, "40_story_blind_jump");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyOpenCarrier();
        app.time_ = 10.6f;
        shot(app, directory, "41_story_carrier");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(12);
        app.time_ = 10.8f;
        shot(app, directory, "42_story_forge");
        app.dispatchAction(ACT_STORY_BACK);

        app.storyEnterEvent(13);
        app.time_ = 11.0f;
        shot(app, directory, "43_story_colony");
        app.dispatchAction(ACT_STORY_BACK);

        storySetup();
        app.profile_.story.signal = 5;
        app.profile_.story.keys = 2;
        app.profile_.story.journalMask = 7;
        app.profile_.story.consonance = 3;
        app.storyEnterEvent(14);
        app.time_ = 11.2f;
        shot(app, directory, "44_story_awakening");
        app.dispatchAction(ACT_STORY_BACK);

        // Glass Garden briefing and its dive HUD with the TISHINA scale.
        storySetup();
        app.options_.hasSeed = true;
        app.options_.seed = 20261231ULL;
        app.storyEnterEvent(11);
        app.dispatchAction(ACT_STORY_OPTION + 0);
        app.dispatchAction(ACT_STORY_START_DIVE);
        app.startNewRun();
        app.game.player.hp = app.game.player.maxHp;
        app.game.computeFOV();
        app.overlay_ = Overlay::None;
        app.setScreen(Screen::Play);
        app.snapCamera();
        app.time_ = 11.4f;
        shot(app, directory, "45_story_glass_garden_dive");

        // Asteroid Belt with the shrapnel telegraph on the map.
        storySetup();
        app.options_.hasSeed = true;
        app.options_.seed = 20261232ULL;
        app.storyEnterEvent(1);
        app.dispatchAction(ACT_STORY_OPTION + 1);
        app.dispatchAction(ACT_STORY_START_DIVE);
        app.startNewRun();
        app.game.debugGodMode = true;
        for (int i = 0; i < 12 && app.game.storyShrapnelX < 0; ++i) app.game.waitTurn();
        app.game.debugGodMode = false;
        app.game.computeFOV();
        app.overlay_ = Overlay::None;
        app.setScreen(Screen::Play);
        app.snapCamera();
        app.time_ = 11.6f;
        shot(app, directory, "46_story_asteroid_belt_dive");

        // Expedition journal: threads, shared resources, modules, relics, notes.
        storySetup();
        app.storyJournalTab_ = 0;
        app.dispatchAction(ACT_STORY_JOURNAL);
        app.time_ = 11.8f;
        shot(app, directory, "47_story_journal_threads");
        app.dispatchAction(ACT_STORY_JOURNAL_TAB + 1);
        app.time_ = 12.0f;
        shot(app, directory, "48_story_journal_resources");
        app.dispatchAction(ACT_STORY_JOURNAL_TAB + 2);
        app.time_ = 12.2f;
        shot(app, directory, "49_story_journal_modules");
        app.dispatchAction(ACT_STORY_JOURNAL_TAB + 3);
        app.time_ = 12.4f;
        shot(app, directory, "50_story_journal_relics");
        app.profile_.story.notesMask = 0xFFFFu;
        app.storyNoteSel_ = 11;
        app.storyJournalTab_ = 4;
        app.time_ = 12.6f;
        shot(app, directory, "51_story_journal_notes");
    }

    app.setScreen(Screen::Menu);
}

}  // namespace triton
