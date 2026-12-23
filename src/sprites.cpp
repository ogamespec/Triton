#include "sprites.h"

#include "artifact_sprites.h"
#include "artifacts.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace triton {

PixelArt::PixelArt(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, 0) {}

uint32_t& PixelArt::at(int x, int y) {
    static uint32_t dummy = 0;
    if (x < 0 || y < 0 || x >= w || y >= h) {
        dummy = 0;
        return dummy;
    }
    return px[static_cast<size_t>(y) * w + x];
}

uint32_t PixelArt::at(int x, int y) const {
    if (x < 0 || y < 0 || x >= w || y >= h) return 0;
    return px[static_cast<size_t>(y) * w + x];
}

namespace {

namespace spc {
constexpr Color K{2, 7, 13, 255};
constexpr Color B{4, 16, 27, 255};
constexpr Color D{10, 34, 50, 255};
constexpr Color N{20, 58, 82, 255};
constexpr Color c{42, 104, 126, 255};
constexpr Color s{85, 112, 127, 255};
constexpr Color S{156, 180, 189, 255};
constexpr Color w{215, 238, 237, 255};
constexpr Color W{255, 255, 255, 255};
constexpr Color C{79, 227, 224, 255};
constexpr Color t{166, 247, 245, 255};
constexpr Color T{230, 255, 255, 255};
constexpr Color g{19, 90, 70, 255};
constexpr Color G{69, 214, 141, 255};
constexpr Color l{180, 255, 217, 255};
constexpr Color p{43, 26, 78, 255};
constexpr Color P{141, 107, 255, 255};
constexpr Color v{201, 182, 255, 255};
constexpr Color m{178, 61, 219, 255};
constexpr Color M{255, 143, 208, 255};
constexpr Color r{110, 23, 49, 255};
constexpr Color R{255, 92, 110, 255};
constexpr Color q{255, 154, 122, 255};
constexpr Color o{110, 68, 36, 255};
constexpr Color O{224, 138, 60, 255};
constexpr Color y{255, 207, 112, 255};
constexpr Color Y{255, 240, 168, 255};
}  // namespace spc

using namespace spc;

void put(PixelArt& a, int x, int y, Color col, bool blend = false) {
    if (x < 0 || y < 0 || x >= a.w || y >= a.h) return;
    uint32_t& dst = a.px[static_cast<size_t>(y) * a.w + x];
    if (!blend || col.a == 255) {
        dst = packRGBA(col);
        return;
    }
    if (col.a == 0) return;
    Color d = unpackRGBA(dst);
    int sa = col.a;
    int da = d.a;
    int outA = sa + da * (255 - sa) / 255;
    if (outA <= 0) {
        dst = 0;
        return;
    }
    auto blendCh = [&](int sc, int dc) {
        return (sc * sa + dc * da * (255 - sa) / 255) / outA;
    };
    Color outc = rgba(blendCh(col.r, d.r), blendCh(col.g, d.g), blendCh(col.b, d.b), outA);
    dst = packRGBA(outc);
}

void erase(PixelArt& a, int x, int y) {
    if (x < 0 || y < 0 || x >= a.w || y >= a.h) return;
    a.px[static_cast<size_t>(y) * a.w + x] = 0;
}

// Inclusive rectangle.
void rect(PixelArt& a, int x0, int y0, int x1, int y1, Color color, bool blend = false) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    for (int yy = y0; yy <= y1; ++yy)
        for (int xx = x0; xx <= x1; ++xx) put(a, xx, yy, color, blend);
}

void dot(PixelArt& a, int x, int y, Color color, bool blend = false) { put(a, x, y, color, blend); }

void circle(PixelArt& a, float cx, float cy, float rad, Color color, bool blend = false) {
    if (rad <= 0) return;
    int x0 = static_cast<int>(std::floor(cx - rad - 1));
    int x1 = static_cast<int>(std::ceil(cx + rad + 1));
    int y0 = static_cast<int>(std::floor(cy - rad - 1));
    int y1 = static_cast<int>(std::ceil(cy + rad + 1));
    for (int yy = y0; yy <= y1; ++yy) {
        for (int xx = x0; xx <= x1; ++xx) {
            float dx = (xx + 0.5f) - cx;
            float dy = (yy + 0.5f) - cy;
            if (dx * dx + dy * dy <= rad * rad) put(a, xx, yy, color, blend);
        }
    }
}

void ellipse(PixelArt& a, float cx, float cy, float rx, float ry, Color color, bool blend = false) {
    if (rx <= 0 || ry <= 0) return;
    int x0 = static_cast<int>(std::floor(cx - rx - 1));
    int x1 = static_cast<int>(std::ceil(cx + rx + 1));
    int y0 = static_cast<int>(std::floor(cy - ry - 1));
    int y1 = static_cast<int>(std::ceil(cy + ry + 1));
    for (int yy = y0; yy <= y1; ++yy) {
        for (int xx = x0; xx <= x1; ++xx) {
            float dx = ((xx + 0.5f) - cx) / rx;
            float dy = ((yy + 0.5f) - cy) / ry;
            if (dx * dx + dy * dy <= 1.0f) put(a, xx, yy, color, blend);
        }
    }
}

void line(PixelArt& a, int x0, int y0, int x1, int y1, Color color, int thick = 1, bool blend = false) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int off = (thick - 1) / 2;
    for (;;) {
        for (int oy = 0; oy < thick; ++oy)
            for (int ox = 0; ox < thick; ++ox) put(a, x0 + ox - off, y0 + oy - off, color, blend);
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
}

void tri(PixelArt& a, float x0, float y0, float x1, float y1, float x2, float y2, Color color,
         bool blend = false) {
    float minx = std::min({x0, x1, x2});
    float maxx = std::max({x0, x1, x2});
    float miny = std::min({y0, y1, y2});
    float maxy = std::max({y0, y1, y2});
    int ix0 = static_cast<int>(std::floor(minx));
    int ix1 = static_cast<int>(std::ceil(maxx));
    int iy0 = static_cast<int>(std::floor(miny));
    int iy1 = static_cast<int>(std::ceil(maxy));
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (std::abs(area) < 0.0001f) return;
    for (int yy = iy0; yy <= iy1; ++yy) {
        for (int xx = ix0; xx <= ix1; ++xx) {
            float px = xx + 0.5f, py = yy + 0.5f;
            float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area;
            float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area;
            float w2 = 1.0f - w0 - w1;
            if (w0 >= -0.02f && w1 >= -0.02f && w2 >= -0.02f) put(a, xx, yy, color, blend);
        }
    }
}

void arc(PixelArt& a, float cx, float cy, float radius, float deg0, float deg1, Color color, int thick = 1,
         bool blend = false) {
    float step = 1.2f / std::max(1.0f, radius);
    int off = (thick - 1) / 2;
    for (float deg = deg0; deg <= deg1; deg += step * 57.2958f) {
        float rad = deg * 0.01745329f;
        int x = static_cast<int>(std::floor(cx + std::cos(rad) * radius));
        int y = static_cast<int>(std::floor(cy + std::sin(rad) * radius));
        for (int oy = 0; oy < thick; ++oy)
            for (int ox = 0; ox < thick; ++ox) put(a, x + ox - off, y + oy - off, color, blend);
    }
}

void addGlow(PixelArt& a, float cx, float cy, float radius, Color color, float strength) {
    int x0 = static_cast<int>(std::floor(cx - radius));
    int x1 = static_cast<int>(std::ceil(cx + radius));
    int y0 = static_cast<int>(std::floor(cy - radius));
    int y1 = static_cast<int>(std::ceil(cy + radius));
    for (int yy = y0; yy <= y1; ++yy) {
        for (int xx = x0; xx <= x1; ++xx) {
            float dx = (xx + 0.5f) - cx;
            float dy = (yy + 0.5f) - cy;
            float d = std::sqrt(dx * dx + dy * dy) / radius;
            if (d >= 1.0f) continue;
            float k = (1.0f - d) * (1.0f - d) * strength;
            Color cc = color;
            cc.a = static_cast<uint8_t>(std::clamp(color.a * k, 0.0f, 255.0f));
            put(a, xx, yy, cc, true);
        }
    }
}

void glowDot(PixelArt& a, int x, int y, Color color, float radius, float strength) {
    addGlow(a, x + 0.5f, y + 0.5f, radius, color, strength);
}

void diamond(PixelArt& a, float cx, float cy, float rx, float ry, Color color, bool blend = false) {
    tri(a, cx, cy - ry, cx - rx, cy, cx + rx, cy, color, blend);
    tri(a, cx, cy + ry, cx - rx, cy, cx + rx, cy, color, blend);
}

void sparkle(PixelArt& a, int x, int y, Color color, bool blend = false) {
    put(a, x, y, color, blend);
    put(a, x - 1, y, withAlpha(color, 160), true);
    put(a, x + 1, y, withAlpha(color, 160), true);
    put(a, x, y - 1, withAlpha(color, 160), true);
    put(a, x, y + 1, withAlpha(color, 160), true);
}

// ---------------------------------------------------------------------------
// Creatures and player
// ---------------------------------------------------------------------------

PixelArt makePlayer() {
    PixelArt a(24, 24);
    addGlow(a, 12, 13, 11.5f, withAlpha(C, 40), 1.0f);

    // Side thruster pods (behind body).
    for (int side = 0; side < 2; ++side) {
        float px = side == 0 ? 4.0f : 20.0f;
        ellipse(a, px, 16.5f, 2.6f, 4.2f, K);
        ellipse(a, px, 16.5f, 1.8f, 3.4f, s);
        ellipse(a, px, 16.0f, 1.1f, 2.5f, D);
        rect(a, side == 0 ? 2 : 18, 19, side == 0 ? 5 : 21, 21, withAlpha(C, 190), true);
        dot(a, side == 0 ? 3 : 20, 22, T);
    }

    // Top cap and antenna.
    line(a, 12, 3, 12, 6, K, 3);
    line(a, 12, 3, 12, 6, c, 1);
    circle(a, 12.0f, 2.3f, 2.1f, K);
    circle(a, 12.0f, 2.3f, 1.5f, C);
    circle(a, 11.6f, 2.0f, 0.8f, T);
    ellipse(a, 12.0f, 6.3f, 6.7f, 2.4f, K);
    ellipse(a, 12.0f, 6.0f, 5.8f, 1.6f, s);
    ellipse(a, 12.0f, 5.7f, 4.2f, 0.9f, S);
    dot(a, 9, 5, w);
    dot(a, 15, 5, w);

    // Main hull.
    circle(a, 12.0f, 12.5f, 9.3f, K);
    circle(a, 12.0f, 12.5f, 8.5f, s);
    circle(a, 12.0f, 12.8f, 7.8f, D);
    ellipse(a, 9.6f, 9.2f, 4.2f, 2.2f, withAlpha(S, 120), true);
    // Rivets and warning light.
    dot(a, 6, 11, C);
    dot(a, 18, 11, C);
    dot(a, 8, 19, s);
    dot(a, 16, 19, s);
    rect(a, 12, 5, 12, 6, y);

    // Porthole / eye.
    circle(a, 12.0f, 13.2f, 6.4f, K);
    circle(a, 12.0f, 13.2f, 5.7f, c);
    circle(a, 12.0f, 13.2f, 4.9f, C);
    circle(a, 11.3f, 12.4f, 3.6f, t);
    circle(a, 10.7f, 11.8f, 2.4f, T);
    ellipse(a, 14.2f, 15.4f, 2.6f, 2.0f, withAlpha(D, 140), true);
    ellipse(a, 13.3f, 14.6f, 1.5f, 1.1f, withAlpha(N, 110), true);
    circle(a, 9.8f, 10.5f, 1.15f, W);
    dot(a, 14, 10, W);
    dot(a, 10, 16, withAlpha(T, 200), true);
    // Porthole bolts.
    for (int i = 0; i < 8; ++i) {
        float ang = i * 0.785398f + 0.392699f;
        int bx = static_cast<int>(std::floor(12.0f + std::cos(ang) * 6.2f));
        int by = static_cast<int>(std::floor(13.2f + std::sin(ang) * 6.2f));
        dot(a, bx, by, S);
    }

    // Lower skids and manipulators.
    line(a, 8, 21, 6, 23, K, 3);
    line(a, 8, 21, 6, 23, c, 1);
    line(a, 16, 21, 18, 23, K, 3);
    line(a, 16, 21, 18, 23, c, 1);
    rect(a, 8, 22, 16, 23, K);
    rect(a, 9, 22, 15, 22, s);
    rect(a, 10, 23, 14, 23, c);
    // Small manipulator arm on the right.
    line(a, 20, 14, 23, 15, K, 3);
    line(a, 20, 14, 23, 15, S, 1);
    dot(a, 23, 16, C);
    return a;
}

PixelArt makeJelly() {
    PixelArt a(22, 22);
    addGlow(a, 11, 9, 11.0f, withAlpha(C, 55), 1.0f);
    // Tentacles behind.
    const int xs[5] = {5, 8, 11, 14, 17};
    for (int i = 0; i < 5; ++i) {
        int x = xs[i];
        Color col = (i % 2 == 0) ? C : (i == 2 ? t : c);
        int yy = 14;
        line(a, x, yy, x + ((i % 2) ? 1 : -1), yy + 2, K, 2);
        line(a, x, yy, x + ((i % 2) ? 1 : -1), yy + 2, col, 1);
        dot(a, x + ((i % 2) ? 1 : -1) - 1, yy + 4, withAlpha(col, 200), true);
        dot(a, x - ((i % 2) ? 1 : -1), yy + 5, withAlpha(col, 160), true);
        dot(a, x + ((i % 2) ? 1 : -1), yy + 6, withAlpha(col, 100), true);
    }
    // Dome.
    ellipse(a, 11.0f, 9.0f, 9.2f, 7.4f, K);
    ellipse(a, 11.0f, 9.0f, 8.4f, 6.6f, D);
    ellipse(a, 11.0f, 8.8f, 7.6f, 5.8f, N);
    ellipse(a, 11.0f, 8.6f, 6.6f, 4.8f, c);
    ellipse(a, 11.0f, 8.3f, 5.5f, 3.7f, C);
    ellipse(a, 10.3f, 7.4f, 3.9f, 2.5f, t);
    ellipse(a, 9.7f, 6.7f, 2.3f, 1.3f, T);
    ellipse(a, 8.2f, 5.7f, 1.2f, 0.6f, W);
    // Inner organs / tritium clusters.
    circle(a, 11.5f, 9.8f, 1.8f, withAlpha(P, 180), true);
    circle(a, 9.3f, 9.2f, 1.3f, withAlpha(m, 150), true);
    circle(a, 13.6f, 9.1f, 1.2f, withAlpha(m, 130), true);
    dot(a, 10, 8, W);
    // Scalloped rim.
    for (int i = 0; i < 9; ++i) {
        int x = 3 + i * 2;
        dot(a, x, 15, C);
        dot(a, x + 1, 15, withAlpha(t, 230), true);
        if (i % 2 == 0) dot(a, x, 16, withAlpha(C, 170), true);
    }
    sparkle(a, 16, 4, T);
    sparkle(a, 4, 12, withAlpha(t, 150), true);
    return a;
}

PixelArt makeCrab() {
    PixelArt a(22, 22);
    addGlow(a, 11, 12, 10.0f, withAlpha(C, 30), 1.0f);
    // Legs.
    for (int side = 0; side < 2; ++side) {
        int dir = side == 0 ? -1 : 1;
        int baseX = side == 0 ? 7 : 14;
        for (int i = 0; i < 3; ++i) {
            int x0 = baseX + dir * (i == 0 ? 0 : i);
            int y0 = 14 + i;
            int x1 = x0 + dir * (3 + (i == 1 ? 1 : 0));
            int y1 = y0 + 3 + (i == 2 ? 1 : 0);
            line(a, x0, y0, x1, y1, K, 3);
            line(a, x0, y0, x1, y1, i == 1 ? S : c, 1);
            dot(a, x1, y1, K);
        }
    }
    // Claws.
    for (int side = 0; side < 2; ++side) {
        float bx = side == 0 ? 3.4f : 18.6f;
        float sign = side == 0 ? 1.0f : -1.0f;
        // Arm.
        line(a, side == 0 ? 7 : 14, 12, side == 0 ? 5 : 16, 11, K, 4);
        line(a, side == 0 ? 7 : 14, 12, side == 0 ? 5 : 16, 11, s, 2);
        // Pincer (two lobes with a gap).
        circle(a, bx, 8.6f - sign * 0.6f, 2.9f, K);
        circle(a, bx, 8.6f - sign * 0.6f, 2.1f, S);
        circle(a, bx - 0.4f, 8.2f - sign * 0.6f, 1.2f, w);
        circle(a, bx + sign * 1.5f, 11.4f, 2.4f, K);
        circle(a, bx + sign * 1.5f, 11.4f, 1.7f, c);
        circle(a, bx + sign * 1.7f, 11.0f, 0.8f, t);
    }
    // Body.
    ellipse(a, 11.0f, 12.2f, 8.4f, 5.7f, K);
    ellipse(a, 11.0f, 12.2f, 7.6f, 4.9f, D);
    ellipse(a, 11.0f, 11.9f, 6.8f, 4.1f, c);
    ellipse(a, 11.0f, 11.5f, 5.8f, 3.1f, withAlpha(t, 150), true);
    ellipse(a, 9.6f, 10.1f, 3.4f, 1.3f, withAlpha(W, 110), true);
    // Inner organic core.
    circle(a, 11.0f, 12.4f, 2.7f, g);
    circle(a, 11.0f, 12.2f, 2.0f, G);
    circle(a, 10.5f, 11.7f, 1.0f, l);
    dot(a, 11, 12, W);
    // Eye stalks.
    line(a, 7, 9, 6, 6, K, 3);
    line(a, 7, 9, 6, 6, c, 1);
    line(a, 15, 9, 16, 6, K, 3);
    line(a, 15, 9, 16, 6, c, 1);
    circle(a, 6.0f, 5.6f, 1.7f, K);
    circle(a, 6.0f, 5.6f, 1.1f, w);
    dot(a, 5, 5, K);
    circle(a, 16.0f, 5.6f, 1.7f, K);
    circle(a, 16.0f, 5.6f, 1.1f, w);
    dot(a, 15, 5, K);
    // Shell glints.
    dot(a, 5, 11, w);
    dot(a, 17, 13, C);
    sparkle(a, 9, 15, withAlpha(t, 140), true);
    return a;
}

PixelArt makeMinnow() {
    PixelArt a(20, 20);
    addGlow(a, 9, 10, 8.0f, withAlpha(C, 30), 1.0f);
    // Tail fin.
    tri(a, 13.0f, 10.2f, 18.6f, 5.8f, 18.6f, 14.6f, K);
    tri(a, 13.2f, 10.2f, 17.6f, 7.0f, 17.6f, 13.4f, c);
    line(a, 14, 10, 17, 10, C, 1);
    tri(a, 9.0f, 6.8f, 12.4f, 4.2f, 12.8f, 8.4f, K);
    tri(a, 9.4f, 7.0f, 11.8f, 5.2f, 12.0f, 8.0f, D);
    // Body.
    ellipse(a, 8.4f, 10.4f, 6.2f, 3.9f, K);
    ellipse(a, 8.4f, 10.4f, 5.4f, 3.1f, c);
    ellipse(a, 8.5f, 10.0f, 4.5f, 2.3f, C);
    ellipse(a, 7.6f, 9.4f, 3.0f, 1.2f, t);
    ellipse(a, 7.0f, 11.8f, 3.3f, 0.9f, withAlpha(t, 150), true);
    // Eye and mouth.
    circle(a, 5.0f, 9.2f, 1.7f, K);
    circle(a, 5.0f, 9.2f, 1.0f, W);
    dot(a, 4, 9, K);
    line(a, 2, 11, 4, 12, K, 2);
    dot(a, 2, 11, K);
    // Crystal teeth.
    tri(a, 1.8f, 11.4f, 3.6f, 11.2f, 2.8f, 13.2f, T);
    dot(a, 4, 13, t);
    dot(a, 3, 13, T);
    // Gill line and scales.
    arc(a, 8.8f, 10.2f, 2.7f, 300, 420, withAlpha(D, 150), 1, true);
    dot(a, 10, 9, W);
    dot(a, 9, 12, C);
    sparkle(a, 1, 7, withAlpha(t, 130), true);
    return a;
}

PixelArt makeLurkfin() {
    PixelArt a(22, 22);
    addGlow(a, 10, 12, 10.0f, withAlpha(G, 28), 1.0f);
    // Tail.
    tri(a, 17.0f, 12.0f, 21.4f, 7.0f, 21.4f, 17.0f, K);
    tri(a, 17.2f, 12.0f, 20.4f, 8.8f, 20.4f, 15.4f, g);
    line(a, 18, 12, 20, 12, G, 1);
    // Weedy camouflage strands.
    for (int i = 0; i < 5; ++i) {
        int x = 5 + i * 3;
        line(a, x, 16, x + (i % 2 ? 1 : -1), 21, g, 2);
        line(a, x, 16, x + (i % 2 ? 1 : -1), 21, G, 1);
        dot(a, x + (i % 2 ? 1 : -1), 20, l);
    }
    // Body.
    ellipse(a, 11.0f, 12.0f, 7.4f, 5.4f, K);
    ellipse(a, 11.0f, 12.0f, 6.6f, 4.6f, g);
    ellipse(a, 11.0f, 11.6f, 5.7f, 3.7f, G);
    ellipse(a, 10.4f, 11.0f, 4.6f, 2.4f, withAlpha(l, 130), true);
    ellipse(a, 12.0f, 14.0f, 4.6f, 1.9f, withAlpha(D, 150), true);
    // Spiny dorsal fin.
    tri(a, 9.0f, 7.6f, 11.4f, 3.6f, 12.8f, 8.0f, K);
    tri(a, 9.8f, 7.4f, 11.4f, 4.8f, 12.2f, 7.8f, G);
    dot(a, 11, 4, l);
    // Huge jaw.
    tri(a, 4.4f, 11.0f, 2.0f, 8.0f, 7.8f, 8.6f, K);
    tri(a, 4.6f, 10.8f, 2.8f, 8.6f, 7.2f, 9.2f, withAlpha(r, 210), true);
    line(a, 2, 12, 9, 12, K, 2);
    line(a, 3, 12, 8, 12, g, 1);
    // Teeth.
    for (int i = 0; i < 4; ++i) {
        float x = 3.0f + i * 1.7f;
        tri(a, x, 9.4f, x + 1.1f, 9.4f, x + 0.5f, 12.0f, w);
    }
    tri(a, 3.2f, 13.0f, 4.3f, 13.0f, 3.8f, 11.0f, t);
    tri(a, 5.4f, 13.0f, 6.4f, 13.0f, 5.9f, 11.4f, t);
    // Eye.
    circle(a, 8.0f, 9.6f, 1.5f, K);
    circle(a, 8.0f, 9.6f, 0.9f, y);
    dot(a, 7, 9, K);
    // Lure.
    line(a, 8, 7, 5, 3, K, 2);
    line(a, 8, 7, 5, 3, c, 1);
    line(a, 5, 3, 2, 4, K, 2);
    line(a, 5, 3, 2, 4, t, 1);
    addGlow(a, 2.0f, 4.2f, 3.4f, withAlpha(C, 150), 1.0f);
    circle(a, 2.0f, 4.2f, 1.35f, K);
    circle(a, 2.0f, 4.2f, 0.85f, T);
    dot(a, 12, 10, W);
    dot(a, 9, 14, withAlpha(l, 150), true);
    return a;
}

PixelArt makeProwler() {
    PixelArt a(22, 22);
    addGlow(a, 9, 11, 10.0f, withAlpha(C, 26), 1.0f);
    // Sonar arcs from the head.
    for (int i = 0; i < 3; ++i) {
        float rad = 3.2f + i * 1.8f;
        Color col = i == 0 ? withAlpha(t, 220) : withAlpha(C, 150 - i * 30);
        arc(a, 5.6f, 11.2f, rad, 126, 234, col, 1, true);
        dot(a, static_cast<int>(5.6f + std::cos(2.3f) * rad), static_cast<int>(11.2f + std::sin(2.3f) * rad), col);
    }
    // Tail fin.
    tri(a, 17.0f, 11.2f, 21.4f, 6.2f, 21.4f, 16.2f, K);
    tri(a, 17.2f, 11.2f, 20.4f, 8.0f, 20.4f, 14.4f, p);
    // Body.
    ellipse(a, 12.2f, 11.4f, 6.9f, 4.6f, K);
    ellipse(a, 12.2f, 11.4f, 6.1f, 3.8f, D);
    ellipse(a, 12.2f, 11.0f, 5.2f, 2.9f, p);
    ellipse(a, 11.4f, 10.4f, 4.0f, 1.8f, withAlpha(P, 150), true);
    // Skeletal ribs.
    for (int i = 0; i < 4; ++i) {
        arc(a, 12.0f + i * 1.2f, 11.4f, 2.6f, 280, 440, i % 2 ? withAlpha(t, 170) : withAlpha(C, 150), 1, true);
    }
    // Blind head and mouth.
    ellipse(a, 6.2f, 11.4f, 2.9f, 2.8f, K);
    ellipse(a, 6.5f, 11.4f, 2.1f, 2.0f, D);
    line(a, 4, 12, 8, 12, K, 2);
    for (int i = 0; i < 3; ++i) tri(a, 4.6f + i * 1.2f, 10.8f, 5.5f + i * 1.2f, 10.8f, 5.0f + i * 1.2f, 12.8f, w);
    // Stitched eye sockets.
    line(a, 8, 9, 9, 10, K, 1);
    line(a, 9, 9, 8, 10, K, 1);
    dot(a, 8, 12, r);
    // Fins.
    tri(a, 11.0f, 8.2f, 13.8f, 5.0f, 15.0f, 8.6f, K);
    tri(a, 11.6f, 8.0f, 13.6f, 6.0f, 14.4f, 8.4f, p);
    tri(a, 13.0f, 14.2f, 15.0f, 18.2f, 10.4f, 15.4f, K);
    tri(a, 12.8f, 14.6f, 14.2f, 17.0f, 11.2f, 15.2f, p);
    dot(a, 16, 10, C);
    sparkle(a, 17, 14, withAlpha(t, 130), true);
    return a;
}

PixelArt makeRay() {
    PixelArt a(24, 20);
    addGlow(a, 12, 10, 11.0f, withAlpha(y, 35), 1.0f);
    // Wing silhouette.
    tri(a, 12.0f, 1.6f, 1.0f, 10.2f, 12.0f, 16.0f, K);
    tri(a, 12.0f, 1.6f, 23.0f, 10.2f, 12.0f, 16.0f, K);
    tri(a, 12.0f, 3.4f, 3.2f, 10.0f, 12.0f, 14.6f, D);
    tri(a, 12.0f, 3.4f, 20.8f, 10.0f, 12.0f, 14.6f, D);
    tri(a, 12.0f, 4.6f, 5.2f, 9.8f, 12.0f, 13.2f, p);
    tri(a, 12.0f, 4.6f, 18.8f, 9.8f, 12.0f, 13.2f, p);
    tri(a, 12.0f, 5.4f, 7.0f, 9.6f, 12.0f, 12.0f, withAlpha(P, 160), true);
    tri(a, 12.0f, 5.4f, 17.0f, 9.6f, 12.0f, 12.0f, withAlpha(P, 160), true);
    // Electric pattern on the wings.
    line(a, 11, 9, 5, 9, y, 1);
    line(a, 13, 9, 19, 9, y, 1);
    dot(a, 2, 10, Y);
    dot(a, 21, 10, Y);
    dot(a, 4, 11, y);
    dot(a, 19, 11, y);
    line(a, 8, 11, 10, 9, K, 1);
    line(a, 16, 11, 14, 9, K, 1);
    // Eyes.
    dot(a, 10, 6, W);
    dot(a, 14, 6, W);
    dot(a, 10, 7, K);
    dot(a, 14, 7, K);
    // Central body.
    ellipse(a, 12.0f, 10.4f, 2.2f, 4.8f, K);
    ellipse(a, 12.0f, 10.2f, 1.5f, 4.0f, c);
    ellipse(a, 12.0f, 9.8f, 0.8f, 2.8f, t);
    // Tail with voltage.
    line(a, 12, 15, 12, 19, K, 3);
    line(a, 12, 15, 12, 18, y, 1);
    line(a, 12, 17, 9, 18, y, 1);
    line(a, 9, 18, 8, 19, Y, 1);
    dot(a, 8, 19, K);
    addGlow(a, 8.0f, 18.6f, 3.0f, withAlpha(y, 160), 1.0f);
    dot(a, 12, 19, Y);
    return a;
}

PixelArt makeBorer() {
    PixelArt a(22, 22);
    addGlow(a, 13, 12, 10.0f, withAlpha(O, 30), 1.0f);
    // Tail fin.
    tri(a, 5.0f, 12.0f, 1.2f, 7.8f, 3.2f, 16.4f, K);
    tri(a, 5.0f, 12.0f, 2.2f, 8.8f, 3.6f, 15.4f, O);
    // Segmented body.
    ellipse(a, 9.0f, 12.2f, 6.4f, 5.0f, K);
    ellipse(a, 9.0f, 12.2f, 5.6f, 4.2f, o);
    ellipse(a, 9.0f, 11.8f, 4.8f, 3.4f, O);
    ellipse(a, 8.4f, 11.0f, 3.6f, 1.8f, y);
    for (int i = 0; i < 4; ++i) {
        int x = 5 + i * 2;
        line(a, x, 8, x + 1, 16, K, 1);
        dot(a, x + 1, 10, y);
    }
    // Drill nose.
    tri(a, 13.2f, 7.2f, 21.2f, 12.2f, 13.2f, 17.2f, K);
    tri(a, 14.0f, 8.4f, 19.8f, 12.2f, 14.0f, 16.0f, S);
    tri(a, 14.8f, 9.4f, 19.0f, 12.2f, 14.8f, 15.0f, w);
    tri(a, 15.2f, 11.2f, 20.2f, 12.2f, 15.2f, 13.2f, c);
    line(a, 15, 8, 16, 16, K, 1);
    line(a, 17, 9, 18, 15, K, 1);
    for (int i = 0; i < 3; ++i) dot(a, 19 + (i == 1 ? 1 : 0), 11 + i, y);
    // Armor plates.
    tri(a, 7.0f, 7.6f, 10.0f, 4.8f, 11.2f, 8.0f, K);
    tri(a, 7.6f, 7.2f, 9.8f, 5.6f, 10.6f, 7.6f, S);
    circle(a, 6.2f, 10.4f, 1.4f, K);
    circle(a, 6.2f, 10.4f, 0.8f, Y);
    dot(a, 5, 10, K);
    // Fins.
    tri(a, 8.0f, 15.8f, 10.6f, 19.6f, 6.8f, 16.8f, K);
    dot(a, 9, 17, O);
    sparkle(a, 17, 5, withAlpha(y, 140), true);
    return a;
}

PixelArt makeCteno() {
    PixelArt a(22, 22);
    addGlow(a, 11, 10, 10.0f, withAlpha(m, 45), 1.0f);
    // Comb rows / cilia.
    for (int i = 0; i < 8; ++i) {
        int yy = 5 + i * 2;
        int reach = (i == 0 || i == 7) ? 3 : 5;
        line(a, 5 - (reach - 3), yy, 1, yy, withAlpha(i % 2 ? M : v, 190), 1, true);
        line(a, 16 + (reach - 3), yy, 20, yy, withAlpha(i % 2 ? M : v, 190), 1, true);
        dot(a, i % 2 ? 0 : 21, yy, withAlpha(m, 150), true);
    }
    // Top auricles.
    circle(a, 8.0f, 4.0f, 2.2f, K);
    circle(a, 14.0f, 4.0f, 2.2f, K);
    circle(a, 8.0f, 4.0f, 1.4f, m);
    circle(a, 14.0f, 4.0f, 1.4f, m);
    // Body.
    ellipse(a, 11.0f, 10.8f, 5.8f, 7.6f, K);
    ellipse(a, 11.0f, 10.8f, 5.0f, 6.8f, p);
    ellipse(a, 11.0f, 10.4f, 4.2f, 5.9f, m);
    ellipse(a, 10.4f, 9.8f, 3.1f, 4.7f, P);
    ellipse(a, 10.0f, 9.0f, 1.9f, 3.1f, v);
    ellipse(a, 9.7f, 8.2f, 1.0f, 1.8f, withAlpha(T, 180), true);
    // Vertical ribs.
    for (int i = -2; i <= 2; ++i) {
        int x = 11 + i * 2;
        float curve = 1.0f - std::abs(i) * 0.18f;
        line(a, x, static_cast<int>(10 - 6 * curve), x, static_cast<int>(10 + 6 * curve),
             withAlpha(i % 2 ? M : v, 130), 1, true);
    }
    // Inner glow.
    ellipse(a, 11.0f, 11.0f, 1.7f, 3.1f, withAlpha(t, 120), true);
    addGlow(a, 11.0f, 11.0f, 4.0f, withAlpha(T, 100), 1.0f);
    // Trailing tentacles.
    line(a, 9, 18, 8, 21, withAlpha(M, 200), 1, true);
    line(a, 13, 18, 14, 21, withAlpha(P, 200), 1, true);
    dot(a, 8, 21, M);
    dot(a, 14, 21, M);
    sparkle(a, 4, 9, withAlpha(M, 150), true);
    return a;
}

PixelArt makeShade() {
    PixelArt a(22, 22);
    addGlow(a, 11, 10, 11.0f, withAlpha(P, 45), 1.0f);
    // Swept wings.
    tri(a, 11.0f, 2.4f, 0.4f, 5.6f, 5.0f, 18.2f, K);
    tri(a, 11.0f, 2.4f, 21.6f, 5.6f, 17.0f, 18.2f, K);
    tri(a, 11.0f, 4.0f, 2.4f, 6.4f, 6.0f, 16.2f, p);
    tri(a, 11.0f, 4.0f, 19.6f, 6.4f, 16.0f, 16.2f, p);
    tri(a, 11.0f, 5.0f, 4.2f, 6.8f, 6.8f, 14.2f, withAlpha(P, 180), true);
    tri(a, 11.0f, 5.0f, 17.8f, 6.8f, 15.2f, 14.2f, withAlpha(P, 180), true);
    // Wing ribs.
    line(a, 9, 6, 3, 7, withAlpha(v, 130), 1, true);
    line(a, 13, 6, 19, 7, withAlpha(v, 130), 1, true);
    line(a, 8, 10, 4, 13, withAlpha(v, 90), 1, true);
    line(a, 14, 10, 18, 13, withAlpha(v, 90), 1, true);
    // Body.
    ellipse(a, 11.0f, 10.6f, 3.6f, 6.4f, K);
    ellipse(a, 11.0f, 10.4f, 2.8f, 5.6f, D);
    ellipse(a, 11.0f, 10.0f, 2.0f, 4.7f, p);
    ellipse(a, 11.0f, 13.5f, 1.7f, 2.0f, withAlpha(P, 190), true);
    addGlow(a, 11.0f, 13.2f, 3.8f, withAlpha(P, 150), 1.0f);
    ellipse(a, 11.0f, 13.0f, 0.8f, 1.3f, v);
    // Eyes.
    ellipse(a, 9.3f, 8.4f, 1.2f, 0.9f, K);
    ellipse(a, 12.7f, 8.4f, 1.2f, 0.9f, K);
    circle(a, 9.3f, 8.4f, 0.65f, W);
    circle(a, 12.7f, 8.4f, 0.65f, W);
    // Tail ribbon.
    line(a, 11, 16, 8, 20, K, 3);
    line(a, 11, 16, 8, 20, P, 1);
    dot(a, 8, 20, v);
    dot(a, 7, 21, withAlpha(M, 200), true);
    sparkle(a, 17, 3, withAlpha(v, 150), true);
    return a;
}

PixelArt makeScorpion() {
    PixelArt a(26, 26);
    addGlow(a, 12, 16, 12.0f, withAlpha(m, 35), 1.0f);
    // Whisper arcs (predator aura).
    arc(a, 12.0f, 14.0f, 11.5f, 200, 245, withAlpha(v, 120), 1, true);
    arc(a, 12.0f, 14.0f, 11.5f, 295, 340, withAlpha(v, 120), 1, true);
    // Armoured tail arcing up to the right.
    int pts[5][2] = {{18, 17}, {22, 15}, {24, 10}, {22, 5}, {18, 3}};
    for (int i = 0; i < 4; ++i) {
        line(a, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], K, 5);
    }
    for (int i = 0; i < 4; ++i) {
        line(a, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], P, 3);
        line(a, pts[i][0] + 1, pts[i][1] - 1, pts[i + 1][0] + 1, pts[i + 1][1] - 1, M, 1);
        dot(a, (pts[i][0] + pts[i + 1][0]) / 2, (pts[i][1] + pts[i + 1][1]) / 2, v);
    }
    tri(a, 18.0f, 1.0f, 14.6f, 3.6f, 19.0f, 5.6f, K);
    tri(a, 17.8f, 2.0f, 15.8f, 3.6f, 18.8f, 4.8f, M);
    dot(a, 15, 3, W);
    // Pectoral fan fins.
    for (int side = 0; side < 2; ++side) {
        float dir = side == 0 ? -1.0f : 1.0f;
        float bx = 12.0f + dir * 6.0f;
        tri(a, bx, 18.0f, bx + dir * 6.0f, 17.0f, bx + dir * 4.5f, 23.0f, K);
        tri(a, bx, 18.4f, bx + dir * 4.8f, 18.0f, bx + dir * 3.6f, 21.6f, p);
        line(a, static_cast<int>(std::lround(bx + dir * 1.0f)), 19, static_cast<int>(std::lround(bx + dir * 4.0f)),
             18, M, 1);
        line(a, static_cast<int>(std::lround(bx + dir * 1.2f)), 20, static_cast<int>(std::lround(bx + dir * 4.1f)),
             21, P, 1);
    }
    // Dorsal crest.
    for (int i = 0; i < 5; ++i) {
        float x = 8.0f + i * 2.2f;
        float h = (i == 2) ? 4.5f : (i == 1 || i == 3 ? 3.2f : 2.2f);
        tri(a, x, 13.0f, x + 1.3f, 13.0f - h, x + 2.2f, 13.0f, K);
        tri(a, x + 0.4f, 12.6f, x + 1.3f, 13.2f - h, x + 1.8f, 12.6f, M);
    }
    // Body.
    ellipse(a, 12.0f, 16.5f, 8.7f, 6.0f, K);
    ellipse(a, 12.0f, 16.5f, 7.9f, 5.2f, r);
    ellipse(a, 12.0f, 16.1f, 7.1f, 4.5f, p);
    ellipse(a, 12.0f, 15.8f, 6.2f, 3.6f, m);
    ellipse(a, 11.2f, 15.1f, 4.8f, 2.4f, withAlpha(P, 180), true);
    // Ghostly scale markings.
    for (int i = 0; i < 5; ++i) {
        arc(a, 12.0f, 16.4f, 2.0f + i * 0.9f, 30, 150, withAlpha(v, 100), 1, true);
    }
    // Face: cruel mouth and huge eyes.
    line(a, 7, 19, 17, 19, K, 2);
    for (int i = 0; i < 5; ++i) {
        tri(a, 8.0f + i * 1.8f, 18.2f, 9.0f + i * 1.8f, 18.2f, 8.5f + i * 1.8f, 20.2f, w);
    }
    for (int side = 0; side < 2; ++side) {
        float ex = side == 0 ? 8.2f : 15.8f;
        circle(a, ex, 14.2f, 2.3f, K);
        circle(a, ex, 14.2f, 1.6f, y);
        ellipse(a, ex, 14.2f, 0.55f, 1.3f, K);
        dot(a, static_cast<int>(ex) - 1, 13, W);
    }
    // Barbels.
    line(a, 7, 17, 4, 19, K, 2);
    line(a, 7, 17, 4, 19, M, 1);
    line(a, 17, 17, 20, 20, K, 2);
    line(a, 17, 17, 20, 20, M, 1);
    dot(a, 4, 20, v);
    dot(a, 21, 21, v);
    sparkle(a, 21, 7, withAlpha(v, 180), true);
    return a;
}

PixelArt makeNautiloid() {
    PixelArt a(24, 24);
    addGlow(a, 14, 11, 11.0f, withAlpha(C, 28), 1.0f);
    // Tentacles trailing from the opening.
    int tent[4][4] = {{9, 14, 2, 19}, {10, 17, 5, 22}, {11, 19, 11, 22}, {8, 12, 1, 14}};
    for (int i = 0; i < 4; ++i) {
        int x0 = tent[i][0], y0 = tent[i][1], x1 = tent[i][2], y1 = tent[i][3];
        int mx = (x0 + x1) / 2 + (i % 2 ? 2 : -2);
        int my = (y0 + y1) / 2 + 1;
        line(a, x0, y0, mx, my, K, 3);
        line(a, mx, my, x1, y1, K, 3);
        Color col = i % 2 ? M : P;
        line(a, x0, y0, mx, my, col, 1);
        line(a, mx, my, x1, y1, col, 1);
        dot(a, x1, y1, v);
    }
    // Shell body.
    circle(a, 14.0f, 11.0f, 8.6f, K);
    circle(a, 14.0f, 11.0f, 7.9f, D);
    circle(a, 14.0f, 11.0f, 7.2f, N);
    circle(a, 14.0f, 11.0f, 6.5f, c);
    ellipse(a, 12.4f, 8.4f, 4.2f, 2.8f, withAlpha(t, 110), true);
    // Spiral line.
    for (float u = 0.0f; u <= 1.0f; u += 0.012f) {
        float ang = 0.6f + u * 4.3f * 6.28318f;
        float rad = 0.8f + u * 6.7f;
        int x = static_cast<int>(std::floor(14.0f + std::cos(ang) * rad));
        int y = static_cast<int>(std::floor(11.0f + std::sin(ang) * rad));
        Color col = u > 0.62f ? w : (u > 0.3f ? S : t);
        put(a, x, y, K);
        put(a, x, y - 1, col);
        if (static_cast<int>(u * 100) % 3 == 0) dot(a, x + 1, y, withAlpha(C, 180), true);
    }
    // Shell ribs / ancient runes.
    for (int i = 0; i < 5; ++i) {
        float ang = 2.4f + i * 0.6f;
        int x0 = static_cast<int>(14.0f + std::cos(ang) * 3.0f);
        int y0 = static_cast<int>(11.0f + std::sin(ang) * 3.0f);
        int x1 = static_cast<int>(14.0f + std::cos(ang) * 7.2f);
        int y1 = static_cast<int>(11.0f + std::sin(ang) * 7.2f);
        line(a, x0, y0, x1, y1, withAlpha(D, 150), 1, true);
        dot(a, (x0 + x1) / 2, (y0 + y1) / 2, M);
    }
    // Spikes on shell rim.
    for (int i = 0; i < 4; ++i) {
        float ang = -1.8f + i * 0.42f;
        float bx = 14.0f + std::cos(ang) * 7.6f;
        float by = 11.0f + std::sin(ang) * 7.6f;
        float tx = 14.0f + std::cos(ang) * 10.4f;
        float ty = 11.0f + std::sin(ang) * 10.4f;
        tri(a, bx - 1.4f, by + 0.8f, tx, ty, bx + 1.4f, by - 0.8f, K);
        tri(a, bx - 0.6f, by + 0.3f, tx - 0.7f, ty + 0.5f, bx + 0.9f, by - 0.4f, M);
    }
    // Eye near the opening.
    circle(a, 8.0f, 11.0f, 2.0f, K);
    circle(a, 8.0f, 11.0f, 1.3f, C);
    circle(a, 7.6f, 10.6f, 0.6f, W);
    // Beak.
    tri(a, 9.4f, 13.2f, 12.0f, 14.0f, 9.4f, 15.4f, K);
    tri(a, 9.8f, 13.6f, 11.2f, 14.0f, 9.8f, 14.8f, w);
    sparkle(a, 20, 5, withAlpha(t, 180), true);
    sparkle(a, 4, 7, withAlpha(M, 150), true);
    return a;
}

PixelArt makeKeeper() {
    PixelArt a(28, 28);
    addGlow(a, 14, 15, 13.5f, withAlpha(O, 35), 1.0f);

    // Tail / cable rising behind the right shoulder.
    int tp[4][2] = {{20, 14}, {24, 11}, {25, 6}, {21, 3}};
    for (int i = 0; i < 3; ++i) line(a, tp[i][0], tp[i][1], tp[i + 1][0], tp[i + 1][1], K, 5);
    for (int i = 0; i < 3; ++i) {
        line(a, tp[i][0], tp[i][1], tp[i + 1][0], tp[i + 1][1], s, 3);
        line(a, tp[i][0], tp[i][1] - 1, tp[i + 1][0], tp[i + 1][1] - 1, S, 1);
    }
    circle(a, 21.0f, 3.0f, 2.4f, K);
    circle(a, 21.0f, 3.0f, 1.6f, O);
    dot(a, 20, 2, Y);

    // Legs / supports.
    for (int side = 0; side < 2; ++side) {
        int bx = side == 0 ? 6 : 17;
        rect(a, bx, 20, bx + 4, 25, K);
        rect(a, bx + 1, 21, bx + 3, 24, s);
        rect(a, bx, 25, bx + 5, 26, K);
        rect(a, bx + 1, 25, bx + 4, 25, w);
        dot(a, bx + 2, 23, O);
    }

    // Left arm: ancient trident cannon.
    line(a, 9, 14, 4, 11, K, 5);
    line(a, 9, 14, 4, 11, s, 3);
    line(a, 4, 11, 1, 11, K, 3);
    line(a, 4, 11, 12, 11, c, 1);
    for (int i = 0; i < 3; ++i) {
        int x = 2 + i * 2;
        line(a, x, 7, x, 12, K, 3);
        line(a, x, 7, x, 11, O, 1);
        dot(a, x, 6, Y);
    }
    line(a, 2, 10, 6, 10, K, 1);
    addGlow(a, 3.2f, 8.0f, 3.6f, withAlpha(O, 140), 1.0f);

    // Right arm: pincer.
    line(a, 19, 15, 23, 15, K, 4);
    line(a, 19, 15, 23, 15, s, 2);
    circle(a, 24.0f, 13.4f, 2.4f, K);
    circle(a, 24.0f, 13.4f, 1.7f, S);
    circle(a, 24.6f, 16.8f, 2.1f, K);
    circle(a, 24.6f, 16.8f, 1.4f, c);
    dot(a, 25, 12, w);

    // Torso.
    ellipse(a, 14.0f, 15.4f, 7.0f, 8.0f, K);
    ellipse(a, 14.0f, 15.4f, 6.2f, 7.2f, D);
    ellipse(a, 14.0f, 15.0f, 5.4f, 6.3f, s);
    ellipse(a, 13.4f, 14.2f, 4.4f, 5.0f, N);
    // Chest plates.
    rect(a, 10, 12, 17, 13, K);
    rect(a, 11, 12, 16, 12, S);
    rect(a, 10, 18, 17, 19, K);
    rect(a, 11, 18, 16, 18, c);
    line(a, 14, 14, 14, 18, K, 1);
    // Core reactor.
    circle(a, 14.0f, 16.0f, 2.9f, K);
    circle(a, 14.0f, 16.0f, 2.1f, O);
    circle(a, 14.0f, 16.0f, 1.2f, Y);
    addGlow(a, 14.0f, 16.0f, 5.0f, withAlpha(O, 150), 1.0f);
    dot(a, 13, 15, W);
    // Shoulder plates.
    circle(a, 8.0f, 12.6f, 2.4f, K);
    circle(a, 8.0f, 12.6f, 1.6f, S);
    circle(a, 20.0f, 12.6f, 2.4f, K);
    circle(a, 20.0f, 12.6f, 1.6f, S);
    dot(a, 7, 12, W);
    dot(a, 19, 12, W);

    // Head with single visor.
    ellipse(a, 14.0f, 7.2f, 5.0f, 4.0f, K);
    ellipse(a, 14.0f, 7.2f, 4.2f, 3.2f, s);
    ellipse(a, 14.0f, 7.0f, 3.4f, 2.4f, D);
    rect(a, 10, 6, 18, 8, K);
    rect(a, 11, 6, 17, 6, O);
    rect(a, 12, 7, 16, 7, y);
    dot(a, 13, 6, W);
    dot(a, 16, 7, W);
    // Antenna.
    line(a, 14, 4, 14, 1, K, 3);
    line(a, 14, 4, 14, 1, S, 1);
    circle(a, 14.0f, 1.3f, 1.6f, K);
    circle(a, 14.0f, 1.3f, 1.0f, O);
    // Cables and runes.
    line(a, 9, 18, 6, 22, K, 2);
    line(a, 9, 18, 6, 22, c, 1);
    dot(a, 10, 20, O);
    dot(a, 18, 20, O);
    sparkle(a, 23, 8, withAlpha(y, 160), true);
    return a;
}

PixelArt makeCrypto() {
    PixelArt a(26, 26);
    addGlow(a, 13, 13, 13.0f, withAlpha(P, 50), 1.0f);
    // Cables / biomechanical legs.
    for (int side = 0; side < 2; ++side) {
        int dir = side == 0 ? -1 : 1;
        int sx = side == 0 ? 8 : 17;
        int pts[3][2] = {{sx, 20}, {sx + dir * 5, 22}, {sx + dir * 6, 24}};
        line(a, pts[0][0], pts[0][1], pts[1][0], pts[1][1], K, 4);
        line(a, pts[1][0], pts[1][1], pts[2][0], pts[2][1], K, 3);
        line(a, pts[0][0], pts[0][1], pts[1][0], pts[1][1], P, 2);
        line(a, pts[1][0], pts[1][1], pts[2][0], pts[2][1], m, 1);
        dot(a, pts[2][0], pts[2][1] + 1, v);
        line(a, side == 0 ? 6 : 19, 13, side == 0 ? 2 : 23, 9, K, 3);
        line(a, side == 0 ? 6 : 19, 13, side == 0 ? 2 : 23, 9, c, 1);
        dot(a, side == 0 ? 2 : 23, 9, C);
    }
    // Cocoon shell.
    ellipse(a, 13.0f, 14.0f, 7.5f, 10.0f, K);
    ellipse(a, 13.0f, 14.0f, 6.7f, 9.2f, D);
    ellipse(a, 13.0f, 14.0f, 5.9f, 8.4f, p);
    ellipse(a, 13.0f, 13.6f, 5.0f, 7.4f, m);
    ellipse(a, 12.4f, 13.0f, 3.8f, 6.0f, P);
    ellipse(a, 11.6f, 12.2f, 2.2f, 4.3f, withAlpha(v, 180), true);
    // Ribs.
    for (int i = 0; i < 4; ++i) {
        float yy = 16.0f + i * 1.8f;
        arc(a, 13.0f, yy, 5.2f - i * 0.5f, 10, 170, withAlpha(K, 170), 1, true);
    }
    line(a, 13, 17, 13, 22, K, 2);
    line(a, 13, 17, 13, 22, c, 1);
    // Inner core glow.
    ellipse(a, 13.0f, 16.0f, 2.3f, 4.0f, withAlpha(t, 90), true);
    addGlow(a, 13.0f, 16.0f, 5.5f, withAlpha(C, 110), 1.0f);
    dot(a, 12, 15, T);
    dot(a, 14, 18, t);
    // Head / eye.
    circle(a, 13.0f, 8.6f, 4.3f, K);
    circle(a, 13.0f, 8.6f, 3.5f, s);
    circle(a, 13.0f, 8.6f, 2.8f, m);
    circle(a, 13.0f, 8.6f, 2.1f, P);
    circle(a, 13.0f, 8.6f, 1.5f, t);
    ellipse(a, 13.0f, 8.6f, 0.55f, 1.5f, K);
    dot(a, 12, 7, W);
    addGlow(a, 13.0f, 8.6f, 5.0f, withAlpha(t, 120), 1.0f);
    // Rune dots.
    for (int i = 0; i < 5; ++i) {
        float ang = 0.9f + i * 1.25f;
        int x = static_cast<int>(13.0f + std::cos(ang) * 5.4f);
        int y = static_cast<int>(14.0f + std::sin(ang) * 8.0f);
        dot(a, x, y, C);
    }
    sparkle(a, 22, 5, withAlpha(t, 170), true);
    sparkle(a, 3, 17, withAlpha(M, 150), true);
    return a;
}

PixelArt makeMimic() {
    PixelArt a(20, 20);
    addGlow(a, 10, 11, 9.0f, withAlpha(C, 35), 1.0f);
    // Crystal disguise shards on top.
    tri(a, 10.0f, 0.6f, 6.0f, 7.0f, 14.0f, 7.0f, K);
    tri(a, 10.0f, 2.0f, 7.2f, 6.6f, 12.8f, 6.6f, C);
    tri(a, 10.0f, 2.0f, 8.3f, 6.4f, 10.0f, 6.4f, t);
    tri(a, 4.4f, 4.0f, 1.4f, 10.0f, 6.4f, 10.0f, K);
    tri(a, 4.6f, 5.2f, 2.6f, 9.6f, 5.6f, 9.6f, t);
    tri(a, 15.6f, 4.0f, 18.6f, 10.0f, 13.6f, 10.0f, K);
    tri(a, 15.4f, 5.2f, 17.4f, 9.6f, 14.4f, 9.6f, c);
    dot(a, 10, 4, W);
    sparkle(a, 4, 2, T);
    sparkle(a, 16, 2, withAlpha(T, 180), true);
    // Monster body / gaping maw.
    ellipse(a, 10.0f, 12.4f, 7.6f, 6.2f, K);
    ellipse(a, 10.0f, 12.4f, 6.8f, 5.4f, p);
    ellipse(a, 10.0f, 12.8f, 5.8f, 4.4f, r);
    ellipse(a, 10.0f, 12.8f, 4.9f, 3.5f, K);
    ellipse(a, 10.0f, 13.0f, 3.6f, 2.2f, R);
    ellipse(a, 10.0f, 13.2f, 2.0f, 1.2f, r);
    // Teeth.
    for (int i = 0; i < 5; ++i) {
        float x = 5.6f + i * 1.9f;
        tri(a, x, 10.4f, x + 1.4f, 10.4f, x + 0.7f, 12.6f, w);
    }
    for (int i = 0; i < 4; ++i) {
        float x = 6.6f + i * 1.9f;
        tri(a, x, 15.8f, x + 1.4f, 15.8f, x + 0.7f, 13.6f, t);
    }
    // Eyes.
    for (int side = 0; side < 2; ++side) {
        float ex = side == 0 ? 5.4f : 14.6f;
        circle(a, ex, 8.6f, 2.1f, K);
        circle(a, ex, 8.6f, 1.4f, m);
        circle(a, ex, 8.6f, 0.8f, M);
        dot(a, static_cast<int>(ex) - 1, 8, W);
    }
    // Side feelers.
    line(a, 3, 13, 0, 16, K, 2);
    line(a, 3, 13, 0, 16, m, 1);
    line(a, 17, 13, 20, 16, K, 2);
    line(a, 17, 13, 20, 16, m, 1);
    return a;
}

PixelArt makeWeaver() {
    PixelArt a(24, 24);
    addGlow(a, 12, 12, 12.0f, withAlpha(P, 55), 1.0f);
    // Reality "hands".
    int hands[4][4] = {{7, 7, 2, 3}, {17, 7, 22, 3}, {7, 17, 2, 21}, {17, 17, 22, 21}};
    for (int i = 0; i < 4; ++i) {
        int x0 = hands[i][0], y0 = hands[i][1], x1 = hands[i][2], y1 = hands[i][3];
        line(a, x0, y0, x1, y1, K, 4);
        line(a, x0, y0, x1, y1, P, 2);
        line(a, x0 + 1, y0 + 1, x1, y1, v, 1);
        int dx = (x1 > x0) ? 3 : -3;
        int dy = (y1 > y0) ? 3 : -3;
        line(a, x1, y1, x1 + dx, y1, K, 2);
        line(a, x1, y1, x1 + dx, y1, M, 1);
        dot(a, x1 + dx, y1, W);
        dot(a, x1, y1 + dy, M);
    }
    // Portal rings.
    circle(a, 12.0f, 12.0f, 9.2f, K);
    circle(a, 12.0f, 12.0f, 8.4f, P);
    circle(a, 12.0f, 12.0f, 7.4f, p);
    arc(a, 12.0f, 12.0f, 8.4f, 10, 80, v, 2);
    arc(a, 12.0f, 12.0f, 8.4f, 100, 170, M, 2);
    arc(a, 12.0f, 12.0f, 8.4f, 190, 260, v, 2);
    arc(a, 12.0f, 12.0f, 8.4f, 280, 350, C, 2);
    circle(a, 12.0f, 12.0f, 6.4f, K);
    circle(a, 12.0f, 12.0f, 5.6f, N);
    circle(a, 12.0f, 12.0f, 4.5f, p);
    circle(a, 12.0f, 12.0f, 3.3f, K);
    circle(a, 12.0f, 12.0f, 2.7f, m);
    circle(a, 12.0f, 12.0f, 1.9f, t);
    circle(a, 12.0f, 12.0f, 1.1f, C);
    ellipse(a, 12.0f, 12.0f, 0.45f, 1.35f, K);
    dot(a, 11, 11, W);
    // Rune specks.
    dot(a, 12, 2, C);
    dot(a, 2, 12, C);
    dot(a, 22, 12, C);
    dot(a, 12, 22, C);
    sparkle(a, 5, 5, withAlpha(T, 160), true);
    sparkle(a, 19, 19, withAlpha(T, 160), true);
    return a;
}

PixelArt makeMaw() {
    PixelArt a(30, 30);
    addGlow(a, 15, 15, 14.5f, withAlpha(R, 55), 1.0f);
    // Spines around the body.
    for (int i = 0; i < 12; ++i) {
        float ang = i * 0.5236f + 0.26f;
        float bx = 15.0f + std::cos(ang) * 12.0f;
        float by = 15.0f + std::sin(ang) * 10.2f;
        float tx = 15.0f + std::cos(ang) * 15.0f;
        float ty = 15.0f + std::sin(ang) * 13.0f;
        float px = -std::sin(ang) * 2.2f;
        float py = std::cos(ang) * 1.8f;
        tri(a, bx + px, by + py * 0.8f, tx, ty, bx - px, by - py * 0.8f, K);
        tri(a, bx + px * 0.5f, by + py * 0.4f, (tx + bx) * 0.5f, (ty + by) * 0.5f, bx - px * 0.5f,
            by - py * 0.4f, r);
    }
    // Body.
    ellipse(a, 15.0f, 15.2f, 13.2f, 11.2f, K);
    ellipse(a, 15.0f, 15.2f, 12.4f, 10.4f, r);
    ellipse(a, 15.0f, 15.0f, 11.6f, 9.6f, p);
    ellipse(a, 15.0f, 14.8f, 10.9f, 8.9f, r);
    // Segmented skin markings.
    for (int i = 0; i < 6; ++i) {
        arc(a, 15.0f, 22.0f + i * 1.1f, 9.5f - i * 0.5f, 200, 340, withAlpha(M, 85), 1, true);
        arc(a, 15.0f, 8.0f - i * 1.0f, 9.5f - i * 0.5f, 20, 160, withAlpha(P, 90), 1, true);
    }
    // Maw rings.
    circle(a, 15.0f, 14.6f, 10.4f, K);
    circle(a, 15.0f, 14.6f, 9.6f, R);
    circle(a, 15.0f, 14.6f, 8.6f, r);
    circle(a, 15.0f, 14.6f, 7.2f, K);
    circle(a, 15.0f, 14.6f, 6.2f, r);
    // Throat.
    circle(a, 15.0f, 14.6f, 4.8f, K);
    circle(a, 15.0f, 14.6f, 3.8f, p);
    circle(a, 15.0f, 14.6f, 2.7f, r);
    circle(a, 15.0f, 14.6f, 1.5f, R);
    addGlow(a, 15.0f, 14.6f, 4.8f, withAlpha(R, 170), 1.0f);
    dot(a, 14, 13, Y);
    dot(a, 15, 14, Y);
    // Teeth: outer ring pointing inward, inner ring pointing inward.
    auto tooth = [&](float ang, float baseR, float tipR, float halfWidth, Color col, Color tip) {
        float ux = std::cos(ang), uy = std::sin(ang);
        float px = -uy, py = ux;
        float bx = 15.0f + ux * baseR, by = 14.6f + uy * baseR;
        float txx = 15.0f + ux * tipR, tyy = 14.6f + uy * tipR;
        tri(a, bx + px * halfWidth, by + py * halfWidth, txx, tyy, bx - px * halfWidth, by - py * halfWidth, K);
        tri(a, bx + ux * 0.2f + px * (halfWidth - 0.7f), by + uy * 0.2f + py * (halfWidth - 0.7f), txx + ux * 0.5f,
            tyy + uy * 0.5f, bx + ux * 0.2f - px * (halfWidth - 0.7f), by + uy * 0.2f - py * (halfWidth - 0.7f), col);
        dot(a, static_cast<int>(txx), static_cast<int>(tyy), tip);
    };
    for (int i = 0; i < 16; ++i) {
        float ang = i * (6.28318f / 16.0f) + 0.2f;
        tooth(ang, 9.6f, 6.6f, 1.55f, w, T);
    }
    for (int i = 0; i < 12; ++i) {
        float ang = i * (6.28318f / 12.0f) + 0.52f;
        tooth(ang, 6.2f, 3.6f, 1.15f, t, T);
    }
    // Slime highlights.
    sparkle(a, 6, 9, withAlpha(t, 140), true);
    sparkle(a, 23, 20, withAlpha(M, 140), true);
    return a;
}

// Абиссальный Червь — the colossus of the dead plain, 128×128 drawn at 2× so
// its footprint covers 8×8 tiles. Redrawn after the design sheet's art plate
// 05: dark plated armour with pale teal rims, a beaded glowing spine, frilled
// anchor fins, hanging drips and a black ring maw with dark teardrop teeth.
// The body undulates along a bowed spine (as in the art plate) instead of
// standing straight, and every hanging strand is mirrored left–right.
PixelArt makeAbyssMaw() {
    PixelArt a(128, 128);
    const float cx = 64.0f;
    const float my = 90.0f;   // ring-maw centre, near the bottom of the frame
    const float topY = 8.0f;  // tail tip
    const float bodyH = 62.0f;
    auto jit = [](int seed) {
        float v = std::sin(static_cast<float>(seed) * 12.9898f) * 43758.5453f;
        return v - std::floor(v);
    };
    // The spine bows sideways through the mid-body and straightens toward the
    // maw: the worm reads as undulating, not as a straight stick.
    auto spineX = [&](float y) {
        const float t = clampF((y - topY) / bodyH, 0.0f, 1.0f);
        return cx + 12.0f * std::sin(t * 3.14159f);
    };
    addGlow(a, static_cast<int>(cx), static_cast<int>(my), 56.0f, withAlpha(c, 46), 1.0f);

    // Central mass: overlapping blobs following the bowed spine.
    for (int k = 0; k < 9; ++k) {
        const float y = topY + 5.0f + static_cast<float>(k) * 6.2f;
        const float frac = clampF((y - topY) / bodyH, 0.0f, 1.0f);
        const float sx = spineX(y);
        ellipse(a, sx, y, 12.0f + 6.0f * frac, 7.5f, K);
        ellipse(a, sx, y + 1.0f, 9.5f + 4.5f * frac, 5.5f, B);
    }

    // Armoured plate rows from the tail to the maw: mirrored V-shaped petals
    // with pale teal rims, beaded spine dots and equal drips on both flanks.
    for (int i = 0; i < 8; ++i) {
        const float frac = static_cast<float>(i) / 7.0f;
        const float y = 13.0f + frac * 52.0f;
        const float sx = spineX(y);
        const float spread = 16.0f + frac * 26.0f;
        const float drop = 8.0f + frac * 9.0f;
        for (int side = -1; side <= 1; side += 2) {
            const float tipx = sx + side * spread;
            const float tipy = y + drop;
            tri(a, sx, y - 7.0f, tipx, tipy, sx, y + 9.0f, K);
            tri(a, sx + side * 2.0f, y - 2.0f, sx + side * spread * 0.72f, y + drop * 0.62f,
                sx + side * 2.0f, y + 5.0f, D);
            tri(a, sx + side * 2.0f, y + 1.0f, sx + side * spread * 0.5f, y + drop * 0.42f,
                sx + side * 2.0f, y + 4.0f, N);
            line(a, static_cast<int>(sx + side * 3.0f), static_cast<int>(y + 6.0f),
                 static_cast<int>(tipx - side * 2.0f), static_cast<int>(tipy - 1.0f), withAlpha(c, 190), 1, true);
            if (i >= 2) {
                // Mirrored drip strands: same length both sides, droplet tip.
                const int dx = static_cast<int>(tipx - side * 3.0f);
                const int dy0 = static_cast<int>(tipy + 2.0f);
                const int len = 5 + static_cast<int>(jit(i * 13) * 9.0f);
                for (int k = 0; k < len; ++k)
                    dot(a, dx, dy0 + k, withAlpha(c, std::max(30, 170 - k * 130 / std::max(1, len))), true);
                dot(a, dx, dy0 + len, withAlpha(t, 160), true);
            }
        }
        addGlow(a, static_cast<int>(sx), static_cast<int>(y), 5.5f, withAlpha(C, 105), 1.0f);
        dot(a, static_cast<int>(sx), static_cast<int>(y), t);
        dot(a, static_cast<int>(sx), static_cast<int>(y) - 1, withAlpha(T, 190), true);
    }

    // Frilled anchor fins flaring out at the mid-body, anchored to the spine.
    for (int level = 0; level < 3; ++level) {
        const float fy = 30.0f + level * 15.0f;
        const float sx = spineX(fy);
        for (int side = -1; side <= 1; side += 2) {
            const float tipx = sx + side * (34.0f + level * 6.0f);
            const float tipy = fy + 16.0f + level * 4.0f;
            tri(a, sx + side * 8.0f, fy, tipx, tipy, sx + side * 8.0f, fy + 10.0f, K);
            tri(a, sx + side * 10.0f, fy + 2.0f, sx + side * (26.0f + level * 5.0f), tipy - 4.0f,
                sx + side * 10.0f, fy + 8.0f, B);
            line(a, static_cast<int>(sx + side * 9.0f), static_cast<int>(fy + 9.0f),
                 static_cast<int>(tipx - side * 2.0f), static_cast<int>(tipy - 1.0f), withAlpha(C, 150), 1, true);
        }
    }

    // Tritium cracks crawling across the armour, mirrored around the spine.
    auto crack = [&](int x0, int y0, int seed) {
        int x = x0, y = y0;
        for (int k = 0; k < 6; ++k) {
            const int nx = x + (jit(seed + k) > 0.5f ? 3 : -3);
            const int ny = y + 4 + static_cast<int>(jit(seed * 3 + k) * 3.0f);
            line(a, x, y, nx, ny, withAlpha(C, 170), 1, true);
            x = nx;
            y = ny;
        }
        dot(a, x, y, withAlpha(T, 200), true);
    };
    {
        const int mx = static_cast<int>(spineX(36.0f));
        crack(mx - 15, 30, 5);
        crack(mx + 15, 30, 5);
    }

    // Ring maw: dark rim, black throat, long dark teardrop teeth with pale tips.
    circle(a, cx, my, 27.0f, K);
    circle(a, cx, my, 25.0f, D);
    circle(a, cx, my, 23.5f, withAlpha(C, 130), true);
    circle(a, cx, my, 22.5f, B);
    circle(a, cx, my, 12.0f, K);
    circle(a, cx, my, 8.5f, withAlpha(N, 90), true);
    addGlow(a, static_cast<int>(cx), static_cast<int>(my), 11.0f, withAlpha(c, 80), 1.0f);
    auto toothDark = [&](float ang, float baseR, float tipR, float halfWidth) {
        const float ux = std::cos(ang), uy = std::sin(ang);
        const float px = -uy, py = ux;
        const float bx = cx + ux * baseR, by = my + uy * baseR;
        const float txx = cx + ux * tipR, tyy = my + uy * tipR;
        tri(a, bx + px * halfWidth, by + py * halfWidth, txx, tyy, bx - px * halfWidth, by - py * halfWidth, K);
        tri(a, bx + ux * 1.0f + px * (halfWidth - 1.6f), by + uy * 1.0f + py * (halfWidth - 1.6f),
            txx + ux * 1.2f, tyy + uy * 1.2f, bx + ux * 1.0f - px * (halfWidth - 1.6f),
            by + uy * 1.0f - py * (halfWidth - 1.6f), D);
        tri(a, bx + ux * 1.0f + px * (halfWidth - 2.6f), by + uy * 1.0f + py * (halfWidth - 2.6f),
            txx + ux * 1.0f, tyy + uy * 1.0f, bx + ux * 1.0f - px * (halfWidth - 2.6f),
            by + uy * 1.0f - py * (halfWidth - 2.6f), N);
        dot(a, static_cast<int>(txx), static_cast<int>(tyy), withAlpha(T, 215), true);
    };
    for (int i = 0; i < 18; ++i) {
        const float ang = static_cast<float>(i) * (6.28318f / 18.0f) + 0.17f;
        toothDark(ang, 23.0f, 13.0f, 2.6f);
    }

    // Whiskers trailing from the maw rim, hanging down in mirrored pairs —
    // three per side with the same curls and glowing tips.
    for (int i = 0; i < 6; ++i) {
        const int side = i < 3 ? 1 : -1;
        const int k = i % 3;
        const float spreadA = 0.35f + static_cast<float>(k) * 0.5f;
        float wx = cx + side * std::sin(spreadA) * 24.0f;
        float wy = my + std::cos(spreadA) * 22.0f + 7.0f;
        float dxw = side * std::sin(spreadA) * 1.4f;
        float dyw = 2.3f;
        for (int seg = 0; seg < 5; ++seg) {
            const int nx = static_cast<int>(wx + dxw * 4.0f);
            const int ny = static_cast<int>(wy + dyw * 4.0f);
            line(a, static_cast<int>(wx), static_cast<int>(wy), nx, ny, withAlpha(N, 150), 1, true);
            wx += dxw * 4.0f;
            wy += dyw * 4.0f;
            dxw += side * (jit(k * 9 + seg) - 0.5f) * 1.2f;
        }
        dot(a, static_cast<int>(wx), static_cast<int>(wy), withAlpha(T, 200), true);
        addGlow(a, static_cast<int>(wx), static_cast<int>(wy), 3.0f, withAlpha(C, 110), 1.0f);
    }
    return a;
}

PixelArt makeDrone() {
    PixelArt a(18, 18);
    addGlow(a, 9, 9, 9.0f, withAlpha(O, 40), 1.0f);
    tri(a, 3.2f, 8.0f, 0.8f, 5.2f, 3.2f, 11.8f, K);
    tri(a, 3.4f, 8.2f, 1.6f, 6.4f, 3.4f, 11.0f, s);
    tri(a, 14.8f, 8.0f, 17.2f, 5.2f, 14.8f, 11.8f, K);
    tri(a, 14.6f, 8.2f, 16.4f, 6.4f, 14.6f, 11.0f, s);
    line(a, 9, 3, 9, 6, K, 2);
    line(a, 9, 3, 9, 6, c, 1);
    dot(a, 9, 2, y);
    circle(a, 9.0f, 9.3f, 5.7f, K);
    circle(a, 9.0f, 9.3f, 4.9f, s);
    circle(a, 9.0f, 9.3f, 4.1f, D);
    ellipse(a, 7.4f, 7.4f, 2.2f, 1.2f, withAlpha(S, 150), true);
    circle(a, 9.0f, 9.3f, 2.6f, K);
    circle(a, 9.0f, 9.3f, 1.9f, O);
    circle(a, 9.0f, 9.3f, 1.1f, Y);
    dot(a, 8, 8, K);
    rect(a, 7, 13, 10, 14, K);
    rect(a, 8, 13, 9, 13, c);
    dot(a, 6, 12, S);
    dot(a, 12, 12, S);
    return a;
}

// ---------------------------------------------------------------------------
// Objects
// ---------------------------------------------------------------------------

PixelArt makeTritium() {
    PixelArt a(16, 16);
    addGlow(a, 8, 9, 7.8f, withAlpha(C, 70), 1.0f);
    ellipse(a, 8.0f, 14.0f, 5.6f, 1.6f, K);
    // Left shard.
    tri(a, 4.2f, 5.2f, 1.4f, 13.6f, 6.0f, 13.6f, K);
    tri(a, 4.3f, 6.6f, 2.4f, 13.2f, 5.4f, 13.2f, c);
    tri(a, 4.3f, 6.8f, 2.7f, 12.8f, 4.4f, 12.8f, t);
    // Right shard.
    tri(a, 11.8f, 5.6f, 10.2f, 13.6f, 14.8f, 13.6f, K);
    tri(a, 11.8f, 7.0f, 10.8f, 13.2f, 13.8f, 13.2f, c);
    tri(a, 11.8f, 7.2f, 11.0f, 12.8f, 12.8f, 12.8f, t);
    // Center shard.
    tri(a, 8.0f, 1.2f, 4.2f, 14.0f, 11.8f, 14.0f, K);
    tri(a, 8.0f, 2.8f, 5.6f, 13.4f, 10.4f, 13.4f, C);
    tri(a, 8.0f, 2.8f, 5.6f, 13.4f, 8.0f, 13.4f, t);
    tri(a, 8.0f, 2.8f, 8.0f, 13.4f, 10.4f, 13.4f, c);
    line(a, 8, 4, 8, 11, withAlpha(T, 220), 1, true);
    put(a, 8, 3, W, true);
    put(a, 8, 4, T, true);
    dot(a, 6, 10, T);
    sparkle(a, 13, 3, T);
    sparkle(a, 2, 9, withAlpha(t, 180), true);
    put(a, 8, 14, C);
    return a;
}

PixelArt makeRepair() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 7.4f, withAlpha(G, 35), 1.0f);
    // Case.
    rect(a, 2, 3, 13, 14, K);
    rect(a, 2, 3, 3, 14, K);
    rect(a, 12, 3, 13, 14, K);
    rect(a, 3, 4, 12, 13, D);
    rect(a, 3, 4, 12, 4, s);
    rect(a, 3, 4, 3, 13, c);
    rect(a, 12, 4, 12, 13, N);
    rect(a, 3, 13, 12, 13, K);
    // Handle.
    line(a, 5, 3, 5, 1, K, 2);
    line(a, 9, 3, 9, 1, K, 2);
    line(a, 5, 1, 9, 1, K, 2);
    // Green cross.
    rect(a, 7, 5, 8, 12, K);
    rect(a, 5, 7, 10, 10, K);
    rect(a, 7, 6, 8, 11, G);
    rect(a, 6, 8, 9, 9, G);
    rect(a, 7, 6, 7, 7, l);
    rect(a, 6, 8, 6, 8, l);
    dot(a, 10, 11, G);
    return a;
}

PixelArt makeCell() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 6.8f, withAlpha(y, 40), 1.0f);
    rect(a, 5, 1, 10, 2, K);
    rect(a, 6, 1, 9, 1, S);
    rect(a, 3, 3, 12, 14, K);
    rect(a, 4, 4, 11, 13, D);
    rect(a, 4, 4, 11, 4, s);
    rect(a, 4, 4, 4, 13, c);
    rect(a, 11, 4, 11, 13, N);
    // Lightning.
    line(a, 9, 5, 7, 8, K, 3);
    line(a, 7, 8, 10, 8, K, 3);
    line(a, 10, 8, 8, 12, K, 3);
    line(a, 9, 5, 7, 8, Y, 1);
    line(a, 7, 8, 10, 8, Y, 1);
    line(a, 10, 8, 8, 12, Y, 1);
    dot(a, 9, 5, W);
    dot(a, 6, 12, C);
    return a;
}

PixelArt makeAntidote() {
    PixelArt a(16, 16);
    addGlow(a, 8, 9, 7.0f, withAlpha(G, 45), 1.0f);
    // Cork and neck.
    rect(a, 6, 1, 9, 2, K);
    rect(a, 7, 1, 8, 1, y);
    rect(a, 6, 3, 9, 5, K);
    rect(a, 7, 3, 8, 5, S);
    // Flask body.
    tri(a, 8.0f, 5.0f, 2.4f, 13.2f, 13.6f, 13.2f, K);
    ellipse(a, 8.0f, 12.4f, 5.6f, 2.6f, K);
    tri(a, 8.0f, 6.6f, 4.0f, 12.8f, 12.0f, 12.8f, D);
    ellipse(a, 8.0f, 12.2f, 4.8f, 2.0f, G);
    tri(a, 8.0f, 9.6f, 5.4f, 12.6f, 10.6f, 12.6f, G);
    rect(a, 5, 12, 10, 13, G);
    rect(a, 5, 10, 5, 12, l);
    rect(a, 4, 11, 4, 11, N);
    ellipse(a, 8.0f, 13.0f, 3.8f, 1.0f, withAlpha(D, 150), true);
    // Bubbles.
    dot(a, 7, 11, l);
    dot(a, 10, 12, T);
    dot(a, 9, 9, withAlpha(l, 200), true);
    // Glass highlight.
    line(a, 5, 8, 4, 11, withAlpha(W, 170), 1, true);
    return a;
}

PixelArt makeOxygen() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 7.4f, withAlpha(t, 45), 1.0f);
    // Valve and neck.
    rect(a, 6, 1, 9, 2, K);
    rect(a, 7, 1, 8, 1, S);
    rect(a, 6, 3, 9, 3, s);
    // Cylinder body.
    rect(a, 4, 4, 11, 14, K);
    rect(a, 5, 5, 10, 13, N);
    rect(a, 5, 6, 10, 12, c);
    rect(a, 5, 6, 10, 8, C);
    rect(a, 5, 6, 5, 12, t);
    rect(a, 10, 7, 10, 12, c);
    rect(a, 4, 14, 11, 14, K);
    // Metal collar and valve wheel.
    rect(a, 4, 9, 11, 9, S);
    rect(a, 4, 9, 4, 9, N);
    dot(a, 9, 9, w);
    line(a, 11, 9, 13, 7, K, 2);
    line(a, 11, 9, 13, 7, S, 1);
    dot(a, 13, 6, T);
    // Small oxygen ring on the tank.
    circle(a, 8.0f, 11.2f, 2.0f, K);
    circle(a, 8.0f, 11.2f, 1.3f, T);
    circle(a, 8.0f, 11.2f, 0.6f, c);
    // Escaping bubbles.
    dot(a, 2, 5, withAlpha(T, 210), true);
    dot(a, 2, 3, withAlpha(t, 170), true);
    dot(a, 13, 3, withAlpha(T, 180), true);
    return a;
}

PixelArt makeAirPocket() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 8.0f, withAlpha(T, 40), 1.0f);
    // Vent mouth at the bottom.
    ellipse(a, 8.0f, 14.2f, 5.2f, 1.8f, K);
    ellipse(a, 8.0f, 13.8f, 4.3f, 1.3f, N);
    ellipse(a, 8.0f, 13.5f, 2.8f, 0.8f, c);
    // Main air bubble.
    circle(a, 8.0f, 8.2f, 4.7f, K);
    circle(a, 8.0f, 8.2f, 3.9f, withAlpha(c, 235), true);
    circle(a, 8.0f, 8.2f, 3.0f, withAlpha(C, 155), true);
    arc(a, 8.0f, 8.2f, 2.9f, 195, 265, withAlpha(T, 220), 1, true);
    dot(a, 6, 6, W);
    dot(a, 5, 7, withAlpha(W, 180), true);
    // Smaller bubbles leaving the pocket.
    circle(a, 12.6f, 4.2f, 1.7f, K);
    circle(a, 12.6f, 4.2f, 1.0f, withAlpha(C, 210), true);
    dot(a, 12, 3, T);
    circle(a, 3.2f, 5.4f, 1.2f, K);
    circle(a, 3.2f, 5.4f, 0.6f, withAlpha(t, 210), true);
    dot(a, 9, 2, withAlpha(T, 170), true);
    dot(a, 8, 1, withAlpha(T, 110), true);
    return a;
}

PixelArt makeArtifact() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 8.0f, withAlpha(y, 55), 1.0f);
    // Halo ring fragments.
    arc(a, 8.0f, 8.0f, 7.2f, 20, 100, withAlpha(y, 170), 1, true);
    arc(a, 8.0f, 8.0f, 7.2f, 200, 280, withAlpha(y, 170), 1, true);
    // Diamond gem.
    diamond(a, 8.0f, 8.2f, 6.6f, 7.2f, K);
    diamond(a, 8.0f, 8.2f, 5.6f, 6.2f, O);
    diamond(a, 8.0f, 7.8f, 4.5f, 5.2f, y);
    diamond(a, 8.0f, 7.4f, 3.2f, 4.0f, Y);
    tri(a, 8.0f, 3.8f, 5.6f, 7.6f, 8.0f, 7.6f, w);
    tri(a, 8.0f, 7.6f, 5.6f, 7.6f, 8.0f, 11.8f, withAlpha(O, 180), true);
    line(a, 8, 4, 8, 12, withAlpha(K, 80), 1, true);
    line(a, 4, 8, 12, 8, withAlpha(K, 80), 1, true);
    dot(a, 7, 6, W);
    // Floating shards.
    sparkle(a, 2, 3, y);
    sparkle(a, 14, 12, y);
    put(a, 13, 3, C);
    put(a, 3, 13, C);
    return a;
}

PixelArt makeTerminal() {
    PixelArt a(16, 16);
    addGlow(a, 8, 7, 8.0f, withAlpha(C, 45), 1.0f);
    // Pedestal.
    rect(a, 4, 13, 11, 15, K);
    rect(a, 5, 13, 10, 14, s);
    rect(a, 5, 15, 10, 15, K);
    rect(a, 6, 15, 9, 15, D);
    // Screen body.
    rect(a, 2, 1, 13, 12, K);
    rect(a, 3, 2, 12, 11, s);
    rect(a, 3, 2, 12, 2, S);
    rect(a, 3, 2, 3, 11, c);
    rect(a, 12, 2, 12, 11, D);
    rect(a, 4, 3, 11, 10, K);
    rect(a, 5, 4, 10, 9, D);
    rect(a, 5, 4, 10, 4, withAlpha(C, 110), true);
    // Runes on screen.
    line(a, 6, 5, 8, 5, C, 1);
    line(a, 9, 5, 10, 6, t, 1);
    line(a, 6, 7, 7, 7, t, 1);
    line(a, 8, 7, 9, 8, C, 1);
    line(a, 6, 8, 6, 9, G, 1);
    dot(a, 10, 8, y);
    // Glow sweep line.
    line(a, 5, 6, 10, 6, withAlpha(C, 90), 1, true);
    // Buttons.
    dot(a, 10, 12, O);
    dot(a, 11, 12, G);
    dot(a, 5, 12, R);
    return a;
}

PixelArt makeExit() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 8.0f, withAlpha(C, 60), 1.0f);
    circle(a, 8.0f, 8.0f, 7.4f, K);
    circle(a, 8.0f, 8.0f, 6.7f, D);
    circle(a, 8.0f, 8.0f, 6.0f, p);
    circle(a, 8.0f, 8.0f, 5.2f, N);
    // Swirl.
    for (float u = 0.0f; u < 1.0f; u += 0.025f) {
        float ang = u * 3.9f * 6.28318f;
        float rad = 0.6f + u * 5.2f;
        int x = static_cast<int>(std::floor(8.0f + std::cos(ang) * rad));
        int y = static_cast<int>(std::floor(8.0f + std::sin(ang) * rad));
        put(a, x, y, u > 0.7f ? C : (u > 0.38f ? t : (u > 0.2f ? P : C)));
        if (static_cast<int>(u * 100) % 5 == 0) dot(a, x + 1, y, withAlpha(t, 170), true);
    }
    circle(a, 8.0f, 8.0f, 1.3f, K);
    circle(a, 8.0f, 8.0f, 0.8f, T);
    // Ring accents.
    arc(a, 8.0f, 8.0f, 7.0f, 20, 70, C, 1);
    arc(a, 8.0f, 8.0f, 7.0f, 110, 160, t, 1);
    arc(a, 8.0f, 8.0f, 7.0f, 200, 250, C, 1);
    arc(a, 8.0f, 8.0f, 7.0f, 290, 340, M, 1);
    sparkle(a, 2, 2, T);
    sparkle(a, 13, 12, T);
    return a;
}

PixelArt makeCore() {
    PixelArt a(16, 16);
    addGlow(a, 8, 8, 8.0f, withAlpha(C, 100), 1.0f);
    // Radiating shards.
    for (int i = 0; i < 8; ++i) {
        float ang = i * 0.785398f + 0.392699f;
        float r0 = 4.8f, r1 = 7.6f;
        float x0 = 8.0f + std::cos(ang) * r0, y0 = 8.0f + std::sin(ang) * r0;
        float x1 = 8.0f + std::cos(ang) * r1, y1 = 8.0f + std::sin(ang) * r1;
        line(a, static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1), static_cast<int>(y1), K, 3);
        line(a, static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1), static_cast<int>(y1), C, 1);
        dot(a, static_cast<int>(x1), static_cast<int>(y1), T);
    }
    // Heart crystal.
    diamond(a, 8.0f, 8.0f, 5.8f, 6.4f, K);
    diamond(a, 8.0f, 8.0f, 4.9f, 5.5f, c);
    diamond(a, 8.0f, 7.8f, 4.0f, 4.6f, C);
    diamond(a, 8.0f, 7.5f, 2.9f, 3.5f, t);
    diamond(a, 8.0f, 7.2f, 1.7f, 2.2f, T);
    circle(a, 8.0f, 8.0f, 0.9f, W);
    // Inner red/amber anomaly glint.
    dot(a, 9, 9, R);
    dot(a, 7, 7, W);
    line(a, 6, 6, 7, 5, W, 1);
    // Ring.
    arc(a, 8.0f, 8.0f, 7.2f, 0, 360, withAlpha(C, 90), 1, true);
    return a;
}

// ---------------------------------------------------------------------------
// Shuttles (48 x 28)
// ---------------------------------------------------------------------------

void shipCommonGlow(PixelArt& a, float cx, float cy, float r, Color col) {
    addGlow(a, cx, cy, r, col, 1.0f);
}

PixelArt makeShipBath() {
    PixelArt a(48, 28);
    shipCommonGlow(a, 24, 14, 17.0f, withAlpha(C, 34));
    // Side pods.
    for (int side = 0; side < 2; ++side) {
        float px = side == 0 ? 8.0f : 40.0f;
        ellipse(a, px, 17.0f, 4.2f, 6.2f, K);
        ellipse(a, px, 17.0f, 3.3f, 5.2f, s);
        ellipse(a, px, 16.4f, 2.2f, 4.0f, D);
        rect(a, static_cast<int>(px) - 2, 22, static_cast<int>(px) + 2, 25, K);
        rect(a, static_cast<int>(px) - 1, 22, static_cast<int>(px) + 1, 24, withAlpha(C, 180), true);
        dot(a, static_cast<int>(px), 26, T);
        line(a, static_cast<int>(px), 11, side == 0 ? 15 : 33, 14, K, 3);
        line(a, static_cast<int>(px), 11, side == 0 ? 15 : 33, 14, c, 1);
    }
    // Antenna.
    line(a, 24, 1, 24, 5, K, 3);
    line(a, 24, 1, 24, 5, c, 1);
    circle(a, 24.0f, 1.8f, 1.8f, K);
    circle(a, 24.0f, 1.8f, 1.1f, y);
    // Main sphere.
    circle(a, 24.0f, 14.5f, 11.6f, K);
    circle(a, 24.0f, 14.5f, 10.8f, s);
    circle(a, 24.0f, 15.0f, 9.9f, D);
    circle(a, 24.0f, 15.0f, 8.8f, N);
    ellipse(a, 20.0f, 10.0f, 5.6f, 2.8f, withAlpha(S, 110), true);
    // Top hatch.
    ellipse(a, 24.0f, 5.3f, 6.5f, 2.3f, K);
    ellipse(a, 24.0f, 5.0f, 5.5f, 1.5f, S);
    rect(a, 21, 3, 27, 4, K);
    rect(a, 22, 3, 26, 3, w);
    dot(a, 24, 2, y);
    // Rivets.
    for (int i = 0; i < 10; ++i) {
        float ang = i * 0.6283f;
        int x = static_cast<int>(std::floor(24.0f + std::cos(ang) * 10.2f));
        int y = static_cast<int>(std::floor(14.5f + std::sin(ang) * 10.2f));
        dot(a, x, y, S);
    }
    // Illuminated porthole.
    circle(a, 24.0f, 15.0f, 6.3f, K);
    circle(a, 24.0f, 15.0f, 5.6f, c);
    circle(a, 24.0f, 15.0f, 4.8f, C);
    circle(a, 23.2f, 14.2f, 3.6f, t);
    circle(a, 22.6f, 13.6f, 2.4f, T);
    ellipse(a, 26.4f, 17.4f, 2.8f, 2.1f, withAlpha(D, 140), true);
    circle(a, 21.4f, 12.4f, 1.2f, W);
    dot(a, 26, 11, W);
    for (int i = 0; i < 8; ++i) {
        float ang = i * 0.785398f + 0.392699f;
        dot(a, static_cast<int>(24.0f + std::cos(ang) * 6.0f), static_cast<int>(15.0f + std::sin(ang) * 6.0f), S);
    }
    // Manipulators.
    line(a, 18, 23, 15, 26, K, 3);
    line(a, 18, 23, 15, 26, S, 1);
    line(a, 15, 26, 12, 24, K, 3);
    line(a, 15, 26, 12, 24, c, 1);
    dot(a, 12, 24, T);
    line(a, 30, 23, 33, 26, K, 3);
    line(a, 30, 23, 33, 26, S, 1);
    line(a, 33, 26, 36, 24, K, 3);
    line(a, 33, 26, 36, 24, c, 1);
    dot(a, 36, 24, T);
    // Skids and warning lights.
    line(a, 19, 26, 29, 26, K, 2);
    line(a, 20, 26, 28, 26, S, 1);
    rect(a, 16, 12, 17, 13, C);
    rect(a, 30, 12, 31, 13, C);
    rect(a, 15, 20, 16, 21, y);
    rect(a, 31, 20, 32, 21, y);
    return a;
}

PixelArt makeShipDragonfly() {
    PixelArt a(48, 28);
    shipCommonGlow(a, 24, 14, 18.0f, withAlpha(C, 30));
    // Tail fins.
    tri(a, 13.0f, 14.0f, 2.0f, 6.0f, 6.0f, 14.0f, K);
    tri(a, 13.0f, 14.0f, 2.0f, 22.0f, 6.0f, 14.0f, K);
    tri(a, 12.0f, 14.0f, 4.0f, 8.4f, 7.0f, 14.0f, s);
    tri(a, 12.0f, 14.0f, 4.0f, 19.6f, 7.0f, 14.0f, D);
    line(a, 5, 9, 9, 14, C, 1);
    line(a, 5, 19, 9, 14, C, 1);
    // Long central body.
    ellipse(a, 25.0f, 14.0f, 16.0f, 4.1f, K);
    ellipse(a, 25.0f, 14.0f, 15.0f, 3.3f, s);
    ellipse(a, 25.0f, 13.7f, 14.0f, 2.5f, D);
    ellipse(a, 26.0f, 13.2f, 10.0f, 1.2f, withAlpha(c, 150), true);
    // Engine gonds on wings.
    float pods[4][2] = {{18.0f, 6.0f}, {18.0f, 22.0f}, {31.0f, 6.0f}, {31.0f, 22.0f}};
    for (int i = 0; i < 4; ++i) {
        float px = pods[i][0], py = pods[i][1];
        // Strut.
        line(a, static_cast<int>(px), static_cast<int>(py), static_cast<int>(px - 2), 14, K, 4);
        line(a, static_cast<int>(px), static_cast<int>(py), static_cast<int>(px - 2), 14, S, 2);
        // Pod.
        ellipse(a, px, py, 6.2f, 2.7f, K);
        ellipse(a, px, py, 5.4f, 1.9f, s);
        ellipse(a, px, py - 0.4f, 4.4f, 1.2f, c);
        ellipse(a, px - 3.2f, py, 1.2f, 1.5f, K);
        ellipse(a, px - 3.2f, py, 0.7f, 1.0f, C);
        rect(a, static_cast<int>(px) + 2, static_cast<int>(py) - 1, static_cast<int>(px) + 4, static_cast<int>(py) + 1, withAlpha(C, 190), true);
        dot(a, static_cast<int>(px) + 5, static_cast<int>(py), T);
        dot(a, static_cast<int>(px) - 1, static_cast<int>(py), y);
    }
    // Wing lines.
    line(a, 15, 10, 24, 13, withAlpha(S, 180), 1);
    line(a, 15, 18, 24, 15, withAlpha(S, 180), 1);
    line(a, 28, 10, 35, 13, withAlpha(S, 180), 1);
    line(a, 28, 18, 35, 15, withAlpha(S, 180), 1);
    // Cockpit.
    ellipse(a, 36.0f, 14.0f, 6.0f, 3.5f, K);
    ellipse(a, 36.0f, 14.0f, 5.0f, 2.7f, c);
    ellipse(a, 36.0f, 13.6f, 4.1f, 2.0f, C);
    ellipse(a, 35.2f, 13.2f, 2.7f, 1.2f, t);
    circle(a, 34.6f, 12.8f, 0.8f, W);
    // Nose guns.
    line(a, 41, 13, 46, 12, K, 2);
    line(a, 41, 13, 46, 12, S, 1);
    line(a, 41, 15, 46, 16, K, 2);
    line(a, 41, 15, 46, 16, S, 1);
    dot(a, 46, 12, C);
    dot(a, 46, 16, C);
    // Segment lines on the body.
    for (int i = 0; i < 4; ++i) {
        int x = 19 + i * 4;
        line(a, x, 11, x, 17, withAlpha(K, 180), 1);
        dot(a, x + 1, 12, y);
    }
    sparkle(a, 8, 3, withAlpha(t, 150), true);
    return a;
}

PixelArt makeShipNautilus() {
    PixelArt a(48, 28);
    shipCommonGlow(a, 24, 14, 18.0f, withAlpha(P, 38));
    // Tentacles trailing to the right.
    int tn[4][4] = {{30, 15, 46, 20}, {30, 17, 44, 24}, {29, 20, 39, 26}, {31, 12, 44, 9}};
    for (int i = 0; i < 4; ++i) {
        int x0 = tn[i][0], y0 = tn[i][1], x1 = tn[i][2], y1 = tn[i][3];
        int mx = (x0 + x1) / 2, my = (y0 + y1) / 2 + (i % 2 ? 2 : -2);
        line(a, x0, y0, mx, my, K, 4);
        line(a, mx, my, x1, y1, K, 3);
        Color col = i % 2 ? M : P;
        line(a, x0, y0, mx, my, col, 2);
        line(a, mx, my, x1, y1, col, 1);
        dot(a, x1, y1, v);
        dot(a, (mx + x1) / 2, (my + y1) / 2 + 1, withAlpha(col, 170), true);
    }
    // Spiral shell body.
    circle(a, 20.0f, 14.5f, 12.0f, K);
    circle(a, 20.0f, 14.5f, 11.2f, D);
    circle(a, 20.0f, 14.5f, 10.3f, N);
    circle(a, 20.0f, 14.5f, 9.3f, c);
    circle(a, 20.0f, 14.5f, 8.2f, D);
    ellipse(a, 16.0f, 10.0f, 6.2f, 3.4f, withAlpha(t, 90), true);
    // Spiral.
    for (float u = 0.0f; u <= 1.0f; u += 0.006f) {
        float ang = 1.0f + u * 5.2f * 6.28318f;
        float rad = 1.0f + u * 8.8f;
        int x = static_cast<int>(std::floor(20.0f + std::cos(ang) * rad));
        int y = static_cast<int>(std::floor(14.5f + std::sin(ang) * rad * 0.92f));
        Color col = u > 0.68f ? w : (u > 0.35f ? S : t);
        put(a, x, y, K);
        put(a, x, y - 1, col);
        if (static_cast<int>(u * 1000) % 23 == 0) dot(a, x + 1, y, withAlpha(C, 200), true);
    }
    // Chamber ribs.
    for (int i = 0; i < 7; ++i) {
        float ang = 1.4f + i * 0.7f;
        int x0 = static_cast<int>(20.0f + std::cos(ang) * 2.5f);
        int y0 = static_cast<int>(14.5f + std::sin(ang) * 2.5f);
        int x1 = static_cast<int>(20.0f + std::cos(ang) * 9.2f);
        int y1 = static_cast<int>(14.5f + std::sin(ang) * 8.6f);
        line(a, x0, y0, x1, y1, withAlpha(K, 140), 1, true);
        dot(a, (x0 + x1) / 2, (y0 + y1) / 2, M);
    }
    // Shell spikes along the top-left.
    for (int i = 0; i < 5; ++i) {
        float ang = 3.4f + i * 0.3f;
        float bx = 20.0f + std::cos(ang) * 10.6f;
        float by = 14.5f + std::sin(ang) * 10.0f;
        float tx = 20.0f + std::cos(ang) * 14.4f;
        float ty = 14.5f + std::sin(ang) * 13.4f;
        tri(a, bx - 1.6f, by + 1.0f, tx, ty, bx + 1.6f, by - 1.0f, K);
        tri(a, bx - 0.8f, by + 0.4f, tx - 0.6f, ty + 0.4f, bx + 0.8f, by - 0.4f, M);
    }
    // Eye / living head near the opening.
    ellipse(a, 30.0f, 14.0f, 4.2f, 5.4f, K);
    ellipse(a, 30.0f, 14.0f, 3.4f, 4.6f, c);
    ellipse(a, 30.0f, 13.5f, 2.6f, 3.4f, C);
    circle(a, 31.0f, 12.2f, 2.2f, K);
    circle(a, 31.0f, 12.2f, 1.5f, y);
    ellipse(a, 31.0f, 12.2f, 0.5f, 1.3f, K);
    dot(a, 30, 11, W);
    // Beak.
    tri(a, 29.0f, 16.0f, 34.4f, 17.0f, 30.4f, 19.2f, K);
    tri(a, 29.8f, 16.8f, 32.8f, 17.2f, 30.6f, 18.6f, w);
    // Rune glyphs.
    dot(a, 9, 17, C);
    dot(a, 11, 21, C);
    dot(a, 13, 24, M);
    sparkle(a, 8, 6, withAlpha(t, 190), true);
    sparkle(a, 38, 5, withAlpha(M, 160), true);
    return a;
}

PixelArt makeShipSymbiont() {
    PixelArt a(48, 28);
    shipCommonGlow(a, 24, 15, 18.0f, withAlpha(G, 38));
    // Tail tendrils.
    tri(a, 11.0f, 14.5f, 1.0f, 8.0f, 5.0f, 14.5f, K);
    tri(a, 11.0f, 14.5f, 1.0f, 21.0f, 5.0f, 14.5f, K);
    tri(a, 10.2f, 14.5f, 3.2f, 10.0f, 6.0f, 14.5f, g);
    tri(a, 10.2f, 14.5f, 3.2f, 19.0f, 6.0f, 14.5f, g);
    line(a, 4, 11, 8, 14, G, 1);
    line(a, 4, 18, 8, 15, G, 1);
    // Organic hull.
    ellipse(a, 24.0f, 15.0f, 15.4f, 9.7f, K);
    ellipse(a, 24.0f, 15.0f, 14.6f, 8.9f, g);
    ellipse(a, 24.0f, 15.0f, 13.5f, 7.8f, G);
    ellipse(a, 23.0f, 14.0f, 11.6f, 6.2f, D);
    ellipse(a, 22.0f, 13.2f, 8.6f, 3.8f, withAlpha(N, 180), true);
    // Metallic ribs.
    for (int i = 0; i < 5; ++i) {
        float x = 14.0f + i * 4.6f;
        arc(a, x, 15.0f, 5.8f, 270, 450, withAlpha(c, 190), 2, true);
        arc(a, x, 15.0f, 5.8f, 280, 440, withAlpha(S, 80), 1, true);
    }
    // Green glowing vines.
    for (int i = 0; i < 3; ++i) {
        int off = i * 16;
        int px[7] = {10 + off, 16 + off, 22 + off, 28 + off, 34 + off, 40 + off, 44 + off};
        int py[7] = {9, 5, 8, 4, 7, 10, 12};
        for (int k = 0; k < 6; ++k) {
            line(a, px[k], py[k], px[k + 1], py[k + 1], K, 3);
            line(a, px[k], py[k], px[k + 1], py[k + 1], l, 1);
            dot(a, px[k + 1], py[k + 1], G);
        }
    }
    line(a, 12, 20, 19, 23, K, 3);
    line(a, 12, 20, 19, 23, G, 1);
    line(a, 20, 23, 27, 22, K, 3);
    line(a, 20, 23, 27, 22, l, 1);
    line(a, 28, 22, 35, 24, K, 3);
    line(a, 28, 22, 35, 24, G, 1);
    // Crystal growths on the back.
    tri(a, 18.0f, 7.0f, 16.0f, 1.0f, 21.0f, 6.0f, K);
    tri(a, 18.2f, 6.6f, 17.0f, 2.6f, 20.0f, 6.2f, C);
    tri(a, 17.6f, 5.0f, 18.0f, 2.8f, 18.8f, 5.2f, t);
    tri(a, 27.0f, 6.6f, 29.0f, 0.8f, 31.0f, 6.8f, K);
    tri(a, 27.8f, 6.4f, 29.0f, 2.4f, 30.2f, 6.6f, C);
    tri(a, 28.8f, 4.4f, 29.0f, 2.6f, 29.4f, 4.6f, t);
    // Cockpit / eye.
    circle(a, 33.0f, 14.0f, 5.8f, K);
    circle(a, 33.0f, 14.0f, 5.0f, c);
    circle(a, 33.0f, 14.0f, 4.2f, C);
    circle(a, 32.2f, 13.2f, 3.0f, t);
    circle(a, 31.6f, 12.6f, 1.9f, T);
    dot(a, 30, 12, W);
    ellipse(a, 35.2f, 16.2f, 2.2f, 1.7f, withAlpha(D, 130), true);
    // Small fins and lights.
    tri(a, 14.0f, 22.0f, 9.0f, 26.0f, 18.0f, 23.8f, K);
    tri(a, 14.0f, 22.2f, 10.6f, 24.8f, 17.0f, 23.2f, g);
    dot(a, 9, 25, l);
    dot(a, 15, 16, y);
    dot(a, 25, 15, y);
    dot(a, 39, 17, C);
    rect(a, 37, 12, 42, 14, withAlpha(C, 120), true);
    sparkle(a, 7, 7, withAlpha(l, 160), true);
    sparkle(a, 42, 8, withAlpha(T, 140), true);
    return a;
}

PixelArt makeShipGeyser() {
    PixelArt a(48, 28);
    shipCommonGlow(a, 25, 16, 18.0f, withAlpha(O, 40));
    // Exhaust stacks.
    for (int i = 0; i < 2; ++i) {
        int x = i == 0 ? 14 : 21;
        int top = i == 0 ? 2 : 4;
        rect(a, x, top, x + 4, 11, K);
        rect(a, x + 1, top + 1, x + 3, 11, s);
        rect(a, x + 1, top + 1, x + 1, 10, S);
        rect(a, x + 2, top, x + 2, top, K);
        rect(a, x + 1, top - 1, x + 3, top - 1, O);
        dot(a, x + 2, top - 2, Y);
        addGlow(a, x + 2.0f, static_cast<float>(top - 2), 4.5f, withAlpha(O, 120), 1.0f);
        rect(a, x + 1, 8, x + 3, 9, O);
    }
    // Radiator fins.
    for (int i = 0; i < 4; ++i) {
        int x = 8 + i * 9;
        tri(a, static_cast<float>(x), 10.0f, static_cast<float>(x + 4), 5.4f, static_cast<float>(x + 7), 10.0f, K);
        tri(a, static_cast<float>(x) + 1.0f, 9.6f, static_cast<float>(x + 4), 6.6f, static_cast<float>(x + 6), 9.6f, c);
        line(a, x + 4, 7, x + 4, 10, y, 1);
    }
    // Angular hull.
    tri(a, 7.0f, 11.0f, 39.0f, 9.0f, 36.0f, 21.0f, K);
    tri(a, 7.0f, 20.0f, 36.0f, 21.0f, 39.0f, 9.0f, K);
    tri(a, 9.0f, 12.6f, 38.0f, 10.4f, 36.0f, 20.0f, D);
    tri(a, 9.0f, 19.4f, 36.0f, 20.0f, 38.0f, 11.0f, s);
    tri(a, 10.0f, 13.2f, 37.0f, 11.0f, 36.0f, 16.0f, N);
    line(a, 10, 15, 36, 13, c, 1);
    line(a, 11, 17, 34, 16, withAlpha(c, 180), 1);
    // Plate seams and rivets.
    for (int i = 0; i < 5; ++i) {
        int x = 14 + i * 5;
        line(a, x, 11, x - 2, 20, withAlpha(K, 190), 1);
        dot(a, x - 1, 12, y);
        dot(a, x - 2, 19, y);
    }
    // Side tank.
    ellipse(a, 16.0f, 20.0f, 6.0f, 4.2f, K);
    ellipse(a, 16.0f, 20.0f, 5.2f, 3.4f, o);
    ellipse(a, 16.0f, 19.6f, 4.4f, 2.6f, O);
    ellipse(a, 14.8f, 18.8f, 2.4f, 1.2f, y);
    line(a, 11, 20, 21, 20, K, 1);
    dot(a, 19, 21, C);
    // Thermal prow / drill.
    tri(a, 36.0f, 7.6f, 46.8f, 15.0f, 36.0f, 22.4f, K);
    tri(a, 37.2f, 9.4f, 44.8f, 15.0f, 37.2f, 20.6f, S);
    tri(a, 38.6f, 11.2f, 43.4f, 15.0f, 38.6f, 18.8f, w);
    tri(a, 39.2f, 13.6f, 45.2f, 15.0f, 39.2f, 16.4f, c);
    line(a, 38, 10, 39, 20, K, 1);
    line(a, 40, 11, 41, 19, K, 1);
    addGlow(a, 43.0f, 15.0f, 4.5f, withAlpha(O, 130), 1.0f);
    dot(a, 45, 15, Y);
    // Cockpit window.
    ellipse(a, 31.0f, 14.6f, 3.6f, 2.6f, K);
    ellipse(a, 31.0f, 14.6f, 2.8f, 1.9f, C);
    ellipse(a, 30.4f, 14.2f, 1.8f, 1.1f, t);
    dot(a, 30, 14, W);
    // Bottom claw / gear.
    line(a, 24, 22, 26, 26, K, 3);
    line(a, 24, 22, 26, 26, S, 1);
    line(a, 26, 26, 30, 25, K, 2);
    line(a, 26, 26, 30, 25, c, 1);
    dot(a, 30, 25, T);
    // Warning lights.
    rect(a, 12, 21, 13, 22, C);
    rect(a, 33, 10, 34, 11, y);
    dot(a, 22, 15, O);
    sparkle(a, 5, 5, withAlpha(y, 130), true);
    return a;
}

// ---------------------------------------------------------------------------
// Icons (14 x 14)
// ---------------------------------------------------------------------------

PixelArt iconBase() { return PixelArt(14, 14); }

void iconSpark(PixelArt& a, Color col) {
    addGlow(a, 7, 7, 7.0f, withAlpha(col, 28), 1.0f);
}

PixelArt makeIconHull() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    tri(a, 7.0f, 1.2f, 1.2f, 3.4f, 7.0f, 13.0f, K);
    tri(a, 7.0f, 1.2f, 12.8f, 3.4f, 7.0f, 13.0f, K);
    tri(a, 7.0f, 2.4f, 2.6f, 3.8f, 7.0f, 11.4f, s);
    tri(a, 7.0f, 2.4f, 11.4f, 3.8f, 7.0f, 11.4f, c);
    tri(a, 7.0f, 3.2f, 3.8f, 4.2f, 7.0f, 9.8f, S);
    rect(a, 6, 4, 8, 8, K);
    rect(a, 7, 4, 7, 8, C);
    rect(a, 6, 5, 6, 7, t);
    rect(a, 8, 5, 8, 7, C);
    return a;
}

PixelArt makeIconHarpoon() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    line(a, 2, 12, 10, 4, K, 4);
    line(a, 2, 12, 10, 4, S, 2);
    line(a, 3, 12, 10, 5, w, 1);
    tri(a, 9.0f, 1.0f, 13.2f, 1.2f, 12.8f, 5.4f, K);
    tri(a, 10.0f, 2.2f, 12.0f, 2.4f, 11.8f, 4.6f, C);
    dot(a, 11, 2, T);
    // Barbs and tow line.
    line(a, 6, 6, 8, 7, K, 2);
    line(a, 6, 6, 8, 7, C, 1);
    line(a, 7, 9, 9, 10, K, 2);
    line(a, 7, 9, 9, 10, C, 1);
    line(a, 2, 12, 1, 13, withAlpha(t, 170), 1, true);
    dot(a, 2, 11, O);
    return a;
}

PixelArt makeIconEnergy() {
    PixelArt a = iconBase();
    iconSpark(a, y);
    line(a, 8, 1, 4, 7, K, 4);
    line(a, 4, 7, 9, 7, K, 4);
    line(a, 9, 7, 5, 13, K, 4);
    line(a, 8, 1, 4, 7, y, 2);
    line(a, 4, 7, 9, 7, y, 2);
    line(a, 9, 7, 5, 13, y, 2);
    line(a, 8, 2, 5, 6, Y, 1);
    dot(a, 8, 1, W);
    dot(a, 8, 6, W);
    dot(a, 6, 12, O);
    return a;
}

PixelArt makeIconCrate() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    rect(a, 2, 3, 11, 12, K);
    rect(a, 3, 4, 10, 11, s);
    rect(a, 3, 4, 10, 4, S);
    rect(a, 3, 11, 10, 11, D);
    rect(a, 3, 4, 3, 11, c);
    rect(a, 4, 6, 9, 6, withAlpha(C, 220), true);
    rect(a, 4, 9, 9, 9, withAlpha(C, 150), true);
    line(a, 7, 4, 7, 11, withAlpha(K, 180), 1);
    dot(a, 4, 5, T);
    dot(a, 9, 10, T);
    dot(a, 5, 10, y);
    rect(a, 5, 2, 8, 2, K);
    dot(a, 6, 1, C);
    dot(a, 7, 1, C);
    return a;
}

PixelArt makeIconSonar() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    circle(a, 3.2f, 7.0f, 2.0f, K);
    circle(a, 3.2f, 7.0f, 1.2f, T);
    for (int i = 0; i < 3; ++i) {
        float r = 3.6f + i * 2.6f;
        Color col = i == 0 ? T : (i == 1 ? C : withAlpha(t, 160));
        arc(a, 3.2f, 7.0f, r, -55, 55, col, 1, true);
        arc(a, 3.2f, 7.0f, r, 125, 235, withAlpha(t, 90), 1, true);
    }
    line(a, 7, 7, 12, 7, withAlpha(C, 100), 1, true);
    rect(a, 5, 6, 6, 6, C);
    rect(a, 8, 6, 9, 6, t);
    rect(a, 10, 6, 11, 6, withAlpha(t, 150), true);
    return a;
}

PixelArt makeIconTritium() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    ellipse(a, 7.0f, 12.2f, 5.4f, 1.4f, K);
    tri(a, 7.0f, 1.0f, 2.8f, 12.4f, 11.2f, 12.4f, K);
    tri(a, 7.0f, 2.4f, 4.2f, 11.8f, 9.8f, 11.8f, C);
    tri(a, 7.0f, 2.4f, 4.2f, 11.8f, 7.0f, 11.8f, t);
    tri(a, 7.0f, 2.4f, 7.0f, 11.8f, 9.8f, 11.8f, c);
    line(a, 7, 3, 7, 10, T, 1);
    dot(a, 7, 2, W);
    tri(a, 2.4f, 6.2f, 1.2f, 12.0f, 4.2f, 12.0f, K);
    tri(a, 2.5f, 7.4f, 2.0f, 11.6f, 3.5f, 11.6f, c);
    tri(a, 11.6f, 6.2f, 9.8f, 12.0f, 12.8f, 12.0f, K);
    tri(a, 11.6f, 7.4f, 10.4f, 11.6f, 12.0f, 11.6f, C);
    sparkle(a, 11, 3, T);
    return a;
}

PixelArt makeIconRepair() {
    PixelArt a = iconBase();
    iconSpark(a, G);
    rect(a, 2, 2, 11, 11, K);
    rect(a, 3, 3, 10, 10, D);
    rect(a, 3, 3, 10, 3, s);
    rect(a, 3, 3, 3, 10, c);
    rect(a, 6, 4, 7, 9, K);
    rect(a, 4, 6, 9, 7, K);
    rect(a, 6, 4, 7, 9, G);
    rect(a, 4, 6, 9, 7, G);
    rect(a, 6, 4, 6, 5, l);
    rect(a, 4, 6, 4, 6, l);
    dot(a, 8, 9, l);
    return a;
}

PixelArt makeIconCell() {
    PixelArt a = iconBase();
    iconSpark(a, y);
    rect(a, 5, 1, 8, 2, K);
    rect(a, 6, 1, 7, 1, S);
    rect(a, 3, 3, 10, 12, K);
    rect(a, 4, 4, 9, 11, D);
    rect(a, 4, 4, 9, 4, S);
    rect(a, 4, 4, 4, 11, c);
    line(a, 7, 5, 5, 8, Y, 2);
    line(a, 5, 8, 8, 8, Y, 2);
    line(a, 8, 8, 6, 11, Y, 2);
    dot(a, 7, 5, W);
    dot(a, 5, 11, C);
    return a;
}

PixelArt makeIconAntidote() {
    PixelArt a = iconBase();
    iconSpark(a, G);
    rect(a, 6, 1, 7, 2, K);
    rect(a, 6, 2, 7, 3, y);
    rect(a, 5, 3, 8, 5, K);
    rect(a, 6, 3, 7, 5, S);
    tri(a, 7.0f, 4.8f, 2.2f, 11.6f, 11.8f, 11.6f, K);
    ellipse(a, 7.0f, 11.2f, 4.8f, 1.9f, K);
    tri(a, 7.0f, 6.2f, 3.6f, 11.2f, 10.4f, 11.2f, G);
    ellipse(a, 7.0f, 11.0f, 4.0f, 1.4f, G);
    rect(a, 5, 11, 8, 11, G);
    dot(a, 6, 9, l);
    dot(a, 8, 10, T);
    dot(a, 5, 10, withAlpha(W, 170), true);
    return a;
}

PixelArt makeIconLore() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    tri(a, 7.0f, 1.2f, 1.4f, 3.2f, 7.0f, 6.0f, K);
    tri(a, 7.0f, 1.2f, 12.6f, 3.2f, 7.0f, 6.0f, K);
    tri(a, 7.0f, 6.0f, 1.4f, 3.2f, 7.0f, 12.6f, K);
    tri(a, 7.0f, 6.0f, 12.6f, 3.2f, 7.0f, 12.6f, K);
    tri(a, 7.0f, 2.6f, 3.0f, 3.6f, 7.0f, 5.2f, D);
    tri(a, 7.0f, 2.6f, 11.0f, 3.6f, 7.0f, 5.2f, N);
    tri(a, 7.0f, 5.2f, 3.0f, 3.6f, 7.0f, 11.0f, p);
    tri(a, 7.0f, 5.2f, 11.0f, 3.6f, 7.0f, 11.0f, c);
    line(a, 7, 6, 7, 10, C, 1);
    dot(a, 5, 5, C);
    dot(a, 9, 5, t);
    dot(a, 6, 7, withAlpha(t, 180), true);
    dot(a, 8, 8, withAlpha(t, 140), true);
    dot(a, 7, 11, T);
    sparkle(a, 2, 1, withAlpha(T, 180), true);
    sparkle(a, 12, 11, withAlpha(T, 180), true);
    return a;
}

PixelArt makeIconSkull() {
    PixelArt a = iconBase();
    iconSpark(a, R);
    circle(a, 7.0f, 6.0f, 4.8f, K);
    circle(a, 7.0f, 6.0f, 4.0f, w);
    rect(a, 4, 7, 9, 11, K);
    rect(a, 5, 7, 8, 10, w);
    circle(a, 5.2f, 6.0f, 1.3f, K);
    circle(a, 8.8f, 6.0f, 1.3f, K);
    dot(a, 5, 6, R);
    dot(a, 8, 6, R);
    tri(a, 7.0f, 7.6f, 6.2f, 9.2f, 7.8f, 9.2f, K);
    line(a, 6, 9, 6, 10, K, 1);
    line(a, 7, 9, 7, 10, K, 1);
    dot(a, 6, 4, W);
    return a;
}

PixelArt makeIconMap() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    rect(a, 1, 2, 12, 12, K);
    rect(a, 2, 3, 11, 11, D);
    rect(a, 2, 3, 11, 3, s);
    line(a, 4, 3, 4, 11, withAlpha(c, 160), 1, true);
    line(a, 9, 3, 9, 11, withAlpha(c, 160), 1, true);
    line(a, 2, 6, 11, 6, withAlpha(c, 110), 1, true);
    line(a, 2, 9, 11, 9, withAlpha(c, 110), 1, true);
    line(a, 4, 5, 7, 7, C, 1);
    line(a, 7, 7, 6, 9, G, 1);
    line(a, 6, 9, 9, 10, C, 1);
    rect(a, 8, 4, 9, 5, y);
    dot(a, 8, 4, R);
    dot(a, 10, 8, withAlpha(t, 180), true);
    return a;
}

PixelArt makeIconWrench() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    line(a, 3, 11, 9, 5, K, 4);
    line(a, 3, 11, 9, 5, S, 2);
    line(a, 4, 11, 9, 6, w, 1);
    circle(a, 10.0f, 4.0f, 3.0f, K);
    circle(a, 10.0f, 4.0f, 2.0f, s);
    circle(a, 11.0f, 3.0f, 1.1f, K);
    dot(a, 9, 3, S);
    circle(a, 3.0f, 11.0f, 1.8f, K);
    circle(a, 3.0f, 11.0f, 0.9f, D);
    dot(a, 10, 4, C);
    return a;
}

PixelArt makeIconShip() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    tri(a, 7.0f, 1.0f, 2.4f, 10.4f, 11.6f, 10.4f, K);
    tri(a, 7.0f, 2.4f, 4.0f, 9.6f, 10.0f, 9.6f, s);
    tri(a, 7.0f, 2.4f, 4.0f, 9.6f, 7.0f, 9.6f, S);
    circle(a, 7.0f, 6.4f, 2.0f, K);
    circle(a, 7.0f, 6.4f, 1.3f, C);
    dot(a, 6, 6, W);
    tri(a, 4.0f, 9.8f, 1.2f, 12.2f, 5.4f, 10.8f, K);
    tri(a, 10.0f, 9.8f, 12.8f, 12.2f, 8.6f, 10.8f, K);
    dot(a, 2, 12, C);
    dot(a, 12, 12, C);
    tri(a, 5.4f, 10.8f, 8.6f, 10.8f, 7.0f, 13.4f, K);
    tri(a, 6.2f, 11.2f, 7.8f, 11.2f, 7.0f, 12.4f, y);
    return a;
}

PixelArt makeIconArchive() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    rect(a, 2, 1, 11, 12, K);
    rect(a, 3, 2, 10, 11, D);
    rect(a, 3, 2, 10, 2, s);
    rect(a, 3, 2, 3, 11, c);
    rect(a, 3, 4, 10, 4, K);
    rect(a, 3, 7, 10, 7, K);
    rect(a, 3, 10, 10, 10, K);
    rect(a, 5, 5, 8, 5, S);
    rect(a, 5, 8, 8, 8, y);
    rect(a, 5, 11, 8, 11, C);
    dot(a, 4, 5, C);
    dot(a, 4, 8, C);
    dot(a, 4, 11, C);
    rect(a, 6, 1, 7, 1, C);
    return a;
}

PixelArt makeIconBoss() {
    PixelArt a = iconBase();
    iconSpark(a, O);
    tri(a, 2.0f, 9.0f, 2.4f, 3.2f, 5.0f, 6.4f, K);
    tri(a, 12.0f, 9.0f, 11.6f, 3.2f, 9.0f, 6.4f, K);
    tri(a, 7.0f, 8.4f, 4.6f, 3.6f, 9.4f, 3.6f, K);
    rect(a, 2, 8, 11, 12, K);
    rect(a, 3, 9, 10, 11, y);
    rect(a, 3, 9, 10, 9, Y);
    rect(a, 3, 11, 10, 11, O);
    tri(a, 2.2f, 8.8f, 2.4f, 4.4f, 4.4f, 7.0f, O);
    tri(a, 11.8f, 8.8f, 11.6f, 4.4f, 9.6f, 7.0f, O);
    tri(a, 7.0f, 7.6f, 5.2f, 5.0f, 8.8f, 5.0f, O);
    dot(a, 7, 5, R);
    dot(a, 5, 10, C);
    dot(a, 9, 10, C);
    rect(a, 6, 10, 7, 10, R);
    return a;
}

PixelArt makeIconLock() {
    PixelArt a = iconBase();
    iconSpark(a, R);
    arc(a, 7.0f, 5.4f, 3.0f, 180, 360, K, 3);
    arc(a, 7.0f, 5.4f, 3.0f, 180, 360, S, 1);
    rect(a, 3, 6, 10, 12, K);
    rect(a, 4, 7, 9, 11, s);
    rect(a, 4, 7, 9, 7, S);
    rect(a, 4, 7, 4, 11, c);
    circle(a, 7.0f, 9.0f, 1.4f, K);
    rect(a, 6, 9, 7, 11, K);
    dot(a, 6, 8, {255, 190, 92, 255});
    return a;
}

PixelArt makeIconCheck() {
    PixelArt a = iconBase();
    iconSpark(a, G);
    line(a, 2, 7, 5, 10, K, 4);
    line(a, 5, 10, 11, 3, K, 4);
    line(a, 2, 7, 5, 10, G, 2);
    line(a, 5, 10, 11, 3, G, 2);
    line(a, 3, 7, 5, 9, l, 1);
    line(a, 6, 9, 11, 3, l, 1);
    return a;
}

PixelArt makeIconInfo() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    circle(a, 7.0f, 7.0f, 5.8f, K);
    circle(a, 7.0f, 7.0f, 5.0f, c);
    circle(a, 7.0f, 7.0f, 4.2f, D);
    circle(a, 7.0f, 4.6f, 1.0f, T);
    rect(a, 6, 6, 8, 10, K);
    rect(a, 7, 6, 7, 9, T);
    rect(a, 6, 8, 6, 8, C);
    dot(a, 8, 10, C);
    return a;
}

PixelArt makeIconClock() {
    PixelArt a = iconBase();
    iconSpark(a, t);
    circle(a, 7.0f, 7.5f, 5.7f, K);
    circle(a, 7.0f, 7.5f, 4.9f, s);
    circle(a, 7.0f, 7.5f, 4.1f, D);
    line(a, 7, 7, 7, 4, T, 2);
    line(a, 7, 7, 9, 9, t, 2);
    dot(a, 7, 7, C);
    dot(a, 7, 2, w);
    dot(a, 10, 10, C);
    return a;
}

PixelArt makeIconTitan() {
    PixelArt a = iconBase();
    iconSpark(a, C);
    ellipse(a, 6.4f, 7.6f, 5.0f, 3.0f, K);
    ellipse(a, 6.4f, 7.6f, 4.2f, 2.2f, D);
    ellipse(a, 6.0f, 7.0f, 3.0f, 1.2f, c);
    tri(a, 10.2f, 7.2f, 13.4f, 4.0f, 13.4f, 11.4f, K);
    tri(a, 10.4f, 7.4f, 12.6f, 5.4f, 12.6f, 9.8f, c);
    dot(a, 3, 7, T);
    dot(a, 4, 8, C);
    dot(a, 7, 5, C);
    dot(a, 7, 9, G);
    rect(a, 4, 11, 7, 12, K);
    dot(a, 4, 11, C);
    dot(a, 8, 9, G);
    return a;
}

void fivePointStar(PixelArt& a, float cx, float cy, float outer, float inner, Color color) {
    float vx[10], vy[10];
    for (int i = 0; i < 10; ++i) {
        float angle = -1.5707963f + static_cast<float>(i) * 0.62831853f;
        float radius = (i % 2 == 0) ? outer : inner;
        vx[i] = cx + std::cos(angle) * radius;
        vy[i] = cy + std::sin(angle) * radius;
    }
    for (int i = 0; i < 10; ++i) {
        int j = (i + 1) % 10;
        tri(a, cx, cy, vx[i], vy[i], vx[j], vy[j], color);
    }
}

// Flags for the language picker: 24×16 pixel sprites drawn in the same
// palette as the rest of the UI.
PixelArt makeFlagRU() {
    PixelArt a(24, 16);
    rect(a, 0, 0, 23, 4, rgba(244, 248, 252));
    rect(a, 0, 5, 23, 9, rgba(32, 86, 178));
    rect(a, 0, 10, 23, 15, rgba(204, 38, 58));
    return a;
}

PixelArt makeFlagEN() {
    PixelArt a(24, 16);
    const Color navy = rgba(12, 38, 98);
    const Color white = rgba(244, 248, 252);
    const Color red = rgba(204, 38, 58);
    rect(a, 0, 0, 23, 15, navy);
    line(a, 0, 0, 23, 15, white, 3);
    line(a, 23, 0, 0, 15, white, 3);
    line(a, 0, 0, 23, 15, red, 1);
    line(a, 23, 0, 0, 15, red, 1);
    rect(a, 9, 0, 14, 15, white);
    rect(a, 0, 5, 23, 10, white);
    rect(a, 10, 0, 13, 15, red);
    rect(a, 0, 6, 23, 9, red);
    return a;
}

PixelArt makeFlagDE() {
    PixelArt a(24, 16);
    rect(a, 0, 0, 23, 4, rgba(24, 24, 28));
    rect(a, 0, 5, 23, 10, rgba(204, 32, 46));
    rect(a, 0, 11, 23, 15, rgba(255, 198, 52));
    return a;
}

PixelArt makeFlagKK() {
    PixelArt a(24, 16);
    const Color sky = rgba(0, 168, 194);
    const Color gold = rgba(255, 205, 64);
    const Color deepGold = rgba(226, 168, 40);
    rect(a, 0, 0, 23, 15, sky);
    // Ornamental band along the hoist.
    line(a, 3, 2, 3, 13, gold, 1);
    for (int y = 2; y <= 13; ++y) {
        dot(a, (y % 2 == 0) ? 1 : 5, y, gold);
    }
    // Sun with short rays.
    circle(a, 15.0f, 5.4f, 3.2f, gold);
    circle(a, 15.0f, 5.4f, 1.7f, rgba(255, 226, 118));
    for (int i = 0; i < 8; ++i) {
        float angle = static_cast<float>(i) * 0.78539816f;
        dot(a, 15 + static_cast<int>(std::lround(std::cos(angle) * 4.6f)),
            5 + static_cast<int>(std::lround(std::sin(angle) * 4.6f)), gold);
    }
    // Steppe eagle silhouette under the sun.
    line(a, 9, 12, 13, 9, deepGold, 2);
    line(a, 21, 12, 17, 9, deepGold, 2);
    line(a, 11, 13, 14, 10, deepGold, 1);
    line(a, 19, 13, 16, 10, deepGold, 1);
    rect(a, 14, 10, 16, 13, deepGold);
    dot(a, 13, 12, gold);
    dot(a, 17, 12, gold);
    return a;
}

PixelArt makeFlagCN() {
    PixelArt a(24, 16);
    const Color red = rgba(204, 32, 40);
    const Color gold = rgba(255, 214, 64);
    rect(a, 0, 0, 23, 15, red);
    fivePointStar(a, 5.2f, 4.8f, 3.7f, 1.55f, gold);
    fivePointStar(a, 10.2f, 2.5f, 1.5f, 0.62f, gold);
    fivePointStar(a, 13.2f, 4.4f, 1.5f, 0.62f, gold);
    fivePointStar(a, 13.2f, 7.4f, 1.5f, 0.62f, gold);
    fivePointStar(a, 10.2f, 9.4f, 1.5f, 0.62f, gold);
    return a;
}

PixelArt makeIcon(int which) {
    switch (which) {
        case 0: return makeIconHull();
        case 1: return makeIconHarpoon();
        case 2: return makeIconEnergy();
        case 3: return makeIconCrate();
        case 4: return makeIconSonar();
        case 5: return makeIconTritium();
        case 6: return makeIconRepair();
        case 7: return makeIconCell();
        case 8: return makeIconAntidote();
        case 9: return makeIconLore();
        case 10: return makeIconSkull();
        case 11: return makeIconMap();
        case 12: return makeIconWrench();
        case 13: return makeIconShip();
        case 14: return makeIconArchive();
        case 15: return makeIconBoss();
        case 16: return makeIconLock();
        case 17: return makeIconCheck();
        case 18: return makeIconInfo();
        case 19: return makeIconClock();
        case 20: return makeIconTitan();
        default: return iconBase();
    }
}

// ---------------------------------------------------------------------------
// Tile art
// ---------------------------------------------------------------------------

uint32_t hash2(int x, int y, uint32_t seed) {
    uint32_t h = seed ^ (static_cast<uint32_t>(x) * 374761393u) ^ (static_cast<uint32_t>(y) * 668265263u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

float rnd01(int x, int y, uint32_t seed) {
    return static_cast<float>(hash2(x, y, seed) & 0xffff) / 65535.0f;
}

void drawFloorPatternLegacy(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed) {
    rect(a, 0, 0, 31, 31, p.floorA);
    // Soft vignette-free tiled texture.
    switch (style) {
        case WallStyle::Rock: {
            // Dark stone slabs with cracks and pebbles.
            for (int i = 0; i < 40; ++i) {
                int x = static_cast<int>(hash2(i, 1, seed) % 32);
                int y = static_cast<int>(hash2(i, 2, seed) % 32);
                dot(a, x, y, rnd01(i, 3, seed) > 0.5f ? p.floorB : p.floorHi, true);
            }
            int cx = 5 + static_cast<int>(seed % 10);
            int cy = 7 + static_cast<int>((seed / 7) % 12);
            line(a, cx, cy, cx + 6, cy + 3, p.floorB, 1);
            line(a, cx + 6, cy + 3, cx + 9, cy + 1, withAlpha(p.floorHi, 120), 1, true);
            line(a, cx + 6, cy + 3, cx + 7, cy + 7, p.floorB, 1);
            ellipse(a, 22.0f + static_cast<float>(seed % 4), 22.0f, 3.2f, 1.5f, p.floorB);
            ellipse(a, 21.5f + static_cast<float>(seed % 4), 21.5f, 1.4f, 0.6f, withAlpha(p.floorHi, 150), true);
            break;
        }
        case WallStyle::Volcanic: {
            for (int i = 0; i < 28; ++i) {
                int x = static_cast<int>(hash2(i, 4, seed) % 32);
                int y = static_cast<int>(hash2(i, 5, seed) % 32);
                dot(a, x, y, p.floorB, true);
            }
            // Cooling lava cracks.
            int cx = static_cast<int>((seed >> 2) % 20) + 4;
            line(a, cx, 4, cx + 5, 11, withAlpha(p.accent, 130), 1, true);
            line(a, cx + 5, 11, cx + 2, 19, withAlpha(p.accent, 90), 1, true);
            line(a, cx + 5, 11, cx + 11, 14, withAlpha(p.accent2, 80), 1, true);
            line(a, cx + 1, 6, cx + 5, 10, p.floorB, 1);
            dot(a, cx, 4, withAlpha(p.accent2, 160), true);
            dot(a, cx + 2, 19, withAlpha(p.accent, 180), true);
            ellipse(a, 24.0f, 7.0f, 3.0f, 1.8f, p.floorB);
            ellipse(a, 23.5f, 6.6f, 1.5f, 0.7f, withAlpha(p.accent, 70), true);
            break;
        }
        case WallStyle::Ruins: {
            // Metallic deck panels.
            rect(a, 0, 0, 31, 31, p.floorA);
            for (int i = 0; i < 24; ++i) {
                int x = static_cast<int>(hash2(i, 6, seed) % 32);
                int y = static_cast<int>(hash2(i, 7, seed) % 32);
                dot(a, x, y, rnd01(i, 8, seed) > 0.6f ? p.floorB : p.floorHi, true);
            }
            rect(a, 2, 2, 29, 3, withAlpha(p.floorB, 230), true);
            rect(a, 2, 2, 3, 29, withAlpha(p.floorB, 230), true);
            rect(a, 2, 29, 29, 30, withAlpha(p.floorHi, 80), true);
            rect(a, 29, 2, 30, 29, withAlpha(p.floorHi, 60), true);
            line(a, 0, 16, 31, 16, withAlpha(K, 150), 1, true);
            line(a, 16, 0, 16, 31, withAlpha(K, 130), 1, true);
            dot(a, 5, 5, withAlpha(p.floorHi, 220), true);
            dot(a, 26, 26, withAlpha(p.floorHi, 220), true);
            if (seed % 3 == 0) {
                rect(a, 12, 24, 19, 25, withAlpha(p.accent, 100), true);
                rect(a, 15, 23, 16, 23, withAlpha(p.accent, 170), true);
            }
            break;
        }
        case WallStyle::Coral: {
            // Organic seabed with tube coral marks.
            for (int i = 0; i < 38; ++i) {
                int x = static_cast<int>(hash2(i, 9, seed) % 32);
                int y = static_cast<int>(hash2(i, 10, seed) % 32);
                dot(a, x, y, rnd01(i, 11, seed) > 0.5f ? p.floorB : p.floorHi, true);
            }
            ellipse(a, 8.0f, 10.0f, 5.0f, 3.3f, p.floorB);
            ellipse(a, 8.0f, 9.6f, 3.6f, 2.0f, withAlpha(p.floorHi, 120), true);
            ellipse(a, 8.0f, 10.0f, 2.0f, 1.2f, p.accent, true);
            ellipse(a, 24.0f, 23.0f, 4.6f, 2.6f, p.floorB);
            ellipse(a, 24.0f, 22.4f, 3.0f, 1.4f, withAlpha(p.floorHi, 150), true);
            for (int i = 0; i < 3; ++i) {
                float bx = 20.0f + i * 2.4f;
                line(a, static_cast<int>(bx), 18, static_cast<int>(bx + 0.6f), 14, p.floorHi, 1);
                dot(a, static_cast<int>(bx + 0.6f), 13, withAlpha(p.accent2, 160), true);
            }
            break;
        }
        case WallStyle::Crystal: {
            for (int i = 0; i < 32; ++i) {
                int x = static_cast<int>(hash2(i, 12, seed) % 32);
                int y = static_cast<int>(hash2(i, 13, seed) % 32);
                dot(a, x, y, rnd01(i, 14, seed) > 0.45f ? p.floorB : p.floorHi, true);
            }
            // Angular facets.
            tri(a, 4.0f, 20.0f, 13.0f, 7.0f, 18.0f, 24.0f, p.floorB);
            tri(a, 7.0f, 21.0f, 13.0f, 10.0f, 16.0f, 23.0f, withAlpha(p.floorHi, 80), true);
            tri(a, 22.0f, 2.0f, 30.0f, 12.0f, 22.0f, 16.0f, p.floorB);
            line(a, 13, 7, 18, 24, withAlpha(p.floorHi, 130), 1, true);
            line(a, 22, 16, 30, 12, withAlpha(p.accent, 130), 1, true);
            dot(a, 13, 8, withAlpha(p.accent2, 170), true);
            dot(a, 24, 20, withAlpha(p.accent, 130), true);
            break;
        }
        case WallStyle::Ship: {
            rect(a, 0, 0, 31, 31, p.floorA);
            for (int row = 0; row < 2; ++row) {
                for (int col = 0; col < 2; ++col) {
                    int x0 = col * 16, y0 = row * 16;
                    rect(a, x0, y0, x0 + 15, y0 + 15, (row + col) % 2 ? p.floorB : p.floorA);
                    rect(a, x0 + 1, y0 + 1, x0 + 14, y0 + 1, withAlpha(p.floorHi, 110), true);
                    rect(a, x0 + 1, y0 + 14, x0 + 14, y0 + 14, withAlpha(K, 150), true);
                    dot(a, x0 + 3, y0 + 3, withAlpha(p.floorHi, 190), true);
                    dot(a, x0 + 12, y0 + 12, withAlpha(p.floorHi, 190), true);
                    line(a, x0 + 5, y0 + 7, x0 + 10, y0 + 7, withAlpha(K, 140), 1, true);
                    line(a, x0 + 5, y0 + 8, x0 + 10, y0 + 8, withAlpha(p.floorHi, 70), 1, true);
                }
            }
            line(a, 15, 0, 15, 31, withAlpha(K, 140), 1, true);
            line(a, 0, 15, 31, 15, withAlpha(K, 140), 1, true);
            if (seed % 2 == 0) {
                dot(a, 8, 8, withAlpha(p.accent, 200), true);
                dot(a, 24, 24, withAlpha(p.accent, 130), true);
            }
            break;
        }
        case WallStyle::Core:
        default: {
            rect(a, 0, 0, 31, 31, p.floorA);
            for (int i = 0; i < 18; ++i) {
                int x = static_cast<int>(hash2(i, 15, seed) % 32);
                int y = static_cast<int>(hash2(i, 16, seed) % 32);
                dot(a, x, y, p.floorB, true);
            }
            rect(a, 3, 3, 28, 28, withAlpha(p.floorHi, 28), true);
            rect(a, 3, 3, 28, 4, withAlpha(p.floorHi, 130), true);
            rect(a, 3, 27, 28, 28, withAlpha(K, 120), true);
            line(a, 8, 16, 23, 16, withAlpha(p.accent, 90), 1, true);
            line(a, 16, 8, 16, 23, withAlpha(p.accent, 70), 1, true);
            rect(a, 14, 14, 17, 17, withAlpha(p.accent, 130), true);
            rect(a, 15, 15, 16, 16, withAlpha(p.accent, 200), true);
            dot(a, 8, 8, withAlpha(p.accent2, 160), true);
            dot(a, 23, 23, withAlpha(p.accent2, 140), true);
            dot(a, 23, 8, withAlpha(p.accent, 150), true);
            dot(a, 8, 23, withAlpha(p.accent, 120), true);
            break;
        }
    }
    // Subtle dark tile border to preserve a grid feel without harsh lines.
    rect(a, 0, 31, 31, 31, withAlpha(K, 90), true);
    rect(a, 31, 0, 31, 31, withAlpha(K, 70), true);
}

// Rich, high-contrast floor tiles. Each wall style has its own recognisable pattern.
void drawFloorBase(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed) {
    auto dotAt = [&](int x, int y, Color c) { dot(a, x, y, c, true); };
    switch (style) {
        case WallStyle::Rock: {
            rect(a, 0, 0, 31, 31, p.floorA);
            // Four stone slabs with bevelled edges and varied cracks.
            for (int j = 0; j < 2; ++j) {
                for (int i = 0; i < 2; ++i) {
                    int x0 = i * 16 + 1, y0 = j * 16 + 1;
                    int x1 = x0 + 13, y1 = y0 + 13;
                    uint32_t h = hash2(i * 3 + 1, j * 5 + 2, seed);
                    Color base = p.floorB;
                    if (h % 5 == 0) base = mixColor(p.floorB, p.floorA, 0.35f);
                    else if (h % 5 == 1) base = mixColor(p.floorB, p.floorHi, 0.22f);
                    rect(a, x0 - 1, y0 - 1, x1 + 1, y1 + 1, mixColor(p.floorA, K, 0.35f));
                    rect(a, x0, y0, x1, y1, base);
                    rect(a, x0, y0, x1, y0 + 1, p.floorHi);
                    rect(a, x0, y0, x0 + 1, y1, withAlpha(p.floorHi, 185));
                    rect(a, x0, y1, x1, y1, withAlpha(K, 110));
                    rect(a, x1, y0, x1, y1, withAlpha(K, 85));
                    if (h % 4 == 0) {
                        int cx = x0 + 3 + static_cast<int>(h % 5);
                        int cy = y0 + 3 + static_cast<int>((h >> 4) % 5);
                        line(a, cx, cy, cx + 4, cy + 2, p.floorA, 1);
                        line(a, cx + 4, cy + 2, cx + 5, cy + 5, p.floorA, 1);
                        dotAt(cx, cy, p.floorHi);
                        dotAt(cx + 4, cy + 2, p.floorHi);
                    } else if (h % 4 == 1) {
                        ellipse(a, static_cast<float>(x0 + 9), static_cast<float>(y0 + 7), 3.0f, 1.5f,
                                withAlpha(p.floorHi, 95), true);
                        dotAt(x0 + 6, y0 + 4, p.floorHi);
                        dotAt(x0 + 11, y0 + 10, withAlpha(K, 120));
                    } else {
                        dotAt(x0 + 4, y0 + 5, p.floorHi);
                        dotAt(x0 + 9, y0 + 8, withAlpha(p.floorHi, 180));
                        dotAt(x0 + 6, y0 + 11, withAlpha(K, 110));
                        dotAt(x0 + 10, y0 + 3, withAlpha(p.floorHi, 150));
                    }
                }
            }
            for (int i = 0; i < 10; ++i) {
                int x = static_cast<int>(hash2(i, 31, seed) % 32);
                int y = static_cast<int>(hash2(i, 32, seed) % 32);
                dotAt(x, y, withAlpha(p.floorHi, 130));
            }
            break;
        }
        case WallStyle::Volcanic: {
            rect(a, 0, 0, 31, 31, p.floorA);
            // Basalt slabs.
            tri(a, 2.0f, 4.0f, 16.0f, 1.0f, 20.0f, 14.0f, p.floorB);
            tri(a, 2.0f, 4.0f, 20.0f, 14.0f, 5.0f, 20.0f, mixColor(p.floorA, p.floorB, 0.55f));
            tri(a, 22.0f, 3.0f, 30.0f, 8.0f, 25.0f, 20.0f, p.floorB);
            tri(a, 8.0f, 23.0f, 22.0f, 18.0f, 28.0f, 30.0f, p.floorB);
            tri(a, 8.0f, 23.0f, 28.0f, 30.0f, 4.0f, 30.0f, mixColor(p.floorA, p.floorB, 0.6f));
            line(a, 2, 4, 16, 1, p.floorHi, 1);
            line(a, 24, 4, 30, 8, withAlpha(p.floorHi, 190), 1);
            line(a, 18, 14, 10, 22, withAlpha(p.floorHi, 130), 1);
            line(a, 1, 21, 6, 19, withAlpha(K, 150), 1, true);
            // Glowing magma fissure.
            int cx = 6 + static_cast<int>(hash2(1, 2, seed) % 17);
            int cy = 5 + static_cast<int>(hash2(2, 3, seed) % 8);
            line(a, cx, cy, cx + 5, cy + 5, withAlpha(p.accent, 200), 1, true);
            line(a, cx + 5, cy + 5, cx + 2, cy + 12, withAlpha(p.accent, 135), 1, true);
            line(a, cx + 5, cy + 5, cx + 11, cy + 8, withAlpha(p.accent2, 115), 1, true);
            addGlow(a, static_cast<float>(cx + 3), static_cast<float>(cy + 4), 7.0f, withAlpha(p.accent, 70), 1.0f);
            dotAt(cx, cy, p.accent2);
            dotAt(cx + 2, cy + 12, p.accent);
            for (int i = 0; i < 12; ++i) {
                int x = static_cast<int>(hash2(i, 33, seed) % 32);
                int y = static_cast<int>(hash2(i, 34, seed) % 32);
                if (x < 2 || x > 29 || y < 2 || y > 29) dotAt(x, y, withAlpha(p.floorHi, 110));
            }
            break;
        }
        case WallStyle::Ruins: {
            rect(a, 0, 0, 31, 31, p.floorA);
            // Metal/stone deck plate inset.
            rect(a, 2, 2, 29, 29, mixColor(p.floorA, p.floorB, 0.7f));
            rect(a, 3, 3, 28, 28, p.floorB);
            rect(a, 3, 3, 28, 4, p.floorHi);
            rect(a, 3, 3, 4, 28, withAlpha(p.floorHi, 190));
            rect(a, 3, 27, 28, 28, withAlpha(K, 150));
            rect(a, 27, 3, 28, 28, withAlpha(K, 125));
            line(a, 16, 3, 16, 28, withAlpha(K, 160), 1, true);
            line(a, 3, 15, 28, 15, withAlpha(K, 140), 1, true);
            line(a, 17, 4, 17, 27, withAlpha(p.floorHi, 70), 1, true);
            line(a, 4, 16, 27, 16, withAlpha(p.floorHi, 60), 1, true);
            for (int k = 0; k < 4; ++k) {
                int bx = (k % 2) ? 24 : 6;
                int by = (k / 2) ? 24 : 6;
                rect(a, bx, by, bx + 2, by + 2, withAlpha(K, 170));
                dotAt(bx, by, p.floorHi);
                dotAt(bx + 1, by + 1, withAlpha(p.floorHi, 160));
            }
            if (seed % 3 != 1) {
                rect(a, 12, 20, 19, 21, withAlpha(p.accent, 120), true);
                dotAt(15, 19, withAlpha(p.accent2, 210));
                dotAt(16, 19, withAlpha(p.accent2, 210));
            }
            for (int i = 0; i < 16; ++i) {
                int x = 4 + static_cast<int>(hash2(i, 35, seed) % 24);
                int y = 4 + static_cast<int>(hash2(i, 36, seed) % 24);
                dotAt(x, y, (i % 3 == 0) ? withAlpha(p.floorHi, 140) : withAlpha(p.floorA, 130));
            }
            break;
        }
        case WallStyle::Coral: {
            rect(a, 0, 0, 31, 31, p.floorA);
            // Soft living seabed with coral pads.
            ellipse(a, 9.0f, 10.0f, 8.2f, 6.2f, p.floorB);
            ellipse(a, 8.0f, 9.2f, 5.6f, 3.7f, withAlpha(p.floorHi, 175), true);
            ellipse(a, 23.0f, 22.0f, 7.2f, 5.2f, p.floorB);
            ellipse(a, 22.0f, 21.2f, 4.4f, 2.8f, withAlpha(p.floorHi, 160), true);
            ellipse(a, 24.0f, 8.0f, 4.4f, 3.4f, withAlpha(p.floorB, 220), true);
            ellipse(a, 8.0f, 25.0f, 4.6f, 3.4f, withAlpha(p.floorB, 210), true);
            circle(a, 10.0f, 9.0f, 2.0f, withAlpha(p.accent, 215), true);
            circle(a, 9.4f, 8.4f, 0.9f, p.accent2, true);
            circle(a, 23.0f, 22.0f, 1.8f, withAlpha(p.accent, 185), true);
            dotAt(22, 21, p.accent2);
            circle(a, 8.0f, 25.0f, 1.4f, withAlpha(p.accent, 140), true);
            for (int k = 0; k < 4; ++k) {
                float bx = 17.0f + k * 2.6f;
                line(a, static_cast<int>(bx), 19, static_cast<int>(bx + 0.8f), 14 - k, p.floorHi, 1);
                dotAt(static_cast<int>(bx + 0.8f), 13 - k, withAlpha(p.accent2, 185));
            }
            for (int i = 0; i < 22; ++i) {
                int x = static_cast<int>(hash2(i, 37, seed) % 32);
                int y = static_cast<int>(hash2(i, 38, seed) % 32);
                dotAt(x, y, (i % 2) ? withAlpha(p.floorHi, 155) : withAlpha(p.floorA, 210));
            }
            break;
        }
        case WallStyle::Crystal: {
            rect(a, 0, 0, 31, 31, p.floorA);
            // Calm faceted floor, so creatures and cyan crystals stand out.
            tri(a, 15.0f, 2.0f, 2.0f, 15.0f, 18.0f, 20.0f, p.floorB);
            tri(a, 30.0f, 11.0f, 15.0f, 30.0f, 14.0f, 16.0f, mixColor(p.floorA, p.floorB, 0.6f));
            tri(a, 30.0f, 11.0f, 30.0f, 28.0f, 15.0f, 30.0f, mixColor(p.floorA, p.floorB, 0.3f));
            tri(a, 15.0f, 2.0f, 18.0f, 20.0f, 25.0f, 12.0f, withAlpha(p.floorHi, 95), true);
            line(a, 15, 2, 2, 15, p.floorHi, 1);
            line(a, 15, 2, 25, 12, withAlpha(p.floorHi, 180), 1);
            line(a, 2, 15, 18, 20, withAlpha(K, 150), 1, true);
            line(a, 15, 30, 14, 16, withAlpha(K, 150), 1, true);
            line(a, 30, 11, 15, 30, withAlpha(K, 150), 1, true);
            line(a, 22, 20, 28, 25, withAlpha(p.accent, 170), 1, true);
            addGlow(a, 28.0f, 25.0f, 5.0f, withAlpha(p.accent, 80), 1.0f);
            dotAt(28, 25, p.accent2);
            diamond(a, 7.0f, 24.0f, 3.2f, 4.4f, p.floorA);
            diamond(a, 7.0f, 24.0f, 1.5f, 2.3f, withAlpha(p.accent, 180), true);
            for (int i = 0; i < 16; ++i) {
                int x = static_cast<int>(hash2(i, 39, seed) % 32);
                int y = static_cast<int>(hash2(i, 40, seed) % 32);
                dotAt(x, y, withAlpha(p.floorHi, 140));
            }
            break;
        }
        case WallStyle::Ship: {
            rect(a, 0, 0, 31, 31, p.floorA);
            for (int row = 0; row < 2; ++row) {
                for (int col = 0; col < 2; ++col) {
                    int x0 = col * 16, y0 = row * 16;
                    Color base = ((row + col) % 2) ? p.floorA : mixColor(p.floorA, p.floorB, 0.55f);
                    rect(a, x0, y0, x0 + 15, y0 + 15, p.floorA);
                    rect(a, x0 + 1, y0 + 1, x0 + 14, y0 + 14, base);
                    rect(a, x0 + 1, y0 + 1, x0 + 14, y0 + 2, withAlpha(p.floorHi, 190));
                    rect(a, x0 + 1, y0 + 1, x0 + 2, y0 + 14, withAlpha(p.floorHi, 130));
                    rect(a, x0 + 1, y0 + 13, x0 + 14, y0 + 14, withAlpha(K, 160));
                    rect(a, x0 + 13, y0 + 1, x0 + 14, y0 + 14, withAlpha(K, 125));
                    dotAt(x0 + 4, y0 + 4, p.floorHi);
                    dotAt(x0 + 11, y0 + 11, p.floorHi);
                    line(a, x0 + 5, y0 + 8, x0 + 10, y0 + 8, withAlpha(K, 150), 1, true);
                    line(a, x0 + 5, y0 + 9, x0 + 10, y0 + 9, withAlpha(p.floorHi, 85), 1, true);
                }
            }
            dotAt(15, 15, withAlpha(p.accent, 200));
            dotAt(16, 16, withAlpha(p.accent, 150));
            if (seed % 2 == 0) {
                rect(a, 20, 20, 24, 20, withAlpha(p.accent2, 180), true);
                dotAt(11, 11, withAlpha(p.accent, 190));
            }
            break;
        }
        case WallStyle::Core:
        default: {
            rect(a, 0, 0, 31, 31, p.floorA);
            rect(a, 3, 3, 28, 28, p.floorB);
            rect(a, 3, 3, 28, 4, p.floorHi);
            rect(a, 3, 3, 4, 28, withAlpha(p.floorHi, 150));
            rect(a, 3, 27, 28, 28, withAlpha(K, 155));
            rect(a, 27, 3, 28, 28, withAlpha(K, 130));
            rect(a, 5, 5, 26, 26, withAlpha(p.floorA, 155), true);
            rect(a, 8, 8, 8, 23, withAlpha(p.accent, 150), true);
            rect(a, 23, 8, 23, 23, withAlpha(p.accent, 115), true);
            line(a, 9, 9, 22, 9, withAlpha(p.accent, 125), 1, true);
            line(a, 9, 22, 22, 22, withAlpha(p.accent, 100), 1, true);
            diamond(a, 15.5f, 15.5f, 4.8f, 4.8f, p.floorA);
            diamond(a, 15.5f, 15.5f, 3.5f, 3.5f, withAlpha(p.accent, 165), true);
            diamond(a, 15.5f, 15.5f, 1.7f, 1.7f, withAlpha(p.accent2, 235), true);
            addGlow(a, 15.5f, 15.5f, 9.0f, withAlpha(p.accent, 65), 1.0f);
            for (int k = 0; k < 4; ++k) {
                int bx = (k % 2) ? 24 : 6;
                int by = (k / 2) ? 24 : 6;
                dotAt(bx, by, p.accent2);
                dotAt(bx + 1, by, withAlpha(p.accent, 170));
            }
            for (int i = 0; i < 10; ++i) {
                int x = static_cast<int>(hash2(i, 41, seed) % 32);
                int y = static_cast<int>(hash2(i, 42, seed) % 32);
                dotAt(x, y, withAlpha(p.floorHi, 130));
            }
            break;
        }
    }
}

void drawWallBase(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed) {
    rect(a, 0, 0, 31, 31, p.wallA);
    // Deep shadow edges.
    rect(a, 0, 0, 31, 1, withAlpha(K, 120), true);
    rect(a, 0, 0, 1, 31, withAlpha(K, 100), true);
    switch (style) {
        case WallStyle::Rock: {
            // Pile of boulders.
            for (int i = 0; i < 4; ++i) {
                float cx = 7.0f + (i % 2) * 16.0f + static_cast<float>((seed >> (i * 3)) % 5) - 2.0f;
                float cy = 8.0f + (i / 2) * 14.0f + static_cast<float>((seed >> (i * 2)) % 3);
                float rx = 7.0f + static_cast<float>((seed >> (i + 4)) % 3);
                float ry = 5.5f + static_cast<float>((seed >> (i + 6)) % 2);
                ellipse(a, cx, cy, rx + 1.2f, ry + 1.2f, p.wallA);
                ellipse(a, cx, cy, rx, ry, p.wallB);
                ellipse(a, cx - 1.4f, cy - 1.2f, rx * 0.6f, ry * 0.5f, p.wallHi);
                ellipse(a, cx - 1.8f, cy - 1.6f, rx * 0.32f, ry * 0.22f, withAlpha(p.wallHi, 255));
                line(a, static_cast<int>(cx + 1), static_cast<int>(cy + 1),
                     static_cast<int>(cx + rx * 0.6f), static_cast<int>(cy + ry * 0.6f), p.wallA, 1);
                dot(a, static_cast<int>(cx + 2), static_cast<int>(cy - 1), withAlpha(p.wallHi, 190));
            }
            for (int i = 0; i < 12; ++i) {
                int x = static_cast<int>(hash2(i, 20, seed) % 30) + 1;
                int y = static_cast<int>(hash2(i, 21, seed) % 30) + 1;
                dot(a, x, y, withAlpha(p.wallA, 200), true);
            }
            break;
        }
        case WallStyle::Volcanic: {
            for (int i = 0; i < 3; ++i) {
                float cx = 6.0f + i * 10.0f + static_cast<float>((seed >> (i * 2)) % 4);
                float cy = 18.0f - static_cast<float>((seed >> (i * 3)) % 8);
                tri(a, cx, cy - 12.0f, cx - 8.0f, cy + 8.0f, cx + 8.0f, cy + 8.0f, p.wallA);
                tri(a, cx, cy - 10.0f, cx - 6.0f, cy + 5.0f, cx + 5.0f, cy + 6.0f, p.wallB);
                tri(a, cx - 0.5f, cy - 9.0f, cx - 4.2f, cy + 3.0f, cx + 0.5f, cy + 4.0f, p.wallHi);
            }
            line(a, 4, 25, 12, 20, withAlpha(p.accent, 170), 1, true);
            line(a, 12, 20, 18, 26, withAlpha(p.accent, 100), 1, true);
            line(a, 20, 7, 27, 14, withAlpha(p.accent, 130), 1, true);
            dot(a, 12, 20, withAlpha(p.accent2, 220), true);
            dot(a, 20, 7, withAlpha(p.accent, 200), true);
            rect(a, 0, 24, 31, 31, withAlpha(K, 80), true);
            break;
        }
        case WallStyle::Ruins: {
            // Large slabs with seams, rivets and a rune panel.
            int split = 10 + static_cast<int>((seed >> 3) % 10);
            rect(a, 0, 0, 31, split, p.wallB);
            rect(a, 0, split + 1, 31, 31, p.wallA);
            rect(a, 0, 0, 31, 3, p.wallHi);
            rect(a, 0, 0, 2, split, p.wallHi);
            rect(a, 0, split, 31, split, K);
            rect(a, 0, split + 1, 31, split + 1, withAlpha(p.wallHi, 130));
            int vs = 8 + static_cast<int>((seed >> 5) % 16);
            rect(a, vs, 0, vs, split, withAlpha(K, 170));
            rect(a, vs + 1, 4, vs + 1, split - 1, withAlpha(p.wallHi, 70));
            for (int i = 0; i < 4; ++i) {
                dot(a, 4 + i * 8, 4, withAlpha(p.wallHi, 200));
                dot(a, 4 + i * 8, split + 5, withAlpha(p.wallHi, 150));
            }
            // Faint rune.
            if (seed % 2 == 0) {
                int rx = 12 + static_cast<int>((seed >> 7) % 8);
                int ry = split + 7;
                line(a, rx, ry, rx + 4, ry, withAlpha(p.accent, 150), 1, true);
                line(a, rx + 2, ry - 3, rx + 2, ry + 3, withAlpha(p.accent, 130), 1, true);
                dot(a, rx + 4, ry, withAlpha(p.accent2, 170), true);
            }
            rect(a, 0, 30, 31, 31, K);
            break;
        }
        case WallStyle::Coral: {
            // Branching coral tubes.
            for (int i = 0; i < 4; ++i) {
                float bx = 5.0f + i * 7.5f + static_cast<float>((seed >> (i * 2)) % 3);
                float by = 30.0f;
                float tx = bx + ((i % 2) ? 2.5f : -2.0f);
                float ty = 10.0f + static_cast<float>((seed >> (i + 5)) % 8);
                line(a, static_cast<int>(bx), static_cast<int>(by), static_cast<int>(tx), static_cast<int>(ty), K, 6);
                line(a, static_cast<int>(bx), static_cast<int>(by), static_cast<int>(tx), static_cast<int>(ty), p.wallB, 4);
                line(a, static_cast<int>(bx) - 1, static_cast<int>(by), static_cast<int>(tx) - 1,
                     static_cast<int>(ty), p.wallHi, 1);
                circle(a, tx, ty, 3.3f, K);
                circle(a, tx, ty, 2.5f, p.wallB);
                circle(a, tx - 0.5f, ty - 0.5f, 1.3f, p.accent);
                dot(a, static_cast<int>(tx), static_cast<int>(ty), withAlpha(p.accent2, 220), true);
                line(a, static_cast<int>(bx), static_cast<int>(by - 8), static_cast<int>(bx + 5), static_cast<int>(by - 13),
                     p.wallB, 2);
                dot(a, static_cast<int>(bx + 5), static_cast<int>(by - 13), p.accent);
            }
            rect(a, 3, 28, 28, 30, p.wallA);
            rect(a, 0, 30, 31, 31, K);
            break;
        }
        case WallStyle::Crystal: {
            // Faceted crystal spikes.
            for (int i = 0; i < 3; ++i) {
                float cx = 6.0f + i * 10.0f + static_cast<float>((seed >> (i * 3)) % 4);
                float top = 2.0f + static_cast<float>((seed >> (i * 2)) % 7);
                tri(a, cx, top, cx - 6.5f, 28.0f, cx + 6.0f, 30.0f, K);
                tri(a, cx, top + 2.0f, cx - 5.0f + 0.4f, 26.0f, cx + 0.5f, 28.0f, p.wallB);
                tri(a, cx, top + 2.0f, cx + 4.6f, 27.0f, cx + 0.5f, 28.0f, p.wallA);
                tri(a, cx - 0.5f, top + 3.0f, cx - 3.4f, 22.0f, cx - 0.5f, 24.0f, withAlpha(p.wallHi, 255));
                line(a, static_cast<int>(cx), static_cast<int>(top + 2), static_cast<int>(cx), 29, withAlpha(K, 170), 1, true);
                line(a, static_cast<int>(cx), static_cast<int>(top + 4), static_cast<int>(cx - 3), 22, withAlpha(p.wallHi, 160), 1, true);
                dot(a, static_cast<int>(cx), static_cast<int>(top + 6), withAlpha(p.accent2, 200), true);
                dot(a, static_cast<int>(cx - 2), 14, withAlpha(p.accent, 170), true);
            }
            rect(a, 0, 30, 31, 31, K);
            break;
        }
        case WallStyle::Ship: {
            // Panels, pipes and red emergency light.
            rect(a, 0, 0, 31, 31, p.wallA);
            rect(a, 1, 2, 30, 14, p.wallB);
            rect(a, 1, 2, 30, 3, p.wallHi);
            rect(a, 1, 16, 30, 29, p.wallB);
            rect(a, 1, 16, 30, 17, withAlpha(p.wallHi, 150));
            rect(a, 0, 15, 31, 16, K);
            rect(a, 0, 30, 31, 31, K);
            for (int i = 0; i < 4; ++i) {
                dot(a, 5 + i * 7, 5, withAlpha(p.wallHi, 200));
                dot(a, 5 + i * 7, 27, withAlpha(p.wallHi, 160));
            }
            // Vertical pipes.
            for (int i = 0; i < 2; ++i) {
                int x = 7 + i * 15;
                rect(a, x, 0, x + 2, 31, K);
                rect(a, x, 0, x + 1, 31, withAlpha(p.wallHi, 130), true);
                rect(a, x + 2, 0, x + 2, 31, withAlpha(K, 150), true);
                dot(a, x, 10, withAlpha(p.wallHi, 220));
                dot(a, x, 23, withAlpha(p.wallHi, 220));
            }
            // Light strip.
            if (seed % 3 == 0) {
                rect(a, 18, 20, 25, 21, withAlpha(p.accent, 160), true);
                addGlow(a, 22.0f, 21.0f, 6.0f, withAlpha(p.accent, 120), 1.0f);
            } else if (seed % 3 == 1) {
                rect(a, 19, 20, 24, 21, withAlpha(p.accent2, 150), true);
            }
            break;
        }
        case WallStyle::Core:
        default: {
            rect(a, 0, 0, 31, 31, p.wallA);
            rect(a, 2, 2, 29, 29, p.wallB);
            rect(a, 2, 2, 29, 3, p.wallHi);
            rect(a, 2, 2, 3, 29, withAlpha(p.wallHi, 180));
            rect(a, 2, 28, 29, 29, K);
            rect(a, 28, 2, 29, 29, withAlpha(K, 180));
            // Glowing inlays.
            rect(a, 7, 8, 8, 23, withAlpha(p.accent, 160), true);
            rect(a, 23, 8, 24, 23, withAlpha(p.accent, 120), true);
            line(a, 9, 9, 22, 9, withAlpha(p.accent, 110), 1, true);
            line(a, 9, 22, 22, 22, withAlpha(p.accent, 90), 1, true);
            rect(a, 13, 12, 18, 19, K);
            rect(a, 14, 13, 17, 18, withAlpha(p.accent, 150), true);
            rect(a, 15, 14, 16, 17, withAlpha(p.accent2, 230), true);
            addGlow(a, 16.0f, 16.0f, 8.0f, withAlpha(p.accent, 80), 1.0f);
            dot(a, 5, 5, withAlpha(p.accent2, 180), true);
            dot(a, 26, 26, withAlpha(p.accent2, 170), true);
            dot(a, 26, 5, withAlpha(p.accent, 160), true);
            dot(a, 5, 26, withAlpha(p.accent, 150), true);
            break;
        }
    }
}

PixelArt makeWaterTile(const Palette& p, uint32_t seed) {
    PixelArt a(32, 32);
    rect(a, 0, 0, 31, 31, p.waterA);
    for (int i = 0; i < 7; ++i) {
        int y = 3 + static_cast<int>((hash2(i, 1, seed) % 26));
        int x0 = static_cast<int>(hash2(i, 2, seed) % 20);
        int len = 5 + static_cast<int>(hash2(i, 3, seed) % 9);
        line(a, x0, y, x0 + len, y, withAlpha(p.waterB, 200), 1, true);
        line(a, x0 + 2, y + 1, x0 + len - 1, y + 1, withAlpha(p.accent, 55), 1, true);
        dot(a, x0 + len - 2, y - 1, withAlpha(p.accent, 110), true);
    }
    for (int i = 0; i < 8; ++i) {
        int x = static_cast<int>(hash2(i, 4, seed) % 32);
        int y = static_cast<int>(hash2(i, 5, seed) % 32);
        dot(a, x, y, withAlpha(p.accent, 70), true);
    }
    rect(a, 0, 31, 31, 31, withAlpha(K, 70), true);
    return a;
}

PixelArt makeAcidTile(const Palette& p, uint32_t seed) {
    PixelArt a(32, 32);
    rect(a, 0, 0, 31, 31, p.acidA);
    ellipse(a, 16.0f, 16.0f, 14.0f, 12.0f, withAlpha(p.acidB, 70), true);
    for (int i = 0; i < 5; ++i) {
        float cx = 5.0f + static_cast<float>(hash2(i, 6, seed) % 22);
        float cy = 5.0f + static_cast<float>(hash2(i, 7, seed) % 22);
        float r = 1.6f + static_cast<float>(hash2(i, 8, seed) % 3);
        circle(a, cx, cy, r + 0.8f, withAlpha(p.acidA, 230));
        circle(a, cx, cy, r, p.acidB);
        circle(a, cx - 0.5f, cy - 0.5f, r * 0.45f, withAlpha(p.accent2, 200), true);
        dot(a, static_cast<int>(cx), static_cast<int>(cy - r - 1), withAlpha(p.accent2, 160), true);
    }
    for (int i = 0; i < 12; ++i) {
        int x = static_cast<int>(hash2(i, 9, seed) % 32);
        int y = static_cast<int>(hash2(i, 10, seed) % 32);
        dot(a, x, y, withAlpha(p.acidB, 180), true);
    }
    line(a, 3, 6, 9, 4, withAlpha(p.accent2, 70), 1, true);
    line(a, 20, 26, 28, 24, withAlpha(p.accent2, 60), 1, true);
    rect(a, 0, 31, 31, 31, withAlpha(K, 85), true);
    return a;
}

PixelArt makeVentTile(const Palette& p, uint32_t seed) {
    PixelArt a(32, 32);
    rect(a, 0, 0, 31, 31, p.wallA);
    ellipse(a, 16.0f, 18.0f, 11.0f, 10.0f, p.wallB);
    ellipse(a, 16.0f, 16.0f, 8.5f, 7.5f, p.wallHi);
    ellipse(a, 16.0f, 17.0f, 6.0f, 5.2f, K);
    ellipse(a, 16.0f, 17.5f, 4.4f, 3.7f, p.accent);
    ellipse(a, 15.5f, 17.0f, 2.6f, 2.0f, p.accent2);
    addGlow(a, 16.0f, 17.0f, 12.5f, withAlpha(p.accent, 70), 1.0f);
    // Magma cracks.
    line(a, 4, 8, 9, 11, withAlpha(p.accent, 180), 1, true);
    line(a, 9, 11, 12, 17, withAlpha(p.accent, 110), 1, true);
    line(a, 22, 6, 25, 12, withAlpha(p.accent, 160), 1, true);
    line(a, 25, 12, 28, 15, withAlpha(p.accent, 90), 1, true);
    dot(a, 6, 21, withAlpha(p.accent2, 160), true);
    dot(a, 26, 24, withAlpha(p.accent, 170), true);
    dot(a, 16, 4, withAlpha(p.accent2, 150), true);
    rect(a, 0, 30, 31, 31, K);
    return a;
}

PixelArt makeLavaTile(const Palette& p, uint32_t seed, int variant) {
    (void)p;
    PixelArt a(32, 32);
    // Cooled basalt floor.
    rect(a, 0, 0, 31, 31, rgba(36, 12, 12, 255));
    // Molten pools of different sizes and temperatures.
    const int pools = 5 + (variant % 2);
    for (int i = 0; i < pools; ++i) {
        float cx = 4.0f + static_cast<float>(hash2(i, 61, seed) % 24);
        float cy = 4.0f + static_cast<float>(hash2(i, 62, seed) % 24);
        float rx = 3.0f + static_cast<float>(hash2(i, 63, seed) % 7);
        float ry = 2.0f + static_cast<float>(hash2(i, 64, seed) % 5);
        ellipse(a, cx, cy, rx + 1.4f, ry + 1.1f, rgba(132, 34, 10, 190), true);
        ellipse(a, cx, cy, rx, ry, rgba(226, 74, 14, 220), true);
        ellipse(a, cx - rx * 0.2f, cy - ry * 0.2f, rx * 0.55f, ry * 0.5f, rgba(255, 150, 28, 230), true);
        ellipse(a, cx - rx * 0.28f, cy - ry * 0.28f, std::max(0.8f, rx * 0.28f), std::max(0.8f, ry * 0.26f),
                rgba(255, 230, 108, 245), true);
    }
    // Cooled crust islands layered over the molten surface.
    const int plates = 5 - (variant % 2);
    for (int i = 0; i < plates; ++i) {
        float cx = 3.0f + static_cast<float>(hash2(i, 65, seed) % 26);
        float cy = 3.0f + static_cast<float>(hash2(i, 66, seed) % 26);
        float rx = 4.0f + static_cast<float>(hash2(i, 67, seed) % 6);
        float ry = 3.0f + static_cast<float>(hash2(i, 68, seed) % 5);
        for (int j = 0; j < 3; ++j) {
            float ox = static_cast<float>(hash2(i * 3 + j, 69, seed) % 5) - 2.0f;
            float oy = static_cast<float>(hash2(i * 3 + j, 70, seed) % 5) - 2.0f;
            ellipse(a, cx + ox, cy + oy, std::max(1.2f, rx - j * 0.9f), std::max(1.0f, ry - j * 0.5f),
                    rgba(34, 12, 12, 255), false);
        }
        ellipse(a, cx - 0.5f, cy - 0.5f, std::max(1.0f, rx * 0.5f), std::max(1.0f, ry * 0.42f),
                rgba(64, 20, 15, 190), true);
        if ((hash2(i, 71, seed) % 100) < 80) {
            int x0 = static_cast<int>(cx - rx * 0.65f);
            int x1 = static_cast<int>(cx + rx * 0.65f);
            int y0 = static_cast<int>(cy + ((i % 2) ? -1.0f : 1.0f) * ry * 0.2f);
            line(a, x0, y0, x1, y0 + static_cast<int>(hash2(i, 72, seed) % 3) - 1, rgba(255, 96, 20, 200), 1, true);
        }
    }
    // Jagged glowing fissures between plates.
    for (int i = 0; i < 5; ++i) {
        int x0 = static_cast<int>(2 + hash2(i, 73, seed) % 28);
        int y0 = static_cast<int>(2 + hash2(i, 74, seed) % 28);
        int x1 = clampInt(x0 + static_cast<int>(hash2(i, 75, seed) % 9) - 4, 1, 30);
        int y1 = clampInt(y0 + static_cast<int>(hash2(i, 76, seed) % 9) - 4, 1, 30);
        line(a, x0, y0, x1, y1, rgba(255, 84, 16, 220), 2, true);
        line(a, x0, y0, x1, y1, rgba(255, 206, 86, 190), 1, true);
    }
    // Short drips and stalactites of lava, never full-height curtains.
    const int drips = 1 + (variant % 2);
    for (int i = 0; i < drips; ++i) {
        int x = static_cast<int>(4 + hash2(i, 77, seed) % 24);
        int y0 = static_cast<int>(2 + hash2(i, 78, seed) % 12);
        int len = 5 + static_cast<int>(hash2(i, 79, seed) % 10);
        int y1 = std::min(31, y0 + len);
        int x1 = clampInt(x + static_cast<int>(hash2(i, 80, seed) % 5) - 2, 1, 30);
        line(a, x, y0, x1, y1, rgba(180, 44, 10, 230), 3, true);
        line(a, x, y0, x1, y1, rgba(255, 118, 22, 240), 2, true);
        line(a, x, y0, x1, y1, rgba(255, 224, 104, 235), 1, true);
        circle(a, static_cast<float>(x1), static_cast<float>(y1), 1.4f, rgba(255, 176, 42, 240), true);
    }
    // Bubbles, sparks and flecks of cooled rock.
    for (int i = 0; i < 12; ++i) {
        float cx = 2.0f + static_cast<float>(hash2(i, 81, seed) % 28);
        float cy = 2.0f + static_cast<float>(hash2(i, 82, seed) % 28);
        float r = 0.6f + static_cast<float>(hash2(i, 83, seed) % 2);
        circle(a, cx, cy, r + 0.6f, rgba(255, 104, 18, 150), true);
        circle(a, cx, cy, r, rgba(255, 216, 94, 230), true);
    }
    for (int i = 0; i < 16; ++i) {
        int x = static_cast<int>(hash2(i, 84, seed) % 32);
        int y = static_cast<int>(hash2(i, 85, seed) % 32);
        dot(a, x, y, rgba(32, 10, 9, 150), true);
    }
    addGlow(a, 16.0f, 16.0f, 13.0f, withAlpha(rgba(255, 104, 22, 255), 38), 1.0f);
    return a;
}

PixelArt makeVoidTile(const Palette& p, uint32_t seed) {
    PixelArt a(32, 32);
    rect(a, 0, 0, 31, 31, p.voidA);
    for (int i = 0; i < 8; ++i) {
        int x = static_cast<int>(hash2(i, 30, seed) % 32);
        int y = static_cast<int>(hash2(i, 31, seed) % 32);
        Color col = i % 3 == 0 ? withAlpha(p.accent, 70) : withAlpha(p.voidB, 220);
        dot(a, x, y, col, true);
    }
    // Faint grid so unexplored darkness doesn't look flat.
    for (int i = 0; i < 32; i += 8) {
        line(a, i, 0, i, 31, withAlpha(p.voidB, 80), 1, true);
        line(a, 0, i, 31, i, withAlpha(p.voidB, 70), 1, true);
    }
    return a;
}

// ---------------------------------------------------------------------------
// Extra tile variants, decals and drifting debris
// ---------------------------------------------------------------------------

// Jagged crack drawn in short jittered segments: dark cut, soft shadow and a
// chipped highlight along the upper-left edge.
void crackDetail(PixelArt& a, uint32_t seed, float x0, float y0, float x1, float y1, Color ink, Color hi,
                 int salt = 0) {
    const int segs = 4;
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
    float nx = -dy / len, ny = dx / len;
    float px = x0, py = y0;
    for (int i = 1; i <= segs; ++i) {
        float u = static_cast<float>(i) / static_cast<float>(segs);
        float jitter = (rnd01(i, 91 + salt, seed) - 0.5f) * 3.6f * (i == segs ? 0.25f : 1.0f);
        float qx = x0 + dx * u + nx * jitter;
        float qy = y0 + dy * u + ny * jitter;
        int ix0 = static_cast<int>(std::lround(px)), iy0 = static_cast<int>(std::lround(py));
        int ix1 = static_cast<int>(std::lround(qx)), iy1 = static_cast<int>(std::lround(qy));
        line(a, ix0, iy0, ix1, iy1, withAlpha(ink, 235), 1, true);
        line(a, ix0 + 1, iy0 + 1, ix1 + 1, iy1 + 1, withAlpha(ink, 120), 1, true);
        line(a, ix0 - 1, iy0 - 1, ix1 - 1, iy1 - 1, withAlpha(hi, 85), 1, true);
        if (i == 2) {
            float bx = qx + nx * 4.5f, by = qy + ny * 4.5f;
            line(a, ix1, iy1, static_cast<int>(std::lround(bx)), static_cast<int>(std::lround(by)),
                 withAlpha(ink, 200), 1, true);
        }
        px = qx;
        py = qy;
    }
}

void pebbleDetail(PixelArt& a, uint32_t seed, float cx, float cy, float rx, float ry, Color base, Color hi,
                  Color ink) {
    ellipse(a, cx + 0.6f, cy + ry * 0.55f, rx + 0.6f, ry * 0.7f, withAlpha(ink, 150), true);
    ellipse(a, cx, cy, rx + 0.6f, ry + 0.6f, withAlpha(K, 210), true);
    ellipse(a, cx, cy, rx, ry, base);
    ellipse(a, cx - rx * 0.28f, cy - ry * 0.32f, std::max(0.6f, rx * 0.46f), std::max(0.5f, ry * 0.4f),
            withAlpha(hi, 220), true);
    dot(a, static_cast<int>(std::lround(cx + rx * 0.45f)), static_cast<int>(std::lround(cy + ry * 0.35f)),
        withAlpha(ink, 160), true);
    (void)seed;
}

void techPanelBase(PixelArt& a, const Palette& p, int inset, Color face) {
    rect(a, 0, 0, 31, 31, p.wallA);
    rect(a, inset, inset, 31 - inset, 31 - inset, face);
    rect(a, inset, inset, 31 - inset, inset + 1, p.wallHi);
    rect(a, inset, inset, inset + 1, 31 - inset, withAlpha(p.wallHi, 170));
    rect(a, inset, 30 - inset, 31 - inset, 31 - inset, withAlpha(K, 190));
    rect(a, 30 - inset, inset, 31 - inset, 31 - inset, withAlpha(K, 150));
    dot(a, inset + 3, inset + 3, withAlpha(p.wallHi, 205));
    dot(a, 28 - inset, inset + 3, withAlpha(p.wallHi, 185));
    dot(a, inset + 3, 28 - inset, withAlpha(p.wallHi, 175));
    dot(a, 28 - inset, 28 - inset, withAlpha(p.wallHi, 155));
}

void boulderDetail(PixelArt& a, const Palette& p, uint32_t seed, float cx, float cy, float rx, float ry) {
    ellipse(a, cx + 0.8f, cy + 1.2f, rx + 0.9f, ry + 0.9f, withAlpha(K, 210), true);
    ellipse(a, cx, cy, rx, ry, p.wallB);
    ellipse(a, cx - rx * 0.28f, cy - ry * 0.32f, rx * 0.62f, ry * 0.52f, p.wallHi);
    ellipse(a, cx - rx * 0.36f, cy - ry * 0.4f, rx * 0.28f, ry * 0.22f, withAlpha(p.wallHi, 255));
    crackDetail(a, seed, cx - rx * 0.2f, cy - ry * 0.1f, cx + rx * 0.35f, cy + ry * 0.45f,
                mixColor(p.wallA, K, 0.45f), p.wallHi);
    for (int i = 0; i < 5; ++i) {
        int px = static_cast<int>(std::lround(cx + (rnd01(i, 301, seed) - 0.5f) * rx * 1.45f));
        int py = static_cast<int>(std::lround(cy + (rnd01(i, 302, seed) - 0.2f) * ry * 1.25f));
        dot(a, px, py, withAlpha(p.wallA, 180), true);
    }
}

void crystalSpireDetail(PixelArt& a, const Palette& p, uint32_t seed, float cx, float top, float baseY,
                        float halfW) {
    tri(a, cx, top, cx - halfW - 1.5f, baseY, cx + halfW + 1.5f, baseY, withAlpha(K, 230), true);
    tri(a, cx, top + 1.2f, cx - halfW, baseY - 1.0f, cx + 0.4f, baseY - 1.0f, p.wallB);
    tri(a, cx, top + 1.2f, cx + 0.4f, baseY - 1.0f, cx + halfW, baseY - 1.0f, p.wallA);
    tri(a, cx - 0.6f, top + 2.0f, cx - halfW * 0.62f, baseY - 5.0f, cx - 0.6f, baseY - 3.5f,
        withAlpha(p.wallHi, 235), true);
    line(a, static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(top + 2.0f)),
         static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(baseY)), withAlpha(K, 150), 1, true);
    (void)seed;
    dot(a, static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(top + 4.0f)),
        withAlpha(p.accent2, 220), true);
}

void coralHeadDetail(PixelArt& a, const Palette& p, uint32_t seed, float cx, float cy) {
    ellipse(a, cx + 0.5f, cy + 1.0f, 13.2f, 11.5f, withAlpha(K, 205), true);
    ellipse(a, cx, cy, 12.4f, 10.8f, p.wallB);
    ellipse(a, cx - 3.0f, cy - 3.5f, 7.0f, 5.0f, p.wallHi);
    for (int i = 0; i < 10; ++i) {
        float ang = rnd01(i, 311, seed) * 6.2831853f;
        float rad = std::sqrt(rnd01(i, 312, seed)) * 7.5f;
        int x = static_cast<int>(std::lround(cx + std::cos(ang) * rad));
        int y = static_cast<int>(std::lround(cy + std::sin(ang) * rad * 0.7f));
        dot(a, x, y, withAlpha((i % 2) ? p.accent : p.accent2, 220), true);
        if (i % 3 == 0)
            circle(a, static_cast<float>(x), static_cast<float>(y), 1.2f, withAlpha(p.accent, 140), true);
    }
    addGlow(a, cx, cy, 11.0f, withAlpha(p.accent, 38), 1.0f);
}

void drawFloorAlt(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed, int variant) {
    const bool tech = style == WallStyle::Ruins || style == WallStyle::Ship || style == WallStyle::Core;
    const Color ink = mixColor(p.floorA, K, 0.55f);
    auto D = [&](int x, int y, Color c) { dot(a, x, y, c, true); };
    switch (variant) {
        case 0: {
            // Long weathered slab with a crack and chipped corners.
            rect(a, 0, 0, 31, 31, p.floorA);
            rect(a, 1, 1, 30, 30, mixColor(p.floorB, p.floorA, 0.25f));
            rect(a, 1, 1, 30, 2, withAlpha(p.floorHi, 150));
            rect(a, 1, 29, 30, 30, withAlpha(K, 120));
            rect(a, 29, 1, 30, 30, withAlpha(K, 90));
            if (tech) {
                line(a, 16, 1, 16, 30, withAlpha(K, 120), 1, true);
                for (int k = 0; k < 4; ++k) {
                    int bx = (k % 2) ? 25 : 5;
                    int by = (k / 2) ? 24 : 6;
                    dot(a, bx, by, withAlpha(p.floorHi, 200), true);
                    dot(a, bx + 1, by + 1, withAlpha(K, 150), true);
                }
            }
            crackDetail(a, seed, 4.0f + static_cast<float>(hash2(1, 201, seed) % 6),
                        2.0f + static_cast<float>(hash2(2, 202, seed) % 4),
                        22.0f + static_cast<float>(hash2(3, 203, seed) % 6),
                        28.0f - static_cast<float>(hash2(4, 204, seed) % 4), ink, p.floorHi);
            for (int i = 0; i < 6; ++i)
                D(2 + static_cast<int>(hash2(i, 205, seed) % 28),
                  2 + static_cast<int>(hash2(i, 206, seed) % 28),
                  withAlpha((i & 1) ? p.floorHi : K, 110));
            break;
        }
        case 1: {
            // Scattered fragments: pebbles on natural floors, scrap and lights on decks.
            rect(a, 0, 0, 31, 31, mixColor(p.floorA, K, 0.12f));
            for (int i = 0; i < 18; ++i)
                D(static_cast<int>(hash2(i, 211, seed) % 32),
                  static_cast<int>(hash2(i, 212, seed) % 32),
                  withAlpha((i % 3) ? p.floorA : p.floorB, 150));
            if (tech) {
                for (int i = 0; i < 4; ++i) {
                    int x = 5 + static_cast<int>(hash2(i, 213, seed) % 18);
                    int y = 5 + static_cast<int>(hash2(i, 214, seed) % 18);
                    tri(a, static_cast<float>(x), static_cast<float>(y),
                        static_cast<float>(x + 5), static_cast<float>(y + 2),
                        static_cast<float>(x + 2), static_cast<float>(y + 5),
                        withAlpha(mixColor(p.floorB, p.floorHi, 0.2f), 235), true);
                    dot(a, x + 1, y + 1, withAlpha(K, 180), true);
                }
                dot(a, 22, 21, withAlpha(p.accent2, 220), true);
                addGlow(a, 22.0f, 21.0f, 5.0f, withAlpha(p.accent2, 70), 1.0f);
            } else if (style == WallStyle::Coral) {
                for (int k = 0; k < 3; ++k) {
                    float cx = 8.0f + k * 7.0f;
                    float cy = 12.0f + static_cast<float>(hash2(k, 215, seed) % 9);
                    Color shell = mixColor(p.floorHi, p.accent, 0.25f);
                    arc(a, cx, cy, 3.6f, 205.0f, 335.0f, withAlpha(shell, 235), 2, true);
                    line(a, static_cast<int>(cx) - 3, static_cast<int>(cy),
                         static_cast<int>(cx), static_cast<int>(cy) + 4, withAlpha(p.floorA, 220), 1, true);
                    dot(a, static_cast<int>(cx) + 2, static_cast<int>(cy) - 1,
                        withAlpha(p.accent2, 220), true);
                }
                addGlow(a, 16.0f, 15.0f, 12.0f, withAlpha(p.accent, 28), 1.0f);
            } else if (style == WallStyle::Volcanic) {
                for (int i = 0; i < 7; ++i) {
                    float cx = 5.0f + static_cast<float>(hash2(i, 216, seed) % 22);
                    float cy = 5.0f + static_cast<float>(hash2(i, 217, seed) % 22);
                    float r = 1.2f + static_cast<float>(hash2(i, 218, seed) % 2);
                    circle(a, cx + 0.6f, cy + 0.6f, r + 0.3f, withAlpha(K, 160), true);
                    circle(a, cx, cy, r, mixColor(p.floorB, p.floorA, 0.3f), true);
                    circle(a, cx - 0.4f, cy - 0.4f, r * 0.4f, withAlpha(p.floorHi, 160), true);
                    if (i % 3 == 0) D(static_cast<int>(cx) + 1, static_cast<int>(cy), p.accent);
                }
                addGlow(a, 16.0f, 16.0f, 10.0f, withAlpha(p.accent, 26), 1.0f);
            } else if (style == WallStyle::Crystal) {
                for (int i = 0; i < 6; ++i) {
                    float cx = 6.0f + static_cast<float>(hash2(i, 219, seed) % 20);
                    float cy = 6.0f + static_cast<float>(hash2(i, 220, seed) % 20);
                    float rx = 1.2f + static_cast<float>(hash2(i, 221, seed) % 2);
                    diamond(a, cx, cy, rx, rx * 1.6f, withAlpha(p.floorA, 220), true);
                    diamond(a, cx, cy - 0.3f, rx * 0.5f, rx * 0.9f,
                            withAlpha((i & 1) ? p.floorHi : p.accent, 170), true);
                }
            } else {
                for (int i = 0; i < 7; ++i) {
                    float cx = 5.0f + static_cast<float>(hash2(i, 222, seed) % 22);
                    float cy = 5.0f + static_cast<float>(hash2(i, 223, seed) % 22);
                    float rx = 1.4f + static_cast<float>(hash2(i, 224, seed) % 3);
                    float ry = 0.9f + static_cast<float>(hash2(i, 225, seed) % 2);
                    ellipse(a, cx + 0.6f, cy + 0.7f, rx + 0.4f, ry + 0.3f, withAlpha(K, 140), true);
                    ellipse(a, cx, cy, rx, ry, withAlpha(mixColor(p.floorB, p.floorHi, 0.35f), 240), true);
                    ellipse(a, cx - rx * 0.3f, cy - ry * 0.35f, rx * 0.45f, ry * 0.4f,
                            withAlpha(p.floorHi, 190), true);
                }
                for (int i = 0; i < 5; ++i)
                    D(6 + static_cast<int>(hash2(i, 226, seed) % 20),
                      6 + static_cast<int>(hash2(i, 227, seed) % 20), withAlpha(p.accent2, 180));
                addGlow(a, 16.0f, 16.0f, 11.0f, withAlpha(p.accent, 30), 1.0f);
            }
            break;
        }
        case 2: {
            // Luminous growth or powered detail cluster.
            rect(a, 0, 0, 31, 31, p.floorA);
            if (tech) {
                rect(a, 3, 3, 28, 28, mixColor(p.floorA, p.floorB, 0.65f));
                rect(a, 3, 3, 28, 4, withAlpha(p.floorHi, 160));
                rect(a, 3, 27, 28, 28, withAlpha(K, 140));
                if (style == WallStyle::Ship) {
                    rect(a, 6, 14, 25, 17, withAlpha(K, 160), true);
                    rect(a, 7, 15, 24, 16, withAlpha(p.accent, 180), true);
                    addGlow(a, 15.5f, 16.0f, 9.0f, withAlpha(p.accent, 75), 1.0f);
                } else if (style == WallStyle::Core) {
                    line(a, 15, 5, 15, 26, withAlpha(p.accent, 160), 1, true);
                    line(a, 5, 16, 26, 16, withAlpha(p.accent, 120), 1, true);
                    diamond(a, 15.5f, 16.0f, 4.0f, 4.0f, withAlpha(p.accent, 170), true);
                    diamond(a, 15.5f, 16.0f, 1.8f, 1.8f, withAlpha(p.accent2, 235), true);
                    addGlow(a, 15.5f, 16.0f, 11.0f, withAlpha(p.accent, 65), 1.0f);
                } else {
                    line(a, 10, 11, 21, 11, withAlpha(p.accent, 170), 2, true);
                    line(a, 15, 10, 15, 21, withAlpha(p.accent, 150), 1, true);
                    line(a, 11, 18, 20, 18, withAlpha(p.accent2, 170), 1, true);
                    diamond(a, 15.5f, 14.5f, 2.4f, 2.4f, withAlpha(p.accent2, 190), true);
                    addGlow(a, 15.5f, 15.0f, 10.0f, withAlpha(p.accent, 55), 1.0f);
                }
            } else {
                ellipse(a, 16.0f, 16.0f, 12.0f, 10.0f, withAlpha(mixColor(p.floorA, p.accent, 0.18f), 200),
                        true);
                for (int i = 0; i < 14; ++i) {
                    float ang = rnd01(i, 231, seed) * 6.2831853f;
                    float rad = std::sqrt(rnd01(i, 232, seed)) * 10.0f;
                    int x = static_cast<int>(16.0f + std::cos(ang) * rad);
                    int y = static_cast<int>(16.0f + std::sin(ang) * rad * 0.8f);
                    D(x, y, withAlpha((i % 3 == 0) ? p.accent2 : p.accent, 190));
                    if (i % 4 == 0) D(x + 1, y, withAlpha(p.floorHi, 150));
                }
                addGlow(a, 16.0f, 16.0f, 14.0f, withAlpha(p.accent, 48), 1.0f);
                if (style == WallStyle::Coral) {
                    for (int k = 0; k < 4; ++k) {
                        int x = 10 + k * 3;
                        int tx = x + ((k & 1) ? 1 : -1);
                        line(a, x, 22, tx, 15, withAlpha(mixColor(p.accent, p.floorHi, 0.3f), 190), 1, true);
                        D(tx, 14, withAlpha(p.accent2, 220));
                    }
                }
            }
            break;
        }
        default: {
            // Round basin / hatch / geode that reads differently from the slab grid.
            rect(a, 0, 0, 31, 31, p.floorA);
            for (int i = 0; i < 10; ++i)
                D(static_cast<int>(hash2(i, 241, seed) % 32),
                  static_cast<int>(hash2(i, 242, seed) % 32), withAlpha(p.floorB, 160));
            Color rim = tech ? mixColor(p.wallB, p.floorHi, 0.25f) : mixColor(p.floorB, p.floorHi, 0.2f);
            Color basin = mixColor(p.floorA, K, tech ? 0.25f : 0.1f);
            circle(a, 16.0f, 16.0f, 13.2f, withAlpha(K, 190), true);
            circle(a, 16.0f, 16.0f, 12.4f, rim, true);
            circle(a, 16.0f, 15.5f, 10.2f, basin, true);
            if (style == WallStyle::Volcanic) {
                // Cooled crust basin with only thin ember seams, so decoration
                // never reads as a live hazard vent.
                circle(a, 16.0f, 16.0f, 8.6f, rgba(75, 24, 16, 255), true);
                circle(a, 16.0f, 16.0f, 6.2f, rgba(38, 14, 14, 255), true);
                line(a, 11, 14, 16, 18, withAlpha(p.accent, 180), 1, true);
                line(a, 16, 18, 21, 13, withAlpha(p.accent, 150), 1, true);
                line(a, 16, 18, 17, 22, withAlpha(p.accent2, 160), 1, true);
                addGlow(a, 16.0f, 16.0f, 11.0f, withAlpha(p.accent, 34), 1.0f);
            } else if (style == WallStyle::Coral) {
                circle(a, 16.0f, 16.0f, 8.8f, withAlpha(mixColor(p.waterB, p.accent, 0.20f), 235), true);
                circle(a, 14.0f, 13.5f, 2.2f, withAlpha(p.accent2, 170), true);
                circle(a, 19.5f, 17.5f, 1.4f, withAlpha(p.accent2, 150), true);
                addGlow(a, 16.0f, 15.0f, 13.0f, withAlpha(p.accent2, 48), 1.0f);
            } else if (style == WallStyle::Crystal) {
                for (int k = 0; k < 5; ++k) {
                    float ang = k * 1.2566f + 0.3f;
                    line(a, 16, 16, static_cast<int>(16.0f + std::cos(ang) * 8.4f),
                         static_cast<int>(16.0f + std::sin(ang) * 8.4f),
                         withAlpha((k & 1) ? p.accent : p.floorHi, 170), 1, true);
                }
                circle(a, 16.0f, 16.0f, 3.0f, withAlpha(p.accent, 200), true);
                circle(a, 15.4f, 15.4f, 1.3f, withAlpha(p.accent2, 235), true);
                addGlow(a, 16.0f, 16.0f, 12.0f, withAlpha(p.accent, 55), 1.0f);
            } else if (tech) {
                circle(a, 16.0f, 16.0f, 5.6f, mixColor(p.floorA, p.floorB, 0.5f), true);
                circle(a, 16.0f, 16.0f, 3.2f, withAlpha(K, 230), true);
                circle(a, 16.0f, 16.0f, 1.4f, withAlpha(p.accent, 220), true);
                if (style == WallStyle::Core)
                    addGlow(a, 16.0f, 16.0f, 10.0f, withAlpha(p.accent, 60), 1.0f);
                for (int k = 0; k < 4; ++k) {
                    float ang = 0.785398f + k * 1.570796f;
                    D(static_cast<int>(std::lround(16.0f + std::cos(ang) * 11.0f)),
                      static_cast<int>(std::lround(16.0f + std::sin(ang) * 11.0f)),
                      withAlpha(p.floorHi, 200));
                }
            } else {
                circle(a, 16.0f, 16.0f, 8.8f, withAlpha(mixColor(p.floorA, p.floorB, 0.5f), 240), true);
                line(a, 11, 14, 16, 16, withAlpha(p.floorHi, 150), 1, true);
                line(a, 16, 16, 20, 12, withAlpha(p.floorHi, 110), 1, true);
                addGlow(a, 16.0f, 16.0f, 11.0f, withAlpha(p.accent, 35), 1.0f);
            }
            break;
        }
    }
}

void drawWallAlt(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed, int variant) {
    const bool tech = style == WallStyle::Ruins || style == WallStyle::Ship || style == WallStyle::Core;
    auto D = [&](int x, int y, Color c) { dot(a, x, y, c, true); };
    switch (variant) {
        case 0: {
            // One massive block: boulder, monolith, crystal, coral head or bulkhead.
            if (tech) {
                techPanelBase(a, p, 2, p.wallB);
                if (style == WallStyle::Ruins) {
                    line(a, 4, 16, 27, 16, withAlpha(K, 160), 1, true);
                    line(a, 16, 3, 16, 28, withAlpha(K, 130), 1, true);
                    if ((seed >> 2) % 2u == 0) {
                        line(a, 10, 10, 21, 10, withAlpha(p.accent, 150), 1, true);
                        line(a, 15, 7, 15, 20, withAlpha(p.accent, 130), 1, true);
                    }
                } else if (style == WallStyle::Ship) {
                    for (int k = 0; k < 3; ++k) {
                        rect(a, 8, 10 + k * 4, 23, 11 + k * 4, withAlpha(K, 200), true);
                        rect(a, 8, 11 + k * 4, 23, 11 + k * 4, withAlpha(p.wallHi, 70), true);
                    }
                } else {
                    rect(a, 9, 9, 22, 22, withAlpha(K, 180), true);
                    diamond(a, 15.5f, 15.5f, 4.6f, 4.6f, withAlpha(p.accent, 190), true);
                    diamond(a, 15.5f, 15.5f, 2.0f, 2.0f, withAlpha(p.accent2, 235), true);
                    addGlow(a, 15.5f, 15.5f, 10.0f, withAlpha(p.accent, 65), 1.0f);
                }
            } else if (style == WallStyle::Volcanic) {
                tri(a, 16, 1, 4, 30, 28, 30, withAlpha(K, 220), true);
                tri(a, 16, 3, 6, 29, 16, 29, p.wallB);
                tri(a, 16, 3, 16, 29, 26, 29, p.wallA);
                line(a, 16, 4, 16, 28, withAlpha(p.wallHi, 170), 1, true);
                line(a, 11, 17, 16, 21, withAlpha(p.accent, 220), 1, true);
                line(a, 16, 21, 21, 13, withAlpha(p.accent2, 210), 1, true);
                addGlow(a, 16.0f, 18.0f, 11.0f, withAlpha(p.accent, 55), 1.0f);
            } else if (style == WallStyle::Crystal) {
                crystalSpireDetail(a, p, seed, 16.0f, 1.0f, 30.0f, 11.0f);
                crystalSpireDetail(a, p, seed + 3u, 7.0f, 14.0f, 30.0f, 5.0f);
                crystalSpireDetail(a, p, seed + 5u, 25.0f, 11.0f, 30.0f, 5.0f);
                addGlow(a, 16.0f, 18.0f, 12.0f, withAlpha(p.accent, 48), 1.0f);
            } else if (style == WallStyle::Coral) {
                coralHeadDetail(a, p, seed, 16.0f, 17.0f);
            } else {
                boulderDetail(a, p, seed, 16.0f, 17.0f, 13.0f, 12.0f);
            }
            break;
        }
        case 1: {
            // Split face: twin blocks, columns or heads.
            if (tech) {
                techPanelBase(a, p, 1, p.wallB);
                rect(a, 15, 1, 16, 30, withAlpha(K, 190), true);
                rect(a, 17, 2, 17, 29, withAlpha(p.wallHi, 90), true);
                for (int k = 0; k < 3; ++k) {
                    D(5, 6 + k * 9, withAlpha(p.wallHi, 190));
                    D(27, 6 + k * 9, withAlpha(p.wallHi, 170));
                }
                if (style == WallStyle::Ruins) {
                    line(a, 8, 12, 12, 16, withAlpha(p.accent, 160), 1, true);
                    D(9, 17, withAlpha(p.accent2, 200));
                } else if (style == WallStyle::Ship) {
                    rect(a, 20, 10, 26, 12, withAlpha(p.accent, 170), true);
                    addGlow(a, 23.0f, 11.0f, 6.0f, withAlpha(p.accent, 70), 1.0f);
                } else {
                    D(9, 22, withAlpha(p.accent, 220));
                    D(22, 9, withAlpha(p.accent2, 210));
                }
            } else if (style == WallStyle::Volcanic) {
                for (int k = 0; k < 2; ++k) {
                    int x0 = k == 0 ? 2 : 17;
                    rect(a, x0, 6, x0 + 11, 29, p.wallB);
                    rect(a, x0, 6, x0 + 1, 29, p.wallHi);
                    rect(a, x0 + 11, 6, x0 + 11, 29, withAlpha(K, 180), true);
                    line(a, x0 + 6, 8, x0 + 5 + k, 27, withAlpha(p.wallA, 200), 1, true);
                    tri(a, static_cast<float>(x0), 7.0f, static_cast<float>(x0 + 5), 0.5f,
                        static_cast<float>(x0 + 11), 7.0f, withAlpha(K, 220), true);
                    tri(a, static_cast<float>(x0) + 1.0f, 7.0f, static_cast<float>(x0 + 5), 2.0f,
                        static_cast<float>(x0 + 10), 7.0f, p.wallB);
                }
                line(a, 14, 20, 18, 16, withAlpha(p.accent, 190), 1, true);
                addGlow(a, 16.0f, 18.0f, 8.0f, withAlpha(p.accent, 45), 1.0f);
            } else if (style == WallStyle::Crystal) {
                crystalSpireDetail(a, p, seed, 10.0f, 8.0f, 30.0f, 7.0f);
                crystalSpireDetail(a, p, seed + 1u, 22.0f, 4.0f, 30.0f, 6.0f);
            } else if (style == WallStyle::Coral) {
                for (int k = 0; k < 2; ++k) {
                    float cx = k == 0 ? 10.0f : 22.0f;
                    ellipse(a, cx, 18.0f, 8.2f, 10.0f, withAlpha(K, 190), true);
                    ellipse(a, cx, 18.0f, 7.4f, 9.2f, p.wallB);
                    ellipse(a, cx - 2.0f, 14.0f, 3.8f, 3.0f, p.wallHi);
                    for (int i = 0; i < 4; ++i) {
                        float ang = rnd01(i + k * 5, 321, seed) * 6.2831853f;
                        D(static_cast<int>(std::lround(cx + std::cos(ang) * 4.0f)),
                          static_cast<int>(std::lround(18.0f + std::sin(ang) * 5.0f)),
                          withAlpha((i & 1) ? p.accent : p.accent2, 220));
                    }
                }
            } else {
                boulderDetail(a, p, seed, 10.0f, 18.0f, 8.0f, 10.5f);
                boulderDetail(a, p, seed + 7u, 22.5f, 20.0f, 7.5f, 9.0f);
            }
            break;
        }
        case 2: {
            // Glowing fissure or powered strip.
            rect(a, 0, 0, 31, 31, p.wallA);
            if (tech) {
                techPanelBase(a, p, 2, p.wallB);
                if (style == WallStyle::Ruins) {
                    line(a, 6, 22, 13, 15, withAlpha(p.accent, 200), 1, true);
                    line(a, 13, 15, 24, 11, withAlpha(p.accent, 140), 1, true);
                    addGlow(a, 14.0f, 15.0f, 9.0f, withAlpha(p.accent, 55), 1.0f);
                } else if (style == WallStyle::Ship) {
                    for (int k = 0; k < 3; ++k)
                        rect(a, 6 + k * 7, 7, 10 + k * 7, 24, withAlpha(K, 150), true);
                    rect(a, 6, 14, 27, 16, withAlpha(K, 220), true);
                    rect(a, 7, 15, 26, 15, withAlpha(p.accent, 200), true);
                    addGlow(a, 16.5f, 15.0f, 10.0f, withAlpha(p.accent, 62), 1.0f);
                } else {
                    rect(a, 14, 4, 17, 27, withAlpha(p.accent, 150), true);
                    rect(a, 15, 5, 16, 26, withAlpha(p.accent2, 200), true);
                    addGlow(a, 15.5f, 16.0f, 11.0f, withAlpha(p.accent, 65), 1.0f);
                }
            } else if (style == WallStyle::Volcanic) {
                boulderDetail(a, p, seed, 16.0f, 17.0f, 12.5f, 12.0f);
                line(a, 7, 20, 14, 17, withAlpha(p.accent, 230), 2, true);
                line(a, 14, 17, 19, 22, withAlpha(p.accent, 190), 1, true);
                line(a, 19, 22, 25, 13, withAlpha(p.accent2, 200), 1, true);
                addGlow(a, 16.0f, 18.0f, 12.0f, withAlpha(p.accent, 70), 1.0f);
            } else if (style == WallStyle::Crystal) {
                crystalSpireDetail(a, p, seed, 16.0f, 2.0f, 30.0f, 10.0f);
                line(a, 11, 16, 16, 20, withAlpha(p.accent, 220), 1, true);
                line(a, 16, 20, 21, 12, withAlpha(p.accent2, 210), 1, true);
                addGlow(a, 16.0f, 17.0f, 12.0f, withAlpha(p.accent, 75), 1.0f);
            } else if (style == WallStyle::Coral) {
                coralHeadDetail(a, p, seed, 16.0f, 17.0f);
                line(a, 12, 24, 16, 13, withAlpha(p.accent2, 210), 1, true);
                line(a, 16, 13, 22, 9, withAlpha(p.accent, 200), 1, true);
                D(22, 8, withAlpha(p.accent2, 240));
                addGlow(a, 16.0f, 15.0f, 12.0f, withAlpha(p.accent, 55), 1.0f);
            } else {
                boulderDetail(a, p, seed, 16.0f, 17.0f, 13.0f, 12.0f);
                line(a, 8, 22, 15, 16, withAlpha(p.accent, 210), 1, true);
                line(a, 15, 16, 23, 12, withAlpha(p.accent, 160), 1, true);
                line(a, 15, 16, 14, 8, withAlpha(p.accent2, 180), 1, true);
                addGlow(a, 15.0f, 15.0f, 11.0f, withAlpha(p.accent, 55), 1.0f);
            }
            break;
        }
        default: {
            // Focal emblem, maw or energy node.
            if (tech) {
                techPanelBase(a, p, 3, mixColor(p.wallB, p.wallA, 0.2f));
                if (style == WallStyle::Ship) {
                    circle(a, 16.0f, 16.0f, 7.5f, withAlpha(K, 200), true);
                    circle(a, 16.0f, 16.0f, 6.2f, p.wallB, true);
                    if ((seed >> 1) % 2u == 0) {
                        circle(a, 16.0f, 16.0f, 3.0f, withAlpha(p.accent, 220), true);
                        addGlow(a, 16.0f, 16.0f, 10.0f, withAlpha(p.accent, 90), 1.0f);
                    } else {
                        line(a, 12, 16, 20, 16, withAlpha(p.wallHi, 180), 1, true);
                        line(a, 16, 12, 16, 20, withAlpha(p.wallHi, 180), 1, true);
                    }
                } else {
                    diamond(a, 15.5f, 15.5f, 7.0f, 7.0f, withAlpha(p.wallA, 230), true);
                    diamond(a, 15.5f, 15.5f, 5.0f, 5.0f, withAlpha(p.accent, 140), true);
                    diamond(a, 15.5f, 15.5f, 2.4f, 2.4f, withAlpha(p.accent2, 220), true);
                    addGlow(a, 15.5f, 15.5f, 11.0f, withAlpha(p.accent, 65), 1.0f);
                }
            } else if (style == WallStyle::Crystal) {
                crystalSpireDetail(a, p, seed, 16.0f, 1.0f, 30.0f, 12.0f);
                circle(a, 16.0f, 18.0f, 3.0f, withAlpha(p.accent, 190), true);
                circle(a, 15.2f, 17.2f, 1.3f, withAlpha(p.accent2, 240), true);
                addGlow(a, 16.0f, 18.0f, 11.0f, withAlpha(p.accent, 70), 1.0f);
            } else if (style == WallStyle::Volcanic) {
                ellipse(a, 16.0f, 18.0f, 13.0f, 11.5f, withAlpha(K, 210), true);
                ellipse(a, 16.0f, 18.0f, 12.0f, 10.5f, p.wallB);
                ellipse(a, 16.0f, 17.0f, 8.0f, 6.5f, rgba(96, 26, 10, 255), true);
                ellipse(a, 16.0f, 17.0f, 5.2f, 4.0f, rgba(224, 80, 18, 255), true);
                ellipse(a, 15.2f, 16.2f, 2.6f, 1.8f, withAlpha(p.accent2, 255), true);
                addGlow(a, 16.0f, 17.0f, 12.0f, withAlpha(p.accent, 85), 1.0f);
            } else if (style == WallStyle::Coral) {
                coralHeadDetail(a, p, seed, 16.0f, 17.0f);
                circle(a, 16.0f, 17.0f, 4.5f, withAlpha(p.wallA, 210), true);
                circle(a, 16.0f, 17.0f, 3.2f, withAlpha(p.accent, 200), true);
                circle(a, 15.3f, 16.3f, 1.4f, withAlpha(p.accent2, 235), true);
                addGlow(a, 16.0f, 17.0f, 10.0f, withAlpha(p.accent, 55), 1.0f);
            } else {
                boulderDetail(a, p, seed, 16.0f, 17.0f, 13.0f, 12.0f);
                circle(a, 16.0f, 17.0f, 5.2f, withAlpha(p.wallA, 220), true);
                circle(a, 16.0f, 17.0f, 3.6f, withAlpha(p.accent, 170), true);
                circle(a, 15.2f, 16.2f, 1.5f, withAlpha(p.accent2, 220), true);
                addGlow(a, 16.0f, 17.0f, 10.0f, withAlpha(p.accent, 50), 1.0f);
            }
            break;
        }
    }
    // Shared deep shadow edges keep every wall variant reading as raised mass.
    rect(a, 0, 0, 31, 1, withAlpha(K, 130), true);
    rect(a, 0, 0, 1, 31, withAlpha(K, 100), true);
    rect(a, 0, 30, 31, 31, withAlpha(K, 110), true);
}

void drawFloorPattern(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed, int variant) {
    if (variant >= 4) {
        drawFloorAlt(a, style, p, seed, variant - 4);
    } else {
        drawFloorBase(a, style, p, seed);
    }
}

void drawWallPattern(PixelArt& a, WallStyle style, const Palette& p, uint32_t seed, int variant) {
    if (variant >= 4) {
        drawWallAlt(a, style, p, seed, variant - 4);
    } else {
        drawWallBase(a, style, p, seed);
    }
}

// Transparent floor overlays: scattered at sub-tile offsets by the renderer so
// the regular tile grid stops being the dominant visual rhythm.
PixelArt makeDecalArt(WallStyle style, const Palette& p, uint32_t seed, int index) {
    PixelArt a(32, 32);
    const bool tech = style == WallStyle::Ruins || style == WallStyle::Ship || style == WallStyle::Core;
    const Color ink = mixColor(p.floorA, K, 0.6f);
    auto D = [&](int x, int y, Color c) { dot(a, x, y, c, true); };
    auto pebble = [&](float cx, float cy, float rx, float ry, Color base) {
        ellipse(a, cx + 0.5f, cy + 0.7f, rx + 0.6f, ry + 0.5f, withAlpha(K, 140), true);
        ellipse(a, cx, cy, rx, ry, withAlpha(base, 245), true);
        ellipse(a, cx - rx * 0.28f, cy - ry * 0.32f, rx * 0.45f, ry * 0.4f, withAlpha(p.floorHi, 190), true);
    };
    switch (index % TILE_DECALS) {
        case 0: {
            if (tech) {
                for (int i = 0; i < 5; ++i) {
                    int x = 7 + static_cast<int>(hash2(i, 1, seed) % 18);
                    int y = 7 + static_cast<int>(hash2(i, 2, seed) % 18);
                    int w = 2 + static_cast<int>(hash2(i, 3, seed) % 3);
                    int h = 1 + static_cast<int>(hash2(i, 4, seed) % 2);
                    rect(a, x, y, x + w, y + h, withAlpha(p.floorA, 230), true);
                    rect(a, x, y, x + w - 1, y, withAlpha(p.floorHi, 140), true);
                    D(x + w / 2, y + h + 1, withAlpha(K, 180));
                }
            } else {
                for (int i = 0; i < 6; ++i) {
                    float cx = 8.0f + static_cast<float>(hash2(i, 1, seed) % 16);
                    float cy = 8.0f + static_cast<float>(hash2(i, 2, seed) % 16);
                    float rx = 1.5f + static_cast<float>(hash2(i, 3, seed) % 3);
                    float ry = 1.0f + static_cast<float>(hash2(i, 4, seed) % 2);
                    pebble(cx, cy, rx, ry, (i & 1) ? mixColor(p.floorB, p.floorHi, 0.3f) : p.floorB);
                }
            }
            break;
        }
        case 1: {
            if (tech) {
                for (int i = 0; i < 3; ++i) {
                    int x0 = 8 + static_cast<int>(hash2(i, 11, seed) % 10);
                    int y0 = 9 + static_cast<int>(hash2(i, 12, seed) % 10);
                    line(a, x0, y0, x0 + 4 + i, y0 + 2 + i, withAlpha(p.floorHi, 110), 1, true);
                    line(a, x0, y0 + 1, x0 + 3 + i, y0 + 3 + i, withAlpha(ink, 170), 1, true);
                }
            } else {
                int x0 = 7 + static_cast<int>(hash2(1, 13, seed) % 5);
                int y0 = 7 + static_cast<int>(hash2(2, 14, seed) % 4);
                int x1 = 19 + static_cast<int>(hash2(3, 15, seed) % 6);
                int y1 = 19 + static_cast<int>(hash2(4, 16, seed) % 6);
                crackDetail(a, seed, static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1),
                            static_cast<float>(y1), ink, p.floorHi, 13);
            }
            break;
        }
        case 2: {
            // Glowing growth / powered indicator cluster.
            int cx = 11 + static_cast<int>(hash2(1, 21, seed) % 10);
            int cy = 11 + static_cast<int>(hash2(2, 22, seed) % 10);
            if (tech) {
                int len = 3 + static_cast<int>(hash2(3, 23, seed) % 4);
                rect(a, cx - len, cy, cx + len, cy + 1, withAlpha(p.floorA, 190), true);
                for (int k = 0; k <= len * 2; k += 3) D(cx - len + k, cy, withAlpha(p.accent, 220));
                addGlow(a, static_cast<float>(cx), static_cast<float>(cy), 7.0f, withAlpha(p.accent, 55), 1.0f);
            } else {
                for (int i = 0; i < 12; ++i) {
                    float ang = rnd01(i, 24, seed) * 6.2831853f;
                    float rad = std::sqrt(rnd01(i, 25, seed)) * 7.5f;
                    int x = static_cast<int>(std::lround(cx + std::cos(ang) * rad));
                    int y = static_cast<int>(std::lround(cy + std::sin(ang) * rad * 0.8f));
                    D(x, y, withAlpha((i % 3) ? p.accent : p.accent2,
                                      170 + static_cast<int>(hash2(i, 26, seed) % 70)));
                    if (i % 4 == 0) D(x + 1, y, withAlpha(p.floorHi, 120));
                }
                addGlow(a, static_cast<float>(cx), static_cast<float>(cy), 9.0f, withAlpha(p.accent, 45), 1.0f);
            }
            break;
        }
        case 3: {
            switch (style) {
                case WallStyle::Rock:
                case WallStyle::Coral: {
                    Color stem = mixColor(p.accent, p.floorHi, 0.35f);
                    for (int k = 0; k < 4; ++k) {
                        int bx = 12 + k * 2 + static_cast<int>(hash2(k, 31, seed) % 2);
                        int tip = bx + ((k & 1) ? 3 : -2);
                        int ty = 10 + static_cast<int>(hash2(k, 32, seed) % 5);
                        line(a, bx, 23, tip, ty + 1, withAlpha(stem, 210), 1, true);
                        D(tip, ty, withAlpha(p.accent2, 200));
                    }
                    break;
                }
                case WallStyle::Volcanic: {
                    line(a, 9, 20, 15, 14, withAlpha(p.accent, 230), 1, true);
                    line(a, 15, 14, 23, 16, withAlpha(p.accent2, 200), 1, true);
                    line(a, 12, 18, 13, 11, withAlpha(p.accent, 170), 1, true);
                    addGlow(a, 15.0f, 15.0f, 7.0f, withAlpha(p.accent, 60), 1.0f);
                    break;
                }
                case WallStyle::Ruins: {
                    line(a, 11, 12, 20, 12, withAlpha(p.accent, 200), 1, true);
                    line(a, 15, 8, 15, 21, withAlpha(p.accent, 180), 1, true);
                    line(a, 12, 17, 19, 17, withAlpha(p.accent2, 180), 1, true);
                    diamond(a, 15.5f, 14.5f, 2.0f, 2.6f, withAlpha(p.accent2, 160), true);
                    addGlow(a, 15.5f, 14.5f, 8.0f, withAlpha(p.accent, 50), 1.0f);
                    break;
                }
                case WallStyle::Crystal: {
                    for (int k = 0; k < 3; ++k) {
                        float cx = 11.0f + k * 4.0f;
                        float top = 9.0f + static_cast<float>(hash2(k, 33, seed) % 5);
                        tri(a, cx, top, cx - 2.2f, 20.0f, cx + 2.2f, 21.0f, withAlpha(p.floorA, 230), true);
                        tri(a, cx, top + 1.5f, cx - 1.2f, 19.0f, cx + 0.6f, 19.5f, withAlpha(p.wallHi, 220),
                            true);
                        D(static_cast<int>(cx), static_cast<int>(top + 1.0f), p.accent2);
                    }
                    addGlow(a, 15.0f, 16.0f, 9.0f, withAlpha(p.accent, 45), 1.0f);
                    break;
                }
                default: {
                    int y = 15 + static_cast<int>(hash2(1, 34, seed) % 4);
                    for (int x = 7; x <= 24; ++x) {
                        int yy = y + static_cast<int>(std::lround(std::sin((x - 7) * 0.38f) * 2.5f));
                        D(x, yy + 1, withAlpha(K, 150));
                        D(x, yy, withAlpha(mixColor(p.wallB, p.floorHi, 0.25f), 235));
                    }
                    for (int k = 0; k < 3; ++k) {
                        int x = 10 + k * 5;
                        int yy = y + static_cast<int>(std::lround(std::sin((x - 7) * 0.38f) * 2.5f));
                        D(x, yy, withAlpha(p.accent, 210));
                    }
                    break;
                }
            }
            break;
        }
        case 4: {
            if (tech) {
                int x = 9 + static_cast<int>(hash2(5, 41, seed) % 8);
                int y = 9 + static_cast<int>(hash2(6, 42, seed) % 8);
                tri(a, static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + 11),
                    static_cast<float>(y + 3), static_cast<float>(x + 4), static_cast<float>(y + 10),
                    withAlpha(p.floorA, 235), true);
                tri(a, static_cast<float>(x) + 1.0f, static_cast<float>(y) + 1.0f,
                    static_cast<float>(x + 9), static_cast<float>(y + 3.5f),
                    static_cast<float>(x + 4.5f), static_cast<float>(y + 8.0f),
                    withAlpha(p.wallHi, 190), true);
                D(x + 3, y + 5, withAlpha(p.accent2, 210));
                D(x + 5, y + 3, withAlpha(K, 200));
            } else if (style == WallStyle::Crystal) {
                for (int k = 0; k < 2; ++k) {
                    float cx = 12.0f + k * 5.0f;
                    float top = 9.0f + k * 2.0f;
                    tri(a, cx, top, cx - 2.4f, 21.0f, cx + 2.4f, 21.5f, withAlpha(p.floorA, 235), true);
                    tri(a, cx, top + 1.6f, cx - 1.2f, 20.0f, cx + 0.4f, 20.3f, withAlpha(p.wallHi, 225),
                        true);
                    D(static_cast<int>(cx), static_cast<int>(top + 1.0f), p.accent2);
                }
                addGlow(a, 15.0f, 16.0f, 8.0f, withAlpha(p.accent, 42), 1.0f);
            } else if (style == WallStyle::Volcanic) {
                tri(a, 8.0f, 21.0f, 14.0f, 9.0f, 23.0f, 21.0f, withAlpha(K, 230), true);
                tri(a, 10.0f, 20.0f, 14.5f, 11.0f, 21.0f, 20.0f, withAlpha(p.wallB, 240), true);
                line(a, 12, 18, 17, 14, withAlpha(p.accent, 190), 1, true);
                D(15, 15, withAlpha(p.accent2, 210));
            } else {
                float cx = 15.0f, cy = 17.0f;
                arc(a, cx, cy, 6.0f, 200.0f, 340.0f, withAlpha(p.floorHi, 225), 2, true);
                arc(a, cx, cy, 4.0f, 210.0f, 330.0f, withAlpha(p.floorB, 240), 1, true);
                line(a, 10, 16, 14, 23, withAlpha(p.floorA, 220), 1, true);
                line(a, 15, 16, 15, 23, withAlpha(p.floorA, 170), 1, true);
                D(19, 15, withAlpha(p.accent2, 190));
                addGlow(a, cx, cy - 1.0f, 7.0f, withAlpha(p.accent2, 30), 1.0f);
            }
            break;
        }
        default: {
            int cx = 10 + static_cast<int>(hash2(7, 51, seed) % 12);
            int cy = 10 + static_cast<int>(hash2(8, 52, seed) % 12);
            Color stain = tech ? mixColor(p.floorA, K, 0.3f) : mixColor(p.floorB, p.floorA, 0.4f);
            for (int i = 0; i < 3; ++i)
                ellipse(a, static_cast<float>(cx), static_cast<float>(cy), 8.0f - i * 2.0f,
                        5.5f - i * 1.2f, withAlpha(stain, 60 + i * 25), true);
            for (int i = 0; i < 8; ++i) {
                int x = cx - 6 + static_cast<int>(hash2(i, 53, seed) % 13);
                int y = cy - 4 + static_cast<int>(hash2(i, 54, seed) % 9);
                D(x, y, withAlpha((i & 1) ? p.floorHi : p.accent, 130));
            }
            break;
        }
    }
    return a;
}

// Small translucent pieces that slowly tumble through the water column.
PixelArt makeDebrisArt(WallStyle style, const Palette& p, uint32_t seed, int index) {
    PixelArt a(16, 16);
    const bool tech = style == WallStyle::Ruins || style == WallStyle::Ship || style == WallStyle::Core;
    switch (index % TILE_DEBRIS) {
        case 0: {
            if (tech) {
                tri(a, 3, 5, 12, 3, 13, 10, withAlpha(p.floorB, 245), true);
                tri(a, 3, 5, 13, 10, 5, 12, withAlpha(p.wallHi, 220), true);
                line(a, 4, 6, 12, 4, withAlpha(K, 200), 1, true);
                dot(a, 8, 8, withAlpha(p.accent, 220), true);
            } else if (style == WallStyle::Crystal) {
                tri(a, 8, 2, 3, 12, 9, 13, withAlpha(K, 230), true);
                tri(a, 8, 4, 4.5f, 11.5f, 8.5f, 12.5f, withAlpha(p.wallHi, 240), true);
                tri(a, 8, 4, 8.5f, 12.5f, 12.5f, 11.5f, withAlpha(p.floorB, 235), true);
                dot(a, 8, 7, withAlpha(p.accent2, 230), true);
                addGlow(a, 8.0f, 8.0f, 5.0f, withAlpha(p.accent, 35), 1.0f);
            } else if (style == WallStyle::Coral) {
                line(a, 8, 12, 7, 6, withAlpha(K, 220), 3, true);
                line(a, 8, 12, 7, 6, withAlpha(p.wallB, 235), 2, true);
                line(a, 8, 12, 11, 8, withAlpha(K, 220), 2, true);
                line(a, 8, 12, 11, 8, withAlpha(p.wallB, 235), 1, true);
                dot(a, 7, 5, withAlpha(p.accent, 230), true);
                dot(a, 11, 7, withAlpha(p.accent2, 220), true);
            } else {
                pebbleDetail(a, seed, 8.0f, 8.0f, 4.4f, 3.3f, p.floorB, p.floorHi, p.floorA);
            }
            break;
        }
        case 1: {
            if (tech) {
                rect(a, 4, 5, 10, 7, withAlpha(p.wallB, 245), true);
                rect(a, 4, 5, 10, 5, withAlpha(p.wallHi, 200), true);
                rect(a, 7, 7, 8, 11, withAlpha(p.wallA, 235), true);
                dot(a, 9, 6, withAlpha(K, 200), true);
                dot(a, 5, 6, withAlpha(p.accent2, 210), true);
            } else if (style == WallStyle::Crystal) {
                diamond(a, 8.0f, 8.0f, 3.4f, 5.2f, withAlpha(p.floorB, 240), true);
                diamond(a, 8.0f, 7.4f, 1.8f, 2.8f, withAlpha(p.wallHi, 230), true);
                dot(a, 7, 6, withAlpha(p.accent2, 220), true);
                addGlow(a, 8.0f, 8.0f, 5.0f, withAlpha(p.accent, 30), 1.0f);
            } else if (style == WallStyle::Volcanic) {
                tri(a, 3, 9, 8, 3, 12, 8, withAlpha(K, 235), true);
                tri(a, 4, 9, 8, 4.5f, 11, 8.3f, withAlpha(mixColor(p.wallB, p.wallHi, 0.3f), 240), true);
                dot(a, 8, 8, withAlpha(p.accent, 210), true);
            } else {
                arc(a, 8.0f, 10.0f, 5.0f, 200.0f, 340.0f, withAlpha(p.floorHi, 230), 2, true);
                line(a, 4, 9, 8, 13, withAlpha(p.floorA, 220), 1, true);
                dot(a, 11, 8, withAlpha(p.accent2, 210), true);
                addGlow(a, 8.0f, 7.0f, 5.0f, withAlpha(p.accent, 30), 1.0f);
            }
            break;
        }
        case 2: {
            if (tech) {
                int y = 4 + static_cast<int>(hash2(1, 61, seed) % 6);
                for (int x = 3; x <= 12; ++x) {
                    int yy = y + static_cast<int>(std::lround(std::sin((x - 3) * 0.5f) * 2.0f));
                    dot(a, x, yy + 1, withAlpha(K, 170), true);
                    dot(a, x, yy, withAlpha(mixColor(p.wallB, p.floorHi, 0.2f), 235), true);
                }
                dot(a, 12, y + 1, withAlpha(p.accent, 220), true);
            } else if (style == WallStyle::Volcanic) {
                line(a, 4, 12, 8, 7, withAlpha(p.accent, 210), 1, true);
                line(a, 8, 7, 11, 4, withAlpha(p.accent2, 190), 1, true);
                dot(a, 6, 9, withAlpha(p.accent, 180), true);
                addGlow(a, 8.0f, 8.0f, 6.0f, withAlpha(p.accent, 50), 1.0f);
            } else if (style == WallStyle::Crystal) {
                for (int k = 0; k < 2; ++k) {
                    float cx = 6.0f + k * 4.0f;
                    tri(a, cx, 4.0f + k, cx - 2.0f, 12.0f, cx + 2.0f, 12.5f, withAlpha(p.floorB, 235),
                        true);
                    tri(a, cx, 5.5f + k, cx - 0.8f, 11.5f, cx + 0.4f, 12.0f, withAlpha(p.wallHi, 220),
                        true);
                }
                dot(a, 6, 4, withAlpha(p.accent2, 210), true);
            } else {
                Color stem = mixColor(p.accent, p.floorHi, 0.3f);
                for (int k = 0; k < 3; ++k) {
                    int x0 = 6 + k * 2;
                    for (int y = 3; y <= 12; ++y) {
                        int xx = x0 + static_cast<int>(std::lround(std::sin((y + k * 3) * 0.6f) * 1.4f));
                        dot(a, xx, y,
                            withAlpha((y & 1) ? stem : mixColor(stem, p.wallB, 0.35f), 210), true);
                    }
                    dot(a, x0, 3, withAlpha(p.accent2, 210), true);
                }
            }
            break;
        }
        default: {
            addGlow(a, 8.0f, 8.0f, 6.0f, withAlpha(p.accent, 65), 1.0f);
            circle(a, 8.0f, 8.0f, 2.2f, withAlpha(p.accent, 200), true);
            circle(a, 7.2f, 7.2f, 1.0f, withAlpha(p.accent2, 235), true);
            dot(a, 10, 10, withAlpha(p.accent2, 190), true);
            dot(a, 5, 9, withAlpha(p.accent, 160), true);
            break;
        }
    }
    return a;
}

}  // namespace

PixelArt spriteArt(SpriteId id) {
    const int idValue = static_cast<int>(id);
    const int firstArtifact = static_cast<int>(SpriteId::Artifact0);
    if (idValue >= firstArtifact && idValue < firstArtifact + ARTIFACT_COUNT)
        return artifactSpriteArt(idValue - firstArtifact);
    switch (id) {
        case SpriteId::Player: return makePlayer();
        case SpriteId::Jelly: return makeJelly();
        case SpriteId::Crab: return makeCrab();
        case SpriteId::Minnow: return makeMinnow();
        case SpriteId::Lurkfin: return makeLurkfin();
        case SpriteId::Prowler: return makeProwler();
        case SpriteId::Ray: return makeRay();
        case SpriteId::Borer: return makeBorer();
        case SpriteId::Cteno: return makeCteno();
        case SpriteId::Shade: return makeShade();
        case SpriteId::Scorpion: return makeScorpion();
        case SpriteId::Nautiloid: return makeNautiloid();
        case SpriteId::Keeper: return makeKeeper();
        case SpriteId::Crypto: return makeCrypto();
        case SpriteId::Mimic: return makeMimic();
        case SpriteId::Weaver: return makeWeaver();
        case SpriteId::Maw: return makeMaw();
        case SpriteId::Drone: return makeDrone();
        case SpriteId::AbyssMaw: return makeAbyssMaw();
        case SpriteId::ObjTritium: return makeTritium();
        case SpriteId::ObjRepair: return makeRepair();
        case SpriteId::ObjCell: return makeCell();
        case SpriteId::ObjAntidote: return makeAntidote();
        case SpriteId::ObjOxygen: return makeOxygen();
        case SpriteId::ObjAirPocket: return makeAirPocket();
        case SpriteId::ObjArtifact: return makeArtifact();
        case SpriteId::ObjTerminal: return makeTerminal();
        case SpriteId::ObjExit: return makeExit();
        case SpriteId::ObjCore: return makeCore();
        case SpriteId::ShipBath: return makeShipBath();
        case SpriteId::ShipDragonfly: return makeShipDragonfly();
        case SpriteId::ShipNautilus: return makeShipNautilus();
        case SpriteId::ShipSymbiont: return makeShipSymbiont();
        case SpriteId::ShipGeyser: return makeShipGeyser();
        case SpriteId::IconHull: return makeIcon(0);
        case SpriteId::IconHarpoon: return makeIcon(1);
        case SpriteId::IconEnergy: return makeIcon(2);
        case SpriteId::IconCrate: return makeIcon(3);
        case SpriteId::IconSonar: return makeIcon(4);
        case SpriteId::IconTritium: return makeIcon(5);
        case SpriteId::IconRepair: return makeIcon(6);
        case SpriteId::IconCell: return makeIcon(7);
        case SpriteId::IconAntidote: return makeIcon(8);
        case SpriteId::IconLore: return makeIcon(9);
        case SpriteId::IconSkull: return makeIcon(10);
        case SpriteId::IconMap: return makeIcon(11);
        case SpriteId::IconWrench: return makeIcon(12);
        case SpriteId::IconShip: return makeIcon(13);
        case SpriteId::IconArchive: return makeIcon(14);
        case SpriteId::IconBoss: return makeIcon(15);
        case SpriteId::IconLock: return makeIcon(16);
        case SpriteId::IconCheck: return makeIcon(17);
        case SpriteId::IconInfo: return makeIcon(18);
        case SpriteId::IconClock: return makeIcon(19);
        case SpriteId::IconTitan: return makeIcon(20);
        case SpriteId::FlagRU: return makeFlagRU();
        case SpriteId::FlagEN: return makeFlagEN();
        case SpriteId::FlagDE: return makeFlagDE();
        case SpriteId::FlagKK: return makeFlagKK();
        case SpriteId::FlagCN: return makeFlagCN();
        default: return PixelArt(1, 1);
    }
}

TileArtSet makeTileArt(WallStyle style, const Palette& pal, uint32_t seed) {
    TileArtSet set;
    for (int i = 0; i < TILE_VARIANTS; ++i) {
        set.floor[i] = PixelArt(32, 32);
        drawFloorPattern(set.floor[i], style, pal, seed + static_cast<uint32_t>(i) * 977u, i);
        set.wall[i] = PixelArt(32, 32);
        drawWallPattern(set.wall[i], style, pal, seed + static_cast<uint32_t>(i) * 613u + 7u, i);
    }
    set.water = makeWaterTile(pal, seed + 31u);
    set.acid = makeAcidTile(pal, seed + 67u);
    set.vent = makeVentTile(pal, seed + 101u);
    for (int i = 0; i < 4; ++i) set.lava[i] = makeLavaTile(pal, seed + 127u + static_cast<uint32_t>(i) * 173u, i);
    set.voidTile = makeVoidTile(pal, seed + 151u);
    for (int i = 0; i < TILE_DECALS; ++i)
        set.decals[i] = makeDecalArt(style, pal, seed + 211u + static_cast<uint32_t>(i) * 43u, i);
    for (int i = 0; i < TILE_DEBRIS; ++i)
        set.debris[i] = makeDebrisArt(style, pal, seed + 307u + static_cast<uint32_t>(i) * 29u, i);
    return set;
}

PixelArt makeGlowArt(int size) {
    PixelArt a(size, size);
    float c = size * 0.5f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float dx = (x + 0.5f) - c;
            float dy = (y + 0.5f) - c;
            float d = std::sqrt(dx * dx + dy * dy) / c;
            float k = std::clamp(1.0f - d, 0.0f, 1.0f);
            k = k * k;
            a.px[static_cast<size_t>(y) * size + x] =
                packRGBA(rgba(255, 255, 255, static_cast<int>(255.0f * k)));
        }
    }
    return a;
}

PixelArt makeVignetteArt(int w, int h) {
    PixelArt a(w, h);
    float cx = w * 0.5f, cy = h * 0.5f;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float nx = (x + 0.5f - cx) / cx;
            float ny = (y + 0.5f - cy) / cy;
            float d = std::sqrt(nx * nx + ny * ny) / 1.4142f;
            float k = std::clamp((d - 0.42f) / 0.58f, 0.0f, 1.0f);
            k = k * k;
            a.px[static_cast<size_t>(y) * w + x] = packRGBA(rgba(0, 3, 8, static_cast<int>(200.0f * k)));
        }
    }
    return a;
}

PixelArt makeCursorArt() {
    PixelArt a(24, 24);
    diamond(a, 12.0f, 12.0f, 10.0f, 10.0f, K);
    diamond(a, 12.0f, 12.0f, 8.2f, 8.2f, C);
    diamond(a, 12.0f, 12.0f, 6.0f, 6.0f, K);
    diamond(a, 12.0f, 12.0f, 3.0f, 3.0f, T);
    rect(a, 11, 11, 12, 12, K);
    line(a, 12, 0, 12, 4, T, 1);
    line(a, 12, 19, 12, 23, T, 1);
    line(a, 0, 12, 4, 12, T, 1);
    line(a, 19, 12, 23, 12, T, 1);
    return a;
}

}  // namespace triton
