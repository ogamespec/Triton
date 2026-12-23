#pragma once

#include "core.h"
#include "data.h"
#include "level.h"

#include <unordered_map>
#include <unordered_set>

namespace triton {

// «Абиссаль» — гигантская постоянная карта события. Мир не существует целиком:
// базовый рельеф детерминированно выводится из сида по регионам 128×128, а
// gameplay держит в памяти окно 256×192 тайла вокруг игрока (Level с origin).
// Посещённые чанки 64×64 сохраняются целиком (снятые ресурсы, прорытые ходы,
// открытое туманом) — поэтому равнина «не восполняется», а открытые области
// помнятся между заплывами.
constexpr int ABYSSAL_WORLD_SIZE = 10000;  // tiles per side
constexpr int ABYSSAL_CHUNK = 64;          // chunk side, tiles
constexpr int ABYSSAL_REGION = 128;        // region side, tiles (2×2 chunks)
constexpr int ABYSSAL_WINDOW_W = 256;      // materialized Level window width
constexpr int ABYSSAL_WINDOW_H = 192;      // materialized Level window height
constexpr int ABYSSAL_REGION_COLS = (ABYSSAL_WORLD_SIZE + ABYSSAL_REGION - 1) / ABYSSAL_REGION;
constexpr int ABYSSAL_CHUNK_COLS = (ABYSSAL_WORLD_SIZE + ABYSSAL_CHUNK - 1) / ABYSSAL_CHUNK;

// «Мёртвая равнина»: пепельно-синий ил, базальт с тускло-бирюзовыми жилами.
Palette abyssalPalette();
// «Перелом ковчегов»: тёмная сталь, панели и рёбра разбитых ковчегов-семян.
Palette arkPalette();

enum class LandmarkKind : uint8_t { Cave = 0, Ark };

// Specialisation of a landmark: what makes this cave or seed-ark worth the
// swim. It shapes the loot, hazards and the name shown on the map.
enum class CaveFlavor : uint8_t { Crystal = 0, Aquifer, Relic, Hatchery, Forge, Count };
enum class ArkFlavor : uint8_t { Archive = 0, Armory, Incubator, Reactor, Count };

struct Landmark {
    int wx = 0, wy = 0;  // world coords of the main entrance
    int rx = 0, ry = 0;  // region coords
    LandmarkKind kind = LandmarkKind::Cave;
};

// A creature to spawn when the window materializes. Bosses of seed-arks carry
// their home region so the game can persist «зачищен» once they all fall.
struct AbyssalSpawn {
    int enemyId = 0;
    int wx = 0, wy = 0;
    int rx = -1, ry = -1;
    bool boss = false;
    // Stable identity of this spawn within the world: the same region and roll
    // always yields the same key, so a dive never double-spawns a school or a
    // defeated boss when the scroll window shifts.
    uint64_t key = 0;
};

class AbyssalWorld {
public:
    // Fresh world with the given seed (0 — derive a random one).
    void newWorld(uint64_t seed = 0);
    bool load(const std::string& path);
    bool save(const std::string& path) const;
    bool valid() const { return seed_ != 0; }
    uint64_t seed() const { return seed_; }

    // Random walkable landing point on an open plain (world coords).
    Vec2i pickLanding(RNG& rng) const;

    // Materializes the scroll window around (centerWx, centerWy) into lv:
    // tiles (from visited chunks when they exist), origin, known flags.
    // Appends the fauna/ark-boss spawns visible in this window.
    void materializeWindow(Level& lv, int centerWx, int centerWy,
                           std::vector<AbyssalSpawn>& spawns) const;
    // Writes the window tiles back. A chunk becomes «visited» (persisted and
    // counted as explored) once any of its tiles has been revealed.
    void flushWindow(const Level& lv);

    // Echo-navigation: nearest not-yet-discovered landmark within maxDist.
    std::optional<Landmark> nearestUndiscovered(int wx, int wy, int maxDist, LandmarkKind kind) const;
    void discover(int rx, int ry);  // the echo logged it — remember on the map
    bool discovered(int rx, int ry) const;
    void markArkCleared(int rx, int ry);
    bool arkCleared(int rx, int ry) const;
    // Every landmark has a specialisation that shapes its loot and hazards.
    // The name and the one-line hint are shown by the echo and on the map.
    const char* landmarkName(int rx, int ry) const;
    const char* landmarkHint(int rx, int ry) const;

    int visitedChunks() const { return static_cast<int>(chunks_.size()); }
    int totalChunks() const { return ABYSSAL_CHUNK_COLS * ABYSSAL_CHUNK_COLS; }
    int discoveredCount(LandmarkKind kind) const;
    // Public probes for the UI and selftest: what lives in this region?
    bool isArkRegion(int rx, int ry) const { return regionKind(rx, ry) == RegionKind::Ark; }
    bool isCaveRegion(int rx, int ry) const { return regionKind(rx, ry) == RegionKind::Cave; }
    // True when the world tile lies inside an enclosed massif / ark hull —
    // sheltered ground the abyssal maw refuses to enter.
    bool spotSheltered(int wx, int wy) const;
    // Tile of a visited chunk (fog of war baked in), or null when the chunk
    // was never seen. Reads only the persisted store — never generates.
    const Tile* worldTileIfVisited(int wx, int wy) const;
    // Keys of the visited chunks, (cx << 16) | cy — for the map overlay.
    std::vector<uint64_t> visitedChunkKeys() const;
    // Discovered landmarks with their world positions (for the map overlay).
    const std::unordered_map<uint64_t, Vec2i>& discoveredLandmarks() const { return discoveredPos_; }
    LandmarkKind discoveredKind(uint64_t regionKey) const;

private:
    enum class RegionKind : uint8_t { Plain = 0, Cave, Ark };

    // Base terrain plus the entrances and ark bosses derived from the same
    // deterministic roll sequence — cached per region.
    struct RegionData {
        std::vector<Tile> tiles;         // ABYSSAL_REGION × ABYSSAL_REGION
        Vec2i entrance{0, 0};            // world coords, caves and arks
        std::vector<AbyssalSpawn> bosses;  // arks only
        // Shelter geometry: the enclosed rock massif of a cave region or the
        // hull of a seed-ark. The abyssal maw never enters these — caves are
        // the diver's refuge from the apex predator (per the design sheet).
        Vec2i massifC{0, 0};
        int massifRX = 0, massifRY = 0;  // 0 = no shelter in this region
        uint8_t flavor = 0;              // CaveFlavor or ArkFlavor
    };

    uint64_t regionSalt(int rx, int ry, uint64_t salt) const;
    RegionKind regionKind(int rx, int ry) const;
    CaveFlavor caveFlavor(int rx, int ry) const;
    ArkFlavor arkFlavor(int rx, int ry) const;
    const RegionData& regionData(int rx, int ry) const;
    void generatePlain(RegionData& out, int rx, int ry) const;
    void generateCave(RegionData& out, int rx, int ry) const;
    void generateArk(RegionData& out, int rx, int ry) const;
    void regionFauna(int rx, int ry, const Rect& windowWorld, std::vector<AbyssalSpawn>& out) const;

    uint64_t seed_ = 0;
    // Visited chunks: authoritative tile state, persisted with RLE.
    struct ChunkData {
        std::vector<Tile> tiles;  // ABYSSAL_CHUNK × ABYSSAL_CHUNK
    };
    std::unordered_map<uint64_t, ChunkData> chunks_;
    std::unordered_set<uint64_t> discovered_;  // (rx << 16) | ry
    std::unordered_map<uint64_t, Vec2i> discoveredPos_;  // region → entrance world pos
    std::unordered_set<uint64_t> clearedArks_;  // (rx << 16) | ry
    mutable std::unordered_map<uint64_t, RegionData> regionCache_;
};

}  // namespace triton
