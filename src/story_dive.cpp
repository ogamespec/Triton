#include "game.h"

#include "debug.h"
#include "level.h"
#include "story.h"

#include <algorithm>
#include <cmath>

namespace triton {

namespace {

constexpr int kDirX[4] = {1, 0, -1, 0};
constexpr int kDirY[4] = {0, 1, 0, -1};
constexpr int kInf = 1000000000;

int nodeKind(const Tile& t) {
    if (t.obj != ObjType::Terminal) return 0;
    return t.amount & 0xff;
}

int nodeSub(const Tile& t) { return (t.amount >> 8) & 0xff; }

}  // namespace

void Game::storyPlaceNodes(int kind, int count, int maxAmount) {
    if (count <= 0) return;
    std::vector<int> dist = computeDistances(level, player.x, player.y);
    std::vector<int> candidates;
    for (int i = 0; i < static_cast<int>(level.tiles.size()); ++i) {
        const Tile& t = level.tiles[static_cast<size_t>(i)];
        if (!t.walkable() || t.obj != ObjType::None) continue;
        if (i == level.idx(level.startX, level.startY)) continue;
        if (i == level.idx(level.exitX, level.exitY)) continue;
        if (dist[static_cast<size_t>(i)] >= kInf || dist[static_cast<size_t>(i)] < 4) continue;
        if (enemyAt(i % level.w, i / level.w) != nullptr) continue;
        candidates.push_back(i);
    }
    rng.shuffle(candidates);
    int placed = 0;
    for (int i : candidates) {
        if (placed >= count) break;
        Tile& t = level.tiles[static_cast<size_t>(i)];
        t.obj = ObjType::Terminal;
        const int sub = maxAmount > 1 ? rng.range(1, maxAmount) : 0;
        t.amount = kind | (sub << 8);
        ++placed;
    }
}

void Game::loadStoryLevel() {
    const double loadT0 = dbgClock();
    const int ev = storyEvent;
    const int biomeCount = static_cast<int>(biomeDefs().size());
    const int biome = clampInt(storyDiveBiome(ev), 0, biomeCount - 1);
    const int builtSector = clampInt(storyDiveSector(ev), 1, biomeCount);

    LevelBuildParams params;
    params.seed = rng.nextU64();
    params.sector = builtSector;
    params.biomeId = biome;
    params.forcedModifier = -1;
    params.abyss = false;
    LevelBuildResult built = buildLevel(params);
    level = std::move(built.level);
    // Story dives are single-level expeditions: the sector counter is not a
    // campaign depth and must not touch profile.bestDepth.
    sector = 1;
    level.sector = 1;

    resetLevelRuntime();
    for (const SpawnInfo& sp : built.spawns) spawnEnemy(sp.enemyId, sp.x, sp.y, sp.disguised, sp.boss, sp.elite, false);

    // Normal lore terminals are replaced by the event's own story nodes.
    for (Tile& t : level.tiles) {
        if (t.obj == ObjType::Terminal) {
            t.obj = ObjType::None;
            t.amount = 0;
        }
    }

    const StoryEventDef& def = storyEventDefs()[static_cast<size_t>(ev)];
    addLog(fmt("СОБЫТИЕ: %s", def.name.c_str()), def.accent);
    addLog(storyDiveGoalText(ev), pal::TextDim);

    switch (ev) {
        case 1: {
            // Пояс осколков. option: 0 «Тихий край», 1 «Сердце пояса», 2 «Старый шов».
            storyOption = clampInt(storyOption, 0, 2);
            storyProgress = 0;
            storyShrapnelX = storyShrapnelY = -1;
            static const int kFirstVolley[3] = {6, 3, 4};
            static const int kVolleyPeriod[3] = {7, 3, 4};
            static const int kVeins[3] = {4, 7, 6};
            storyShrapnelTimer = kFirstVolley[storyOption];
            storyAux = kVolleyPeriod[storyOption];
            storyPlaceNodes(static_cast<int>(StoryNodeKind::CeramicVein), kVeins[storyOption]);
            if (storyOption == 0) addLog(tr("Прорезь «Тихий край»: залпы редки, керамики мало."), pal::Cyan);
            else if (storyOption == 1) addLog(tr("Прорезь «Сердце пояса»: залпы чаще, керамики много."), pal::Amber);
            else addLog(tr("Прорезь «Старый шов»: средний риск и шанс найти маяк «Каллисто»."), pal::CyanBright);
            break;
        }
        case 2: {
            // Стражи: «Взять силой» — бой с двумя варденами.
            enemies.clear();
            int spawned = 0;
            for (int attempts = 0; attempts < 200 && spawned < 2; ++attempts) {
                const int rx = rng.range(2, level.w - 3), ry = rng.range(2, level.h - 3);
                if (!level.at(rx, ry).walkable() || level.at(rx, ry).obj != ObjType::None) continue;
                if (std::max(std::abs(rx - player.x), std::abs(ry - player.y)) < 5) continue;
                if (enemyAt(rx, ry) != nullptr) continue;
                spawnEnemy(E_KEEPER, rx, ry, false, true, false, false);
                if (!enemies.empty()) {
                    enemies.back().defId = "guardian_warden";
                    enemies.back().name = tr("Варден Стража");
                    enemies.back().aggroed = false;
                }
                ++spawned;
            }
            storyProgress = 0;
            addLog(tr("Два вардена Стража стерегут ключ. Одолейте их и найдите разлом."), pal::Amber);
            break;
        }
        case 3: {
            // «Каллисто»: три вылета. option = flight*100 + approach*10 + address.
            storyProgress = 0;
            const int flight = clampInt((storyOption / 100), 0, 2);
            const int approach = clampInt((storyOption / 10) % 10, 0, 1);
            storyPlaceNodes(static_cast<int>(StoryNodeKind::CallistoTerminal), 3);
            if (approach == 0) {
                player.maxOxygen += 20;
                player.oxygen = player.maxOxygen;
                addLog(tr("Подход «тихо»: кислорода больше, эха меньше."), pal::Cyan);
            } else {
                addLog(tr("Подход «напрямик»: быстрее, но охрана уже настороже."), pal::Amber);
            }
            addLog(fmt("Вылет %d: найдите терминалы борта и дойдите до разлома.", flight + 1), pal::Text);
            break;
        }
        case 4: {
            // Танцующие луны: лунное течение каждые 4 хода и три желоба.
            storyProgress = 0;
            storyPushTimer = 4;
            storyPushDir = 0;
            storyPhase = 0;
            std::vector<int> dist = computeDistances(level, player.x, player.y);
            std::vector<int> candidates;
            for (int i = 0; i < static_cast<int>(level.tiles.size()); ++i) {
                const Tile& t = level.tiles[static_cast<size_t>(i)];
                if (!t.walkable() || t.obj != ObjType::None) continue;
                if (dist[static_cast<size_t>(i)] >= kInf || dist[static_cast<size_t>(i)] < 5) continue;
                candidates.push_back(i);
            }
            rng.shuffle(candidates);
            int phase = 0;
            for (int i : candidates) {
                if (phase >= 3) break;
                Tile& t = level.tiles[static_cast<size_t>(i)];
                t.obj = ObjType::Terminal;
                // Each groove is marked as a phase 1..3 in its sub-field.
                t.amount = static_cast<int>(StoryNodeKind::LunarGroove) | ((phase + 1) << 8);
                ++phase;
            }
            addLog(tr("Лунное течение: каждые 4 хода всё сдвигает на клетку. Желоба открыты в свою фазу."), pal::Cyan);
            break;
        }
        case 5: {
            // Великий отлив: таймер 40 ходов, Прилив/резец на старте.
            storyTimer = 40;
            storyAux = storyOption & 3;
            if (storyOption & 1) storyTimer += 10;
            storyWhaleHp = 3;
            storyWhaleKilled = false;
            storyPlaceNodes(static_cast<int>(StoryNodeKind::WhaleCarcass), 1);
            if (storyOption & 1) addLog(tr("Прилив удержан: +10 ходов, центральный свод открыт."), pal::Cyan);
            if (storyOption & 2) addLog(tr("Лунный резец вскрыл свод без траты Прилива."), pal::CyanBright);
            addLog(fmt("До возврата прилива: %d ходов. Успейте дойти до разлома.", storyTimer), pal::Amber);
            // A couple of extra vaults to make the dive worthwhile.
            storyPlaceNodes(static_cast<int>(StoryNodeKind::Vault), 2);
            break;
        }
        case 7: {
            // Карантин: спуск в очаг, три поющих узла.
            storyProgress = 0;
            storyPlaceNodes(static_cast<int>(StoryNodeKind::SingingNode), 3);
            addLog(tr("Три поющих узла заражённого отсека. Погасите их все и дойдите до разлома."), pal::Magenta);
            break;
        }
        case 11: {
            // Стеклянный сад: ТИШИНА, шкала «Треск» 0–5.
            storyCrack = 0;
            storyQuietTurns = 0;
            storyNoiseThisTurn = 0;
            storyAux = 0;
            storyProgress = 0;
            storyPlaceNodes(static_cast<int>(StoryNodeKind::FrozenVoice), 3);
            addLog(tr("ТИШИНА: сонар, разряд, ультиматив и термозалп добавляют «Треск». Каждые два тихих хода — спад."),
                   pal::Cyan);
            addLog(tr("Найдите три замёрзших голоса и дойдите до разлома. На 5 треска обваливается свод."),
                   pal::TextDim);
            break;
        }
        case 13: {
            // Тихая колония: узлы питания, свет = тревога.
            storyProgress = 0;
            storyPlaceNodes(static_cast<int>(StoryNodeKind::LightNode), 3);
            addLog(tr("СВЕТ: узел питания включает комнату, но будит охрану. Найдёте выход — решите судьбу колонии."),
                   pal::Amber);
            break;
        }
        default:
            break;
    }

    computeFOV();
    dbgLog(DebugLevel::Info, "story: loaded event=%d option=%d level=%dx%d biome=%d enemies=%zu in %.1f ms", ev,
           storyOption, level.w, level.h, biome, enemies.size(), (dbgClock() - loadT0) * 1000.0);
}

void Game::storyFail(const std::string& reason) {
    if (storyFailed) return;
    storyFailed = true;
    storyRequestFinish = true;
    addLog(reason, pal::Red);
}

void Game::storyNoise(int amount) {
    if (!isStory() || storyEvent != 11 || amount <= 0) return;
    storyNoiseThisTurn += amount;
    const int before = storyCrack;
    storyCrack = std::min(5, storyCrack + amount);
    storyQuietTurns = 0;
    if (storyCrack != before) {
        addLog(fmt("Треск +%d — %d / 5.", amount, storyCrack), storyCrack >= 3 ? pal::Red : pal::Amber);
    }
}

void Game::storySpawnFrozen() {
    int spawned = 0;
    for (int attempts = 0; attempts < 300 && spawned < 2; ++attempts) {
        const int rx = rng.range(1, std::max(1, level.w - 2));
        const int ry = rng.range(1, std::max(1, level.h - 2));
        if (!level.at(rx, ry).walkable() || level.at(rx, ry).obj != ObjType::None) continue;
        const int d = std::max(std::abs(rx - player.x), std::abs(ry - player.y));
        if (d < 4 || d > 12) continue;
        if (enemyAt(rx, ry) != nullptr) continue;
        spawnEnemy(E_PROWLER, rx, ry, false, false, false, false);
        if (!enemies.empty()) {
            enemies.back().name = tr("Замёрзший");
            enemies.back().aggroed = true;
            enemies.back().defId = "frozen";
        }
        ++spawned;
    }
    if (spawned > 0) addLog(tr("Треск разбудил замёрзших! Они поднимаются из льда."), pal::Red);
}

void Game::storyShrapnelVolley() {
    if (storyShrapnelX < 0 || storyShrapnelY < 0) return;
    const int x0 = storyShrapnelX, y0 = storyShrapnelY;
    bool hitPlayer = false;
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            const int x = x0 + dx, y = y0 + dy;
            if (!level.inside(x, y)) continue;
            Tile& t = level.at(x, y);
            if (x == player.x && y == player.y) hitPlayer = true;
            if (nodeKind(t) == static_cast<int>(StoryNodeKind::CeramicVein)) {
                t.obj = ObjType::None;
                t.amount = 0;
                addLog(tr("Залп разрушил керамическую жилу без добычи."), pal::Amber);
            }
            addSparks(x + 0.5f, y + 0.5f, pal::Orange, 8, 1.6f);
        }
    }
    addScreenFlash(rgba(255, 120, 60, 50), 0.16f);
    shakeTime = std::max(shakeTime, 0.3f);
    addLog(tr("Шрапнельный залп накрыл отмеченную область."), pal::Orange);
    if (hitPlayer) hurtPlayer(15, "Шрапнель");
    storyShrapnelX = storyShrapnelY = -1;
}

void Game::storyPushTide() {
    const int dir = clampInt(storyPushDir, 0, 3);
    const int dx = kDirX[dir], dy = kDirY[dir];
    static const char* arrows[4] = {"→", "↓", "←", "↑"};
    // Creatures: enemies first, then the player.
    for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
        Enemy& e = enemies[i];
        if (e.hp <= 0 || e.w > 1) continue;
        const int nx = e.x + dx, ny = e.y + dy;
        if (!level.inside(nx, ny) || !level.at(nx, ny).walkable()) continue;
        if (nx == player.x && ny == player.y) continue;
        if (enemyAt(nx, ny) != nullptr) continue;
        e.x = nx;
        e.y = ny;
    }
    {
        const int nx = player.x + dx, ny = player.y + dy;
        if (level.inside(nx, ny) && level.at(nx, ny).walkable() && enemyAt(nx, ny) == nullptr) {
            player.x = nx;
            player.y = ny;
            pickupAt(nx, ny);
        }
    }
    // Loose pickups ride the current as well.
    std::vector<int> movable;
    for (int i = 0; i < static_cast<int>(level.tiles.size()); ++i) {
        const ObjType o = level.tiles[static_cast<size_t>(i)].obj;
        if (o == ObjType::Tritium || o == ObjType::Repair || o == ObjType::Cell || o == ObjType::Antidote ||
            o == ObjType::Oxygen) {
            movable.push_back(i);
        }
    }
    // Order the move so that items pushed into an occupied tile do not clobber
    // another item (scan from the destination side backwards).
    if (dx > 0 || dy > 0) std::reverse(movable.begin(), movable.end());
    for (int i : movable) {
        const int x = i % level.w, y = i / level.w;
        const int nx = x + dx, ny = y + dy;
        if (!level.inside(nx, ny)) continue;
        Tile& from = level.at(x, y);
        Tile& to = level.at(nx, ny);
        if (!to.walkable() || to.obj != ObjType::None) continue;
        to.obj = from.obj;
        to.amount = from.amount;
        from.obj = ObjType::None;
        from.amount = 0;
    }
    addLog(fmt("Лунное течение: толчок %s", arrows[dir]), pal::Cyan);
    addRing(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 1.6f, 0.35f);
}

void Game::updateStoryTurn() {
    const int ev = storyEvent;
    if (ev == 11) {
        // TISHINA: quiet turns let the ice settle.
        if (storyNoiseThisTurn == 0) {
            if (++storyQuietTurns >= 2) {
                storyQuietTurns = 0;
                if (storyCrack > 0) {
                    --storyCrack;
                    addLog(fmt("Тишина: треск спадает — %d / 5.", storyCrack), pal::Cyan);
                }
            }
        } else {
            storyQuietTurns = 0;
        }
        storyNoiseThisTurn = 0;
        if (storyCrack >= 5) {
            storyFail(tr("Треск достиг 5: своды обваливаются. Стеклянный сад не прощает шума."));
            return;
        }
        if (storyCrack >= 3 && (storyAux & 1) == 0) {
            storyAux |= 1;
            storySpawnFrozen();
        }
        return;
    }
    if (ev == 1) {
        if (storyShrapnelTimer > 0) --storyShrapnelTimer;
        if (storyShrapnelTimer <= 0) {
            storyShrapnelVolley();
            storyShrapnelX = storyShrapnelY = -1;
            storyShrapnelTimer = std::max(2, storyAux);
            if (player.hp <= 0) return;
        } else if (storyShrapnelTimer == 1 && storyShrapnelX < 0) {
            // Mark the 2×2 volley zone one turn ahead so the pilot can step out.
            for (int attempt = 0; attempt < 200; ++attempt) {
                const int cx = player.x + rng.range(-7, 7);
                const int cy = player.y + rng.range(-7, 7);
                if (cx < 1 || cy < 1 || cx >= level.w - 2 || cy >= level.h - 2) continue;
                if (!level.at(cx, cy).walkable() || !level.at(cx + 1, cy + 1).walkable()) continue;
                if (cx == player.x && cy == player.y) continue;
                storyShrapnelX = cx;
                storyShrapnelY = cy;
                break;
            }
            if (storyShrapnelX >= 0) addLog(tr("Шрапнель: залп через ход в отмеченной зоне 2×2."), pal::Orange);
        }
        return;
    }
    if (ev == 4) {
        if (storyPushTimer > 0) --storyPushTimer;
        if (storyPushTimer <= 0) {
            storyPushTide();
            storyPushTimer = 4;
            storyPhase = (storyPhase + 1) % 3;
            storyPushDir = (storyPushDir + 1) % 4;
            if (player.hp <= 0) return;
        }
        return;
    }
    if (ev == 5) {
        if (storyTimer > 0) --storyTimer;
        if (storyTimer <= 0) {
            storyFail(tr("Прилив вернулся. Своды закрылись, добыча не вынесена."));
            return;
        }
        if (storyTimer <= 10 && storyTimer > 0) {
            addLog(fmt("Прилив вернётся через %d ходов!", storyTimer), pal::Amber);
        }
        return;
    }
}

bool Game::storyInteractTile() {
    Tile& t = level.at(player.x, player.y);
    const int ev = storyEvent;

    if (t.obj == ObjType::Exit) {
        std::string need;
        if (ev == 1 && storyProgress < 3)
            need = tr("Нужно вынести минимум три керамические жилы.");
        else if (ev == 2) {
            for (const Enemy& e : enemies) {
                if (e.hp > 0) {
                    need = tr("Сначала одолейте обоих варденов.");
                    break;
                }
            }
        } else if (ev == 3 && storyProgress < 1)
            need = tr("Терминалы борта ещё не прослушаны.");
        else if (ev == 4 && storyProgress < 1)
            need = tr("Активируйте хотя бы один лунный желоб.");
        else if (ev == 7 && storyProgress < 3)
            need = tr("Поющие узлы ещё звучат.");
        else if (ev == 11 && storyProgress < 3)
            need = tr("Три замёрзших голоса ещё не найдены.");
        else if (ev == 13 && storyProgress < 1)
            need = tr("Нужно включить хотя бы один узел питания.");
        if (!need.empty()) {
            addLog(need, pal::Amber);
            return true;
        }
        storyCompleted = true;
        storyRequestFinish = true;
        addLog(tr("Разлом открыт. Экспедиция возвращается на «Калисто-II»."), pal::Green);
        return true;
    }

    if (t.obj != ObjType::Terminal) return false;
    const int kind = nodeKind(t);
    const int sub = nodeSub(t);
    switch (static_cast<StoryNodeKind>(kind)) {
        case StoryNodeKind::CeramicVein: {
            t.obj = ObjType::None;
            t.amount = 0;
            ++storyProgress;
            addLog(fmt("Керамическая жила вырублена: %d / 3.", std::min(3, storyProgress)), pal::CyanBright);
            addFloat(player.x + 0.5f, player.y, tr("ЖИЛА"), pal::CyanBright, 16.0f);
            break;
        }
        case StoryNodeKind::LunarGroove: {
            const int needPhase = (sub + 2) % 3;  // sub 1..3 → phase 0..2
            if (storyPhase != needPhase) {
                addLog(fmt("Желоб откроется в фазу %d (сейчас фаза %d).", needPhase + 1, storyPhase + 1),
                       pal::Amber);
                return true;
            }
            t.obj = ObjType::None;
            t.amount = 0;
            ++storyProgress;
            addLog(fmt("Лунный желоб активирован: %d / 3.", storyProgress), pal::CyanBright);
            addFloat(player.x + 0.5f, player.y, tr("ЛУННАЯ ЛИНЗА"), pal::CyanBright, 16.0f);
            break;
        }
        case StoryNodeKind::WhaleCarcass: {
            if (storyWhaleHp > 0) {
                --storyWhaleHp;
                addLog(fmt("Разделка туши: осталось %d.", storyWhaleHp), pal::Amber);
                addFloat(player.x + 0.5f, player.y, tr("ТУША КИТА"), pal::Amber, 15.0f);
                if (storyWhaleHp <= 0 || rng.chance(0.35f)) {
                    t.obj = ObjType::None;
                    t.amount = 0;
                    // The awakened whale is a mini-boss.
                    int sx = player.x + 2, sy = player.y;
                    for (int attempts = 0; attempts < 100; ++attempts) {
                        sx = clampInt(player.x + rng.range(-4, 4), 1, level.w - 2);
                        sy = clampInt(player.y + rng.range(-4, 4), 1, level.h - 2);
                        if (level.at(sx, sy).walkable() && level.at(sx, sy).obj == ObjType::None &&
                            enemyAt(sx, sy) == nullptr && (sx != player.x || sy != player.y))
                            break;
                    }
                    spawnEnemy(E_SCORPION, sx, sy, false, true, false, false);
                    if (!enemies.empty()) {
                        Enemy& w = enemies.back();
                        w.defId = "necrotic_whale";
                        w.name = tr("Некротический кит");
                        w.hp = w.maxHp = std::max(w.maxHp, 80);
                        w.aggroed = true;
                        w.tritiumDrop = 0;
                    }
                    addLog(tr("Некротический кит проснулся! Можно убить его или уйти."), pal::Red);
                    addScreenFlash(rgba(184, 224, 200, 60), 0.22f);
                    shakeTime = std::max(shakeTime, 0.35f);
                }
            }
            break;
        }
        case StoryNodeKind::SingingNode: {
            t.obj = ObjType::None;
            t.amount = 0;
            ++storyProgress;
            player.fear = std::max(player.fear, 2);
            hurtPlayer(2, "Шёпот поющего узла");
            addLog(fmt("Поющий узел погашен: %d / 3.", storyProgress), pal::Magenta);
            addRing(player.x + 0.5f, player.y + 0.5f, pal::Magenta, 1.8f, 0.5f);
            break;
        }
        case StoryNodeKind::FrozenVoice: {
            t.obj = ObjType::None;
            t.amount = 0;
            ++storyProgress;
            addLog(fmt("Замёрзший голос услышан: %d / 3.", storyProgress), pal::CyanBright);
            addFloat(player.x + 0.5f, player.y, tr("ГОЛОС"), pal::CyanBright, 16.0f);
            break;
        }
        case StoryNodeKind::LightNode: {
            t.obj = ObjType::None;
            t.amount = 0;
            ++storyProgress;
            player.fovBase += 1;
            int woke = 0;
            for (Enemy& e : enemies) {
                if (e.hp <= 0) continue;
                if (std::max(std::abs(e.x - player.x), std::abs(e.y - player.y)) <= 12) {
                    if (!e.aggroed) ++woke;
                    e.aggroed = true;
                }
            }
            addLog(tr("Свет включён. Тревога: охрана заметила вас."), pal::Amber);
            if (woke > 0) addLog(fmt("Пробуждено врагов: %d.", woke), pal::Amber);
            addFloat(player.x + 0.5f, player.y, tr("СВЕТ = ТРЕВОГА"), pal::Amber, 15.0f);
            break;
        }
        case StoryNodeKind::CallistoTerminal: {
            t.obj = ObjType::None;
            t.amount = 0;
            ++storyProgress;
            addLog(fmt("Терминал борта «Каллисто» прослушан: %d / 3.", storyProgress), pal::CyanBright);
            addFloat(player.x + 0.5f, player.y, tr("ЗАПИСЬ"), pal::CyanBright, 16.0f);
            break;
        }
        case StoryNodeKind::Vault: {
            t.obj = ObjType::None;
            t.amount = 0;
            const int bonus = applyTritiumBonus(8);
            carriedTritium += bonus;
            addLog(fmt("Приливный свод вскрыт: +%d трития.", bonus), pal::CyanBright);
            addFloat(player.x + 0.5f, player.y, fmt("+%d", bonus), pal::CyanBright, 17.0f);
            break;
        }
        default:
            return false;
    }
    // These interactions are the pilot's action for the turn.
    if (player.hp > 0) endTurn();
    return true;
}

void Game::storySpawnBeaconMimic() {
    std::vector<int> tritiumTiles;
    for (int i = 0; i < static_cast<int>(level.tiles.size()); ++i) {
        const Tile& t = level.tiles[static_cast<size_t>(i)];
        if (t.obj != ObjType::Tritium || !t.walkable()) continue;
        const int x = i % level.w, y = i / level.w;
        if (enemyAt(x, y) != nullptr) continue;
        tritiumTiles.push_back(i);
    }
    if (tritiumTiles.empty()) {
        for (int i = 0; i < static_cast<int>(level.tiles.size()); ++i) {
            const Tile& t = level.tiles[static_cast<size_t>(i)];
            if (!t.walkable() || t.obj != ObjType::None) continue;
            const int x = i % level.w, y = i / level.w;
            if (enemyAt(x, y) != nullptr) continue;
            if (i == level.idx(level.startX, level.startY)) continue;
            tritiumTiles.push_back(i);
        }
    }
    if (tritiumTiles.empty()) return;
    const int pick = tritiumTiles[static_cast<size_t>(rng.range(0, static_cast<int>(tritiumTiles.size()) - 1))];
    const int x = pick % level.w, y = pick / level.w;
    spawnEnemy(E_MIMIC, x, y, true, false, false, false);
    if (!enemies.empty()) {
        enemies.back().defId = "false_beacon_mimic";
        enemies.back().name = tr("Химера-мимик");
    }
    addLog(tr("Ложный маяк: в залежи трития притаилась Химера-мимик."), pal::Amber);
}

}  // namespace triton
