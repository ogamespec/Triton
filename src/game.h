#pragma once

#include "abyssal.h"
#include "artifacts.h"
#include "core.h"
#include "data.h"
#include "level.h"
#include "save.h"
#include "sprites.h"

namespace triton {

// Thermal vents in walls erupt every VENT_PERIOD turns; visible vents scorch
// every creature in the eight neighbouring tiles. The first eruption is delayed
// so entering a new sector never starts with a surprise hit.
constexpr int VENT_PERIOD = 5;
constexpr int VENT_FIRST_DELAY = 3;
constexpr int ABYSS_MAX_SECTOR = 999;
constexpr int LAVA_INITIAL_FRONT = 6;
constexpr int LAVA_FIRST_ADVANCE = 10;
constexpr int DEFENSE_CORE_HP = 150;
constexpr int DEFENSE_FIRST_WAVE = 50;
constexpr int DEFENSE_WAVE_INTERVAL = 40;
constexpr int DEFENSE_TURRET_RADIUS = 6;

enum class AimKind : uint8_t { None = 0, Harpoon, Dash, ThermalLance, VoidHarpoon };

struct Enemy {
    int type = 0;
    int x = 0, y = 0;
    int hp = 1, maxHp = 1;
    int dmg = 1, armor = 0, range = 0, aggro = 0;
    AI ai = AI::Chaser;
    Special special = Special::None;
    bool aggroed = false;
    bool disguised = false;
    bool boss = false;
    bool elite = false;
    bool mechanical = false;
    bool countedDead = false;
    int stun = 0;
    int poison = 0;
    int poisonDmg = 1;
    int burn = 0;
    int burnDmg = 0;
    int specialCd = 0;
    int tritiumDrop = 0;
    float hitFlash = 0.0f;
    float phase = 0.0f;
    SpriteId sprite{};
    Color glow = pal::Cyan;
    std::string name;
    std::string defId;
    // --- Gigantic fauna (Abyssal Maw) -------------------------------------
    // Footprint is w×h tiles anchored so that (x, y) sits near its centre:
    // x-3..x+4 by y-3..y+4 for the 8×8 maw. Burrowed giants are intangible.
    int w = 1, h = 1;
    bool burrowed = false;
    int worldX = 0, worldY = 0;   // world-space anchor (Abyssal scrolling window)
    // Lurk timer plus the four emerged abilities: breach, vortex, silt, howl.
    int cds[5] = {0, 0, 0, 0, 0};
    int phaseTurns = 0;           // turns left in the current phase
    int telegraph = 0;            // turns until the telegraphed breach lands
    int homeRegion = -1;          // ark region (rx << 8 | ry) for «зачищен»
};

// Pack hunter rule: a lone fangfish is harmless, a school bites harder.
inline int minnowPackBonus(int allies) { return std::min(3, allies / 3); }

struct PlayerState {
    int x = 0, y = 0;
    int hp = 70, maxHp = 70;
    int energy = 9, maxEnergy = 9;
    int oxygen = OXYGEN_BASE_MAX, maxOxygen = OXYGEN_BASE_MAX;
    int dmg = 7;
    int range = 6;
    int fovBase = 6;
    int sonarRadius = 8;
    int aggroMod = 0;
    int dmgTakenMod = 0;
    int acidResist = 0;
    int regenTurns = 0;
    int regenCounter = 0;
    int consumables[ITEM_COUNT] = {1, 1, 1, 0};  // repair kit, cell, antidote, oxygen canister
    int poison = 0;
    int fear = 0;
    int blind = 0;
    int sonarCd = 0;
    int shockCd = 0;
    int sonarTurns = 0;
    int abilityCd = 0;
    int ultCharge = 0;
    int shield = 0;
    int shieldTurns = 0;
    int stealthTurns = 0;
    int symbiosisTurns = 0;
    int symbiosisHeal = 0;
    int energyTick = 0;
    int lastDx = 0, lastDy = -1;
    float hitFlash = 0.0f;
};

// Attack-effect vocabulary. FloatText, Spark and Ring predate the special
// attack animations; the rest exist so that every fauna ability can express
// itself properly: energy beams and arcs, shock waves, vortices, summoning
// runes, soft smoke/silt puffs, rock debris and blade slashes.
enum class FxKind : int {
    FloatText = 0,
    Spark,
    Ring,
    Beam,
    Arc,
    Wave,
    Vortex,
    Rune,
    Puff,
    Debris,
    Slash
};

struct Effect {
    FxKind kind = FxKind::FloatText;
    float x = 0.0f, y = 0.0f;  // tile coordinates (centre of tile = x, y)
    float x2 = 0.0f, y2 = 0.0f;  // Beam/Arc target in tile coordinates
    float vx = 0.0f, vy = 0.0f;
    float ttl = 0.0f, maxTtl = 1.0f;
    float size = 1.0f;
    float spin = 0.0f;  // Rune/Vortex/Debris angular speed, Slash sweep width
    float seed = 0.0f;  // per-effect phase / Slash angle
    std::string text;
    Color color = pal::White;
    Color color2 = pal::White;
};

struct LogEntry {
    std::string text;
    Color color = pal::Text;
};

struct Turret {
    int type = 0;
    int x = 0, y = 0;
    int cooldown = 0;
};

class Game {
public:
    Profile* profile = nullptr;
    bool inRun = false;
    GameMode mode = GameMode::Campaign;
    int seedValue = 0;
    int shuttleIdx = 0;
    RNG rng;
    Level level;
    PlayerState player;
    std::vector<Enemy> enemies;
    std::vector<Effect> effects;
    // Visual-only random stream: attack animation jitter must not consume the
    // gameplay RNG and shift combat rolls.
    RNG fxRng{0x5EEDF00DULL};
    std::deque<LogEntry> logs;
    // The persistent abyssal map (owned by the App; null in every other mode).
    AbyssalWorld* world = nullptr;
    // Equipment effects of the three ancient artifacts plugged into this
    // shuttle. Recomputed once at the start of every dive.
    ArtifactEffect artifactFx;
    // Artifacts found during the current dive. They only move into the profile
    // collection after a successful extraction; death discards them.
    std::array<bool, ARTIFACT_COUNT> artifactsFound{};
    // Abyssal dives: stable keys of every spawn already created in this dive,
    // so a shifted scroll window never resurrects a dead boss or doubles a
    // shoal, and landmark regions already announced by the log.
    std::unordered_set<uint64_t> abyssalSpawned_;
    std::unordered_set<uint64_t> abyssalVisited_;
    // Incremented when the maw howls; the app layer turns it into audio.
    int mawHowlEvents = 0;

    int sector = 1;
    int turn = 0;
    int carriedTritium = 0;
    int kills = 0;
    int bossKills = 0;
    int loreFoundThisRun = 0;
    int itemsUsed = 0;
    int damageTaken = 0;
    int turnsTaken = 0;
    int sectorsCleared = 0;
    // Turns left until the thermal vents erupt (1 means "at the end of this turn").
    int ventCountdown = VENT_FIRST_DELAY;
    // Extra oxygen spent by the actions of the current turn (abilities).
    int oxygenExertion = 0;

    // Abyssal event state: turns until the next sonar echo, and a flag for the
    // UI after the scroll window recenters (the camera must snap).
    int echoTimer = 0;
    bool windowShifted = false;

    // Lava Reefs.
    int lavaFront = 0;        // columns strictly left of this are lava
    int lavaCountdown = 0;    // turns until the next lava surge
    int lavaSpawnTimer = 0;   // turns until the next fauna spawn

    // Core Defense.
    int coreX = 0, coreY = 0;
    int coreHp = 0, coreMaxHp = 0;
    int wave = 0;             // number of the last spawned wave
    int waveTimer = 0;        // turns until the next wave (while none is active)
    bool waveActive = false;
    int wavesCleared = 0;
    std::vector<Turret> turrets;

    // Requests for the UI layer. The app clears them after opening the corresponding modal.
    bool requestLore = false;
    int targetLoreIndex = -1;
    bool requestFinalChoice = false;

    // --- Story Mode dive (GameMode::Story) ---------------------------------
    // `storyEvent` is the 0-based event index from storyEventDefs(); the
    // `storyOption` carries the briefing choice (approach, address, tide
    // spend...). The remaining fields are runtime state of the event
    // modifier and are reset on every newRun().
    int storyEvent = -1;
    int storyOption = 0;
    int storyProgress = 0;
    int storyTimer = 0;
    int storyCrack = 0;
    int storyQuietTurns = 0;
    int storyNoiseThisTurn = 0;
    int storyPushTimer = 0;
    int storyPushDir = 0;
    int storyPhase = 0;
    int storyShrapnelTimer = 0;
    int storyShrapnelX = -1;
    int storyShrapnelY = -1;
    int storyAux = 0;
    int storyWhaleHp = 0;
    bool storyWhaleKilled = false;
    bool storyCompleted = false;
    bool storyFailed = false;
    bool storyRequestFinish = false;
    bool isStory() const { return mode == GameMode::Story; }
    void storySpawnBeaconMimic();

    bool targeting = false;
    AimKind aimKind = AimKind::None;
    float shakeTime = 0.0f;
    float damageFlash = 0.0f;
    // Brief input lock that lets a heavy special-attack animation finish before
    // the diver acts again. Purely presentational: turn resolution is already
    // over when it is armed, and the UI ignores it when the dive is paused.
    float controlLock = 0.0f;
    // Full-viewport flash for the biggest impacts (laser, shock wave, breach).
    float fxFlash = 0.0f;
    float fxFlashMax = 0.001f;
    Color fxFlashColor = rgba(255, 255, 255, 0);
    bool controlLocked() const { return controlLock > 0.0f; }

    // Debug console cheats. They are not reset by newRun(), so a cheat stays
    // active across sector changes and dives until switched off.
    bool debugInfiniteItems = false;  // consumables are applied but not spent
    bool debugGodMode = false;        // no hull damage and no oxygen drain
    // Removes every enemy currently on the level (debug console `kill`).
    int debugKillAllEnemies();

    void newRun(Profile& prof, int shuttle, uint64_t seed, GameMode newMode = GameMode::Campaign,
                int storyId = -1, int storyOpt = 0);
    void loadSector(int newSector);

    void addLog(const std::string& text, Color color = pal::Text);
    void addFloat(float tx, float ty, const std::string& text, Color color, float size = 18.0f);
    void addSparks(float tx, float ty, Color color, int count = 8, float speed = 1.4f);
    void addRing(float tx, float ty, Color color, float maxRadius = 1.6f, float ttl = 0.45f);
    void addBeam(float x1, float y1, float x2, float y2, Color color, float width = 6.0f, float ttl = 0.32f);
    void addArc(float x1, float y1, float x2, float y2, Color color, float width = 4.0f, float ttl = 0.32f);
    void addWave(float tx, float ty, Color color, float maxRadius = 2.4f, float ttl = 0.55f);
    void addVortex(float tx, float ty, Color color, float radius = 2.0f, float ttl = 0.65f, float spin = 8.0f);
    void addRune(float tx, float ty, Color color, float radius = 1.5f, float ttl = 0.75f, float spin = 2.4f);
    void addPuff(float tx, float ty, Color color, Color highlight, float size, float ttl, float vx, float vy);
    void addSmokeBurst(float tx, float ty, Color color, Color highlight, int count, float spread, float speed,
                       float size, float ttl);
    void addDebris(float tx, float ty, Color color, int count, float speed = 2.2f);
    void addSlash(float tx, float ty, Color color, float radius = 1.0f, float angle = 0.0f, float span = 1.7f,
                  float ttl = 0.28f);
    void addScreenFlash(Color color, float ttl);
    void lockControl(float seconds);
    void update(float dt);

    int effectiveFov() const;
    int effectiveSonarRadius() const;
    int sonarEnergyCost() const;
    int effectiveAggro() const;
    int oxygenPercent() const;
    bool oxygenLow() const;
    int oxygenDrainPerTurn() const;
    const ShuttleDef& currentShuttle() const;
    SpriteId playerSprite() const;
    int shuttleAbilityRank() const;
    int shuttleUltRank() const;
    int ultimateChargeNeed() const { return 100; }
    int abilityEnergyCost() const;
    int abilityCooldownMax() const;
    int ultimateEnergyCost() const;
    int sonarCooldownMax() const;
    int shockCooldownMax() const;
    int aimRange() const;
    bool canDashTo(int x, int y) const;
    float threatLevel() const;
    int abyssCycle() const;
    bool isAbyss() const { return mode == GameMode::Abyss; }
    bool isAbyssal() const { return mode == GameMode::Abyssal; }
    bool isLava() const { return mode == GameMode::LavaReefs; }
    bool isDefense() const { return mode == GameMode::CoreDefense; }
    bool isContract() const { return mode != GameMode::Campaign; }
    bool coreDestroyed() const { return mode == GameMode::CoreDefense && coreHp <= 0; }
    int lavaAdvancePeriod() const;
    int defenseWaveInterval() const;
    int acidDamage() const;
    int ventDamage() const;
    bool bossAlive() const;
    void computeFOV();
    bool hasLineOfSight(int x0, int y0, int x1, int y1) const;
    bool isEnemyVisible(const Enemy& e) const;
    Enemy* enemyAt(int x, int y);
    const Enemy* enemyAt(int x, int y) const;
    bool isFreeForEnemy(int x, int y) const;

    bool tryMove(int dx, int dy);
    bool waitTurn();
    bool beginAim();
    void cancelAim();
    bool signatureAbility();
    bool ultimateAbility();
    bool fireAimedAt(int tx, int ty);
    bool fireHarpoonAt(int tx, int ty);
    bool sonarPulse();
    bool shockBurst();
    bool useItem(int idx);
    // Stock of the item left at the dock for the current shuttle (0 — no dock).
    int dockStock(int idx) const;
    // Pickup cap of the consumable slot: items found in the level are limited,
    // the dock stock is not.
    int consumableCap(int idx) const;
    void interact();
    void endTurn();
    void sendEcho(bool viaSonar);  // abyssal echo-navigation log + map marker
    bool canPlaceTurret(int type, int x, int y, std::string* reason = nullptr) const;
    bool placeTurret(int type, int x, int y, std::string* reason = nullptr);

    int deathSalvagePercent() const;
    int countBossesAlive() const;
    int countLoreTotal() const;

private:
    void spawnEnemy(int enemyId, int x, int y, bool disguised, bool boss, bool elite, bool summoned);
    void applyDamageToEnemy(int idx, int rawDamage, bool ignoreArmor, bool ranged, bool melee,
                            const char* verb = nullptr, Color logColor = Color{0, 0, 0, 0});
    void killEnemy(int idx);
    void hurtPlayer(int damage, const std::string& cause);
    void revealEnemy(Enemy& e, const std::string& why);
    void revealNearbyMimics();
    void eruptVents();
    void loadAbyssalDive();
    void shiftAbyssalWindow();
    void spawnAbyssalSpawns(const std::vector<AbyssalSpawn>& spawns, int landingLx, int landingLy);
    void enemyActMaw(int idx);
    bool mawPlacementSafe(int x, int y) const;
    bool relocateMaw(Enemy& maw);
    void laserSteamAlong(float x1, float y1, float x2, float y2);
    bool mawBlocks(int x, int y) const;
    int minnowAllies(int idx) const;
    void enemyAct(int idx, const std::vector<int>& dist);
    void enemyWander(int idx);
    void enemyMoveToward(int idx, const std::vector<int>& dist);
    bool enemyMoveAway(int idx, const std::vector<int>& dist);
    void enemyAttackMelee(int idx);
    bool enemyRangedAttack(int idx, int rawDamage, bool drainEnergy, int drainAmount);
    bool tryUseSpecial(int idx, const std::vector<int>& dist);
    bool stepEnemy(int idx, int nx, int ny);
    bool enemyStepAllowed(int enemyIdx, int nx, int ny) const;
    void pickupAt(int x, int y);
    void resetLevelRuntime();
    void loadLavaLevel();
    void loadDefenseLevel();
    // Story Mode (story_dive.cpp): level setup, turn modifiers and objectives.
    void loadStoryLevel();
    void updateStoryTurn();
    bool storyInteractTile();
    void storyNoise(int amount);
    void storyPushTide();
    void storyShrapnelVolley();
    void storySpawnFrozen();
    void storyFail(const std::string& reason);
    void storyPlaceNodes(int kind, int count, int maxAmount = 1);
    void extendLavaIfNeeded();
    int lavaRowFront(int y) const;
    void refreshLavaFront();
    void advanceLava();
    int lavaDamage() const;
    void updateLavaTurn();
    void spawnLavaEnemies();
    void spawnDefenseWave();
    void updateDefenseWaves();
    void enemyActDefense(int idx, const std::vector<int>& distCore);
    void enemyAttackCore(int idx);
    void damageCore(int amount);
    void turretsAct();
    int applyPlayerArmor(int raw) const;
    int playerMeleeDamage() const;
    int playerRangedDamage() const;
    bool fireDashAt(int tx, int ty);
    bool fireThermalLanceAt(int tx, int ty);
    bool fireVoidHarpoonAt(int tx, int ty);
    void executeSignatureAbility();
    bool executeUltimateAbility();
    void addUltCharge(int amount);
    int applyTritiumBonus(int amount) const;
    void applyShield(int amount, int turns);
    void breakStealth();
    void knockbackEnemy(int idx, int dx, int dy, int steps);
    void applyBurn(int idx, int turns, int damage);
    void drainOxygen(int amount);
};

}  // namespace triton
