#pragma once

#include "core.h"

namespace triton {

enum class TileType : uint8_t { Wall = 0, Floor = 1, Water = 2, Acid = 3, Vent = 4, Lava = 5 };

enum class ObjType : uint8_t {
    None = 0,
    Tritium,
    Repair,
    Cell,
    Antidote,
    Oxygen,
    AirPocket,
    Artifact,
    Terminal,
    Exit,
    Core
};

// Weighted tile variant roll. Plain patterns dominate while distinctive
// feature tiles (glowing seams, hatches, crystal clusters) stay rare enough to
// feel like landmarks instead of wallpaper.
inline uint8_t pickTileVariant(RNG& rng, bool wall) {
    static constexpr uint8_t floorTable[32] = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3,
                                              4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 6, 6, 7};
    static constexpr uint8_t wallTable[32] = {0, 1, 2, 3, 0, 1, 2, 3,
                                             4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5,
                                             6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7};
    return wall ? wallTable[rng.range(0, 31)] : floorTable[rng.range(0, 31)];
}

constexpr uint8_t TF_VISIBLE = 1 << 0;
constexpr uint8_t TF_KNOWN = 1 << 1;
constexpr uint8_t TF_SONAR = 1 << 2;
// Persistent art flag: the tile belongs to a seed-ark (hull, compartments or
// breach), so the renderer draws it with the «Перелом ковчегов» tile set.
constexpr uint8_t TF_ARK = 1 << 3;

struct Tile {
    TileType type = TileType::Wall;
    ObjType obj = ObjType::None;
    uint8_t variant = 0;
    uint8_t flags = 0;
    int amount = 0;

    bool walkable() const { return type == TileType::Floor || type == TileType::Water || type == TileType::Acid; }
    bool opaque() const { return type == TileType::Wall || type == TileType::Vent; }
    bool visible() const { return (flags & TF_VISIBLE) != 0; }
    bool known() const { return (flags & TF_KNOWN) != 0; }
    bool sonar() const { return (flags & TF_SONAR) != 0; }
    bool ark() const { return (flags & TF_ARK) != 0; }
};

struct Room {
    int x = 0, y = 0, w = 0, h = 0;
    int cx() const { return x + w / 2; }
    int cy() const { return y + h / 2; }
};

struct Level {
    int w = 0, h = 0;
    // World-space coordinates of local tile (0,0). Always 0,0 for generated
    // campaign levels; the Abyssal event levels in a scrolling window of its
    // huge persistent map and keeps the offset here.
    int originX = 0, originY = 0;
    int sector = 1;
    int biomeId = 0;
    int modifierId = 0;
    uint32_t seed = 0;
    bool finalSector = false;
    std::string name;
    int startX = 0, startY = 0;
    int exitX = 0, exitY = 0;
    std::vector<Tile> tiles;
    std::vector<Room> rooms;

    int idx(int x, int y) const { return y * w + x; }
    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    Tile& at(int x, int y) { return tiles[static_cast<size_t>(idx(x, y))]; }
    const Tile& at(int x, int y) const { return tiles[static_cast<size_t>(idx(x, y))]; }
    Tile& atIdx(int i) { return tiles[static_cast<size_t>(i)]; }
    const Tile& atIdx(int i) const { return tiles[static_cast<size_t>(i)]; }
    bool walkable(int x, int y) const { return inside(x, y) && at(x, y).walkable(); }
    bool opaque(int x, int y) const { return !inside(x, y) || at(x, y).opaque(); }
};

struct SpawnInfo {
    int enemyId = 0;
    int x = 0, y = 0;
    bool disguised = false;
    bool boss = false;
    bool elite = false;
};

struct LevelBuildResult {
    Level level;
    std::vector<SpawnInfo> spawns;
    int bossSpawn = -1;
};

struct LevelBuildParams {
    uint64_t seed = 0;
    int sector = 1;
    int biomeId = 0;
    int forcedModifier = -1;
    bool abyss = false;
};

LevelBuildResult buildLevel(const LevelBuildParams& params);
LevelBuildResult buildLavaReefsLevel(uint64_t seed);
void extendLavaReefsLevel(Level& level, RNG& rng, int extraColumns);
LevelBuildResult buildCoreDefenseLevel(uint64_t seed);
std::vector<int> computeDistances(const Level& lv, int sx, int sy);
int pickModifierForSector(RNG& rng, int sector);
const char* objectDisplayName(ObjType obj);

}  // namespace triton
