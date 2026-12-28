#include "app.h"

#include <algorithm>
#include <cmath>

namespace triton {

namespace {

SpriteId objectSprite2(ObjType obj) {
    switch (obj) {
        case ObjType::Tritium: return SpriteId::ObjTritium;
        case ObjType::Repair: return SpriteId::ObjRepair;
        case ObjType::Cell: return SpriteId::ObjCell;
        case ObjType::Antidote: return SpriteId::ObjAntidote;
        case ObjType::Oxygen: return SpriteId::ObjOxygen;
        case ObjType::AirPocket: return SpriteId::ObjAirPocket;
        case ObjType::Artifact: return SpriteId::ObjArtifact;
        case ObjType::Terminal: return SpriteId::ObjTerminal;
        case ObjType::Exit: return SpriteId::ObjExit;
        case ObjType::Core: return SpriteId::ObjCore;
        default: return SpriteId::ObjTritium;
    }
}

Color objectGlow2(ObjType obj) {
    switch (obj) {
        case ObjType::Tritium: return pal::Cyan;
        case ObjType::Repair: return pal::Green;
        case ObjType::Cell: return pal::Amber;
        case ObjType::Antidote: return pal::Green;
        case ObjType::Oxygen: return pal::CyanBright;
        case ObjType::AirPocket: return pal::Cyan;
        case ObjType::Artifact: return pal::Yellow;
        case ObjType::Terminal: return pal::CyanBright;
        case ObjType::Exit: return pal::Violet;
        case ObjType::Core: return pal::CyanBright;
        default: return pal::Cyan;
    }
}

std::string storyDiveMetaLine(const Game& g) {
    switch (g.storyEvent) {
        case 1: return fmt("ЖИЛЫ: %d / 3 · ЗАЛП ЧЕРЕЗ %d", g.storyProgress, std::max(0, g.storyShrapnelTimer));
        case 2: {
            int left = 0;
            for (const Enemy& e : g.enemies)
                if (e.hp > 0) ++left;
            return fmt("ВАРДЕНОВ ОСТАЛОСЬ: %d", left);
        }
        case 3: return fmt("ТЕРМИНАЛЫ: %d / 3", g.storyProgress);
        case 4: {
            static const char* arrows[4] = {"→", "↓", "←", "↑"};
            return fmt("ЖЕЛОБА: %d / 3 · ФАЗА %d · ТОЛЧОК %s ЧЕРЕЗ %d", g.storyProgress, g.storyPhase + 1,
                       arrows[clampInt(g.storyPushDir, 0, 3)], std::max(0, g.storyPushTimer));
        }
        case 5: return fmt("ПРИЛИВ ЧЕРЕЗ %d ХОДОВ", std::max(0, g.storyTimer));
        case 7: return fmt("УЗЛЫ: %d / 3", g.storyProgress);
        case 11: return fmt("ТРЕСК %d / 5 · ГОЛОСА %d / 3", g.storyCrack, g.storyProgress);
        case 13: return fmt("УЗЛЫ СВЕТА: %d / 3", g.storyProgress);
        default: return {};
    }
}

std::string storyNodePrompt(const Tile& t) {
    switch (static_cast<StoryNodeKind>(t.amount & 0xff)) {
        case StoryNodeKind::CeramicVein: return tr("E — ВЫРУБИТЬ КЕРАМИЧЕСКУЮ ЖИЛУ");
        case StoryNodeKind::LunarGroove: return tr("E — АКТИВИРОВАТЬ ЛУННЫЙ ЖЕЛОБ");
        case StoryNodeKind::WhaleCarcass: return tr("E — РАЗДЕЛАТЬ ТУШУ КИТА");
        case StoryNodeKind::SingingNode: return tr("E — ПОГАСИТЬ ПОЮЩИЙ УЗЕЛ");
        case StoryNodeKind::FrozenVoice: return tr("E — УСЛЫШАТЬ ЗАМЁРЗШИЙ ГОЛОС");
        case StoryNodeKind::LightNode: return tr("E — ВКЛЮЧИТЬ СВЕТ (ТРЕВОГА)");
        case StoryNodeKind::CallistoTerminal: return tr("E — ПРОСЛУШАТЬ ТЕРМИНАЛ БОРТА");
        case StoryNodeKind::Vault: return tr("E — ВСКРЫТЬ ПРИЛИВНЫЙ СВОД");
        default: return tr("E — ДЕЙСТВИЕ");
    }
}

TileKind tileKindFor2(const Tile& t) {
    switch (t.type) {
        case TileType::Floor:
            return static_cast<TileKind>(static_cast<int>(TileKind::Floor0) + (t.variant % TILE_VARIANTS));
        case TileType::Wall:
            return static_cast<TileKind>(static_cast<int>(TileKind::Wall0) + (t.variant % TILE_VARIANTS));
        case TileType::Water: return TileKind::Water;
        case TileType::Acid: return TileKind::Acid;
        case TileType::Vent: return TileKind::Vent;
        case TileType::Lava:
            return static_cast<TileKind>(static_cast<int>(TileKind::Lava0) + (t.variant % 4));
        default: return TileKind::Void;
    }
}

std::vector<Vec2i> linePointsApp2(int x0, int y0, int x1, int y1) {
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

std::string groupedMetres(int meters) {
    std::string digits = std::to_string(std::max(0, meters));
    std::string out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ' ';
        out += digits[i];
    }
    return out + " " + tr("М");
}

float hash01App(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t h = seed ^ (x * 374761393u) ^ (y * 668265263u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xffffu) / 65535.0f;
}

float wrapF(float v, float m) {
    v = std::fmod(v, m);
    return v < 0.0f ? v + m : v;
}

// Attack-effect renderer. Effects live in tile coordinates and are drawn after
// the creatures, so beams, shock waves and summoning sigils sit on top of the
// scene like a layer of light. Each kind has its own silhouette: a Warden laser
// must not read like a harpoon trail, and silt must not read like lightning.
void drawMapEffect2(Gfx& gfx, const Effect& fx, float ox, float oy, float camX, float camY, float time) {
    const float sx = ox + (fx.x - camX) * TILE;
    const float sy = oy + (fx.y - camY) * TILE;
    const float a = clampF(fx.ttl / fx.maxTtl, 0.0f, 1.0f);
    const float life = 1.0f - a;
    switch (fx.kind) {
        case FxKind::FloatText: {
            int fs = clampInt(static_cast<int>(fx.size), 12, 32);
            gfx.text(FontId::Pixel, fs, sx, sy, withAlpha(fx.color, static_cast<int>(a * 255.0f)), fx.text,
                     TextAlign::Center, true);
            break;
        }
        case FxKind::Spark: {
            float s = fx.size * (0.5f + 0.5f * a);
            gfx.fillRect(Rect{sx - s * 0.5f, sy - s * 0.5f, s, s}, withAlpha(fx.color, static_cast<int>(a * 255.0f)));
            break;
        }
        case FxKind::Ring: {
            float progress = 1.0f - a;
            float radius = fx.size * TILE * progress;
            if (radius > 1.0f) {
                gfx.ring(sx, sy, radius, withAlpha(fx.color, static_cast<int>(a * 210.0f)), 2.0f);
            }
            break;
        }
        case FxKind::Beam: {
            const float ex = ox + (fx.x2 - camX) * TILE;
            const float ey = oy + (fx.y2 - camY) * TILE;
            const float width = std::max(1.0f, fx.size);
            const float flick = 0.88f + 0.12f * std::sin(time * 42.0f + fx.seed);
            const float w = width * flick;
            gfx.line(sx, sy, ex, ey, withAlpha(fx.color, static_cast<int>(a * 45.0f)), w * 3.4f);
            gfx.line(sx, sy, ex, ey, withAlpha(fx.color, static_cast<int>(a * 150.0f)), w * 2.0f);
            gfx.line(sx, sy, ex, ey, withAlpha(fx.color, static_cast<int>(a * 255.0f)), w * 1.25f);
            gfx.line(sx, sy, ex, ey, withAlpha(fx.color2, static_cast<int>(a * 255.0f)), std::max(1.0f, w * 0.3f));
            // Energy pulses racing down the beam.
            const float base = std::fmod(time * 2.6f + fx.seed * 0.17f, 1.0f);
            for (int k = 0; k < 4; ++k) {
                const float u = std::fmod(base + static_cast<float>(k) * 0.25f, 1.0f);
                const float gx = sx + (ex - sx) * u;
                const float gy = sy + (ey - sy) * u;
                gfx.glow(gx, gy, std::max(5.0f, w * 3.4f), withAlpha(fx.color, static_cast<int>(a * 58.0f)), 0.9f);
            }
            gfx.glow(sx, sy, w * 5.0f, withAlpha(fx.color, static_cast<int>(a * 150.0f)), 0.9f);
            gfx.glow(ex, ey, w * 8.0f, withAlpha(fx.color2, static_cast<int>(a * 205.0f)), 1.0f);
            gfx.circle(ex, ey, std::max(1.5f, w * 1.25f), withAlpha(fx.color2, static_cast<int>(a * 235.0f)));
            gfx.ring(ex, ey, w * 2.2f + 3.0f, withAlpha(fx.color, static_cast<int>(a * 120.0f)), 2.0f);
            break;
        }
        case FxKind::Arc: {
            const float ex = ox + (fx.x2 - camX) * TILE;
            const float ey = oy + (fx.y2 - camY) * TILE;
            const float dx = ex - sx, dy = ey - sy;
            const float len = std::sqrt(dx * dx + dy * dy);
            const float width = std::max(1.0f, fx.size);
            if (len < 0.5f) {
                gfx.glow(sx, sy, width * 6.0f, withAlpha(fx.color, static_cast<int>(a * 190.0f)), 1.0f);
                break;
            }
            const float nx = -dy / len, ny = dx / len;
            const int segs = clampInt(static_cast<int>(len / (TILE * 0.45f)) + 2, 4, 16);
            auto jitter01 = [&](int i) {
                const float v = std::sin(fx.seed * 13.17f + static_cast<float>(i) * 37.73f +
                                         std::floor(time * 26.0f) * 5.31f) *
                                43758.5453f;
                return v - std::floor(v);
            };
            float px = sx, py = sy;
            for (int i = 1; i <= segs; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(segs);
                const float taper = 0.3f + 0.7f * std::sin(3.14159265f * u);
                const float off = i == segs ? 0.0f : (jitter01(i) - 0.5f) * 24.0f * taper;
                const float qx = sx + dx * u + nx * off;
                const float qy = sy + dy * u + ny * off;
                gfx.line(px, py, qx, qy, withAlpha(fx.color, static_cast<int>(a * 72.0f)), width * 2.6f);
                gfx.line(px, py, qx, qy, withAlpha(fx.color, static_cast<int>(a * 232.0f)), width);
                gfx.line(px, py, qx, qy, withAlpha(fx.color2, static_cast<int>(a * 255.0f)),
                         std::max(1.0f, width * 0.42f));
                if (i % 3 == 0) gfx.glow(qx, qy, width * 4.2f, withAlpha(fx.color, static_cast<int>(a * 78.0f)), 0.8f);
                px = qx;
                py = qy;
            }
            gfx.glow(sx, sy, width * 4.0f, withAlpha(fx.color, static_cast<int>(a * 140.0f)), 0.9f);
            gfx.glow(ex, ey, width * 7.0f, withAlpha(fx.color2, static_cast<int>(a * 210.0f)), 1.0f);
            gfx.circle(ex, ey, std::max(1.5f, width * 1.1f), withAlpha(fx.color2, static_cast<int>(a * 230.0f)));
            break;
        }
        case FxKind::Wave: {
            const float radius = fx.size * TILE * (0.16f + 0.84f * life);
            if (radius > 1.0f) {
                gfx.circle(sx, sy, radius, withAlpha(fx.color, static_cast<int>(a * 24.0f)));
                gfx.ring(sx, sy, radius, withAlpha(fx.color, static_cast<int>(a * 220.0f)), 3.0f);
                gfx.ring(sx, sy, radius * 0.7f, withAlpha(fx.color2, static_cast<int>(a * 120.0f)), 1.5f);
                gfx.ring(sx, sy, radius * 0.4f, withAlpha(fx.color, static_cast<int>(a * 72.0f)), 1.0f);
                gfx.glow(sx, sy, radius * 0.85f, withAlpha(fx.color, static_cast<int>(a * 82.0f)), 1.0f);
                for (int k = 0; k < 8; ++k) {
                    const float ang = static_cast<float>(k) * 0.785398f + fx.seed;
                    const float ca = std::cos(ang), sa = std::sin(ang);
                    gfx.line(sx + ca * radius, sy + sa * radius, sx + ca * (radius + 7.0f),
                             sy + sa * (radius + 7.0f), withAlpha(fx.color2, static_cast<int>(a * 120.0f)), 2.0f);
                }
            }
            break;
        }
        case FxKind::Vortex: {
            const float radius = fx.size * TILE * (0.62f + 0.38f * life);
            for (int arm = 0; arm < 3; ++arm) {
                const float base = time * fx.spin + static_cast<float>(arm) * 2.094395f + fx.seed;
                float px = 0.0f, py = 0.0f;
                for (int i = 0; i <= 20; ++i) {
                    const float u = static_cast<float>(i) / 20.0f;
                    const float ang = base + u * 4.8f;
                    const float rr = radius * (0.08f + 0.92f * u);
                    const float qx = sx + std::cos(ang) * rr;
                    const float qy = sy + std::sin(ang) * rr;
                    if (i > 0) {
                        const int alpha = static_cast<int>(a * (0.15f + 0.85f * u) * 215.0f);
                        gfx.line(px, py, qx, qy, withAlpha(fx.color, alpha), 2.6f);
                        if (i % 4 == 0) gfx.glow(qx, qy, 4.0f + rr * 0.035f, withAlpha(fx.color2, alpha / 2), 0.8f);
                    }
                    px = qx;
                    py = qy;
                }
            }
            gfx.glow(sx, sy, radius * 0.9f, withAlpha(fx.color, static_cast<int>(a * 110.0f)), 1.0f);
            gfx.ring(sx, sy, radius * 0.88f, withAlpha(fx.color, static_cast<int>(a * 140.0f)), 2.0f);
            break;
        }
        case FxKind::Rune: {
            const float radius = fx.size * TILE * (0.8f + 0.2f * life);
            const float rot = time * fx.spin + fx.seed;
            gfx.glow(sx, sy, radius * 1.6f, withAlpha(fx.color, static_cast<int>(a * 90.0f)), 1.0f);
            gfx.ring(sx, sy, radius, withAlpha(fx.color, static_cast<int>(a * 230.0f)), 2.5f);
            gfx.ring(sx, sy, radius * 0.72f, withAlpha(fx.color2, static_cast<int>(a * 150.0f)), 1.5f);
            gfx.ring(sx, sy, radius * 0.36f, withAlpha(fx.color, static_cast<int>(a * 90.0f)), 1.0f);
            for (int k = 0; k < 6; ++k) {
                const float a0 = rot + static_cast<float>(k) * 1.047198f;
                const float a1 = a0 + 1.047198f;
                gfx.line(sx + std::cos(a0) * radius * 0.55f, sy + std::sin(a0) * radius * 0.55f,
                         sx + std::cos(a1) * radius * 0.55f, sy + std::sin(a1) * radius * 0.55f,
                         withAlpha(fx.color2, static_cast<int>(a * 190.0f)), 1.5f);
                const float t0 = -rot * 0.7f + static_cast<float>(k) * 2.094395f;
                const float t1 = t0 + 2.094395f;
                gfx.line(sx + std::cos(t0) * radius * 0.9f, sy + std::sin(t0) * radius * 0.9f,
                         sx + std::cos(t1) * radius * 0.9f, sy + std::sin(t1) * radius * 0.9f,
                         withAlpha(fx.color, static_cast<int>(a * 120.0f)), 1.0f);
            }
            for (int k = 0; k < 12; ++k) {
                const float ang = rot * 0.5f + static_cast<float>(k) * 0.523599f;
                const float ca = std::cos(ang), sa = std::sin(ang);
                gfx.line(sx + ca * radius * 0.86f, sy + sa * radius * 0.86f, sx + ca * radius * 1.06f,
                         sy + sa * radius * 1.06f, withAlpha(fx.color, static_cast<int>(a * 150.0f)), 1.5f);
            }
            break;
        }
        case FxKind::Puff: {
            const float radius = fx.size * TILE * (0.55f + 0.65f * life);
            if (radius < 0.4f) break;
            const float core = 0.72f + 0.28f * life;
            gfx.glow(sx, sy, radius * 1.8f, withAlpha(fx.color2, static_cast<int>(a * 52.0f * core)), 0.85f);
            gfx.circle(sx, sy, radius, withAlpha(fx.color, static_cast<int>(a * 138.0f * core)));
            gfx.circle(sx - radius * 0.28f, sy - radius * 0.22f, radius * 0.5f,
                       withAlpha(fx.color2, static_cast<int>(a * 82.0f * core)));
            break;
        }
        case FxKind::Debris: {
            const float dim = fx.size * (0.5f + 0.5f * a);
            const float wobble = 0.45f + 0.55f * std::abs(std::cos(fx.seed));
            const float w = dim * wobble;
            const float h = dim * 0.72f;
            gfx.fillRect(Rect{sx - w * 0.5f, sy - h * 0.5f, w, h},
                         withAlpha(fx.color, static_cast<int>(a * 255.0f)));
            gfx.fillRect(Rect{sx - w * 0.5f, sy - h * 0.5f, w, std::max(1.0f, h * 0.3f)},
                         withAlpha(fx.color2, static_cast<int>(a * 170.0f)));
            break;
        }
        case FxKind::Slash: {
            const float radius = fx.size * TILE * (0.58f + 0.5f * life);
            const float span = std::max(0.25f, fx.spin);
            const float angle = fx.seed + life * 0.5f;
            const int segs = 18;
            float px = 0.0f, py = 0.0f;
            for (int i = 0; i <= segs; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(segs);
                const float ang = angle - span * 0.5f + span * u;
                const float rr = radius * (0.86f + 0.14f * std::sin(3.14159265f * u));
                const float qx = sx + std::cos(ang) * rr;
                const float qy = sy + std::sin(ang) * rr;
                if (i > 0) {
                    const float edge = std::sin(3.14159265f * u);
                    const int alpha = static_cast<int>(a * (0.25f + 0.75f * edge) * 235.0f);
                    gfx.line(px, py, qx, qy, withAlpha(fx.color, alpha / 3), 8.0f);
                    gfx.line(px, py, qx, qy, withAlpha(fx.color, alpha), 3.0f);
                    gfx.line(px, py, qx, qy, withAlpha(fx.color2, alpha), 1.2f);
                }
                px = qx;
                py = qy;
            }
            gfx.glow(sx, sy, radius * 0.9f, withAlpha(fx.color, static_cast<int>(a * 50.0f)), 0.8f);
            break;
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Map rendering for the play screen
// ---------------------------------------------------------------------------

void App::drawPlayMap(float camX, float camY, float shakeX, float shakeY) {
    hoverActive_ = false;
    Level& lv = game.level;
    if (lv.w <= 0) return;
    // The abyssal plain draws from its own appended art set and palette.
    const bool abyssalArt = game.isAbyssal();
    const int biome = abyssalArt ? ABYSSAL_ART_INDEX : lv.biomeId;
    const Palette& bp = abyssalArt ? abyssalPalette() : biomeDef(lv.biomeId).palette;
    const float ox = PLAY_MAP_X + shakeX, oy = PLAY_MAP_Y + shakeY;
    // The camera is continuous: the world is drawn with a sub-tile offset and
    // one extra column/row so partially visible tiles on the far edge are drawn.
    const int camTileX = static_cast<int>(std::floor(camX));
    const int camTileY = static_cast<int>(std::floor(camY));
    const float pcx = game.player.x + 0.5f, pcy = game.player.y + 0.5f;
    const float fov = static_cast<float>(std::max(1, game.effectiveFov()));
    auto lavaNoise = [](int x, int y) {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return static_cast<float>(h & 0xffffu) / 65535.0f;
    };
    auto lavaHeat = [&](const Tile& t, int tx, int ty) {
        // Freshly filled columns are white-hot; older lava cools into dark crust.
        int age = std::max(0, game.lavaFront - t.amount);
        float base = clampF(1.0f - 0.15f * static_cast<float>(age), 0.12f, 1.0f);
        return clampF(base + (lavaNoise(tx, ty) - 0.5f) * 0.16f, 0.10f, 1.0f);
    };
    const int gridCols = VIEW_COLS + 1;
    const int gridRows = VIEW_ROWS + 1;
    float cellBright[gridCols * gridRows] = {};
    uint8_t cellShown[gridCols * gridRows] = {};

    // Floor, walls, water, acid and vents.
    for (int sy = 0; sy <= VIEW_ROWS; ++sy) {
        for (int sx = 0; sx <= VIEW_COLS; ++sx) {
            int tx = camTileX + sx, ty = camTileY + sy;
            const int si = sy * gridCols + sx;
            Rect dst{ox + (tx - camX) * TILE, oy + (ty - camY) * TILE, static_cast<float>(TILE),
                     static_cast<float>(TILE)};
            if (!lv.inside(tx, ty)) {
                gfx_.tile(biome, TileKind::Void, dst, 0.9f);
                continue;
            }
            const Tile& t = lv.at(tx, ty);
            bool vis = t.visible();
            bool son = t.sonar() && !vis;
            if (!vis && !son && !t.known()) {
                gfx_.tile(biome, TileKind::Void, dst, 0.92f);
                continue;
            }
            float bright = 0.58f;
            if (vis) {
                float dx = tx + 0.5f - pcx, dy = ty + 0.5f - pcy;
                float dist = std::sqrt(dx * dx + dy * dy);
                bright = clampF(1.0f - dist / fov * 0.24f, 0.82f, 1.0f);
            } else if (son) {
                bright = 0.86f;
            }
            float heat = 0.0f;
            float tileBright = bright;
            if (t.type == TileType::Lava) {
                heat = lavaHeat(t, tx, ty);
                tileBright = clampF(bright * (0.34f + 0.66f * heat), 0.0f, 1.0f);
            } else if (vis) {
                // Broad slow light pools plus a little per-tile grain so long
                // corridors and open caves never read as one flat tone.
                float mood = std::sin((tx + ty * 0.71f) * 0.29f + biome * 1.37f) *
                             std::sin((ty - tx * 0.53f) * 0.23f + 1.9f);
                float grain =
                    hash01App(static_cast<uint32_t>(tx), static_cast<uint32_t>(ty), lv.seed) - 0.5f;
                tileBright = clampF(bright * (0.9f + 0.12f * mood + 0.07f * grain), 0.0f, 1.0f);
            }
            cellBright[si] = tileBright;
            cellShown[si] = vis ? 2 : 1;
            gfx_.tile(t.ark() ? ARK_ART_INDEX : biome, tileKindFor2(t), dst, tileBright);
            if (t.type == TileType::Lava) {
                if (heat < 0.72f)
                    gfx_.fillRect(dst, rgba(10, 4, 6, static_cast<int>((0.72f - heat) * 230.0f)));
                else if (heat > 0.78f)
                    gfx_.fillRect(dst, rgba(255, 132, 36, static_cast<int>((heat - 0.78f) * 100.0f)));
            }
            if (son) {
                int a = 25 + static_cast<int>(9.0f * std::sin(time_ * 3.2f + tx * 0.8f + ty * 0.6f));
                gfx_.fillRect(dst, rgba(55, 210, 230, std::clamp(a, 0, 255)));
                gfx_.rectOutline(dst, rgba(100, 235, 245, 60), 1.0f);
            }
        }
    }
    // Floor decals: pebbles, cracks, growth and scrap scattered at sub-tile
    // offsets. They stay on walkable ground near edges so they never cover walls.
    auto floorAt = [&](int x, int y) {
        return lv.inside(x, y) && lv.at(x, y).type == TileType::Floor;
    };
    for (int sy = 0; sy <= VIEW_ROWS; ++sy) {
        for (int sx = 0; sx <= VIEW_COLS; ++sx) {
            const int si = sy * gridCols + sx;
            if (cellShown[si] == 0) continue;
            int tx = camTileX + sx, ty = camTileY + sy;
            const Tile& t = lv.at(tx, ty);
            if (t.type != TileType::Floor || !t.visible()) continue;
            uint32_t h = static_cast<uint32_t>(tx) * 73856093u ^ static_cast<uint32_t>(ty) * 19349663u ^
                         lv.seed * 83492791u ^ static_cast<uint32_t>(biome + 1) * 2654435761u;
            h = (h ^ (h >> 15)) * 2246822519u;
            h ^= h >> 13;
            h *= 3266489917u;
            h ^= h >> 16;
            bool nearWall = !floorAt(tx - 1, ty) || !floorAt(tx + 1, ty) || !floorAt(tx, ty - 1) ||
                            !floorAt(tx, ty + 1);
            float chance = nearWall ? 0.5f : 0.24f;
            if (static_cast<float>(h & 0xffffu) / 65535.0f > chance) continue;
            int decalIdx = static_cast<int>((h >> 16) % static_cast<uint32_t>(TILE_DECALS));
            float jx = (static_cast<float>((h >> 8) & 0xffu) / 255.0f - 0.5f) * 18.0f;
            float jy = (static_cast<float>((h >> 22) & 0x3fu) / 63.0f - 0.5f) * 18.0f;
            if (!floorAt(tx - 1, ty) && jx < 0.0f) jx *= -0.2f;
            if (!floorAt(tx + 1, ty) && jx > 0.0f) jx *= -0.2f;
            if (!floorAt(tx, ty - 1) && jy < 0.0f) jy *= -0.2f;
            if (!floorAt(tx, ty + 1) && jy > 0.0f) jy *= -0.2f;
            bool flip = ((h >> 28) & 1u) != 0;
            Rect dst{ox + (tx - camX) * TILE + jx, oy + (ty - camY) * TILE + jy,
                     static_cast<float>(TILE), static_cast<float>(TILE)};
            gfx_.decal(t.ark() ? ARK_ART_INDEX : biome, decalIdx, dst,
                       clampF(cellBright[si] + 0.08f, 0.0f, 1.0f), 255, flip);
        }
    }

    // Contact shadows under walls and a rim light where walls face open ground:
    // adjacency detail that makes terrain read as solid raised mass.
    const Color shadowInk{1, 4, 8, 255};
    auto tileShown = [&](int x, int y) {
        if (!lv.inside(x, y)) return false;
        const Tile& n = lv.at(x, y);
        return n.visible() || n.known() || n.sonar();
    };
    auto opaqueShown = [&](int x, int y) {
        return tileShown(x, y) && lv.at(x, y).opaque();
    };
    auto openShown = [&](int x, int y) {
        return tileShown(x, y) && !lv.at(x, y).opaque();
    };
    for (int sy = 0; sy <= VIEW_ROWS; ++sy) {
        for (int sx = 0; sx <= VIEW_COLS; ++sx) {
            const int si = sy * gridCols + sx;
            if (cellShown[si] == 0) continue;
            int tx = camTileX + sx, ty = camTileY + sy;
            const Tile& t = lv.at(tx, ty);
            float b = clampF(cellBright[si], 0.0f, 1.0f);
            Rect dst{ox + (tx - camX) * TILE, oy + (ty - camY) * TILE, static_cast<float>(TILE),
                     static_cast<float>(TILE)};
            if (!t.opaque()) {
                int a = static_cast<int>(105.0f * (0.35f + 0.65f * b));
                if (a > 4) {
                    if (opaqueShown(tx, ty - 1)) {
                        gfx_.fillRect(Rect{dst.x, dst.y, dst.w, 3.0f}, withAlpha(shadowInk, a));
                        gfx_.fillRect(Rect{dst.x, dst.y + 3.0f, dst.w, 3.0f}, withAlpha(shadowInk, a * 2 / 3));
                        gfx_.fillRect(Rect{dst.x, dst.y + 6.0f, dst.w, 3.0f}, withAlpha(shadowInk, a / 3));
                    }
                    if (opaqueShown(tx - 1, ty)) {
                        gfx_.fillRect(Rect{dst.x, dst.y, 4.0f, dst.h}, withAlpha(shadowInk, a * 3 / 4));
                        gfx_.fillRect(Rect{dst.x + 4.0f, dst.y, 2.0f, dst.h}, withAlpha(shadowInk, a / 3));
                    }
                }
            } else {
                int hiA = static_cast<int>(115.0f * b);
                int loA = static_cast<int>(125.0f * b);
                Color hiCol = bp.wallHi;
                if (openShown(tx, ty - 1)) {
                    gfx_.fillRect(Rect{dst.x, dst.y, dst.w, 1.0f},
                                  withAlpha(mixColor(hiCol, pal::White, 0.25f), hiA));
                    gfx_.fillRect(Rect{dst.x, dst.y + 1.0f, dst.w, 2.0f}, withAlpha(hiCol, hiA / 3));
                }
                if (openShown(tx - 1, ty)) {
                    gfx_.fillRect(Rect{dst.x, dst.y, 1.0f, dst.h},
                                  withAlpha(mixColor(hiCol, pal::White, 0.15f), hiA * 4 / 5));
                    gfx_.fillRect(Rect{dst.x + 1.0f, dst.y, 2.0f, dst.h}, withAlpha(hiCol, hiA / 4));
                }
                if (openShown(tx, ty + 1)) {
                    gfx_.fillRect(Rect{dst.x, dst.y + dst.h - 2.0f, dst.w, 2.0f}, withAlpha(shadowInk, loA));
                }
                if (openShown(tx + 1, ty)) {
                    gfx_.fillRect(Rect{dst.x + dst.w - 2.0f, dst.y, 2.0f, dst.h}, withAlpha(shadowInk, loA));
                }
            }
        }
    }

    // Sparse pools of ambient light break up large uniform fields.
    for (int sy = 0; sy <= VIEW_ROWS; ++sy) {
        for (int sx = 0; sx <= VIEW_COLS; ++sx) {
            const int si = sy * gridCols + sx;
            if (cellShown[si] != 2) continue;
            int tx = camTileX + sx, ty = camTileY + sy;
            const Tile& t = lv.at(tx, ty);
            if (t.opaque() || t.type == TileType::Lava || t.type == TileType::Vent || !t.visible()) continue;
            uint32_t h = static_cast<uint32_t>(tx) * 0x8da6b343u ^ static_cast<uint32_t>(ty) * 0xd8163841u ^
                         lv.seed * 0xcb1ab31fu;
            h = (h ^ (h >> 16)) * 0x7feb352du;
            h = (h ^ (h >> 15)) * 0x846ca68bu;
            h ^= h >> 16;
            if ((h & 0x3ffu) > 140u) continue;
            float cx = ox + (tx - camX) * TILE + TILE * 0.5f + static_cast<float>((h >> 10) & 15u) - 7.5f;
            float cy = oy + (ty - camY) * TILE + TILE * 0.5f + static_cast<float>((h >> 14) & 15u) - 7.5f;
            float radius = 34.0f + 34.0f * static_cast<float>((h >> 18) & 31u) / 31.0f;
            if (t.type == TileType::Water || t.type == TileType::Acid) radius *= 0.7f;
            float pulse = 0.8f + 0.2f * std::sin(time_ * 0.6f + tx * 0.37f + ty * 0.53f);
            int a = static_cast<int>((9.0f + 13.0f * static_cast<float>((h >> 23) & 7u) / 7.0f) * pulse);
            Color lc = mixColor(bp.accent, bp.accent2, static_cast<float>((h >> 26) & 7u) / 7.0f);
            gfx_.glow(cx, cy, radius, withAlpha(lc, a), 1.0f);
        }
    }

    // Drifting motes, embers, spores and loose debris.
    drawPlayAtmosphere(ox, oy, camX, camY, false);

    // Terrain glow and pickups / fixtures.
    for (int sy = 0; sy <= VIEW_ROWS; ++sy) {
        for (int sx = 0; sx <= VIEW_COLS; ++sx) {
            int tx = camTileX + sx, ty = camTileY + sy;
            if (!lv.inside(tx, ty)) continue;
            const Tile& t = lv.at(tx, ty);
            bool vis = t.visible();
            bool son = t.sonar() && !vis;
            bool lit = vis || son;
            if (!t.known() && !lit) continue;
            float cx = ox + (tx - camX) * TILE + TILE * 0.5f;
            float cy = oy + (ty - camY) * TILE + TILE * 0.5f;
            float tileBottom = oy + (ty - camY) * TILE + TILE;
            if (lit) {
                if (t.type == TileType::Acid) {
                    gfx_.glow(cx, cy, 24.0f, withAlpha(bp.acidB, 95), 0.62f);
                } else if (t.type == TileType::Lava) {
                    float heat = lavaHeat(t, tx, ty);
                    float pulse = 0.5f + 0.5f * std::sin(time_ * (2.4f + 2.2f * heat) + tx * 0.63f + ty * 0.41f);
                    Color hot = mixColor(rgba(160, 34, 10), rgba(255, 138, 34), heat);
                    int ga = static_cast<int>(55.0f + 95.0f * heat + 25.0f * pulse * heat);
                    gfx_.glow(cx, cy, 27.0f + 10.0f * heat + 4.0f * pulse, withAlpha(hot, ga), 0.9f);
                    if (heat > 0.45f) {
                        gfx_.glow(cx, cy, 10.0f + 5.0f * heat,
                                  rgba(255, 212, 96,
                                       static_cast<int>((heat - 0.45f) * 160.0f * (0.6f + 0.4f * pulse))),
                                  0.8f);
                    }
                    if (heat > 0.50f) {
                        int bubbles = 1 + static_cast<int>(heat * 2.0f);
                        for (int k = 0; k < bubbles; ++k) {
                            float phase = lavaNoise(tx * 7 + k, ty * 11 + k);
                            float speed = 0.35f + 0.35f * lavaNoise(tx + k * 3, ty * 5 + k);
                            float u = std::fmod(time_ * speed + phase, 1.0f);
                            float bx = cx - 10.0f + 20.0f * lavaNoise(tx * 3 + k, ty + k * 2);
                            float by = cy + 10.0f - u * 22.0f;
                            int ba = static_cast<int>(220.0f * (0.35f + 0.65f * heat) * (1.0f - u * 0.55f));
                            gfx_.circle(bx + std::sin(time_ * 2.1f + k + tx) * 2.0f, by, 1.2f + 0.8f * heat,
                                        rgba(255, 190, 70, std::clamp(ba, 0, 255)));
                        }
                    }
                } else if (t.type == TileType::Vent) {
                    if (game.ventCountdown <= 1) {
                        // Eruption is imminent: hot pulse, warning ring and rising embers.
                        float pulse = 0.5f + 0.5f * std::sin(time_ * 9.0f + tx * 0.7f + ty * 0.5f);
                        gfx_.glow(cx, cy, 30.0f + 4.0f * pulse, withAlpha(pal::Red, 150), 0.95f);
                        gfx_.ring(cx, cy, 13.0f + 3.0f * pulse, withAlpha(pal::Amber, 200), 2.0f);
                        gfx_.text(FontId::Pixel, 18, cx, cy - 26.0f, pal::Yellow, "!", TextAlign::Center, true);
                        for (int k = 0; k < 4; ++k) {
                            float u = std::fmod(time_ * 1.7f + k * 0.27f + tx * 0.13f + ty * 0.19f, 1.0f);
                            float emberX = cx + std::sin(k * 2.1f + tx * 0.9f) * 8.0f;
                            float emberY = cy + 6.0f - u * 24.0f;
                            gfx_.circle(emberX, emberY, 1.6f,
                                        withAlpha(pal::Amber, 220 - static_cast<int>(u * 200.0f)));
                        }
                    } else if (game.ventCountdown == 2) {
                        // One turn of warning before the eruption.
                        gfx_.glow(cx, cy, 28.0f, withAlpha(pal::Orange, 155), 0.85f);
                    } else {
                        gfx_.glow(cx, cy, 26.0f, withAlpha(pal::Orange, 125), 0.72f);
                    }
                } else if (t.type == TileType::Water) {
                    gfx_.glow(cx, cy, 20.0f, withAlpha(bp.waterB, 55), 0.45f);
                }
            }
            if (t.obj == ObjType::None) continue;
            SpriteId sid = objectSprite2(t.obj);
            ObjType obj = t.obj;
            float pulse = 0.78f + 0.22f * std::sin(time_ * 2.6f + tx * 0.7f + ty * 1.1f);
            float bob = lit ? std::sin(time_ * 2.1f + tx * 0.9f + ty * 0.7f) * 2.0f : 0.0f;
            float scale = (obj == ObjType::Exit || obj == ObjType::Core || obj == ObjType::Terminal) ? 1.25f : 1.0f;
            Color tint{255, 255, 255, 255};
            int alpha = 255;
            Color gc = objectGlow2(obj);
            if (lit) {
                float rad = obj == ObjType::Core ? 44.0f : (obj == ObjType::Exit ? 34.0f : (obj == ObjType::Terminal ? 30.0f : 22.0f));
                gfx_.glow(cx, cy - 2.0f, rad, withAlpha(gc, obj == ObjType::Core ? 120 : 84), pulse);
                if (obj == ObjType::Core || obj == ObjType::Exit) {
                    gfx_.ring(cx, cy, 11.0f + 2.0f * pulse, withAlpha(gc, 95), 1.2f);
                }
            } else {
                tint = rgba(135, 165, 180, 255);
                alpha = 150;
            }
            gfx_.spriteAnchored(sid, cx, tileBottom - 2.0f + bob, scale, tint, alpha);
        }
    }

    // Defense turrets stand on the chamber floor around the Core.
    for (const Turret& turret : game.turrets) {
        if (turret.x < camTileX - 1 || turret.y < camTileY - 1 || turret.x > camTileX + VIEW_COLS + 1 ||
            turret.y > camTileY + VIEW_ROWS + 1)
            continue;
        const auto& defs = turretDefs();
        if (turret.type < 0 || turret.type >= static_cast<int>(defs.size())) continue;
        const TurretDef& td = defs[static_cast<size_t>(turret.type)];
        float cx = ox + (turret.x - camX) * TILE + TILE * 0.5f;
        float cy = oy + (turret.y - camY) * TILE + TILE * 0.5f;
        float pulse = 0.8f + 0.2f * std::sin(time_ * 2.5f + turret.x * 0.7f + turret.y * 0.4f);
        gfx_.glow(cx, cy, 36.0f, withAlpha(td.color, 84), pulse);
        gfx_.circle(cx, cy + 8.0f, 12.0f, rgba(3, 10, 16, 232));
        gfx_.ring(cx, cy + 8.0f, 12.0f, withAlpha(td.color, 225), 2.0f);
        gfx_.ring(cx, cy + 8.0f, 7.0f, withAlpha(td.color, 100), 1.0f);
        gfx_.sprite(turret.type == 0 ? SpriteId::IconHarpoon : SpriteId::IconEnergy, cx - 14.4f, cy - 16.0f, 1.8f);
    }

    // Disguised mimics look exactly like a tritium deposit.
    for (const Enemy& e : game.enemies) {
        if (e.hp <= 0 || !e.disguised) continue;
        if (e.x < camTileX || e.y < camTileY || e.x > camTileX + VIEW_COLS || e.y > camTileY + VIEW_ROWS) continue;
        const Tile& et = lv.at(e.x, e.y);
        bool vis = et.visible();
        bool shown = vis || (et.known() && !et.sonar());
        if (!shown) continue;
        float cx = ox + (e.x - camX) * TILE + TILE * 0.5f;
        float cy = oy + (e.y - camY) * TILE + TILE * 0.5f;
        float tileBottom = oy + (e.y - camY) * TILE + TILE;
        float pulse = 0.78f + 0.22f * std::sin(time_ * 2.6f + e.x * 0.7f + e.y * 1.1f);
        float bob = vis ? std::sin(time_ * 2.1f + e.x * 0.9f + e.y * 0.7f) * 2.0f : 0.0f;
        Color tint{255, 255, 255, 255};
        int alpha = 255;
        if (vis) gfx_.glow(cx, cy - 2.0f, 22.0f, withAlpha(pal::Cyan, 84), pulse);
        else {
            tint = rgba(135, 165, 180, 255);
            alpha = 150;
        }
        gfx_.spriteAnchored(SpriteId::ObjTritium, cx, tileBottom - 2.0f + bob, 1.0f, tint, alpha);
    }

    // The abyssal maw: an 8×8 colossus drawn across its whole footprint, with
    // a telegraph glow while its breach is winding up.
    for (const Enemy& e : game.enemies) {
        if (e.hp <= 0 || e.type != E_ABYSSMAW || e.burrowed || e.disguised) continue;
        if (!game.isEnemyVisible(e)) continue;
        const float bodyPx = 8.0f * TILE;
        const float left = ox + (e.x - 3 - camX) * TILE;
        const float top = oy + (e.y - 3 - camY) * TILE;
        if (left > ox + PLAY_MAP_W || top > oy + PLAY_MAP_H || left + bodyPx < ox || top + bodyPx < oy) continue;
        const float bottom = top + bodyPx;
        const float cx = left + bodyPx * 0.5f;
        const float cy = top + bodyPx * 0.5f;
        const bool xray = !lv.at(e.x, e.y).visible();
        Color tint = pal::White;
        if (xray) tint = rgba(155, 225, 240, 255);
        else if (e.hitFlash > 0.0f) tint = mixColor(pal::White, pal::Red, clampF(e.hitFlash / 0.2f, 0.0f, 1.0f));
        const int alpha = xray ? 215 : 255;
        const float breathe = 0.94f + 0.06f * std::sin(time_ * 1.3f + e.phase);
        const float bob = std::sin(time_ * 1.1f + e.phase) * 3.0f;
        // Hull-scale shadow and a dread aura you can feel through the porthole.
        gfx_.circle(cx, bottom - 18.0f, bodyPx * 0.44f, rgba(2, 6, 11, 115));
        gfx_.glow(cx, cy, bodyPx * 0.85f, withAlpha(e.glow, 78), 0.85f + 0.15f * std::sin(time_ * 1.7f + e.phase));
        gfx_.ring(cx, bottom - 14.0f, bodyPx * 0.46f, withAlpha(e.glow, 130), 2.5f);
        const float scale = bodyPx / static_cast<float>(std::max(1, gfx_.spriteW(SpriteId::AbyssMaw)));
        gfx_.spriteAnchored(SpriteId::AbyssMaw, cx, bottom - 4.0f + bob, scale * breathe, tint, alpha);
        if (e.telegraph > 0) {
            const float warn = 0.5f + 0.5f * std::sin(time_ * 9.0f);
            gfx_.ring(cx, cy, bodyPx * (0.55f + 0.35f * warn), withAlpha(pal::Red, 150 + static_cast<int>(80 * warn)),
                      3.0f);
            gfx_.text(FontId::Pixel, 24, cx, top - 26.0f, pal::Red, "ПРОРЫВ!", TextAlign::Center, true);
        }
        if (e.stun > 0) gfx_.text(FontId::Pixel, 26, cx, top - 10.0f, pal::Yellow, "!", TextAlign::Center, true);
    }

    // Living creatures.
    for (const Enemy& e : game.enemies) {
        if (e.hp <= 0 || e.disguised) continue;
        if (e.type == E_ABYSSMAW) continue;  // drawn by the colossus pass above
        if (!game.isEnemyVisible(e)) continue;
        if (e.x < camTileX || e.y < camTileY || e.x > camTileX + VIEW_COLS || e.y > camTileY + VIEW_ROWS) continue;
        bool xray = !lv.at(e.x, e.y).visible();
        float cx = ox + (e.x - camX) * TILE + TILE * 0.5f;
        float cy = oy + (e.y - camY) * TILE + TILE * 0.5f;
        float tileTop = oy + (e.y - camY) * TILE;
        float tileBottom = tileTop + TILE;
        float bob = std::sin(time_ * 2.2f + e.phase) * 1.5f;
        Color tint = pal::White;
        if (xray) tint = rgba(155, 225, 240, 255);
        else if (e.hitFlash > 0.0f) tint = mixColor(pal::White, pal::Red, clampF(e.hitFlash / 0.2f, 0.0f, 1.0f));
        int alpha = xray ? 215 : 255;
        float rad = e.boss ? 54.0f : (e.elite ? 34.0f : 22.0f);
        float pulse = 0.8f + 0.2f * std::sin(time_ * 2.5f + e.phase);
        gfx_.circle(cx, tileBottom - 8.0f, e.boss ? 16.0f : (e.elite ? 11.0f : 9.0f), rgba(2, 6, 11, 135));
        if (e.boss || e.elite) {
            gfx_.ring(cx, tileBottom - 8.0f, e.boss ? 17.0f : 12.0f, withAlpha(e.glow, xray ? 90 : 155),
                      e.boss ? 2.0f : 1.2f);
            gfx_.glow(cx, cy, e.boss ? 68.0f : 42.0f, withAlpha(e.glow, 70), pulse);
        }
        gfx_.glow(cx, cy, rad, withAlpha(e.glow, xray ? 65 : 88), pulse);
        float scale = e.boss ? 1.3f : (e.elite ? 1.12f : 1.0f);
        gfx_.spriteAnchored(e.sprite, cx, tileBottom - 1.0f + bob, scale, tint, alpha);
        if (e.stun > 0) {
            gfx_.text(FontId::Pixel, 22, cx, tileTop - 8.0f, pal::Yellow, "!", TextAlign::Center, true);
        }
        if (e.poison > 0) {
            gfx_.circle(cx - 12.0f, tileTop + 6.0f, 2.5f, pal::Green);
        }
        if (e.burn > 0) {
            gfx_.circle(cx + 12.0f, tileTop + 6.0f, 2.5f, pal::Orange);
        }
        if (e.hp < e.maxHp && !e.boss) {
            float bw = 26.0f;
            float bx = cx - bw * 0.5f;
            float by = tileTop + 4.0f;
            gfx_.fillRect(Rect{bx - 1, by - 1, bw + 2, 5}, rgba(2, 8, 14, 225));
            gfx_.fillRect(Rect{bx, by, bw * static_cast<float>(e.hp) / static_cast<float>(std::max(1, e.maxHp)), 3.0f},
                          e.hp * 2 < e.maxHp ? pal::Red : pal::Green);
        }
    }

    // Player shuttle (the sprite matches the hull selected for this dive).
    {
        float px = game.player.x - camX, py = game.player.y - camY;
        if (px > -1.0f && py > -1.0f && px < VIEW_COLS && py < VIEW_ROWS) {
            const ShuttleDef& shuttle = game.currentShuttle();
            const Color accent = shuttle.accent;
            float cx = ox + px * TILE + TILE * 0.5f;
            float cy = oy + py * TILE + TILE * 0.5f;
            float tileBottom = oy + py * TILE + TILE;
            float bob = std::sin(time_ * 2.4f) * 1.2f;
            Color tint = pal::White;
            if (game.player.hitFlash > 0.0f)
                tint = mixColor(pal::White, pal::Red, clampF(game.player.hitFlash / 0.26f, 0.0f, 1.0f));
            gfx_.circle(cx, tileBottom - 8.0f, 10.0f, rgba(2, 6, 11, 125));
            gfx_.glow(cx, cy, 60.0f, withAlpha(accent, game.player.stealthTurns > 0 ? 45 : 88),
                      0.86f + 0.14f * std::sin(time_ * 2.0f));
            if (game.player.shield > 0) {
                float pulse = 0.5f + 0.5f * std::sin(time_ * 4.0f);
                gfx_.glow(cx, cy, 52.0f, withAlpha(pal::CyanBright, 45 + static_cast<int>(25.0f * pulse)), 0.9f);
                gfx_.ring(cx, cy + 10.0f, 19.0f + 1.5f * pulse, withAlpha(pal::CyanBright, 185), 2.0f);
            }
            if (game.player.symbiosisTurns > 0) {
                float pulse = 0.5f + 0.5f * std::sin(time_ * 3.2f);
                gfx_.ring(cx, cy + 10.0f, 21.0f + 2.0f * pulse, withAlpha(pal::Green, 150), 1.5f);
            }
            gfx_.ring(cx, cy + 12.0f, 17.0f,
                      withAlpha(accent, 60 + static_cast<int>(25.0f * std::sin(time_ * 2.6f))), 1.0f);
            int alpha = game.player.stealthTurns > 0 ? 165 : 255;
            gfx_.spriteAnchored(shuttle.shipSprite, cx, tileBottom - 1.0f + bob, 0.8f, tint, alpha);
        }
    }

    // Foreground motes and debris pass in front of the shuttle and creatures.
    drawPlayAtmosphere(ox, oy, camX, camY, true);

    // Floating numbers, sparks and rings.
    for (const Effect& fx : game.effects) {
        const float sx = ox + (fx.x - camX) * TILE;
        const float sy = oy + (fx.y - camY) * TILE;
        const float ex = fx.kind == FxKind::Beam || fx.kind == FxKind::Arc ? ox + (fx.x2 - camX) * TILE : sx;
        const float ey = fx.kind == FxKind::Beam || fx.kind == FxKind::Arc ? oy + (fx.y2 - camY) * TILE : sy;
        const float margin = std::max(60.0f, fx.size * TILE * 1.6f);
        if (std::min(sx, ex) < ox - margin || std::max(sx, ex) > ox + PLAY_MAP_W + margin ||
            std::min(sy, ey) < oy - margin || std::max(sy, ey) > oy + PLAY_MAP_H + margin)
            continue;
        drawMapEffect2(gfx_, fx, ox, oy, camX, camY, time_);
    }

    // Aiming preview.
    if (game.targeting) {
        const AimKind aim = game.aimKind;
        const int range = std::max(1, game.aimRange());
        const Color aimCol = aim == AimKind::Dash      ? game.currentShuttle().accent
                             : aim == AimKind::ThermalLance ? pal::Orange
                             : aim == AimKind::VoidHarpoon  ? pal::Violet
                                                            : pal::Yellow;
        float ptx = game.player.x - camX, pty = game.player.y - camY;
        gfx_.rectOutline(Rect{ox + ptx * TILE + 1.0f, oy + pty * TILE + 1.0f, TILE - 2.0f, TILE - 2.0f}, aimCol, 2.0f);
        Rect mapArea{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
        int ttx = -1, tty = -1;
        if (mapArea.contains(mouseX_, mouseY_)) {
            ttx = static_cast<int>(std::floor(camX + (mouseX_ - PLAY_MAP_X) / TILE));
            tty = static_cast<int>(std::floor(camY + (mouseY_ - PLAY_MAP_Y) / TILE));
            if (!lv.inside(ttx, tty)) ttx = tty = -1;
        }
        if (aim == AimKind::Dash) {
            for (int dy = -range; dy <= range; ++dy) {
                for (int dx = -range; dx <= range; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) > range) continue;
                    int x = game.player.x + dx, y = game.player.y + dy;
                    if (!game.canDashTo(x, y)) continue;
                    float sx = x - camX, sy = y - camY;
                    if (sx < -1.0f || sy < -1.0f || sx >= VIEW_COLS || sy >= VIEW_ROWS) continue;
                    Rect cell{ox + sx * TILE + 3.0f, oy + sy * TILE + 3.0f, TILE - 6.0f, TILE - 6.0f};
                    gfx_.fillRect(cell, withAlpha(aimCol, 18));
                    gfx_.rectOutline(cell, withAlpha(aimCol, 105), 1.0f);
                }
            }
            if (ttx >= 0) {
                bool ok = game.canDashTo(ttx, tty);
                Color pc = ok ? pal::Green : pal::Red;
                float sx = ttx - camX, sy = tty - camY;
                if (sx >= -1.0f && sy >= -1.0f && sx < VIEW_COLS && sy < VIEW_ROWS) {
                    Rect cell{ox + sx * TILE + 1.0f, oy + sy * TILE + 1.0f, TILE - 2.0f, TILE - 2.0f};
                    gfx_.fillRect(cell, withAlpha(pc, 44));
                    gfx_.rectOutline(cell, pc, 2.0f);
                }
            }
        } else if (ttx >= 0) {
            {
                auto pts = linePointsApp2(game.player.x, game.player.y, ttx, tty);
                std::vector<Vec2i> path;
                bool hit = false;
                int steps = 0;
                const bool pierce = aim == AimKind::ThermalLance || aim == AimKind::VoidHarpoon;
                for (size_t i = 1; i < pts.size() && steps < range; ++i) {
                    int cx = pts[i].x, cy = pts[i].y;
                    if (!lv.inside(cx, cy)) break;
                    if (lv.opaque(cx, cy)) break;
                    ++steps;
                    path.push_back({cx, cy});
                    if (game.enemyAt(cx, cy) != nullptr) {
                        hit = true;
                        if (!pierce) break;
                    }
                }
                Color pc = aim == AimKind::Harpoon ? (hit ? pal::Red : pal::Yellow) : aimCol;
                for (size_t i = 0; i < path.size(); ++i) {
                    float sx = path[i].x - camX, sy = path[i].y - camY;
                    if (sx < -1.0f || sy < -1.0f || sx >= VIEW_COLS || sy >= VIEW_ROWS) continue;
                    Rect cell{ox + sx * TILE + 2.0f, oy + sy * TILE + 2.0f, TILE - 4.0f, TILE - 4.0f};
                    gfx_.fillRect(cell, withAlpha(pc, i + 1 == path.size() ? 44 : 20));
                    gfx_.rectOutline(cell, i + 1 == path.size() ? pc : withAlpha(pc, 150), i + 1 == path.size() ? 2.0f : 1.0f);
                }
                if (path.empty()) {
                    // Mouse is on the player's tile; still show a small reticle.
                    gfx_.rectOutline(Rect{mouseX_ - 12.0f, mouseY_ - 12.0f, 24.0f, 24.0f}, pal::TextDim, 1.0f);
                }
            }
        }
    }

    // Turret placement preview (Core Defense).
    if (overlay_ == Overlay::None && game.isDefense() && turretPlacement_ >= 0) {
        const int R = DEFENSE_TURRET_RADIUS;
        Rect zone{ox + (game.coreX - R - camX) * TILE, oy + (game.coreY - R - camY) * TILE,
                  static_cast<float>((2 * R + 1) * TILE), static_cast<float>((2 * R + 1) * TILE)};
        gfx_.rectOutline(zone, withAlpha(pal::Cyan, 85), 1.0f);
        Rect mapArea{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
        if (mapArea.contains(mouseX_, mouseY_)) {
            int htx = static_cast<int>(std::floor(camX + (mouseX_ - PLAY_MAP_X) / TILE));
            int hty = static_cast<int>(std::floor(camY + (mouseY_ - PLAY_MAP_Y) / TILE));
            if (lv.inside(htx, hty)) {
                bool ok = game.canPlaceTurret(turretPlacement_, htx, hty, nullptr);
                Color c = ok ? pal::Green : pal::Red;
                float cellX = ox + (htx - camX) * TILE;
                float cellY = oy + (hty - camY) * TILE;
                Rect cell{cellX + 1.0f, cellY + 1.0f, TILE - 2.0f, TILE - 2.0f};
                gfx_.fillRect(cell, withAlpha(c, 55));
                gfx_.rectOutline(cell, c, 2.0f);
                if (ok) {
                    float cx = cellX + TILE * 0.5f, cy = cellY + TILE * 0.5f;
                    gfx_.glow(cx, cy, 30.0f, withAlpha(pal::Cyan, 70), 1.0f);
                    gfx_.sprite(turretPlacement_ == 0 ? SpriteId::IconHarpoon : SpriteId::IconEnergy,
                                cx - 14.4f, cy - 16.0f, 1.8f, Color{255, 255, 255, 255}, 210);
                }
            }
        }
    }

    // Hover tooltip payload.
    if (overlay_ == Overlay::None && !game.targeting && turretPlacement_ < 0) {
        Rect mapArea{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
        if (mapArea.contains(mouseX_, mouseY_)) {
            int htx = static_cast<int>(std::floor(camX + (mouseX_ - PLAY_MAP_X) / TILE));
            int hty = static_cast<int>(std::floor(camY + (mouseY_ - PLAY_MAP_Y) / TILE));
            if (lv.inside(htx, hty)) {
                const Tile& t = lv.at(htx, hty);
                if (t.known() || t.visible()) {
                    Enemy* e = game.enemyAt(htx, hty);
                    if (e && game.isEnemyVisible(*e)) {
                        const EnemyDef& ed = enemyDef(e->type);
                        hoverActive_ = true;
                        hoverTitle_ = e->name;
                        hoverBody_ = fmt("HP %d / %d · броня %d\n%s\n%s", e->hp, e->maxHp, e->armor, ed.role.c_str(),
                                         ed.desc.c_str());
                        hoverX_ = mouseX_;
                        hoverY_ = mouseY_;
                    } else if (t.obj != ObjType::None) {
                        hoverActive_ = true;
                        hoverX_ = mouseX_;
                        hoverY_ = mouseY_;
                        switch (t.obj) {
                            case ObjType::Tritium:
                                hoverTitle_ = "Залежь трития";
                                hoverBody_ = fmt("Тритий +%d. Ступите на клетку, чтобы забрать ресурс.", std::max(1, t.amount));
                                break;
                            case ObjType::Terminal:
                                hoverTitle_ = "Терминал Древних";
                                hoverBody_ = "Нажмите E, чтобы расшифровать одну из хроник И'Тарров.";
                                break;
                            case ObjType::Exit:
                                hoverTitle_ = "Разлом погружения";
                                hoverBody_ = "Нажмите E, чтобы спуститься в следующий сектор.";
                                break;
                            case ObjType::Core:
                                if (game.isDefense()) {
                                    hoverTitle_ = "Ядро Тритона";
                                    hoverBody_ = fmt("Защищайте Ядро. Прочность: %d / %d. Бурите породу и ставьте "
                                                     "турели рядом.",
                                                     game.coreHp, game.coreMaxHp);
                                } else {
                                    hoverTitle_ = "Сердце Тритона";
                                    hoverBody_ = "Победите Пожирателя Глубин и нажмите E, чтобы сделать финальный "
                                                 "выбор.";
                                }
                                break;
                            case ObjType::Repair:
                                hoverTitle_ = "Ремкомплект";
                                hoverBody_ = "Нажмите 1, чтобы восстановить 30 корпуса.";
                                break;
                            case ObjType::Cell:
                                hoverTitle_ = "Энергоячейка";
                                hoverBody_ = "Нажмите 2, чтобы восстановить 4 энергии.";
                                break;
                            case ObjType::Antidote:
                                hoverTitle_ = "Антидот";
                                hoverBody_ = "Нажмите 3, чтобы снять яд и страх и восстановить 10 корпуса.";
                                break;
                            case ObjType::Oxygen:
                                hoverTitle_ = "Кислородный баллон";
                                hoverBody_ = fmt("Ступите на клетку, чтобы забрать баллон в отсек (не более %d шт.). "
                                                 "Клавиша 4 пополняет %d кислорода.",
                                                 OXYGEN_ITEM_PICKUP_CAP, OXYGEN_CANISTER_REFILL);
                                break;
                            case ObjType::AirPocket:
                                hoverTitle_ = "Воздушный карман";
                                hoverBody_ =
                                    fmt("Нажмите E, чтобы вдохнуть: +%d кислорода. Осталось вдохов: %d.",
                                        OXYGEN_POCKET_REFILL, std::max(0, t.amount));
                                break;
                            case ObjType::Artifact:
                                hoverTitle_ = "Осколок И'Тарров";
                                hoverBody_ = "Реликвия Древних. +1 к урону до конца погружения.";
                                break;
                            default:
                                hoverActive_ = false;
                                break;
                        }
                    } else if (t.type == TileType::Acid) {
                        hoverActive_ = true;
                        hoverTitle_ = "Кислота";
                        hoverBody_ = "Разъедает корпус в конце каждого хода, проведённого в луже.";
                        hoverX_ = mouseX_;
                        hoverY_ = mouseY_;
                    } else if (t.type == TileType::Vent) {
                        hoverActive_ = true;
                        hoverTitle_ = "Термальное жерло";
                        std::string when = game.ventCountdown <= 1
                                               ? tr("Выброс в этом ходу.")
                                               : fmt("До выброса ходов: %d.", game.ventCountdown);
                        hoverBody_ =
                            fmt("Непроходимая раскалённая порода. Раз в %d ходов выбрасывает перегретый пар, "
                                "обжигая всё в соседних клетках. Сонар и оружие сквозь неё не проходят. %s",
                                VENT_PERIOD, when.c_str());
                        hoverX_ = mouseX_;
                        hoverY_ = mouseY_;
                    } else if (t.type == TileType::Water) {
                        hoverActive_ = true;
                        hoverTitle_ = "Вода";
                        hoverBody_ = "Проходима. Челнок не теряет скорость.";
                        hoverX_ = mouseX_;
                        hoverY_ = mouseY_;
                    }
                }
            }
        }
    }
}

void App::drawPlayAtmosphere(float ox, float oy, float camX, float camY, bool foreground) {
    Level& lv = game.level;
    if (lv.w <= 0) return;
    // The dead plain drifts a thinner, colder snowfall than the live biomes.
    const bool abyssalArt = game.isAbyssal();
    const Palette& bp = abyssalArt ? abyssalPalette() : biomeDef(lv.biomeId).palette;
    const float t = time_;
    const uint32_t seed = lv.seed * 0x9e3779b9u + static_cast<uint32_t>(lv.biomeId + 1) * 0x85ebca6bu +
                          0x1b873593u;
    const bool hot = !abyssalArt && (biomeDef(lv.biomeId).wallStyle == WallStyle::Volcanic ||
                                     game.mode == GameMode::LavaReefs);
    const bool tech = !abyssalArt && (biomeDef(lv.biomeId).wallStyle == WallStyle::Ruins ||
                                      biomeDef(lv.biomeId).wallStyle == WallStyle::Ship ||
                                      biomeDef(lv.biomeId).wallStyle == WallStyle::Core);
    const float margin = 48.0f;
    const float wrapW = PLAY_MAP_W + margin * 2.0f;
    const float wrapH = PLAY_MAP_H + margin * 2.0f;
    const float camPx = camX * static_cast<float>(TILE);
    const float camPy = camY * static_cast<float>(TILE);
    auto h01 = [&](uint32_t id, uint32_t salt) { return hash01App(id, salt, seed); };
    auto posX = [&](uint32_t id, uint32_t salt, float drift, float swayAmp, float swayFreq,
                    float swayPhase) {
        float base = h01(id, salt) * wrapW;
        return ox - margin +
               wrapF(base + drift * t + std::sin(t * swayFreq + swayPhase) * swayAmp - camPx, wrapW);
    };
    auto posY = [&](uint32_t id, uint32_t salt, float drift, float swayAmp, float swayFreq,
                    float swayPhase) {
        float base = h01(id, salt) * wrapH;
        return oy - margin +
               wrapF(base + drift * t + std::cos(t * swayFreq + swayPhase) * swayAmp - camPy, wrapH);
    };

    if (foreground) {
        // Near-camera layer: larger, faster particles and tumbling debris that
        // pass in front of creatures and add parallax depth to the viewport.
        for (uint32_t i = 0; i < 2; ++i) {
            uint32_t id = 7000u + i;
            float x = posX(id, 101, (h01(id, 102) - 0.5f) * 18.0f, 16.0f, 0.35f, i * 1.4f);
            float y = posY(id, 103, (h01(id, 104) - 0.5f) * 10.0f, 14.0f, 0.3f, i * 2.1f);
            Color c = hot ? rgba(255, 140, 60, 255) : mixColor(bp.accent, bp.accent2, h01(id, 105));
            gfx_.glow(x, y, 110.0f + 90.0f * h01(id, 106), withAlpha(c, 14), 0.9f);
        }
        for (uint32_t i = 0; i < 14; ++i) {
            uint32_t id = 7200u + i;
            float x = posX(id, 111, (h01(id, 112) - 0.5f) * 16.0f, 10.0f, 0.4f + h01(id, 113), i * 1.9f);
            float y = posY(id, 114, (h01(id, 115) - 0.5f) * 12.0f, 8.0f, 0.3f + h01(id, 116), i * 1.1f);
            float size = h01(id, 117) > 0.6f ? 3.0f : 2.0f;
            int a = 30 + static_cast<int>(55.0f * h01(id, 118));
            Color mc = hot ? rgba(255, 190, 120) : mixColor(mixColor(bp.accent, pal::White, 0.65f), pal::White, 0.4f);
            gfx_.fillRect(Rect{std::floor(x), std::floor(y), size, size}, withAlpha(mc, a));
        }
        for (uint32_t i = 0; i < 4; ++i) {
            uint32_t id = 7400u + i;
            int idx = static_cast<int>((id * 7u + static_cast<uint32_t>(lv.biomeId)) %
                                       static_cast<uint32_t>(TILE_DEBRIS));
            float scale = 1.5f + 1.0f * h01(id, 121);
            float x = posX(id, 122, (h01(id, 123) - 0.5f) * 20.0f, 14.0f, 0.35f + h01(id, 124) * 0.4f,
                           i * 2.2f);
            float y = posY(id, 125, (h01(id, 126) - 0.5f) * 14.0f, 12.0f, 0.28f + h01(id, 127) * 0.4f,
                           i * 1.6f);
            float size = 16.0f * scale;
            float angle = h01(id, 128) * 360.0f + t * (h01(id, 129) - 0.5f) * 28.0f;
            gfx_.debris(lv.biomeId, idx, Rect{x - size * 0.5f, y - size * 0.5f, size, size},
                        60 + static_cast<int>(45.0f * h01(id, 130)), h01(id, 131) > 0.5f, angle);
        }
        return;
    }

    // Broad, slow haze blobs tinted by the biome accent.
    for (uint32_t i = 0; i < 4; ++i) {
        float x = posX(i, 21, 4.0f + 5.0f * h01(i, 23), 12.0f, 0.09f, i * 1.7f);
        float y = posY(i, 22, (h01(i, 26) - 0.5f) * 4.0f, 18.0f, 0.07f, i * 2.3f);
        float radius = 160.0f + 150.0f * h01(i, 24);
        Color c = hot ? rgba(255, 124, 50, 255) : mixColor(bp.accent, bp.accent2, h01(i, 25));
        gfx_.glow(x, y, radius, withAlpha(c, 16), 1.0f);
    }

    // Fine marine snow drifting with the current.
    Color moteBase = mixColor(bp.accent, pal::White, 0.65f);
    for (uint32_t i = 0; i < 150; ++i) {
        uint32_t id = 1000u + i;
        float x = posX(id, 31, (h01(id, 32) - 0.5f) * 7.0f, 6.0f, 0.22f, i * 1.31f);
        float y = posY(id, 33, 3.0f + h01(id, 34) * 8.0f, 3.0f, 0.17f, i * 0.73f);
        float tw = 0.55f + 0.45f * std::sin(t * (0.6f + h01(id, 35)) + i * 2.1f);
        int a = static_cast<int>((30.0f + 92.0f * h01(id, 36)) * tw);
        if (a < 5) continue;
        float size = h01(id, 37) < 0.7f ? 1.0f : (h01(id, 37) < 0.93f ? 2.0f : 3.0f);
        Color c = withAlpha(mixColor(moteBase, bp.accent2, h01(id, 38) * 0.45f), a);
        gfx_.fillRect(Rect{std::floor(x), std::floor(y), size, size}, c);
    }

    if (hot) {
        // Rising embers and drifting ash in volcanic biomes and Lava Reefs.
        for (uint32_t i = 0; i < 54; ++i) {
            uint32_t id = 2000u + i;
            float x = posX(id, 42, (h01(id, 44) - 0.5f) * 5.0f, 9.0f, 0.5f + h01(id, 43), i * 1.3f);
            float y = posY(id, 45, -(12.0f + 26.0f * h01(id, 41)), 4.0f, 0.31f, i * 0.7f);
            float flick = 0.5f + 0.5f * std::sin(t * (5.0f + 7.0f * h01(id, 46)) + i * 1.7f);
            int a = static_cast<int>((45.0f + 175.0f * flick) * (0.35f + 0.65f * h01(id, 47)));
            if (a < 12) continue;
            Color c = mixColor(rgba(255, 92, 24), rgba(255, 226, 140), h01(id, 48));
            float len = 1.5f + 2.5f * h01(id, 49);
            gfx_.fillRect(Rect{std::floor(x), std::floor(y), 1.0f, len}, withAlpha(c, a / 2));
            gfx_.fillRect(Rect{std::floor(x), std::floor(y), 1.0f, 1.0f}, withAlpha(c, a));
            if (a > 150 && h01(id, 50) > 0.7f) gfx_.glow(x, y, 6.0f, withAlpha(c, 55), 0.8f);
        }
        for (uint32_t i = 0; i < 58; ++i) {
            uint32_t id = 2300u + i;
            float x = posX(id, 52, (h01(id, 53) - 0.5f) * 6.0f, 5.0f, 0.3f + h01(id, 54), i * 1.1f);
            float y = posY(id, 55, 5.0f + h01(id, 51) * 10.0f, 2.0f, 0.21f, i * 0.6f);
            int a = 18 + static_cast<int>(44.0f * h01(id, 56));
            Color c = mixColor(rgba(124, 74, 56), bp.floorHi, h01(id, 57) * 0.5f);
            float w = h01(id, 58) > 0.55f ? 2.0f : 1.0f;
            gfx_.fillRect(Rect{std::floor(x), std::floor(y), w, 1.0f}, withAlpha(c, a));
        }
    } else if (tech) {
        // Derelict machinery: sparse indicator sparks and slower rising bubbles.
        for (uint32_t i = 0; i < 14; ++i) {
            uint32_t id = 2650u + i;
            float x = posX(id, 62, (h01(id, 63) - 0.5f) * 5.0f, 8.0f, 0.3f + h01(id, 64), i * 1.7f);
            float y = posY(id, 65, -(4.0f + 8.0f * h01(id, 66)), 5.0f, 0.25f + h01(id, 67), i * 1.3f);
            float pulse = 0.5f + 0.5f * std::sin(t * (1.4f + h01(id, 68) * 2.2f) + i * 2.3f);
            int a = static_cast<int>(95.0f * pulse * (0.3f + 0.7f * h01(id, 69)));
            if (a < 8) continue;
            Color c = mixColor(bp.accent, bp.accent2, h01(id, 70));
            gfx_.glow(x, y, 5.0f + 4.0f * h01(id, 72), withAlpha(c, a / 2), 0.9f);
            gfx_.fillRect(Rect{std::floor(x), std::floor(y), 1.0f, 2.0f},
                          withAlpha(mixColor(c, pal::White, 0.45f), std::min(220, a + 55)));
        }
        for (uint32_t i = 0; i < 10; ++i) {
            uint32_t id = 2800u + i;
            float x = posX(id, 72, (h01(id, 73) - 0.5f) * 4.0f, 7.0f, 0.4f + h01(id, 74), i * 2.3f);
            float y = posY(id, 75, -(6.0f + 14.0f * h01(id, 76)), 3.0f, 0.3f, i * 0.9f);
            float r = 1.0f + 1.6f * h01(id, 77);
            int a = 28 + static_cast<int>(40.0f * h01(id, 78));
            gfx_.ring(x, y, r, withAlpha(bp.accent2, a), 1.0f);
            gfx_.circle(x - r * 0.3f, y - r * 0.3f, std::max(0.6f, r * 0.25f),
                        withAlpha(pal::White, std::min(150, a + 30)));
        }
    } else {
        // Bioluminescent plankton with a slow firefly pulse.
        for (uint32_t i = 0; i < 30; ++i) {
            uint32_t id = 2600u + i;
            float x = posX(id, 62, (h01(id, 63) - 0.5f) * 6.0f, 10.0f, 0.35f + h01(id, 64), i * 1.9f);
            float y = posY(id, 65, (h01(id, 66) - 0.5f) * 5.0f, 8.0f, 0.3f + h01(id, 67), i * 1.2f);
            float pulse = 0.5f + 0.5f * std::sin(t * (0.8f + h01(id, 68) * 1.5f) + i * 1.9f);
            int a = static_cast<int>(110.0f * pulse * (0.35f + 0.65f * h01(id, 69)));
            if (a < 8) continue;
            Color c = mixColor(bp.accent2, bp.accent, h01(id, 70));
            float r = 1.2f + 2.2f * h01(id, 71);
            gfx_.glow(x, y, 5.0f + r * 3.0f, withAlpha(c, a / 2), 0.9f);
            gfx_.circle(x, y, 1.0f + r * 0.35f,
                        withAlpha(mixColor(c, pal::White, 0.55f), std::min(210, a + 55)));
        }
        // Sparse rising bubbles.
        for (uint32_t i = 0; i < 20; ++i) {
            uint32_t id = 2800u + i;
            float x = posX(id, 72, (h01(id, 73) - 0.5f) * 4.0f, 7.0f, 0.4f + h01(id, 74), i * 2.3f);
            float y = posY(id, 75, -(8.0f + 18.0f * h01(id, 76)), 3.0f, 0.3f, i * 0.9f);
            float r = 1.2f + 2.0f * h01(id, 77);
            int a = 35 + static_cast<int>(50.0f * h01(id, 78));
            gfx_.ring(x, y, r, withAlpha(bp.accent2, a), 1.0f);
            gfx_.circle(x - r * 0.3f, y - r * 0.3f, std::max(0.6f, r * 0.25f),
                        withAlpha(pal::White, std::min(160, a + 30)));
        }
    }

    // Larger loose debris tumbling slowly through the foreground haze.
    for (uint32_t i = 0; i < 12; ++i) {
        uint32_t id = 3000u + i;
        int idx = static_cast<int>((id * 5u + static_cast<uint32_t>(lv.biomeId)) %
                                   static_cast<uint32_t>(TILE_DEBRIS));
        float scale = 1.0f + 0.95f * h01(id, 80);
        float x = posX(id, 82, (h01(id, 83) - 0.5f) * 6.0f, 12.0f, 0.3f + h01(id, 84) * 0.4f, i * 1.7f);
        float y = posY(id, 85, 2.0f + 7.0f * h01(id, 86), 9.0f, 0.25f + h01(id, 87) * 0.5f, i * 1.1f);
        float size = 16.0f * scale;
        bool flip = h01(id, 88) > 0.5f;
        float angle = h01(id, 90) * 360.0f + t * (h01(id, 91) - 0.5f) * 22.0f;
        int a = 105 + static_cast<int>(85.0f * h01(id, 89));
        gfx_.debris(lv.biomeId, idx, Rect{x - size * 0.5f, y - size * 0.5f, size, size}, a, flip, angle);
    }
}

void App::drawTooltip() {
    if (!hoverActive_) return;
    const float w = 344.0f;
    auto lines = gfx_.wrapText(FontId::Pixel, 18, hoverBody_, w - 28.0f);
    float step = gfx_.lineStep(FontId::Pixel, 18) + 2.0f;
    float h = 14.0f + 26.0f + 8.0f + lines.size() * step + 10.0f;
    float x = hoverX_ + 20.0f;
    if (x + w > 1256.0f) x = hoverX_ - w - 16.0f;
    float y = hoverY_ + 20.0f;
    if (y + h > 700.0f) y = hoverY_ - h - 14.0f;
    x = clampF(x, 8.0f, 1280.0f - w - 8.0f);
    y = clampF(y, 8.0f, 720.0f - h - 8.0f);
    Rect r{x, y, w, h};
    gfx_.glow(r.cx(), r.cy(), w * 0.7f, withAlpha(pal::Cyan, 20), 1.0f);
    gfx_.fillRect(r, rgba(4, 17, 26, 246));
    gfx_.rectOutline(r, pal::BorderHi, 1.0f);
    gfx_.cornerBrackets(r, pal::CyanBright, 7.0f, 2.0f);
    gfx_.text(FontId::Bold, 20, r.x + 14.0f, r.y + 11.0f, pal::CyanBright, hoverTitle_, TextAlign::Left, true);
    gfx_.textWrapped(FontId::Pixel, 18, r.x + 14.0f, r.y + 43.0f, w - 28.0f, pal::Text, hoverBody_, 2.0f);
}

// ---------------------------------------------------------------------------
// Main play screen
// ---------------------------------------------------------------------------

void App::drawPlay() {
    Level& lv = game.level;
    if (lv.w <= 0) return;
    const BiomeDef& bio = biomeDef(lv.biomeId);

    gfx_.fillRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(3, 9, 16, 255));

    float camX = clampedCameraX();
    float camY = clampedCameraY();
    float shakeX = 0.0f, shakeY = 0.0f;
    if (game.shakeTime > 0.0f) {
        float amp = std::min(5.0f, game.shakeTime * 46.0f);
        shakeX = std::round(std::sin(time_ * 73.0f + 1.3f) * amp);
        shakeY = std::round(std::cos(time_ * 61.0f) * amp);
    }

    // Map frame and viewport.
    Rect frame{PLAY_FRAME_X, PLAY_FRAME_Y, PLAY_FRAME_W, PLAY_FRAME_H};
    gfx_.fillRect(frame, rgba(2, 9, 16, 255));
    gfx_.rectOutline(frame, pal::Border, 1.0f);
    gfx_.pushClip(Rect{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H});
    drawPlayMap(camX, camY, shakeX, shakeY);
    if (game.isStory() && game.storyEvent == 1 && game.storyShrapnelX >= 0 && game.storyShrapnelY >= 0) {
        // Shrapnel telegraph: the 2×2 volley zone is visible one turn ahead.
        const float pulse = 0.5f + 0.5f * std::sin(time_ * 8.0f);
        Rect zone{PLAY_MAP_X + (game.storyShrapnelX - camX) * TILE,
                  PLAY_MAP_Y + (game.storyShrapnelY - camY) * TILE, 2.0f * TILE, 2.0f * TILE};
        gfx_.fillRect(zone, withAlpha(pal::Orange, static_cast<int>(34 + 28 * pulse)));
        gfx_.rectOutline(zone, withAlpha(pal::Orange, 220), 2.0f);
        gfx_.text(FontId::Pixel, 18, zone.cx(), zone.y + 18.0f, pal::Yellow, tr("ЗАЛП"), TextAlign::Center, true);
    }
    if (game.fxFlash > 0.0f) {
        const float k = clampF(game.fxFlash / std::max(0.001f, game.fxFlashMax), 0.0f, 1.0f);
        gfx_.fillRect(Rect{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H},
                      withAlpha(game.fxFlashColor, static_cast<int>(game.fxFlashColor.a * k)));
    }
    {
        // Soft inner shadow so the viewport reads as a porthole into the abyss.
        const Rect mapR{PLAY_MAP_X, PLAY_MAP_Y, PLAY_MAP_W, PLAY_MAP_H};
        gfx_.gradientRect(Rect{mapR.x, mapR.y, mapR.w, 52.0f}, rgba(1, 4, 9, 115), rgba(1, 4, 9, 0), false);
        gfx_.gradientRect(Rect{mapR.x, mapR.bottom() - 52.0f, mapR.w, 52.0f}, rgba(1, 4, 9, 0),
                          rgba(1, 4, 9, 115), false);
        gfx_.gradientRect(Rect{mapR.x, mapR.y, 44.0f, mapR.h}, rgba(1, 4, 9, 95), rgba(1, 4, 9, 0), true);
        gfx_.gradientRect(Rect{mapR.right() - 44.0f, mapR.y, 44.0f, mapR.h}, rgba(1, 4, 9, 0),
                          rgba(1, 4, 9, 95), true);
    }
    gfx_.popClip();
    gfx_.cornerBrackets(frame, withAlpha(pal::CyanBright, 190), 12.0f, 2.0f);

    const float mapCx = PLAY_MAP_X + PLAY_MAP_W * 0.5f;

    // Boss health bar.
    const Enemy* boss = nullptr;
    for (const Enemy& e : game.enemies) {
        if (e.boss && e.hp > 0 && !e.countedDead && (game.isEnemyVisible(e) || e.aggroed)) {
            boss = &e;
            break;
        }
    }
    if (boss) {
        Rect bar{mapCx - 200.0f, PLAY_FRAME_Y + 8.0f, 400.0f, 42.0f};
        gfx_.glow(mapCx, bar.y + 20.0f, 250.0f, withAlpha(pal::Red, 28), 1.0f);
        gfx_.fillRect(bar, rgba(18, 6, 11, 238));
        gfx_.rectOutline(bar, withAlpha(pal::Red, 220), 1.0f);
        gfx_.cornerBrackets(bar, pal::Red, 8.0f, 2.0f);
        gfx_.text(FontId::Pixel, 21, bar.x + 14.0f, bar.y + 4.0f, pal::Yellow, boss->name, TextAlign::Left, true);
        gfx_.text(FontId::Pixel, 19, bar.right() - 14.0f, bar.y + 6.0f, pal::Text,
                  fmt("%d / %d", boss->hp, boss->maxHp), TextAlign::Right);
        Rect hb{bar.x + 14.0f, bar.y + 27.0f, bar.w - 28.0f, 7.0f};
        gfx_.fillRect(hb, rgba(40, 11, 18, 255));
        gfx_.fillRect(Rect{hb.x, hb.y, hb.w * static_cast<float>(boss->hp) / static_cast<float>(std::max(1, boss->maxHp)), hb.h},
                      boss->hp * 3 < boss->maxHp ? pal::Orange : pal::Red);
        gfx_.rectOutline(hb, pal::Border, 1.0f);
    }

    // Contextual prompt pill.
    if (overlay_ == Overlay::None) {
        const Tile& pt = lv.at(game.player.x, game.player.y);
        std::string prompt;
        Color pcol = pal::CyanBright;
        if (game.targeting) {
            if (game.aimKind == AimKind::Dash) {
                prompt = "РЫВОК: ЛКМ ПО КЛЕТКЕ · КЛАВИШИ НАПРАВЛЕНИЯ · ESC — ОТМЕНА";
                pcol = game.currentShuttle().accent;
            } else if (game.aimKind == AimKind::ThermalLance) {
                prompt = "ТЕРМОЗАЛП: ЛКМ ПО НАПРАВЛЕНИЮ · КЛАВИШИ · ESC — ОТМЕНА";
                pcol = pal::Orange;
            } else if (game.aimKind == AimKind::VoidHarpoon) {
                prompt = "ГАРПУН ПУСТОТЫ: ЛКМ ПО ЛИНИИ · КЛАВИШИ · ESC — ОТМЕНА";
                pcol = pal::Violet;
            } else {
                prompt = "ГАРПУН: ЛКМ ПО ЦЕЛИ · КЛАВИШИ НАПРАВЛЕНИЯ · ESC — ОТМЕНА";
                pcol = pal::Yellow;
            }
        } else if (game.isDefense() && turretPlacement_ >= 0) {
            prompt = "ТУРЕЛЬ: ЛКМ ПО КЛЕТКЕ У ЯДРА · ESC — ОТМЕНА";
            pcol = pal::Amber;
        } else if (game.isStory() && pt.obj == ObjType::Terminal) {
            prompt = storyNodePrompt(pt);
        } else if (game.isStory() && pt.obj == ObjType::Exit) {
            prompt = tr("E — ЗАВЕРШИТЬ ЭКСПЕДИЦИЮ");
            pcol = pal::Green;
        } else if (pt.obj == ObjType::Exit) {
            prompt = "E — ПОГРУЗИТЬСЯ В СЛЕДУЮЩИЙ СЕКТОР";
        } else if (pt.obj == ObjType::Terminal) {
            prompt = "E — РАСШИФРОВАТЬ ТЕРМИНАЛ";
        } else if (pt.obj == ObjType::AirPocket) {
            if (game.player.oxygen < game.player.maxOxygen) {
                prompt = fmt("E — ВДОХНУТЬ КИСЛОРОД (+%d)", OXYGEN_POCKET_REFILL);
                pcol = pal::CyanBright;
            } else {
                prompt = "ВОЗДУШНЫЙ КАРМАН · РЕЗЕРВУАР ПОЛОН";
                pcol = pal::TextDim;
            }
        } else if (pt.obj == ObjType::Core) {
            if (game.bossAlive()) {
                prompt = "СЕРДЦЕ ТРИТОНА ЗАБЛОКИРОВАНО";
                pcol = pal::Red;
            } else {
                prompt = "E — АКТИВИРОВАТЬ СЕРДЦЕ ТРИТОНА";
            }
        }
        if (!prompt.empty()) {
            float tw = gfx_.textWidth(FontId::Pixel, 20, prompt) + 38.0f;
            Rect pr{mapCx - tw * 0.5f, PLAY_MAP_Y + PLAY_MAP_H - 38.0f, tw, 28.0f};
            gfx_.glow(pr.cx(), pr.cy(), tw * 0.65f, withAlpha(pcol, 22), 1.0f);
            gfx_.fillRect(pr, rgba(3, 11, 18, 240));
            gfx_.rectOutline(pr, withAlpha(pcol, 215), 1.0f);
            gfx_.text(FontId::Pixel, 20, mapCx, pr.y + 4.0f, pcol, prompt, TextAlign::Center, true);
        }
    }

    // -----------------------------------------------------------------------
    // Sidebar
    // -----------------------------------------------------------------------
    Rect anomalyLabel{};
    Rect side{PLAY_SIDEBAR_X, PLAY_SIDEBAR_Y, PLAY_SIDEBAR_W, PLAY_SIDEBAR_H};
    gfx_.panel(side, rgba(5, 18, 27, 238), pal::Border, true);
    const float sxp = 946.0f, sw = 304.0f;

    const bool defense = game.mode == GameMode::CoreDefense;
    std::string modeHeader;
    std::string modeLine;
    std::string metaLine;
    std::string metaRight;
    Color modeLineColor = pal::White;
    if (game.mode == GameMode::Campaign) {
        modeHeader = fmt("СЕКТОР %02d / 09", game.sector);
        modeLine = bio.chapter;
        metaLine = bio.depthLabel;
        metaRight = modDef(lv.modifierId).name;
    } else if (game.mode == GameMode::Abyss) {
        modeHeader = fmt("СЕКТОР %02d · БЕЗДНА", game.sector);
        modeLine = bio.chapter;
        metaLine = fmt("ГЛУБИНА %s", groupedMetres(12000 + (game.sector - 1) * 1200).c_str());
        metaRight = modDef(lv.modifierId).name;
    } else if (game.mode == GameMode::LavaReefs) {
        modeHeader = "ЛАВОВЫЕ РИФЫ";
        modeLine = fmt("ЛАВА ЧЕРЕЗ %d ХОДОВ", game.lavaCountdown);
        modeLineColor = pal::Orange;
        metaLine = fmt("ХОДОВ: %d · РЕКОРД: %d", game.turnsTaken, profile_.lavaBest);
    } else if (game.isStory()) {
        const StoryEventDef& sd = storyEventDefs()[static_cast<size_t>(
            clampInt(game.storyEvent, 0, STORY_EVENT_COUNT - 1))];
        modeHeader = sd.name;
        modeLine = sd.subtitle;
        modeLineColor = sd.accent;
        metaLine = storyDiveMetaLine(game);
        metaRight.clear();
    } else if (game.isAbyssal()) {
        modeHeader = "АБИССАЛЬ";
        modeLine = tr("МЁРТВАЯ РАВНИНА");
        modeLineColor = rgba(140, 230, 214, 255);
        const int pwx = lv.originX + game.player.x, pwy = lv.originY + game.player.y;
        metaLine = fmt("ХОДОВ: %d · СЕКТОР %d : %d", game.turnsTaken, pwx / ABYSSAL_REGION,
                       pwy / ABYSSAL_REGION);
        metaRight.clear();
    } else {
        modeHeader = "ЗАЩИТА ЯДРА";
        modeLine = fmt("ЯДРО: %d / %d", game.coreHp, game.coreMaxHp);
        modeLineColor = game.coreHp * 3 < game.coreMaxHp ? pal::Red : pal::Green;
        metaLine = game.waveActive
                       ? fmt("ВОЛНА %d · ВРАГОВ: %d", game.wave, static_cast<int>(game.enemies.size()))
                       : fmt("СЛЕД. ВОЛНА ЧЕРЕЗ %d ХОДОВ", game.waveTimer);
    }
    gfx_.text(FontId::Pixel, 23, sxp, 84.0f, pal::Cyan, modeHeader);
    gfx_.textWrapped(FontId::Bold, 19, sxp, 110.0f, sw, modeLineColor, modeLine, 2.0f);
    gfx_.textWrapped(FontId::Pixel, 21, sxp, 134.0f, sw, pal::CyanBright, lv.name, 1.0f);
    gfx_.text(FontId::Pixel, 16, sxp, 158.0f, pal::TextDim, metaLine);
    if (!metaRight.empty()) {
        const ModifierDef& md = modDef(lv.modifierId);
        const float nameW = gfx_.textWidth(FontId::Pixel, 16, md.name);
        anomalyLabel = Rect{sxp + sw - nameW - 2.0f, 154.0f, nameW + 4.0f, 22.0f};
        if (gfx_.mouseIn(anomalyLabel)) gfx_.fillRect(anomalyLabel, withAlpha(md.color, 30));
        gfx_.text(FontId::Pixel, 16, sxp + sw, 158.0f, md.color, md.name, TextAlign::Right);
    }

    drawMiniMap(Rect{946, 174, 304, 124}, false);

    // Shuttle-specific abilities: [Q] signature and [X] ultimate.
    const ShuttleDef& shuttle = game.currentShuttle();
    const Rect abilityRowQ{946, 302, 304, 24};
    const Rect abilityRowX{946, 327, 304, 24};
    const Rect ultBar{946, 353, 304, 6};
    const int qCost = game.abilityEnergyCost();
    const int xCost = game.ultimateEnergyCost();
    const int ultNeed = game.ultimateChargeNeed();
    const bool qReady = game.player.abilityCd <= 0 && game.player.energy >= qCost;
    const bool ultCharged = game.player.ultCharge >= ultNeed;
    const bool xReady = ultCharged && game.player.energy >= xCost;
    if (gfx_.mouseIn(abilityRowQ))
        gfx_.fillRect(abilityRowQ, withAlpha(shuttle.accent, 26));
    if (gfx_.mouseIn(abilityRowX))
        gfx_.fillRect(abilityRowX, withAlpha(shuttle.accent, 26));
    gfx_.text(FontId::Pixel, 17, sxp, abilityRowQ.y + 2, qReady ? shuttle.accent : pal::TextDim,
              fmt("[Q] %s", shuttle.abilityName.c_str()));
    {
        std::string statusQ;
        Color qStatusCol = pal::CyanBright;
        if (game.player.abilityCd > 0) {
            statusQ = fmt("КД %d", game.player.abilityCd);
            qStatusCol = pal::Amber;
        } else {
            statusQ = fmt("%d ЭН", qCost);
            qStatusCol = game.player.energy >= qCost ? pal::CyanBright : pal::Red;
        }
        gfx_.text(FontId::Pixel, 15, sxp + sw, abilityRowQ.y + 4, qStatusCol, statusQ, TextAlign::Right);
    }
    gfx_.text(FontId::Pixel, 17, sxp, abilityRowX.y + 2,
              xReady ? shuttle.accent : (ultCharged ? pal::Text : pal::TextDim),
              fmt("[X] %s", shuttle.ultimateName.c_str()));
    {
        std::string statusX;
        Color xStatusCol = pal::Amber;
        if (!ultCharged) {
            statusX = fmt("%d%%", clampInt(game.player.ultCharge * 100 / std::max(1, ultNeed), 0, 100));
        } else if (game.player.energy < xCost) {
            statusX = fmt("%d ЭН", xCost);
            xStatusCol = pal::Red;
        } else {
            statusX = "ГОТОВ";
            xStatusCol = pal::CyanBright;
        }
        gfx_.text(FontId::Pixel, 15, sxp + sw, abilityRowX.y + 4, xStatusCol, statusX, TextAlign::Right);
    }
    gfx_.fillRect(ultBar, rgba(8, 28, 38, 255));
    float ultRatio = std::clamp(static_cast<float>(game.player.ultCharge) / static_cast<float>(std::max(1, ultNeed)),
                                0.0f, 1.0f);
    if (xReady) gfx_.glow(ultBar.cx(), ultBar.cy(), 150.0f, withAlpha(shuttle.accent, 45), 1.0f);
    gfx_.fillRect(Rect{ultBar.x, ultBar.y, ultBar.w * ultRatio, ultBar.h},
                  ultCharged ? (xReady ? shuttle.accent : pal::Amber) : mixColor(pal::Border, shuttle.accent, 0.55f));
    gfx_.rectOutline(ultBar, ultCharged ? withAlpha(shuttle.accent, 220) : pal::Border, 1.0f);
    gfx_.hitRegion(abilityRowQ, ACT_PLAY_ABILITY, true);
    gfx_.hitRegion(abilityRowX, ACT_PLAY_ULTIMATE, true);

    gfx_.text(FontId::Pixel, 22, sxp, 365.0f, pal::Cyan, "ЦЕЛЬ");
    std::string goal;
    if (game.isAbyssal()) {
        goal = "Пещеры и ковчеги хранят разную добычу. Боссы роняют артефакты. Всплытие — [Esc].";
    } else if (game.mode == GameMode::LavaReefs) {
        goal = "Уходите вправо от лавы. Всплытие — 70% груза.";
    } else if (game.mode == GameMode::CoreDefense) {
        goal = "Бур — шаг в стену. Тритий — на турели [5/6].";
    } else if (game.isStory()) {
        goal = storyDiveGoalText(game.storyEvent);
    } else if (lv.finalSector) {
        goal = game.bossAlive() ? "Победите Пожирателя и активируйте Сердце (E)."
                                : "Сердце Тритона открыто. Активируйте его (E).";
    } else {
        goal = "Найдите разлом и спуститесь глубже (E).";
    }
    gfx_.textWrapped(FontId::Regular, 14, sxp, 386.0f, sw, pal::Text, goal, 1.5f);
    auto cdText = [](int cd) { return cd > 0 ? fmt("%d", cd) : tr("ГОТОВ"); };
    gfx_.text(FontId::Pixel, 16, sxp, 428.0f, pal::TextDim,
              fmt("СОНАР: %s   РАЗРЯД: %s", cdText(game.player.sonarCd).c_str(), cdText(game.player.shockCd).c_str()));
    if (game.isAbyssal()) {
        // Free real estate of the dead plain: world position and buried dread.
        const int pwx = lv.originX + game.player.x, pwy = lv.originY + game.player.y;
        gfx_.text(FontId::Pixel, 16, sxp, 446.0f, pal::TextMuted,
                  fmt("КООРДИНАТЫ: %d : %d", pwx, pwy));
        bool mawNear = false, mawOut = false;
        for (const Enemy& e : game.enemies) {
            if (e.hp <= 0 || e.type != E_ABYSSMAW) continue;
            const int adx = std::abs(e.x - game.player.x), ady = std::abs(e.y - game.player.y);
            if (!e.burrowed) mawNear = true;
            else if (std::max(adx, ady) <= 30) mawOut = true;
        }
        if (mawNear) gfx_.text(FontId::Pixel, 16, sxp, 466.0f, pal::Red, tr("ЧЕРВЬ ЗДЕСЬ, РЯДОМ С ТОБОЙ"));
        else if (mawOut) gfx_.text(FontId::Pixel, 16, sxp, 466.0f, pal::Amber, tr("ПОД ИЛОМ ЧТО-ТО ДВИЖЕТСЯ..."));
    }
    if (defense) {
        const auto& tdefs = turretDefs();
        static const char* shortNames[] = {"ГАРПУН", "ДУГА"};
        for (int i = 0; i < 2 && i < static_cast<int>(tdefs.size()); ++i) {
            const TurretDef& td = tdefs[static_cast<size_t>(i)];
            Color tc = turretPlacement_ == i ? pal::Yellow
                                             : (game.carriedTritium >= td.cost ? td.color : pal::TextMuted);
            gfx_.text(FontId::Pixel, 16, sxp + i * 156.0f, 446.0f, tc,
                      fmt("[%d] %s %d", i + 5, tr(shortNames[i]).c_str(), td.cost));
        }
    }

    // Log panel.
    const float logY = defense ? 466.0f : (game.isAbyssal() ? 488.0f : 446.0f);
    const float logH = defense ? 226.0f : (game.isAbyssal() ? 204.0f : 246.0f);
    Rect logPanel{946, logY, 304, logH};
    gfx_.fillRect(logPanel, rgba(3, 12, 19, 238));
    gfx_.rectOutline(logPanel, pal::Border, 1.0f);
    gfx_.text(FontId::Pixel, 20, logPanel.x + 12, logPanel.y + 8, pal::Cyan, "ЖУРНАЛ");
    gfx_.fillRect(Rect{logPanel.x + 10, logPanel.y + 31, logPanel.w - 20, 1}, withAlpha(pal::Border, 140));
    Rect content{logPanel.x + 10, logPanel.y + 36, logPanel.w - 20, logPanel.h - 44};
    struct LogBlock {
        std::vector<std::string> lines;
        Color color;
    };
    std::vector<LogBlock> blocks;
    float step = gfx_.lineStep(FontId::Pixel, 17) + 1.0f;
    float used = 0.0f;
    for (int i = static_cast<int>(game.logs.size()) - 1; i >= 0; --i) {
        auto lines = gfx_.wrapText(FontId::Pixel, 17, game.logs[static_cast<size_t>(i)].text, content.w);
        float bh = lines.size() * step + 4.0f;
        if (used + bh > content.h && !blocks.empty()) break;
        blocks.push_back({std::move(lines), game.logs[static_cast<size_t>(i)].color});
        used += bh;
        if (used >= content.h) break;
    }
    std::reverse(blocks.begin(), blocks.end());
    gfx_.pushClip(content);
    float ly = content.y + std::max(0.0f, content.h - used);
    for (const auto& b : blocks) {
        for (const auto& line : b.lines) {
            gfx_.text(FontId::Pixel, 17, content.x, ly, b.color, line, TextAlign::Left);
            ly += step;
        }
        ly += 4.0f;
    }
    gfx_.popClip();

    // -----------------------------------------------------------------------
    // Bottom hint bar
    // -----------------------------------------------------------------------
    Rect bb{PLAY_BOTTOM_X, PLAY_BOTTOM_Y, PLAY_BOTTOM_W, PLAY_BOTTOM_H};
    gfx_.panel(bb, rgba(5, 17, 25, 235), pal::Border, false);
    gfx_.fillRect(Rect{bb.x, bb.y, 4, bb.h}, pal::Teal);
    if (touchUI_) {
        // Touch devices: the keyboard hints become an on-screen action bar.
        drawTouchBar(defense);
    } else {
        std::vector<std::pair<std::string, Color>> hint1 = {
            {"WASD / СТРЕЛКИ", pal::CyanBright}, {" — ШАГ · ", pal::TextDim}, {"F", pal::CyanBright},
            {" — ГАРПУН · ", pal::TextDim}, {"G", pal::CyanBright}, {" — СОНАР · ", pal::TextDim},
            {"R", pal::CyanBright}, {" — РАЗРЯД · ", pal::TextDim}, {"Q", pal::CyanBright},
            {" — УМЕНИЕ · ", pal::TextDim}, {"X", pal::CyanBright}, {" — УЛЬТИМАТИВ", pal::TextDim},
        };
        std::vector<std::pair<std::string, Color>> hint2;
        if (defense) {
            hint2 = {{"5 / 6", pal::CyanBright}, {" — ТУРЕЛИ · ", pal::TextDim}, {"1–4", pal::CyanBright},
                     {" — МОДУЛИ · ", pal::TextDim}, {"E", pal::CyanBright}, {" — ДЕЙСТВИЕ · ", pal::TextDim},
                     {"M", pal::CyanBright}, {" — КАРТА · ", pal::TextDim}, {"ESC", pal::CyanBright},
                     {" — ПАУЗА", pal::TextDim}};
        } else {
            hint2 = {{"E", pal::CyanBright}, {" — ДЕЙСТВИЕ · ", pal::TextDim}, {"1–4", pal::CyanBright},
                     {" — МОДУЛИ · ", pal::TextDim}, {"SPACE", pal::CyanBright}, {" — ЖДАТЬ · ", pal::TextDim},
                     {"M", pal::CyanBright}, {" — КАРТА · ", pal::TextDim}, {"ESC", pal::CyanBright},
                     {" — ПАУЗА", pal::TextDim}};
        }
        drawHintsLine(bb.x + 18, bb.y + 8, bb.w - 36, hint1, 19);
        drawHintsLine(bb.x + 18, bb.y + 33, bb.w - 36, hint2, 19);
    }

    // -----------------------------------------------------------------------
    // Top status bar
    // -----------------------------------------------------------------------
    gfx_.gradientRect(Rect{0, 0, SCREEN_W, 64}, rgba(5, 18, 27, 246), rgba(3, 10, 17, 246), false);
    gfx_.fillRect(Rect{0, 64, SCREEN_W, 1}, pal::Border);

    auto fitFont = [&](FontId f, int start, float maxW, const std::string& s) {
        int fs = start;
        while (fs > 11 && gfx_.textWidth(f, fs, s) > maxW) --fs;
        return fs;
    };
    std::string secLine;
    if (game.isAbyssal())
        secLine = fmt("АБИССАЛЬ · ХОД %d", game.turnsTaken);
    else if (game.mode == GameMode::Campaign)
        secLine = fmt("СЕКТОР %02d / 09 · %s", game.sector, bio.chapter.c_str());
    else if (game.mode == GameMode::Abyss)
        secLine = fmt("СЕКТОР %02d · БЕЗДНА · %s", game.sector, bio.chapter.c_str());
    else if (game.mode == GameMode::LavaReefs)
        secLine = fmt("ЛАВОВЫЕ РИФЫ · ХОД %d", game.turnsTaken);
    else if (game.isStory()) {
        const StoryEventDef& sd = storyEventDefs()[static_cast<size_t>(
            clampInt(game.storyEvent, 0, STORY_EVENT_COUNT - 1))];
        secLine = fmt("ЭКСПЕДИЦИЯ · %s", sd.name.c_str());
    }
    else
        secLine = game.wave > 0 ? fmt("ЗАЩИТА ЯДРА · ВОЛНА %d", game.wave) : "ЗАЩИТА ЯДРА · ПОДГОТОВКА";
    gfx_.text(FontId::Pixel, fitFont(FontId::Pixel, 22, 288.0f, secLine), 16, 7.0f, pal::Cyan, secLine,
              TextAlign::Left, true);
    gfx_.text(FontId::Bold, fitFont(FontId::Bold, 18, 288.0f, lv.name), 16, 34.0f, pal::Text, lv.name,
              TextAlign::Left, true);

    // Hull.
    float hpX = 312.0f, hpY = 26.0f, hpW = 110.0f, hpH = 16.0f;
    gfx_.text(FontId::Pixel, 19, hpX, 6.0f, pal::TextDim, "КОРПУС");
    gfx_.fillRect(Rect{hpX, hpY, hpW, hpH}, rgba(7, 24, 34, 255));
    float hpRatio = std::clamp(static_cast<float>(game.player.hp) / static_cast<float>(std::max(1, game.player.maxHp)), 0.0f, 1.0f);
    Color hpCol = hpRatio > 0.5f ? pal::Green : (hpRatio > 0.25f ? pal::Amber : pal::Red);
    gfx_.fillRect(Rect{hpX + 1, hpY + 1, (hpW - 2) * hpRatio, hpH - 2}, hpCol);
    gfx_.rectOutline(Rect{hpX, hpY, hpW, hpH}, pal::Border, 1.0f);
    if (game.player.hitFlash > 0.0f) {
        gfx_.fillRect(Rect{hpX + 1, hpY + 1, (hpW - 2) * hpRatio, hpH - 2},
                      rgba(255, 255, 255, clampInt(static_cast<int>(game.player.hitFlash / 0.26f * 120.0f), 0, 255)));
    }
    gfx_.text(FontId::Bold, 19, hpX + hpW + 10.0f, hpY - 4.0f, pal::White,
              fmt("%d / %d", game.player.hp, game.player.maxHp), TextAlign::Left, true);

    // Oxygen tank: the dive's life-support timer.
    float oxX = 512.0f, oxY = hpY, oxW = 110.0f;
    float oxRatio = std::clamp(static_cast<float>(game.player.oxygen) /
                                   static_cast<float>(std::max(1, game.player.maxOxygen)),
                               0.0f, 1.0f);
    Color oxCol = oxRatio > 0.5f ? pal::Cyan : (oxRatio > 0.25f ? pal::Amber : pal::Red);
    Color oxLabelCol = game.player.oxygen <= 0 ? pal::Red : (game.oxygenLow() ? pal::Amber : pal::TextDim);
    gfx_.text(FontId::Pixel, 19, oxX, 6.0f, oxLabelCol, "КИСЛОРОД");
    gfx_.fillRect(Rect{oxX, oxY, oxW, hpH}, rgba(7, 24, 34, 255));
    gfx_.fillRect(Rect{oxX + 1, oxY + 1, (oxW - 2) * oxRatio, hpH - 2}, oxCol);
    gfx_.rectOutline(Rect{oxX, oxY, oxW, hpH}, pal::Border, 1.0f);
    if (game.oxygenLow()) {
        float pulse = 0.5f + 0.5f * std::sin(time_ * 8.0f);
        gfx_.glow(oxX + oxW * 0.5f, oxY + hpH * 0.5f, 74.0f, withAlpha(pal::Red, 20 + static_cast<int>(35.0f * pulse)),
                  1.0f);
        gfx_.rectOutline(Rect{oxX - 1, oxY - 1, oxW + 2, hpH + 2},
                         withAlpha(pal::Red, 100 + static_cast<int>(120.0f * pulse)), 1.0f);
    }
    const std::string oxygenText = fmt("%d / %d", game.player.oxygen, game.player.maxOxygen);
    gfx_.text(FontId::Bold, fitFont(FontId::Bold, 19, 88.0f, oxygenText), oxX + oxW + 8.0f, oxY - 4.0f,
              game.oxygenLow() ? oxCol : pal::White, oxygenText, TextAlign::Left, true);

    // Energy pips.
    float enX = 724.0f, enY = 26.0f;
    gfx_.text(FontId::Pixel, 19, enX, 6.0f, pal::TextDim, "ЭНЕРГИЯ");
    gfx_.text(FontId::Pixel, 18, enX + 172.0f, 6.0f, pal::CyanBright,
              fmt("%d / %d", game.player.energy, game.player.maxEnergy), TextAlign::Right);
    for (int k = 0; k < game.player.maxEnergy && k < 18; ++k) {
        Rect pip{enX + k * 9.0f, enY, 8.0f, 15.0f};
        bool on = k < game.player.energy;
        gfx_.fillRect(pip, on ? (k + 1 == game.player.energy ? pal::CyanBright : pal::Cyan) : rgba(8, 28, 38, 255));
        gfx_.rectOutline(pip, on ? pal::CyanBright : pal::Border, 1.0f);
    }

    // Tritium and consumables.
    gfx_.glow(932.0f, 22.0f, 28.0f, withAlpha(pal::Cyan, 55), 1.0f);
    gfx_.sprite(SpriteId::IconTritium, 916.0f, 7.0f, 1.7f);
    gfx_.text(FontId::Bold, 30, 952.0f, 1.0f, pal::CyanBright, fmt("%d", game.carriedTritium), TextAlign::Left,
              true);
    gfx_.text(FontId::Pixel, 16, 953.0f, 37.0f, pal::TextDim, "ТРИТИЙ");
    const SpriteId slotSprites[ITEM_COUNT] = {SpriteId::ObjRepair, SpriteId::ObjCell, SpriteId::ObjAntidote,
                                              SpriteId::ObjOxygen};
    for (int i = 0; i < ITEM_COUNT; ++i) {
        float scx = 1046.0f + i * 60.0f;
        int count = game.player.consumables[i];
        int stock = game.dockStock(i);
        gfx_.sprite(slotSprites[i], scx - 18.0f, 10.0f, 1.25f,
                    count > 0 || stock > 0 ? Color{255, 255, 255, 255} : rgba(110, 130, 140, 255));
        // The bay counter comes first; the dock reserve is shown as "+N" and
        // feeds the slot automatically once the bay is empty.
        std::string countText = stock > 0 ? fmt("%d+%d", count, stock) : fmt("%d", count);
        gfx_.text(FontId::Bold, 20, scx + 2.0f, 6.0f, stock > 0 ? pal::CyanBright : (count > 0 ? pal::Text : pal::TextMuted),
                  countText, TextAlign::Left, true);
        gfx_.text(FontId::Pixel, 16, scx + 2.0f, 35.0f, pal::TextMuted, fmt("%d", i + 1));
        Rect slotArea{scx - 20.0f, 4.0f, 54.0f, 52.0f};
        if (gfx_.mouseIn(slotArea)) {
            hoverActive_ = true;
            hoverTitle_ = itemDefs()[static_cast<size_t>(i)].name;
            hoverBody_ = fmt("В отсеке: %d (лимит %d)\nСо склада дока: %d\n[%d] — использовать.",
                             count, game.consumableCap(i), stock, i + 1);
            hoverX_ = mouseX_;
            hoverY_ = mouseY_;
        }
    }

    // Status ailments and temporary effects.
    float stX = hpX;
    auto statusChip = [&](const std::string& text, Color color) {
        gfx_.text(FontId::Pixel, 17, stX, 46.0f, color, text);
        stX += gfx_.textWidth(FontId::Pixel, 17, text) + 14.0f;
    };
    if (game.player.oxygen <= 0) statusChip("УДУШЬЕ", pal::Red);
    else if (game.oxygenLow()) statusChip(fmt("ГИПОКСИЯ %d%%", game.oxygenPercent()), pal::Amber);
    if (game.player.shield > 0) statusChip(fmt("ЩИТ %d", game.player.shield), pal::CyanBright);
    if (game.player.stealthTurns > 0) statusChip(fmt("ТЕНЬ %d", game.player.stealthTurns), pal::Violet);
    if (game.player.symbiosisTurns > 0) statusChip(fmt("СИМБИОЗ %d", game.player.symbiosisTurns), pal::Green);
    if (game.player.poison > 0) statusChip(fmt("ЯД %d", game.player.poison), pal::Green);
    if (game.player.fear > 0) statusChip(fmt("СТРАХ %d", game.player.fear), pal::Magenta);
    if (game.player.blind > 0) statusChip(fmt("ТЕМНОТА %d", game.player.blind), pal::Violet);
    if (game.player.sonarTurns > 0) statusChip(fmt("СОНАР %d", game.player.sonarTurns), pal::Cyan);

    // A sector-entry banner makes the anomaly (and its effect) visible instead
    // of hiding it in the log alone. It fades out during the last second.
    if (playBannerTime_ > 0.0f && !playBannerText_.empty()) {
        const float maxW = 620.0f;
        auto lines = gfx_.wrapText(FontId::Pixel, 20, playBannerText_, maxW - 36.0f);
        const float step = gfx_.lineStep(FontId::Pixel, 20) + 2.0f;
        const float h = 20.0f + lines.size() * step + 10.0f;
        const float fade = clampF(playBannerTime_ / 0.8f, 0.0f, 1.0f);
        Rect br{mapCx - maxW * 0.5f, PLAY_FRAME_Y + 58.0f, maxW, h};
        const int fillAlpha = static_cast<int>(232.0f * fade);
        const int lineAlpha = static_cast<int>(220.0f * fade);
        gfx_.glow(br.cx(), br.cy(), maxW * 0.6f, withAlpha(playBannerColor_, static_cast<int>(28.0f * fade)), 1.0f);
        gfx_.fillRect(br, rgba(4, 17, 26, fillAlpha));
        gfx_.rectOutline(br, withAlpha(playBannerColor_, lineAlpha), 1.0f);
        gfx_.cornerBrackets(br, withAlpha(playBannerColor_, lineAlpha), 8.0f, 2.0f);
        gfx_.textWrapped(FontId::Pixel, 20, br.x + 18.0f, br.y + 10.0f, maxW - 36.0f,
                         withAlpha(pal::White, static_cast<int>(255.0f * fade)), playBannerText_, 2.0f);
    }

    // Ability tooltips are drawn over the sidebar when the pointer is on [Q] or [X].
    if (overlay_ == Overlay::None && !game.targeting) {
        if (!metaRight.empty() && anomalyLabel.contains(mouseX_, mouseY_)) {
            const ModifierDef& md = modDef(lv.modifierId);
            hoverActive_ = true;
            hoverTitle_ = md.name;
            hoverBody_ = md.desc;
            hoverX_ = mouseX_;
            hoverY_ = mouseY_;
        } else if (abilityRowQ.contains(mouseX_, mouseY_)) {
            hoverActive_ = true;
            hoverTitle_ = fmt("[Q] %s · ур. %d / 3", shuttle.abilityName.c_str(), game.shuttleAbilityRank());
            hoverBody_ = shuttle.abilityDesc + fmt("\nНагрузка: −%d кислорода.", OXYGEN_ABILITY_EXERTION);
            hoverX_ = mouseX_;
            hoverY_ = mouseY_;
        } else if (abilityRowX.contains(mouseX_, mouseY_)) {
            hoverActive_ = true;
            hoverTitle_ = fmt("[X] %s · ур. %d / 3", shuttle.ultimateName.c_str(), game.shuttleUltRank());
            hoverBody_ = shuttle.ultimateDesc;
            hoverBody_ +=
                fmt("\nЗаряд: %d / %d.\nНагрузка: −%d кислорода.", game.player.ultCharge, ultNeed, OXYGEN_ABILITY_EXERTION);
            hoverX_ = mouseX_;
            hoverY_ = mouseY_;
        }
    }

    // Hurt flash over the whole screen.
    if (game.damageFlash > 0.0f) {
        int a = clampInt(static_cast<int>(game.damageFlash / 0.36f * 28.0f), 0, 255);
        gfx_.fillRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(255, 40, 60, a));
    }

    drawTooltip();
}

// ---------------------------------------------------------------------------
// Run summary
// ---------------------------------------------------------------------------

void App::drawSummary() {
    const bool stationLost = summary_.kind == SummaryKind::StationLost;
    SDL_Texture* bg = gfx_.titleBg();
    if (stationLost && gfx_.stationBg()) bg = gfx_.stationBg();
    else if (summary_.mode == GameMode::LavaReefs && gfx_.lavaBg()) bg = gfx_.lavaBg();
    gfx_.drawBackground(bg, 0.58f);
    gfx_.backdrop(0.2f);
    drawBubbles(0, 0, SCREEN_W, SCREEN_H, 0.45f, 0.8f);
    gfx_.vignette(0.4f);

    Rect p{166, 42, 948, 636};
    gfx_.glow(p.cx(), p.cy(), 480.0f, withAlpha(summary_.color, 26), 1.0f);
    gfx_.panel(p, rgba(4, 15, 23, 244), pal::BorderHi, true);
    gfx_.text(FontId::Pixel, 20, p.x + 34, p.y + 20, pal::TextDim,
              stationLost ? "ПРОТОКОЛ СТАНЦИИ // АВАРИЯ"
                          : (summary_.mode == GameMode::Campaign
                                 ? "ПРОТОКОЛ ПОГРУЖЕНИЯ // ЗАВЕРШЁН"
                                 : (summary_.mode == GameMode::Story ? "ПРОТОКОЛ ЭКСПЕДИЦИИ // ЗАВЕРШЁН"
                                                                     : "ПРОТОКОЛ КОНТРАКТА // ЗАВЕРШЁН")));
    // Long localized titles (for example the German and Kazakh defeat
    // headlines) shrink to stay inside the protocol panel instead of spilling
    // past its border. Russian, English and Chinese keep the original size.
    const float titleMaxW = p.w - 64.0f;
    int titleSize = 54;
    while (titleSize > 32 && gfx_.textWidth(FontId::Bold, titleSize, summary_.title) > titleMaxW) --titleSize;
    gfx_.text(FontId::Bold, titleSize, p.x + 32, p.y + 42, summary_.color, summary_.title, TextAlign::Left, true);
    gfx_.text(FontId::Pixel, 26, p.x + 34, p.y + 108, pal::Amber, summary_.subtitle, TextAlign::Left, true);
    gfx_.fillRect(Rect{p.x + 32, p.y + 144, p.w - 64, 1}, withAlpha(pal::Border, 210));

    float bodyY = p.y + 160.0f;
    float bodyH = gfx_.textWrapped(FontId::Regular, 20, p.x + 34, bodyY, p.w - 68, pal::Text, summary_.body, 7.0f);
    float noteY = bodyY + bodyH + 12.0f;
    float noteH = gfx_.textWrapped(FontId::Pixel, 20, p.x + 34, noteY, p.w - 68, pal::Amber, summary_.note, 2.0f);

    float statsY = 486.0f;
    if (noteY + noteH > 478.0f) statsY = 590.0f;  // keep the grid below long text on unusual data
    if (statsY > 520.0f) statsY = 520.0f;
    (void)noteH;

    struct StatBox {
        std::string label;
        std::string value;
    };
    StatBox boxes[6];
    auto setBox = [&](int i, const std::string& label, const std::string& value) {
        boxes[i].label = label;
        boxes[i].value = value;
    };
    if (stationLost) {
        // No run statistics here: the whole profile (archive included) has
        // already been reset, so the only message is the loss itself.
    } else if (summary_.mode == GameMode::Story) {
        setBox(0, "ХОДОВ", fmt("%d", summary_.turns));
        setBox(1, "ТРИТИЙ В ТРЮМЕ", fmt("%d", summary_.carried));
        setBox(2, "ВЫНЕСЕНО НА БАЗУ", fmt("%d (%d%%)", summary_.banked, summary_.bankPercent));
        setBox(3, "ПОВЕРЖЕНО ВРАГОВ", fmt("%d", summary_.kills));
        setBox(4, "ПОЛЕВЫХ ЗАПИСЕЙ", fmt("%d / %d", storyNoteCount(profile_.story), STORY_NOTE_COUNT));
        setBox(5, "РЕЛИКВИЙ", fmt("%d / %d", storyRelicCount(profile_.story), STORY_RELIC_COUNT));
    } else if (summary_.mode == GameMode::Abyss) {
        setBox(0, "СЕКТОР БЕЗДНЫ", fmt("%02d", summary_.sector));
        setBox(1, "ТРИТИЙ В ТРЮМЕ", fmt("%d", summary_.carried));
        setBox(2, "ВЫНЕСЕНО НА БАЗУ", fmt("%d (%d%%)", summary_.banked, summary_.bankPercent));
        setBox(3, "ХОДОВ", fmt("%d", summary_.turns));
        setBox(4, "ПОВЕРЖЕНО ВРАГОВ", fmt("%d", summary_.kills));
        setBox(5, "РЕКОРД БЕЗДНЫ", fmt("%02d", summary_.record));
    } else if (summary_.mode == GameMode::LavaReefs) {
        setBox(0, "ХОДОВ ВЫЖИТО", fmt("%d", summary_.turns));
        setBox(1, "ТРИТИЙ В ТРЮМЕ", fmt("%d", summary_.carried));
        setBox(2, "ВЫНЕСЕНО НА БАЗУ", fmt("%d (%d%%)", summary_.banked, summary_.bankPercent));
        setBox(3, "ПОВЕРЖЕНО ВРАГОВ", fmt("%d", summary_.kills));
        setBox(4, "ХРОНИК ОТКРЫТО", fmt("%d", summary_.loreFound));
        setBox(5, "РЕКОРД РИФОВ", fmt("%d", summary_.record));
    } else if (summary_.mode == GameMode::CoreDefense) {
        setBox(0, "ВОЛН ОТБИТО", fmt("%d", summary_.waves));
        setBox(1, "ТРИТИЙ В ТРЮМЕ", fmt("%d", summary_.carried));
        setBox(2, "ВЫНЕСЕНО НА БАЗУ", fmt("%d (%d%%)", summary_.banked, summary_.bankPercent));
        setBox(3, "ХОДОВ", fmt("%d", summary_.turns));
        setBox(4, "ПОВЕРЖЕНО ВРАГОВ", fmt("%d", summary_.kills));
        setBox(5, "РЕКОРД ВОЛН", fmt("%d", summary_.record));
    } else if (summary_.mode == GameMode::Abyssal) {
        setBox(0, "ХОДОВ В ПЛАВЕ", fmt("%d", summary_.turns));
        setBox(1, "ТРИТИЙ В ТРЮМЕ", fmt("%d", summary_.carried));
        setBox(2, "ВЫНЕСЕНО НА БАЗУ", fmt("%d (%d%%)", summary_.banked, summary_.bankPercent));
        setBox(3, "ПОВЕРЖЕНО ВРАГОВ", fmt("%d", summary_.kills));
        setBox(4, "ЛУЧШИЙ ТРОФЕЙ", fmt("%d ТРИТИЯ", summary_.record));
        setBox(5, "ЗАПЛЫВОВ ВСЕГО", fmt("%d", profile_.abyssalRuns));
    } else {
        setBox(0, "СЕКТОР", fmt("%02d / 09", summary_.sector));
        setBox(1, "ТРИТИЙ В ТРЮМЕ", fmt("%d", summary_.carried));
        setBox(2, "ВЫНЕСЕНО НА БАЗУ", fmt("%d (%d%%)", summary_.banked, summary_.bankPercent));
        setBox(3, "ХОДОВ", fmt("%d", summary_.turns));
        setBox(4, "ПОВЕРЖЕНО ВРАГОВ", fmt("%d", summary_.kills));
        setBox(5, "ХРОНИК ОТКРЫТО", fmt("%d", summary_.loreFound));
    }
    if (stationLost) {
        Rect r{p.x + 34, statsY, p.w - 68, 78};
        gfx_.fillRect(r, rgba(36, 9, 16, 232));
        gfx_.rectOutline(r, pal::Crimson, 1.0f);
        gfx_.fillRect(Rect{r.x, r.y, 4, r.h}, pal::Red);
        gfx_.text(FontId::Bold, 28, r.cx(), r.y + 10, pal::Red, "ВЕСЬ ПРОГРЕСС СТЁРТ", TextAlign::Center, true);
        gfx_.text(FontId::Pixel, 16, r.cx(), r.y + 49, pal::Amber,
                  "ТРИТИЙ · УЛУЧШЕНИЯ · ХРОНИКИ · БЕСТИАРИЙ · КОНЦОВКИ · КОНТРАКТЫ · РЕКОРДЫ",
                  TextAlign::Center);
    } else {
        for (int i = 0; i < 6; ++i) {
            int col = i % 3, row = i / 3;
            Rect bx{p.x + 34 + col * 296.0f, statsY + row * 50.0f, 278.0f, 42.0f};
            gfx_.fillRect(bx, rgba(3, 12, 19, 232));
            gfx_.rectOutline(bx, pal::Border, 1.0f);
            gfx_.text(FontId::Pixel, 16, bx.x + 12, bx.y + 7, pal::TextDim, boxes[i].label);
            gfx_.text(FontId::Pixel, 23, bx.right() - 12, bx.y + 8, pal::White, boxes[i].value, TextAlign::Right,
                      true);
        }
    }

    gfx_.button(Rect{p.cx() - 190, p.y + p.h - 66, 380, 44},
                stationLost ? "НАЧАТЬ ЗАНОВО [Enter]"
                            : (summary_.mode == GameMode::Story ? "В ЭКСПЕДИЦИИ [Enter]"
                                                               : "В ДОК «КАЛЛИСТО-II» [Enter]"),
                ACT_SUMMARY_CONTINUE,
                stationLost ? ButtonStyle::Danger : ButtonStyle::Primary, true, 21);
}

// ---------------------------------------------------------------------------
// Overlays
// ---------------------------------------------------------------------------

void App::drawPauseOverlay() {
    gfx_.backdrop(0.74f);
    Rect p{340, 96, 600, 528};
    gfx_.glow(p.cx(), p.cy(), 330.0f, withAlpha(pal::Cyan, 24), 1.0f);
    gfx_.panel(p, rgba(5, 18, 27, 246), pal::BorderHi, true);
    gfx_.text(FontId::Bold, 44, p.cx(), p.y + 18, pal::White, "ПАУЗА", TextAlign::Center, true);
    gfx_.text(FontId::Pixel, 21, p.cx(), p.y + 74, pal::Cyan, "СИСТЕМЫ ЧЕЛНОКА ЗАМЕРЛИ", TextAlign::Center);
    gfx_.fillRect(Rect{p.x + 34, p.y + 108, p.w - 68, 1}, withAlpha(pal::Border, 200));
    static const char* lines[] = {
        "F — ГАРПУН · G — СОНАР · R — РАЗРЯД",
        "Q — УМЕНИЕ ЧЕЛНКА · X — УЛЬТИМАТИВ",
        "E — ДЕЙСТВИЕ · 1–4 — МОДУЛИ · SPACE — ЖДАТЬ",
        "M — КАРТА СЕКТОРА",
        "A — ЭКСТРЕННОЕ ВСПЛЫТИЕ (70% ГРУЗА).",
        "S — СОХРАНИТЬ И ВЫЙТИ ИЗ ИГРЫ.",
    };
    float ly = p.y + 124;
    for (const char* line : lines) {
        gfx_.text(FontId::Pixel, 19, p.cx(), ly, pal::TextDim, line, TextAlign::Center);
        ly += 24.0f;
    }
    gfx_.button(Rect{p.x + 40, p.y + 272, p.w - 80, 46}, "ПРОДОЛЖИТЬ [Esc]", ACT_PAUSE_RESUME, ButtonStyle::Primary,
                true, 23);
    gfx_.button(Rect{p.x + 40, p.y + 324, p.w - 80, 42}, "СОХРАНИТЬ И ВЫЙТИ [S]", ACT_PAUSE_SAVE_EXIT,
                ButtonStyle::Ghost, true, 21);
    gfx_.button(Rect{p.x + 40, p.y + 374, p.w - 80, 42}, "ЭКСТРЕННОЕ ВСПЛЫТИЕ · 70%", ACT_PAUSE_ASCENT,
                ButtonStyle::Ghost, true, 21);
    gfx_.text(FontId::Pixel, 18, p.cx(), p.y + 430, pal::TextDim,
              fmt("Будет вынесено: %d из %d трития. Погружение завершится.", game.carriedTritium * 70 / 100,
                  game.carriedTritium),
              TextAlign::Center);
    gfx_.text(FontId::Pixel, 16, p.cx(), p.y + 456, pal::TextMuted,
              game.isAbyssal()
                  ? "Экстренное всплытие сохранит 70% груза. Открытое на карте сохранится, ресурсы — нет."
                  : (game.mode == GameMode::Abyss
                         ? "Экстренное всплытие сохранит 70% груза, но оборвёт спуск."
                         : (game.mode == GameMode::LavaReefs
                                ? "Экстренное всплытие сохранит 70% груза и завершит контракт."
                                : (game.mode == GameMode::CoreDefense
                                       ? "Экстренное всплытие сохранит 70% груза и оборвёт оборону Ядра."
                                       : (game.mode == GameMode::Story
                                              ? "Экстренное всплытие сохранит 70% груза, но экспедиция не будет засчитана."
                                              : "Экстренное всплытие — безопасный выход, но Ядро Тритона останется недостижимым.")))),
              TextAlign::Center);
    if (!pauseNotice_.empty()) {
        gfx_.textWrapped(FontId::Pixel, 16, p.x + 40, p.y + 484, p.w - 80, pal::Red, pauseNotice_, 2.0f, false,
                         TextAlign::Center);
    } else {
        gfx_.text(FontId::Pixel, 16, p.cx(), p.y + 484, pal::TextDim,
                  "Сохранённый спуск можно будет продолжить из главного меню.", TextAlign::Center);
    }
}

void App::drawMapOverlay() {
    gfx_.backdrop(0.82f);
    Rect p{80, 44, 1120, 632};
    gfx_.glow(p.cx(), p.cy(), 520.0f, withAlpha(pal::Cyan, 22), 1.0f);
    gfx_.panel(p, rgba(4, 15, 23, 248), pal::BorderHi, true);
    Level& lv = game.level;
    gfx_.text(FontId::Bold, 38, p.x + 32, p.y + 16, pal::White,
              game.isAbyssal() ? "КАРТА АБИССАЛИ" : "КАРТА СЕКТОРА", TextAlign::Left, true);
    std::string mapSubtitle;
    if (game.isAbyssal()) {
        const int explored = abyssalWorld_.totalChunks() > 0
                                 ? abyssalWorld_.visitedChunks() * 100 / abyssalWorld_.totalChunks()
                                 : 0;
        mapSubtitle = fmt("МЁРТВАЯ РАВНИНА · %s · РАЗВЕДАНО %d%%", lv.name.c_str(), explored);
    } else if (game.mode == GameMode::Abyss) {
        mapSubtitle = fmt("СЕКТОР %02d · %s · БЕЗДНА", game.sector, lv.name.c_str());
    } else if (game.mode == GameMode::LavaReefs) {
        mapSubtitle = fmt("ЛАВОВЫЕ РИФЫ · %s", lv.name.c_str());
    } else if (game.mode == GameMode::CoreDefense) {
        mapSubtitle = fmt("ЗАЩИТА ЯДРА · %s", lv.name.c_str());
    } else if (game.isStory()) {
        mapSubtitle = fmt("%s · %s", storyEventDefs()[static_cast<size_t>(
                                                 clampInt(game.storyEvent, 0, STORY_EVENT_COUNT - 1))]
                                         .name.c_str(),
                          lv.name.c_str());
    } else {
        mapSubtitle = fmt("СЕКТОР %02d · %s · %s", game.sector, lv.name.c_str(),
                          biomeDef(lv.biomeId).depthLabel.c_str());
    }
    gfx_.text(FontId::Pixel, 21, p.x + 34, p.y + 62, pal::Cyan, mapSubtitle);
    gfx_.text(FontId::Pixel, 19, p.x + p.w - 32, p.y + 64, pal::TextDim,
              fmt("ЗЕРНО %08X · %s", lv.seed, modDef(lv.modifierId).name.c_str()), TextAlign::Right);
    gfx_.fillRect(Rect{p.x + 32, p.y + 94, p.w - 64, 1}, withAlpha(pal::Border, 200));

    const bool abyssalMap = game.isAbyssal();
    if (abyssalMap) {
        drawMiniMap(Rect{p.x + 28, p.y + 104, 520, 432}, true);
        // Readable target list beside the world map. Numbers match the badge
        // on the map marker, the second line names the landmark's speciality.
        Rect list{p.x + 560, p.y + 104, 520, 432};
        gfx_.panel(list, rgba(5, 18, 27, 232), pal::Border, true);
        struct MarkInfo {
            Vec2i pos{0, 0};
            int rx = 0, ry = 0;
            int dist = 0;
            bool ark = false;
            bool cleared = false;
        };
        const int pwx = lv.originX + game.player.x, pwy = lv.originY + game.player.y;
        std::vector<MarkInfo> marks;
        for (const auto& lm : abyssalWorld_.discoveredLandmarks()) {
            MarkInfo m;
            m.pos = lm.second;
            m.rx = static_cast<int>(lm.first >> 16);
            m.ry = static_cast<int>(lm.first & 0xffff);
            m.ark = abyssalWorld_.discoveredKind(lm.first) == LandmarkKind::Ark;
            m.cleared = abyssalWorld_.arkCleared(m.rx, m.ry);
            m.dist = std::abs(m.pos.x - pwx) + std::abs(m.pos.y - pwy);
            marks.push_back(m);
        }
        std::sort(marks.begin(), marks.end(), [](const MarkInfo& a, const MarkInfo& b) {
            if (a.dist != b.dist) return a.dist < b.dist;
            return (static_cast<uint64_t>(a.rx) << 16 | static_cast<uint64_t>(a.ry)) <
                   (static_cast<uint64_t>(b.rx) << 16 | static_cast<uint64_t>(b.ry));
        });
        gfx_.text(FontId::Pixel, 21, list.x + 16, list.y + 10, pal::Cyan,
                  fmt("ОРИЕНТИРЫ: %d", static_cast<int>(marks.size())));
        gfx_.text(FontId::Pixel, 14, list.right() - 16, list.y + 14, pal::TextMuted,
                  tr("БЛИЖАЙШИЕ К ВАМ"), TextAlign::Right);
        gfx_.fillRect(Rect{list.x + 14, list.y + 38, list.w - 28, 1}, withAlpha(pal::Border, 180));
        auto dirWord = [](int dx, int dy) -> const char* {
            if (std::abs(dx) > 2 * std::abs(dy)) return dx > 0 ? "восток" : "запад";
            if (std::abs(dy) > 2 * std::abs(dx)) return dy > 0 ? "юг" : "север";
            if (dx > 0 && dy > 0) return "юго-восток";
            if (dx > 0 && dy < 0) return "северо-восток";
            if (dx < 0 && dy > 0) return "юго-запад";
            return "северо-запад";
        };
        if (marks.empty()) {
            gfx_.textWrapped(FontId::Regular, 17, list.x + 18, list.y + 60, list.w - 36, pal::TextMuted,
                             tr("Эхо ещё не нашло ориентиров. Слушайте сонар [G] и гидроэхо — они назовут "
                                "ближайшую пещеру или ковчег и его тайну."),
                             3.0f);
        } else {
            const size_t maxRows = 7;
            const size_t shown = std::min(maxRows, marks.size());
            for (size_t i = 0; i < shown; ++i) {
                const MarkInfo& m = marks[i];
                const float rowY = list.y + 50.0f + static_cast<float>(i) * 50.0f;
                if (i % 2 == 0) gfx_.fillRect(Rect{list.x + 10, rowY - 4.0f, list.w - 20, 46}, rgba(7, 24, 33, 170));
                const Color c = m.cleared ? pal::Green : (m.ark ? pal::Amber : pal::Cyan);
                const char* name = abyssalWorld_.landmarkName(m.rx, m.ry);
                const char* hint = abyssalWorld_.landmarkHint(m.rx, m.ry);
                // Number badge, matching the badge on the map.
                gfx_.fillRect(Rect{list.x + 18, rowY + 2.0f, 22, 20}, rgba(3, 12, 18, 235));
                gfx_.rectOutline(Rect{list.x + 18, rowY + 2.0f, 22, 20}, withAlpha(c, 210), 1.0f);
                gfx_.text(FontId::Pixel, 16, list.x + 29, rowY + 4.0f, c, fmt("%d", static_cast<int>(i) + 1),
                          TextAlign::Center);
                int nameFs = 18;
                while (nameFs > 12 && gfx_.textWidth(FontId::Pixel, nameFs, name) > list.w - 130.0f) --nameFs;
                gfx_.text(FontId::Pixel, nameFs, list.x + 48, rowY, c, name);
                gfx_.text(FontId::Pixel, 14, list.right() - 16, rowY + 3.0f, pal::TextDim,
                          fmt("%d кл.", m.dist), TextAlign::Right);
                const std::string sub = fmt("%s · %s", dirWord(m.pos.x - pwx, m.pos.y - pwy), hint);
                int subFs = 13;
                while (subFs > 9 && gfx_.textWidth(FontId::Pixel, subFs, sub) > list.w - 68.0f) --subFs;
                gfx_.text(FontId::Pixel, subFs, list.x + 48, rowY + 22.0f, pal::TextMuted, sub);
            }
            if (marks.size() > shown) {
                gfx_.text(FontId::Pixel, 15, list.x + 18, list.bottom() - 24.0f, pal::TextMuted,
                          fmt("И ЕЩЁ %d", static_cast<int>(marks.size() - shown)));
            }
        }
    } else {
        drawMiniMap(Rect{p.x + 28, p.y + 104, p.w - 56, 432}, true);
    }

    // Legend.
    struct LegendItem {
        Color color;
        const char* label;
    };
    static const LegendItem sectorItems[] = {
        {pal::White, "ПИЛОТ"}, {pal::Red, "ВРАГИ"}, {pal::Cyan, "ТРИТИЙ"}, {pal::Magenta, "ТЕРМИНАЛ"},
        {pal::Green, "РАЗЛОМ"}, {pal::Yellow, "ЯДРО"}, {pal::Green, "КИСЛОТА"}, {pal::Teal, "ВОДА"},
        {pal::CyanBright, "КИСЛОРОД"}, {pal::Teal, "ВОЗДУХ"},
    };
    static const LegendItem abyssalItems[] = {
        {pal::White, "ПИЛОТ"}, {pal::Amber, "КОВЧЕГ-СЕМЯ"}, {pal::Cyan, "ПЕЩЕРА"},
        {pal::Green, "ЗАЧИЩЕН"},
    };
    const LegendItem* items = abyssalMap ? abyssalItems : sectorItems;
    const int itemCount = abyssalMap ? static_cast<int>(sizeof(abyssalItems) / sizeof(abyssalItems[0]))
                                     : static_cast<int>(sizeof(sectorItems) / sizeof(sectorItems[0]));
    float lx = p.x + 40.0f, ly = p.y + 544.0f;
    for (int i = 0; i < itemCount; ++i) {
        const auto& it = items[i];
        float itemW = 16.0f + gfx_.textWidth(FontId::Pixel, 18, it.label) + 26.0f;
        if (lx + itemW > p.x + p.w - 32.0f) {
            lx = p.x + 40.0f;
            ly += 21.0f;
        }
        gfx_.fillRect(Rect{lx, ly + 4.0f, 10.0f, 10.0f}, it.color);
        gfx_.rectOutline(Rect{lx, ly + 4.0f, 10.0f, 10.0f}, withAlpha(pal::White, 90), 1.0f);
        gfx_.text(FontId::Pixel, 18, lx + 16.0f, ly, pal::TextDim, it.label);
        lx += itemW;
    }
    gfx_.button(Rect{p.cx() - 120, p.y + p.h - 42, 240, 32}, "ЗАКРЫТЬ [M]", ACT_MAP_CLOSE, ButtonStyle::Primary, true,
                19);
}

void App::drawLoreOverlay() {
    if (loreModalIndex_ < 0 || loreModalIndex_ >= static_cast<int>(loreDefs().size())) {
        overlay_ = Overlay::None;
        return;
    }
    const LoreDef& ld = loreDefs()[static_cast<size_t>(loreModalIndex_)];
    gfx_.backdrop(0.8f);
    Rect p{190, 82, 900, 556};
    gfx_.glow(p.cx(), p.cy(), 460.0f, withAlpha(pal::Cyan, 26), 1.0f);
    gfx_.panel(p, rgba(4, 16, 24, 248), pal::BorderHi, true);
    float cxm = p.cx();
    gfx_.text(FontId::Pixel, 22, cxm, p.y + 20, pal::Cyan, "РАСШИФРОВАННЫЙ ФРАГМЕНТ", TextAlign::Center, true);
    gfx_.text(FontId::Bold, 36, cxm, p.y + 48, pal::White, ld.title, TextAlign::Center, true);
    float sy = p.y + 98;
    float sh = gfx_.textWrapped(FontId::Pixel, 21, p.x + 60, sy, p.w - 120, pal::Cyan, ld.source, 2.0f, false,
                                TextAlign::Center);
    float lineY = sy + sh + 12.0f;
    gfx_.fillRect(Rect{p.x + 56, lineY, p.w - 112, 1}, withAlpha(pal::Border, 210));
    gfx_.textWrapped(FontId::Regular, 21, p.x + 56, lineY + 18.0f, p.w - 112, pal::Text, ld.text, 8.0f);
    gfx_.text(FontId::Pixel, 18, cxm, p.y + p.h - 86, pal::TextMuted, fmt("ЗАПИСЬ %02d / 16", loreModalIndex_ + 1),
              TextAlign::Center);
    gfx_.button(Rect{cxm - 130, p.y + p.h - 60, 260, 40}, "ЗАКРЫТЬ [E]", ACT_LORE_CLOSE, ButtonStyle::Primary, true,
                20);
}

void App::drawChoiceOverlay() {
    gfx_.backdrop(0.84f);
    Rect p{100, 38, 1080, 644};
    gfx_.glow(p.cx(), p.y + 260.0f, 540.0f, withAlpha(pal::Cyan, 30), 1.0f);
    gfx_.panel(p, rgba(4, 15, 23, 249), pal::BorderHi, true);
    gfx_.text(FontId::Bold, 42, p.cx(), p.y + 14, pal::CyanBright, "СЕРДЦЕ ТРИТОНА", TextAlign::Center, true);
    gfx_.text(FontId::Pixel, 23, p.cx(), p.y + 66, pal::Amber, "ПОСЛЕДНИЙ ВЫБОР", TextAlign::Center, true);
    gfx_.text(FontId::Regular, 18, p.cx(), p.y + 96, pal::TextDim,
              "Ядро пульсирует в такт вашему пульсу. Три пути — и ни один не обещает тишины.", TextAlign::Center);

    const auto& defs = endingDefs();
    for (int i = 0; i < 3; ++i) {
        const EndingDef& def = defs[static_cast<size_t>(i)];
        Rect card{p.x + 48, p.y + 128 + i * 120.0f, p.w - 96, 110};
        bool avail = endingAvailable(i);
        bool hover = avail && gfx_.mouseIn(card);
        Color col = def.color;
        if (hover) gfx_.glow(card.cx(), card.cy(), 320.0f, withAlpha(col, 32), 1.0f);
        gfx_.fillRect(card, !avail ? rgba(6, 16, 22, 232) : (hover ? rgba(11, 40, 50, 248) : rgba(6, 23, 32, 240)));
        gfx_.rectOutline(card, !avail ? rgba(38, 50, 58, 255) : (hover ? col : pal::Border), hover ? 2.0f : 1.0f);
        if (avail) gfx_.fillRect(Rect{card.x, card.y, 4, card.h}, col);
        if (hover) gfx_.cornerBrackets(card, col, 10.0f, 2.0f);

        gfx_.text(FontId::Pixel, 34, card.x + 20, card.y + 18, avail ? col : pal::TextMuted, fmt("0%d", i + 1));
        gfx_.text(FontId::Bold, 25, card.x + 86, card.y + 12, avail ? (hover ? pal::White : pal::Text) : pal::TextMuted,
                  def.option, TextAlign::Left, true);
        gfx_.textWrapped(FontId::Regular, 17, card.x + 86, card.y + 46, card.w - 330, avail ? pal::TextDim : pal::TextMuted,
                         def.desc, 2.0f);
        const std::string req = avail ? fmt("ДОСТУПНО · %s", def.requirement.c_str())
                                      : fmt("НЕДОСТУПНО · %s", def.requirement.c_str());
        gfx_.text(FontId::Pixel, 18, card.x + 86, card.y + 82, avail ? pal::Green : pal::Red, req);
        gfx_.text(FontId::Pixel, 23, card.right() - 16, card.y + 20, avail ? col : pal::TextMuted,
                  fmt("ВЫНЕСЕТЕ %d%%", def.bankPercent), TextAlign::Right, true);
        gfx_.text(FontId::Pixel, 17, card.right() - 16, card.y + 54, avail ? pal::Cyan : pal::TextMuted,
                  avail ? "ВЫБОР ОТКРЫТ" : "УСЛОВИЕ НЕ ВЫПОЛНЕНО", TextAlign::Right);
        gfx_.hitRegion(card, ACT_CHOICE + i, avail);
    }

    gfx_.text(FontId::Pixel, 20, p.cx(), p.y + 500, pal::TextDim,
              fmt("В ТРЮМЕ: %d ТРИТИЯ · ОТКРЫТО ХРОНИК: %d / 16", game.carriedTritium,
                  loreUnlockedCount(profile_)),
              TextAlign::Center);
    gfx_.text(FontId::Pixel, 16, p.cx(), p.y + 524, pal::TextMuted,
              "Выбор необратим. Одна из трёх концовок будет записана в архив.", TextAlign::Center);
    gfx_.button(Rect{p.cx() - 120, p.y + p.h - 56, 240, 38}, "ОТОЙТИ [Esc]", ACT_CHOICE_CANCEL, ButtonStyle::Ghost,
                true, 20);
}

}  // namespace triton
