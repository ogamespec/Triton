#pragma once

#include "core.h"
#include "data.h"

namespace triton {

enum class SpriteId : int {
    Player = 0,
    Jelly,
    Crab,
    Minnow,
    Lurkfin,
    Prowler,
    Ray,
    Borer,
    Cteno,
    Shade,
    Scorpion,
    Nautiloid,
    Keeper,
    Crypto,
    Mimic,
    Weaver,
    Maw,
    Drone,
    AbyssMaw,
    ObjTritium,
    ObjRepair,
    ObjCell,
    ObjAntidote,
    ObjOxygen,
    ObjAirPocket,
    ObjArtifact,
    ObjTerminal,
    ObjExit,
    ObjCore,
    ShipBath,
    ShipDragonfly,
    ShipNautilus,
    ShipSymbiont,
    ShipGeyser,
    IconHull,
    IconHarpoon,
    IconEnergy,
    IconCrate,
    IconSonar,
    IconTritium,
    IconRepair,
    IconCell,
    IconAntidote,
    IconLore,
    IconSkull,
    IconMap,
    IconWrench,
    IconShip,
    IconArchive,
    IconBoss,
    IconLock,
    IconCheck,
    IconInfo,
    IconClock,
    IconTitan,
    FlagRU,
    FlagEN,
    FlagDE,
    FlagKK,
    FlagCN,
    // 32 ancient artifacts. Their pixel art lives in artifact_sprites.cpp.
    Artifact0,
    Artifact31 = Artifact0 + 31,
    COUNT
};

inline uint32_t packRGBA(Color c) {
    return static_cast<uint32_t>(c.r) | (static_cast<uint32_t>(c.g) << 8) |
           (static_cast<uint32_t>(c.b) << 16) | (static_cast<uint32_t>(c.a) << 24);
}

inline Color unpackRGBA(uint32_t v) {
    return rgba(v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >> 24) & 0xff);
}

struct PixelArt {
    int w = 0;
    int h = 0;
    std::vector<uint32_t> px;

    PixelArt() = default;
    PixelArt(int w_, int h_);
    bool valid() const { return w > 0 && h > 0; }
    uint32_t& at(int x, int y);
    uint32_t at(int x, int y) const;
};

constexpr int TILE_VARIANTS = 8;
constexpr int TILE_DECALS = 6;
constexpr int TILE_DEBRIS = 4;

struct TileArtSet {
    PixelArt floor[TILE_VARIANTS];
    PixelArt wall[TILE_VARIANTS];
    PixelArt water;
    PixelArt acid;
    PixelArt vent;
    PixelArt lava[4];
    PixelArt voidTile;
    PixelArt decals[TILE_DECALS];
    PixelArt debris[TILE_DEBRIS];
};

PixelArt spriteArt(SpriteId id);
TileArtSet makeTileArt(WallStyle style, const Palette& pal, uint32_t seed);
PixelArt makeGlowArt(int size = 64);
PixelArt makeVignetteArt(int w = 320, int h = 180);
PixelArt makeCursorArt();

}  // namespace triton
