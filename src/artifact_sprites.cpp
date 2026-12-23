#include "artifact_sprites.h"

#include "artifacts.h"

#include <algorithm>
#include <cmath>

namespace triton {

namespace {

constexpr Color kInk{2, 7, 13, 255};

void put(PixelArt& a, int x, int y, Color col, bool blend = false) {
    if (x < 0 || y < 0 || x >= a.w || y >= a.h) return;
    uint32_t& dst = a.px[static_cast<size_t>(y) * a.w + x];
    if (!blend || col.a == 255) {
        dst = packRGBA(col);
        return;
    }
    if (col.a == 0) return;
    Color d = unpackRGBA(dst);
    const int sa = col.a;
    const int da = d.a;
    const int outA = sa + da * (255 - sa) / 255;
    if (outA <= 0) {
        dst = 0;
        return;
    }
    auto blendCh = [&](int sc, int dc) { return (sc * sa + dc * da * (255 - sa) / 255) / outA; };
    Color outc = rgba(blendCh(col.r, d.r), blendCh(col.g, d.g), blendCh(col.b, d.b), outA);
    dst = packRGBA(outc);
}

void rect(PixelArt& a, int x0, int y0, int x1, int y1, Color col, bool blend = false) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) put(a, x, y, col, blend);
}

void line(PixelArt& a, int x0, int y0, int x1, int y1, Color col, int thick = 1, bool blend = false) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    const int off = (thick - 1) / 2;
    for (;;) {
        for (int oy = 0; oy < thick; ++oy)
            for (int ox = 0; ox < thick; ++ox) put(a, x0 + ox - off, y0 + oy - off, col, blend);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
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

void circle(PixelArt& a, float cx, float cy, float radius, Color col, bool blend = false) {
    const int x0 = static_cast<int>(std::floor(cx - radius - 1.0f));
    const int x1 = static_cast<int>(std::ceil(cx + radius + 1.0f));
    const int y0 = static_cast<int>(std::floor(cy - radius - 1.0f));
    const int y1 = static_cast<int>(std::ceil(cy + radius + 1.0f));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float dx = (x + 0.5f) - cx, dy = (y + 0.5f) - cy;
            if (dx * dx + dy * dy <= radius * radius) put(a, x, y, col, blend);
        }
}

void ellipse(PixelArt& a, float cx, float cy, float rx, float ry, Color col, bool blend = false) {
    if (rx <= 0.0f || ry <= 0.0f) return;
    const int x0 = static_cast<int>(std::floor(cx - rx - 1.0f));
    const int x1 = static_cast<int>(std::ceil(cx + rx + 1.0f));
    const int y0 = static_cast<int>(std::floor(cy - ry - 1.0f));
    const int y1 = static_cast<int>(std::ceil(cy + ry + 1.0f));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float dx = ((x + 0.5f) - cx) / rx, dy = ((y + 0.5f) - cy) / ry;
            if (dx * dx + dy * dy <= 1.0f) put(a, x, y, col, blend);
        }
}

void ring(PixelArt& a, float cx, float cy, float radius, float width, Color col, bool blend = false) {
    const float r0 = std::max(0.0f, radius - width);
    const float r1 = radius + width;
    const int x0 = static_cast<int>(std::floor(cx - r1 - 1.0f));
    const int x1 = static_cast<int>(std::ceil(cx + r1 + 1.0f));
    const int y0 = static_cast<int>(std::floor(cy - r1 - 1.0f));
    const int y1 = static_cast<int>(std::ceil(cy + r1 + 1.0f));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float dx = (x + 0.5f) - cx, dy = (y + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d >= r0 && d <= r1) put(a, x, y, col, blend);
        }
}

void diamond(PixelArt& a, float cx, float cy, float rx, float ry, Color col, bool blend = false) {
    const int x0 = static_cast<int>(std::floor(cx - rx - 1.0f));
    const int x1 = static_cast<int>(std::ceil(cx + rx + 1.0f));
    const int y0 = static_cast<int>(std::floor(cy - ry - 1.0f));
    const int y1 = static_cast<int>(std::ceil(cy + ry + 1.0f));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float dx = std::abs((x + 0.5f) - cx) / rx;
            const float dy = std::abs((y + 0.5f) - cy) / ry;
            if (dx + dy <= 1.0f) put(a, x, y, col, blend);
        }
}

void tri(PixelArt& a, float x0, float y0, float x1, float y1, float x2, float y2, Color col,
         bool blend = false) {
    const float minX = std::min({x0, x1, x2}), maxX = std::max({x0, x1, x2});
    const float minY = std::min({y0, y1, y2}), maxY = std::max({y0, y1, y2});
    const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (std::abs(area) < 0.0001f) return;
    const float sign = area > 0.0f ? 1.0f : -1.0f;
    for (int y = static_cast<int>(std::floor(minY)); y <= static_cast<int>(std::ceil(maxY)); ++y)
        for (int x = static_cast<int>(std::floor(minX)); x <= static_cast<int>(std::ceil(maxX)); ++x) {
            const float px = x + 0.5f, py = y + 0.5f;
            const float w0 = ((x1 - x0) * (py - y0) - (y1 - y0) * (px - x0)) / area;
            const float w1 = ((x2 - x1) * (py - y1) - (y2 - y1) * (px - x1)) / area;
            const float w2 = ((x0 - x2) * (py - y2) - (y0 - y2) * (px - x2)) / area;
            if (w0 * sign >= 0.0f && w1 * sign >= 0.0f && w2 * sign >= 0.0f) put(a, x, y, col, blend);
        }
}

void sparkle(PixelArt& a, int x, int y, Color col) {
    put(a, x, y, col);
    put(a, x - 1, y, withAlpha(col, 150), true);
    put(a, x + 1, y, withAlpha(col, 150), true);
    put(a, x, y - 1, withAlpha(col, 150), true);
    put(a, x, y + 1, withAlpha(col, 150), true);
}

void glow(PixelArt& a, float cx, float cy, float radius, Color col) {
    const int x0 = static_cast<int>(std::floor(cx - radius)), x1 = static_cast<int>(std::ceil(cx + radius));
    const int y0 = static_cast<int>(std::floor(cy - radius)), y1 = static_cast<int>(std::ceil(cy + radius));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float dx = (x + 0.5f) - cx, dy = (y + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy) / radius;
            if (d >= 1.0f) continue;
            const float k = (1.0f - d) * (1.0f - d);
            put(a, x, y, withAlpha(col, static_cast<int>(col.a * k)), true);
        }
}

void drawCrystalHeart(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Side shards: their number and tilt change between the four variants.
    for (int i = 0; i < 2 + variant % 2; ++i) {
        const float side = (i % 2 == 0) ? -1.0f : 1.0f;
        const float cx = 16.0f + side * (7.0f + static_cast<float>(i) * 1.5f);
        const float top = 9.0f + static_cast<float>((variant + i) % 4) * 1.2f;
        tri(a, cx, top - 2.0f, cx - 3.0f, 23.0f, cx + 2.5f, 24.0f, kInk);
        tri(a, cx, top, cx - 2.0f, 22.0f, cx + 1.6f, 23.0f, base);
        tri(a, cx - 0.2f, top + 2.0f, cx - 1.4f, 19.0f, cx, 20.0f, withAlpha(pale, 220), true);
    }
    diamond(a, 16.0f, 15.5f, 8.4f, 10.0f, kInk);
    diamond(a, 16.0f, 15.5f, 7.2f, 8.6f, base);
    diamond(a, 15.6f, 14.8f, 5.3f, 6.6f, hot);
    diamond(a, 15.2f, 14.0f, 3.4f, 4.4f, pale);
    tri(a, 16.0f, 5.5f, 10.4f, 15.5f, 16.0f, 15.5f, withAlpha(pale, 235), true);
    line(a, 16, 7, 16, 24, withAlpha(kInk, 120), 1, true);
    line(a, 10, 16, 22, 16, withAlpha(kInk, 120), 1, true);
    for (int k = 0; k < 3 + variant % 2; ++k) {
        const int x = 11 + k * 4;
        line(a, x, 20 + (k % 2), x + 2, 18 + (k % 2), withAlpha(kInk, 150), 1, true);
    }
    sparkle(a, 22, 6, pale);
    sparkle(a, 7, 22 + variant % 3, hot);
}

void drawMask(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Horns / crest behind the faceplate.
    const int horns = 2 + variant % 2;
    for (int i = 0; i < horns; ++i) {
        const float x = 8.0f + static_cast<float>(i) * (16.0f / std::max(1, horns - 1));
        tri(a, x, 3.0f, x - 2.8f, 11.0f, x + 2.8f, 11.0f, kInk);
        tri(a, x, 4.2f, x - 1.6f, 10.0f, x + 1.6f, 10.0f, base);
        line(a, static_cast<int>(x), 5, static_cast<int>(x), 9, withAlpha(pale, 180), 1, true);
    }
    ellipse(a, 16.0f, 17.0f, 8.5f, 10.0f, kInk);
    ellipse(a, 16.0f, 16.6f, 7.4f, 8.8f, base);
    ellipse(a, 16.0f, 14.0f, 5.6f, 5.4f, hot);
    line(a, 10, 17, 15, 18, kInk, 2);
    line(a, 17, 18, 22, 17, kInk, 2);
    put(a, 13, 17, pale);
    put(a, 19, 17, pale);
    // Cheek plates and breathing slits.
    rect(a, 10, 21, 13, 24, withAlpha(base, 255));
    rect(a, 19, 21, 22, 24, withAlpha(base, 255));
    for (int k = 0; k < 3; ++k) {
        line(a, 13 + k * 2, 22, 14 + k * 2, 25, withAlpha(kInk, 170), 1, true);
    }
    line(a, 15, 20, 16, 23, withAlpha(pale, 200), 1, true);
    line(a, 16, 23, 17, 20, withAlpha(pale, 200), 1, true);
    sparkle(a, 25, 8 + variant % 2, pale);
    sparkle(a, 6, 24 - variant % 2, hot);
}

void drawAmulet(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Chain/loop.
    ring(a, 16.0f, 14.0f, 10.8f, 1.2f, kInk);
    ring(a, 16.0f, 14.0f, 10.0f, 0.8f, base);
    for (int k = 0; k < 8; ++k) {
        const float ang = static_cast<float>(k) * 0.785398f + static_cast<float>(variant) * 0.15f;
        put(a, static_cast<int>(std::lround(16.0f + std::cos(ang) * 9.6f)),
            static_cast<int>(std::lround(14.0f + std::sin(ang) * 9.6f)), pale);
    }
    // Suspended gem.
    line(a, 16, 3, 16, 8, kInk, 2);
    line(a, 16, 3, 16, 8, withAlpha(pale, 190), 1);
    if (variant % 2 == 0) {
        diamond(a, 16.0f, 17.0f, 7.0f, 9.0f, kInk);
        diamond(a, 16.0f, 17.0f, 5.8f, 7.6f, base);
        diamond(a, 16.0f, 16.4f, 4.2f, 5.6f, hot);
        diamond(a, 15.6f, 15.8f, 2.4f, 3.4f, pale);
        line(a, 16, 9, 16, 25, withAlpha(kInk, 130), 1, true);
    } else {
        ellipse(a, 16.0f, 17.0f, 6.6f, 8.2f, kInk);
        ellipse(a, 16.0f, 17.0f, 5.4f, 7.0f, base);
        ellipse(a, 16.0f, 16.4f, 3.8f, 5.0f, hot);
        ellipse(a, 15.6f, 15.8f, 2.1f, 3.0f, pale);
        line(a, 12, 16, 20, 16, withAlpha(kInk, 140), 1, true);
        line(a, 16, 12, 16, 21, withAlpha(kInk, 140), 1, true);
    }
    // Side beads.
    circle(a, 6.0f, 22.0f, 2.0f, kInk);
    circle(a, 6.0f, 22.0f, 1.2f, hot);
    circle(a, 26.0f, 22.0f, 2.0f, kInk);
    circle(a, 26.0f, 22.0f, 1.2f, hot);
    sparkle(a, 24, 5, pale);
}

void drawEye(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Eyelid shards.
    for (int k = 0; k < 4; ++k) {
        const float side = (k < 2) ? -1.0f : 1.0f;
        const float y = 11.0f + static_cast<float>(k % 2) * 10.0f;
        tri(a, 16.0f + side * 13.0f, y, 16.0f + side * 7.0f, y - 3.0f, 16.0f + side * 7.0f, y + 3.0f, kInk);
        tri(a, 16.0f + side * 12.0f, y, 16.0f + side * 8.0f, y - 2.0f, 16.0f + side * 8.0f, y + 2.0f, base);
    }
    ellipse(a, 16.0f, 16.0f, 10.5f, 7.0f, kInk);
    ellipse(a, 16.0f, 16.0f, 9.2f, 5.8f, base);
    circle(a, 16.0f, 16.0f, 5.0f, kInk);
    circle(a, 16.0f, 16.0f, 4.0f, hot);
    circle(a, 16.0f, 16.0f, 2.4f, pale);
    if (variant % 2 == 0) {
        rect(a, 15, 11, 16, 21, kInk);
        rect(a, 15, 14, 16, 18, withAlpha(pale, 230));
    } else {
        line(a, 16, 11, 16, 21, kInk, 2);
        line(a, 15, 15, 17, 17, withAlpha(pale, 230), 1, true);
    }
    for (int k = 0; k < 3; ++k) {
        const float ang = (k - 1) * 0.55f;
        line(a, static_cast<int>(16 + std::cos(ang) * 5.4f), static_cast<int>(16 + std::sin(ang) * 5.4f),
             static_cast<int>(16 + std::cos(ang) * 9.4f), static_cast<int>(16 + std::sin(ang) * 9.4f),
             withAlpha(kInk, 180), 1, true);
    }
    sparkle(a, 27, 8, pale);
    sparkle(a, 5, 24, hot);
}

void drawFang(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Gum / jaw plate.
    ellipse(a, 16.0f, 25.5f, 10.0f, 3.4f, kInk);
    ellipse(a, 16.0f, 25.0f, 8.8f, 2.4f, base);
    const int fangs = 2 + variant % 2;
    for (int i = 0; i < fangs; ++i) {
        const float x = 16.0f + (static_cast<float>(i) - static_cast<float>(fangs - 1) * 0.5f) * 7.5f;
        const float h = 17.0f - static_cast<float>((variant + i) % 3) * 1.8f;
        tri(a, x, 5.0f, x - 4.0f, 24.0f, x + 4.0f, 24.0f, kInk);
        tri(a, x, 7.0f, x - 2.8f, 23.0f, x + 2.8f, 23.0f, base);
        tri(a, x, 8.0f, x - 1.4f, 22.0f, x + 0.2f, 22.0f, pale);
        line(a, static_cast<int>(x + 1.0f), 10, static_cast<int>(x + 1.0f), 21, withAlpha(kInk, 120), 1, true);
        circle(a, x - 2.0f, 24.0f - h * 0.08f, 1.2f, withAlpha(hot, 180), true);
    }
    // A few glowing saliva motes.
    put(a, 9, 8, hot);
    put(a, 23, 10, pale);
    put(a, 20, 6, hot);
    sparkle(a, 27, 18, pale);
}

void drawGear(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Teeth around the rim.
    for (int k = 0; k < 8; ++k) {
        const float ang = static_cast<float>(k) * 0.785398f + static_cast<float>(variant) * 0.09f;
        const int x = static_cast<int>(std::lround(16.0f + std::cos(ang) * 11.2f));
        const int y = static_cast<int>(std::lround(16.0f + std::sin(ang) * 11.2f));
        rect(a, x - 2, y - 2, x + 2, y + 2, kInk);
        rect(a, x - 1, y - 1, x + 1, y + 1, base);
        put(a, x, y, pale);
    }
    circle(a, 16.0f, 16.0f, 9.6f, kInk);
    circle(a, 16.0f, 16.0f, 8.4f, base);
    circle(a, 16.0f, 16.0f, 6.4f, withAlpha(kInk, 230));
    ring(a, 16.0f, 16.0f, 5.2f, 1.4f, hot);
    circle(a, 16.0f, 16.0f, 2.8f, pale);
    circle(a, 16.0f, 16.0f, 1.2f, withAlpha(pale, 255));
    // Spokes and a tiny power glyph.
    for (int k = 0; k < 4; ++k) {
        const float ang = static_cast<float>(k) * 1.570796f + 0.785398f;
        line(a, static_cast<int>(16 + std::cos(ang) * 5.0f), static_cast<int>(16 + std::sin(ang) * 5.0f),
             static_cast<int>(16 + std::cos(ang) * 8.0f), static_cast<int>(16 + std::sin(ang) * 8.0f),
             withAlpha(kInk, 170), 1, true);
    }
    line(a, 13, 13, 19, 19, withAlpha(pale, 220), 1, true);
    line(a, 19, 13, 13, 19, withAlpha(pale, 220), 1, true);
    sparkle(a, 26, 6, pale);
}

void drawOrgan(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Roots / tendrils.
    for (int k = 0; k < 4; ++k) {
        const float x = 10.0f + static_cast<float>(k) * 4.0f;
        line(a, static_cast<int>(x), 19, static_cast<int>(x + (k % 2 ? 2 : -2)), 27, kInk, 2);
        line(a, static_cast<int>(x), 19, static_cast<int>(x + (k % 2 ? 2 : -2)), 27, withAlpha(base, 255), 1);
        put(a, static_cast<int>(x + (k % 2 ? 2 : -2)), 27, hot);
    }
    // Bulb.
    ellipse(a, 16.0f, 14.0f, 8.8f, 9.2f, kInk);
    ellipse(a, 16.0f, 14.0f, 7.6f, 8.0f, base);
    ellipse(a, 15.4f, 12.6f, 5.2f, 5.4f, hot);
    ellipse(a, 14.8f, 11.6f, 2.8f, 3.0f, pale);
    // Leaves.
    for (int k = 0; k < 2 + variant % 2; ++k) {
        const float side = (k % 2 == 0) ? -1.0f : 1.0f;
        const float y = 5.0f + static_cast<float>(k) * 2.5f;
        tri(a, 16.0f + side * 6.0f, y, 16.0f + side * 12.0f, y + 3.0f, 16.0f + side * 7.0f, y + 6.0f, kInk);
        tri(a, 16.0f + side * 6.8f, y + 0.8f, 16.0f + side * 10.8f, y + 3.2f, 16.0f + side * 7.6f, y + 5.0f, base);
        put(a, static_cast<int>(16.0f + side * 9.4f), static_cast<int>(y + 3.0f), pale);
    }
    // Spores.
    put(a, 7, 8, pale);
    put(a, 25, 10, hot);
    put(a, 9, 20, hot);
    sparkle(a, 25, 23, pale);
}

void drawTablet(PixelArt& a, Color base, Color hot, Color pale, int variant) {
    // Floating fragments.
    for (int k = 0; k < 2; ++k) {
        const float side = (k == 0) ? -1.0f : 1.0f;
        const int x = static_cast<int>(16.0f + side * 11.0f);
        const int y = 8 + k * 9 + variant % 2;
        rect(a, x - 2, y - 3, x + 2, y + 3, kInk);
        rect(a, x - 1, y - 2, x + 1, y + 2, base);
        put(a, x, y - 1, pale);
    }
    // Monolith body.
    rect(a, 9, 3, 22, 27, kInk);
    rect(a, 10, 4, 21, 26, base);
    rect(a, 11, 5, 20, 6, withAlpha(pale, 180), true);
    rect(a, 11, 24, 20, 25, withAlpha(kInk, 160), true);
    rect(a, 10, 4, 11, 26, withAlpha(hot, 150), true);
    rect(a, 21, 4, 21, 26, withAlpha(kInk, 140), true);
    // Runes: pattern invented from the index bits.
    for (int row = 0; row < 7; ++row) {
        const int bits = (variant * 13 + row * 5) & 7;
        const int y = 8 + row * 2;
        for (int col = 0; col < 3; ++col) {
            if ((bits >> col) & 1) line(a, 13 + col * 3, y, 14 + col * 3, y, hot, 1);
            else put(a, 13 + col * 3, y, withAlpha(pale, 160), true);
        }
    }
    line(a, 16, 7, 16, 23, withAlpha(kInk, 100), 1, true);
    circle(a, 16.0f, 22.0f, 2.0f, kInk);
    circle(a, 16.0f, 22.0f, 1.2f, pale);
    sparkle(a, 6, 6, pale);
}

}  // namespace

PixelArt artifactSpriteArt(int index) {
    index = clampInt(index, 0, ARTIFACT_COUNT - 1);
    const auto& defs = artifactDefs();
    const Color accent = defs[static_cast<size_t>(index)].color;
    const Color base = mixColor(accent, kInk, 0.35f);
    const Color hot = mixColor(accent, pal::White, 0.28f);
    const Color pale = mixColor(accent, pal::White, 0.72f);
    const int motif = index % 8;
    const int variant = index / 8;

    PixelArt a(32, 32);
    glow(a, 16.0f, 16.0f, 15.5f, withAlpha(accent, 62));
    ellipse(a, 16.0f, 28.5f, 9.5f, 2.0f, withAlpha(kInk, 150), true);
    switch (motif) {
        case 0: drawCrystalHeart(a, base, hot, pale, variant); break;
        case 1: drawMask(a, base, hot, pale, variant); break;
        case 2: drawAmulet(a, base, hot, pale, variant); break;
        case 3: drawEye(a, base, hot, pale, variant); break;
        case 4: drawFang(a, base, hot, pale, variant); break;
        case 5: drawGear(a, base, hot, pale, variant); break;
        case 6: drawOrgan(a, base, hot, pale, variant); break;
        default: drawTablet(a, base, hot, pale, variant); break;
    }
    // A tiny bit-pattern along the base: one more distinguishing detail per
    // artifact without turning the sprite into noise.
    for (int bit = 0; bit < 6; ++bit) {
        const int x = 6 + bit * 4;
        const Color c = ((index >> bit) & 1) ? hot : mixColor(base, kInk, 0.55f);
        rect(a, x, 29, x + 1, 30, c);
    }
    sparkle(a, 5 + (index % 5), 4 + (index % 3), pale);
    return a;
}

}  // namespace triton
