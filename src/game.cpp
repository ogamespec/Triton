#include "game.h"

#include "data.h"
#include "debug.h"
#include "gfx.h"
#include "level.h"
#include "story.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace triton {

namespace {

int sgn(int v) { return (v > 0) - (v < 0); }
int cheb(int x0, int y0, int x1, int y1) { return std::max(std::abs(x0 - x1), std::abs(y0 - y1)); }
int manhattan(int x0, int y0, int x1, int y1) { return std::abs(x0 - x1) + std::abs(y0 - y1); }

std::vector<Vec2i> linePoints(int x0, int y0, int x1, int y1) {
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

const int DX8[8] = {1, -1, 0, 0, 1, 1, -1, -1};
const int DY8[8] = {0, 0, 1, -1, 1, -1, 1, -1};

// Lowercase consumable names for logs and floating texts, indexed by slot.
const char* consumableName(int idx) {
    static const char* kNames[ITEM_COUNT] = {"ремкомплект", "энергоячейка", "антидот", "кислородный баллон"};
    return idx >= 0 && idx < ITEM_COUNT ? kNames[idx] : "?";
}

const char* modeDebugName(GameMode mode) {
    switch (mode) {
        case GameMode::Campaign: return "campaign";
        case GameMode::Abyss: return "abyss";
        case GameMode::LavaReefs: return "lava";
        case GameMode::CoreDefense: return "defense";
        case GameMode::Abyssal: return "abyssal";
        case GameMode::Story: return "story";
    }
    return "?";
}

}  // namespace

// ---------------------------------------------------------------------------
// Setup and level loading
// ---------------------------------------------------------------------------

void Game::newRun(Profile& prof, int shuttle, uint64_t seed, GameMode newMode, int storyId, int storyOpt) {
    const double runT0 = dbgClock();
    profile = &prof;
    inRun = true;
    mode = newMode;
    shuttleIdx = clampInt(shuttle, 0, static_cast<int>(shuttleDefs().size()) - 1);
    dbgLog(DebugLevel::Info, "run: new mode=%s shuttle=%d seed=%llu debug{items=%d god=%d}",
           modeDebugName(mode), shuttleIdx, static_cast<unsigned long long>(seed), debugInfiniteItems ? 1 : 0,
           debugGodMode ? 1 : 0);
    if (profile) {
        profile->runs++;
        profile->lastShuttle = shuttleIdx;
        if (mode == GameMode::Abyss) profile->abyssRuns++;
        else if (mode == GameMode::LavaReefs) profile->lavaRuns++;
        else if (mode == GameMode::CoreDefense) profile->coreRuns++;
        else if (mode == GameMode::Abyssal) profile->abyssalRuns++;
    }
    const ShuttleDef& sh = shuttleDefs()[static_cast<size_t>(shuttleIdx)];
    const auto& upg = prof.upgrades[static_cast<size_t>(shuttleIdx)];
    artifactFx = collectArtifactEffects(prof, shuttleIdx);
    artifactsFound.fill(false);

    player = PlayerState{};
    player.maxHp = 70 + upg[U_HULL] * 12 + sh.hpDelta + artifactFx.maxHp;
    if (player.maxHp < 25) player.maxHp = 25;
    player.hp = player.maxHp;
    player.maxEnergy = 9 + upg[U_REACTOR] + sh.energyDelta + artifactFx.maxEnergy;
    if (player.maxEnergy < 3) player.maxEnergy = 3;
    player.energy = player.maxEnergy;
    player.maxOxygen = OXYGEN_BASE_MAX + sh.oxygenDelta + artifactFx.maxOxygen;
    if (player.maxOxygen < 40) player.maxOxygen = 40;
    player.oxygen = player.maxOxygen;
    player.dmg = 7 + upg[U_HARPOON] + sh.dmgDelta + artifactFx.damage;
    if (player.dmg < 2) player.dmg = 2;
    player.range = 6 + sh.rangeDelta + artifactFx.harpoonRange;
    player.fovBase = 6 + upg[U_SCANNER] + sh.fovDelta;
    player.sonarRadius = 8 + upg[U_SCANNER];
    player.aggroMod = sh.aggroDelta;
    player.dmgTakenMod = sh.dmgTakenDelta;
    player.acidResist = sh.acidResist + artifactFx.acidResist;
    player.regenTurns = sh.regenTurns;
    if (artifactFx.regenEvery > 0)
        player.regenTurns =
            player.regenTurns > 0 ? std::min(player.regenTurns, artifactFx.regenEvery) : artifactFx.regenEvery;
    player.consumables[0] = 1 + sh.extraRepair;
    player.consumables[1] = 1 + sh.extraCell;
    player.consumables[2] = 1 + sh.extraAntidote;
    player.consumables[3] = 0;  // oxygen canisters are never free; stock stays in the dock
    player.sonarCd = player.shockCd = player.sonarTurns = player.energyTick = 0;
    player.poison = player.fear = player.blind = 0;
    player.hitFlash = 0.0f;
    player.abilityCd = 0;
    player.ultCharge = std::min(ultimateChargeNeed(), 15 + 5 * upg[U_ULTIMATE] + artifactFx.ultChargeStart);
    player.shield = player.shieldTurns = 0;
    if (artifactFx.startShield > 0) {
        player.shield = artifactFx.startShield;
        player.shieldTurns = artifactFx.startShieldTurns;
    }
    player.stealthTurns = 0;
    player.symbiosisTurns = player.symbiosisHeal = 0;
    oxygenExertion = 0;

    seedValue = static_cast<int>(seed & 0x7fffffff);
    rng = RNG(seed);
    fxRng = RNG(seed ^ 0x5EEDF00DULL);
    sector = 1;
    turn = 0;
    carriedTritium = 0;
    kills = 0;
    bossKills = 0;
    loreFoundThisRun = 0;
    itemsUsed = 0;
    damageTaken = 0;
    turnsTaken = 0;
    sectorsCleared = 0;
    requestLore = false;
    targetLoreIndex = -1;
    requestFinalChoice = false;
    targeting = false;
    aimKind = AimKind::None;
    shakeTime = 0.0f;
    damageFlash = 0.0f;
    controlLock = 0.0f;
    fxFlash = 0.0f;
    fxFlashMax = 0.001f;
    enemies.clear();
    effects.clear();
    logs.clear();
    turrets.clear();
    lavaFront = 0;
    lavaCountdown = 0;
    lavaSpawnTimer = 0;
    coreX = coreY = 0;
    coreHp = coreMaxHp = 0;
    wave = 0;
    waveTimer = 0;
    waveActive = false;
    wavesCleared = 0;
    echoTimer = 14;
    windowShifted = false;
    abyssalSpawned_.clear();
    abyssalVisited_.clear();
    mawHowlEvents = 0;
    storyEvent = newMode == GameMode::Story ? storyId : -1;
    storyOption = storyOpt;
    storyProgress = 0;
    storyTimer = 0;
    storyCrack = 0;
    storyQuietTurns = 0;
    storyNoiseThisTurn = 0;
    storyPushTimer = 0;
    storyPushDir = 0;
    storyPhase = 0;
    storyShrapnelTimer = 0;
    storyShrapnelX = -1;
    storyShrapnelY = -1;
    storyAux = 0;
    storyWhaleHp = 0;
    storyWhaleKilled = false;
    storyCompleted = false;
    storyFailed = false;
    storyRequestFinish = false;
    if (mode == GameMode::LavaReefs) loadLavaLevel();
    else if (mode == GameMode::CoreDefense) loadDefenseLevel();
    else if (mode == GameMode::Abyssal) loadAbyssalDive();
    else if (mode == GameMode::Story) loadStoryLevel();
    else loadSector(1);
    // Level loaders reset transient shield state; an artifact that grants a
    // starting shield must be applied after them.
    if (artifactFx.startShield > 0) {
        player.shield = std::max(player.shield, artifactFx.startShield);
        player.shieldTurns = std::max(player.shieldTurns, artifactFx.startShieldTurns);
    }
    dbgLog(DebugLevel::Info, "run: ready in %.1f ms: hp=%d/%d energy=%d/%d oxygen=%d/%d sector=%d",
           (dbgClock() - runT0) * 1000.0, player.hp, player.maxHp, player.energy, player.maxEnergy, player.oxygen,
           player.maxOxygen, sector);
}

void Game::loadSector(int newSector) {
    const double loadT0 = dbgClock();
    const int biomeCount = static_cast<int>(biomeDefs().size());
    sector = clampInt(newSector, 1, isAbyss() ? ABYSS_MAX_SECTOR : biomeCount);
    const int biomeIndex = (sector - 1) % biomeCount;
    LevelBuildParams params;
    params.seed = rng.nextU64();
    params.sector = sector;
    params.biomeId = biomeIndex;
    params.forcedModifier = -1;
    params.abyss = isAbyss();
    dbgLog(DebugLevel::Info, "sector: loading sector=%d mode=%s biome=%d seed=%llu", sector, modeDebugName(mode),
           biomeIndex, static_cast<unsigned long long>(params.seed));
    LevelBuildResult built = buildLevel(params);
    level = std::move(built.level);
    bool newAbyssRecord = false;
    if (profile) {
        if (isAbyss()) {
            if (sector > profile->abyssBest) {
                // The very first entry (sector 1) just seeds the record; later
                // boundaries are worth a message in the log.
                newAbyssRecord = profile->abyssBest > 0;
                profile->abyssBest = sector;
            }
        } else if (sector > profile->bestDepth) {
            profile->bestDepth = sector;
        }
    }

    enemies.clear();
    effects.clear();
    controlLock = 0.0f;
    fxFlash = 0.0f;
    logs.clear();
    requestLore = false;
    targetLoreIndex = -1;
    requestFinalChoice = false;
    targeting = false;
    aimKind = AimKind::None;
    player.x = level.startX;
    player.y = level.startY;
    ventCountdown = VENT_FIRST_DELAY;
    oxygenExertion = 0;
    player.lastDx = 0;
    player.lastDy = -1;
    player.poison = 0;
    player.fear = 0;
    player.blind = 0;
    player.sonarCd = 0;
    player.shockCd = 0;
    player.sonarTurns = 0;
    player.abilityCd = 0;
    player.shield = player.shieldTurns = 0;
    player.stealthTurns = 0;
    player.symbiosisTurns = player.symbiosisHeal = 0;
    player.energyTick = 0;
    player.regenCounter = 0;
    player.hitFlash = 0.0f;
    player.oxygen = player.maxOxygen;
    if (sector > 1) {
        player.energy = std::min(player.maxEnergy, player.energy + 2);
    }
    for (const SpawnInfo& sp : built.spawns) {
        spawnEnemy(sp.enemyId, sp.x, sp.y, sp.disguised, sp.boss, sp.elite, false);
    }
    const BiomeDef& bio = biomeDef(biomeIndex);
    if (isAbyss()) addLog(fmt("СЕКТОР %02d · БЕЗДНА · КРУГ %d", sector, abyssCycle()), pal::CyanBright);
    else addLog(fmt("СЕКТОР %02d · %s", sector, bio.chapter.c_str()), pal::CyanBright);
    addLog(fmt("%s. %s", level.name.c_str(), bio.enterLog.c_str()), pal::Text);
    if (newAbyssRecord) addLog(fmt("Новый рекорд Бездны: сектор %02d.", sector), pal::Amber);
    {
        const ModifierDef& md = modDef(level.modifierId);
        addLog(fmt("Аномалия сектора — %s: %s", md.name.c_str(), md.desc.c_str()), md.color);
    }
    if (level.finalSector) {
        addLog("Пожиратель Глубин охраняет Сердце Тритона. Уничтожьте его, чтобы активировать ядро.", pal::Amber);
    } else if (bio.bossId >= 0) {
        addLog(fmt("%s где-то в глубине сектора. Найдите выход, но будьте готовы.", enemyDef(bio.bossId).role.c_str()),
               pal::TextDim);
    }
    if (isAbyss() && sector > 1 && (sector - 1) % biomeCount == 0) {
        // Every completed circle through the nine biomes strengthens the diver:
        // the enemies get tougher in the Abyss as well, so the descent can go on.
        player.maxHp += 12;
        player.hp = std::min(player.maxHp, player.hp + 12);
        player.dmg += 1;
        player.maxOxygen += 10;
        player.oxygen = std::min(player.maxOxygen, player.oxygen + 10);
        bool energyUp = false;
        if (abyssCycle() % 3 == 0 && player.maxEnergy < 18) {
            player.maxEnergy += 1;
            player.energy = std::min(player.maxEnergy, player.energy + 1);
            energyUp = true;
        }
        addLog(energyUp ? "Абиссальная адаптация: корпус +12, урон +1, запас энергии +1, кислород +10."
                        : "Абиссальная адаптация: корпус +12, урон +1, кислород +10.",
               pal::Green);
        addFloat(player.x + 0.5f, player.y + 0.3f, "АДАПТАЦИЯ", pal::Green, 17.0f);
    }
    computeFOV();
    dbgLog(DebugLevel::Info,
           "sector: ready sector=%d level=%dx%d rooms=%zu enemies=%zu exit=(%d,%d) start=(%d,%d) in %.1f ms",
           sector, level.w, level.h, level.rooms.size(), enemies.size(), level.exitX, level.exitY, player.x,
           player.y, (dbgClock() - loadT0) * 1000.0);
}

void Game::resetLevelRuntime() {
    enemies.clear();
    effects.clear();
    controlLock = 0.0f;
    fxFlash = 0.0f;
    logs.clear();
    requestLore = false;
    targetLoreIndex = -1;
    requestFinalChoice = false;
    targeting = false;
    aimKind = AimKind::None;
    player.x = level.startX;
    player.y = level.startY;
    ventCountdown = VENT_FIRST_DELAY;
    oxygenExertion = 0;
    player.lastDx = 0;
    player.lastDy = -1;
    player.poison = 0;
    player.fear = 0;
    player.blind = 0;
    player.sonarCd = 0;
    player.shockCd = 0;
    player.sonarTurns = 0;
    player.abilityCd = 0;
    player.shield = player.shieldTurns = 0;
    player.stealthTurns = 0;
    player.symbiosisTurns = player.symbiosisHeal = 0;
    player.energyTick = 0;
    player.regenCounter = 0;
    player.hitFlash = 0.0f;
    player.oxygen = player.maxOxygen;
}

void Game::loadLavaLevel() {
    const double loadT0 = dbgClock();
    LevelBuildResult built = buildLavaReefsLevel(rng.nextU64());
    level = std::move(built.level);
    resetLevelRuntime();
    lavaFront = std::min(LAVA_INITIAL_FRONT, level.w / 2);
    refreshLavaFront();
    lavaCountdown = LAVA_FIRST_ADVANCE;
    lavaSpawnTimer = 16;
    addLog("КОНТРАКТ: ЛАВОВЫЕ РИФЫ", pal::Orange);
    addLog(fmt("%s. Расплав наступает слева. Уходите вправо или всплывайте с тритием.", level.name.c_str()),
           pal::Text);
    addLog(fmt("Лава двинется через %d ходов. Карта продолжается в бесконечность.", lavaCountdown),
           pal::Amber);
    computeFOV();
    dbgLog(DebugLevel::Info, "lava: ready level=%dx%d start=(%d,%d) in %.1f ms", level.w, level.h, player.x,
           player.y, (dbgClock() - loadT0) * 1000.0);
}

void Game::loadDefenseLevel() {
    const double loadT0 = dbgClock();
    LevelBuildResult built = buildCoreDefenseLevel(rng.nextU64());
    level = std::move(built.level);
    resetLevelRuntime();
    coreX = level.exitX;
    coreY = level.exitY;
    coreMaxHp = DEFENSE_CORE_HP;
    coreHp = coreMaxHp;
    wave = 0;
    waveTimer = DEFENSE_FIRST_WAVE;
    waveActive = false;
    wavesCleared = 0;
    turrets.clear();
    addLog("КОНТРАКТ: ЗАЩИТА ЯДРА", pal::CyanBright);
    addLog(fmt("%s. Бур активирован: шагайте в породу, чтобы пробивать стены.", level.name.c_str()), pal::Text);
    addLog("Сонар (G) показывает пещеры за породой. Тритий в пещерах — валюта для турелей.", pal::TextDim);
    addLog(fmt("Первая волна через %d ходов.", waveTimer), pal::Amber);
    computeFOV();
    dbgLog(DebugLevel::Info, "defense: ready level=%dx%d core=(%d,%d) firstWave=%d in %.1f ms", level.w, level.h,
           coreX, coreY, waveTimer, (dbgClock() - loadT0) * 1000.0);
}

// ---------------------------------------------------------------------------
// Abyssal: the huge persistent plain of the «АБИССАЛЬ» event
// ---------------------------------------------------------------------------

void Game::loadAbyssalDive() {
    if (!world) return;
    const double loadT0 = dbgClock();
    std::vector<AbyssalSpawn> spawns;
    const Vec2i landing = world->pickLanding(rng);
    world->materializeWindow(level, landing.x, landing.y, spawns);
    dbgLog(DebugLevel::Info, "abyssal: window world=(%d,%d) origin=(%d,%d) size=%dx%d", landing.x, landing.y,
           level.originX, level.originY, level.w, level.h);

    level.sector = 1;
    // Route biome-indexed art lookups (debris, decals) to the appended
    // «Мёртвая равнина» set.
    level.biomeId = ABYSSAL_ART_INDEX;
    level.modifierId = MOD_NONE;
    level.seed = static_cast<uint32_t>(world->seed());
    level.finalSector = false;
    static const char* adj[] = {"Мёртвая", "Безмолвная", "Чёрная", "Тяжёлая", "Глухая"};
    static const char* noun[] = {"равнина", "отмель", "пустошь", "впадина"};
    level.name = fmt("%s %s", tr(adj[rng.range(0, 4)]).c_str(), tr(noun[rng.range(0, 3)]).c_str());

    const int landingLx = landing.x - level.originX;
    const int landingLy = landing.y - level.originY;
    level.startX = landingLx;
    level.startY = landingLy;
    level.exitX = level.startX;
    level.exitY = level.startY;
    resetLevelRuntime();
    echoTimer = rng.range(12, 20);
    windowShifted = false;

    // Fauna and the ark garrisons visible from the landing zone.
    spawnAbyssalSpawns(spawns, landingLx, landingLy);

    // The apex predator starts buried somewhere in the dark, 100–140 tiles out
    // — on open ground, never inside a cave massif or an ark hull.
    {
        int mlx = 6, mly = 6;
        for (int attempt = 0; attempt < 24; ++attempt) {
            const float ang = rng.unit() * 6.28318f;
            const int dist = rng.range(100, 140);
            const int mwx = clampInt(landing.x + static_cast<int>(std::lround(std::cos(ang) * dist)), 8,
                                     ABYSSAL_WORLD_SIZE - 9);
            const int mwy = clampInt(landing.y + static_cast<int>(std::lround(std::sin(ang) * dist)), 8,
                                     ABYSSAL_WORLD_SIZE - 9);
            // Clamp into the current window so the footprint is always valid.
            mlx = clampInt(mwx - level.originX, 6, level.w - 7);
            mly = clampInt(mwy - level.originY, 6, level.h - 7);
            if (!world->spotSheltered(mlx + level.originX, mly + level.originY)) break;
        }
        spawnEnemy(E_ABYSSMAW, mlx, mly, false, true, false, false);
    }

    addLog("СОБЫТИЕ: АБИССАЛЬ", pal::CyanBright);
    addLog(fmt("%s. Высадка в случайной точке равнины. Ресурсы здесь не восстанавливаются.", level.name.c_str()),
           pal::Text);
    addLog("Слушайте эхо: оно указывает путь к ковчегам и пещерам. Всплытие — через меню паузы (Esc).",
           pal::TextDim);
    addLog("Под илом что-то крупное движется в вашу сторону...", pal::Amber);
    computeFOV();
    dbgLog(DebugLevel::Info, "abyssal: ready landing world=(%d,%d) local=(%d,%d) enemies=%zu in %.1f ms",
           landing.x, landing.y, player.x, player.y, enemies.size(), (dbgClock() - loadT0) * 1000.0);
}

void Game::spawnAbyssalSpawns(const std::vector<AbyssalSpawn>& spawns, int landingLx, int landingLy) {
    int spawned = 0;
    for (const AbyssalSpawn& sp : spawns) {
        if (spawned >= 220) break;
        if (sp.key != 0 && abyssalSpawned_.count(sp.key)) continue;
        const int lx = sp.wx - level.originX;
        const int ly = sp.wy - level.originY;
        if (!level.inside(lx, ly)) continue;
        if (!level.at(lx, ly).walkable() || level.at(lx, ly).obj != ObjType::None) continue;
        // Never open a run staring into a school of teeth.
        if (!sp.boss && std::max(std::abs(lx - landingLx), std::abs(ly - landingLy)) < 12) continue;
        if (mawBlocks(lx, ly) || enemyAt(lx, ly) != nullptr) continue;
        spawnEnemy(sp.enemyId, lx, ly, false, sp.boss, false, false);
        if (sp.key != 0) abyssalSpawned_.insert(sp.key);
        if (sp.boss) {
            Enemy& e = enemies.back();
            e.homeRegion = ((sp.rx & 0xff) << 8) | (sp.ry & 0xff);
        }
        ++spawned;
    }
}

void Game::shiftAbyssalWindow() {
    if (!world) return;
    const int playerWx = level.originX + player.x;
    const int playerWy = level.originY + player.y;
    world->flushWindow(level);
    std::vector<AbyssalSpawn> spawns;
    world->materializeWindow(level, playerWx, playerWy, spawns);
    // The window moved: re-anchor the diver's local coordinates, otherwise
    // every scroll would silently teleport them elsewhere in the world.
    player.x = clampInt(playerWx - level.originX, 0, level.w - 1);
    player.y = clampInt(playerWy - level.originY, 0, level.h - 1);
    // Regular fauna only exists inside the window; anything left outside is
    // silently reclaimed by the plain.
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(),
                                 [&](const Enemy& e) {
                                     if (e.type == E_ABYSSMAW) return false;
                                     return !level.inside(e.x, e.y);
                                 }),
                  enemies.end());
    // The maw follows the diver underground, always inside the window.
    for (Enemy& e : enemies) {
        if (e.type != E_ABYSSMAW) continue;
        e.worldX = clampInt(e.worldX, level.originX + 6, level.originX + level.w - 7);
        e.worldY = clampInt(e.worldY, level.originY + 6, level.originY + level.h - 7);
        e.x = e.worldX - level.originX;
        e.y = e.worldY - level.originY;
    }
    spawnAbyssalSpawns(spawns, player.x, player.y);
    windowShifted = true;
    computeFOV();
    dbgLog(DebugLevel::Trace, "abyssal: window shifted origin=(%d,%d) player local=(%d,%d) enemies=%zu",
           level.originX, level.originY, player.x, player.y, enemies.size());
}

void Game::sendEcho(bool viaSonar) {
    if (!world || !isAbyssal()) return;
    const int wx = level.originX + player.x;
    const int wy = level.originY + player.y;
    std::optional<Landmark> lm = world->nearestUndiscovered(wx, wy, 620, LandmarkKind::Ark);
    if (!lm) lm = world->nearestUndiscovered(wx, wy, 620, LandmarkKind::Cave);
    if (!lm) return;
    world->discover(lm->rx, lm->ry);
    const int dx = lm->wx - wx, dy = lm->wy - wy;
    const int dist = std::abs(dx) + std::abs(dy);
    const char* dir;
    if (std::abs(dx) > 2 * std::abs(dy)) dir = dx > 0 ? "восток" : "запад";
    else if (std::abs(dy) > 2 * std::abs(dx)) dir = dy > 0 ? "юг" : "север";
    else if (dx > 0 && dy > 0) dir = "юго-восток";
    else if (dx > 0 && dy < 0) dir = "северо-восток";
    else if (dx < 0 && dy > 0) dir = "юго-запад";
    else dir = "северо-запад";
    const char* what = lm->kind == LandmarkKind::Ark ? "ковчег-семя" : "пещера";
    const char* name = world->landmarkName(lm->rx, lm->ry);
    addLog(fmt("%s: %s «%s» — %s, ~%d клеток. Отмечено на карте [M].",
               viaSonar ? "СОНАР ЛОВИТ ЭХО" : "ЭХО", what, name, dir, dist),
           pal::Cyan);
    addLog(fmt("%s: %s", name, world->landmarkHint(lm->rx, lm->ry)), pal::CyanDim);
}

// ---------------------------------------------------------------------------
// Logs and visual effects
// ---------------------------------------------------------------------------

void Game::addLog(const std::string& text, Color color) {
    logs.push_back(LogEntry{text, color});
    while (logs.size() > 90) logs.pop_front();
    dbgGameLog(text, color);
}

void Game::addFloat(float tx, float ty, const std::string& text, Color color, float size) {
    Effect fx;
    fx.kind = FxKind::FloatText;
    fx.x = tx;
    fx.y = ty;
    fx.vy = -0.85f;
    fx.ttl = fx.maxTtl = 1.05f;
    fx.size = size;
    fx.text = text;
    fx.color = color;
    effects.push_back(fx);
}

void Game::addSparks(float tx, float ty, Color color, int count, float speed) {
    for (int i = 0; i < count; ++i) {
        Effect fx;
        fx.kind = FxKind::Spark;
        fx.x = tx;
        fx.y = ty;
        fx.vx = (rng.unit() * 2.0f - 1.0f) * speed;
        fx.vy = (rng.unit() * 2.0f - 1.0f) * speed;
        fx.ttl = fx.maxTtl = 0.32f + rng.unit() * 0.38f;
        fx.size = 2.0f + rng.unit() * 2.0f;
        fx.color = color;
        effects.push_back(fx);
    }
}

void Game::addRing(float tx, float ty, Color color, float maxRadius, float ttl) {
    Effect fx;
    fx.kind = FxKind::Ring;
    fx.x = tx;
    fx.y = ty;
    fx.ttl = fx.maxTtl = ttl;
    fx.size = maxRadius;
    fx.color = color;
    effects.push_back(fx);
}

void Game::addBeam(float x1, float y1, float x2, float y2, Color color, float width, float ttl) {
    Effect fx;
    fx.kind = FxKind::Beam;
    fx.x = x1;
    fx.y = y1;
    fx.x2 = x2;
    fx.y2 = y2;
    fx.size = width;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = mixColor(color, pal::White, 0.55f);
    fx.seed = fxRng.unit() * 6.28318f;
    effects.push_back(fx);
}

void Game::addArc(float x1, float y1, float x2, float y2, Color color, float width, float ttl) {
    Effect fx;
    fx.kind = FxKind::Arc;
    fx.x = x1;
    fx.y = y1;
    fx.x2 = x2;
    fx.y2 = y2;
    fx.size = width;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = mixColor(color, pal::White, 0.8f);
    fx.seed = fxRng.unit() * 6.28318f;
    effects.push_back(fx);
}

void Game::addWave(float tx, float ty, Color color, float maxRadius, float ttl) {
    Effect fx;
    fx.kind = FxKind::Wave;
    fx.x = tx;
    fx.y = ty;
    fx.size = maxRadius;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = mixColor(color, pal::White, 0.5f);
    fx.seed = fxRng.unit() * 6.28318f;
    effects.push_back(fx);
}

void Game::addVortex(float tx, float ty, Color color, float radius, float ttl, float spin) {
    Effect fx;
    fx.kind = FxKind::Vortex;
    fx.x = tx;
    fx.y = ty;
    fx.size = radius;
    fx.spin = spin;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = mixColor(color, pal::White, 0.55f);
    fx.seed = fxRng.unit() * 6.28318f;
    effects.push_back(fx);
}

void Game::addRune(float tx, float ty, Color color, float radius, float ttl, float spin) {
    Effect fx;
    fx.kind = FxKind::Rune;
    fx.x = tx;
    fx.y = ty;
    fx.size = radius;
    fx.spin = spin;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = mixColor(color, pal::White, 0.6f);
    fx.seed = fxRng.unit() * 6.28318f;
    effects.push_back(fx);
}

void Game::addPuff(float tx, float ty, Color color, Color highlight, float size, float ttl, float vx, float vy) {
    Effect fx;
    fx.kind = FxKind::Puff;
    fx.x = tx;
    fx.y = ty;
    fx.vx = vx;
    fx.vy = vy;
    fx.size = size;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = highlight;
    fx.seed = fxRng.unit() * 6.28318f;
    effects.push_back(fx);
}

void Game::addSmokeBurst(float tx, float ty, Color color, Color highlight, int count, float spread, float speed,
                         float size, float ttl) {
    for (int i = 0; i < count; ++i) {
        const float ang = fxRng.unit() * 6.28318f;
        const float dist = fxRng.unit() * spread;
        const float px = tx + std::cos(ang) * dist;
        const float py = ty + std::sin(ang) * dist * 0.72f;
        const float vx = std::cos(ang) * speed * (0.35f + 0.65f * fxRng.unit());
        const float vy = -speed * (0.15f + 0.55f * fxRng.unit()) + std::sin(ang) * speed * 0.25f;
        addPuff(px, py, color, highlight, size * (0.6f + 0.7f * fxRng.unit()), ttl * (0.65f + 0.6f * fxRng.unit()),
                vx, vy);
    }
}

void Game::addDebris(float tx, float ty, Color color, int count, float speed) {
    for (int i = 0; i < count; ++i) {
        Effect fx;
        fx.kind = FxKind::Debris;
        const float ang = fxRng.unit() * 6.28318f;
        const float dist = fxRng.unit() * 0.35f;
        fx.x = tx + std::cos(ang) * dist;
        fx.y = ty + std::sin(ang) * dist * 0.6f;
        fx.vx = std::cos(ang) * speed * (0.45f + 0.8f * fxRng.unit());
        fx.vy = -speed * (0.55f + 1.0f * fxRng.unit()) + std::sin(ang) * speed * 0.35f;
        fx.size = 2.0f + fxRng.unit() * 4.0f;
        fx.spin = (fxRng.unit() * 2.0f - 1.0f) * 12.0f;
        fx.seed = fxRng.unit() * 6.28318f;
        fx.ttl = fx.maxTtl = 0.45f + fxRng.unit() * 0.5f;
        fx.color = color;
        fx.color2 = mixColor(color, pal::White, 0.45f);
        effects.push_back(fx);
    }
}

void Game::addSlash(float tx, float ty, Color color, float radius, float angle, float span, float ttl) {
    Effect fx;
    fx.kind = FxKind::Slash;
    fx.x = tx;
    fx.y = ty;
    fx.size = radius;
    fx.seed = angle;
    fx.spin = span;
    fx.ttl = fx.maxTtl = ttl;
    fx.color = color;
    fx.color2 = mixColor(color, pal::White, 0.72f);
    effects.push_back(fx);
}

void Game::addScreenFlash(Color color, float ttl) {
    if (ttl <= 0.0f || color.a == 0) return;
    if (fxFlash <= 0.0f || ttl >= fxFlash) {
        fxFlashColor = color;
        fxFlashMax = ttl;
    }
    fxFlash = std::max(fxFlash, ttl);
}

void Game::lockControl(float seconds) {
    controlLock = std::max(controlLock, std::min(seconds, 0.75f));
}

void Game::update(float dt) {
    for (Effect& fx : effects) {
        fx.ttl -= dt;
        switch (fx.kind) {
            case FxKind::FloatText:
                fx.y += fx.vy * dt;
                break;
            case FxKind::Spark:
                fx.x += fx.vx * dt;
                fx.y += fx.vy * dt;
                fx.vy += 1.2f * dt;
                break;
            case FxKind::Puff: {
                fx.x += fx.vx * dt;
                fx.y += fx.vy * dt;
                const float drag = 1.0f - std::min(1.0f, 1.7f * dt);
                fx.vx *= drag;
                fx.vy *= drag;
                break;
            }
            case FxKind::Debris:
                fx.x += fx.vx * dt;
                fx.y += fx.vy * dt;
                fx.vy += 4.5f * dt;
                fx.seed += fx.spin * dt;
                break;
            default:
                break;
        }
    }
    effects.erase(std::remove_if(effects.begin(), effects.end(), [](const Effect& e) { return e.ttl <= 0; }),
                  effects.end());
    if (shakeTime > 0) shakeTime = std::max(0.0f, shakeTime - dt);
    if (damageFlash > 0) damageFlash = std::max(0.0f, damageFlash - dt);
    if (controlLock > 0) controlLock = std::max(0.0f, controlLock - dt);
    if (fxFlash > 0) fxFlash = std::max(0.0f, fxFlash - dt);
    if (player.hitFlash > 0) player.hitFlash = std::max(0.0f, player.hitFlash - dt);
    for (Enemy& e : enemies) {
        if (e.hitFlash > 0) e.hitFlash = std::max(0.0f, e.hitFlash - dt);
    }
}

// ---------------------------------------------------------------------------
// Queries and FOV
// ---------------------------------------------------------------------------

int Game::effectiveFov() const {
    int r = player.fovBase;
    if (player.blind > 0) r -= 2;
    if (oxygenLow()) r -= 1;
    if (level.modifierId == MOD_DARK) r -= 1;
    r += artifactFx.fov;
    return std::max(2, r);
}

int Game::oxygenPercent() const {
    if (player.maxOxygen <= 0) return 0;
    return clampInt(player.oxygen * 100 / player.maxOxygen, 0, 100);
}

bool Game::oxygenLow() const {
    return player.maxOxygen > 0 && player.oxygen * 100 <= player.maxOxygen * OXYGEN_LOW_PERCENT;
}

int Game::oxygenDrainPerTurn() const { return OXYGEN_DRAIN_PER_TURN; }

int Game::effectiveSonarRadius() const {
    return player.sonarRadius + (level.modifierId == MOD_ECHO ? 2 : 0) + artifactFx.sonarRadius;
}

int Game::sonarEnergyCost() const {
    return std::max(0, 2 - (level.modifierId == MOD_ECHO ? 1 : 0) + artifactFx.sonarCostDelta);
}

int Game::effectiveAggro() const {
    return player.aggroMod + (level.modifierId == MOD_SIGNAL ? 1 : 0);
}

const ShuttleDef& Game::currentShuttle() const {
    const int count = static_cast<int>(shuttleDefs().size());
    return shuttleDefs()[static_cast<size_t>(clampInt(shuttleIdx, 0, count - 1))];
}

SpriteId Game::playerSprite() const { return currentShuttle().shipSprite; }

int Game::shuttleAbilityRank() const {
    if (!profile) return 0;
    return clampInt(profile->upgrades[static_cast<size_t>(shuttleIdx)][U_ABILITY], 0, 3);
}

int Game::shuttleUltRank() const {
    if (!profile) return 0;
    return clampInt(profile->upgrades[static_cast<size_t>(shuttleIdx)][U_ULTIMATE], 0, 3);
}

int Game::abilityEnergyCost() const { return std::max(0, currentShuttle().abilityCost + artifactFx.abilityCostDelta); }

int Game::abilityCooldownMax() const { return std::max(1, currentShuttle().abilityCd + artifactFx.abilityCooldownDelta); }

int Game::ultimateEnergyCost() const {
    return std::max(0, currentShuttle().ultimateCost + artifactFx.ultimateCostDelta);
}

int Game::sonarCooldownMax() const { return std::max(1, 4 + artifactFx.sonarCooldownDelta); }

int Game::shockCooldownMax() const { return std::max(1, 4 + artifactFx.shockCooldownDelta); }

int Game::aimRange() const {
    switch (aimKind) {
        case AimKind::Dash: return 3 + shuttleAbilityRank() + std::max(0, artifactFx.abilityPower / 2);
        case AimKind::ThermalLance: return 4 + shuttleAbilityRank() + std::max(0, artifactFx.abilityPower / 2);
        case AimKind::VoidHarpoon: return 10;
        case AimKind::Harpoon: return player.range;
        case AimKind::None: break;
    }
    return 0;
}

bool Game::canDashTo(int x, int y) const {
    if (!level.inside(x, y)) return false;
    if (x == player.x && y == player.y) return false;
    if (cheb(x, y, player.x, player.y) > 3 + shuttleAbilityRank()) return false;
    const Tile& t = level.at(x, y);
    if (!t.known() || !t.walkable()) return false;
    if (t.type == TileType::Acid || t.type == TileType::Lava) return false;
    if (t.obj == ObjType::Core) return false;
    if (enemyAt(x, y) != nullptr) return false;
    return true;
}

float Game::threatLevel() const {
    switch (mode) {
        case GameMode::Abyss:
            // The first Abyss circle is as dangerous as the campaign's Heart; after
            // that each sector adds half a threat step, keeping growth manageable.
            return 9.0f + 0.5f * static_cast<float>(std::max(1, sector) - 1);
        case GameMode::Abyssal:
            return 8.0f;
        case GameMode::LavaReefs:
            return 3.0f + static_cast<float>(turnsTaken) / 40.0f;
        case GameMode::CoreDefense:
            return 1.0f + 0.8f * static_cast<float>(wave);
        default:
            return static_cast<float>(std::max(1, sector));
    }
}

int Game::abyssCycle() const {
    return (std::max(1, sector) - 1) / std::max(1, static_cast<int>(biomeDefs().size())) + 1;
}

int Game::lavaAdvancePeriod() const {
    return std::max(1, 4 - turnsTaken / 150);
}

int Game::defenseWaveInterval() const {
    return std::max(25, DEFENSE_WAVE_INTERVAL - wave);
}

int Game::lavaDamage() const {
    return 16 + std::min(14, turnsTaken / 200);
}

int Game::acidDamage() const {
    return std::max(1, 3 + (level.modifierId == MOD_ACID ? 1 : 0) - player.acidResist);
}

int Game::ventDamage() const {
    return 5 + static_cast<int>((threatLevel() - 1.0f) / 2.0f);
}

int Game::applyPlayerArmor(int raw) const {
    int reduction = std::max(0, -player.dmgTakenMod) + artifactFx.armor;
    return std::max(1, raw - reduction);
}

int Game::applyTritiumBonus(int amount) const {
    if (amount <= 0) return 0;
    return std::max(1, static_cast<int>(std::lround(static_cast<float>(amount) * (1.0f + artifactFx.tritiumGainPct))));
}

int Game::playerMeleeDamage() const {
    int d = player.dmg + artifactFx.meleeDamage;
    if (player.fear > 0) d -= 2;
    return std::max(1, d);
}

int Game::playerRangedDamage() const {
    int d = player.dmg + 2 + artifactFx.rangedDamage;
    if (player.fear > 0) d -= 2;
    return std::max(1, d);
}

bool Game::bossAlive() const {
    for (const Enemy& e : enemies) {
        if (e.boss && e.hp > 0 && !e.countedDead) return true;
    }
    return false;
}

int Game::countBossesAlive() const {
    int n = 0;
    for (const Enemy& e : enemies) {
        if (e.boss && e.hp > 0 && !e.countedDead) ++n;
    }
    return n;
}

void Game::computeFOV() {
    for (Tile& t : level.tiles) t.flags &= static_cast<uint8_t>(~TF_VISIBLE);
    auto mark = [&](int x, int y) {
        if (!level.inside(x, y)) return;
        Tile& t = level.at(x, y);
        t.flags |= static_cast<uint8_t>(TF_VISIBLE | TF_KNOWN);
    };
    mark(player.x, player.y);
    int radius = effectiveFov();
    const int RAYS = 720;
    const float twoPi = 6.28318530718f;
    float pcx = player.x + 0.5f, pcy = player.y + 0.5f;
    for (int i = 0; i < RAYS; ++i) {
        float ang = (static_cast<float>(i) + 0.37f) * twoPi / RAYS;
        float c = std::cos(ang), s = std::sin(ang);
        for (float d = 0.12f; d <= radius + 0.3f; d += 0.08f) {
            int x = static_cast<int>(std::floor(pcx + c * d));
            int y = static_cast<int>(std::floor(pcy + s * d));
            if (!level.inside(x, y)) break;
            Tile& t = level.at(x, y);
            t.flags |= static_cast<uint8_t>(TF_VISIBLE | TF_KNOWN);
            if (t.opaque() && d > 0.65f) break;
        }
    }
    if (profile) {
        for (const Enemy& e : enemies) {
            if (e.hp > 0 && level.at(e.x, e.y).visible()) {
                profile->bestiary[static_cast<size_t>(e.type)] = true;
            }
        }
    }
}

bool Game::hasLineOfSight(int x0, int y0, int x1, int y1) const {
    auto pts = linePoints(x0, y0, x1, y1);
    for (size_t i = 1; i < pts.size(); ++i) {
        if (level.opaque(pts[i].x, pts[i].y)) return false;
    }
    return true;
}

bool Game::isEnemyVisible(const Enemy& e) const {
    if (e.hp <= 0 || e.disguised || e.burrowed) return false;
    if (level.inside(e.x, e.y) && level.at(e.x, e.y).visible()) return true;
    if (player.sonarTurns > 0 && level.inside(e.x, e.y)) {
        int r = effectiveSonarRadius();
        int dx = e.x - player.x, dy = e.y - player.y;
        if (dx * dx + dy * dy <= r * r) return true;
    }
    return false;
}

bool Game::mawBlocks(int x, int y) const {
    for (const Enemy& e : enemies) {
        if (e.type != E_ABYSSMAW || e.hp <= 0 || e.burrowed) continue;
        if (x >= e.x - (e.w / 2 - 1) && x <= e.x + e.w / 2 && y >= e.y - (e.h / 2 - 1) && y <= e.y + e.h / 2)
            return true;
    }
    return false;
}

int Game::minnowAllies(int idx) const {
    const Enemy& me = enemies[static_cast<size_t>(idx)];
    int allies = 0;
    for (size_t i = 0; i < enemies.size(); ++i) {
        if (static_cast<int>(i) == idx) continue;
        const Enemy& e = enemies[i];
        if (e.hp <= 0 || e.defId != "minnow") continue;
        if (cheb(e.x, e.y, me.x, me.y) <= 3) ++allies;
    }
    return allies;
}

Enemy* Game::enemyAt(int x, int y) {
    for (Enemy& e : enemies) {
        if (e.hp <= 0) continue;
        if (e.burrowed) continue;
        if (e.type == E_ABYSSMAW) {
            if (mawBlocks(x, y)) return &e;
            continue;
        }
        if (e.x == x && e.y == y) return &e;
    }
    return nullptr;
}

const Enemy* Game::enemyAt(int x, int y) const {
    for (const Enemy& e : enemies) {
        if (e.hp <= 0) continue;
        if (e.burrowed) continue;
        if (e.type == E_ABYSSMAW) {
            if (mawBlocks(x, y)) return &e;
            continue;
        }
        if (e.x == x && e.y == y) return &e;
    }
    return nullptr;
}

bool Game::isFreeForEnemy(int x, int y) const {
    if (!level.inside(x, y) || !level.at(x, y).walkable()) return false;
    if (x == player.x && y == player.y) return false;
    if (mawBlocks(x, y)) return false;
    return enemyAt(x, y) == nullptr;
}

// ---------------------------------------------------------------------------
// Enemies: creation, damage, death
// ---------------------------------------------------------------------------

void Game::spawnEnemy(int enemyId, int x, int y, bool disguised, bool boss, bool elite, bool summoned) {
    const EnemyDef& d = enemyDef(enemyId);
    Enemy e;
    e.type = enemyId;
    e.x = x;
    e.y = y;
    const float threat = threatLevel();
    float hpMul;
    if (d.boss) hpMul = 1.0f + 0.035f * (threat - 1.0f);
    else if (d.elite || elite) hpMul = 1.0f + 0.055f * (threat - 1.0f);
    else hpMul = 1.0f + 0.11f * (threat - 1.0f);
    if (mode == GameMode::CoreDefense) hpMul *= 1.0f + 0.03f * static_cast<float>(wave);
    if (summoned) hpMul *= 0.72f;
    e.maxHp = e.hp = std::max(2, static_cast<int>(std::lround(d.hp * hpMul)));
    e.dmg = d.dmg + (threat >= 6.0f ? 1 : 0) + ((d.boss && threat >= 9.0f) ? 1 : 0);
    if (mode == GameMode::Abyss) e.dmg += std::min(12, (sector - 1) / 18);
    else if (mode == GameMode::LavaReefs) e.dmg += std::min(8, turnsTaken / 200);
    else if (mode == GameMode::CoreDefense) e.dmg += std::min(12, std::max(0, wave - 1) / 3);
    if (summoned) e.dmg = std::max(1, e.dmg - 1);
    e.armor = d.armor;
    e.range = d.range;
    e.aggro = d.aggro;
    e.ai = d.ai;
    e.special = d.special;
    e.boss = d.boss || boss;
    e.elite = d.elite || elite;
    e.mechanical = d.mechanical;
    e.disguised = disguised;
    e.aggroed = false;
    e.specialCd = e.boss ? 0 : rng.range(0, 2);
    e.tritiumDrop = d.tritium > 0
                        ? std::max(1, static_cast<int>(std::lround(d.tritium * (1.0f + 0.06f * (threat - 1.0f)))))
                        : 0;
    if (summoned) e.tritiumDrop = std::min(e.tritiumDrop, 1);
    e.phase = rng.unit() * 6.28318f;
    e.sprite = d.sprite;
    e.glow = d.glow;
    e.name = d.name;
    e.defId = d.id;
    if (enemyId == E_ABYSSMAW) {
        // The apex predator is always hunting and spends its first turns
        // buried, closing in on the diver from the dark.
        e.w = e.h = 8;
        e.burrowed = true;
        e.aggroed = true;
        e.cds[0] = rng.range(6, 10);
        e.worldX = level.originX + x;
        e.worldY = level.originY + y;
    }
    enemies.push_back(e);
    if (profile) profile->bestiary[static_cast<size_t>(enemyId)] = true;
}

void Game::revealEnemy(Enemy& e, const std::string& why) {
    if (!e.disguised) return;
    e.disguised = false;
    e.aggroed = true;
    e.hitFlash = 0.2f;
    addLog(fmt("%s %s сбрасывает маскировку!", tr(why).c_str(), e.name.c_str()), pal::Amber);
    addRune(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 1.4f, 0.55f, 3.5f);
    addWave(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 1.9f, 0.5f);
    addSmokeBurst(e.x + 0.5f, e.y + 0.5f, rgba(50, 25, 70), pal::Magenta, 8, 0.8f, 0.5f, 0.5f, 0.8f);
    addSparks(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 14, 1.7f);
    addScreenFlash(rgba(255, 90, 170, 42), 0.12f);
    lockControl(0.2f);
}

void Game::revealNearbyMimics() {
    for (Enemy& e : enemies) {
        if (e.hp <= 0 || !e.disguised) continue;
        if (cheb(e.x, e.y, player.x, player.y) <= 2) {
            revealEnemy(e, "Вы подплыли слишком близко:");
        }
    }
}

void Game::applyDamageToEnemy(int idx, int rawDamage, bool ignoreArmor, bool ranged, bool melee,
                              const char* verb, Color logColor) {
    if (idx < 0 || idx >= static_cast<int>(enemies.size())) return;
    Enemy& e = enemies[idx];
    if (e.hp <= 0) return;
    int dmg = rawDamage;
    if (!ignoreArmor) dmg -= e.armor;
    if (e.defId == "cteno" && ranged) dmg += 2;  // brittle razor plates
    if (dmg < 1) dmg = 1;
    bool crit = rng.chance(std::clamp(0.12f + artifactFx.critChance, 0.0f, 0.95f));
    if (crit) dmg = dmg + dmg / 2 + 1;
    if (e.disguised) {
        e.disguised = false;
        addRune(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 1.2f, 0.5f, 3.0f);
        addSmokeBurst(e.x + 0.5f, e.y + 0.5f, rgba(50, 25, 70), pal::Magenta, 6, 0.7f, 0.5f, 0.45f, 0.7f);
        addSparks(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 10, 1.4f);
    }
    e.aggroed = true;
    e.hp -= dmg;
    e.hitFlash = 0.2f;
    std::string verbText = verb ? tr(verb) : (ranged ? tr("Гарпун") : (melee ? tr("Удар") : tr("Разряд")));
    Color logCol = logColor.a > 0 ? logColor : (ranged ? pal::CyanBright : (melee ? pal::Text : pal::Violet));
    addLog(fmt("%s: %d%s — %s", verbText.c_str(), dmg, crit ? tr(" (крит!)").c_str() : "", e.name.c_str()), logCol);
    addFloat(e.x + 0.5f, e.y + 0.16f, fmt("-%d", dmg), crit ? pal::Yellow : pal::White, crit ? 22.0f : 18.0f);
    addSparks(e.x + 0.5f, e.y + 0.55f, crit ? pal::Yellow : pal::Cyan, crit ? 10 : 5, 1.2f);
    if (e.hp <= 0) killEnemy(idx);
}

void Game::killEnemy(int idx) {
    if (idx < 0 || idx >= static_cast<int>(enemies.size())) return;
    Enemy& e = enemies[idx];
    if (e.countedDead) return;
    e.countedDead = true;
    e.hp = 0;
    ++kills;
    if (isStory() && e.defId == "necrotic_whale") {
        storyWhaleKilled = true;
        addLog(tr("Некротический кит побеждён. Образец сохранён для Совета."), pal::Amber);
    }
    if (profile && isAbyssal() && e.type == E_ABYSSMAW) {
        storySet(profile->story, StoryFlag::WormSample);
        addLog(tr("Образец Абиссального Червя сохранён для Совета."), pal::Amber);
    }
    if (profile && e.type >= 0 && e.type < E_COUNT) {
        ++profile->speciesKills[static_cast<size_t>(e.type)];
    }
    addUltCharge(6 + shuttleUltRank() + artifactFx.ultChargeOnKill);
    if (e.boss) {
        ++bossKills;
        addLog(fmt("БОСС ПОВЕРЖЕН: %s!", e.name.c_str()), pal::Yellow);
        if (e.type == E_ABYSSMAW) {
            addLog("Абиссальный Червь издыхает. Равнина на миг затихает.", pal::Amber);
            shakeTime = std::max(shakeTime, 0.6f);
        }
        if (e.homeRegion >= 0 && world) {
            // The ark is «зачищен» once its whole varden garrison falls.
            bool garrisonLeft = false;
            for (const Enemy& o : enemies) {
                if (&o == &e || o.hp <= 0 || !o.boss) continue;
                if (o.homeRegion == e.homeRegion) garrisonLeft = true;
            }
            if (!garrisonLeft) world->markArkCleared(e.homeRegion >> 8, e.homeRegion & 0xff);
        }
    }
    if (e.tritiumDrop > 0) {
        const int bonus = applyTritiumBonus(e.tritiumDrop);
        carriedTritium += bonus;
        addFloat(e.x + 0.5f, e.y + 0.6f, fmt("+%d трития", bonus), pal::Cyan, 17.0f);
    }
    addLog(fmt("Повержен: %s%s", e.name.c_str(),
               e.tritiumDrop > 0 ? fmt(" (+%d трития)", e.tritiumDrop).c_str() : ""),
           e.boss || e.elite ? pal::Amber : pal::Green);
    // Salvage drops.
    float dropChance = std::min(1.0f, (e.boss ? 1.0f : 0.18f) + artifactFx.itemDropChance);
    if (rng.chance(dropChance)) {
        int pick = rng.range(0, 99);
        int slot = pick < 42 ? 0 : (pick < 78 ? 1 : 2);
        if (player.consumables[slot] < consumableCap(slot)) {
            player.consumables[slot]++;
            addLog(fmt("Трофей: %s.", tr(consumableName(slot)).c_str()), pal::Green);
            addFloat(e.x + 0.5f, e.y - 0.1f, consumableName(slot), pal::Green, 15.0f);
        }
    }
    // Ancient artifacts are the prize of bosses and elite fauna. Once the
    // collection is complete the drop turns into a tritium payment.
    if (profile && (e.boss || e.elite)) {
        const float artifactChance =
            e.boss ? 1.0f : std::min(1.0f, 0.30f + artifactFx.itemDropChance);
        if (rng.chance(artifactChance)) {
            const ArtifactDrop drop = rollArtifactDrop(*profile, artifactsFound, rng);
            if (drop.granted) {
                artifactsFound[static_cast<size_t>(drop.artifactId)] = true;
                const int artifactId = drop.artifactId;
                const ArtifactDef& ad = artifactDefs()[static_cast<size_t>(artifactId)];
                addLog(fmt("Артефакт древних: %s. Вынесите его наверх, чтобы сохранить.", ad.name.c_str()),
                       pal::Yellow);
                addFloat(e.x + 0.5f, e.y - 0.3f, tr("АРТЕФАКТ"), pal::Yellow, 17.0f);
                addRing(e.x + 0.5f, e.y + 0.5f, ad.color, 2.2f, 0.65f);
            } else if (artifactCollectionFull(*profile, artifactsFound)) {
                const int bonus = applyTritiumBonus(6);
                carriedTritium += bonus;
                addLog(fmt("Коллекция артефактов полна: %d трития.", bonus), pal::CyanBright);
                addFloat(e.x + 0.5f, e.y - 0.3f, fmt("+%d", bonus), pal::CyanBright, 16.0f);
            } else {
                const ArtifactDef& ad = artifactDefs()[static_cast<size_t>(drop.artifactId)];
                addLog(fmt("Артефакт древних: %s уже в коллекции — осколок не даёт новой находки.",
                           ad.name.c_str()),
                       pal::Amber);
            }
        }
    }
    addRing(e.x + 0.5f, e.y + 0.5f, e.glow, e.boss ? 2.8f : 1.6f, e.boss ? 0.8f : 0.45f);
    addSparks(e.x + 0.5f, e.y + 0.5f, e.glow, e.boss ? 30 : 12, e.boss ? 2.2f : 1.5f);
}

void Game::hurtPlayer(int damage, const std::string& cause) {
    if (debugGodMode) return;
    if (damage <= 0 || player.hp <= 0) return;
    int incoming = damage;
    int absorbed = 0;
    if (player.shield > 0) {
        absorbed = std::min(player.shield, incoming);
        player.shield -= absorbed;
        incoming -= absorbed;
        if (absorbed > 0) {
            addFloat(player.x + 0.5f, player.y + 0.1f, fmt("ЩИТ −%d", absorbed), pal::CyanBright, 17.0f);
            addSparks(player.x + 0.5f, player.y + 0.5f, pal::CyanBright, 5, 0.9f);
            addLog(fmt("Щит поглощает %d урона (осталось %d).", absorbed, player.shield), pal::Cyan);
        }
        if (player.shield <= 0) {
            player.shield = 0;
            player.shieldTurns = 0;
            addLog("Гидравлический щит разрушен.", pal::Amber);
        }
    }
    if (incoming <= 0) {
        addUltCharge(std::min(6, (absorbed + 2) / 3));
        return;
    }
    int oldHp = player.hp;
    player.hp = std::max(0, player.hp - incoming);
    int actual = oldHp - player.hp;
    damageTaken += actual;
    player.hitFlash = 0.26f;
    damageFlash = 0.36f;
    shakeTime = std::max(shakeTime, 0.22f);
    addFloat(player.x + 0.5f, player.y + 0.1f, fmt("-%d", actual), pal::Red, 20.0f);
    addSparks(player.x + 0.5f, player.y + 0.5f, pal::Red, 6, 1.0f);
    if (!cause.empty()) {
        addLog(fmt("%s (−%d корпуса)", tr(cause).c_str(), actual), pal::Red);
    }
    addUltCharge(std::min(6, (actual + absorbed + 2) / 3));
    if (player.hp == 0) {
        addLog("Корпус разрушен. «Каллисто-II» больше не услышит ваш сигнал.", pal::Red);
        addRing(player.x + 0.5f, player.y + 0.5f, pal::Red, 3.2f, 0.9f);
    }
}

void Game::drainOxygen(int amount) {
    if (debugGodMode) return;
    if (amount <= 0 || player.hp <= 0) return;
    const int before = player.oxygen;
    const bool wasLow = player.maxOxygen > 0 && before * 100 <= player.maxOxygen * OXYGEN_LOW_PERCENT;
    player.oxygen = std::max(0, player.oxygen - amount);
    if (!wasLow && player.oxygen > 0 && oxygenLow()) {
        addLog(fmt("Кислород на исходе (%d%%): гипоксия сужает обзор. Ищите кислородный баллон или воздушный карман.",
                   oxygenPercent()),
               pal::Amber);
        addFloat(player.x + 0.5f, player.y - 0.2f, "КИСЛОРОД НА ИСХОДЕ", pal::Amber, 15.0f);
    }
    if (player.oxygen <= 0) {
        player.oxygen = 0;
        if (before > 0) {
            addLog("Кислород исчерпан — удушье разрушает корпус.", pal::Red);
            addFloat(player.x + 0.5f, player.y - 0.2f, "УДУШЬЕ", pal::Red, 19.0f);
            addRing(player.x + 0.5f, player.y + 0.5f, pal::Red, 1.8f, 0.5f);
            shakeTime = std::max(shakeTime, 0.2f);
        }
        hurtPlayer(OXYGEN_SUFFOCATION_DAMAGE, "Удушье");
    }
}

// ---------------------------------------------------------------------------
// Player actions
// ---------------------------------------------------------------------------

void Game::pickupAt(int x, int y) {
    Tile& t = level.at(x, y);
    switch (t.obj) {
        case ObjType::Tritium: {
            int amount = applyTritiumBonus(std::max(1, t.amount));
            carriedTritium += amount;
            addLog(fmt("Собрано: тритий +%d (в трюме %d).", amount, carriedTritium), pal::CyanBright);
            addFloat(x + 0.5f, y + 0.4f, fmt("+%d", amount), pal::CyanBright, 18.0f);
            addSparks(x + 0.5f, y + 0.5f, pal::Cyan, 6, 0.8f);
            t.obj = ObjType::None;
            t.amount = 0;
            break;
        }
        case ObjType::Repair:
        case ObjType::Cell:
        case ObjType::Antidote:
        case ObjType::Oxygen: {
            int slot = t.obj == ObjType::Repair ? ITEM_REPAIR
                     : (t.obj == ObjType::Cell  ? ITEM_CELL
                        : (t.obj == ObjType::Antidote ? ITEM_ANTIDOTE : ITEM_OXYGEN));
            if (player.consumables[slot] >= consumableCap(slot)) {
                addLog("Отсек модулей заполнен — предмет остался на месте.", pal::Amber);
                break;
            }
            player.consumables[slot]++;
            addLog(fmt("Получено: %s.", tr(consumableName(slot)).c_str()), pal::Green);
            addFloat(x + 0.5f, y + 0.35f, consumableName(slot), slot == ITEM_OXYGEN ? pal::CyanBright : pal::Green,
                     15.0f);
            t.obj = ObjType::None;
            t.amount = 0;
            break;
        }
        case ObjType::Artifact: {
            player.dmg += 1;
            addLog("Осколок И'Тарров вживляется в гарпун: урон +1 до конца погружения.", pal::Yellow);
            addFloat(x + 0.5f, y + 0.35f, "УРОН +1", pal::Yellow, 18.0f);
            addRing(x + 0.5f, y + 0.5f, pal::Yellow, 1.6f, 0.5f);
            if (profile) {
                const ArtifactDrop drop = rollArtifactDrop(*profile, artifactsFound, rng);
                if (drop.granted) {
                    artifactsFound[static_cast<size_t>(drop.artifactId)] = true;
                    const ArtifactDef& ad = artifactDefs()[static_cast<size_t>(drop.artifactId)];
                    addLog(fmt("Найден древний артефакт: %s. Он попадёт в коллекцию после успешного всплытия.",
                               ad.name.c_str()),
                           pal::Yellow);
                } else {
                    const ArtifactDef& ad = artifactDefs()[static_cast<size_t>(drop.artifactId)];
                    addLog(fmt("Артефакт древних: %s уже в коллекции — осколок не даёт новой находки.",
                               ad.name.c_str()),
                           pal::Amber);
                }
            }
            t.obj = ObjType::None;
            t.amount = 0;
            break;
        }
        default:
            break;
    }
}

bool Game::tryMove(int dx, int dy) {
    if (player.hp <= 0) return false;
    if ((dx == 0 && dy == 0) || std::abs(dx) > 1 || std::abs(dy) > 1) return false;
    int nx = player.x + dx, ny = player.y + dy;
    if (!level.inside(nx, ny)) return false;
    Tile& target = level.at(nx, ny);
    if (dx != 0 && dy != 0) {
        if (level.opaque(player.x + dx, player.y) && level.opaque(player.x, player.y + dy)) return false;
    }
    if (isDefense() && target.obj == ObjType::Core) return false;
    if (!target.walkable()) {
        if (isDefense() && target.type == TileType::Wall && nx > 0 && ny > 0 && nx < level.w - 1 &&
            ny < level.h - 1) {
            target.type = TileType::Floor;
            target.variant = pickTileVariant(rng, false);
            target.obj = ObjType::None;
            target.amount = 0;
            player.lastDx = dx;
            player.lastDy = dy;
            addLog("Бур пробивает породу.", pal::Amber);
            addSparks(nx + 0.5f, ny + 0.5f, pal::Orange, 7, 1.2f);
            addFloat(nx + 0.5f, ny + 0.2f, "БУР", pal::Amber, 15.0f);
            endTurn();
            return true;
        }
        if (isStory() && storyEvent == 11 && target.type == TileType::Wall && profile &&
            profile->story.modules[static_cast<size_t>(StoryModuleId::Drill)] > 0) {
            profile->story.modules[static_cast<size_t>(StoryModuleId::Drill)]--;
            target.type = TileType::Floor;
            target.variant = pickTileVariant(rng, false);
            target.obj = ObjType::None;
            target.amount = 0;
            player.lastDx = dx;
            player.lastDy = dy;
            addLog(tr("Тихий бур пробивает лёд без шума."), pal::Cyan);
            addSparks(nx + 0.5f, ny + 0.5f, pal::CyanBright, 7, 1.1f);
            addFloat(nx + 0.5f, ny + 0.2f, tr("ТИХИЙ БУР"), pal::CyanBright, 15.0f);
            endTurn();
            return true;
        }
        return false;
    }
    Enemy* e = enemyAt(nx, ny);
    if (e) {
        int idx = static_cast<int>(e - enemies.data());
        if (e->disguised) revealEnemy(*e, "Вы потревожили:");
        player.lastDx = dx;
        player.lastDy = dy;
        breakStealth();
        applyDamageToEnemy(idx, playerMeleeDamage(), false, false, true);
        if (enemies[idx].hp > 0 && enemies[idx].special == Special::Thorns) {
            const float ang = fxRng.unit() * 6.28318f;
            addSlash(nx + 0.5f, ny + 0.5f, pal::Magenta, 1.05f, ang, 2.0f, 0.3f);
            addSlash(nx + 0.5f, ny + 0.5f, pal::Violet, 0.85f, ang + 2.1f, 1.7f, 0.28f);
            addWave(nx + 0.5f, ny + 0.5f, pal::Magenta, 1.4f, 0.4f);
            addFloat(nx + 0.5f, ny - 0.05f, "ШИПЫ", pal::Magenta, 15.0f);
            addSparks(nx + 0.5f, ny + 0.5f, pal::Magenta, 14, 1.6f);
            addScreenFlash(rgba(255, 80, 220, 42), 0.12f);
            shakeTime = std::max(shakeTime, 0.14f);
            lockControl(0.16f);
            hurtPlayer(applyPlayerArmor(2), "Гребневик-бритва");
        }
        if (player.hp <= 0) return true;
        endTurn();
        return true;
    }
    player.x = nx;
    player.y = ny;
    player.lastDx = dx;
    player.lastDy = dy;
    pickupAt(nx, ny);
    endTurn();
    return true;
}

bool Game::waitTurn() {
    if (player.hp <= 0) return false;
    endTurn();
    return true;
}

bool Game::beginAim() {
    if (player.hp <= 0) return false;
    if (player.energy < 1) {
        addLog("Недостаточно энергии для гарпуна.", pal::Amber);
        return false;
    }
    targeting = true;
    aimKind = AimKind::Harpoon;
    return true;
}

void Game::cancelAim() {
    targeting = false;
    aimKind = AimKind::None;
}

bool Game::fireHarpoonAt(int tx, int ty) {
    if (player.hp <= 0) return false;
    if (tx == player.x && ty == player.y) return false;
    if (player.energy < 1) {
        addLog("Недостаточно энергии для гарпуна.", pal::Amber);
        targeting = false;
        aimKind = AimKind::None;
        return false;
    }
    player.energy -= 1;
    targeting = false;
    aimKind = AimKind::None;
    breakStealth();
    auto pts = linePoints(player.x, player.y, tx, ty);
    int steps = 0;
    bool hit = false, blocked = false;
    float lastX = player.x + 0.5f, lastY = player.y + 0.5f;
    for (size_t i = 1; i < pts.size() && steps < player.range; ++i) {
        int x = pts[i].x, y = pts[i].y;
        ++steps;
        if (!level.inside(x, y)) break;
        lastX = x + 0.5f;
        lastY = y + 0.5f;
        Tile& t = level.at(x, y);
        if (t.opaque()) {
            blocked = true;
            addSparks(x + 0.5f, y + 0.5f, pal::Cyan, 4, 0.7f);
            break;
        }
        Enemy* e = enemyAt(x, y);
        if (e) {
            int idx = static_cast<int>(e - enemies.data());
            if (e->disguised) revealEnemy(*e, "Гарпун срывает маскировку:");
            int raw = playerRangedDamage() + rng.range(0, 1);
            applyDamageToEnemy(idx, raw, false, true, false);
            addRing(x + 0.5f, y + 0.5f, pal::Cyan, 1.0f, 0.3f);
            hit = true;
            break;
        }
    }
    if (!hit) {
        if (blocked) addLog("Гарпун врезается в породу.", pal::TextDim);
        else addLog("Гарпун растворяется в тёмной воде.", pal::TextDim);
        addSparks(lastX, lastY, pal::Cyan, 3, 0.5f);
    }
    endTurn();
    return true;
}

bool Game::sonarPulse() {
    if (player.hp <= 0) return false;
    if (player.sonarCd > 0) {
        addLog(fmt("Сонар перезаряжается: осталось ходов — %d.", player.sonarCd), pal::Amber);
        return false;
    }
    const int cost = sonarEnergyCost();
    if (player.energy < cost) {
        addLog(fmt("Недостаточно энергии для сонара (нужно %d).", cost), pal::Amber);
        return false;
    }
    player.energy -= cost;
    player.sonarCd = sonarCooldownMax();
    targeting = false;
    aimKind = AimKind::None;
    int R = effectiveSonarRadius();
    for (int dy = -R; dy <= R; ++dy) {
        for (int dx = -R; dx <= R; ++dx) {
            if (dx * dx + dy * dy > R * R) continue;
            int x = player.x + dx, y = player.y + dy;
            if (!level.inside(x, y)) continue;
            Tile& t = level.at(x, y);
            t.flags |= static_cast<uint8_t>(TF_KNOWN | TF_SONAR);
        }
    }
    player.sonarTurns = std::max(player.sonarTurns, 4);
    int detected = 0;
    for (Enemy& e : enemies) {
        if (e.hp <= 0) continue;
        int dx = e.x - player.x, dy = e.y - player.y;
        if (dx * dx + dy * dy <= R * R) {
            if (!e.disguised) ++detected;
            if (e.mechanical) e.stun = std::max(e.stun, 2);
        }
    }
    addLog(fmt("Сонарный импульс: сектор просканирован. Целей в радиусе: %d.", detected), pal::CyanBright);
    addRing(player.x + 0.5f, player.y + 0.5f, pal::Cyan, static_cast<float>(R), 0.7f);
    addFloat(player.x + 0.5f, player.y - 0.2f, "СОНАР", pal::CyanBright, 16.0f);
    if (isAbyssal()) sendEcho(true);
    if (isStory() && storyEvent == 4) {
        // «Резонанс»: сонар подсвечивает все лунные желоба.
        for (int i = 0; i < static_cast<int>(level.tiles.size()); ++i) {
            const Tile& t = level.tiles[static_cast<size_t>(i)];
            if (t.obj == ObjType::Terminal && (t.amount & 0xff) == static_cast<int>(StoryNodeKind::LunarGroove))
                level.tiles[static_cast<size_t>(i)].flags |= static_cast<uint8_t>(TF_KNOWN | TF_SONAR);
        }
    }
    if (isStory()) storyNoise(1);
    endTurn();
    return true;
}

bool Game::shockBurst() {
    if (player.hp <= 0) return false;
    if (player.shockCd > 0) {
        addLog(fmt("Разряд перезаряжается: осталось ходов — %d.", player.shockCd), pal::Amber);
        return false;
    }
    const int cost = 3;
    if (player.energy < cost) {
        addLog(fmt("Недостаточно энергии для разряда (нужно %d).", cost), pal::Amber);
        return false;
    }
    player.energy -= cost;
    player.shockCd = shockCooldownMax();
    targeting = false;
    aimKind = AimKind::None;
    breakStealth();
    std::vector<int> hitIndices;
    int hitCount = 0;
    for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
        Enemy& e = enemies[i];
        if (e.hp <= 0) continue;
        if (cheb(e.x, e.y, player.x, player.y) > 1) continue;
        ++hitCount;
        applyDamageToEnemy(i, 6 + artifactFx.shockDamage, true, false, false);
        if (enemies[i].hp > 0) hitIndices.push_back(i);
    }
    // Push survivors one tile away from the player.
    for (int idx : hitIndices) {
        Enemy& e = enemies[idx];
        if (e.hp <= 0 || e.boss) continue;
        int dx = sgn(e.x - player.x), dy = sgn(e.y - player.y);
        if (dx == 0 && dy == 0) continue;
        int nx = e.x + dx, ny = e.y + dy;
        if (!level.inside(nx, ny) || !level.at(nx, ny).walkable()) continue;
        if (enemyAt(nx, ny) != nullptr || (nx == player.x && ny == player.y)) continue;
        e.x = nx;
        e.y = ny;
    }
    if (hitCount == 0) addLog("Электрический разряд угасает в воде.", pal::TextDim);
    else addLog(fmt("Электрический разряд поражает целей: %d.", hitCount), pal::Violet);
    addRing(player.x + 0.5f, player.y + 0.5f, pal::Violet, 1.8f, 0.5f);
    addSparks(player.x + 0.5f, player.y + 0.5f, pal::CyanBright, 12, 1.8f);
    if (isStory()) storyNoise(2);
    endTurn();
    return true;
}

// ---------------------------------------------------------------------------
// Shuttle-specific abilities
// ---------------------------------------------------------------------------

void Game::addUltCharge(int amount) {
    if (amount <= 0) return;
    player.ultCharge = std::min(ultimateChargeNeed(), player.ultCharge + amount);
}

void Game::applyShield(int amount, int turns) {
    if (amount <= 0) return;
    player.shield = std::max(player.shield, amount);
    player.shieldTurns = std::max(player.shieldTurns, turns);
}

void Game::breakStealth() {
    if (player.stealthTurns <= 0) return;
    player.stealthTurns = 0;
    addLog("Теневой покров спадает.", pal::TextDim);
}

void Game::knockbackEnemy(int idx, int dx, int dy, int steps) {
    if (idx < 0 || idx >= static_cast<int>(enemies.size())) return;
    if (dx == 0 && dy == 0) return;
    for (int s = 0; s < steps; ++s) {
        Enemy& e = enemies[static_cast<size_t>(idx)];
        if (e.hp <= 0 || e.boss) break;
        int nx = e.x + dx, ny = e.y + dy;
        if (!level.inside(nx, ny) || !level.at(nx, ny).walkable()) break;
        if (nx == player.x && ny == player.y) break;
        if (enemyAt(nx, ny) != nullptr) break;
        e.x = nx;
        e.y = ny;
    }
}

void Game::applyBurn(int idx, int turns, int damage) {
    if (idx < 0 || idx >= static_cast<int>(enemies.size())) return;
    Enemy& e = enemies[static_cast<size_t>(idx)];
    if (e.hp <= 0) return;
    e.burn = std::max(e.burn, turns);
    e.burnDmg = std::max(e.burnDmg, damage);
}

bool Game::signatureAbility() {
    if (player.hp <= 0) return false;
    const ShuttleDef& sh = currentShuttle();
    if (player.abilityCd > 0) {
        addLog(fmt("%s перезаряжается: осталось ходов — %d.", sh.abilityName.c_str(), player.abilityCd), pal::Amber);
        return false;
    }
    if (player.energy < abilityEnergyCost()) {
        addLog(fmt("Недостаточно энергии для %s (нужно %d).", sh.abilityName.c_str(), abilityEnergyCost()), pal::Amber);
        return false;
    }
    if (shuttleIdx == SH_DRAGONFLY) {
        targeting = true;
        aimKind = AimKind::Dash;
        return true;
    }
    if (shuttleIdx == SH_GEYSER) {
        targeting = true;
        aimKind = AimKind::ThermalLance;
        return true;
    }
    executeSignatureAbility();
    return true;
}

bool Game::ultimateAbility() {
    if (player.hp <= 0) return false;
    const ShuttleDef& sh = currentShuttle();
    if (player.ultCharge < ultimateChargeNeed()) {
        addLog(fmt("Ультиматив не заряжен: %d%% из %d%%.", player.ultCharge, ultimateChargeNeed()), pal::Amber);
        return false;
    }
    if (player.energy < ultimateEnergyCost()) {
        addLog(fmt("Недостаточно энергии для %s (нужно %d).", sh.ultimateName.c_str(), ultimateEnergyCost()), pal::Amber);
        return false;
    }
    if (shuttleIdx == SH_NAUTILUS) {
        targeting = true;
        aimKind = AimKind::VoidHarpoon;
        return true;
    }
    return executeUltimateAbility();
}

bool Game::fireAimedAt(int tx, int ty) {
    if (!targeting) return false;
    switch (aimKind) {
        case AimKind::Harpoon: return fireHarpoonAt(tx, ty);
        case AimKind::Dash: return fireDashAt(tx, ty);
        case AimKind::ThermalLance: return fireThermalLanceAt(tx, ty);
        case AimKind::VoidHarpoon: return fireVoidHarpoonAt(tx, ty);
        case AimKind::None: break;
    }
    return false;
}

bool Game::fireDashAt(int tx, int ty) {
    if (player.hp <= 0 || !targeting || aimKind != AimKind::Dash) return false;
    const ShuttleDef& sh = currentShuttle();
    if (!canDashTo(tx, ty)) {
        addLog("Фазовый рывок: цель недоступна.", pal::Amber);
        return false;
    }
    if (player.energy < abilityEnergyCost()) {
        addLog(fmt("Недостаточно энергии для %s (нужно %d).", sh.abilityName.c_str(), abilityEnergyCost()), pal::Amber);
        targeting = false;
        aimKind = AimKind::None;
        return false;
    }
    player.energy -= abilityEnergyCost();
    player.abilityCd = abilityCooldownMax();
    targeting = false;
    aimKind = AimKind::None;
    int ox = player.x, oy = player.y;
    int dist = cheb(ox, oy, tx, ty);
    player.x = tx;
    player.y = ty;
    player.lastDx = sgn(tx - ox);
    player.lastDy = sgn(ty - oy);
    addRing(ox + 0.5f, oy + 0.5f, sh.accent, 1.5f, 0.4f);
    addRing(tx + 0.5f, ty + 0.5f, sh.accent, 1.5f, 0.4f);
    addSparks(tx + 0.5f, ty + 0.5f, sh.accent, 8, 1.4f);
    addFloat(tx + 0.5f, ty - 0.1f, "РЫВОК", sh.accent, 16.0f);
    addLog(fmt("Фазовый рывок: %d клеток.", dist), sh.accent);
    pickupAt(tx, ty);
    addUltCharge(5);
    oxygenExertion += OXYGEN_ABILITY_EXERTION;
    endTurn();
    return true;
}

bool Game::fireThermalLanceAt(int tx, int ty) {
    if (player.hp <= 0 || !targeting || aimKind != AimKind::ThermalLance) return false;
    if (tx == player.x && ty == player.y) return false;
    const ShuttleDef& sh = currentShuttle();
    if (player.energy < abilityEnergyCost()) {
        addLog(fmt("Недостаточно энергии для %s (нужно %d).", sh.abilityName.c_str(), abilityEnergyCost()), pal::Amber);
        targeting = false;
        aimKind = AimKind::None;
        return false;
    }
    const int range = aimRange();
    const int rank = shuttleAbilityRank();
    auto pts = linePoints(player.x, player.y, tx, ty);
    std::vector<int> hit;
    int steps = 0;
    float endX = player.x + 0.5f, endY = player.y + 0.5f;
    for (size_t i = 1; i < pts.size() && steps < range; ++i) {
        int x = pts[i].x, y = pts[i].y;
        ++steps;
        if (!level.inside(x, y)) break;
        endX = x + 0.5f;
        endY = y + 0.5f;
        Tile& t = level.at(x, y);
        if (t.opaque()) {
            addSparks(endX, endY, pal::Orange, 4, 0.7f);
            break;
        }
        Enemy* e = enemyAt(x, y);
        if (e != nullptr) hit.push_back(static_cast<int>(e - enemies.data()));
    }
    player.energy -= abilityEnergyCost();
    player.abilityCd = abilityCooldownMax();
    targeting = false;
    aimKind = AimKind::None;
    breakStealth();
    const int dmg = 9 + 4 * rank + artifactFx.abilityPower;
    const int burnDmg = 2 + rank + std::max(0, artifactFx.abilityPower / 2);
    for (int idx : hit) {
        if (idx < 0 || idx >= static_cast<int>(enemies.size())) continue;
        if (enemies[static_cast<size_t>(idx)].hp <= 0) continue;
        if (enemies[static_cast<size_t>(idx)].disguised) revealEnemy(enemies[static_cast<size_t>(idx)], "Термозалп срывает маскировку:");
        applyDamageToEnemy(idx, dmg, false, false, false, "Термозалп", sh.accent);
        if (enemies[static_cast<size_t>(idx)].hp > 0) applyBurn(idx, 3, burnDmg);
    }
    if (hit.empty()) addLog("Термозалп прожигает воду и гаснет.", pal::TextDim);
    else addLog(fmt("Термозалп накрывает целей: %d.", static_cast<int>(hit.size())), sh.accent);
    addRing(player.x + 0.5f, player.y + 0.5f, pal::Orange, 1.4f, 0.4f);
    addFloat(player.x + 0.5f, player.y - 0.15f, "ТЕРМОЗАЛП", pal::Orange, 15.0f);
    addSparks(endX, endY, pal::Orange, 10, 1.5f);
    addUltCharge(5);
    oxygenExertion += OXYGEN_ABILITY_EXERTION;
    if (isStory()) storyNoise(2);
    endTurn();
    return true;
}

bool Game::fireVoidHarpoonAt(int tx, int ty) {
    if (player.hp <= 0 || !targeting || aimKind != AimKind::VoidHarpoon) return false;
    if (tx == player.x && ty == player.y) return false;
    const ShuttleDef& sh = currentShuttle();
    if (player.ultCharge < ultimateChargeNeed()) {
        addLog(fmt("Ультиматив не заряжен: %d%% из %d%%.", player.ultCharge, ultimateChargeNeed()), pal::Amber);
        return false;
    }
    if (player.energy < ultimateEnergyCost()) {
        addLog(fmt("Недостаточно энергии для %s (нужно %d).", sh.ultimateName.c_str(), ultimateEnergyCost()), pal::Amber);
        return false;
    }
    const int range = aimRange();
    auto pts = linePoints(player.x, player.y, tx, ty);
    std::vector<int> hit;
    int steps = 0;
    float endX = player.x + 0.5f, endY = player.y + 0.5f;
    for (size_t i = 1; i < pts.size() && steps < range; ++i) {
        int x = pts[i].x, y = pts[i].y;
        ++steps;
        if (!level.inside(x, y)) break;
        endX = x + 0.5f;
        endY = y + 0.5f;
        Tile& t = level.at(x, y);
        if (t.opaque()) break;
        Enemy* e = enemyAt(x, y);
        if (e != nullptr) hit.push_back(static_cast<int>(e - enemies.data()));
    }
    if (hit.empty()) {
        addLog("Гарпун пустоты не находит цель на линии.", pal::TextDim);
        return false;
    }
    player.energy -= ultimateEnergyCost();
    targeting = false;
    aimKind = AimKind::None;
    breakStealth();
    const int q = shuttleUltRank();
    const int dmg = 24 + 10 * q + artifactFx.ultimatePower;
    for (int idx : hit) {
        if (idx < 0 || idx >= static_cast<int>(enemies.size())) continue;
        Enemy& e = enemies[static_cast<size_t>(idx)];
        if (e.hp <= 0) continue;
        if (e.disguised) revealEnemy(e, "Гарпун пустоты срывает маскировку:");
        applyDamageToEnemy(idx, dmg, true, false, false, "Гарпун пустоты", sh.accent);
        if (enemies[static_cast<size_t>(idx)].hp > 0) {
            enemies[static_cast<size_t>(idx)].stun =
                std::max(enemies[static_cast<size_t>(idx)].stun, enemies[static_cast<size_t>(idx)].boss ? 1 : 2);
        }
    }
    addLog(fmt("Гарпун пустоты пронзает целей: %d.", static_cast<int>(hit.size())), sh.accent);
    addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 2.0f, 0.5f);
    addRing(tx + 0.5f, ty + 0.5f, sh.accent, 2.2f, 0.5f);
    addSparks(endX, endY, pal::Violet, 16, 1.8f);
    addFloat(player.x + 0.5f, player.y - 0.2f, "ПУСТОТА", sh.accent, 17.0f);
    shakeTime = std::max(shakeTime, 0.35f);
    player.ultCharge = 0;
    oxygenExertion += OXYGEN_ABILITY_EXERTION;
    if (isStory()) storyNoise(2);
    endTurn();
    return true;
}

void Game::executeSignatureAbility() {
    const ShuttleDef& sh = currentShuttle();
    const int rank = shuttleAbilityRank();
    oxygenExertion += OXYGEN_ABILITY_EXERTION;
    switch (shuttleIdx) {
        case SH_BATH: {
            player.energy -= abilityEnergyCost();
            player.abilityCd = abilityCooldownMax();
            const int shield = 14 + 6 * rank + artifactFx.shieldPower + artifactFx.abilityPower;
            applyShield(shield, 4);
            addLog(fmt("%s: щит поглотит %d урона (4 хода).", sh.abilityName.c_str(), player.shield), sh.accent);
            addFloat(player.x + 0.5f, player.y - 0.2f, "ЩИТ", sh.accent, 17.0f);
            addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 1.7f, 0.5f);
            addUltCharge(5);
            endTurn();
            break;
        }
        case SH_NAUTILUS: {
            player.energy -= abilityEnergyCost();
            player.abilityCd = abilityCooldownMax();
            const int turns = 3 + rank + artifactFx.stealthBonus;
            player.stealthTurns = std::max(player.stealthTurns, turns);
            int hidden = 0;
            for (Enemy& e : enemies) {
                if (e.hp <= 0) continue;
                if (cheb(e.x, e.y, player.x, player.y) > 1) {
                    if (e.aggroed) ++hidden;
                    e.aggroed = false;
                }
            }
            addLog(fmt("%s: %d ходов. Врагов сброшено со следа: %d.", sh.abilityName.c_str(), turns, hidden),
                   sh.accent);
            addFloat(player.x + 0.5f, player.y - 0.2f, "ТЕНЬ", sh.accent, 17.0f);
            addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 1.6f, 0.45f);
            addUltCharge(5);
            endTurn();
            break;
        }
        case SH_SYMBIONT: {
            player.energy -= abilityEnergyCost();
            player.abilityCd = abilityCooldownMax();
            std::vector<int> targets;
            for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
                const Enemy& e = enemies[static_cast<size_t>(i)];
                if (e.hp > 0 && cheb(e.x, e.y, player.x, player.y) <= 1) targets.push_back(i);
            }
            if (!targets.empty()) breakStealth();
            int healed = std::min(12 + 5 * rank + artifactFx.abilityPower, player.maxHp - player.hp);
            if (healed < 0) healed = 0;
            player.hp += healed;
            player.poison = 0;
            player.fear = 0;
            for (int idx : targets) {
                Enemy& e = enemies[static_cast<size_t>(idx)];
                if (e.hp <= 0) continue;
                if (e.disguised) revealEnemy(e, "Споры срывают маскировку:");
                e.poison = std::max(e.poison, 3);
                e.poisonDmg = std::max(e.poisonDmg, 1 + rank + std::max(0, artifactFx.abilityPower / 2));
            }
            addLog(fmt("%s: корпус +%d, яд и страх сняты, отравлено рядом: %d.", sh.abilityName.c_str(), healed,
                       static_cast<int>(targets.size())),
                   sh.accent);
            if (healed > 0) addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d", healed), pal::Green, 20.0f);
            addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 1.6f, 0.45f);
            addSparks(player.x + 0.5f, player.y + 0.5f, sh.accent, 10, 1.2f);
            addUltCharge(5);
            endTurn();
            break;
        }
        default:
            break;
    }
}

bool Game::executeUltimateAbility() {
    const ShuttleDef& sh = currentShuttle();
    const int q = shuttleUltRank();
    if (isStory()) storyNoise(2);
    if (shuttleIdx == SH_BATH) {
        player.energy -= ultimateEnergyCost();
        breakStealth();
        applyShield(10 + 5 * q + artifactFx.shieldPower + artifactFx.ultimatePower, 4);
        std::vector<int> targets;
        for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
            const Enemy& e = enemies[static_cast<size_t>(i)];
            if (e.hp > 0 && cheb(e.x, e.y, player.x, player.y) <= 2 + artifactFx.ultimateRadius)
                targets.push_back(i);
        }
        const int dmg = 18 + 8 * q + artifactFx.ultimatePower;
        for (int idx : targets) {
            Enemy& e = enemies[static_cast<size_t>(idx)];
            if (e.hp <= 0) continue;
            if (e.disguised) revealEnemy(e, "Титановый таран срывает маскировку:");
            applyDamageToEnemy(idx, dmg, true, false, false, sh.ultimateName.c_str(), sh.accent);
            if (enemies[static_cast<size_t>(idx)].hp > 0) {
                Enemy& hit = enemies[static_cast<size_t>(idx)];
                hit.stun = std::max(hit.stun, hit.boss ? 1 : 2);
                knockbackEnemy(idx, sgn(hit.x - player.x), sgn(hit.y - player.y), 2);
            }
        }
        addLog(fmt("%s: целей в радиусе — %d, щит — %d.", sh.ultimateName.c_str(), static_cast<int>(targets.size()),
                   player.shield),
               sh.accent);
        addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 2.8f, 0.6f);
        addSparks(player.x + 0.5f, player.y + 0.5f, sh.accent, 22, 2.0f);
        addFloat(player.x + 0.5f, player.y - 0.25f, "ТАРАН", sh.accent, 20.0f);
        shakeTime = std::max(shakeTime, 0.45f);
        player.ultCharge = 0;
        oxygenExertion += OXYGEN_ABILITY_EXERTION;
        endTurn();
        return true;
    }
    if (shuttleIdx == SH_DRAGONFLY) {
        std::vector<int> targets;
        for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
            const Enemy& e = enemies[static_cast<size_t>(i)];
            if (e.hp > 0 && !e.disguised && isEnemyVisible(e) &&
                cheb(e.x, e.y, player.x, player.y) <= 8 + artifactFx.ultimateRadius)
                targets.push_back(i);
        }
        if (targets.empty()) {
            addLog("Шквал: в радиусе нет видимых целей.", pal::TextDim);
            return false;
        }
        player.energy -= ultimateEnergyCost();
        breakStealth();
        const int dmg = 14 + 6 * q + artifactFx.ultimatePower;
        for (int idx : targets) {
            if (idx < 0 || idx >= static_cast<int>(enemies.size())) continue;
            if (enemies[static_cast<size_t>(idx)].hp <= 0) continue;
            applyDamageToEnemy(idx, dmg, true, false, false, sh.ultimateName.c_str(), sh.accent);
        }
        addLog(fmt("%s: залп по целям — %d.", sh.ultimateName.c_str(), static_cast<int>(targets.size())), sh.accent);
        addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 3.2f, 0.55f);
        addSparks(player.x + 0.5f, player.y + 0.5f, sh.accent, 20, 2.2f);
        addFloat(player.x + 0.5f, player.y - 0.25f, "ШКВАЛ", sh.accent, 20.0f);
        shakeTime = std::max(shakeTime, 0.35f);
        player.ultCharge = 0;
        oxygenExertion += OXYGEN_ABILITY_EXERTION;
        endTurn();
        return true;
    }
    if (shuttleIdx == SH_SYMBIONT) {
        player.energy -= ultimateEnergyCost();
        breakStealth();
        int healed = std::min(30 + 8 * q + artifactFx.ultimatePower, player.maxHp - player.hp);
        if (healed < 0) healed = 0;
        player.hp += healed;
        player.poison = 0;
        player.fear = 0;
        player.blind = 0;
        player.symbiosisTurns = 4;
        player.symbiosisHeal = 4 + 2 * q + std::max(0, artifactFx.ultimatePower / 3);
        std::vector<int> targets;
        for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
            const Enemy& e = enemies[static_cast<size_t>(i)];
            if (e.hp > 0 && cheb(e.x, e.y, player.x, player.y) <= 3 + artifactFx.ultimateRadius)
                targets.push_back(i);
        }
        for (int idx : targets) {
            Enemy& e = enemies[static_cast<size_t>(idx)];
            if (e.hp <= 0) continue;
            if (e.disguised) revealEnemy(e, "Цветение срывает маскировку:");
            e.poison = std::max(e.poison, 3);
            e.poisonDmg = std::max(e.poisonDmg, 2 + q + std::max(0, artifactFx.ultimatePower / 3));
        }
        addLog(fmt("%s: корпус +%d, регенерация +%d на 4 хода, отравлено вокруг: %d.", sh.ultimateName.c_str(),
                   healed, player.symbiosisHeal, static_cast<int>(targets.size())),
               sh.accent);
        if (healed > 0) addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d", healed), pal::Green, 22.0f);
        addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 3.4f, 0.6f);
        addSparks(player.x + 0.5f, player.y + 0.5f, sh.accent, 24, 2.0f);
        addFloat(player.x + 0.5f, player.y - 0.25f, "ЦВЕТЕНИЕ", sh.accent, 18.0f);
        player.ultCharge = 0;
        oxygenExertion += OXYGEN_ABILITY_EXERTION;
        endTurn();
        return true;
    }
    if (shuttleIdx == SH_GEYSER) {
        std::vector<int> targets;
        for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
            const Enemy& e = enemies[static_cast<size_t>(i)];
            if (e.hp > 0 && cheb(e.x, e.y, player.x, player.y) <= 3 + artifactFx.ultimateRadius)
                targets.push_back(i);
        }
        if (targets.empty()) {
            addLog("Извержение: в радиусе 3 нет целей.", pal::TextDim);
            return false;
        }
        player.energy -= ultimateEnergyCost();
        breakStealth();
        const int dmg = 18 + 8 * q + artifactFx.ultimatePower;
        for (int idx : targets) {
            Enemy& e = enemies[static_cast<size_t>(idx)];
            if (e.hp <= 0) continue;
            if (e.disguised) revealEnemy(e, "Извержение срывает маскировку:");
            applyDamageToEnemy(idx, dmg, true, false, false, sh.ultimateName.c_str(), sh.accent);
            if (enemies[static_cast<size_t>(idx)].hp > 0) {
                Enemy& hit = enemies[static_cast<size_t>(idx)];
                applyBurn(idx, 3, 3 + q + std::max(0, artifactFx.ultimatePower / 3));
                knockbackEnemy(idx, sgn(hit.x - player.x), sgn(hit.y - player.y), 1);
            }
        }
        addLog(fmt("%s: целей в радиусе — %d.", sh.ultimateName.c_str(), static_cast<int>(targets.size())), sh.accent);
        addRing(player.x + 0.5f, player.y + 0.5f, sh.accent, 3.4f, 0.65f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Orange, 28, 2.4f);
        addFloat(player.x + 0.5f, player.y - 0.25f, "ИЗВЕРЖЕНИЕ", sh.accent, 19.0f);
        shakeTime = std::max(shakeTime, 0.5f);
        player.ultCharge = 0;
        oxygenExertion += OXYGEN_ABILITY_EXERTION;
        endTurn();
        return true;
    }
    return false;
}

int Game::dockStock(int idx) const {
    if (!profile || idx < 0 || idx >= ITEM_COUNT) return 0;
    if (shuttleIdx < 0 || shuttleIdx >= SHUTTLE_COUNT) return 0;
    return profile->items[static_cast<size_t>(shuttleIdx)][static_cast<size_t>(idx)];
}

int Game::consumableCap(int idx) const {
    // Items found in the level are capped per slot; the dock stock is not.
    return idx == ITEM_OXYGEN ? OXYGEN_ITEM_PICKUP_CAP : ITEM_PICKUP_CAP;
}

bool Game::useItem(int idx) {
    if (player.hp <= 0) return false;
    if (idx < 0 || idx >= ITEM_COUNT) return false;
    // Item-specific need checks run before any consumption: a wasted module
    // must never leave the bay or the dock stock.
    if (idx == ITEM_REPAIR && player.hp >= player.maxHp) {
        addLog("Корпус не повреждён — ремкомплект не нужен.", pal::TextDim);
        return false;
    }
    if (idx == ITEM_CELL && player.energy >= player.maxEnergy) {
        addLog("Энергия уже на максимуме — ячейка не нужна.", pal::TextDim);
        return false;
    }
    if (idx == ITEM_ANTIDOTE && player.poison <= 0 && player.fear <= 0 && player.hp >= player.maxHp) {
        addLog("Антидот не требуется.", pal::TextDim);
        return false;
    }
    if (idx == ITEM_OXYGEN && player.oxygen >= player.maxOxygen) {
        addLog("Кислородный резервуар полон — баллон не нужен.", pal::TextDim);
        return false;
    }
    // The bay counter is spent first; the dock stock is the reserve. The
    // debug console can suspend consumption entirely.
    if (debugInfiniteItems) {
        dbgLog(DebugLevel::Trace, "items: infinite use of slot %d (not consumed)", idx);
    } else if (player.consumables[idx] > 0) {
        player.consumables[idx]--;
    } else if (dockStock(idx) > 0) {
        profile->items[static_cast<size_t>(shuttleIdx)][static_cast<size_t>(idx)]--;
        addLog(fmt("Со склада дока доставлен: %s (осталось %d).", tr(consumableName(idx)).c_str(), dockStock(idx)),
               pal::Cyan);
    } else {
        addLog("Такого модуля нет в отсеке.", pal::TextDim);
        return false;
    }
    if (idx == ITEM_REPAIR) {
        int healed = std::min(30, player.maxHp - player.hp);
        player.hp += healed;
        addLog(fmt("Ремкомплект: корпус восстановлен на %d.", healed), pal::Green);
        addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d", healed), pal::Green, 20.0f);
        addRing(player.x + 0.5f, player.y + 0.5f, pal::Green, 1.4f, 0.45f);
    } else if (idx == ITEM_CELL) {
        int gained = std::min(4, player.maxEnergy - player.energy);
        player.energy += gained;
        addLog(fmt("Энергоячейка: заряд восстановлен на %d.", gained), pal::CyanBright);
        addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d энергии", gained), pal::CyanBright, 18.0f);
        addRing(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 1.4f, 0.4f);
    } else if (idx == ITEM_ANTIDOTE) {
        player.poison = 0;
        player.fear = 0;
        int healed = std::min(10, player.maxHp - player.hp);
        player.hp += healed;
        addLog(fmt("Антидот очищает кровь и восстанавливает %d корпуса.", healed), pal::Green);
        addFloat(player.x + 0.5f, player.y + 0.1f, "ОЧИЩЕНО", pal::Green, 16.0f);
        addRing(player.x + 0.5f, player.y + 0.5f, pal::Green, 1.4f, 0.4f);
    } else {
        const int gained = std::min(OXYGEN_CANISTER_REFILL + artifactFx.oxygenRefillBonus,
                                    player.maxOxygen - player.oxygen);
        player.oxygen += gained;
        addLog(fmt("Кислородный баллон: +%d кислорода (%d / %d).", gained, player.oxygen, player.maxOxygen),
               pal::CyanBright);
        addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d кислорода", gained), pal::CyanBright, 17.0f);
        addRing(player.x + 0.5f, player.y + 0.5f, pal::CyanBright, 1.6f, 0.45f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 7, 0.9f);
    }
    ++itemsUsed;
    endTurn();
    return true;
}

void Game::interact() {
    if (player.hp <= 0) return;
    if (isStory() && storyInteractTile()) return;
    Tile& t = level.at(player.x, player.y);
    switch (t.obj) {
        case ObjType::Exit: {
            ++sectorsCleared;
            loadSector(sector + 1);
            break;
        }
        case ObjType::Core: {
            if (isDefense()) {
                addLog("Ядро Тритона под защитой. Бурите породу, добывайте тритий и ставьте турели.", pal::CyanBright);
                addRing(coreX + 0.5f, coreY + 0.5f, pal::CyanBright, 1.8f, 0.5f);
                return;
            }
            if (bossAlive()) {
                addLog("Пожиратель Глубин всё ещё жив. Сердце Тритона недоступно.", pal::Red);
                addRing(level.exitX + 0.5f, level.exitY + 0.5f, pal::Red, 2.2f, 0.5f);
                return;
            }
            requestFinalChoice = true;
            break;
        }
        case ObjType::AirPocket: {
            if (player.oxygen >= player.maxOxygen) {
                addLog("Кислородный резервуар полон — воздушный карман не нужен.", pal::TextDim);
                return;
            }
            const int gained = std::min(OXYGEN_POCKET_REFILL + artifactFx.oxygenRefillBonus,
                                        player.maxOxygen - player.oxygen);
            player.oxygen += gained;
            int charges = std::max(1, t.amount) - 1;
            t.amount = charges;
            addLog(fmt("Воздушный карман: +%d кислорода (%d / %d), вдохов осталось: %d.", gained, player.oxygen,
                       player.maxOxygen, charges),
                   pal::CyanBright);
            addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d кислорода", gained), pal::CyanBright, 17.0f);
            addRing(player.x + 0.5f, player.y + 0.5f, pal::CyanBright, 1.7f, 0.5f);
            addSparks(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 8, 1.0f);
            if (charges <= 0) {
                t.obj = ObjType::None;
                t.amount = 0;
                addLog("Воздушный карман иссяк.", pal::TextDim);
            }
            endTurn();
            break;
        }
        case ObjType::Terminal: {
            std::vector<int> locked;
            if (profile) {
                for (int i = 0; i < static_cast<int>(profile->lore.size()); ++i) {
                    if (!profile->lore[static_cast<size_t>(i)]) locked.push_back(i);
                }
            }
            t.obj = ObjType::None;
            if (!locked.empty()) {
                int pick = locked[static_cast<size_t>(rng.range(0, static_cast<int>(locked.size()) - 1))];
                profile->lore[static_cast<size_t>(pick)] = true;
                loreFoundThisRun++;
                targetLoreIndex = pick;
                requestLore = true;
                addLog(fmt("Терминал активирован. Расшифрован фрагмент: «%s».", loreDefs()[pick].title.c_str()),
                       pal::CyanBright);
                addRing(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 1.8f, 0.6f);
            } else {
                const int bonus = applyTritiumBonus(4);
                carriedTritium += bonus;
                addLog(fmt("Терминал пуст, но ядро данных сохранило %d единиц трития.", bonus),
                       pal::CyanBright);
                addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d трития", bonus), pal::CyanBright, 18.0f);
                addRing(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 1.8f, 0.6f);
            }
            break;
        }
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Enemy turn
// ---------------------------------------------------------------------------

bool Game::enemyStepAllowed(int enemyIdx, int nx, int ny) const {
    const Enemy& me = enemies[static_cast<size_t>(enemyIdx)];
    if (!level.inside(nx, ny)) return false;
    if (!level.at(nx, ny).walkable()) return false;
    if (nx == player.x && ny == player.y) return false;
    if (isDefense() && nx == coreX && ny == coreY) return false;
    if (me.type != E_ABYSSMAW && mawBlocks(nx, ny)) return false;
    const Enemy* other = enemyAt(nx, ny);
    if (other && !(other->x == me.x && other->y == me.y)) return false;
    // Never let a diagonal squeeze cut through two solid walls.
    if (nx != me.x && ny != me.y) {
        int ox = me.x + (nx - me.x), oy = me.y + (ny - me.y);
        if (level.opaque(ox, me.y) && level.opaque(me.x, oy)) return false;
    }
    return true;
}

bool Game::stepEnemy(int idx, int nx, int ny) {
    if (!enemyStepAllowed(idx, nx, ny)) return false;
    enemies[static_cast<size_t>(idx)].x = nx;
    enemies[static_cast<size_t>(idx)].y = ny;
    return true;
}

void Game::enemyWander(int idx) {
    Enemy& me = enemies[static_cast<size_t>(idx)];
    int dirs[8];
    for (int i = 0; i < 8; ++i) dirs[i] = i;
    for (int i = 7; i > 0; --i) std::swap(dirs[i], dirs[rng.range(0, i)]);
    for (int k = 0; k < 8; ++k) {
        int d = dirs[k];
        int nx = me.x + DX8[d], ny = me.y + DY8[d];
        if (stepEnemy(idx, nx, ny)) return;
    }
}

void Game::enemyMoveToward(int idx, const std::vector<int>& dist) {
    Enemy& me = enemies[static_cast<size_t>(idx)];
    int cur = dist[static_cast<size_t>(level.idx(me.x, me.y))];
    int best = cur;
    std::vector<int> choices;
    for (int k = 0; k < 8; ++k) {
        int nx = me.x + DX8[k], ny = me.y + DY8[k];
        if (!enemyStepAllowed(idx, nx, ny)) continue;
        int nd = dist[static_cast<size_t>(level.idx(nx, ny))];
        if (nd < best) {
            best = nd;
            choices.clear();
            choices.push_back(k);
        } else if (nd == best && nd < cur) {
            choices.push_back(k);
        }
    }
    if (!choices.empty()) {
        int k = choices[static_cast<size_t>(rng.range(0, static_cast<int>(choices.size()) - 1))];
        stepEnemy(idx, me.x + DX8[k], me.y + DY8[k]);
    } else if (cur >= 100000000) {
        enemyWander(idx);
    }
}

bool Game::enemyMoveAway(int idx, const std::vector<int>& dist) {
    Enemy& me = enemies[static_cast<size_t>(idx)];
    int cur = dist[static_cast<size_t>(level.idx(me.x, me.y))];
    int best = cur;
    std::vector<int> choices;
    for (int k = 0; k < 8; ++k) {
        int nx = me.x + DX8[k], ny = me.y + DY8[k];
        if (!enemyStepAllowed(idx, nx, ny)) continue;
        int nd = dist[static_cast<size_t>(level.idx(nx, ny))];
        if (nd > best) {
            best = nd;
            choices.clear();
            choices.push_back(k);
        } else if (nd == best && nd > cur) {
            choices.push_back(k);
        }
    }
    if (!choices.empty()) {
        int k = choices[static_cast<size_t>(rng.range(0, static_cast<int>(choices.size()) - 1))];
        stepEnemy(idx, me.x + DX8[k], me.y + DY8[k]);
        return true;
    }
    return false;
}

void Game::enemyAttackMelee(int idx) {
    Enemy& e = enemies[static_cast<size_t>(idx)];
    int raw = applyPlayerArmor(e.dmg + rng.range(0, 1));
    std::string name = e.name;
    if (e.defId == "minnow") {
        // Pack hunter: the more fangs around, the harder the bite.
        const int bonus = minnowPackBonus(minnowAllies(idx));
        if (bonus > 0) {
            raw += bonus;
            addFloat(player.x + 0.5f, player.y - 0.3f, fmt("СТАЯ +%d", bonus), pal::Green, 15.0f);
            addLog(fmt("Стая зубаток атакует разом: +%d к урону.", bonus), pal::Green);
        }
    }
    if (e.type == E_ABYSSMAW || e.type == E_MAW) {
        const float ang = static_cast<float>(std::atan2(player.y - e.y, player.x - e.x));
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Red, 1.4f, ang, 2.3f, 0.34f);
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Crimson, 1.05f, ang + 2.1f, 1.9f, 0.3f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Red, 16, 1.9f);
        shakeTime = std::max(shakeTime, 0.32f);
        lockControl(0.35f);
    } else if (e.type == E_LURKFIN) {
        const float ang = static_cast<float>(std::atan2(player.y - e.y, player.x - e.x));
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Green, 0.95f, ang, 1.8f, 0.28f);
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Cyan, 0.78f, ang + 1.9f, 1.5f, 0.24f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Green, 10, 1.5f);
    } else if (e.type == E_CTENO) {
        const float ang = static_cast<float>(std::atan2(player.y - e.y, player.x - e.x));
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Magenta, 0.9f, ang + 0.6f, 1.7f, 0.26f);
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Violet, 0.75f, ang + 2.4f, 1.5f, 0.24f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Magenta, 10, 1.5f);
    }
    hurtPlayer(raw, fmt("%s атакует", name.c_str()));
    if (player.hp <= 0) return;
    if (e.special == Special::Blind && rng.chance(0.55f)) {
        player.blind = std::max(player.blind, 2);
        addLog(fmt("%s гасит свет: обзор снижен на 2.", e.name.c_str()), pal::Violet);
        addVortex(player.x + 0.5f, player.y + 0.5f, pal::Violet, 1.9f, 0.55f, 9.0f);
        addWave(player.x + 0.5f, player.y + 0.5f, pal::Violet, 2.3f, 0.55f);
        addSmokeBurst(player.x + 0.5f, player.y + 0.5f, rgba(22, 10, 40), pal::Violet, 10, 1.0f, 0.6f, 0.55f, 0.85f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Violet, 14, 1.5f);
        addScreenFlash(rgba(85, 35, 135, 80), 0.16f);
        lockControl(0.25f);
    }
    if (e.type == E_MIMIC) {
        player.poison = std::max(player.poison, 3);
        addLog("Токсин мимика отравляет корпус (3 хода).", pal::Green);
        addFloat(player.x + 0.5f, player.y - 0.2f, "ЯД", pal::Green, 16.0f);
        addSmokeBurst(player.x + 0.5f, player.y + 0.5f, rgba(35, 75, 45), pal::Green, 10, 0.9f, 0.55f, 0.5f, 0.8f);
        addWave(player.x + 0.5f, player.y + 0.5f, pal::Green, 1.7f, 0.45f);
        addSlash(player.x + 0.5f, player.y + 0.5f, pal::Green, 0.95f, fxRng.unit() * 6.28318f, 1.6f, 0.24f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::Green, 14, 1.5f);
        addScreenFlash(rgba(60, 200, 100, 48), 0.12f);
        lockControl(0.18f);
    }
}

// A Warden laser boils every water tile on its way to the diver: steam clouds
// rise and bubbles pop where the beam crosses a flooded cell.
void Game::laserSteamAlong(float x1, float y1, float x2, float y2) {
    const float dx = x2 - x1, dy = y2 - y1;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::abs(dx), std::abs(dy)) * 4.0f)));
    int lastX = -1, lastY = -1;
    for (int i = 1; i < steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const float fx = x1 + dx * t, fy = y1 + dy * t;
        const int tx = static_cast<int>(std::floor(fx));
        const int ty = static_cast<int>(std::floor(fy));
        if (tx == lastX && ty == lastY) continue;
        lastX = tx;
        lastY = ty;
        if (!level.inside(tx, ty) || level.at(tx, ty).type != TileType::Water) continue;
        addRing(tx + 0.5f, ty + 0.5f, pal::CyanBright, 1.0f, 0.42f);
        for (int k = 0; k < 3; ++k) {
            addPuff(tx + 0.5f + (fxRng.unit() - 0.5f) * 0.7f, ty + 0.5f + (fxRng.unit() - 0.5f) * 0.4f,
                    rgba(205, 245, 250), pal::White, 0.28f + fxRng.unit() * 0.2f, 0.75f + fxRng.unit() * 0.45f,
                    (fxRng.unit() - 0.5f) * 0.35f, -0.8f - fxRng.unit() * 0.5f);
        }
        for (int k = 0; k < 4; ++k) {
            addPuff(tx + 0.5f + (fxRng.unit() - 0.5f) * 0.8f, ty + 0.5f + fxRng.unit() * 0.3f,
                    rgba(140, 235, 250), pal::CyanBright, 0.12f + fxRng.unit() * 0.09f, 0.5f + fxRng.unit() * 0.35f,
                    (fxRng.unit() - 0.5f) * 0.2f, -1.05f - fxRng.unit() * 0.5f);
        }
    }
}

bool Game::enemyRangedAttack(int idx, int rawDamage, bool drainEnergy, int drainAmount) {
    Enemy& e = enemies[static_cast<size_t>(idx)];
    int dmg = applyPlayerArmor(rawDamage + rng.range(0, 1));
    std::string name = e.name;
    const float sx = e.x + 0.5f, sy = e.y + 0.5f;
    const float px = player.x + 0.5f, py = player.y + 0.5f;
    // Every ranged predator advertises its nature in the shot itself: a Warden
    // laser, an electric ray discharge, a prowler's sonic pulse, the Weaver's
    // warp arc, or a calcified spine. The old single spark burst is gone.
    switch (e.type) {
        case E_KEEPER:
            addBeam(sx, sy, px, py, pal::Red, 13.0f, 0.46f);
            laserSteamAlong(sx, sy, px, py);
            addWave(px, py, pal::Red, 1.8f, 0.46f);
            addSparks(px, py, pal::Red, 18, 2.0f);
            addSmokeBurst(px, py, rgba(70, 50, 45), pal::Red, 6, 0.5f, 0.7f, 0.45f, 0.8f);
            addScreenFlash(rgba(255, 60, 70, 92), 0.16f);
            shakeTime = std::max(shakeTime, 0.26f);
            lockControl(0.2f);
            break;
        case E_RAY:
            addArc(sx, sy, px, py, pal::Yellow, 4.5f, 0.34f);
            addArc(sx, sy, px, py, pal::CyanBright, 2.0f, 0.26f);
            addWave(px, py, pal::Yellow, 1.6f, 0.42f);
            addSparks(px, py, pal::Yellow, 16, 2.0f);
            addSparks(sx, sy, pal::CyanBright, 6, 1.0f);
            addScreenFlash(rgba(255, 235, 150, 52), 0.1f);
            shakeTime = std::max(shakeTime, 0.14f);
            break;
        case E_PROWLER:
            addWave(sx, sy, pal::Cyan, 2.4f, 0.56f);
            addWave(px, py, pal::CyanBright, 1.4f, 0.46f);
            addBeam(sx, sy, px, py, pal::Cyan, 2.5f, 0.26f);
            addSparks(px, py, pal::Cyan, 10, 1.3f);
            break;
        case E_SCORPION:
            addBeam(sx, sy, px, py, pal::Magenta, 4.5f, 0.34f);
            addArc(sx, sy, px, py, pal::Violet, 2.2f, 0.28f);
            addWave(px, py, pal::Magenta, 1.5f, 0.44f);
            addSparks(px, py, pal::Magenta, 14, 1.6f);
            addScreenFlash(rgba(220, 110, 255, 42), 0.1f);
            break;
        case E_CRYPTO:
            addArc(sx, sy, px, py, pal::Violet, 4.2f, 0.34f);
            addRune(sx, sy, pal::Violet, 1.1f, 0.5f, -3.0f);
            addWave(px, py, pal::Violet, 1.7f, 0.44f);
            addSparks(px, py, pal::Violet, 16, 1.8f);
            addScreenFlash(rgba(160, 120, 255, 48), 0.1f);
            break;
        case E_NAUTILOID:
            addBeam(sx, sy, px, py, pal::Amber, 3.5f, 0.3f);
            addSlash(sx, sy, pal::Amber, 0.7f, static_cast<float>(std::atan2(py - sy, px - sx)), 1.4f, 0.24f);
            addWave(px, py, pal::Amber, 1.3f, 0.38f);
            addSparks(px, py, pal::Amber, 12, 1.6f);
            break;
        default:
            addBeam(sx, sy, px, py, e.glow, 4.0f, 0.3f);
            addSparks(px, py, e.glow, 10, 1.4f);
            break;
    }
    hurtPlayer(dmg, fmt("%s бьёт на дистанции", name.c_str()));
    if (player.hp <= 0) return true;
    if (drainEnergy && player.energy > 0) {
        int before = player.energy;
        player.energy = std::max(0, player.energy - drainAmount);
        if (player.energy < before) {
            addLog(fmt("Импульс %s выжигает энергию: −%d.", name.c_str(), before - player.energy), pal::Amber);
            addFloat(player.x + 0.5f, player.y - 0.25f, fmt("−%d энергии", before - player.energy), pal::Amber,
                     15.0f);
            addArc(px, py, sx, sy, pal::CyanBright, 2.0f, 0.3f);
            addSparks(sx, sy, pal::CyanBright, 6, 1.0f);
        }
    }
    return true;
}

bool Game::tryUseSpecial(int idx, const std::vector<int>& dist) {
    (void)dist;
    Enemy& e = enemies[static_cast<size_t>(idx)];
    if (!e.aggroed || e.special == Special::None || e.specialCd > 0) return false;
    int d = cheb(e.x, e.y, player.x, player.y);
    switch (e.special) {
        case Special::Summon: {
            if (d > 9) return false;
            if (enemies.size() >= 34) return false;
            int sx = e.x, sy = e.y;
            std::string name = e.name;
            std::vector<Vec2i> freeCells;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    int nx = sx + dx, ny = sy + dy;
                    if (!level.inside(nx, ny) || !level.at(nx, ny).walkable()) continue;
                    if (level.at(nx, ny).type == TileType::Acid) continue;
                    if (enemyAt(nx, ny) != nullptr) continue;
                    if (nx == player.x && ny == player.y) continue;
                    freeCells.push_back({nx, ny});
                }
            if (freeCells.empty()) return false;
            rng.shuffle(freeCells);
            enemies[static_cast<size_t>(idx)].specialCd = 5;
            addLog(fmt("%s раскрывает кокон и призывает дронов!", name.c_str()), pal::Amber);
            addRune(sx + 0.5f, sy + 0.5f, pal::Amber, 2.6f, 0.85f, 3.2f);
            addWave(sx + 0.5f, sy + 0.5f, pal::Amber, 2.8f, 0.65f);
            addSmokeBurst(sx + 0.5f, sy + 0.5f, rgba(88, 68, 40), pal::Amber, 8, 0.9f, 0.6f, 0.55f, 0.9f);
            addSparks(sx + 0.5f, sy + 0.5f, pal::Amber, 18, 1.8f);
            addScreenFlash(rgba(255, 190, 90, 85), 0.16f);
            shakeTime = std::max(shakeTime, 0.3f);
            lockControl(0.45f);
            for (int k = 0; k < 2 && k < static_cast<int>(freeCells.size()); ++k) {
                const int cx = freeCells[static_cast<size_t>(k)].x;
                const int cy = freeCells[static_cast<size_t>(k)].y;
                addRune(cx + 0.5f, cy + 0.5f, pal::Amber, 1.2f, 0.7f, -3.2f);
                addBeam(sx + 0.5f, sy + 0.5f, cx + 0.5f, cy + 0.5f, pal::Amber, 3.0f, 0.35f);
                addSmokeBurst(cx + 0.5f, cy + 0.5f, rgba(88, 68, 40), pal::Amber, 4, 0.5f, 0.5f, 0.4f, 0.7f);
                addSparks(cx + 0.5f, cy + 0.5f, pal::Amber, 12, 1.6f);
                spawnEnemy(E_DRONE, cx, cy, false,
                           false, false, true);
                // Summoned drones join the fight immediately on their own turns.
                if (!enemies.empty() && enemies.size() >= 34) break;
            }
            return true;
        }
        case Special::Whisper: {
            if (d > 6) return false;
            if (!hasLineOfSight(e.x, e.y, player.x, player.y)) return false;
            e.specialCd = 3;
            std::string name = e.name;
            player.fear = std::max(player.fear, 3);
            int before = player.energy;
            player.energy = std::max(0, player.energy - 1);
            addLog(fmt("%s шепчет: страх сковывает волю, энергия утекает.", name.c_str()), pal::Magenta);
            if (player.energy < before) {
                addFloat(player.x + 0.5f, player.y - 0.15f, "СТРАХ", pal::Magenta, 16.0f);
            }
            addRune(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 1.7f, 0.75f, -3.4f);
            addArc(e.x + 0.5f, e.y + 0.5f, player.x + 0.5f, player.y + 0.5f, pal::Magenta, 3.0f, 0.34f);
            addWave(e.x + 0.5f, e.y + 0.5f, pal::Magenta, 2.6f, 0.55f);
            addWave(player.x + 0.5f, player.y + 0.5f, pal::Violet, 1.8f, 0.5f);
            addSmokeBurst(player.x + 0.5f, player.y + 0.5f, rgba(80, 40, 110), pal::Magenta, 8, 0.9f, 0.5f, 0.5f,
                          0.85f);
            addSparks(player.x + 0.5f, player.y + 0.5f, pal::Magenta, 14, 1.5f);
            addScreenFlash(rgba(210, 100, 255, 62), 0.15f);
            shakeTime = std::max(shakeTime, 0.18f);
            lockControl(0.35f);
            return true;
        }
        case Special::Blink: {
            if (d > 8) return false;
            std::vector<Vec2i> cells;
            for (int oy = -5; oy <= 5; ++oy)
                for (int ox = -5; ox <= 5; ++ox) {
                    int nx = player.x + ox, ny = player.y + oy;
                    if (!level.inside(nx, ny)) continue;
                    int nd = cheb(nx, ny, player.x, player.y);
                    if (nd < 2 || nd > 5) continue;
                    if (!level.at(nx, ny).walkable()) continue;
                    if (level.at(nx, ny).type == TileType::Acid) continue;
                    if (enemyAt(nx, ny) != nullptr) continue;
                    cells.push_back({nx, ny});
                }
            if (cells.empty()) return false;
            int ox = e.x, oy = e.y;
            bool wasVisible = level.at(ox, oy).visible();
            Vec2i dest = cells[static_cast<size_t>(rng.range(0, static_cast<int>(cells.size()) - 1))];
            e.x = dest.x;
            e.y = dest.y;
            e.specialCd = 4;
            addVortex(ox + 0.5f, oy + 0.5f, pal::Magenta, 1.9f, 0.55f, 13.0f);
            addRune(ox + 0.5f, oy + 0.5f, pal::Magenta, 1.4f, 0.55f, -4.0f);
            addArc(ox + 0.5f, oy + 0.5f, dest.x + 0.5f, dest.y + 0.5f, pal::Violet, 2.0f, 0.26f);
            addRune(dest.x + 0.5f, dest.y + 0.5f, pal::Magenta, 1.5f, 0.7f, 4.0f);
            addWave(dest.x + 0.5f, dest.y + 0.5f, pal::Magenta, 1.8f, 0.5f);
            addSmokeBurst(ox + 0.5f, oy + 0.5f, rgba(60, 30, 90), pal::Magenta, 7, 0.7f, 0.5f, 0.45f, 0.75f);
            addSmokeBurst(dest.x + 0.5f, dest.y + 0.5f, rgba(60, 30, 90), pal::Magenta, 7, 0.7f, 0.5f, 0.45f, 0.75f);
            addSparks(dest.x + 0.5f, dest.y + 0.5f, pal::Magenta, 14, 1.6f);
            addScreenFlash(rgba(210, 100, 255, 52), 0.12f);
            lockControl(0.24f);
            if (wasVisible || level.at(dest.x, dest.y).visible()) {
                addLog(fmt("%s искажает пространство и исчезает.", e.name.c_str()), pal::Magenta);
            }
            return true;
        }
        case Special::Shockwave: {
            if (d > 6) return false;
            if (!hasLineOfSight(e.x, e.y, player.x, player.y)) return false;
            e.specialCd = 4;
            int ex = e.x, ey = e.y;
            int oldPx = player.x, oldPy = player.y;
            int dmg = applyPlayerArmor(e.dmg + rng.range(0, 1));
            addLog(fmt("%s обрушивает ударную волну!", e.name.c_str()), pal::Red);
            addWave(ex + 0.5f, ey + 0.5f, pal::Red, 3.4f, 0.75f);
            addWave(ex + 0.5f, ey + 0.5f, pal::Orange, 2.4f, 0.55f);
            addBeam(ex + 0.5f, ey + 0.5f, player.x + 0.5f, player.y + 0.5f, pal::Red, 12.0f, 0.34f);
            addWave(player.x + 0.5f, player.y + 0.5f, pal::Red, 2.3f, 0.6f);
            addSmokeBurst(player.x + 0.5f, player.y + 0.5f, rgba(62, 48, 38), pal::Amber, 12, 1.3f, 1.1f, 0.55f,
                          0.85f);
            addDebris(player.x + 0.5f, player.y + 0.5f, pal::Orange, 14, 2.8f);
            addSparks(player.x + 0.5f, player.y + 0.5f, pal::Red, 20, 2.0f);
            addScreenFlash(rgba(255, 70, 60, 95), 0.2f);
            shakeTime = std::max(shakeTime, 0.55f);
            lockControl(0.5f);
            // Shockwave hurls the diver one tile away from the maw.
            int dx = sgn(player.x - ex), dy = sgn(player.y - ey);
            if (dx != 0 || dy != 0) {
                int nx = player.x + dx, ny = player.y + dy;
                if (level.inside(nx, ny) && level.at(nx, ny).walkable() && enemyAt(nx, ny) == nullptr) {
                    player.x = nx;
                    player.y = ny;
                }
            }
            hurtPlayer(dmg, "Ударная волна");
            addSparks(oldPx + 0.5f, oldPy + 0.5f, pal::Red, 10, 1.6f);
            return true;
        }
        case Special::WallBreaker: {
            if (d <= 1) return false;
            int ex = e.x, ey = e.y;
            auto canBreak = [&](int x, int y) {
                return x > 1 && y > 1 && x < level.w - 2 && y < level.h - 2 &&
                       level.at(x, y).type == TileType::Wall;
            };
            int bx = -1, by = -1;
            int tx = ex + sgn(player.x - ex), ty = ey + sgn(player.y - ey);
            if (canBreak(tx, ty)) {
                bx = tx;
                by = ty;
            } else {
                int dirs[4];
                for (int i = 0; i < 4; ++i) dirs[i] = i;
                for (int i = 3; i > 0; --i) std::swap(dirs[i], dirs[rng.range(0, i)]);
                for (int k = 0; k < 4; ++k) {
                    int nx = ex + (dirs[k] == 0 ? 1 : (dirs[k] == 1 ? -1 : 0));
                    int ny = ey + (dirs[k] == 2 ? 1 : (dirs[k] == 3 ? -1 : 0));
                    if (canBreak(nx, ny)) {
                        bx = nx;
                        by = ny;
                        break;
                    }
                }
            }
            if (bx < 0) return false;
            Tile& wall = level.at(bx, by);
            wall.type = TileType::Floor;
            wall.variant = pickTileVariant(rng, false);
            if (level.at(bx, by).visible() || level.at(ex, ey).visible()) {
                addLog(fmt("%s пробивает скалу — открыт новый проход.", e.name.c_str()), pal::Amber);
            }
            addBeam(ex + 0.5f, ey + 0.5f, bx + 0.5f, by + 0.5f, pal::Orange, 7.0f, 0.3f);
            addWave(bx + 0.5f, by + 0.5f, pal::Orange, 1.9f, 0.5f);
            addDebris(bx + 0.5f, by + 0.5f, pal::Orange, 20, 2.8f);
            addSmokeBurst(bx + 0.5f, by + 0.5f, rgba(70, 58, 46), pal::Amber, 10, 0.9f, 0.8f, 0.5f, 0.9f);
            addSparks(bx + 0.5f, by + 0.5f, pal::Amber, 22, 2.0f);
            addScreenFlash(rgba(255, 170, 90, 72), 0.14f);
            shakeTime = std::max(shakeTime, 0.34f);
            lockControl(0.3f);
            e.specialCd = 3;
            return true;
        }
        default:
            return false;
    }
}

bool Game::mawPlacementSafe(int x, int y) const {
    // The central body of the 8×8 maw must be on open ground: no surfacing in
    // rock, in acid or inside a cave/ark shelter. Its outer flanks may overlap
    // a wall's edge in a tight passage, but the anchor itself never sits inside
    // solid terrain.
    for (int ty = y - 1; ty <= y + 2; ++ty)
        for (int tx = x - 1; tx <= x + 2; ++tx) {
            if (!level.inside(tx, ty)) return false;
            const Tile& t = level.at(tx, ty);
            if (!t.walkable() || t.type == TileType::Acid) return false;
        }
    if (world && world->spotSheltered(level.originX + x, level.originY + y)) return false;
    return true;
}

bool Game::relocateMaw(Enemy& maw) {
    // Spiral outwards from the current anchor until the whole body fits on open
    // ground outside every shelter. Used when a scroll-window shift, a breach
    // or an old save has left the maw where it must never surface.
    const int startX = maw.x, startY = maw.y;
    for (int radius = 0; radius <= 96; ++radius) {
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != radius) continue;
                const int nx = startX + dx, ny = startY + dy;
                if (!mawPlacementSafe(nx, ny)) continue;
                maw.x = nx;
                maw.y = ny;
                maw.worldX = level.originX + nx;
                maw.worldY = level.originY + ny;
                return true;
            }
        }
    }
    return false;
}

// Абиссальный Червь: an 8×8 apex predator. It hunts buried, surfacing for
// short bursts of area attacks, then dives again to reposition. While buried
// it is intangible and invisible; while emerged its body blocks its footprint.
// Caves and seed-ark hulls are shelter: the maw never enters them — when the
// diver hides inside, it circles outside and howls from time to time.
void Game::enemyActMaw(int idx) {
    Enemy& maw = enemies[static_cast<size_t>(idx)];
    // The world anchor is authoritative: keep the body inside the window.
    maw.worldX = clampInt(maw.worldX, level.originX + 6, level.originX + level.w - 7);
    maw.worldY = clampInt(maw.worldY, level.originY + 6, level.originY + level.h - 7);
    maw.x = maw.worldX - level.originX;
    maw.y = maw.worldY - level.originY;
    auto shelteredAt = [&](int wx, int wy) { return world && world->spotSheltered(wx, wy); };
    const bool playerSheltered = shelteredAt(level.originX + player.x, level.originY + player.y);
    const bool mawInShelter = shelteredAt(maw.worldX, maw.worldY);
    if (mawInShelter || (!maw.burrowed && !mawPlacementSafe(maw.x, maw.y))) {
        // Never surface inside a cave, an ark hull or solid rock: a shifted
        // window or an old save may have left the anchor in a bad spot.
        if (!relocateMaw(maw)) {
            maw.burrowed = true;
            maw.cds[0] = 3;
            return;
        }
    }
    const int d = cheb(maw.x, maw.y, player.x, player.y);

    // The diver is tucked inside a cave or an ark: the maw will not follow.
    // It circles outside and lets out a long wail now and then.
    if (playerSheltered) {
        if (!maw.burrowed) {
            maw.burrowed = true;
            maw.telegraph = 0;
            maw.cds[0] = rng.range(5, 9);
            addLog("Червь отступает от входа — теснота ему не по нраву.", pal::Amber);
            addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 3.0f, 0.6f);
            addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(68, 58, 44), pal::Amber, 8, 2.0f, 0.7f, 0.7f, 0.9f);
            addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 3.2f, 0.7f);
            shakeTime = std::max(shakeTime, 0.2f);
            return;
        }
        if (--maw.cds[0] > 0) return;
        maw.cds[0] = rng.range(6, 11);
        addLog("Где-то снаружи протяжно воет Абиссальный Червь...", pal::Amber);
        ++mawHowlEvents;
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 2.6f, 0.7f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 3.3f, 0.85f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 2.2f, 0.65f);
        addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(68, 58, 44), pal::Amber, 6, 1.8f, 0.6f, 0.65f, 0.85f);
        shakeTime = std::max(shakeTime, 0.18f);
        lockControl(0.22f);
        // Slow drift along the shelter's edge, always on open ground.
        for (int step = 0; step < 4; ++step) {
            const int dir = rng.range(0, 7);
            const int nwx = clampInt(maw.worldX + DX8[dir], level.originX + 6, level.originX + level.w - 7);
            const int nwy = clampInt(maw.worldY + DY8[dir], level.originY + 6, level.originY + level.h - 7);
            if (shelteredAt(nwx, nwy)) continue;
            maw.worldX = nwx;
            maw.worldY = nwy;
            maw.x = nwx - level.originX;
            maw.y = nwy - level.originY;
        }
        return;
    }

    // A telegraphed breach lands when the countdown runs out.
    if (maw.telegraph > 0) {
        --maw.telegraph;
        if (maw.telegraph > 0) {
            addLog("Дно дрожит — удар придётся на следующий ход!", pal::Red);
            addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.0f, 0.6f);
            addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.3f, 0.7f);
            addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(66, 54, 42), pal::Amber, 8, 2.4f, 0.8f, 0.7f, 0.85f);
            addSparks(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 12, 1.4f);
            shakeTime = std::max(shakeTime, 0.25f);
            lockControl(0.2f);
            return;
        }
        addLog("ПРОРЫВ! Толща ила взрывается вверх!", pal::Red);
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Red, 3.6f, 0.7f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Red, 5.2f, 0.95f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.8f, 0.75f);
        addVortex(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.8f, 0.7f, 10.0f);
        addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(62, 50, 40), pal::Orange, 20, 3.2f, 1.6f, 0.85f, 1.0f);
        addDebris(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 28, 3.2f);
        addSparks(maw.x + 0.5f, maw.y + 0.5f, pal::Red, 40, 2.8f);
        addScreenFlash(rgba(255, 150, 80, 108), 0.22f);
        shakeTime = std::max(shakeTime, 0.7f);
        lockControl(0.55f);
        for (size_t i = 0; i < enemies.size(); ++i) {
            Enemy& o = enemies[i];
            if (o.hp <= 0 || o.type == E_ABYSSMAW) continue;
            if (cheb(o.x, o.y, maw.x, maw.y) <= 3)
                applyDamageToEnemy(static_cast<int>(i), 22, true, false, false, "Прорыв", pal::Orange);
        }
        if (cheb(player.x, player.y, maw.x, maw.y) <= 3)
            hurtPlayer(applyPlayerArmor(maw.dmg + 4), "Прорыв из глубины Абиссального Червя");
        return;
    }

    if (maw.burrowed) {
        if (maw.cds[0] > 0) --maw.cds[0];
        if (maw.cds[0] > 0) {
            // Distant tremors betray the approach.
            if (d <= 42 && rng.chance(0.35f)) {
                addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 2.4f, 0.6f);
                addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(60, 52, 42), pal::Amber, 4, 2.0f, 0.45f, 0.6f, 0.8f);
                if (rng.chance(0.4f)) addLog("Гидроудар где-то рядом — червь смещается под илом.", pal::Amber);
            }
            return;
        }
        // Far away, the maw is just another rumour under the silt: it drifts
        // slowly and does not beeline for the diver. It hunts actively only
        // once the diver is within its sensing radius.
        if (d > 60) {
            for (int s = 0, n = rng.range(0, 2); s < n; ++s) {
                const int dir = rng.range(0, 7);
                const int nwx = clampInt(maw.worldX + DX8[dir] * 2, level.originX + 6,
                                         level.originX + level.w - 7);
                const int nwy = clampInt(maw.worldY + DY8[dir] * 2, level.originY + 6,
                                         level.originY + level.h - 7);
                if (shelteredAt(nwx, nwy)) continue;
                maw.worldX = nwx;
                maw.worldY = nwy;
                maw.x = nwx - level.originX;
                maw.y = nwy - level.originY;
            }
            maw.cds[0] = rng.range(9, 15);
            return;
        }
        const bool sneak = d > 15 && maw.phaseTurns < 5;
        if (sneak) {
            // Glide underground toward the diver, but never into the shelter:
            // the maw waits outside caves and ark hulls.
            const int dx = sgn(player.x - maw.x), dy = sgn(player.y - maw.y);
            const int steps = rng.range(4, 8);
            for (int s = 0; s < steps; ++s) {
                const int nx = clampInt(maw.x + dx, 6, level.w - 7);
                const int ny = clampInt(maw.y + dy, 6, level.h - 7);
                if (nx == maw.x && ny == maw.y) break;
                if (shelteredAt(level.originX + nx, level.originY + ny)) break;
                maw.x = nx;
                maw.y = ny;
                maw.worldX = level.originX + maw.x;
                maw.worldY = level.originY + maw.y;
            }
            maw.cds[0] = rng.range(6, 10);
            ++maw.phaseTurns;
            if (d <= 42) addLog("Ил движется. Что-то огромное смещается в вашу сторону.", pal::Amber);
            return;
        }
        // Surface! (Never inside a shelter: wait outside and lurk again.)
        if (!mawPlacementSafe(maw.x, maw.y) && !relocateMaw(maw)) {
            maw.cds[0] = rng.range(3, 6);
            return;
        }
        if (shelteredAt(maw.worldX, maw.worldY)) {
            maw.cds[0] = rng.range(3, 6);
            return;
        }
        maw.burrowed = false;
        maw.phaseTurns = rng.range(4, 7);
        maw.cds[1] = rng.range(2, 3);   // breach
        maw.cds[2] = rng.range(6, 9);   // vortex
        maw.cds[3] = rng.range(8, 12);  // silt
        maw.cds[4] = rng.range(14, 20); // howl
        addLog("АБИССАЛЬНЫЙ ЧЕРВЬ ВЫРЫВАЕТСЯ ИЗ ИЛА!", pal::Red);
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Red, 4.2f, 0.85f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Red, 4.8f, 0.95f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.5f, 0.75f);
        addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(62, 50, 40), pal::Amber, 18, 3.0f, 1.4f, 0.8f, 1.0f);
        addDebris(maw.x + 0.5f, maw.y + 0.5f, pal::Crimson, 22, 2.8f);
        addSparks(maw.x + 0.5f, maw.y + 0.5f, pal::Crimson, 36, 2.6f);
        addScreenFlash(rgba(255, 120, 70, 92), 0.2f);
        shakeTime = std::max(shakeTime, 0.6f);
        lockControl(0.5f);
        return;
    }

    // Emerged phase.
    if (--maw.phaseTurns <= 0) {
        maw.burrowed = true;
        maw.cds[0] = rng.range(5, 9);
        addLog("Червь уходит под ил — и ил движется за вами.", pal::Amber);
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 3.4f, 0.6f);
        addVortex(maw.x + 0.5f, maw.y + 0.5f, pal::Amber, 3.6f, 0.65f, -12.0f);
        addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(60, 52, 42), pal::Amber, 10, 2.6f, 0.8f, 0.7f, 0.85f);
        shakeTime = std::max(shakeTime, 0.22f);
        lockControl(0.25f);
        return;
    }
    for (int i = 1; i < 4; ++i)
        if (maw.cds[i] > 0) --maw.cds[i];

    // Bite if the diver hugs the body.
    int biteDist = 99;
    for (int dy = -3; dy <= 4; ++dy)
        for (int dx = -3; dx <= 4; ++dx) biteDist = std::min(biteDist, cheb(player.x, player.y, maw.x + dx, maw.y + dy));
    if (biteDist <= 1) {
        enemyAttackMelee(idx);
        return;
    }

    if (maw.cds[1] <= 0 && d <= 12) {
        maw.telegraph = 2;
        maw.cds[1] = rng.range(6, 9);
        addLog("Дно вспучивается — готовится прорыв из глубины!", pal::Red);
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.4f, 0.8f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Orange, 3.8f, 0.8f);
        addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(66, 54, 42), pal::Amber, 8, 2.6f, 0.8f, 0.7f, 0.9f);
        shakeTime = std::max(shakeTime, 0.3f);
        lockControl(0.24f);
        return;
    }
    if (maw.cds[2] <= 0 && d <= 10 && d > 1) {
        maw.cds[2] = rng.range(8, 12);
        addLog("Всасывающая воронка тянет челнок к пасти!", pal::Red);
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Violet, 3.2f, 0.7f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Violet, 3.8f, 0.78f);
        addVortex(maw.x + 0.5f, maw.y + 0.5f, pal::Violet, 4.2f, 0.85f, 14.0f);
        addVortex(player.x + 0.5f, player.y + 0.5f, pal::Magenta, 2.2f, 0.75f, -10.0f);
        addBeam(player.x + 0.5f, player.y + 0.5f, maw.x + 0.5f, maw.y + 0.5f, pal::Violet, 2.5f, 0.32f);
        for (int k = 0; k < 16; ++k) {
            const float bx = player.x + 0.5f + (fxRng.unit() - 0.5f) * 2.2f;
            const float by = player.y + 0.5f + (fxRng.unit() - 0.5f) * 2.2f;
            addPuff(bx, by, rgba(170, 220, 240), pal::Violet, 0.15f + fxRng.unit() * 0.1f,
                    0.55f + fxRng.unit() * 0.3f, (maw.x + 0.5f - bx) * 0.55f, (maw.y + 0.5f - by) * 0.55f);
        }
        addScreenFlash(rgba(130, 90, 255, 78), 0.16f);
        shakeTime = std::max(shakeTime, 0.3f);
        lockControl(0.45f);
        for (int k = 0; k < 3; ++k) {
            const int dx = sgn(maw.x - player.x), dy = sgn(maw.y - player.y);
            if (dx == 0 && dy == 0) break;
            const int nx = player.x + dx, ny = player.y + dy;
            if (!level.inside(nx, ny) || !level.at(nx, ny).walkable()) break;
            if (mawBlocks(nx, ny) || enemyAt(nx, ny) != nullptr) break;
            player.x = nx;
            player.y = ny;
        }
        hurtPlayer(applyPlayerArmor(4), "Всасывание Абиссального Червя");
        return;
    }
    if (maw.cds[3] <= 0 && d <= 12) {
        maw.cds[3] = rng.range(9, 13);
        player.blind = std::max(player.blind, 3);
        addLog("Червь выбрасывает облако ила: обзор сужен (3 хода).", pal::Amber);
        addRing(player.x + 0.5f, player.y + 0.5f, pal::TextDim, 2.6f, 0.7f);
        addSmokeBurst(player.x + 0.5f, player.y + 0.5f, rgba(52, 45, 36), rgba(126, 106, 84), 22, 2.6f, 0.9f, 1.0f,
                      1.1f);
        addWave(player.x + 0.5f, player.y + 0.5f, pal::TextDim, 3.2f, 0.78f);
        addVortex(player.x + 0.5f, player.y + 0.5f, rgba(120, 104, 84), 2.4f, 0.75f, 5.0f);
        addSparks(player.x + 0.5f, player.y + 0.5f, pal::TextDim, 12, 1.2f);
        addScreenFlash(rgba(110, 95, 75, 78), 0.18f);
        shakeTime = std::max(shakeTime, 0.2f);
        lockControl(0.4f);
        return;
    }
    if (maw.cds[4] <= 0) {
        maw.cds[4] = rng.range(18, 26);
        addLog("ЗОВ БЕЗДНЫ! Рёв червя собирает стаи зубаток!", pal::Magenta);
        ++mawHowlEvents;
        addRing(maw.x + 0.5f, maw.y + 0.5f, pal::Magenta, 4.6f, 0.9f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Magenta, 6.5f, 1.15f);
        addWave(maw.x + 0.5f, maw.y + 0.5f, pal::Violet, 4.5f, 0.95f);
        addWave(player.x + 0.5f, player.y + 0.5f, pal::Magenta, 3.2f, 0.85f);
        addRune(maw.x + 0.5f, maw.y + 0.5f, pal::Magenta, 4.0f, 1.0f, -1.5f);
        addSmokeBurst(maw.x + 0.5f, maw.y + 0.5f, rgba(70, 40, 100), pal::Magenta, 12, 3.0f, 0.9f, 0.8f, 1.0f);
        addSparks(maw.x + 0.5f, maw.y + 0.5f, pal::Magenta, 30, 2.4f);
        addScreenFlash(rgba(180, 85, 255, 82), 0.2f);
        shakeTime = std::max(shakeTime, 0.5f);
        lockControl(0.55f);
        // A school answers the call around the diver.
        int summoned = 0;
        const int summons = rng.range(12, 18);
        for (int t = 0; t < 140 && summoned < summons; ++t) {
            const int nx = player.x + rng.range(-5, 5), ny = player.y + rng.range(-5, 5);
            if (cheb(nx, ny, player.x, player.y) < 2) continue;
            if (!level.inside(nx, ny) || !level.at(nx, ny).walkable()) continue;
            if (level.at(nx, ny).type == TileType::Acid) continue;
            if (mawBlocks(nx, ny) || enemyAt(nx, ny) != nullptr) continue;
            addRune(nx + 0.5f, ny + 0.5f, pal::Magenta, 0.9f, 0.6f, 3.0f);
            addSparks(nx + 0.5f, ny + 0.5f, pal::Magenta, 8, 1.4f);
            spawnEnemy(E_MINNOW, nx, ny, false, false, false, true);
            ++summoned;
        }
        return;
    }

    // Default: slow crawl toward the diver; the leading edge must be clear and
    // the body never slides into the shelter.
    const int dx = sgn(player.x - maw.x), dy = sgn(player.y - maw.y);
    if (!rng.chance(0.65f) || (dx == 0 && dy == 0)) return;
    auto leadingClear = [&](int sx, int sy) {
        const int nx = maw.x + sx, ny = maw.y + sy;
        if (!level.inside(nx, ny)) return false;
        if (shelteredAt(level.originX + nx, level.originY + ny)) return false;
        if (sx != 0) {
            const int edge = nx + (sx > 0 ? 4 : -3);
            for (int ty = maw.y - 3; ty <= maw.y + 4; ++ty) {
                if (!level.inside(edge, ty) || !level.at(edge, ty).walkable()) return false;
                if (edge == player.x && ty == player.y) return false;
                const Enemy* o = enemyAt(edge, ty);
                if (o && o != &maw) return false;
            }
        }
        if (sy != 0) {
            const int edge = ny + (sy > 0 ? 4 : -3);
            for (int tx = maw.x - 3; tx <= maw.x + 4; ++tx) {
                if (!level.inside(tx, edge) || !level.at(tx, edge).walkable()) return false;
                if (tx == player.x && edge == player.y) return false;
                const Enemy* o = enemyAt(tx, edge);
                if (o && o != &maw) return false;
            }
        }
        return true;
    };
    if (std::abs(player.x - maw.x) >= std::abs(player.y - maw.y)) {
        if (dx != 0 && leadingClear(dx, 0)) {
            maw.x += dx;
            maw.worldX += dx;
        } else if (dy != 0 && leadingClear(0, dy)) {
            maw.y += dy;
            maw.worldY += dy;
        }
    } else {
        if (dy != 0 && leadingClear(0, dy)) {
            maw.y += dy;
            maw.worldY += dy;
        } else if (dx != 0 && leadingClear(dx, 0)) {
            maw.x += dx;
            maw.worldX += dx;
        }
    }
}

void Game::enemyAct(int idx, const std::vector<int>& dist) {
    Enemy& e = enemies[static_cast<size_t>(idx)];
    if (e.hp <= 0 || e.disguised) return;
    if (e.type == E_ABYSSMAW) {
        enemyActMaw(idx);
        return;
    }
    if (e.specialCd > 0) --e.specialCd;
    int d = cheb(e.x, e.y, player.x, player.y);

    if (e.ai == AI::Passive) {
        if (rng.chance(0.35f)) enemyWander(idx);
        return;
    }
    const int stealthPenalty = player.stealthTurns > 0 ? 4 : 0;
    if (e.ai == AI::Skittish) {
        int range = std::max(1, e.aggro + effectiveAggro() - stealthPenalty);
        if (!e.aggroed) {
            if (d <= range + 1) e.aggroed = true;
            else {
                if (rng.chance(0.3f)) enemyWander(idx);
                return;
            }
        }
        if (d <= range + 2) {
            if (enemyMoveAway(idx, dist)) return;
            if (d <= 1) enemyAttackMelee(idx);
            return;
        }
        e.aggroed = false;
        if (rng.chance(0.3f)) enemyWander(idx);
        return;
    }

    if (!e.aggroed) {
        int activation = e.aggro + effectiveAggro() - stealthPenalty;
        if (e.ai == AI::Ambusher) activation = 3 + std::max(0, effectiveAggro()) - stealthPenalty;
        if (activation < 1) activation = 1;
        bool los = hasLineOfSight(e.x, e.y, player.x, player.y);
        bool triggers = (e.ai == AI::Ambusher) ? (d <= activation) : (d <= activation && (los || d <= 2));
        if (!triggers) {
            if (rng.chance(0.2f)) enemyWander(idx);
            return;
        }
        e.aggroed = true;
        if (e.boss) addLog(fmt("%s пробуждается!", e.name.c_str()), pal::Amber);
    }

    if (tryUseSpecial(idx, dist)) return;

    if (e.ai == AI::Ranged) {
        bool los = hasLineOfSight(e.x, e.y, player.x, player.y);
        if (d <= 1) {
            if (enemyMoveAway(idx, dist)) return;
            enemyAttackMelee(idx);
            return;
        }
        if (los && d <= e.range + 1) {
            int raw = e.dmg - (e.boss ? 1 : 3);
            if (raw < 1) raw = 1;
            bool drain = e.special == Special::EnergyDrain;
            int drainAmt = (e.type == E_RAY ? 2 : 1);
            enemyRangedAttack(idx, raw, drain, drainAmt);
            return;
        }
        enemyMoveToward(idx, dist);
        return;
    }

    if (d <= 1) {
        enemyAttackMelee(idx);
        return;
    }
    enemyMoveToward(idx, dist);
}

void Game::eruptVents() {
    const int dmg = ventDamage();
    for (int y = 0; y < level.h; ++y) {
        for (int x = 0; x < level.w; ++x) {
            const Tile& t = level.at(x, y);
            if (t.type != TileType::Vent) continue;
            const bool playerNear = cheb(player.x, player.y, x, y) <= 1;
            // Only vents the player can currently perceive erupt visibly, so
            // eruptions far away in the fog never leak kills or loot into the UI.
            const bool local = t.visible() || playerNear;
            if (local) {
                addRing(x + 0.5f, y + 0.5f, pal::Orange, 1.8f, 0.5f);
                addSparks(x + 0.5f, y + 0.5f, pal::Amber, 10, 1.5f);
                for (size_t i = 0; i < enemies.size(); ++i) {
                    Enemy& e = enemies[i];
                    if (e.hp <= 0 || cheb(e.x, e.y, x, y) > 1) continue;
                    if (e.type == E_ABYSSMAW) continue;  // the apex predator shrugs off vent blasts
                    if (e.disguised) revealEnemy(e, "Термальное жерло срывает маскировку:");
                    e.hp -= dmg;
                    e.aggroed = true;
                    e.hitFlash = 0.2f;
                    addFloat(e.x + 0.5f, e.y + 0.16f, fmt("-%d", dmg), pal::Orange, 17.0f);
                    if (e.hp <= 0) killEnemy(static_cast<int>(i));
                }
            }
            if (playerNear) {
                hurtPlayer(applyPlayerArmor(dmg), "Выброс термального жерла");
                if (player.hp <= 0) return;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Lava Reefs
// ---------------------------------------------------------------------------

int Game::lavaRowFront(int y) const {
    const float yy = static_cast<float>(y);
    const float phase = static_cast<float>(lavaFront) * 0.41f;
    float wave = std::sin(yy * 0.26f + phase) * 2.6f + std::sin(yy * 0.61f - phase * 1.45f) * 1.4f +
                 std::sin(yy * 0.11f + phase * 0.55f) * 1.8f;
    // One broad moving tongue makes the edge look like a creeping flow, not a ruler line.
    const float tongueY = static_cast<float>(level.h) * (0.5f + 0.26f * std::sin(phase * 0.7f + 1.1f));
    const float d = (yy - tongueY) / 5.0f;
    wave += 2.2f * std::exp(-d * d);
    int off = static_cast<int>(std::lround(wave));
    return clampInt(lavaFront + off, 2, std::max(2, level.w - 2));
}

void Game::refreshLavaFront() {
    if (level.w <= 0) return;
    for (int y = 1; y < level.h - 1; ++y) {
        const int edge = lavaRowFront(y);
        for (int x = 1; x < edge; ++x) {
            Tile& t = level.at(x, y);
            if (t.type == TileType::Lava) continue;
            if (t.type == TileType::Floor || t.type == TileType::Water || t.type == TileType::Acid) {
                t.type = TileType::Lava;
                t.obj = ObjType::None;
                t.amount = lavaFront - (edge - 1 - x);
                t.variant = static_cast<uint8_t>((x * 73 + y * 151 + x * y * 11) & 3);
            }
        }
    }
}

void Game::advanceLava() {
    if (lavaFront >= level.w - 1) return;
    ++lavaFront;
    refreshLavaFront();
}

void Game::extendLavaIfNeeded() {
    if (!isLava()) return;
    while (player.x > level.w - 40) {
        extendLavaReefsLevel(level, rng, 40);
        dbgLog(DebugLevel::Trace, "lava: extended level to %dx%d", level.w, level.h);
    }
}

void Game::updateLavaTurn() {
    if (!isLava()) return;
    extendLavaIfNeeded();
    if (lavaCountdown > 0) --lavaCountdown;
    if (lavaCountdown <= 0) {
        advanceLava();
        // At maximum speed the front occasionally surges an extra column.
        if (lavaAdvancePeriod() == 1 && (turnsTaken % 4 == 0)) advanceLava();
        lavaCountdown = lavaAdvancePeriod();
    }
    if (level.at(player.x, player.y).type == TileType::Lava) {
        hurtPlayer(applyPlayerArmor(lavaDamage()), "Лава");
    }
    if (profile) profile->lavaBest = std::max(profile->lavaBest, turnsTaken);
}

void Game::spawnLavaEnemies() {
    if (enemies.size() >= 18) return;
    const int pool[] = {E_MINNOW, E_LURKFIN, E_PROWLER, E_RAY, E_BORER, E_CTENO, E_SHADE, E_NAUTILOID, E_DRONE};
    const int poolCount = static_cast<int>(sizeof(pool) / sizeof(pool[0]));
    int count = 1 + turnsTaken / 400;
    count = clampInt(count, 1, 3);
    const int xMin = std::min(level.w - 2, player.x + 8);
    const int xMax = std::min(level.w - 2, player.x + 30);
    if (xMin > xMax) return;
    for (int n = 0; n < count && enemies.size() < 18; ++n) {
        for (int tries = 0; tries < 120; ++tries) {
            int x = rng.range(xMin, xMax);
            int y = rng.range(1, level.h - 2);
            Tile& t = level.at(x, y);
            if (t.type != TileType::Floor || t.obj != ObjType::None) continue;
            if (x < lavaFront + 3) continue;
            if (x == player.x && y == player.y) continue;
            if (enemyAt(x, y) != nullptr) continue;
            int id = pool[rng.range(0, poolCount - 1)];
            spawnEnemy(id, x, y, false, false, false, false);
            if (!enemies.empty()) enemies.back().aggroed = true;
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Core Defense
// ---------------------------------------------------------------------------

void Game::damageCore(int amount) {
    if (!isDefense() || amount <= 0 || coreHp <= 0) return;
    int actual = std::min(coreHp, amount);
    coreHp -= actual;
    addFloat(coreX + 0.5f, coreY - 0.1f, fmt("-%d", actual), pal::Red, 18.0f);
    addSparks(coreX + 0.5f, coreY + 0.5f, pal::Red, 6, 1.0f);
    if (coreHp <= 0) {
        addLog("ЯДРО РАЗРУШЕНО. Контракт провален.", pal::Red);
        addRing(coreX + 0.5f, coreY + 0.5f, pal::Red, 3.0f, 0.8f);
    } else {
        addLog(fmt("Ядро под атакой: −%d (осталось %d).", actual, coreHp), pal::Red);
    }
}

void Game::enemyAttackCore(int idx) {
    Enemy& e = enemies[static_cast<size_t>(idx)];
    int raw = e.dmg + rng.range(0, 1);
    if (e.ai == AI::Ranged) raw = std::max(1, raw - 2);
    addSparks(coreX + 0.5f, coreY + 0.5f, e.glow, 5, 1.0f);
    damageCore(raw);
}

void Game::enemyActDefense(int idx, const std::vector<int>& distCore) {
    Enemy& e = enemies[static_cast<size_t>(idx)];
    if (e.hp <= 0) return;
    if (e.specialCd > 0) --e.specialCd;
    int dCore = cheb(e.x, e.y, coreX, coreY);
    int dPlayer = cheb(e.x, e.y, player.x, player.y);
    if (dCore <= 1) {
        enemyAttackCore(idx);
        return;
    }
    if (dPlayer <= 1) {
        enemyAttackMelee(idx);
        return;
    }
    e.aggroed = true;
    if (e.ai == AI::Ranged && hasLineOfSight(e.x, e.y, coreX, coreY) && dCore <= e.range + 1) {
        int raw = std::max(1, e.dmg - 3) + rng.range(0, 1);
        addSparks(coreX + 0.5f, coreY + 0.5f, e.glow, 5, 1.0f);
        damageCore(raw);
        return;
    }
    enemyMoveToward(idx, distCore);
}

void Game::turretsAct() {
    if (!isDefense()) return;
    for (Turret& t : turrets) {
        if (t.cooldown > 0) {
            --t.cooldown;
            continue;
        }
        const auto& defs = turretDefs();
        if (t.type < 0 || t.type >= static_cast<int>(defs.size())) continue;
        const TurretDef& def = defs[static_cast<size_t>(t.type)];
        if (def.splash > 0.0f) {
            std::vector<int> hits;
            for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
                const Enemy& e = enemies[static_cast<size_t>(i)];
                if (e.hp <= 0 || e.disguised) continue;
                int dx = e.x - t.x, dy = e.y - t.y;
                if (dx * dx + dy * dy <= def.range * def.range) hits.push_back(i);
            }
            if (hits.empty()) continue;
            addRing(t.x + 0.5f, t.y + 0.5f, def.color, static_cast<float>(def.range) + 0.3f, 0.4f);
            for (int idx : hits) applyDamageToEnemy(idx, def.damage, false, false, false);
            t.cooldown = def.cooldown;
        } else {
            int target = -1;
            int best = std::numeric_limits<int>::max();
            for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
                const Enemy& e = enemies[static_cast<size_t>(i)];
                if (e.hp <= 0 || e.disguised) continue;
                int d = cheb(t.x, t.y, e.x, e.y);
                if (d > def.range || d >= best) continue;
                if (!hasLineOfSight(t.x, t.y, e.x, e.y)) continue;
                best = d;
                target = i;
            }
            if (target < 0) continue;
            applyDamageToEnemy(target, def.damage, false, true, false);
            addRing(t.x + 0.5f, t.y + 0.5f, def.color, 0.8f, 0.25f);
            t.cooldown = def.cooldown;
        }
    }
}

void Game::spawnDefenseWave() {
    if (!isDefense()) return;
    const int regularCount = std::min(24, 4 + wave);
    const std::vector<int> dist = computeDistances(level, coreX, coreY);
    std::vector<int> candidates;
    auto collect = [&](int minDist, int minCheb) {
        candidates.clear();
        for (int i = 0; i < level.w * level.h; ++i) {
            int x = i % level.w, y = i / level.w;
            if (dist[static_cast<size_t>(i)] >= 1000000000 || dist[static_cast<size_t>(i)] < minDist) continue;
            if (std::max(std::abs(x - coreX), std::abs(y - coreY)) < minCheb) continue;
            const Tile& tile = level.at(x, y);
            if (tile.type != TileType::Floor || tile.obj != ObjType::None) continue;
            if (x == player.x && y == player.y) continue;
            if (enemyAt(x, y) != nullptr) continue;
            candidates.push_back(i);
        }
    };
    collect(10, 11);
    if (candidates.empty()) collect(6, 8);
    if (candidates.empty()) return;
    rng.shuffle(candidates);
    const int pool[] = {E_MINNOW, E_LURKFIN, E_PROWLER, E_RAY, E_BORER, E_CTENO, E_SHADE, E_NAUTILOID, E_DRONE};
    const int poolCount = static_cast<int>(sizeof(pool) / sizeof(pool[0]));
    int spawned = 0;
    while (spawned < regularCount && !candidates.empty() && enemies.size() < 34) {
        int cell = candidates.back();
        candidates.pop_back();
        int x = cell % level.w, y = cell / level.w;
        if (enemyAt(x, y) != nullptr) continue;
        int id = pool[rng.range(0, poolCount - 1)];
        spawnEnemy(id, x, y, false, false, false, false);
        if (!enemies.empty()) enemies.back().aggroed = true;
        ++spawned;
    }
    if (wave % 5 == 0 && !candidates.empty() && enemies.size() < 34) {
        static const int bosses[] = {E_KEEPER, E_CRYPTO, E_MAW};
        int cell = candidates.back();
        candidates.pop_back();
        int x = cell % level.w, y = cell / level.w;
        if (enemyAt(x, y) == nullptr) {
            int id = bosses[rng.range(0, 2)];
            spawnEnemy(id, x, y, false, false, false, false);
            if (!enemies.empty()) enemies.back().aggroed = true;
            addLog(fmt("В волне %d появился %s!", wave, enemyDef(id).name.c_str()), pal::Red);
        }
    }
}

void Game::updateDefenseWaves() {
    if (!isDefense() || coreHp <= 0) return;
    if (waveActive) {
        if (enemies.empty()) {
            waveActive = false;
            wavesCleared = wave;
            if (profile) profile->coreBest = std::max(profile->coreBest, wavesCleared);
            waveTimer = defenseWaveInterval();
            addLog(fmt("Волна %d отбита. Следующая через %d ходов.", wave, waveTimer), pal::Green);
        }
        return;
    }
    if (waveTimer > 0) --waveTimer;
    if (waveTimer <= 0) {
        ++wave;
        spawnDefenseWave();
        waveActive = true;
        addLog(fmt("ВОЛНА %d: фауна идёт на штурм Ядра!", wave), pal::Amber);
        if (wave % 5 == 0) addLog("Волне удалось вывести босса вперёд!", pal::Red);
    }
}

bool Game::canPlaceTurret(int type, int x, int y, std::string* reason) const {
    auto fail = [&](const std::string& s) {
        if (reason) *reason = s;
        return false;
    };
    if (!isDefense()) return fail("Турели доступны только в контракте «Защита Ядра».");
    const auto& defs = turretDefs();
    if (type < 0 || type >= static_cast<int>(defs.size())) return fail("Неизвестный тип турели.");
    if (!level.inside(x, y)) return fail("Клетка вне карты.");
    if (std::max(std::abs(x - coreX), std::abs(y - coreY)) > DEFENSE_TURRET_RADIUS)
        return fail("Турель можно ставить только рядом с Ядром.");
    const Tile& t = level.at(x, y);
    if (t.obj == ObjType::Core) return fail("Клетка Ядра занята.");
    if (t.type != TileType::Floor) return fail("Турель можно ставить только на пол.");
    if (t.obj != ObjType::None) return fail("Клетка занята предметом.");
    if (x == player.x && y == player.y) return fail("Вы стоите на этой клетке.");
    if (enemyAt(x, y) != nullptr) return fail("На клетке находится враг.");
    for (const Turret& turret : turrets) {
        if (turret.x == x && turret.y == y) return fail("Здесь уже стоит турель.");
    }
    const int cost = defs[static_cast<size_t>(type)].cost;
    if (carriedTritium < cost)
        return fail(fmt("Нужно %d трития, в трюме %d.", cost, carriedTritium));
    return true;
}

bool Game::placeTurret(int type, int x, int y, std::string* reason) {
    if (!canPlaceTurret(type, x, y, reason)) return false;
    const TurretDef& def = turretDefs()[static_cast<size_t>(type)];
    carriedTritium -= def.cost;
    turrets.push_back(Turret{type, x, y, 0});
    addLog(fmt("Установлена %s: тритий −%d.", def.name.c_str(), def.cost), pal::CyanBright);
    addFloat(x + 0.5f, y + 0.2f, def.name.c_str(), pal::CyanBright, 14.0f);
    addRing(x + 0.5f, y + 0.5f, def.color, 1.2f, 0.4f);
    return true;
}

void Game::endTurn() {
    if (player.hp <= 0) return;
    ++turn;
    ++turnsTaken;
    if (isAbyssal() && world) {
        const int wx = level.originX + player.x, wy = level.originY + player.y;
        if (world->spotSheltered(wx, wy)) {
            const int rx = wx / ABYSSAL_REGION, ry = wy / ABYSSAL_REGION;
            if (world->isCaveRegion(rx, ry) || world->isArkRegion(rx, ry)) {
                const uint64_t rk = (static_cast<uint64_t>(rx) << 16) | static_cast<uint64_t>(ry);
                if (abyssalVisited_.insert(rk).second) {
                    world->discover(rx, ry);
                    addLog(fmt("Вы внутри: %s. %s", world->landmarkName(rx, ry), world->landmarkHint(rx, ry)),
                           pal::CyanBright);
                }
            }
        }
    }
    const int exertion = oxygenExertion;
    oxygenExertion = 0;

    // Terrain damage and statuses on the player.
    if (level.at(player.x, player.y).type == TileType::Acid) {
        hurtPlayer(acidDamage(), "Кислота разъедает корпус");
        if (player.hp <= 0) return;
    }
    if (isLava()) {
        updateLavaTurn();
        if (player.hp <= 0) return;
    }
    if (player.poison > 0) {
        --player.poison;
        hurtPlayer(1, "Яд");
        if (player.hp <= 0) return;
    }
    if (player.fear > 0) --player.fear;
    if (player.blind > 0) --player.blind;

    // Life support: every turn of the dive spends oxygen; abilities burn extra.
    drainOxygen(oxygenDrainPerTurn() + exertion);
    if (player.hp <= 0) return;

    // Reactor trickle charge and symbiotic regeneration.
    if (++player.energyTick >= 4) {
        player.energyTick = 0;
        if (player.energy < player.maxEnergy) ++player.energy;
    }
    if (player.regenTurns > 0) {
        if (++player.regenCounter >= player.regenTurns) {
            player.regenCounter = 0;
            if (player.hp < player.maxHp) ++player.hp;
        }
    }
    if (player.symbiosisTurns > 0) {
        if (player.hp < player.maxHp) {
            int healed = std::min(player.symbiosisHeal, player.maxHp - player.hp);
            player.hp += healed;
            if (healed > 0) addFloat(player.x + 0.5f, player.y + 0.1f, fmt("+%d", healed), pal::Green, 15.0f);
        }
        --player.symbiosisTurns;
    }
    if (player.sonarCd > 0) --player.sonarCd;
    if (player.shockCd > 0) --player.shockCd;
    if (player.abilityCd > 0) --player.abilityCd;

    // Thermal vents: periodically scorch every creature in the eight cells around them.
    if (ventCountdown > 0) --ventCountdown;
    if (ventCountdown <= 0) {
        ventCountdown = VENT_PERIOD;
        eruptVents();
        if (player.hp <= 0) return;
    }

    revealNearbyMimics();
    if (isDefense()) turretsAct();
    // The abyssal scroll window recenters before anyone acts on stale tiles.
    if (isAbyssal()) {
        const int margin = 24;
        if (player.x < margin || player.y < margin || player.x >= level.w - margin || player.y >= level.h - margin)
            shiftAbyssalWindow();
    }
    std::vector<int> dist =
        isDefense() ? computeDistances(level, coreX, coreY) : computeDistances(level, player.x, player.y);
    size_t initialCount = enemies.size();
    for (size_t i = 0; i < initialCount && player.hp > 0 && (!isDefense() || coreHp > 0); ++i) {
        Enemy& e = enemies[i];
        if (e.hp <= 0 || e.disguised) continue;
        if (e.type != E_ABYSSMAW && level.at(e.x, e.y).type == TileType::Lava) {
            e.hp -= lavaDamage();
            if (e.hp <= 0) {
                if (level.at(e.x, e.y).visible()) killEnemy(static_cast<int>(i));
                else {
                    e.hp = 0;
                    e.countedDead = true;
                }
                continue;
            }
        }
        if (e.type != E_ABYSSMAW && level.at(e.x, e.y).type == TileType::Acid) {
            e.hp -= 2;
            if (e.hp <= 0) {
                killEnemy(static_cast<int>(i));
                continue;
            }
        }
        if (e.stun > 0) {
            --e.stun;
            continue;
        }
        if (e.type != E_ABYSSMAW && e.burn > 0) {
            e.hp -= e.burnDmg;
            --e.burn;
            if (level.at(e.x, e.y).visible()) {
                addFloat(e.x + 0.5f, e.y + 0.16f, fmt("-%d", e.burnDmg), pal::Orange, 15.0f);
            }
            if (e.hp <= 0) {
                if (level.at(e.x, e.y).visible()) killEnemy(static_cast<int>(i));
                else {
                    e.hp = 0;
                    e.countedDead = true;
                }
                continue;
            }
        }
        if (e.type != E_ABYSSMAW && e.poison > 0) {
            e.hp -= e.poisonDmg;
            --e.poison;
            if (e.hp <= 0) {
                killEnemy(static_cast<int>(i));
                continue;
            }
        }
        if (isDefense()) enemyActDefense(static_cast<int>(i), dist);
        else enemyAct(static_cast<int>(i), dist);
    }

    if (player.stealthTurns > 0) {
        --player.stealthTurns;
        if (player.stealthTurns == 0) addLog("Теневой покров рассеивается.", pal::TextDim);
    }
    if (player.shieldTurns > 0) {
        --player.shieldTurns;
        if (player.shieldTurns == 0 && player.shield > 0) {
            player.shield = 0;
            addLog("Гидравлический щит разряжен.", pal::TextDim);
        }
    }
    if (player.hp > 0) addUltCharge(4 + shuttleUltRank() + artifactFx.ultChargePerTurn);
    if (player.sonarTurns > 0) {
        --player.sonarTurns;
        if (player.sonarTurns == 0) {
            for (Tile& t : level.tiles) t.flags &= static_cast<uint8_t>(~TF_SONAR);
        }
    }

    enemies.erase(std::remove_if(enemies.begin(), enemies.end(), [](const Enemy& en) { return en.hp <= 0; }),
                  enemies.end());
    if (isDefense()) {
        updateDefenseWaves();
    } else if (isLava()) {
        if (--lavaSpawnTimer <= 0) {
            spawnLavaEnemies();
            lavaSpawnTimer = std::max(8, 18 - turnsTaken / 150);
        }
    } else if (isAbyssal()) {
        // Echo-navigation: the sonar catches distant landmarks from time to time.
        if (--echoTimer <= 0) {
            sendEcho(false);
            echoTimer = rng.range(25, 40);
        }
    }
    if (isStory()) updateStoryTurn();
    computeFOV();
}

int Game::debugKillAllEnemies() {
    int killed = 0;
    for (size_t i = 0; i < enemies.size(); ++i) {
        Enemy& e = enemies[i];
        if (e.hp <= 0 || e.countedDead) continue;
        killEnemy(static_cast<int>(i));
        ++killed;
    }
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(), [](const Enemy& e) { return e.hp <= 0; }),
                  enemies.end());
    computeFOV();
    return killed;
}

int Game::deathSalvagePercent() const {
    int lvl = profile ? profile->upgrades[static_cast<size_t>(shuttleIdx)][U_SALVAGE] : 0;
    return std::min(80, 20 + 15 * lvl);
}

int Game::countLoreTotal() const {
    if (profile) return loreUnlockedCount(*profile);
    return 0;
}

}  // namespace triton
