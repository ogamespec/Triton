#include "abyssal.h"

#include "data.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <queue>

namespace triton {

namespace {

constexpr int DX4[4] = {1, -1, 0, 0};
constexpr int DY4[4] = {0, 0, 1, -1};

uint64_t mix64(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

uint64_t hashPair(uint64_t a, uint64_t b) { return mix64(mix64(a) ^ (b * 0x9e3779b97f4a7c15ULL)); }

// [0,1) lattice value — the atom of the value noise below.
float lattice(uint64_t salt, int ix, int iy) {
    const uint64_t h = hashPair(hashPair(salt, static_cast<uint64_t>(ix)), static_cast<uint64_t>(iy));
    return static_cast<float>(static_cast<double>(h >> 11) / 9007199254740992.0);
}

// Smooth 2D value noise in world coordinates so rock clusters run seamlessly
// across region borders.
float valueNoise(uint64_t salt, float x, float y) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix);
    const float fy = y - static_cast<float>(iy);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float a = lattice(salt, ix, iy);
    const float b = lattice(salt, ix + 1, iy);
    const float c = lattice(salt, ix, iy + 1);
    const float d = lattice(salt, ix + 1, iy + 1);
    return (a + (b - a) * ux) * (1.0f - uy) + (c + (d - c) * ux) * uy;
}

uint64_t regionKey(int rx, int ry) { return (static_cast<uint64_t>(rx) << 16) | static_cast<uint64_t>(ry); }
uint64_t chunkKey(int cx, int cy) { return (static_cast<uint64_t>(cx) << 16) | static_cast<uint64_t>(cy); }

void fillWall(Tile& t) {
    t = Tile{};
    t.type = TileType::Wall;
}

void carveFloor(Tile& t) {
    if (t.type == TileType::Wall) {
        t.type = TileType::Floor;
        t.obj = ObjType::None;
        t.amount = 0;
    }
}

void placeObj(std::vector<Tile>& tiles, RNG& rng, ObjType obj, int amount, int tries = 400) {
    for (int i = 0; i < tries; ++i) {
        int x = rng.range(0, ABYSSAL_REGION - 1), y = rng.range(0, ABYSSAL_REGION - 1);
        Tile& t = tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)];
        if (t.type != TileType::Floor || t.obj != ObjType::None) continue;
        t.obj = obj;
        t.amount = amount;
        return;
    }
}

// Grow a small blob of `type` starting from a random untouched floor tile.
void growBlob(std::vector<Tile>& tiles, RNG& rng, TileType type, int targetSize) {
    int start = -1;
    for (int i = 0; i < 80 && start < 0; ++i) {
        int x = rng.range(0, ABYSSAL_REGION - 1), y = rng.range(0, ABYSSAL_REGION - 1);
        const Tile& t = tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)];
        if (t.type == TileType::Floor && t.obj == ObjType::None) start = y * ABYSSAL_REGION + x;
    }
    if (start < 0) return;
    std::vector<int> blob{start};
    std::vector<uint8_t> in(static_cast<size_t>(ABYSSAL_REGION * ABYSSAL_REGION), 0);
    tiles[static_cast<size_t>(start)].type = type;
    in[static_cast<size_t>(start)] = 1;
    for (int step = 0; step < targetSize * 8 && static_cast<int>(blob.size()) < targetSize; ++step) {
        int c = blob[static_cast<size_t>(rng.range(0, static_cast<int>(blob.size()) - 1))];
        int cx = c % ABYSSAL_REGION, cy = c / ABYSSAL_REGION;
        int dir = rng.range(0, 3);
        int nx = cx + DX4[dir], ny = cy + DY4[dir];
        if (nx < 0 || ny < 0 || nx >= ABYSSAL_REGION || ny >= ABYSSAL_REGION) continue;
        int ni = ny * ABYSSAL_REGION + nx;
        if (in[static_cast<size_t>(ni)]) continue;
        Tile& t = tiles[static_cast<size_t>(ni)];
        if (t.type != TileType::Floor || t.obj != ObjType::None) continue;
        t.type = type;
        blob.push_back(ni);
        in[static_cast<size_t>(ni)] = 1;
    }
}

void rollVariants(std::vector<Tile>& tiles, uint64_t salt) {
    RNG variantRng(salt ^ 0x6E11AULL);
    for (Tile& t : tiles) {
        if (t.type == TileType::Floor || t.type == TileType::Wall) {
            t.variant = pickTileVariant(variantRng, t.type == TileType::Wall);
        } else {
            t.variant = 0;
        }
    }
}

// Sparse rock clusters over an open plain, sampled in world coordinates so the
// formations continue across region borders.
void plainBase(std::vector<Tile>& tiles, uint64_t salt, int wx0, int wy0) {
    tiles.assign(static_cast<size_t>(ABYSSAL_REGION * ABYSSAL_REGION), Tile{});
    const uint64_t big = salt ^ 0x0CE11AULL;
    const uint64_t fine = salt ^ 0xF17E0ULL;
    for (int y = 0; y < ABYSSAL_REGION; ++y) {
        for (int x = 0; x < ABYSSAL_REGION; ++x) {
            Tile& t = tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)];
            const float wx = static_cast<float>(wx0 + x), wy = static_cast<float>(wy0 + y);
            const float n = 0.62f * valueNoise(big, wx / 38.0f, wy / 38.0f) +
                            0.38f * valueNoise(fine, wx / 12.0f, wy / 12.0f);
            t.type = n > 0.68f ? TileType::Wall : TileType::Floor;
        }
    }
}

// The boss trio guarding seed-arks: distinct picks of the «vardens».
constexpr int ARK_BOSS_POOL[3] = {E_KEEPER, E_CRYPTO, E_SCORPION};

// --- RLE chunk storage ------------------------------------------------------
// Run = (count u8) × (payload: type, obj, variant, flags bytes + amount s16).

void appendU32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}
void appendU64(std::string& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}
uint32_t readU32(const std::string& in, size_t& pos) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i)
        if (pos < in.size()) v |= static_cast<uint32_t>(static_cast<uint8_t>(in[pos++])) << (8 * i);
    return v;
}
uint64_t readU64(const std::string& in, size_t& pos) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        if (pos < in.size()) v |= static_cast<uint64_t>(static_cast<uint8_t>(in[pos++])) << (8 * i);
    return v;
}

void rleChunk(const std::vector<Tile>& tiles, std::string& out) {
    size_t i = 0;
    while (i < tiles.size()) {
        const Tile& first = tiles[i];
        int run = 1;
        while (run < 255 && i + run < tiles.size()) {
            const Tile& t = tiles[i + run];
            if (t.type != first.type || t.obj != first.obj || t.variant != first.variant ||
                t.flags != first.flags || t.amount != first.amount)
                break;
            ++run;
        }
        out.push_back(static_cast<char>(run));
        out.push_back(static_cast<char>(first.type));
        out.push_back(static_cast<char>(first.obj));
        out.push_back(static_cast<char>(first.variant));
        out.push_back(static_cast<char>(first.flags));
        out.push_back(static_cast<char>(first.amount & 0xff));
        out.push_back(static_cast<char>((first.amount >> 8) & 0xff));
        i += static_cast<size_t>(run);
    }
}

bool unrleChunk(const std::string& in, size_t& pos, std::vector<Tile>& tiles) {
    tiles.assign(static_cast<size_t>(ABYSSAL_CHUNK * ABYSSAL_CHUNK), Tile{});
    size_t idx = 0;
    while (idx < tiles.size()) {
        if (pos >= in.size()) return false;
        const int run = static_cast<uint8_t>(in[pos++]);
        if (pos + 6 > in.size()) return false;
        Tile t;
        t.type = static_cast<TileType>(static_cast<uint8_t>(in[pos]));
        t.obj = static_cast<ObjType>(static_cast<uint8_t>(in[pos + 1]));
        t.variant = static_cast<uint8_t>(in[pos + 2]);
        t.flags = static_cast<uint8_t>(in[pos + 3]);
        t.amount = static_cast<uint8_t>(in[pos + 4]) | (static_cast<int>(static_cast<uint8_t>(in[pos + 5])) << 8);
        pos += 6;
        for (int k = 0; k < run && idx < tiles.size(); ++k) tiles[idx++] = t;
    }
    return idx == tiles.size();
}

}  // namespace

Palette abyssalPalette() {
    // Мёртвая равнина: пепельно-синий ил, тёмный базальт с бирюзовыми жилами.
    auto H = [](uint32_t v) { return rgba((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff, 255); };
    Palette p;
    p.floorA = H(0x16222e);
    p.floorB = H(0x1c2c39);
    p.floorHi = H(0x2f4553);
    p.wallA = H(0x0a141c);
    p.wallB = H(0x11202c);
    p.wallHi = H(0x27454f);
    p.waterA = H(0x102633);
    p.waterB = H(0x1d4254);
    p.acidA = H(0x27331a);
    p.acidB = H(0x5a7a2e);
    p.voidA = H(0x01050a);
    p.voidB = H(0x030a12);
    p.accent = H(0x53d6c4);
    p.accent2 = H(0x8fd8d0);
    return p;
}

void AbyssalWorld::newWorld(uint64_t seed) {
    seed_ = seed ? seed : nowSeed();
    chunks_.clear();
    discovered_.clear();
    discoveredPos_.clear();
    clearedArks_.clear();
    regionCache_.clear();
}

uint64_t AbyssalWorld::regionSalt(int rx, int ry, uint64_t salt) const {
    return hashPair(hashPair(seed_, regionKey(rx, ry)), salt);
}

AbyssalWorld::RegionKind AbyssalWorld::regionKind(int rx, int ry) const {
    if (rx < 0 || ry < 0 || rx >= ABYSSAL_REGION_COLS || ry >= ABYSSAL_REGION_COLS) return RegionKind::Plain;
    const int roll = static_cast<int>(regionSalt(rx, ry, 0x11EBULL) % 100);
    if (roll < 75) return RegionKind::Plain;
    if (roll < 96) return RegionKind::Cave;
    return RegionKind::Ark;
}

// --- Region generation ------------------------------------------------------

void AbyssalWorld::generatePlain(RegionData& out, int rx, int ry) const {
    const int wx0 = rx * ABYSSAL_REGION, wy0 = ry * ABYSSAL_REGION;
    // Rock clusters are sampled from the world seed in world coordinates so
    // formations continue seamlessly across region borders.
    std::vector<Tile>& tiles = out.tiles;
    plainBase(tiles, seed_ ^ 0x70707ULL, wx0, wy0);
    RNG rng(regionSalt(rx, ry, 0xB0B5ULL));
    // Occasional pools of breathable water.
    for (int b = 0, n = rng.range(1, 2); b < n; ++b) growBlob(tiles, rng, TileType::Water, rng.range(3, 9));
    // Sparse tritium nodes: the plain is poor, but it is vast.
    for (int i = 0, n = rng.range(5, 9); i < n; ++i) placeObj(tiles, rng, ObjType::Tritium, rng.range(1, 3));
    if (rng.chance(0.5f)) placeObj(tiles, rng, ObjType::Oxygen, 1);
    if (rng.chance(0.3f)) placeObj(tiles, rng, ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES));
    rollVariants(tiles, regionSalt(rx, ry, 0x6E11AULL));
    out.massifC = Vec2i{0, 0};
    out.massifRX = out.massifRY = 0;  // open plain: no shelter here
}

void AbyssalWorld::generateCave(RegionData& out, int rx, int ry) const {
    std::vector<Tile>& tiles = out.tiles;
    const int wx0 = rx * ABYSSAL_REGION, wy0 = ry * ABYSSAL_REGION;
    plainBase(tiles, seed_ ^ 0x70707ULL, wx0, wy0);
    RNG rng(regionSalt(rx, ry, 0xCA75ULL));

    // Basalt massif: a solid elliptical block in the middle of the region.
    const int mcx = ABYSSAL_REGION / 2 + rng.range(-12, 12);
    const int mcy = ABYSSAL_REGION / 2 + rng.range(-10, 10);
    const int mrx = rng.range(30, 40);
    const int mry = rng.range(26, 34);
    out.massifC = Vec2i{wx0 + mcx, wy0 + mcy};
    out.massifRX = mrx;
    out.massifRY = mry;
    std::vector<uint8_t> innerMask(static_cast<size_t>(ABYSSAL_REGION * ABYSSAL_REGION), 0);
    std::vector<int> inner;
    for (int y = 0; y < ABYSSAL_REGION; ++y) {
        for (int x = 0; x < ABYSSAL_REGION; ++x) {
            const float dx = static_cast<float>(x - mcx) / static_cast<float>(mrx);
            const float dy = static_cast<float>(y - mcy) / static_cast<float>(mry);
            if (dx * dx + dy * dy <= 1.0f) fillWall(tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)]);
            const float ix = static_cast<float>(x - mcx) / static_cast<float>(mrx - 12);
            const float iy = static_cast<float>(y - mcy) / static_cast<float>(mry - 12);
            if (ix * ix + iy * iy <= 1.0f) {
                innerMask[static_cast<size_t>(y * ABYSSAL_REGION + x)] = 1;
                inner.push_back(y * ABYSSAL_REGION + x);
            }
        }
    }

    // Cellular cavity inside the inner ellipse; cells beyond the ellipse count
    // as solid so the cavity never breaches the massif wall on its own.
    std::vector<uint8_t> cell(static_cast<size_t>(ABYSSAL_REGION * ABYSSAL_REGION), 0);
    for (int idx : inner) cell[static_cast<size_t>(idx)] = rng.chance(0.46f) ? 1 : 0;
    for (int iter = 0; iter < 5; ++iter) {
        std::vector<uint8_t> next = cell;
        for (int idx : inner) {
            const int x = idx % ABYSSAL_REGION, y = idx / ABYSSAL_REGION;
            int cnt = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= ABYSSAL_REGION || ny >= ABYSSAL_REGION) {
                        ++cnt;
                        continue;
                    }
                    const int nidx = ny * ABYSSAL_REGION + nx;
                    cnt += (!innerMask[static_cast<size_t>(nidx)] || cell[static_cast<size_t>(nidx)]) ? 1 : 0;
                }
            next[static_cast<size_t>(idx)] = cnt >= 5 ? 1 : 0;
        }
        cell.swap(next);
    }
    // Largest floor component keeps the cavity connected.
    std::vector<uint8_t> keep(static_cast<size_t>(ABYSSAL_REGION * ABYSSAL_REGION), 0);
    std::vector<int> best;
    std::vector<uint8_t> seen(static_cast<size_t>(ABYSSAL_REGION * ABYSSAL_REGION), 0);
    for (int idx : inner) {
        if (cell[static_cast<size_t>(idx)] || seen[static_cast<size_t>(idx)]) continue;
        std::vector<int> comp;
        std::queue<int> q;
        q.push(idx);
        seen[static_cast<size_t>(idx)] = 1;
        while (!q.empty()) {
            const int c = q.front();
            q.pop();
            comp.push_back(c);
            const int x = c % ABYSSAL_REGION, y = c / ABYSSAL_REGION;
            for (int k = 0; k < 4; ++k) {
                const int nx = x + DX4[k], ny = y + DY4[k];
                const int ni = ny * ABYSSAL_REGION + nx;
                if (nx < 0 || ny < 0 || nx >= ABYSSAL_REGION || ny >= ABYSSAL_REGION) continue;
                if (!innerMask[static_cast<size_t>(ni)] || cell[static_cast<size_t>(ni)] ||
                    seen[static_cast<size_t>(ni)])
                    continue;
                seen[static_cast<size_t>(ni)] = 1;
                q.push(ni);
            }
        }
        if (comp.size() > best.size()) best.swap(comp);
    }
    const bool cellular = best.size() >= inner.size() / 2;
    if (cellular) {
        for (int idx : best) carveFloor(tiles[static_cast<size_t>(idx)]);
    } else {
        // Fallback: one big rounded cavern, never a dead pocket.
        for (int idx : inner) carveFloor(tiles[static_cast<size_t>(idx)]);
    }
    std::vector<int> cavity;
    for (int idx : inner)
        if (tiles[static_cast<size_t>(idx)].type == TileType::Floor) cavity.push_back(idx);
    if (cavity.empty()) return;

    // 1–2 entrances: straight 2-wide corridors drilled from the cavity to the
    // open plain, each ending in a small vestibule.
    const int tunnels = rng.chance(0.65f) ? 2 : 1;
    int firstDir = rng.range(0, 3);
    for (int tIdx = 0; tIdx < tunnels; ++tIdx) {
        const int dir = (firstDir + tIdx * rng.range(1, 3)) % 4;
        const int half = rng.range(4, 7);  // lateral offset of the corridor
        int x = mcx, y = mcy;
        if (dir == 0 || dir == 1) y = clampInt(mcy + rng.range(-half, half), mcy - mry / 2, mcy + mry / 2);
        else x = clampInt(mcx + rng.range(-half, half), mcx - mrx / 2, mcx + mrx / 2);
        const int stepX = DX4[dir], stepY = DY4[dir];
        const int steps = 4 + (dir == 0 || dir == 1 ? mrx : mry);
        for (int s = 0; s < steps; ++s) {
            for (int w = -1; w <= 1; ++w) {
                const int tx = clampInt(x + (stepY != 0 ? w : 0), 1, ABYSSAL_REGION - 2);
                const int ty = clampInt(y + (stepX != 0 ? w : 0), 1, ABYSSAL_REGION - 2);
                carveFloor(tiles[static_cast<size_t>(ty * ABYSSAL_REGION + tx)]);
            }
            x += stepX;
            y += stepY;
            if (x < 1 || y < 1 || x >= ABYSSAL_REGION - 1 || y >= ABYSSAL_REGION - 1) break;
        }
        if (tIdx == 0) {
            out.entrance = Vec2i{wx0 + clampInt(x - stepX * 3, 1, ABYSSAL_REGION - 2),
                                 wy0 + clampInt(y - stepY * 3, 1, ABYSSAL_REGION - 2)};
        }
    }

    // Loot inside the cavity.
    auto placeIn = [&](ObjType obj, int amount) {
        for (int t = 0; t < 200; ++t) {
            const int idx = cavity[static_cast<size_t>(rng.range(0, static_cast<int>(cavity.size()) - 1))];
            Tile& tile = tiles[static_cast<size_t>(idx)];
            if (tile.obj != ObjType::None) continue;
            tile.obj = obj;
            tile.amount = amount;
            return;
        }
    };
    for (int i = 0, n = rng.range(3, 5); i < n; ++i) placeIn(ObjType::Tritium, rng.range(2, 4));
    placeIn(ObjType::Oxygen, 1);
    placeIn(ObjType::Oxygen, 1);
    placeIn(ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES));
    placeIn(ObjType::Repair, 1);
    if (rng.chance(0.5f)) placeIn(ObjType::Cell, 1);
    if (rng.chance(0.35f)) placeIn(ObjType::Artifact, 1);
    rollVariants(tiles, regionSalt(rx, ry, 0x6E11AULL));
}

void AbyssalWorld::generateArk(RegionData& out, int rx, int ry) const {
    std::vector<Tile>& tiles = out.tiles;
    const int wx0 = rx * ABYSSAL_REGION, wy0 = ry * ABYSSAL_REGION;
    plainBase(tiles, seed_ ^ 0x70707ULL, wx0, wy0);
    RNG rng(regionSalt(rx, ry, 0xA271ULL));

    // A broken Seed-Ark: an elliptical hull shell with six compartments.
    const int cx = ABYSSAL_REGION / 2 + rng.range(-8, 8);
    const int cy = ABYSSAL_REGION / 2 + rng.range(-6, 6);
    const int hw = rng.range(24, 28);
    const int hh = rng.range(17, 21);
    out.massifC = Vec2i{wx0 + cx, wy0 + cy};
    out.massifRX = hw;
    out.massifRY = hh;
    std::vector<int> interior;
    for (int y = 0; y < ABYSSAL_REGION; ++y) {
        for (int x = 0; x < ABYSSAL_REGION; ++x) {
            const float ex = static_cast<float>(x - cx) / static_cast<float>(hw);
            const float ey = static_cast<float>(y - cy) / static_cast<float>(hh);
            const float e = std::sqrt(ex * ex + ey * ey);
            if (e > 1.0f) continue;
            Tile& t = tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)];
            if (e >= 0.82f) {
                fillWall(t);  // hull plating
            } else {
                carveFloor(t);
                interior.push_back(y * ABYSSAL_REGION + x);
            }
        }
    }
    // Compartment partitions with 2-wide door gaps.
    const int wallX0 = cx - hw / 3, wallX1 = cx + hw / 3, wallY = cy;
    auto carveGapH = [&](int xa, int xb, int y) {
        for (int x = xa; x <= xb; ++x) carveFloor(tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)]);
    };
    auto carveGapV = [&](int ya, int yb, int x) {
        for (int y = ya; y <= yb; ++y) carveFloor(tiles[static_cast<size_t>(y * ABYSSAL_REGION + x)]);
    };
    for (int y = cy - hh / 2; y <= cy + hh / 2; ++y) {
        for (int wx : {wallX0, wallX1}) fillWall(tiles[static_cast<size_t>(y * ABYSSAL_REGION + wx)]);
    }
    for (int x = cx - hw / 2; x <= cx + hw / 2; ++x) fillWall(tiles[static_cast<size_t>(wallY * ABYSSAL_REGION + x)]);
    carveGapV(cy - 2, cy + 1, wallX0 + rng.range(-2, 2));
    carveGapV(cy - 2, cy + 1, wallX1 + rng.range(-2, 2));
    carveGapH(cx - 2, cx + 2, wallY);

    // Two hull breaches — the way inside. First breach doubles as the landmark.
    const int breaches = 2;
    for (int b = 0; b < breaches; ++b) {
        const float angle = static_cast<float>(rng.range(0, 7)) * 0.785398f;
        const int bx = cx + static_cast<int>(std::lround(std::cos(angle) * hw * 0.91f));
        const int by = cy + static_cast<int>(std::lround(std::sin(angle) * hh * 0.91f));
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                if (dx * dx + dy * dy > 5) continue;
                const int tx = clampInt(bx + dx, 1, ABYSSAL_REGION - 2);
                const int ty = clampInt(by + dy, 1, ABYSSAL_REGION - 2);
                carveFloor(tiles[static_cast<size_t>(ty * ABYSSAL_REGION + tx)]);
            }
        // Approach gully outside the hull.
        const int gx = cx + static_cast<int>(std::lround(std::cos(angle) * (hw + 4)));
        const int gy = cy + static_cast<int>(std::lround(std::sin(angle) * (hh + 4)));
        for (int s = 0; s <= 8; ++s) {
            const int sx = bx + (gx - bx) * s / 8;
            const int sy = by + (gy - by) * s / 8;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int tx = clampInt(sx + dx, 1, ABYSSAL_REGION - 2);
                    const int ty = clampInt(sy + dy, 1, ABYSSAL_REGION - 2);
                    carveFloor(tiles[static_cast<size_t>(ty * ABYSSAL_REGION + tx)]);
                }
        }
        if (b == 0) out.entrance = Vec2i{wx0 + bx, wy0 + by};
    }

    // The varden garrison: 2–3 distinct bosses in separate compartments.
    std::vector<AbyssalSpawn>& bosses = out.bosses;
    std::vector<int> pool{ARK_BOSS_POOL[0], ARK_BOSS_POOL[1], ARK_BOSS_POOL[2]};
    rng.shuffle(pool);
    const int bossCount = rng.range(2, 3);
    struct RoomSpot { int x, y; };
    const RoomSpot spots[6] = {
        {cx - hw / 2, cy - hh / 2}, {cx, cy - hh / 2}, {cx + hw / 2, cy - hh / 2},
        {cx - hw / 2, cy + hh / 2}, {cx, cy + hh / 2}, {cx + hw / 2, cy + hh / 2},
    };
    std::vector<int> spotOrder{0, 1, 2, 3, 4, 5};
    rng.shuffle(spotOrder);
    for (int i = 0; i < bossCount; ++i) {
        AbyssalSpawn sp;
        sp.enemyId = pool[static_cast<size_t>(i % pool.size())];
        sp.wx = wx0 + spots[static_cast<size_t>(spotOrder[static_cast<size_t>(i)])].x;
        sp.wy = wy0 + spots[static_cast<size_t>(spotOrder[static_cast<size_t>(i)])].y;
        sp.rx = rx;
        sp.ry = ry;
        sp.boss = true;
        bosses.push_back(sp);
    }

    // Rich salvage: the reason divers cross the plain.
    auto placeIn = [&](ObjType obj, int amount) {
        for (int t = 0; t < 200; ++t) {
            const int idx = interior[static_cast<size_t>(rng.range(0, static_cast<int>(interior.size()) - 1))];
            Tile& tile = tiles[static_cast<size_t>(idx)];
            if (tile.obj != ObjType::None) continue;
            tile.obj = obj;
            tile.amount = amount;
            return;
        }
    };
    for (int i = 0, n = rng.range(4, 6); i < n; ++i) placeIn(ObjType::Tritium, rng.range(3, 5));
    for (int i = 0, n = rng.range(2, 3); i < n; ++i) placeIn(ObjType::Oxygen, 1);
    for (int i = 0; i < 2; ++i) placeIn(ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES));
    placeIn(ObjType::Repair, 1);
    if (rng.chance(0.6f)) placeIn(ObjType::Repair, 1);
    if (rng.chance(0.6f)) placeIn(ObjType::Cell, 1);
    if (rng.chance(0.5f)) placeIn(ObjType::Terminal, 0);
    placeIn(ObjType::Artifact, 1);
    rollVariants(tiles, regionSalt(rx, ry, 0x6E11AULL));
}

const AbyssalWorld::RegionData& AbyssalWorld::regionData(int rx, int ry) const {
    const uint64_t key = regionKey(rx, ry);
    auto it = regionCache_.find(key);
    if (it != regionCache_.end()) return it->second;
    if (regionCache_.size() > 48) regionCache_.clear();
    RegionData data;
    const RegionKind kind = regionKind(rx, ry);
    if (kind == RegionKind::Cave) {
        generateCave(data, rx, ry);
    } else if (kind == RegionKind::Ark) {
        generateArk(data, rx, ry);
    } else {
        generatePlain(data, rx, ry);
    }
    auto inserted = regionCache_.emplace(key, std::move(data));
    return inserted.first->second;
}

bool AbyssalWorld::spotSheltered(int wx, int wy) const {
    if (wx < 0 || wy < 0 || wx >= ABYSSAL_WORLD_SIZE || wy >= ABYSSAL_WORLD_SIZE) return false;
    const RegionData& rd = regionData(wx / ABYSSAL_REGION, wy / ABYSSAL_REGION);
    if (rd.massifRX <= 0 || rd.massifRY <= 0) return false;
    const float dx = static_cast<float>(wx - rd.massifC.x) / static_cast<float>(rd.massifRX);
    const float dy = static_cast<float>(wy - rd.massifC.y) / static_cast<float>(rd.massifRY);
    return dx * dx + dy * dy <= 1.0f;
}

void AbyssalWorld::regionFauna(int rx, int ry, const Rect& windowWorld, std::vector<AbyssalSpawn>& out) const {
    const RegionKind kind = regionKind(rx, ry);
    if (kind == RegionKind::Ark) return;  // arks are guarded by their boss garrison only
    const RegionData& data = regionData(rx, ry);
    RNG rng(regionSalt(rx, ry, 0xFA0AULL));
    const int wx0 = rx * ABYSSAL_REGION, wy0 = ry * ABYSSAL_REGION;
    auto tryAdd = [&](int lx, int ly, int enemyId) {
        const int wx = wx0 + lx, wy = wy0 + ly;
        if (wx < windowWorld.x || wx >= windowWorld.x + windowWorld.w) return;
        if (wy < windowWorld.y || wy >= windowWorld.y + windowWorld.h) return;
        const Tile& t = data.tiles[static_cast<size_t>(ly * ABYSSAL_REGION + lx)];
        if (t.type != TileType::Floor || t.obj != ObjType::None) return;
        AbyssalSpawn sp;
        sp.enemyId = enemyId;
        sp.wx = wx;
        sp.wy = wy;
        sp.rx = rx;
        sp.ry = ry;
        sp.boss = false;
        out.push_back(sp);
    };
    auto findFloor = [&]() {
        for (int t = 0; t < 60; ++t) {
            const int lx = rng.range(2, ABYSSAL_REGION - 3), ly = rng.range(2, ABYSSAL_REGION - 3);
            const Tile& tile = data.tiles[static_cast<size_t>(ly * ABYSSAL_REGION + lx)];
            if (tile.type == TileType::Floor && tile.obj == ObjType::None) return Vec2i{lx, ly};
        }
        return Vec2i{-1, -1};
    };
    if (kind == RegionKind::Plain) {
        // Big catfish schools roam the open silt; the plain is their sea.
        for (int s = 0, n = rng.range(0, 2); s < n; ++s) {
            const Vec2i anchor = findFloor();
            if (anchor.x < 0) continue;
            for (int i = 0, fish = rng.range(8, 14); i < fish; ++i) {
                const int ang = rng.range(0, 7);
                const int rad = rng.range(0, 4);
                const int lx = clampInt(anchor.x + DX4[ang] * rad + rng.range(-1, 1), 1, ABYSSAL_REGION - 2);
                const int ly = clampInt(anchor.y + DY4[ang] * rad + rng.range(-1, 1), 1, ABYSSAL_REGION - 2);
                tryAdd(lx, ly, E_MINNOW);
            }
        }
        // Lone strays drifting between the rocks.
        for (int k = 0; k < 3; ++k) {
            if (!rng.chance(0.4f)) continue;
            const Vec2i p = findFloor();
            if (p.x < 0) continue;
            static const int strays[3] = {E_CRAB, E_MEDUSA, E_MINNOW};
            tryAdd(p.x, p.y, strays[static_cast<size_t>(rng.range(0, 2))]);
        }
    } else {
        // Caves hide small ambush fauna in the dark.
        for (int k = 0, n = rng.range(2, 4); k < n; ++k) {
            const Vec2i p = findFloor();
            if (p.x < 0) continue;
            static const int cavePool[4] = {E_LURKFIN, E_PROWLER, E_CRAB, E_MINNOW};
            tryAdd(p.x, p.y, cavePool[static_cast<size_t>(rng.range(0, 3))]);
        }
    }
}

Vec2i AbyssalWorld::pickLanding(RNG& rng) const {
    for (int attempt = 0; attempt < 256; ++attempt) {
        const int rx = rng.range(0, ABYSSAL_REGION_COLS - 1);
        const int ry = rng.range(0, ABYSSAL_REGION_COLS - 1);
        if (regionKind(rx, ry) != RegionKind::Plain) continue;
        const RegionData& data = regionData(rx, ry);
        for (int t = 0; t < 80; ++t) {
            const int lx = rng.range(6, ABYSSAL_REGION - 7), ly = rng.range(6, ABYSSAL_REGION - 7);
            const int wx = rx * ABYSSAL_REGION + lx, wy = ry * ABYSSAL_REGION + ly;
            if (wx < 8 || wy < 8 || wx >= ABYSSAL_WORLD_SIZE - 8 || wy >= ABYSSAL_WORLD_SIZE - 8) continue;
            const Tile& tile = data.tiles[static_cast<size_t>(ly * ABYSSAL_REGION + lx)];
            if (tile.type != TileType::Floor || tile.obj != ObjType::None) continue;
            int open = 0;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                    const Tile& n = data.tiles[static_cast<size_t>(
                        clampInt(ly + dy, 0, ABYSSAL_REGION - 1) * ABYSSAL_REGION + clampInt(lx + dx, 0, ABYSSAL_REGION - 1))];
                    if (n.walkable()) ++open;
                }
            if (open < 16) continue;
            return Vec2i{wx, wy};
        }
    }
    // Guaranteed fallback: the first free floor of the first plain region.
    for (int ry = 0; ry < ABYSSAL_REGION_COLS; ++ry)
        for (int rx = 0; rx < ABYSSAL_REGION_COLS; ++rx) {
            if (regionKind(rx, ry) != RegionKind::Plain) continue;
            const RegionData& data = regionData(rx, ry);
            for (int i = 0; i < static_cast<int>(data.tiles.size()); ++i)
                if (data.tiles[static_cast<size_t>(i)].type == TileType::Floor &&
                    data.tiles[static_cast<size_t>(i)].obj == ObjType::None) {
                    const int wx = rx * ABYSSAL_REGION + i % ABYSSAL_REGION;
                    const int wy = ry * ABYSSAL_REGION + i / ABYSSAL_REGION;
                    if (wx >= 8 && wy >= 8 && wx < ABYSSAL_WORLD_SIZE - 8 && wy < ABYSSAL_WORLD_SIZE - 8)
                        return Vec2i{wx, wy};
                }
        }
    return Vec2i{64, 64};
}

void AbyssalWorld::materializeWindow(Level& lv, int centerWx, int centerWy,
                                     std::vector<AbyssalSpawn>& spawns) const {
    int ox = clampInt(centerWx - ABYSSAL_WINDOW_W / 2, 0, ABYSSAL_WORLD_SIZE - ABYSSAL_WINDOW_W);
    int oy = clampInt(centerWy - ABYSSAL_WINDOW_H / 2, 0, ABYSSAL_WORLD_SIZE - ABYSSAL_WINDOW_H);
    ox &= ~15;
    oy &= ~15;
    lv.w = ABYSSAL_WINDOW_W;
    lv.h = ABYSSAL_WINDOW_H;
    lv.originX = ox;
    lv.originY = oy;
    lv.rooms.clear();
    lv.tiles.assign(static_cast<size_t>(ABYSSAL_WINDOW_W * ABYSSAL_WINDOW_H), Tile{});  // defaults to Wall

    const int cw0 = ox / ABYSSAL_CHUNK, cw1 = (ox + ABYSSAL_WINDOW_W - 1) / ABYSSAL_CHUNK;
    const int ch0 = oy / ABYSSAL_CHUNK, ch1 = (oy + ABYSSAL_WINDOW_H - 1) / ABYSSAL_CHUNK;
    std::vector<Tile> chunkBuf;
    for (int cy = ch0; cy <= ch1; ++cy) {
        for (int cx = cw0; cx <= cw1; ++cx) {
            auto stored = chunks_.find(chunkKey(cx, cy));
            if (stored != chunks_.end()) {
                chunkBuf = stored->second.tiles;
            } else {
                const RegionData& rd = regionData(cx / 2, cy / 2);
                const int rx0 = (cx % 2) * ABYSSAL_CHUNK, ry0 = (cy % 2) * ABYSSAL_CHUNK;
                chunkBuf.assign(static_cast<size_t>(ABYSSAL_CHUNK * ABYSSAL_CHUNK), Tile{});
                for (int ly = 0; ly < ABYSSAL_CHUNK; ++ly)
                    for (int lx = 0; lx < ABYSSAL_CHUNK; ++lx)
                        chunkBuf[static_cast<size_t>(ly * ABYSSAL_CHUNK + lx)] =
                            rd.tiles[static_cast<size_t>((ry0 + ly) * ABYSSAL_REGION + (rx0 + lx))];
            }
            for (int ly = 0; ly < ABYSSAL_CHUNK; ++ly) {
                const int wy = cy * ABYSSAL_CHUNK + ly;
                if (wy < oy || wy >= oy + ABYSSAL_WINDOW_H || wy >= ABYSSAL_WORLD_SIZE) continue;
                for (int lx = 0; lx < ABYSSAL_CHUNK; ++lx) {
                    const int wx = cx * ABYSSAL_CHUNK + lx;
                    if (wx < ox || wx >= ox + ABYSSAL_WINDOW_W || wx >= ABYSSAL_WORLD_SIZE) continue;
                    Tile t = chunkBuf[static_cast<size_t>(ly * ABYSSAL_CHUNK + lx)];
                    t.flags &= TF_KNOWN;  // visibility and sonar are per-dive state
                    lv.at(wx - ox, wy - oy) = t;
                }
            }
        }
    }

    spawns.clear();
    const int r0x = ox / ABYSSAL_REGION, r1x = (ox + ABYSSAL_WINDOW_W - 1) / ABYSSAL_REGION;
    const int r0y = oy / ABYSSAL_REGION, r1y = (oy + ABYSSAL_WINDOW_H - 1) / ABYSSAL_REGION;
    const Rect windowWorld(static_cast<float>(ox), static_cast<float>(oy),
                           static_cast<float>(ABYSSAL_WINDOW_W), static_cast<float>(ABYSSAL_WINDOW_H));
    for (int ryy = r0y; ryy <= r1y; ++ryy) {
        for (int rxx = r0x; rxx <= r1x; ++rxx) {
            if (regionKind(rxx, ryy) == RegionKind::Ark && !arkCleared(rxx, ryy)) {
                const RegionData& rd = regionData(rxx, ryy);
                for (const AbyssalSpawn& b : rd.bosses)
                    if (b.wx >= ox && b.wx < ox + ABYSSAL_WINDOW_W && b.wy >= oy && b.wy < oy + ABYSSAL_WINDOW_H)
                        spawns.push_back(b);
            }
            regionFauna(rxx, ryy, windowWorld, spawns);
        }
    }
}

void AbyssalWorld::flushWindow(const Level& lv) {
    if (lv.w != ABYSSAL_WINDOW_W || lv.h != ABYSSAL_WINDOW_H) return;
    const int ox = lv.originX, oy = lv.originY;
    const int cw0 = ox / ABYSSAL_CHUNK, cw1 = (ox + ABYSSAL_WINDOW_W - 1) / ABYSSAL_CHUNK;
    const int ch0 = oy / ABYSSAL_CHUNK, ch1 = (oy + ABYSSAL_WINDOW_H - 1) / ABYSSAL_CHUNK;
    for (int cy = ch0; cy <= ch1; ++cy) {
        for (int cx = cw0; cx <= cw1; ++cx) {
            std::vector<Tile> chunkBuf(static_cast<size_t>(ABYSSAL_CHUNK * ABYSSAL_CHUNK), Tile{});
            bool known = false;
            auto stored = chunks_.find(chunkKey(cx, cy));
            if (stored != chunks_.end()) chunkBuf = stored->second.tiles;
            for (int ly = 0; ly < ABYSSAL_CHUNK; ++ly) {
                const int wy = cy * ABYSSAL_CHUNK + ly;
                if (wy < oy || wy >= oy + ABYSSAL_WINDOW_H) continue;
                for (int lx = 0; lx < ABYSSAL_CHUNK; ++lx) {
                    const int wx = cx * ABYSSAL_CHUNK + lx;
                    if (wx < ox || wx >= ox + ABYSSAL_WINDOW_W) continue;
                    Tile t = lv.at(wx - ox, wy - oy);
                    t.flags &= TF_KNOWN;
                    known = known || (t.flags & TF_KNOWN) != 0;
                    chunkBuf[static_cast<size_t>(ly * ABYSSAL_CHUNK + lx)] = t;
                }
            }
            if (known) chunks_[chunkKey(cx, cy)] = ChunkData{chunkBuf};
        }
    }
}

std::optional<Landmark> AbyssalWorld::nearestUndiscovered(int wx, int wy, int maxDist,
                                                          LandmarkKind kind) const {
    const int crx = clampInt(wx / ABYSSAL_REGION, 0, ABYSSAL_REGION_COLS - 1);
    const int cry = clampInt(wy / ABYSSAL_REGION, 0, ABYSSAL_REGION_COLS - 1);
    const int maxRing = maxDist / ABYSSAL_REGION + 2;
    std::optional<Landmark> best;
    int bestDist = maxDist + 1;
    for (int ring = 0; ring <= maxRing; ++ring) {
        for (int dy = -ring; dy <= ring; ++dy) {
            for (int dx = -ring; dx <= ring; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != ring) continue;
                const int rx = crx + dx, ry = cry + dy;
                if (rx < 0 || ry < 0 || rx >= ABYSSAL_REGION_COLS || ry >= ABYSSAL_REGION_COLS) continue;
                if (discovered(rx, ry)) continue;
                const RegionKind k = regionKind(rx, ry);
                const LandmarkKind lmKind = k == RegionKind::Ark ? LandmarkKind::Ark : LandmarkKind::Cave;
                if (k == RegionKind::Plain || lmKind != kind) continue;
                const RegionData& rd = regionData(rx, ry);
                Landmark lm;
                lm.wx = rd.entrance.x;
                lm.wy = rd.entrance.y;
                lm.rx = rx;
                lm.ry = ry;
                lm.kind = lmKind;
                const int d = std::abs(lm.wx - wx) + std::abs(lm.wy - wy);
                if (d < bestDist) {
                    bestDist = d;
                    best = lm;
                }
            }
        }
    }
    return best;
}

void AbyssalWorld::discover(int rx, int ry) {
    if (discovered_.insert(regionKey(rx, ry)).second) {
        const RegionData& rd = regionData(rx, ry);
        discoveredPos_[regionKey(rx, ry)] = Vec2i{rd.entrance.x, rd.entrance.y};
    }
}
bool AbyssalWorld::discovered(int rx, int ry) const { return discovered_.count(regionKey(rx, ry)) > 0; }
void AbyssalWorld::markArkCleared(int rx, int ry) { clearedArks_.insert(regionKey(rx, ry)); }
bool AbyssalWorld::arkCleared(int rx, int ry) const { return clearedArks_.count(regionKey(rx, ry)) > 0; }
int AbyssalWorld::discoveredCount(LandmarkKind kind) const {
    int n = 0;
    for (uint64_t key : discovered_) {
        const int rx = static_cast<int>(key >> 16), ry = static_cast<int>(key & 0xffff);
        const RegionKind k = regionKind(rx, ry);
        if ((kind == LandmarkKind::Ark && k == RegionKind::Ark) ||
            (kind == LandmarkKind::Cave && k == RegionKind::Cave))
            ++n;
    }
    return n;
}

const Tile* AbyssalWorld::worldTileIfVisited(int wx, int wy) const {
    if (wx < 0 || wy < 0 || wx >= ABYSSAL_WORLD_SIZE || wy >= ABYSSAL_WORLD_SIZE) return nullptr;
    auto it = chunks_.find(chunkKey(wx / ABYSSAL_CHUNK, wy / ABYSSAL_CHUNK));
    if (it == chunks_.end()) return nullptr;
    return &it->second.tiles[static_cast<size_t>((wy % ABYSSAL_CHUNK) * ABYSSAL_CHUNK + (wx % ABYSSAL_CHUNK))];
}

LandmarkKind AbyssalWorld::discoveredKind(uint64_t key) const {
    return regionKind(static_cast<int>(key >> 16), static_cast<int>(key & 0xffff)) == RegionKind::Ark
               ? LandmarkKind::Ark
               : LandmarkKind::Cave;
}

std::vector<uint64_t> AbyssalWorld::visitedChunkKeys() const {
    std::vector<uint64_t> keys;
    keys.reserve(chunks_.size());
    for (const auto& entry : chunks_) keys.push_back(entry.first);
    return keys;
}

bool AbyssalWorld::save(const std::string& path) const {
    if (!valid()) return false;
    std::string out;
    out += "TABW";
    appendU32(out, 1);  // version
    appendU64(out, seed_);
    appendU32(out, static_cast<uint32_t>(ABYSSAL_WORLD_SIZE));
    appendU32(out, static_cast<uint32_t>(discovered_.size()));
    for (uint64_t k : discovered_) {
        appendU32(out, static_cast<uint32_t>(k));
        const Vec2i p = discoveredPos_.count(k) ? discoveredPos_.at(k) : Vec2i{0, 0};
        appendU32(out, static_cast<uint32_t>(p.x));
        appendU32(out, static_cast<uint32_t>(p.y));
    }
    appendU32(out, static_cast<uint32_t>(clearedArks_.size()));
    for (uint64_t k : clearedArks_) appendU32(out, static_cast<uint32_t>(k));
    appendU32(out, static_cast<uint32_t>(chunks_.size()));
    for (const auto& entry : chunks_) {
        appendU32(out, static_cast<uint32_t>(entry.first >> 16));
        appendU32(out, static_cast<uint32_t>(entry.first & 0xffff));
        std::string rle;
        rleChunk(entry.second.tiles, rle);
        appendU32(out, static_cast<uint32_t>(rle.size()));
        out += rle;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(out.data(), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(f);
}

bool AbyssalWorld::load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string in((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t pos = 0;
    if (in.size() < 20 || in.compare(0, 4, "TABW") != 0) return false;
    pos = 4;
    const uint32_t version = readU32(in, pos);
    const uint64_t seed = readU64(in, pos);
    const uint32_t size = readU32(in, pos);
    if (version != 1 || size != static_cast<uint32_t>(ABYSSAL_WORLD_SIZE) || seed == 0) return false;

    std::unordered_set<uint64_t> discovered;
    std::unordered_map<uint64_t, Vec2i> discoveredPos;
    std::unordered_set<uint64_t> cleared;
    std::unordered_map<uint64_t, ChunkData> chunks;
    uint32_t count = readU32(in, pos);
    for (uint32_t i = 0; i < count && pos + 12 <= in.size(); ++i) {
        const uint32_t key = readU32(in, pos);
        const uint32_t px = readU32(in, pos);
        const uint32_t py = readU32(in, pos);
        discovered.insert(key);
        discoveredPos[key] = Vec2i{static_cast<int>(px), static_cast<int>(py)};
    }
    count = readU32(in, pos);
    for (uint32_t i = 0; i < count && pos + 4 <= in.size(); ++i) cleared.insert(readU32(in, pos));
    count = readU32(in, pos);
    std::vector<Tile> tiles;
    for (uint32_t i = 0; i < count; ++i) {
        if (pos + 12 > in.size()) return false;
        const uint32_t cx = readU32(in, pos);
        const uint32_t cy = readU32(in, pos);
        const uint32_t len = readU32(in, pos);
        if (pos + len > in.size()) return false;
        std::string rle = in.substr(pos, len);
        pos += len;
        size_t rpos = 0;
        if (!unrleChunk(rle, rpos, tiles)) return false;
        chunks[chunkKey(static_cast<int>(cx), static_cast<int>(cy))] = ChunkData{tiles};
    }

    seed_ = seed;
    discovered_.swap(discovered);
    discoveredPos_.swap(discoveredPos);
    clearedArks_.swap(cleared);
    chunks_.swap(chunks);
    regionCache_.clear();
    return true;
}

}  // namespace triton
