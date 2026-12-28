#pragma once

#include "core.h"

namespace triton {

enum class SpriteId : int;

enum class LayoutKind : uint8_t { Rooms, Caves, Tunnels };
enum class WallStyle : uint8_t { Rock, Volcanic, Ruins, Coral, Crystal, Ship, Core };
enum class GameMode : int { Campaign = 0, Abyss, LavaReefs, CoreDefense, Abyssal, Story };

constexpr int SHUTTLE_COUNT = 5;

// Oxygen is the diver's life-support timer. Every turn of the dive spends
// OXYGEN_DRAIN_PER_TURN units; firing a signature ability or an ultimate costs
// extra OXYGEN_ABILITY_EXERTION. Below OXYGEN_LOW_PERCENT the vision narrows,
// and an empty tank suffocates the hull every turn. Oxygen canisters restore a
// part of the tank, while air pockets offer a few smaller breaths.
constexpr int OXYGEN_BASE_MAX = 100;
constexpr int OXYGEN_DRAIN_PER_TURN = 1;
constexpr int OXYGEN_ABILITY_EXERTION = 2;
constexpr int OXYGEN_LOW_PERCENT = 25;
constexpr int OXYGEN_SUFFOCATION_DAMAGE = 4;
constexpr int OXYGEN_CANISTER_REFILL = 35;
constexpr int OXYGEN_POCKET_REFILL = 20;
constexpr int OXYGEN_POCKET_MIN_CHARGES = 2;
constexpr int OXYGEN_POCKET_MAX_CHARGES = 3;
// Found oxygen canisters go into the fourth consumable slot instead of
// refilling instantly; the module bay holds fewer of them than of the other
// consumables. The dock stock (bought items) is not limited by this.
constexpr int ITEM_PICKUP_CAP = 9;
constexpr int OXYGEN_ITEM_PICKUP_CAP = 3;

// Station condition is a meta-progression timer. Every completed dive wears
// the station down; tritium brought back to the dock can repair it. A low
// condition changes the next dive's starting resources, and an unrepaired
// station at zero ends the whole campaign.
constexpr int STATION_MAX_INTEGRITY = 100;
constexpr int STATION_INITIAL_INTEGRITY = 35;
constexpr int STATION_REPAIR_STEP = 10;
constexpr int STATION_REPAIR_COST = 3;  // tritium per 1% of integrity
constexpr int STATION_WEAR_BASE = 5;
constexpr int STATION_WEAR_DEPTH_CAP = 9;
constexpr int STATION_WEAR_DEATH = 3;
constexpr int STATION_STABLE_MIN = 75;
constexpr int STATION_EMERGENCY_MIN = 50;
constexpr int STATION_CRITICAL_MIN = 25;
constexpr int STATION_STABLE_OXYGEN = 10;
constexpr int STATION_EMERGENCY_OXYGEN = 15;
constexpr int STATION_CRITICAL_OXYGEN = 30;
constexpr int STATION_EMERGENCY_ENERGY = 1;
constexpr int STATION_CRITICAL_ENERGY = 2;

enum class StationTier : uint8_t { Collapsed = 0, Critical, Emergency, Working, Stable };

StationTier stationTier(int integrity);
const char* stationTierName(StationTier tier);
Color stationTierColor(StationTier tier);
int stationWear(int sectorReached, bool died);
int stationMinWear();
int stationOxygenDelta(int integrity);
int stationEnergyDelta(int integrity);

enum ShuttleId : int {
    SH_BATH = 0,
    SH_DRAGONFLY,
    SH_NAUTILUS,
    SH_SYMBIONT,
    SH_GEYSER
};

struct Palette {
    Color floorA, floorB, floorHi;
    Color wallA, wallB, wallHi;
    Color waterA, waterB;
    Color acidA, acidB;
    Color voidA, voidB;
    Color accent, accent2;
};

struct BiomeDef {
    std::string sectorLine;   // "СЕКТОР 01 // БИОСФЕРА"
    std::string chapter;      // "БИОЛЮМИНЕСЦЕНТНАЯ ТЬМА"
    std::string tagline;      // one line shown in hub / loading
    std::string depthLabel;   // "ГЛУБИНА 1 200 М"
    LayoutKind primaryLayout = LayoutKind::Caves;
    LayoutKind altLayout = LayoutKind::Caves;
    float altChance = 0.25f;
    WallStyle wallStyle = WallStyle::Rock;
    Palette palette{};
    std::vector<std::string> nameAdj;
    std::vector<std::string> nameNoun;
    std::vector<int> enemyPool;
    int bossId = -1;
    int eliteId = -1;
    int enemyBase = 9;
    int tritiumNodes = 11;
    float tritiumYield = 1.0f;
    int waterBlobs = 2;
    int acidBlobs = 2;
    int ventSpots = 2;
    int extraTerminals = 0;
    bool finalSector = false;
    std::string enterLog;
};

enum EnemyId : int {
    E_MEDUSA = 0,
    E_CRAB,
    E_MINNOW,
    E_LURKFIN,
    E_PROWLER,
    E_RAY,
    E_BORER,
    E_CTENO,
    E_SHADE,
    E_SCORPION,
    E_NAUTILOID,
    E_KEEPER,
    E_CRYPTO,
    E_MIMIC,
    E_WEAVER,
    E_MAW,
    E_DRONE,
    E_ABYSSMAW,
    E_COUNT
};

enum class AI : uint8_t { Passive, Skittish, Chaser, Ambusher, Ranged };
enum class Special : uint8_t {
    None,
    EnergyDrain,
    WallBreaker,
    Thorns,
    Blind,
    Whisper,
    Summon,
    Blink,
    Disguise,
    Shockwave,
    Breach,   // телеграф-удар из глубины по площади (Абиссальный Червь)
    Vortex,   // гидропоток стягивает игрока к пасти
    Silt,     // облако ила: слепота
    Howl      // зов бездны: призыв стаи зубаток
};

struct EnemyDef {
    std::string id;
    std::string name;
    std::string desc;
    std::string role;
    std::string habitat;
    std::string behavior;
    AI ai = AI::Chaser;
    Special special = Special::None;
    int hp = 10;
    int dmg = 3;
    int armor = 0;
    int range = 0;
    int aggro = 6;
    int tritium = 1;
    SpriteId sprite{};
    Color glow = pal::Cyan;
    bool boss = false;
    bool elite = false;
    bool mechanical = false;
    bool canSwarm = false;
};

struct LoreDef {
    std::string title;
    std::string source;
    std::string text;
};

enum class ShuttleUnlock : uint8_t { Always, Sector, Lore, DivesCompleted, Endings };

struct ShuttleDef {
    std::string name;
    std::string role;
    std::string desc;
    std::string bonus1;
    std::string bonus2;
    std::string bonus3;
    std::string abilityName;
    std::string abilityDesc;
    std::string ultimateName;
    std::string ultimateDesc;
    std::string unlockDesc;
    ShuttleUnlock unlockKind = ShuttleUnlock::Always;
    int unlockValue = 0;
    Color accent = pal::Cyan;
    SpriteId shipSprite{};
    int abilityCost = 2;
    int abilityCd = 4;
    int ultimateCost = 4;
    int oxygenDelta = 0;
    int hpDelta = 0;
    int energyDelta = 0;
    int dmgDelta = 0;
    int rangeDelta = 0;
    int fovDelta = 0;
    int aggroDelta = 0;
    int dmgTakenDelta = 0;
    int acidResist = 0;
    int regenTurns = 0;
    int extraRepair = 0;
    int extraAntidote = 0;
    int extraCell = 0;
};

enum UpgradeId : int { U_HULL = 0, U_HARPOON, U_REACTOR, U_SALVAGE, U_SCANNER, U_ABILITY, U_ULTIMATE, U_COUNT };

struct UpgradeDef {
    std::string name;
    std::string desc;
    int baseCost = 30;
    int costStep = 20;
    int maxLevel = 5;
    SpriteId icon{};
};

// Consumable slots (player.consumables indices) and the dock shop assortment.
// Item id equals the consumable slot index; the oxygen canister is slot 3.
constexpr int ITEM_COUNT = 4;
constexpr int ITEM_REPAIR = 0;
constexpr int ITEM_CELL = 1;
constexpr int ITEM_ANTIDOTE = 2;
constexpr int ITEM_OXYGEN = 3;

struct ItemDef {
    std::string name;
    std::string desc;
    int cost = 10;  // tritium per item in the dock stock
    SpriteId icon{};
};

enum ModId : int {
    MOD_NONE = 0,
    MOD_DARK,
    MOD_STORM,
    MOD_MIGRATION,
    MOD_ACID,
    MOD_SIGNAL,
    MOD_ECHO,
    MOD_COUNT
};

struct ModifierDef {
    std::string name;
    std::string desc;
    Color color = pal::TextDim;
};

struct EndingDef {
    std::string title;
    std::string option;
    std::string desc;
    std::string requirement;
    std::string epilogue;
    int bankPercent = 60;
    int needTritium = 0;
    int needLore = 0;
    Color color = pal::Cyan;
};

enum ContractId : int { CONTRACT_ABYSS = 0, CONTRACT_LAVA, CONTRACT_CORE, CONTRACT_COUNT };

// The Abyssal event reopens this many seconds after the previous dive ends.
constexpr int ABYSSAL_COOLDOWN_SECONDS = 3600;

struct ContractDef {
    std::string name;
    std::string role;
    std::string desc;
    std::string objective;
    std::string requirement;
    GameMode mode = GameMode::Abyss;
    int fee = 0;
    int needEndings = 3;
    Color color = pal::Cyan;
};

struct TurretDef {
    std::string name;
    std::string desc;
    int cost = 10;
    int range = 6;
    int damage = 6;
    int cooldown = 1;
    float splash = 0.0f;
    Color color = pal::Cyan;
};

const std::vector<EnemyDef>& enemyDefs();
const EnemyDef& enemyDef(int id);

const std::vector<BiomeDef>& biomeDefs();
const BiomeDef& biomeDef(int id);

const std::vector<LoreDef>& loreDefs();
const std::vector<ShuttleDef>& shuttleDefs();
const std::vector<UpgradeDef>& upgradeDefs();
const std::vector<ItemDef>& itemDefs();
const std::vector<ModifierDef>& modDefs();
const std::array<EndingDef, 3>& endingDefs();
const std::vector<ContractDef>& contractDefs();
const std::vector<TurretDef>& turretDefs();


int upgradeCost(int upgradeId, int currentLevel);
const ModifierDef& modDef(int id);

}  // namespace triton
