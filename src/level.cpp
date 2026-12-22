#include "level.h"

#include "data.h"
#include "debug.h"

#include <algorithm>
#include <limits>
#include <queue>

namespace triton {

namespace {

constexpr int INF_DIST = 1000000000;
const int DX4[4] = {1, -1, 0, 0};
const int DY4[4] = {0, 0, 1, -1};
const int DX8[8] = {1, -1, 0, 0, 1, 1, -1, -1};
const int DY8[8] = {0, 0, 1, -1, 1, -1, 1, -1};

const char* layoutDebugName(LayoutKind layout) {
    switch (layout) {
        case LayoutKind::Rooms: return "rooms";
        case LayoutKind::Caves: return "caves";
        case LayoutKind::Tunnels: return "tunnels";
    }
    return "?";
}

void carveCell(Level& lv, int x, int y) {
    if (x <= 0 || y <= 0 || x >= lv.w - 1 || y >= lv.h - 1) return;
    Tile& t = lv.at(x, y);
    if (t.type == TileType::Wall) t.type = TileType::Floor;
}

void carveRect(Level& lv, int x0, int y0, int x1, int y1) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) carveCell(lv, x, y);
}

void carveH(Level& lv, int x0, int x1, int y) {
    if (x0 > x1) std::swap(x0, x1);
    for (int x = x0; x <= x1; ++x) carveCell(lv, x, y);
}

void carveV(Level& lv, int y0, int y1, int x) {
    if (y0 > y1) std::swap(y0, y1);
    for (int y = y0; y <= y1; ++y) carveCell(lv, x, y);
}

void connectRooms(Level& lv, RNG& rng, const Room& a, const Room& b) {
    int ax = a.cx(), ay = a.cy();
    int bx = b.cx(), by = b.cy();
    if (rng.chance(0.5f)) {
        carveH(lv, ax, bx, ay);
        carveV(lv, ay, by, bx);
    } else {
        carveV(lv, ay, by, ax);
        carveH(lv, ax, bx, by);
    }
}

bool genRooms(Level& lv, RNG& rng, bool final, std::vector<Room>& rooms, int& startX, int& startY) {
    int cols = final ? 3 : (lv.w >= 50 ? rng.range(3, 4) : 3);
    int rows = final ? 2 : rng.range(2, 3);
    const int outer = 2;
    int innerW = lv.w - outer * 2;
    int innerH = lv.h - outer * 2;
    int cellW = innerW / cols;
    int cellH = innerH / rows;
    if (cellW < (final ? 10 : 8) || cellH < (final ? 9 : 7)) return false;
    rooms.clear();
    rooms.resize(static_cast<size_t>(cols * rows));
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            int cellX = outer + c * cellW;
            int cellY = outer + r * cellH;
            int minW = final ? 8 : 4;
            int minH = final ? 6 : 3;
            int pad = final ? 2 : 2;
            int maxW = cellW - pad * 2;
            int maxH = cellH - pad * 2;
            if (maxW < minW) maxW = minW;
            if (maxH < minH) maxH = minH;
            int rw = rng.range(minW, maxW);
            int rh = rng.range(minH, maxH);
            if (final) {
                rw = std::max(rw, 8);
                rh = std::max(rh, 6);
                // Center the final rooms so the boss arena has breathing space.
                int rx = cellX + (cellW - rw) / 2;
                int ry = cellY + (cellH - rh) / 2;
                if (rx < 1) rx = 1;
                if (ry < 1) ry = 1;
                if (rx + rw > lv.w - 1) rw = lv.w - 1 - rx;
                if (ry + rh > lv.h - 1) rh = lv.h - 1 - ry;
                carveRect(lv, rx, ry, rx + rw - 1, ry + rh - 1);
                rooms[static_cast<size_t>(r * cols + c)] = Room{rx, ry, rw, rh};
            } else {
                int rx = cellX + pad + rng.range(0, std::max(0, cellW - pad * 2 - rw));
                int ry = cellY + pad + rng.range(0, std::max(0, cellH - pad * 2 - rh));
                if (rx + rw > lv.w - 1) rx = lv.w - 1 - rw;
                if (ry + rh > lv.h - 1) ry = lv.h - 1 - rh;
                carveRect(lv, rx, ry, rx + rw - 1, ry + rh - 1);
                rooms[static_cast<size_t>(r * cols + c)] = Room{rx, ry, rw, rh};
            }
        }
    }
    // Optional internal pillars for large halls (never on room centre). Corridors are carved
    // afterwards, so a pillar can never cut off a route through the complex.
    if (!final) {
        for (const Room& room : rooms) {
            if (room.w >= 8 && room.h >= 7 && rng.chance(0.55f)) {
                int pillars = rng.range(1, 3);
                for (int k = 0; k < pillars; ++k) {
                    int px = room.x + 2 + rng.range(0, room.w - 5);
                    int py = room.y + 2 + rng.range(0, room.h - 5);
                    if (px == room.cx() && py == room.cy()) continue;
                    Tile& t = lv.at(px, py);
                    if (t.type == TileType::Floor) t.type = TileType::Wall;
                }
            }
        }
    }
    // Connect every neighbouring cell. This gives loops and several routes through the complex.
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const Room& cur = rooms[static_cast<size_t>(r * cols + c)];
            if (c + 1 < cols) connectRooms(lv, rng, cur, rooms[static_cast<size_t>(r * cols + c + 1)]);
            if (r + 1 < rows) connectRooms(lv, rng, cur, rooms[static_cast<size_t>((r + 1) * cols + c)]);
        }
    }
    startX = rooms[0].cx();
    startY = rooms[0].cy();
    return true;
}

bool genCaves(Level& lv, RNG& rng) {
    const int w = lv.w, h = lv.h;
    for (int attempt = 0; attempt < 12; ++attempt) {
        std::vector<uint8_t> cell(static_cast<size_t>(w * h), 0);
        float p = 0.43f + 0.004f * attempt;
        for (int y = 1; y < h - 1; ++y)
            for (int x = 1; x < w - 1; ++x) cell[static_cast<size_t>(y * w + x)] = rng.chance(p) ? 1 : 0;
        for (int iter = 0; iter < 5; ++iter) {
            std::vector<uint8_t> next(static_cast<size_t>(w * h), 0);
            for (int y = 1; y < h - 1; ++y) {
                for (int x = 1; x < w - 1; ++x) {
                    int cnt = 0;
                    for (int k = 0; k < 8; ++k) {
                        int nx = x + DX8[k], ny = y + DY8[k];
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        cnt += cell[static_cast<size_t>(ny * w + nx)] ? 1 : 0;
                    }
                    next[static_cast<size_t>(y * w + x)] = cnt >= 4 ? 1 : 0;
                }
            }
            cell.swap(next);
        }
        // Largest 4-connected floor component.
        std::vector<uint8_t> seen(static_cast<size_t>(w * h), 0);
        std::vector<int> best;
        for (int y = 1; y < h - 1; ++y) {
            for (int x = 1; x < w - 1; ++x) {
                int startIdx = y * w + x;
                if (!cell[static_cast<size_t>(startIdx)] || seen[static_cast<size_t>(startIdx)]) continue;
                std::vector<int> comp;
                std::queue<int> q;
                q.push(startIdx);
                seen[static_cast<size_t>(startIdx)] = 1;
                while (!q.empty()) {
                    int c = q.front();
                    q.pop();
                    comp.push_back(c);
                    int cx = c % w, cy = c / w;
                    for (int k = 0; k < 4; ++k) {
                        int nx = cx + DX4[k], ny = cy + DY4[k];
                        if (nx <= 0 || ny <= 0 || nx >= w - 1 || ny >= h - 1) continue;
                        int ni = ny * w + nx;
                        if (cell[static_cast<size_t>(ni)] && !seen[static_cast<size_t>(ni)]) {
                            seen[static_cast<size_t>(ni)] = 1;
                            q.push(ni);
                        }
                    }
                }
                if (comp.size() > best.size()) best.swap(comp);
            }
        }
        if (best.size() < static_cast<size_t>(w * h) * 0.22f) continue;
        lv.tiles.assign(static_cast<size_t>(w * h), Tile{});
        for (int idx : best) {
            int x = idx % w, y = idx / w;
            lv.at(x, y).type = TileType::Floor;
        }
        return true;
    }
    return false;
}

bool genTunnels(Level& lv, RNG& rng, int& startX, int& startY) {
    const int w = lv.w, h = lv.h;
    int cx = w / 3 + rng.range(-2, 2);
    int cy = h / 2 + rng.range(-2, 2);
    cx = clampInt(cx, 5, w - 6);
    cy = clampInt(cy, 5, h - 6);
    carveRect(lv, cx - 2, cy - 2, cx + 2, cy + 2);
    startX = cx;
    startY = cy;

    auto collectFloors = [&]() {
        std::vector<int> floors;
        for (int y = 1; y < h - 1; ++y)
            for (int x = 1; x < w - 1; ++x)
                if (lv.at(x, y).type == TileType::Floor) floors.push_back(y * w + x);
        return floors;
    };

    int initialWalkers = rng.range(6, 9);
    for (int walker = 0; walker < initialWalkers; ++walker) {
        std::vector<int> floors = collectFloors();
        if (floors.empty()) return false;
        int startIdx;
        if (walker == 0) {
            int ox = rng.range(-2, 2), oy = rng.range(-2, 2);
            startIdx = (cy + oy) * w + (cx + ox);
        } else {
            startIdx = floors[static_cast<size_t>(rng.range(0, static_cast<int>(floors.size()) - 1))];
        }
        int x = startIdx % w, y = startIdx / w;
        if (lv.at(x, y).type != TileType::Floor) {
            x = cx;
            y = cy;
        }
        int dir = rng.range(0, 3);
        int steps = rng.range(45, 88);
        for (int step = 0; step < steps; ++step) {
            if (step > 0 && step % 27 == 0 && rng.chance(0.55f)) {
                carveRect(lv, x - 1, y - 1, x + 1, y + 1);
            }
            if (rng.chance(0.24f)) dir = (dir + (rng.chance(0.5f) ? 1 : 3)) % 4;
            else if (rng.chance(0.07f)) dir = rng.range(0, 3);
            int nx = x + DX4[dir], ny = y + DY4[dir];
            if (nx < 2 || ny < 2 || nx >= w - 2 || ny >= h - 2) {
                dir = rng.range(0, 3);
                nx = x + DX4[dir];
                ny = y + DY4[dir];
                if (nx < 2 || ny < 2 || nx >= w - 2 || ny >= h - 2) continue;
            }
            x = nx;
            y = ny;
            carveCell(lv, x, y);
            if (rng.chance(0.32f)) {
                int side = rng.range(0, 3);
                carveCell(lv, x + DX4[side], y + DY4[side]);
            }
        }
        if (rng.chance(0.7f)) carveRect(lv, x - 1, y - 1, x + 1, y + 1);
    }
    // Guarantee enough open space for objects and encounters.
    int guard = 0;
    while (collectFloors().size() < static_cast<size_t>(w * h) * 0.24f && guard++ < 6) {
        std::vector<int> floors = collectFloors();
        if (floors.empty()) return false;
        int idx = floors[static_cast<size_t>(rng.range(0, static_cast<int>(floors.size()) - 1))];
        int x = idx % w, y = idx / w;
        int dir = rng.range(0, 3);
        for (int step = 0; step < 70; ++step) {
            if (rng.chance(0.25f)) dir = (dir + (rng.chance(0.5f) ? 1 : 3)) % 4;
            int nx = x + DX4[dir], ny = y + DY4[dir];
            if (nx < 2 || ny < 2 || nx >= w - 2 || ny >= h - 2) continue;
            x = nx;
            y = ny;
            carveCell(lv, x, y);
        }
    }
    return true;
}

void chooseCaveStart(Level& lv, RNG& rng) {
    const int w = lv.w, h = lv.h;
    int bestIdx = -1;
    int bestScore = -INF_DIST;
    std::vector<int> ties;
    for (int y = 2; y < h - 2; ++y) {
        for (int x = 2; x < w - 2; ++x) {
            if (lv.at(x, y).type != TileType::Floor) continue;
            int open = 0;
            for (int oy = -2; oy <= 2; ++oy)
                for (int ox = -2; ox <= 2; ++ox) {
                    int nx = x + ox, ny = y + oy;
                    if (lv.walkable(nx, ny)) ++open;
                }
            int centreDist = std::abs(x - w / 2) + std::abs(y - h / 2);
            int score = open * 10 - centreDist * 2 + rng.range(0, 6);
            if (score > bestScore) {
                bestScore = score;
                bestIdx = y * w + x;
            }
        }
    }
    if (bestIdx >= 0) {
        lv.startX = bestIdx % w;
        lv.startY = bestIdx / w;
    }
}

int pickFreeObjectCell(Level& lv, RNG& rng, const std::vector<int>& dist, int startIdx, int exitIdx, int minDist,
                       int exitClear, int spacing, const std::vector<int>& placed, int tries) {
    const int total = lv.w * lv.h;
    for (int t = 0; t < tries; ++t) {
        int i = rng.range(0, total - 1);
        int x = i % lv.w, y = i / lv.w;
        Tile& tile = lv.at(x, y);
        if (tile.type != TileType::Floor || tile.obj != ObjType::None) continue;
        if (i == startIdx || i == exitIdx) continue;
        if (dist[static_cast<size_t>(i)] < minDist) continue;
        if (std::abs(x - lv.exitX) <= exitClear && std::abs(y - lv.exitY) <= exitClear) continue;
        if (std::abs(x - lv.startX) <= 1 && std::abs(y - lv.startY) <= 1) continue;
        bool ok = true;
        for (int p : placed) {
            int dx = std::abs(x - p % lv.w), dy = std::abs(y - p / lv.w);
            if (std::max(dx, dy) < spacing) {
                ok = false;
                break;
            }
        }
        if (ok) return i;
    }
    return -1;
}

bool lavaSafeBand(int y, int h) { return std::abs(y - h / 2) <= 2; }

void resizeLevelWidth(Level& lv, int newW) {
    std::vector<Tile> tiles(static_cast<size_t>(newW * lv.h));
    for (int y = 0; y < lv.h; ++y) {
        for (int x = 0; x < lv.w; ++x) {
            tiles[static_cast<size_t>(y * newW + x)] = lv.tiles[static_cast<size_t>(y * lv.w + x)];
        }
    }
    lv.tiles.swap(tiles);
    lv.w = newW;
}

void lavaInitColumns(Level& lv, RNG& rng, int x0, int x1) {
    for (int x = x0; x <= x1; ++x) {
        for (int y = 0; y < lv.h; ++y) {
            Tile t;
            t.type = (x == 0 || y == 0 || y == lv.h - 1) ? TileType::Wall : TileType::Floor;
            t.variant = pickTileVariant(rng, t.type == TileType::Wall);
            lv.at(x, y) = t;
        }
    }
}

void lavaRockBlob(Level& lv, RNG& rng, int cx, int cy, int rx, int ry) {
    for (int y = cy - ry; y <= cy + ry; ++y) {
        for (int x = cx - rx; x <= cx + rx; ++x) {
            if (x <= 0 || y <= 0 || x >= lv.w - 2 || y >= lv.h - 1) continue;
            if (lavaSafeBand(y, lv.h)) continue;
            float dx = static_cast<float>(x - cx) / static_cast<float>(rx);
            float dy = static_cast<float>(y - cy) / static_cast<float>(ry);
            if (dx * dx + dy * dy > 1.0f) continue;
            Tile& t = lv.at(x, y);
            t.type = TileType::Wall;
            t.obj = ObjType::None;
            t.amount = 0;
            t.variant = pickTileVariant(rng, true);
        }
    }
}

void lavaAddRockBlobs(Level& lv, RNG& rng, int x0, int x1, int count) {
    const int topMax = lv.h / 2 - 4;
    const int bottomMin = lv.h / 2 + 4;
    for (int i = 0; i < count; ++i) {
        int cx = rng.range(x0, x1);
        int cy;
        if (rng.chance(0.5f)) cy = rng.range(2, std::max(2, topMax));
        else cy = rng.range(std::min(lv.h - 4, bottomMin), lv.h - 3);
        int rx = rng.range(2, 5);
        int ry = rng.range(2, 4);
        lavaRockBlob(lv, rng, cx, cy, rx, ry);
    }
}

bool lavaPlaceObject(Level& lv, RNG& rng, ObjType obj, int amount, int x0, int x1) {
    for (int tries = 0; tries < 300; ++tries) {
        int x = rng.range(x0, x1);
        int y = rng.range(1, lv.h - 2);
        Tile& t = lv.at(x, y);
        if (t.type != TileType::Floor || t.obj != ObjType::None) continue;
        if (std::abs(x - lv.startX) <= 2 && std::abs(y - lv.startY) <= 2) continue;
        t.obj = obj;
        t.amount = amount;
        return true;
    }
    return false;
}

}  // namespace

int pickModifierForSector(RNG& rng, int sector) {
    if (sector <= 1) {
        if (rng.chance(0.4f)) return MOD_NONE;
        static const int pool[] = {MOD_ECHO, MOD_STORM, MOD_MIGRATION, MOD_ECHO};
        return pool[rng.range(0, 3)];
    }
    if (rng.chance(0.12f)) return MOD_NONE;
    static const int pool[] = {MOD_DARK, MOD_STORM, MOD_MIGRATION, MOD_ACID, MOD_SIGNAL, MOD_ECHO};
    return pool[rng.range(0, 5)];
}

std::vector<int> computeDistances(const Level& lv, int sx, int sy) {
    std::vector<int> dist(static_cast<size_t>(lv.w * lv.h), INF_DIST);
    if (!lv.walkable(sx, sy)) return dist;
    std::queue<int> q;
    int s = lv.idx(sx, sy);
    dist[static_cast<size_t>(s)] = 0;
    q.push(s);
    while (!q.empty()) {
        int c = q.front();
        q.pop();
        int x = c % lv.w, y = c / lv.w;
        int d = dist[static_cast<size_t>(c)];
        for (int k = 0; k < 4; ++k) {
            int nx = x + DX4[k], ny = y + DY4[k];
            if (!lv.inside(nx, ny) || !lv.at(nx, ny).walkable()) continue;
            int ni = ny * lv.w + nx;
            if (dist[static_cast<size_t>(ni)] > d + 1) {
                dist[static_cast<size_t>(ni)] = d + 1;
                q.push(ni);
            }
        }
    }
    return dist;
}

const char* objectDisplayName(ObjType obj) {
    switch (obj) {
        case ObjType::Tritium: return trc("Тритий");
        case ObjType::Repair: return trc("Ремкомплект");
        case ObjType::Cell: return trc("Энергоячейка");
        case ObjType::Antidote: return trc("Антидот");
        case ObjType::Oxygen: return trc("Кислородный баллон");
        case ObjType::AirPocket: return trc("Воздушный карман");
        case ObjType::Artifact: return trc("Осколок И'Тарров");
        case ObjType::Terminal: return trc("Терминал Древних");
        case ObjType::Exit: return trc("Разлом погружения");
        case ObjType::Core: return trc("Сердце Тритона");
        default: return "—";
    }
}

LevelBuildResult buildLevel(const LevelBuildParams& params) {
    const double buildT0 = dbgClock();
    LevelBuildResult result;
    int biomeId = clampInt(params.biomeId, 0, static_cast<int>(biomeDefs().size()) - 1);
    const BiomeDef& bio = biomeDef(biomeId);
    int sector = std::max(1, params.sector);
    dbgLog(DebugLevel::Info, "level: buildLevel sector=%d biome=%d seed=%llu abyss=%d", sector, biomeId,
           static_cast<unsigned long long>(params.seed), params.abyss ? 1 : 0);
    // In the Abyss the Heart sector is reused as an ordinary (non-final) level:
    // the Maw can still guard the descent, but there is no Core and no ending.
    const bool finalSector = bio.finalSector && !params.abyss;

    RNG meta(static_cast<uint64_t>(params.seed) ^ (0x9e3779b97f4a7c15ULL * static_cast<uint64_t>(sector + 3)));
    int modId = params.forcedModifier >= 0 ? clampInt(params.forcedModifier, 0, MOD_COUNT - 1) : pickModifierForSector(meta, sector);
    std::string title = meta.pick(bio.nameAdj) + " " + meta.pick(bio.nameNoun);
    LayoutKind layout = finalSector ? LayoutKind::Rooms : bio.primaryLayout;
    if (!finalSector && meta.chance(bio.altChance)) layout = bio.altLayout;

    Level lv;
    lv.sector = sector;
    lv.biomeId = biomeId;
    lv.modifierId = modId;
    lv.seed = static_cast<uint32_t>(params.seed);
    lv.name = title;
    lv.finalSector = finalSector;
    if (finalSector) {
        lv.w = 50;
        lv.h = 34;
    } else if (layout == LayoutKind::Rooms) {
        lv.w = 48 + meta.range(0, 4);
        lv.h = 32 + meta.range(0, 3);
    } else if (layout == LayoutKind::Caves) {
        lv.w = 46 + meta.range(0, 6);
        lv.h = 30 + meta.range(0, 4);
    } else {
        lv.w = 46 + meta.range(0, 4);
        lv.h = 30 + meta.range(0, 2);
    }
    dbgLog(DebugLevel::Info, "level: title=\"%s\" layout=%s size=%dx%d modifier=%d final=%d", lv.name.c_str(),
           layoutDebugName(layout), lv.w, lv.h, modId, finalSector ? 1 : 0);

    uint64_t layoutSeed = meta.nextU64();
    RNG rng(layoutSeed);
    bool built = false;
    int attempts = 0;
    for (int attempt = 0; attempt < 8 && !built; ++attempt) {
        ++attempts;
        rng = RNG(layoutSeed + static_cast<uint64_t>(attempt) * 0x9e3779b97f4a7c15ULL + 101);
        lv.tiles.assign(static_cast<size_t>(lv.w * lv.h), Tile{});
        lv.rooms.clear();
        lv.startX = lv.startY = lv.exitX = lv.exitY = 0;
        if (layout == LayoutKind::Rooms) {
            built = genRooms(lv, rng, finalSector, lv.rooms, lv.startX, lv.startY);
        } else if (layout == LayoutKind::Caves) {
            built = genCaves(lv, rng);
        } else {
            built = genTunnels(lv, rng, lv.startX, lv.startY);
        }
        if (built) {
            int open = 0;
            for (const Tile& tile : lv.tiles) open += tile.walkable() ? 1 : 0;
            if (static_cast<float>(open) / static_cast<float>(lv.w * lv.h) < 0.17f) built = false;
        }
    }
    if (!built) {
        dbgLog(DebugLevel::Warn, "level: layout generation failed after %d attempt(s), falling back to rooms",
               attempts);
        layout = LayoutKind::Rooms;
        lv.tiles.assign(static_cast<size_t>(lv.w * lv.h), Tile{});
        lv.rooms.clear();
        rng = RNG(layoutSeed + 424242ULL);
        built = genRooms(lv, rng, false, lv.rooms, lv.startX, lv.startY);
    }
    if (!built) {
        dbgLog(DebugLevel::Error, "level: fallback layout failed, using an open box map");
        // Extremely unlikely, but never return an unusable map.
        lv.tiles.assign(static_cast<size_t>(lv.w * lv.h), Tile{});
        carveRect(lv, 2, 2, lv.w - 3, lv.h - 3);
        lv.startX = 3;
        lv.startY = 3;
        lv.rooms = {Room{2, 2, lv.w - 4, lv.h - 4}};
        layout = LayoutKind::Rooms;
    }
    dbgLog(DebugLevel::Info, "level: terrain ready after %d attempt(s), layout=%s rooms=%zu", attempts,
           layoutDebugName(layout), lv.rooms.size());
    if (layout == LayoutKind::Caves) chooseCaveStart(lv, rng);
    if (lv.at(lv.startX, lv.startY).type != TileType::Floor) {
        // Find any floor cell for the start.
        bool found = false;
        for (int y = 1; y < lv.h - 1 && !found; ++y)
            for (int x = 1; x < lv.w - 1 && !found; ++x)
                if (lv.at(x, y).type == TileType::Floor) {
                    lv.startX = x;
                    lv.startY = y;
                    found = true;
                }
    }

    std::vector<int> dist = computeDistances(lv, lv.startX, lv.startY);
    const int startIdx = lv.idx(lv.startX, lv.startY);

    // Choose the objective tile farthest from the start.
    if (layout == LayoutKind::Rooms && !lv.rooms.empty()) {
        int best = -1;
        int bestDist = -1;
        for (const Room& room : lv.rooms) {
            int cx = room.cx(), cy = room.cy();
            if (!lv.walkable(cx, cy)) continue;
            if (cx == lv.startX && cy == lv.startY) continue;
            if (finalSector && (room.w < 8 || room.h < 6)) continue;
            int d = dist[static_cast<size_t>(lv.idx(cx, cy))];
            if (d >= INF_DIST) continue;
            if (d > bestDist) {
                bestDist = d;
                best = lv.idx(cx, cy);
            }
        }
        if (best < 0) {
            for (int y = 1; y < lv.h - 1; ++y)
                for (int x = 1; x < lv.w - 1; ++x) {
                    int d = dist[static_cast<size_t>(lv.idx(x, y))];
                    if (d < INF_DIST && d > bestDist && !(x == lv.startX && y == lv.startY)) {
                        bestDist = d;
                        best = lv.idx(x, y);
                    }
                }
        }
        if (best >= 0) {
            lv.exitX = best % lv.w;
            lv.exitY = best / lv.w;
        }
    } else {
        std::vector<int> cells;
        for (int i = 0; i < lv.w * lv.h; ++i) {
            if (dist[static_cast<size_t>(i)] >= INF_DIST) continue;
            cells.push_back(i);
        }
        std::sort(cells.begin(), cells.end(), [&](int a, int b) {
            return dist[static_cast<size_t>(a)] > dist[static_cast<size_t>(b)];
        });
        if (!cells.empty()) {
            int pick = cells[static_cast<size_t>(rng.range(0, std::min<int>(7, static_cast<int>(cells.size()) - 1)))];
            lv.exitX = pick % lv.w;
            lv.exitY = pick / lv.w;
        }
    }
    if (lv.exitX == lv.startX && lv.exitY == lv.startY) {
        // Safety fallback: choose any other reachable floor.
        for (int y = 1; y < lv.h - 1; ++y)
            for (int x = 1; x < lv.w - 1; ++x)
                if (lv.walkable(x, y) && !(x == lv.startX && y == lv.startY)) {
                    lv.exitX = x;
                    lv.exitY = y;
                    y = lv.h;
                    break;
                }
    }
    const int exitIdx = lv.idx(lv.exitX, lv.exitY);

    // ---------------------------------------------------------------------
    // Hazards: water, acid, vents.
    // ---------------------------------------------------------------------
    auto blobAllowed = [&](int x, int y) {
        if (lv.at(x, y).type != TileType::Floor) return false;
        int d = dist[static_cast<size_t>(lv.idx(x, y))];
        if (d >= INF_DIST) return false;
        if (x == lv.exitX && y == lv.exitY) return false;
        if (std::abs(x - lv.exitX) <= 2 && std::abs(y - lv.exitY) <= 2) return false;
        if (std::abs(x - lv.startX) <= 2 && std::abs(y - lv.startY) <= 2) return false;
        return true;
    };
    auto growBlob = [&](int sx, int sy, int targetSize, TileType newType) {
        if (!blobAllowed(sx, sy)) return;
        std::vector<int> blob;
        std::vector<uint8_t> in(static_cast<size_t>(lv.w * lv.h), 0);
        lv.at(sx, sy).type = newType;
        blob.push_back(lv.idx(sx, sy));
        in[static_cast<size_t>(blob.back())] = 1;
        for (int k = 0; k < targetSize * 8 && static_cast<int>(blob.size()) < targetSize; ++k) {
            int c = blob[static_cast<size_t>(rng.range(0, static_cast<int>(blob.size()) - 1))];
            int cx = c % lv.w, cy = c / lv.w;
            int dir = rng.range(0, 3);
            int nx = cx + DX4[dir], ny = cy + DY4[dir];
            if (nx < 1 || ny < 1 || nx >= lv.w - 1 || ny >= lv.h - 1) continue;
            int ni = lv.idx(nx, ny);
            if (in[static_cast<size_t>(ni)]) continue;
            if (!blobAllowed(nx, ny)) continue;
            lv.at(nx, ny).type = newType;
            blob.push_back(ni);
            in[static_cast<size_t>(ni)] = 1;
        }
    };
    int waterBlobs = bio.waterBlobs + (layout == LayoutKind::Caves ? 1 : 0);
    for (int b = 0; b < waterBlobs; ++b) {
        for (int t = 0; t < 60; ++t) {
            int i = rng.range(0, lv.w * lv.h - 1);
            int x = i % lv.w, y = i / lv.w;
            if (blobAllowed(x, y)) {
                growBlob(x, y, rng.range(3, 8), TileType::Water);
                break;
            }
        }
    }
    int acidBlobs = bio.acidBlobs + (modId == MOD_ACID ? 3 : 0);
    if (modId == MOD_NONE) acidBlobs = std::max(0, acidBlobs - 1);
    for (int b = 0; b < acidBlobs; ++b) {
        for (int t = 0; t < 60; ++t) {
            int i = rng.range(0, lv.w * lv.h - 1);
            int x = i % lv.w, y = i / lv.w;
            if (blobAllowed(x, y)) {
                growBlob(x, y, rng.range(2, 5) + (modId == MOD_ACID ? 2 : 0), TileType::Acid);
                break;
            }
        }
    }
    int ventSpots = bio.ventSpots + (modId == MOD_ACID ? 1 : 0);
    for (int v = 0; v < ventSpots * 12 && ventSpots > 0; ++v) {
        int i = rng.range(0, lv.w * lv.h - 1);
        int x = i % lv.w, y = i / lv.w;
        if (lv.at(x, y).type != TileType::Floor) continue;
        int dir = rng.range(0, 3);
        int nx = x + DX4[dir], ny = y + DY4[dir];
        if (nx <= 0 || ny <= 0 || nx >= lv.w - 1 || ny >= lv.h - 1) continue;
        Tile& w = lv.at(nx, ny);
        if (w.type == TileType::Wall) {
            w.type = TileType::Vent;
            --ventSpots;
        }
    }

    // Tile variants after the terrain has settled.
    for (int i = 0; i < lv.w * lv.h; ++i) {
        Tile& t = lv.tiles[static_cast<size_t>(i)];
        if (t.type == TileType::Floor || t.type == TileType::Wall || t.type == TileType::Vent) {
            t.variant = t.type == TileType::Vent ? static_cast<uint8_t>(rng.range(0, 7))
                                                 : pickTileVariant(rng, t.type == TileType::Wall);
        } else {
            t.variant = 0;
        }
    }

    // ---------------------------------------------------------------------
    // Objects: exit/core, terminals, tritium, supplies.
    // ---------------------------------------------------------------------
    std::vector<int> placed;
    Tile& exitTile = lv.at(lv.exitX, lv.exitY);
    exitTile.obj = finalSector ? ObjType::Core : ObjType::Exit;
    exitTile.amount = 0;
    placed.push_back(exitIdx);

    auto placeObject = [&](ObjType obj, int amount, int minDist, int exitClear, int spacing, int tries) {
        int i = pickFreeObjectCell(lv, rng, dist, startIdx, exitIdx, minDist, exitClear, spacing, placed, tries);
        if (i < 0) return -1;
        lv.tiles[static_cast<size_t>(i)].obj = obj;
        lv.tiles[static_cast<size_t>(i)].amount = amount;
        placed.push_back(i);
        return i;
    };

    int terminalCount = 1 + bio.extraTerminals + (modId == MOD_SIGNAL ? 1 : 0);
    for (int i = 0; i < terminalCount; ++i) placeObject(ObjType::Terminal, 0, 4, 2, 5, 900);

    // The Abyss repeats the nine biomes forever, so density and loot have to be
    // capped; their quality can keep growing with depth.
    int depthTier = params.abyss ? std::min(sector / 3, 12) : sector / 3;
    int nodeCount = bio.tritiumNodes + depthTier + (modId == MOD_STORM ? 2 : 0) + (modId == MOD_MIGRATION ? 2 : 0);
    nodeCount = std::min(nodeCount, 48);
    float yield = bio.tritiumYield * (0.8f + 0.08f * std::min(sector, 100)) * (modId == MOD_STORM ? 1.5f : 1.0f);
    for (int i = 0; i < nodeCount; ++i) {
        int amount = std::max(1, static_cast<int>(std::lround(rng.range(1, 3) * yield)));
        int cell = placeObject(ObjType::Tritium, amount, 2, 1, 2, 400);
        if (cell < 0) cell = placeObject(ObjType::Tritium, amount, 1, 0, 1, 400);
        if (cell < 0) break;
    }

    int repairCount = 1 + rng.range(0, 1) + (sector <= 2 ? 1 : 0);
    int cellCount = 1 + rng.range(0, 1);
    int antidoteCount = rng.chance(0.6f) ? 1 : 0;
    int oxygenCount = 2 + rng.range(0, 1) + (sector <= 2 ? 1 : 0) + (finalSector ? 1 : 0);
    int pocketCount = 1 + (rng.chance(0.5f) ? 1 : 0);
    for (int i = 0; i < repairCount; ++i) placeObject(ObjType::Repair, 1, 2, 1, 2, 500);
    for (int i = 0; i < cellCount; ++i) placeObject(ObjType::Cell, 1, 2, 1, 2, 500);
    for (int i = 0; i < antidoteCount; ++i) placeObject(ObjType::Antidote, 1, 2, 1, 2, 500);
    for (int i = 0; i < oxygenCount; ++i) placeObject(ObjType::Oxygen, 1, 2, 1, 2, 600);
    for (int i = 0; i < pocketCount; ++i)
        placeObject(ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES), 3, 1, 3, 700);
    float artifactChance = finalSector ? 0.3f : (params.abyss ? 0.65f : 0.4f);
    if (rng.chance(artifactChance)) placeObject(ObjType::Artifact, 1, 3, 2, 3, 700);

    // ---------------------------------------------------------------------
    // Enemy spawns.
    // ---------------------------------------------------------------------
    std::vector<SpawnInfo> spawns;
    std::vector<uint8_t> occupied(static_cast<size_t>(lv.w * lv.h), 0);
    auto cellIsFreeFloor = [&](int i, int minDist) {
        if (i < 0 || i >= lv.w * lv.h) return false;
        int x = i % lv.w, y = i / lv.w;
        const Tile& t = lv.at(x, y);
        if (t.type != TileType::Floor || t.obj != ObjType::None) return false;
        if (i == startIdx || i == exitIdx) return false;
        if (occupied[static_cast<size_t>(i)]) return false;
        if (minDist > 0 && dist[static_cast<size_t>(i)] < minDist) return false;
        return true;
    };
    auto findFreeCell = [&](const std::vector<int>& candidates, int minDist) {
        for (int c : candidates) {
            if (cellIsFreeFloor(c, minDist)) return c;
        }
        return -1;
    };
    auto addSpawn = [&](int enemyId, int i, bool disguised, bool boss, bool elite) {
        SpawnInfo sp;
        sp.enemyId = enemyId;
        sp.x = i % lv.w;
        sp.y = i / lv.w;
        sp.disguised = disguised;
        sp.boss = boss;
        sp.elite = elite;
        occupied[static_cast<size_t>(i)] = 1;
        spawns.push_back(sp);
        return static_cast<int>(spawns.size()) - 1;
    };

    std::vector<int> floorOrder;
    for (int i = 0; i < lv.w * lv.h; ++i) floorOrder.push_back(i);
    rng.shuffle(floorOrder);

    int bossSpawnIndex = -1;
    int bossCell = -1;
    if (bio.bossId >= 0) {
        std::vector<int> nearExit;
        for (int dy = -3; dy <= 4; ++dy) {
            for (int dx = -3; dx <= 4; ++dx) {
                int x = lv.exitX + dx, y = lv.exitY + dy;
                if (!lv.inside(x, y)) continue;
                int i = lv.idx(x, y);
                if (cellIsFreeFloor(i, 4)) nearExit.push_back(i);
            }
        }
        rng.shuffle(nearExit);
        bossCell = findFreeCell(nearExit, 4);
        if (bossCell < 0) bossCell = findFreeCell(floorOrder, 6);
        if (bossCell < 0) bossCell = findFreeCell(floorOrder, 0);
        if (bossCell >= 0) {
            bossSpawnIndex = addSpawn(bio.bossId, bossCell, false, true, false);
            // Boss guards.
            std::vector<int> guards;
            int bx = bossCell % lv.w, by = bossCell / lv.w;
            for (int dy = -3; dy <= 3; ++dy)
                for (int dx = -3; dx <= 3; ++dx) {
                    int x = bx + dx, y = by + dy;
                    if (!lv.inside(x, y) || (dx == 0 && dy == 0)) continue;
                    int i = lv.idx(x, y);
                    if (cellIsFreeFloor(i, 4)) guards.push_back(i);
                }
            rng.shuffle(guards);
            for (int k = 0; k < 2 && k < static_cast<int>(guards.size()); ++k) {
                if (!cellIsFreeFloor(guards[static_cast<size_t>(k)], 4)) continue;
                int guardId = bio.enemyPool.empty() ? E_DRONE : rng.pick(bio.enemyPool);
                if (enemyDef(guardId).boss || enemyDef(guardId).elite) guardId = E_DRONE;
                addSpawn(guardId, guards[static_cast<size_t>(k)], false, false, false);
            }
        }
    }

    if (bio.eliteId >= 0) {
        // Prefer a far corner for the elite encounter.
        std::vector<int> sorted = floorOrder;
        std::sort(sorted.begin(), sorted.end(), [&](int a, int b) {
            return dist[static_cast<size_t>(a)] > dist[static_cast<size_t>(b)];
        });
        int eliteCell = findFreeCell(sorted, 8);
        if (eliteCell < 0) eliteCell = findFreeCell(floorOrder, 5);
        if (eliteCell >= 0) addSpawn(bio.eliteId, eliteCell, false, false, true);
    }

    int regularCount = std::max(5, bio.enemyBase - 1) + depthTier + rng.range(0, 1) + (modId == MOD_STORM ? 1 : 0) +
                       (modId == MOD_MIGRATION ? 4 : 0);
    regularCount = std::min(regularCount, 30);
    // MOD_NONE is the "Штиль" (calm) sector anomaly: it is a real modifier, not
    // an absence of one, so it thins out the fauna instead of doing nothing.
    if (modId == MOD_NONE) regularCount = std::max(4, regularCount - 2);
    const auto& pool = bio.enemyPool;
    if (!pool.empty()) {
        for (int k = 0; k < regularCount; ++k) {
            std::vector<int> cands = floorOrder;
            rng.shuffle(cands);
            int cell = findFreeCell(cands, 8);
            if (cell < 0) cell = findFreeCell(cands, 5);
            if (cell < 0) cell = findFreeCell(cands, 0);
            if (cell < 0) break;
            int enemyId = pool[static_cast<size_t>(rng.range(0, static_cast<int>(pool.size()) - 1))];
            addSpawn(enemyId, cell, false, false, false);
            if (enemyDef(enemyId).canSwarm) {
                int extra = rng.range(0, 1);
                int cx = cell % lv.w, cy = cell / lv.w;
                for (int e = 0; e < extra; ++e) {
                    int found = -1;
                    for (int attempt = 0; attempt < 24 && found < 0; ++attempt) {
                        int nx = cx + rng.range(-2, 2), ny = cy + rng.range(-2, 2);
                        if (!lv.inside(nx, ny)) continue;
                        int ni = lv.idx(nx, ny);
                        if (cellIsFreeFloor(ni, 6)) found = ni;
                    }
                    if (found >= 0) addSpawn(enemyId, found, false, false, false);
                }
            }
        }
    }

    int mimicAttempts = 1 + (sector >= 4 ? 1 : 0) + (sector >= 7 ? 1 : 0);
    for (int m = 0; m < mimicAttempts; ++m) {
        if (!rng.chance(0.75f)) continue;
        std::vector<int> cands = floorOrder;
        rng.shuffle(cands);
        int cell = findFreeCell(cands, 6);
        if (cell < 0) cell = findFreeCell(cands, 3);
        if (cell >= 0) addSpawn(E_MIMIC, cell, true, false, false);
    }

    {
        int water = 0, acid = 0, vents = 0, tritiumNodes = 0, tritiumUnits = 0, otherObjects = 0;
        for (const Tile& t : lv.tiles) {
            if (t.type == TileType::Water) ++water;
            else if (t.type == TileType::Acid) ++acid;
            else if (t.type == TileType::Vent) ++vents;
            if (t.obj == ObjType::Tritium) {
                ++tritiumNodes;
                tritiumUnits += std::max(0, t.amount);
            } else if (t.obj != ObjType::None) {
                ++otherObjects;
            }
        }
        int bosses = 0, elites = 0, mimics = 0;
        for (const SpawnInfo& sp : spawns) {
            if (sp.boss) ++bosses;
            if (sp.elite) ++elites;
            if (sp.disguised) ++mimics;
        }
        dbgLog(DebugLevel::Info,
               "level: stats terrain(water=%d acid=%d vents=%d) objects(tritium=%d nodes/%d units, other=%d) "
               "spawns=%zu (boss=%d elite=%d mimics=%d)",
               water, acid, vents, tritiumNodes, tritiumUnits, otherObjects, spawns.size(), bosses, elites, mimics);
    }
    result.level = std::move(lv);
    result.spawns = std::move(spawns);
    result.bossSpawn = bossSpawnIndex;
    dbgLog(DebugLevel::Info, "level: built %dx%d in %.1f ms", result.level.w, result.level.h,
           (dbgClock() - buildT0) * 1000.0);
    return result;
}

LevelBuildResult buildLavaReefsLevel(uint64_t seed) {
    const double buildT0 = dbgClock();
    dbgLog(DebugLevel::Info, "level: buildLavaReefs seed=%llu", static_cast<unsigned long long>(seed));
    LevelBuildResult result;
    RNG rng(seed);
    Level lv;
    lv.w = 120;
    lv.h = 56;
    lv.sector = 1;
    lv.biomeId = 1;  // volcanic palette
    lv.modifierId = MOD_NONE;
    lv.seed = static_cast<uint32_t>(seed);
    lv.finalSector = false;
    static const char* names[] = {"Пылающие рифы", "Раскалённые рифы", "Огненные рифы", "Дымные рифы"};
    lv.name = tr(names[rng.range(0, 3)]);
    lv.tiles.assign(static_cast<size_t>(lv.w * lv.h), Tile{});
    lavaInitColumns(lv, rng, 0, lv.w - 1);
    lavaAddRockBlobs(lv, rng, 4, lv.w - 6, 46);
    lv.startX = 18;
    lv.startY = lv.h / 2;
    lv.at(lv.startX, lv.startY).obj = ObjType::None;
    for (int i = 0; i < 20; ++i)
        lavaPlaceObject(lv, rng, ObjType::Tritium, rng.range(2, 5), 8, lv.w - 2);
    for (int i = 0; i < 2; ++i) lavaPlaceObject(lv, rng, ObjType::Repair, 1, 8, lv.w - 2);
    for (int i = 0; i < 2; ++i) lavaPlaceObject(lv, rng, ObjType::Cell, 1, 8, lv.w - 2);
    if (rng.chance(0.7f)) lavaPlaceObject(lv, rng, ObjType::Antidote, 1, 8, lv.w - 2);
    for (int i = 0; i < 5; ++i) lavaPlaceObject(lv, rng, ObjType::Oxygen, 1, 8, lv.w - 2);
    for (int i = 0; i < 2; ++i)
        lavaPlaceObject(lv, rng, ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES),
                        8, lv.w - 2);
    if (rng.chance(0.5f)) lavaPlaceObject(lv, rng, ObjType::Artifact, 1, 8, lv.w - 2);
    lv.exitX = lv.w - 2;
    lv.exitY = lv.h / 2;
    {
        int tritiumNodes = 0, tritiumUnits = 0, otherObjects = 0, lavaTiles = 0;
        for (const Tile& t : lv.tiles) {
            if (t.type == TileType::Lava) ++lavaTiles;
            if (t.obj == ObjType::Tritium) {
                ++tritiumNodes;
                tritiumUnits += std::max(0, t.amount);
            } else if (t.obj != ObjType::None) {
                ++otherObjects;
            }
        }
        dbgLog(DebugLevel::Info,
               "level: lava reefs ready %dx%d lava=%d objects(tritium=%d nodes/%d units, other=%d) in %.1f ms",
               lv.w, lv.h, lavaTiles, tritiumNodes, tritiumUnits, otherObjects, (dbgClock() - buildT0) * 1000.0);
    }
    result.level = std::move(lv);
    return result;
}

void extendLavaReefsLevel(Level& lv, RNG& rng, int extraColumns) {
    if (extraColumns <= 0) return;
    const int oldW = lv.w;
    resizeLevelWidth(lv, oldW + extraColumns);
    lavaInitColumns(lv, rng, oldW, oldW + extraColumns - 1);
    lavaAddRockBlobs(lv, rng, oldW + 6, oldW + extraColumns - 3, std::max(4, extraColumns / 3));
    const int depthBonus = oldW / 160;
    const int nodeCount = std::max(3, extraColumns / 6);
    for (int i = 0; i < nodeCount; ++i)
        lavaPlaceObject(lv, rng, ObjType::Tritium, rng.range(2, 5) + depthBonus, oldW + 1, lv.w - 2);
    if (rng.chance(0.55f)) lavaPlaceObject(lv, rng, ObjType::Repair, 1, oldW + 1, lv.w - 2);
    if (rng.chance(0.45f)) lavaPlaceObject(lv, rng, ObjType::Cell, 1, oldW + 1, lv.w - 2);
    if (rng.chance(0.35f)) lavaPlaceObject(lv, rng, ObjType::Antidote, 1, oldW + 1, lv.w - 2);
    for (int i = 0; i < 2; ++i) lavaPlaceObject(lv, rng, ObjType::Oxygen, 1, oldW + 1, lv.w - 2);
    if (rng.chance(0.7f))
        lavaPlaceObject(lv, rng, ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES),
                        oldW + 1, lv.w - 2);
}

LevelBuildResult buildCoreDefenseLevel(uint64_t seed) {
    const double buildT0 = dbgClock();
    dbgLog(DebugLevel::Info, "level: buildCoreDefense seed=%llu", static_cast<unsigned long long>(seed));
    LevelBuildResult result;
    RNG rng(seed);
    Level lv;
    lv.w = 88;
    lv.h = 58;
    lv.sector = 1;
    lv.biomeId = 1;  // volcanic palette
    lv.modifierId = MOD_NONE;
    lv.seed = static_cast<uint32_t>(seed);
    lv.finalSector = false;
    lv.name = tr("ПЕРИМЕТР ЯДРА");
    lv.tiles.assign(static_cast<size_t>(lv.w * lv.h), Tile{});

    const int cx = lv.w / 2, cy = lv.h / 2;
    const int halfW = 9, halfH = 6;
    carveRect(lv, cx - halfW, cy - halfH, cx + halfW, cy + halfH);
    lv.exitX = cx;
    lv.exitY = cy;
    lv.startX = cx + 2;
    lv.startY = cy;
    lv.at(cx, cy).obj = ObjType::Core;
    lv.at(lv.startX, lv.startY).obj = ObjType::None;

    auto thickH = [&](int xa, int xb, int y) {
        if (xa > xb) std::swap(xa, xb);
        for (int x = xa; x <= xb; ++x) {
            carveCell(lv, x, y);
            carveCell(lv, x, y + 1);
        }
    };
    auto thickV = [&](int ya, int yb, int x) {
        if (ya > yb) std::swap(ya, yb);
        for (int y = ya; y <= yb; ++y) {
            carveCell(lv, x, y);
            carveCell(lv, x + 1, y);
        }
    };
    auto carveTunnel = [&](int sx, int sy, int ex, int ey) {
        int midX = clampInt(sx + (ex - sx) / 2 + rng.range(-4, 4), 4, lv.w - 5);
        thickH(sx, midX, sy);
        thickV(sy, ey, midX);
        thickH(midX, ex, ey);
        carveRect(lv, ex - 2, ey - 2, ex + 2, ey + 2);
    };
    carveTunnel(cx, cy - halfH + 1, clampInt(cx + rng.range(-12, 12), 10, lv.w - 11), 6);
    carveTunnel(cx, cy + halfH - 1, clampInt(cx + rng.range(-12, 12), 10, lv.w - 11), lv.h - 8);
    carveTunnel(cx - halfW + 1, cy, 6, clampInt(cy + rng.range(-8, 8), 12, lv.h - 13));
    carveTunnel(cx + halfW - 1, cy, lv.w - 7, clampInt(cy + rng.range(-8, 8), 12, lv.h - 13));

    const std::vector<int> coreDist = computeDistances(lv, cx, cy);
    std::vector<uint8_t> blocked(static_cast<size_t>(lv.w * lv.h), 0);
    for (int y = 0; y < lv.h; ++y) {
        for (int x = 0; x < lv.w; ++x) {
            if (coreDist[static_cast<size_t>(lv.idx(x, y))] >= INF_DIST) continue;
            for (int oy = -1; oy <= 1; ++oy)
                for (int ox = -1; ox <= 1; ++ox) {
                    int nx = x + ox, ny = y + oy;
                    if (lv.inside(nx, ny)) blocked[static_cast<size_t>(lv.idx(nx, ny))] = 1;
                }
        }
    }
    auto caveAllowed = [&](int x, int y) {
        return x > 2 && y > 2 && x < lv.w - 3 && y < lv.h - 3 && lv.at(x, y).type == TileType::Wall &&
               !blocked[static_cast<size_t>(lv.idx(x, y))];
    };

    int cavesMade = 0;
    int artifactsPlaced = 0;
    for (int attempt = 0; attempt < 1200 && cavesMade < 10; ++attempt) {
        const int targetSize = rng.range(14, 34);
        int sx = -1, sy = -1;
        if (cavesMade < 3) {
            for (int tryI = 0; tryI < 120 && sx < 0; ++tryI) {
                int x = rng.range(6, lv.w - 7), y = rng.range(6, lv.h - 7);
                int d = std::max(std::abs(x - cx), std::abs(y - cy));
                if (d >= 7 && d <= 16 && caveAllowed(x, y)) {
                    sx = x;
                    sy = y;
                }
            }
        }
        if (sx < 0) {
            for (int tryI = 0; tryI < 160 && sx < 0; ++tryI) {
                int x = rng.range(4, lv.w - 5), y = rng.range(4, lv.h - 5);
                if (caveAllowed(x, y)) {
                    sx = x;
                    sy = y;
                }
            }
        }
        if (sx < 0) continue;

        std::vector<int> cells;
        std::vector<uint8_t> seen(static_cast<size_t>(lv.w * lv.h), 0);
        std::queue<int> q;
        q.push(lv.idx(sx, sy));
        seen[static_cast<size_t>(lv.idx(sx, sy))] = 1;
        const int radius = 6;
        while (!q.empty() && static_cast<int>(cells.size()) < targetSize) {
            int cur = q.front();
            q.pop();
            cells.push_back(cur);
            int x = cur % lv.w, y = cur / lv.w;
            int order[4] = {0, 1, 2, 3};
            for (int i = 3; i > 0; --i) std::swap(order[i], order[rng.range(0, i)]);
            for (int k = 0; k < 4; ++k) {
                int nx = x + DX4[order[k]], ny = y + DY4[order[k]];
                if (std::abs(nx - sx) > radius || std::abs(ny - sy) > radius) continue;
                if (!caveAllowed(nx, ny)) continue;
                int ni = lv.idx(nx, ny);
                if (seen[static_cast<size_t>(ni)]) continue;
                seen[static_cast<size_t>(ni)] = 1;
                q.push(ni);
            }
        }
        if (cells.size() < 8) continue;
        for (int c : cells) lv.at(c % lv.w, c / lv.w).type = TileType::Floor;

        std::vector<int> objectCells = cells;
        rng.shuffle(objectCells);
        int objectIndex = 0;
        auto placeInCave = [&](ObjType obj, int amount) {
            if (objectIndex >= static_cast<int>(objectCells.size())) return false;
            int c = objectCells[static_cast<size_t>(objectIndex++)];
            Tile& t = lv.at(c % lv.w, c / lv.w);
            t.obj = obj;
            t.amount = amount;
            return true;
        };
        placeInCave(ObjType::Tritium, rng.range(2, 5));
        if (cells.size() >= 24 || rng.chance(0.35f)) placeInCave(ObjType::Tritium, rng.range(2, 5));
        if (rng.chance(0.35f)) placeInCave(ObjType::Repair, 1);
        if (rng.chance(0.30f)) placeInCave(ObjType::Cell, 1);
        if (rng.chance(0.20f)) placeInCave(ObjType::Antidote, 1);
        if (rng.chance(0.55f)) placeInCave(ObjType::Oxygen, 1);
        if (rng.chance(0.40f))
            placeInCave(ObjType::AirPocket, rng.range(OXYGEN_POCKET_MIN_CHARGES, OXYGEN_POCKET_MAX_CHARGES));
        if (artifactsPlaced == 0 && cavesMade >= 2 && rng.chance(0.5f)) {
            placeInCave(ObjType::Artifact, 1);
            artifactsPlaced = 1;
        }
        for (int c : cells) {
            int x = c % lv.w, y = c / lv.w;
            for (int oy = -1; oy <= 1; ++oy)
                for (int ox = -1; ox <= 1; ++ox) {
                    int nx = x + ox, ny = y + oy;
                    if (lv.inside(nx, ny)) blocked[static_cast<size_t>(lv.idx(nx, ny))] = 1;
                }
        }
        ++cavesMade;
    }

    // The core chamber keeps a small emergency air supply so the first waves
    // cannot starve the defender before the caves are reached.
    if (lv.at(cx - 6, cy + 4).type == TileType::Floor && lv.at(cx - 6, cy + 4).obj == ObjType::None) {
        lv.at(cx - 6, cy + 4).obj = ObjType::Oxygen;
        lv.at(cx - 6, cy + 4).amount = 1;
    }
    if (lv.at(cx + 6, cy + 4).type == TileType::Floor && lv.at(cx + 6, cy + 4).obj == ObjType::None) {
        lv.at(cx + 6, cy + 4).obj = ObjType::AirPocket;
        lv.at(cx + 6, cy + 4).amount = OXYGEN_POCKET_MIN_CHARGES;
    }

    for (Tile& t : lv.tiles) {
        if (t.type == TileType::Floor || t.type == TileType::Wall) {
            t.variant = pickTileVariant(rng, t.type == TileType::Wall);
        }
    }
    lv.at(lv.startX, lv.startY).obj = ObjType::None;
    {
        int tritiumNodes = 0, tritiumUnits = 0, otherObjects = 0;
        for (const Tile& t : lv.tiles) {
            if (t.obj == ObjType::Tritium) {
                ++tritiumNodes;
                tritiumUnits += std::max(0, t.amount);
            } else if (t.obj != ObjType::None) {
                ++otherObjects;
            }
        }
        dbgLog(DebugLevel::Info,
               "level: core defense ready %dx%d caves=%d artifacts=%d objects(tritium=%d nodes/%d units, other=%d) "
               "in %.1f ms",
               lv.w, lv.h, cavesMade, artifactsPlaced, tritiumNodes, tritiumUnits, otherObjects,
               (dbgClock() - buildT0) * 1000.0);
    }
    result.level = std::move(lv);
    return result;
}

}  // namespace triton
