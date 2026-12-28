#include "savedrun.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

namespace triton {

namespace {

constexpr char kRunMagic[8] = {'T', 'R', 'I', 'R', 'U', 'N', '0', '1'};
constexpr uint32_t kRunVersion = 2;
constexpr size_t kRunHeaderBytes = 8 + 4 + 4 + 8;
constexpr size_t kMaxRunFileBytes = 64u * 1024u * 1024u;
constexpr uint32_t kMaxStringBytes = 1024u * 1024u;
constexpr uint32_t kMaxThumbnailBytes = 4u * 1024u * 1024u;
constexpr int kMaxLevelSide = 200000;
constexpr int64_t kMaxLevelTiles = 4000000;
constexpr uint32_t kMaxEnemies = 20000;
constexpr uint32_t kMaxLogs = 500;
constexpr uint32_t kMaxTurrets = 2000;
constexpr uint32_t kMaxAbyssalKeys = 1000000;

uint64_t fnv1a64(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

class Writer {
public:
    std::string data;

    void u8(uint8_t v) { data.push_back(static_cast<char>(v)); }
    void u32(uint32_t v) {
        for (int i = 0; i < 4; ++i) u8(static_cast<uint8_t>((v >> (i * 8)) & 0xffu));
    }
    void i32(int v) { u32(static_cast<uint32_t>(static_cast<int32_t>(v))); }
    void u64(uint64_t v) {
        for (int i = 0; i < 8; ++i) u8(static_cast<uint8_t>((v >> (i * 8)) & 0xffu));
    }
    void boolean(bool v) { u8(v ? 1 : 0); }
    void f32(float v) {
        uint32_t bits = 0;
        static_assert(sizeof(bits) == sizeof(v));
        std::memcpy(&bits, &v, sizeof(bits));
        u32(bits);
    }
    void raw(const void* p, size_t n) {
        if (n > 0) data.append(static_cast<const char*>(p), n);
    }
    void str(const std::string& s) {
        u32(static_cast<uint32_t>(s.size()));
        raw(s.data(), s.size());
    }
    void color(Color c) {
        u8(c.r);
        u8(c.g);
        u8(c.b);
        u8(c.a);
    }
};

class Reader {
public:
    Reader(const void* data, size_t size)
        : p_(static_cast<const uint8_t*>(data)), n_(size) {}

    bool ok() const { return ok_; }
    bool finished() const { return ok_ && pos_ == n_; }
    void fail() { ok_ = false; }

    uint8_t u8() {
        if (!ok_ || pos_ >= n_) {
            ok_ = false;
            return 0;
        }
        return p_[pos_++];
    }
    uint32_t u32() {
        if (!ok_ || n_ - pos_ < 4) {
            ok_ = false;
            return 0;
        }
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p_[pos_++]) << (i * 8);
        return v;
    }
    int i32() { return static_cast<int>(static_cast<int32_t>(u32())); }
    uint64_t u64() {
        if (!ok_ || n_ - pos_ < 8) {
            ok_ = false;
            return 0;
        }
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p_[pos_++]) << (i * 8);
        return v;
    }
    bool boolean() {
        const uint8_t v = u8();
        if (v > 1) ok_ = false;
        return v != 0;
    }
    float f32() {
        const uint32_t bits = u32();
        float v = 0.0f;
        static_assert(sizeof(bits) == sizeof(v));
        std::memcpy(&v, &bits, sizeof(v));
        return v;
    }
    bool raw(void* dst, size_t n) {
        if (!ok_ || n > n_ - pos_) {
            ok_ = false;
            return false;
        }
        if (n > 0) std::memcpy(dst, p_ + pos_, n);
        pos_ += n;
        return true;
    }
    bool str(std::string& out) {
        const uint32_t len = u32();
        if (!ok_ || len > kMaxStringBytes || len > n_ - pos_) {
            ok_ = false;
            return false;
        }
        out.assign(reinterpret_cast<const char*>(p_ + pos_), len);
        pos_ += len;
        return true;
    }
    Color color() {
        Color c;
        c.r = u8();
        c.g = u8();
        c.b = u8();
        c.a = u8();
        return c;
    }

private:
    const uint8_t* p_ = nullptr;
    size_t n_ = 0;
    size_t pos_ = 0;
    bool ok_ = true;
};

void writeLevel(Writer& w, const Level& l) {
    w.i32(l.w);
    w.i32(l.h);
    w.i32(l.originX);
    w.i32(l.originY);
    w.i32(l.sector);
    w.i32(l.biomeId);
    w.i32(l.modifierId);
    w.u32(l.seed);
    w.boolean(l.finalSector);
    w.str(l.name);
    w.i32(l.startX);
    w.i32(l.startY);
    w.i32(l.exitX);
    w.i32(l.exitY);
    w.u32(static_cast<uint32_t>(l.tiles.size()));
    for (const Tile& t : l.tiles) {
        w.u8(static_cast<uint8_t>(t.type));
        w.u8(static_cast<uint8_t>(t.obj));
        w.u8(t.variant);
        w.u8(t.flags);
        w.i32(t.amount);
    }
    w.u32(static_cast<uint32_t>(l.rooms.size()));
    for (const Room& room : l.rooms) {
        w.i32(room.x);
        w.i32(room.y);
        w.i32(room.w);
        w.i32(room.h);
    }
}

void readLevel(Reader& r, Level& l) {
    l.w = r.i32();
    l.h = r.i32();
    l.originX = r.i32();
    l.originY = r.i32();
    l.sector = r.i32();
    l.biomeId = r.i32();
    l.modifierId = r.i32();
    l.seed = r.u32();
    l.finalSector = r.boolean();
    r.str(l.name);
    l.startX = r.i32();
    l.startY = r.i32();
    l.exitX = r.i32();
    l.exitY = r.i32();
    if (!r.ok() || l.w <= 0 || l.h <= 0 || l.w > kMaxLevelSide || l.h > kMaxLevelSide) {
        r.fail();
        return;
    }
    const int64_t count = static_cast<int64_t>(l.w) * static_cast<int64_t>(l.h);
    if (count <= 0 || count > kMaxLevelTiles) {
        r.fail();
        return;
    }
    const uint32_t tileCount = r.u32();
    if (!r.ok() || tileCount != static_cast<uint32_t>(count)) {
        r.fail();
        return;
    }
    l.tiles.resize(static_cast<size_t>(count));
    for (Tile& t : l.tiles) {
        t.type = static_cast<TileType>(r.u8());
        t.obj = static_cast<ObjType>(r.u8());
        t.variant = r.u8();
        t.flags = r.u8();
        t.amount = r.i32();
    }
    const uint32_t roomCount = r.u32();
    if (!r.ok() || roomCount > tileCount || roomCount > kMaxLevelTiles) {
        r.fail();
        return;
    }
    l.rooms.resize(roomCount);
    for (Room& room : l.rooms) {
        room.x = r.i32();
        room.y = r.i32();
        room.w = r.i32();
        room.h = r.i32();
    }
}

void writePlayer(Writer& w, const PlayerState& p) {
    w.i32(p.x);
    w.i32(p.y);
    w.i32(p.hp);
    w.i32(p.maxHp);
    w.i32(p.energy);
    w.i32(p.maxEnergy);
    w.i32(p.oxygen);
    w.i32(p.maxOxygen);
    w.i32(p.dmg);
    w.i32(p.range);
    w.i32(p.fovBase);
    w.i32(p.sonarRadius);
    w.i32(p.aggroMod);
    w.i32(p.dmgTakenMod);
    w.i32(p.acidResist);
    w.i32(p.regenTurns);
    w.i32(p.regenCounter);
    for (int value : p.consumables) w.i32(value);
    w.i32(p.poison);
    w.i32(p.fear);
    w.i32(p.blind);
    w.i32(p.sonarCd);
    w.i32(p.shockCd);
    w.i32(p.sonarTurns);
    w.i32(p.abilityCd);
    w.i32(p.ultCharge);
    w.i32(p.shield);
    w.i32(p.shieldTurns);
    w.i32(p.stealthTurns);
    w.i32(p.symbiosisTurns);
    w.i32(p.symbiosisHeal);
    w.i32(p.energyTick);
    w.i32(p.lastDx);
    w.i32(p.lastDy);
    // Hit flashes are purely presentational and start dark after loading.
    w.f32(0.0f);
}

void readPlayer(Reader& r, PlayerState& p) {
    p.x = r.i32();
    p.y = r.i32();
    p.hp = r.i32();
    p.maxHp = r.i32();
    p.energy = r.i32();
    p.maxEnergy = r.i32();
    p.oxygen = r.i32();
    p.maxOxygen = r.i32();
    p.dmg = r.i32();
    p.range = r.i32();
    p.fovBase = r.i32();
    p.sonarRadius = r.i32();
    p.aggroMod = r.i32();
    p.dmgTakenMod = r.i32();
    p.acidResist = r.i32();
    p.regenTurns = r.i32();
    p.regenCounter = r.i32();
    for (int& value : p.consumables) value = r.i32();
    p.poison = r.i32();
    p.fear = r.i32();
    p.blind = r.i32();
    p.sonarCd = r.i32();
    p.shockCd = r.i32();
    p.sonarTurns = r.i32();
    p.abilityCd = r.i32();
    p.ultCharge = r.i32();
    p.shield = r.i32();
    p.shieldTurns = r.i32();
    p.stealthTurns = r.i32();
    p.symbiosisTurns = r.i32();
    p.symbiosisHeal = r.i32();
    p.energyTick = r.i32();
    p.lastDx = r.i32();
    p.lastDy = r.i32();
    p.hitFlash = r.f32();
}

void writeEnemy(Writer& w, const Enemy& e) {
    w.i32(e.type);
    w.i32(e.x);
    w.i32(e.y);
    w.i32(e.hp);
    w.i32(e.maxHp);
    w.i32(e.dmg);
    w.i32(e.armor);
    w.i32(e.range);
    w.i32(e.aggro);
    w.u8(static_cast<uint8_t>(e.ai));
    w.u8(static_cast<uint8_t>(e.special));
    w.boolean(e.aggroed);
    w.boolean(e.disguised);
    w.boolean(e.boss);
    w.boolean(e.elite);
    w.boolean(e.mechanical);
    w.boolean(e.countedDead);
    w.i32(e.stun);
    w.i32(e.poison);
    w.i32(e.poisonDmg);
    w.i32(e.burn);
    w.i32(e.burnDmg);
    w.i32(e.specialCd);
    w.i32(e.tritiumDrop);
    w.f32(0.0f);  // hitFlash: presentational only
    w.f32(e.phase);
    w.i32(static_cast<int>(e.sprite));
    w.color(e.glow);
    w.str(e.name);
    w.str(e.defId);
    w.i32(e.w);
    w.i32(e.h);
    w.boolean(e.burrowed);
    w.i32(e.worldX);
    w.i32(e.worldY);
    for (int value : e.cds) w.i32(value);
    w.i32(e.phaseTurns);
    w.i32(e.telegraph);
    w.i32(e.homeRegion);
}

void readEnemy(Reader& r, Enemy& e) {
    e.type = r.i32();
    e.x = r.i32();
    e.y = r.i32();
    e.hp = r.i32();
    e.maxHp = r.i32();
    e.dmg = r.i32();
    e.armor = r.i32();
    e.range = r.i32();
    e.aggro = r.i32();
    e.ai = static_cast<AI>(r.u8());
    e.special = static_cast<Special>(r.u8());
    e.aggroed = r.boolean();
    e.disguised = r.boolean();
    e.boss = r.boolean();
    e.elite = r.boolean();
    e.mechanical = r.boolean();
    e.countedDead = r.boolean();
    e.stun = r.i32();
    e.poison = r.i32();
    e.poisonDmg = r.i32();
    e.burn = r.i32();
    e.burnDmg = r.i32();
    e.specialCd = r.i32();
    e.tritiumDrop = r.i32();
    e.hitFlash = r.f32();
    e.phase = r.f32();
    e.sprite = static_cast<SpriteId>(r.i32());
    e.glow = r.color();
    r.str(e.name);
    r.str(e.defId);
    e.w = r.i32();
    e.h = r.i32();
    e.burrowed = r.boolean();
    e.worldX = r.i32();
    e.worldY = r.i32();
    for (int& value : e.cds) value = r.i32();
    e.phaseTurns = r.i32();
    e.telegraph = r.i32();
    e.homeRegion = r.i32();
}

void writeArtifactFx(Writer& w, const ArtifactEffect& fx) {
    w.i32(fx.maxHp);
    w.i32(fx.maxEnergy);
    w.i32(fx.maxOxygen);
    w.i32(fx.damage);
    w.i32(fx.meleeDamage);
    w.i32(fx.rangedDamage);
    w.i32(fx.armor);
    w.i32(fx.acidResist);
    w.i32(fx.fov);
    w.i32(fx.sonarRadius);
    w.i32(fx.harpoonRange);
    w.i32(fx.sonarCostDelta);
    w.i32(fx.sonarCooldownDelta);
    w.i32(fx.shockDamage);
    w.i32(fx.shockCooldownDelta);
    w.i32(fx.abilityPower);
    w.i32(fx.abilityCostDelta);
    w.i32(fx.abilityCooldownDelta);
    w.i32(fx.ultimatePower);
    w.i32(fx.ultimateRadius);
    w.i32(fx.ultimateCostDelta);
    w.i32(fx.ultChargePerTurn);
    w.i32(fx.ultChargeOnKill);
    w.i32(fx.ultChargeStart);
    w.i32(fx.startShield);
    w.i32(fx.startShieldTurns);
    w.i32(fx.regenEvery);
    w.i32(fx.stealthBonus);
    w.i32(fx.shieldPower);
    w.i32(fx.oxygenRefillBonus);
    w.f32(fx.critChance);
    w.f32(fx.itemDropChance);
    w.f32(fx.tritiumGainPct);
}

void readArtifactFx(Reader& r, ArtifactEffect& fx) {
    fx.maxHp = r.i32();
    fx.maxEnergy = r.i32();
    fx.maxOxygen = r.i32();
    fx.damage = r.i32();
    fx.meleeDamage = r.i32();
    fx.rangedDamage = r.i32();
    fx.armor = r.i32();
    fx.acidResist = r.i32();
    fx.fov = r.i32();
    fx.sonarRadius = r.i32();
    fx.harpoonRange = r.i32();
    fx.sonarCostDelta = r.i32();
    fx.sonarCooldownDelta = r.i32();
    fx.shockDamage = r.i32();
    fx.shockCooldownDelta = r.i32();
    fx.abilityPower = r.i32();
    fx.abilityCostDelta = r.i32();
    fx.abilityCooldownDelta = r.i32();
    fx.ultimatePower = r.i32();
    fx.ultimateRadius = r.i32();
    fx.ultimateCostDelta = r.i32();
    fx.ultChargePerTurn = r.i32();
    fx.ultChargeOnKill = r.i32();
    fx.ultChargeStart = r.i32();
    fx.startShield = r.i32();
    fx.startShieldTurns = r.i32();
    fx.regenEvery = r.i32();
    fx.stealthBonus = r.i32();
    fx.shieldPower = r.i32();
    fx.oxygenRefillBonus = r.i32();
    fx.critChance = r.f32();
    fx.itemDropChance = r.f32();
    fx.tritiumGainPct = r.f32();
}

void writeKeySet(Writer& w, const std::unordered_set<uint64_t>& keys) {
    std::vector<uint64_t> sorted(keys.begin(), keys.end());
    std::sort(sorted.begin(), sorted.end());
    w.u32(static_cast<uint32_t>(sorted.size()));
    for (uint64_t key : sorted) w.u64(key);
}

void readKeySet(Reader& r, std::unordered_set<uint64_t>& keys) {
    const uint32_t count = r.u32();
    if (!r.ok() || count > kMaxAbyssalKeys) {
        r.fail();
        return;
    }
    keys.clear();
    keys.reserve(count);
    for (uint32_t i = 0; i < count && r.ok(); ++i) keys.insert(r.u64());
}

void writeGameState(Writer& w, const Game& g) {
    w.boolean(g.inRun);
    w.i32(static_cast<int>(g.mode));
    w.i32(g.seedValue);
    w.i32(g.shuttleIdx);
    w.u64(g.rng.state());
    w.u64(g.fxRng.state());
    writeLevel(w, g.level);
    writePlayer(w, g.player);
    w.u32(static_cast<uint32_t>(g.enemies.size()));
    for (const Enemy& e : g.enemies) writeEnemy(w, e);
    w.u32(static_cast<uint32_t>(g.logs.size()));
    for (const LogEntry& log : g.logs) {
        w.str(log.text);
        w.color(log.color);
    }
    writeArtifactFx(w, g.artifactFx);
    for (bool found : g.artifactsFound) w.boolean(found);
    writeKeySet(w, g.abyssalSpawned_);
    writeKeySet(w, g.abyssalVisited_);
    w.u64(g.world ? g.world->seed() : 0);
    w.i32(g.mawHowlEvents);
    w.i32(g.sector);
    w.i32(g.turn);
    w.i32(g.carriedTritium);
    w.i32(g.kills);
    w.i32(g.bossKills);
    w.i32(g.loreFoundThisRun);
    w.i32(g.itemsUsed);
    w.i32(g.damageTaken);
    w.i32(g.turnsTaken);
    w.i32(g.sectorsCleared);
    w.i32(g.ventCountdown);
    w.i32(g.oxygenExertion);
    w.i32(g.echoTimer);
    // Window shifts and attack animations only affect the current frame.
    w.boolean(false);
    w.i32(g.lavaFront);
    w.i32(g.lavaCountdown);
    w.i32(g.lavaSpawnTimer);
    w.i32(g.coreX);
    w.i32(g.coreY);
    w.i32(g.coreHp);
    w.i32(g.coreMaxHp);
    w.i32(g.wave);
    w.i32(g.waveTimer);
    w.boolean(g.waveActive);
    w.i32(g.wavesCleared);
    w.u32(static_cast<uint32_t>(g.turrets.size()));
    for (const Turret& turret : g.turrets) {
        w.i32(turret.type);
        w.i32(turret.x);
        w.i32(turret.y);
        w.i32(turret.cooldown);
    }
    w.boolean(g.debugInfiniteItems);
    w.boolean(g.debugGodMode);
    // Story Mode dive (GameMode::Story): event id, briefing option and event
    // modifier runtime. Written for every mode so the layout has no variants.
    w.i32(g.storyEvent);
    w.i32(g.storyOption);
    w.i32(g.storyProgress);
    w.i32(g.storyTimer);
    w.i32(g.storyCrack);
    w.i32(g.storyQuietTurns);
    w.i32(g.storyNoiseThisTurn);
    w.i32(g.storyPushTimer);
    w.i32(g.storyPushDir);
    w.i32(g.storyPhase);
    w.i32(g.storyShrapnelTimer);
    w.i32(g.storyShrapnelX);
    w.i32(g.storyShrapnelY);
    w.i32(g.storyAux);
    w.i32(g.storyWhaleHp);
    w.boolean(g.storyWhaleKilled);
    w.boolean(g.storyCompleted);
    w.boolean(g.storyFailed);
    w.boolean(g.storyRequestFinish);
}

bool readGameState(Reader& r, Game& g, uint64_t& worldSeed) {
    g.inRun = r.boolean();
    g.mode = static_cast<GameMode>(r.i32());
    g.seedValue = r.i32();
    g.shuttleIdx = r.i32();
    const uint64_t rngState = r.u64();
    const uint64_t fxRngState = r.u64();
    if (!r.ok() || rngState == 0 || fxRngState == 0) return false;
    g.rng.setState(rngState);
    g.fxRng.setState(fxRngState);
    readLevel(r, g.level);
    if (!r.ok()) return false;
    readPlayer(r, g.player);
    if (!r.ok()) return false;
    const uint32_t enemyCount = r.u32();
    if (!r.ok() || enemyCount > kMaxEnemies) return false;
    g.enemies.resize(enemyCount);
    for (Enemy& e : g.enemies) readEnemy(r, e);
    if (!r.ok()) return false;
    const uint32_t logCount = r.u32();
    if (!r.ok() || logCount > kMaxLogs) return false;
    for (uint32_t i = 0; i < logCount; ++i) {
        LogEntry entry;
        r.str(entry.text);
        entry.color = r.color();
        if (!r.ok()) return false;
        g.logs.push_back(std::move(entry));
    }
    readArtifactFx(r, g.artifactFx);
    for (bool& found : g.artifactsFound) found = r.boolean();
    readKeySet(r, g.abyssalSpawned_);
    readKeySet(r, g.abyssalVisited_);
    if (!r.ok()) return false;
    worldSeed = r.u64();
    g.mawHowlEvents = r.i32();
    g.sector = r.i32();
    g.turn = r.i32();
    g.carriedTritium = r.i32();
    g.kills = r.i32();
    g.bossKills = r.i32();
    g.loreFoundThisRun = r.i32();
    g.itemsUsed = r.i32();
    g.damageTaken = r.i32();
    g.turnsTaken = r.i32();
    g.sectorsCleared = r.i32();
    g.ventCountdown = r.i32();
    g.oxygenExertion = r.i32();
    g.echoTimer = r.i32();
    g.windowShifted = r.boolean();
    g.lavaFront = r.i32();
    g.lavaCountdown = r.i32();
    g.lavaSpawnTimer = r.i32();
    g.coreX = r.i32();
    g.coreY = r.i32();
    g.coreHp = r.i32();
    g.coreMaxHp = r.i32();
    g.wave = r.i32();
    g.waveTimer = r.i32();
    g.waveActive = r.boolean();
    g.wavesCleared = r.i32();
    const uint32_t turretCount = r.u32();
    if (!r.ok() || turretCount > kMaxTurrets) return false;
    g.turrets.resize(turretCount);
    for (Turret& turret : g.turrets) {
        turret.type = r.i32();
        turret.x = r.i32();
        turret.y = r.i32();
        turret.cooldown = r.i32();
    }
    g.debugInfiniteItems = r.boolean();
    g.debugGodMode = r.boolean();
    g.storyEvent = r.i32();
    g.storyOption = r.i32();
    g.storyProgress = r.i32();
    g.storyTimer = r.i32();
    g.storyCrack = r.i32();
    g.storyQuietTurns = r.i32();
    g.storyNoiseThisTurn = r.i32();
    g.storyPushTimer = r.i32();
    g.storyPushDir = r.i32();
    g.storyPhase = r.i32();
    g.storyShrapnelTimer = r.i32();
    g.storyShrapnelX = r.i32();
    g.storyShrapnelY = r.i32();
    g.storyAux = r.i32();
    g.storyWhaleHp = r.i32();
    g.storyWhaleKilled = r.boolean();
    g.storyCompleted = r.boolean();
    g.storyFailed = r.boolean();
    g.storyRequestFinish = r.boolean();
    if (!r.ok()) return false;
    return true;
}

bool validateLoadedGame(const Game& g, uint64_t worldSeed, const AbyssalWorld* world) {
    if (!g.inRun) return false;
    if (static_cast<int>(g.mode) < static_cast<int>(GameMode::Campaign) ||
        static_cast<int>(g.mode) > static_cast<int>(GameMode::Story))
        return false;
    if (g.mode == GameMode::Story && (g.storyEvent < 0 || g.storyEvent >= STORY_EVENT_COUNT)) return false;
    if (g.shuttleIdx < 0 || g.shuttleIdx >= SHUTTLE_COUNT) return false;
    if (g.sector < 1 || g.sector > ABYSS_MAX_SECTOR) return false;
    if (g.rng.state() == 0 || g.fxRng.state() == 0) return false;

    const Level& lv = g.level;
    const int64_t tileCount = static_cast<int64_t>(lv.w) * lv.h;
    if (lv.w <= 0 || lv.h <= 0 || lv.w > kMaxLevelSide || lv.h > kMaxLevelSide) return false;
    if (tileCount <= 0 || tileCount > kMaxLevelTiles) return false;
    if (lv.tiles.size() != static_cast<size_t>(tileCount)) return false;
    if (lv.biomeId < 0 || lv.biomeId > static_cast<int>(biomeDefs().size())) return false;
    if (lv.modifierId < 0 || lv.modifierId >= MOD_COUNT) return false;
    if (lv.rooms.size() > lv.tiles.size()) return false;
    for (const Room& room : lv.rooms) {
        if (room.x < 0 || room.y < 0 || room.w <= 0 || room.h <= 0) return false;
        if (static_cast<int64_t>(room.x) + room.w > lv.w || static_cast<int64_t>(room.y) + room.h > lv.h)
            return false;
    }
    for (const Tile& tile : lv.tiles) {
        if (static_cast<int>(tile.type) < 0 || static_cast<int>(tile.type) > static_cast<int>(TileType::Lava))
            return false;
        if (static_cast<int>(tile.obj) < 0 || static_cast<int>(tile.obj) > static_cast<int>(ObjType::Core))
            return false;
    }

    const PlayerState& p = g.player;
    if (!lv.inside(p.x, p.y)) return false;
    if (p.hp <= 0 || p.maxHp <= 0 || p.hp > p.maxHp) return false;
    if (p.oxygen < 0 || p.maxOxygen <= 0) return false;
    if (p.maxEnergy <= 0 || p.energy < 0) return false;
    if (p.dmg <= 0 || p.range < 0) return false;
    for (int count : p.consumables) {
        if (count < 0 || count > 1000000) return false;
    }
    if (g.carriedTritium < 0 || g.turnsTaken < 0 || g.turn < 0) return false;

    if (g.enemies.size() > kMaxEnemies) return false;
    for (const Enemy& e : g.enemies) {
        if (e.type < 0 || e.type >= E_COUNT) return false;
        if (!lv.inside(e.x, e.y) || e.maxHp <= 0) return false;
        if (static_cast<int>(e.ai) < static_cast<int>(AI::Passive) ||
            static_cast<int>(e.ai) > static_cast<int>(AI::Ranged))
            return false;
        if (static_cast<int>(e.special) < static_cast<int>(Special::None) ||
            static_cast<int>(e.special) > static_cast<int>(Special::Howl))
            return false;
        if (static_cast<int>(e.sprite) < 0 || static_cast<int>(e.sprite) >= static_cast<int>(SpriteId::COUNT))
            return false;
        if (e.w <= 0 || e.h <= 0 || e.w > 32 || e.h > 32) return false;
    }
    for (const Turret& turret : g.turrets) {
        if (turret.type < 0 || turret.type >= static_cast<int>(turretDefs().size())) return false;
        if (!lv.inside(turret.x, turret.y)) return false;
    }
    if (g.logs.size() > kMaxLogs) return false;

    if (g.mode == GameMode::Abyssal) {
        if (world == nullptr || !world->valid()) return false;
        if (worldSeed == 0 || worldSeed != world->seed()) return false;
    }
    return true;
}

bool readEncodedFile(const std::string& path, std::string& file) {
    if (path.empty()) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff end = in.tellg();
    if (end < static_cast<std::streamoff>(kRunHeaderBytes) ||
        end > static_cast<std::streamoff>(kMaxRunFileBytes))
        return false;
    in.seekg(0, std::ios::beg);
    file.resize(static_cast<size_t>(end));
    in.read(file.data(), end);
    return in.good() || in.gcount() == end;
}

bool decodeEnvelope(const std::string& path, std::string& file, const uint8_t*& payload, size_t& payloadSize) {
    if (!readEncodedFile(path, file)) return false;
    if (std::memcmp(file.data(), kRunMagic, sizeof(kRunMagic)) != 0) return false;
    Reader header(file.data() + 8, kRunHeaderBytes - 8);
    const uint32_t version = header.u32();
    const uint32_t storedSize = header.u32();
    const uint64_t storedHash = header.u64();
    if (!header.finished() || version != kRunVersion) return false;
    if (storedSize != file.size() - kRunHeaderBytes) return false;
    payload = reinterpret_cast<const uint8_t*>(file.data() + kRunHeaderBytes);
    payloadSize = storedSize;
    return fnv1a64(payload, payloadSize) == storedHash;
}

void writePreview(Writer& w, const SavedRunPreview& p) {
    w.u64(static_cast<uint64_t>(p.savedAt));
    w.i32(static_cast<int>(p.mode));
    w.i32(p.shuttleIdx);
    w.i32(p.sector);
    w.i32(p.turns);
    w.i32(p.wave);
    w.i32(p.hp);
    w.i32(p.maxHp);
    w.i32(p.oxygenPercent);
    w.i32(p.carried);
    w.i32(p.thumbnailWidth);
    w.i32(p.thumbnailHeight);
    w.u32(static_cast<uint32_t>(p.thumbnail.size()));
    if (!p.thumbnail.empty()) w.raw(p.thumbnail.data(), p.thumbnail.size());
}

bool readPreview(Reader& r, SavedRunPreview& p) {
    SavedRunPreview candidate;
    const uint64_t savedAt = r.u64();
    candidate.savedAt = static_cast<std::time_t>(savedAt);
    candidate.mode = static_cast<GameMode>(r.i32());
    candidate.shuttleIdx = r.i32();
    candidate.sector = r.i32();
    candidate.turns = r.i32();
    candidate.wave = r.i32();
    candidate.hp = r.i32();
    candidate.maxHp = r.i32();
    candidate.oxygenPercent = r.i32();
    candidate.carried = r.i32();
    candidate.thumbnailWidth = r.i32();
    candidate.thumbnailHeight = r.i32();
    const uint32_t thumbnailBytes = r.u32();
    if (!r.ok() || thumbnailBytes > kMaxThumbnailBytes) {
        r.fail();
        return false;
    }
    if (static_cast<int>(candidate.mode) < static_cast<int>(GameMode::Campaign) ||
        static_cast<int>(candidate.mode) > static_cast<int>(GameMode::Story) ||
        candidate.shuttleIdx < 0 || candidate.shuttleIdx >= SHUTTLE_COUNT || candidate.sector < 1 ||
        candidate.turns < 0 || candidate.wave < 0 || candidate.hp <= 0 || candidate.maxHp <= 0 ||
        candidate.hp > candidate.maxHp || candidate.oxygenPercent < 0 || candidate.oxygenPercent > 100 ||
        candidate.carried < 0) {
        r.fail();
        return false;
    }
    if (thumbnailBytes == 0) {
        if (candidate.thumbnailWidth != 0 || candidate.thumbnailHeight != 0) {
            r.fail();
            return false;
        }
    } else {
        if (candidate.thumbnailWidth <= 0 || candidate.thumbnailHeight <= 0 ||
            candidate.thumbnailWidth > 1024 || candidate.thumbnailHeight > 1024) {
            r.fail();
            return false;
        }
        const int64_t pixels = static_cast<int64_t>(candidate.thumbnailWidth) * candidate.thumbnailHeight;
        if (pixels <= 0 || pixels > std::numeric_limits<int32_t>::max() / 4 ||
            static_cast<uint64_t>(pixels) * 4u != thumbnailBytes) {
            r.fail();
            return false;
        }
        candidate.thumbnail.resize(thumbnailBytes);
        if (!r.raw(candidate.thumbnail.data(), thumbnailBytes)) return false;
    }
    if (!r.ok()) return false;
    candidate.valid = true;
    p = std::move(candidate);
    return true;
}

bool writeAtomic(const std::string& path, const std::string& userData) {
    if (path.empty() || userData.empty()) return false;
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(userData.data(), static_cast<std::streamsize>(userData.size()));
        out.flush();
        if (!out) {
            out.close();
            std::remove(temporary.c_str());
            return false;
        }
    }
    if (!SDL_RenamePath(temporary.c_str(), path.c_str())) {
        std::remove(temporary.c_str());
        return false;
    }
    return true;
}

}  // namespace

std::string defaultRunPath() {
    char* pref = SDL_GetPrefPath("Triton", "Triton");
    std::string result;
    if (pref) {
        result = std::string(pref) + "resume.dat";
        SDL_free(pref);
    } else {
        result = "resume.dat";
    }
    return result;
}

SavedRunPreview makeSavedRunPreview(const Game& game) {
    SavedRunPreview preview;
    preview.valid = true;
    preview.mode = game.mode;
    preview.shuttleIdx = game.shuttleIdx;
    preview.sector = std::max(1, game.sector);
    preview.turns = game.turnsTaken;
    preview.wave = game.wave;
    preview.hp = game.player.hp;
    preview.maxHp = game.player.maxHp;
    preview.oxygenPercent = game.oxygenPercent();
    preview.carried = game.carriedTritium;
    return preview;
}

bool saveRunSnapshot(const Game& game, int resumeOverlay, int resumeLoreIndex,
                     const std::vector<uint8_t>& thumbnail, int thumbnailWidth, int thumbnailHeight,
                     const std::string& path) {
    if (path.empty() || !game.inRun || game.level.w <= 0 || game.level.h <= 0) return false;
    if (thumbnail.empty()) {
        thumbnailWidth = 0;
        thumbnailHeight = 0;
    } else {
        if (thumbnailWidth <= 0 || thumbnailHeight <= 0 || thumbnailWidth > 1024 || thumbnailHeight > 1024)
            return false;
        if (thumbnail.size() != static_cast<size_t>(thumbnailWidth) * static_cast<size_t>(thumbnailHeight) * 4u)
            return false;
    }

    SavedRunPreview preview = makeSavedRunPreview(game);
    preview.thumbnailWidth = thumbnailWidth;
    preview.thumbnailHeight = thumbnailHeight;
    preview.thumbnail = thumbnail;
    preview.savedAt = std::time(nullptr);

    Writer payload;
    writePreview(payload, preview);
    payload.i32(resumeOverlay);
    payload.i32(resumeLoreIndex);
    writeGameState(payload, game);
    if (payload.data.size() > kMaxRunFileBytes - kRunHeaderBytes) return false;

    Writer file;
    file.raw(kRunMagic, sizeof(kRunMagic));
    file.u32(kRunVersion);
    file.u32(static_cast<uint32_t>(payload.data.size()));
    file.u64(fnv1a64(payload.data.data(), payload.data.size()));
    file.raw(payload.data.data(), payload.data.size());
    return writeAtomic(path, file.data);
}

bool loadRunPreview(const std::string& path, SavedRunPreview& preview) {
    std::string file;
    const uint8_t* payload = nullptr;
    size_t payloadSize = 0;
    if (!decodeEnvelope(path, file, payload, payloadSize)) return false;
    Reader r(payload, payloadSize);
    SavedRunPreview candidate;
    if (!readPreview(r, candidate)) return false;
    preview = std::move(candidate);
    return true;
}

bool loadRunSnapshot(Game& out, Profile& profile, AbyssalWorld* world, int& resumeOverlay, int& resumeLoreIndex,
                     const std::string& path) {
    std::string file;
    const uint8_t* payload = nullptr;
    size_t payloadSize = 0;
    if (!decodeEnvelope(path, file, payload, payloadSize)) return false;
    Reader r(payload, payloadSize);
    SavedRunPreview preview;
    if (!readPreview(r, preview)) return false;
    const int overlay = r.i32();
    const int loreIndex = r.i32();
    if (!r.ok() || overlay < 0 || overlay > 4) return false;
    if (loreIndex < -1 || loreIndex >= static_cast<int>(loreDefs().size())) return false;

    Game loaded;
    uint64_t worldSeed = 0;
    if (!readGameState(r, loaded, worldSeed)) return false;
    if (!r.finished()) return false;
    if (!validateLoadedGame(loaded, worldSeed, world)) return false;
    if (loaded.mode != preview.mode) return false;

    loaded.profile = &profile;
    loaded.world = loaded.mode == GameMode::Abyssal ? world : nullptr;
    out = std::move(loaded);
    resumeOverlay = overlay;
    resumeLoreIndex = loreIndex;
    return true;
}

bool deleteRunSnapshot(const std::string& path) {
    if (path.empty()) return false;
    std::error_code ec;
    const bool present = std::filesystem::exists(path, ec);
    if (ec) return false;
    if (present) {
        const bool removed = std::filesystem::remove(path, ec);
        if (!removed || ec) return false;
    }
    std::error_code tmpEc;
    std::filesystem::remove(path + ".tmp", tmpEc);
    ec.clear();
    return !std::filesystem::exists(path, ec) && !ec;
}

std::string savedRunStatusLine(const SavedRunPreview& p) {
    switch (p.mode) {
        case GameMode::Abyss:
            return fmt("БЕЗДНА · СЕКТОР %02d · ХОД %d · КИСЛОРОД %d%%", p.sector, p.turns, p.oxygenPercent);
        case GameMode::LavaReefs:
            return fmt("ЛАВОВЫЕ РИФЫ · ХОД %d · КИСЛОРОД %d%%", p.turns, p.oxygenPercent);
        case GameMode::CoreDefense:
            return fmt("ЗАЩИТА ЯДРА · ХОД %d · КИСЛОРОД %d%%", p.turns, p.oxygenPercent);
        case GameMode::Abyssal:
            return fmt("АБИССАЛЬ · ХОД %d · КИСЛОРОД %d%%", p.turns, p.oxygenPercent);
        case GameMode::Story:
            return fmt("ЭКСПЕДИЦИЯ · ХОД %d · КИСЛОРОД %d%%", p.turns, p.oxygenPercent);
        case GameMode::Campaign:
        default:
            return fmt("СЕКТОР %02d · ХОД %d · КИСЛОРОД %d%%", p.sector, p.turns, p.oxygenPercent);
    }
}

}  // namespace triton
