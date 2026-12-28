#include "gfx.h"

#include "abyssal.h"
#include "debug.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include "data.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace triton {

namespace {

constexpr uint32_t utf8Next(const std::string& s, size_t& i) {
    if (i >= s.size()) return 0;
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        ++i;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint32_t cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint32_t cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return cp;
    }
    if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint32_t cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                      ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return cp;
    }
    ++i;
    return '?';
}

std::string nextUtf8Chunk(const std::string& s, size_t& i) {
    size_t start = i;
    utf8Next(s, i);
    return s.substr(start, i - start);
}

SDL_Rect toSDLRect(const Rect& r) {
    return SDL_Rect{static_cast<int>(std::lround(r.x)), static_cast<int>(std::lround(r.y)),
                    static_cast<int>(std::lround(r.w)), static_cast<int>(std::lround(r.h))};
}

SDL_FRect toFRect(const Rect& r) { return SDL_FRect{r.x, r.y, r.w, r.h}; }

// The CJK fallback is drawn at a slightly smaller optical size than the Latin
// faces so Chinese text keeps the line height and visual density of the UI.
float cjkOpticalScale(FontId font) { return font == FontId::Pixel ? 0.88f : 0.92f; }

}  // namespace

bool Gfx::init(SDL_Renderer* renderer, const std::string& assetDir) {
    ren_ = renderer;
    assetDir_ = assetDir;
    if (!assetDir_.empty() && assetDir_.back() != '/' && assetDir_.back() != '\\') assetDir_.push_back('/');
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);

    struct FontSpec {
        FontId id;
        const char* file;
        float widthScale;
    };
    // Handjet is a modular, very condensed font; the UI instance is the
    // medium-weight, fine-grid, rounded variant and is widened slightly.
    const FontSpec specs[3] = {
        {FontId::Regular, "fonts/Play-Regular.ttf", 1.0f},
        {FontId::Bold, "fonts/Play-Bold.ttf", 1.0f},
        {FontId::Pixel, "fonts/Handjet.ttf", 1.15f},
    };
    for (const auto& spec : specs) {
        FontFace& face = fonts_[static_cast<int>(spec.id)];
        if (!loadFontFace(face, joinPath(assetDir_, spec.file), spec.widthScale)) return false;
    }
    // Chinese (and other CJK glyphs missing from Play/Handjet) comes from Noto
    // Sans SC. Regular and Bold cover all three UI faces.
    if (!loadFontFace(cjkRegular_, joinPath(assetDir_, "fonts/NotoSansSC-Regular.ttf"), 1.0f)) return false;
    if (!loadFontFace(cjkBold_, joinPath(assetDir_, "fonts/NotoSansSC-Bold.ttf"), 1.0f)) return false;

    // Glow, vignette, backgrounds.
    {
        PixelArt g = makeGlowArt(64);
        glowTex_ = artToTexture(g, true);
        SDL_SetTextureBlendMode(glowTex_, SDL_BLENDMODE_ADD);
        PixelArt v = makeVignetteArt(320, 180);
        vignetteTex_ = artToTexture(v, true);
        titleBg_ = loadBmpTexture(joinPath(assetDir_, "images/title_bg.bmp"));
        stationBg_ = loadBmpTexture(joinPath(assetDir_, "images/station_bg.bmp"));
        transportBg_ = loadBmpTexture(joinPath(assetDir_, "images/transport_bg.bmp"));
        lavaBg_ = loadBmpTexture(joinPath(assetDir_, "images/lava_bg.bmp"));
        abyssalBg_ = loadBmpTexture(joinPath(assetDir_, "images/abyssal_bg.bmp"));
        abyssalCave_ = loadBmpTexture(joinPath(assetDir_, "images/abyssal_cave.bmp"));
        abyssalArk_ = loadBmpTexture(joinPath(assetDir_, "images/abyssal_ark.bmp"));
        abyssalSchool_ = loadBmpTexture(joinPath(assetDir_, "images/abyssal_school.bmp"));
        static const char* kStoryArt[STORY_ART_COUNT] = {
            "01_white_noise",  "02_asteroid_belt", "03_guardians",     "04_callisto",
            "05_dancing_moons", "06_great_ebb",    "07_song_in_depths", "08_quarantine_protocol",
            "09_callisto_council", "10_nerey_rings", "11_blind_jump", "12_glass_garden",
            "13_ash_forge",     "14_silent_colony", "15_awakening_light",
        };
        static const char* kStoryKinds[3] = {"_background.bmp", "_card.bmp", "_motif.bmp"};
        for (int i = 0; i < STORY_ART_COUNT; ++i) {
            for (int k = 0; k < 3; ++k) {
                const std::string path =
                    joinPath(assetDir_, std::string("images/story/") + kStoryArt[i] + kStoryKinds[k]);
                storyArt_[i][k] = loadBmpTexture(path);
                if (storyArt_[i][k]) SDL_SetTextureScaleMode(storyArt_[i][k], SDL_SCALEMODE_LINEAR);
            }
        }
        if (!titleBg_ || !stationBg_) {
            SDL_Log("TRITON: background textures missing (title=%p station=%p)", (void*)titleBg_,
                    (void*)stationBg_);
            dbgLog(DebugLevel::Warn, "gfx: background textures missing (title=%p station=%p)", (void*)titleBg_,
                   (void*)stationBg_);
        }
    }

    // Sprites.
    for (int i = 0; i < static_cast<int>(SpriteId::COUNT); ++i) {
        PixelArt art = spriteArt(static_cast<SpriteId>(i));
        spriteSize_[i][0] = art.w;
        spriteSize_[i][1] = art.h;
        spriteTex_[i][0] = artToTexture(art, false);
        if (spriteTex_[i][0]) SDL_SetTextureScaleMode(spriteTex_[i][0], SDL_SCALEMODE_NEAREST);
    }

    // Biome tile textures. Index biomes.size() is the Abyssal event's
    // «Мёртвая равнина» set, biomes.size()+1 — «Перелом ковчегов».
    const auto& biomes = biomeDefs();
    biomeTex_.resize(biomes.size() + 2);
    auto buildTileSet = [&](size_t slot, WallStyle style, const Palette& pal, uint32_t seed) {
        TileArtSet set = makeTileArt(style, pal, seed);
        BiomeTextures& bt = biomeTex_[slot];
        for (int i = 0; i < TILE_VARIANTS; ++i) {
            bt.floor[i] = artToTexture(set.floor[i], false);
            bt.wall[i] = artToTexture(set.wall[i], false);
            if (bt.floor[i]) SDL_SetTextureScaleMode(bt.floor[i], SDL_SCALEMODE_NEAREST);
            if (bt.wall[i]) SDL_SetTextureScaleMode(bt.wall[i], SDL_SCALEMODE_NEAREST);
        }
        bt.water = artToTexture(set.water, false);
        bt.acid = artToTexture(set.acid, false);
        bt.vent = artToTexture(set.vent, false);
        bt.voidTile = artToTexture(set.voidTile, false);
        for (int i = 0; i < 4; ++i) {
            bt.lava[i] = artToTexture(set.lava[i], false);
            if (bt.lava[i]) SDL_SetTextureScaleMode(bt.lava[i], SDL_SCALEMODE_NEAREST);
        }
        for (SDL_Texture* t : {bt.water, bt.acid, bt.vent, bt.voidTile}) {
            if (t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
        }
        for (int i = 0; i < TILE_DECALS; ++i) {
            bt.decals[i] = artToTexture(set.decals[i], false);
            if (bt.decals[i]) SDL_SetTextureScaleMode(bt.decals[i], SDL_SCALEMODE_NEAREST);
        }
        for (int i = 0; i < TILE_DEBRIS; ++i) {
            bt.debris[i] = artToTexture(set.debris[i], false);
            if (bt.debris[i]) SDL_SetTextureScaleMode(bt.debris[i], SDL_SCALEMODE_NEAREST);
        }
    };
    for (size_t b = 0; b < biomes.size(); ++b) {
        const BiomeDef& def = biomes[b];
        buildTileSet(b, def.wallStyle, def.palette, 1337u + static_cast<uint32_t>(b) * 97u);
    }
    buildTileSet(biomes.size(), WallStyle::Rock, abyssalPalette(), 1337u + static_cast<uint32_t>(biomes.size()) * 97u);
    buildTileSet(biomes.size() + 1, WallStyle::Ship, arkPalette(),
                 1337u + static_cast<uint32_t>(biomes.size() + 1) * 97u);
    return true;
}

bool Gfx::loadFontFace(FontFace& face, const std::string& path, float widthScale) {
    size_t fsize = 0;
    void* raw = SDL_LoadFile(path.c_str(), &fsize);
    if (!raw) {
        SDL_Log("TRITON: cannot load font %s: %s", path.c_str(), SDL_GetError());
        dbgLog(DebugLevel::Error, "gfx: cannot load font %s: %s", path.c_str(), SDL_GetError());
        return false;
    }
    face.data.assign(static_cast<unsigned char*>(raw), static_cast<unsigned char*>(raw) + fsize);
    SDL_free(raw);
    int offset = stbtt_GetFontOffsetForIndex(face.data.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&face.info, face.data.data(), offset)) {
        SDL_Log("TRITON: invalid font %s", path.c_str());
        dbgLog(DebugLevel::Error, "gfx: invalid font %s", path.c_str());
        return false;
    }
    stbtt_GetFontVMetrics(&face.info, &face.ascent, &face.descent, &face.lineGap);
    face.valid = true;
    face.widthScale = widthScale;
    return true;
}

void Gfx::shutdown() {
    for (SDL_Texture* t : owned_) {
        if (t) SDL_DestroyTexture(t);
    }
    owned_.clear();
    glyphs_.clear();
    spriteTex_ = {};
    biomeTex_.clear();
    glowTex_ = nullptr;
    vignetteTex_ = nullptr;
    titleBg_ = nullptr;
    stationBg_ = nullptr;
    transportBg_ = nullptr;
    lavaBg_ = nullptr;
    abyssalBg_ = nullptr;
    abyssalCave_ = nullptr;
    abyssalArk_ = nullptr;
    abyssalSchool_ = nullptr;
    for (auto& row : storyArt_)
        for (SDL_Texture*& t : row) t = nullptr;
    ren_ = nullptr;
}

std::string Gfx::joinPath(const std::string& a, const std::string& b) const {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (b.front() == '/' || b.front() == '\\' || (b.size() > 1 && b[1] == ':')) return b;
    std::string out = a;
    if (out.back() != '/' && out.back() != '\\') out.push_back('/');
    out += b;
    return out;
}

void Gfx::registerOwned(SDL_Texture* tex) {
    if (tex) owned_.push_back(tex);
}

SDL_Texture* Gfx::artToTexture(const PixelArt& art, bool linear) {
    if (!art.valid()) return nullptr;
    SDL_Surface* surf = SDL_CreateSurfaceFrom(art.w, art.h, SDL_PIXELFORMAT_RGBA32,
                                              const_cast<uint32_t*>(art.px.data()), art.w * 4);
    if (!surf) return nullptr;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren_, surf);
    SDL_DestroySurface(surf);
    if (tex) {
        registerOwned(tex);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    }
    return tex;
}

SDL_Texture* Gfx::loadBmpTexture(const std::string& path) {
    SDL_Surface* surf = SDL_LoadBMP(path.c_str());
    if (!surf) return nullptr;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren_, surf);
    SDL_DestroySurface(surf);
    if (tex) {
        registerOwned(tex);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    }
    return tex;
}

void Gfx::clear(Color c) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, 255);
    SDL_RenderClear(ren_);
}

void Gfx::fillRect(const Rect& r, Color color) {
    color.a = static_cast<uint8_t>(modAlpha(color.a));
    if (r.w <= 0 || r.h <= 0 || color.a == 0) return;
    SDL_SetRenderDrawColor(ren_, color.r, color.g, color.b, color.a);
    SDL_FRect fr = toFRect(r);
    SDL_RenderFillRect(ren_, &fr);
}

void Gfx::rectOutline(const Rect& r, Color color, float thickness) {
    if (r.w <= 0 || r.h <= 0) return;
    fillRect(Rect{r.x, r.y, r.w, thickness}, color);
    fillRect(Rect{r.x, r.y + r.h - thickness, r.w, thickness}, color);
    fillRect(Rect{r.x, r.y, thickness, r.h}, color);
    fillRect(Rect{r.x + r.w - thickness, r.y, thickness, r.h}, color);
}

void Gfx::line(float x0, float y0, float x1, float y1, Color color, float thickness) {
    if (color.a == 0) return;
    SDL_SetRenderDrawColor(ren_, color.r, color.g, color.b, modAlpha(color.a));
    int n = std::max(1, static_cast<int>(std::round(thickness)));
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.001f) {
        fillRect(Rect{x0, y0, thickness, thickness}, color);
        return;
    }
    float nx = -dy / len, ny = dx / len;
    for (int i = 0; i < n; ++i) {
        float off = (i - (n - 1) * 0.5f);
        SDL_RenderLine(ren_, x0 + nx * off, y0 + ny * off, x1 + nx * off, y1 + ny * off);
    }
}

void Gfx::gradientRect(const Rect& r, Color top, Color bottom, bool horizontal) {
    if (r.w <= 0 || r.h <= 0) return;
    auto vertexColor = [this](Color c) {
        c.a = static_cast<uint8_t>(modAlpha(c.a));
        return SDL_FColor{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f};
    };
    // One quad with per-vertex colours lets SDL interpolate the gradient in a
    // single draw call. Building the gradient from translucent rectangles left
    // uncovered columns (or double-blended seams after fractional rounding).
    const SDL_Vertex vertices[4] = {
        {SDL_FPoint{r.x, r.y}, vertexColor(top), SDL_FPoint{0.0f, 0.0f}},
        {SDL_FPoint{r.right(), r.y}, vertexColor(horizontal ? bottom : top), SDL_FPoint{0.0f, 0.0f}},
        {SDL_FPoint{r.right(), r.bottom()}, vertexColor(bottom), SDL_FPoint{0.0f, 0.0f}},
        {SDL_FPoint{r.x, r.bottom()}, vertexColor(horizontal ? top : bottom), SDL_FPoint{0.0f, 0.0f}},
    };
    static constexpr int indices[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(ren_, nullptr, vertices, 4, indices, 6);
}

void Gfx::circle(float cx, float cy, float radius, Color color) {
    if (radius <= 0 || color.a == 0) return;
    SDL_SetRenderDrawColor(ren_, color.r, color.g, color.b, modAlpha(color.a));
    int y0 = static_cast<int>(std::floor(cy - radius));
    int y1 = static_cast<int>(std::ceil(cy + radius));
    for (int y = y0; y <= y1; ++y) {
        float dy = (y + 0.5f) - cy;
        float inner = radius * radius - dy * dy;
        if (inner < 0) continue;
        float half = std::sqrt(inner);
        SDL_RenderLine(ren_, cx - half, y + 0.5f, cx + half, y + 0.5f);
    }
}

void Gfx::ring(float cx, float cy, float radius, Color color, float thickness) {
    if (radius <= 0 || color.a == 0) return;
    SDL_SetRenderDrawColor(ren_, color.r, color.g, color.b, modAlpha(color.a));
    int y0 = static_cast<int>(std::floor(cy - radius));
    int y1 = static_cast<int>(std::ceil(cy + radius));
    float innerR = std::max(0.0f, radius - thickness);
    for (int y = y0; y <= y1; ++y) {
        float dy = (y + 0.5f) - cy;
        float outer2 = radius * radius - dy * dy;
        if (outer2 < 0) continue;
        float outerHalf = std::sqrt(outer2);
        float inner2 = innerR * innerR - dy * dy;
        if (inner2 <= 0) {
            SDL_RenderLine(ren_, cx - outerHalf, y + 0.5f, cx + outerHalf, y + 0.5f);
        } else {
            float innerHalf = std::sqrt(inner2);
            SDL_RenderLine(ren_, cx - outerHalf, y + 0.5f, cx - innerHalf, y + 0.5f);
            SDL_RenderLine(ren_, cx + innerHalf, y + 0.5f, cx + outerHalf, y + 0.5f);
        }
    }
}

void Gfx::panel(const Rect& r, Color fill, Color border, bool corners) {
    fillRect(r, fill);
    rectOutline(r, border, 1.0f);
    // Subtle inner highlight along the top.
    fillRect(Rect{r.x + 1, r.y + 1, r.w - 2, 1}, withAlpha(pal::Cyan, 22));
    if (corners) cornerBrackets(r, withAlpha(pal::CyanBright, 190), 10.0f, 2.0f);
}

void Gfx::cornerBrackets(const Rect& r, Color color, float len, float thick) {
    // top-left
    fillRect(Rect{r.x, r.y, len, thick}, color);
    fillRect(Rect{r.x, r.y, thick, len}, color);
    // top-right
    fillRect(Rect{r.x + r.w - len, r.y, len, thick}, color);
    fillRect(Rect{r.x + r.w - thick, r.y, thick, len}, color);
    // bottom-left
    fillRect(Rect{r.x, r.y + r.h - thick, len, thick}, color);
    fillRect(Rect{r.x, r.y + r.h - len, thick, len}, color);
    // bottom-right
    fillRect(Rect{r.x + r.w - len, r.y + r.h - thick, len, thick}, color);
    fillRect(Rect{r.x + r.w - thick, r.y + r.h - len, thick, len}, color);
}

void Gfx::scanlines(const Rect& r, Color color, int spacing, int alpha) {
    Color c = color;
    c.a = static_cast<uint8_t>(alpha);
    for (float y = r.y; y < r.y + r.h; y += spacing) {
        fillRect(Rect{r.x, y, r.w, 1}, c);
    }
}

void Gfx::vignette(float alpha) {
    if (!vignetteTex_) return;
    SDL_SetTextureColorMod(vignetteTex_, 255, 255, 255);
    SDL_SetTextureAlphaMod(vignetteTex_,
                           static_cast<uint8_t>(std::clamp(alpha * this->alpha(), 0.0f, 1.0f) * 255.0f));
    SDL_FRect dst{0, 0, static_cast<float>(SCREEN_W), static_cast<float>(SCREEN_H)};
    SDL_RenderTexture(ren_, vignetteTex_, nullptr, &dst);
}

void Gfx::glow(float cx, float cy, float radius, Color color, float strength) {
    if (!glowTex_ || radius <= 0) return;
    float a = std::clamp(strength * color.a / 255.0f * alpha(), 0.0f, 1.0f);
    SDL_SetTextureColorMod(glowTex_, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(glowTex_, static_cast<uint8_t>(a * 255.0f));
    SDL_FRect dst{cx - radius, cy - radius, radius * 2.0f, radius * 2.0f};
    SDL_RenderTexture(ren_, glowTex_, nullptr, &dst);
}

void Gfx::backdrop(float alpha) {
    fillRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(1, 4, 9, static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)));
}

void Gfx::pushClip(const Rect& r) {
    Rect clip = r;
    if (!clipStack_.empty()) {
        const Rect& prev = clipStack_.back();
        float x0 = std::max(clip.x, prev.x);
        float y0 = std::max(clip.y, prev.y);
        float x1 = std::min(clip.x + clip.w, prev.x + prev.w);
        float y1 = std::min(clip.y + clip.h, prev.y + prev.h);
        clip = Rect{x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
    }
    clipStack_.push_back(clip);
    SDL_Rect sr = toSDLRect(clip);
    if (sr.w <= 0 || sr.h <= 0) {
        SDL_Rect empty{0, 0, 0, 0};
        SDL_SetRenderClipRect(ren_, &empty);
    } else {
        SDL_SetRenderClipRect(ren_, &sr);
    }
}

void Gfx::popClip() {
    if (!clipStack_.empty()) clipStack_.pop_back();
    if (clipStack_.empty()) {
        SDL_SetRenderClipRect(ren_, nullptr);
    } else {
        SDL_Rect sr = toSDLRect(clipStack_.back());
        SDL_SetRenderClipRect(ren_, &sr);
    }
}

void Gfx::pushAlpha(float a) {
    alphaStack_.push_back(clampF(clampF(a, 0.0f, 1.0f) * alpha(), 0.0f, 1.0f));
}

void Gfx::popAlpha() {
    if (!alphaStack_.empty()) alphaStack_.pop_back();
}

int Gfx::modAlpha(int a) const {
    float k = alpha();
    if (k >= 1.0f) return a;
    return clampInt(static_cast<int>(std::lround(static_cast<float>(a) * k)), 0, 255);
}

void Gfx::drawTexture(SDL_Texture* tex, const Rect& dst, Color tint, int alpha, bool flipX) {
    if (!tex) return;
    SDL_SetTextureColorMod(tex, tint.r, tint.g, tint.b);
    int a = modAlpha(tint.a * alpha / 255);
    SDL_SetTextureAlphaMod(tex, static_cast<uint8_t>(std::clamp(a, 0, 255)));
    SDL_FRect fd = toFRect(dst);
    if (flipX) {
        SDL_RenderTextureRotated(ren_, tex, nullptr, &fd, 0.0, nullptr, SDL_FLIP_HORIZONTAL);
    } else {
        SDL_RenderTexture(ren_, tex, nullptr, &fd);
    }
}

void Gfx::drawBackground(SDL_Texture* tex, float darken) {
    if (tex) {
        drawTexture(tex, Rect{0, 0, SCREEN_W, SCREEN_H}, {255, 255, 255, 255}, 255, false);
    } else {
        gradientRect(Rect{0, 0, SCREEN_W, SCREEN_H}, rgba(7, 24, 35), rgba(2, 7, 13));
    }
    if (darken > 0) backdrop(darken);
}

void Gfx::sprite(SpriteId id, float x, float y, float scale, Color tint, int alpha, bool flipX) {
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(SpriteId::COUNT)) return;
    SDL_Texture* tex = spriteTex_[idx][0];
    if (!tex) return;
    float w = spriteSize_[idx][0] * scale;
    float h = spriteSize_[idx][1] * scale;
    drawTexture(tex, Rect{std::round(x), std::round(y), w, h}, tint, alpha, flipX);
}

void Gfx::spriteAnchored(SpriteId id, float cx, float bottomY, float scale, Color tint, int alpha, bool flipX) {
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(SpriteId::COUNT)) return;
    float w = spriteSize_[idx][0] * scale;
    float h = spriteSize_[idx][1] * scale;
    sprite(id, std::round(cx - w * 0.5f), std::round(bottomY - h), scale, tint, alpha, flipX);
}

int Gfx::spriteW(SpriteId id) const {
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(SpriteId::COUNT)) return 0;
    return spriteSize_[idx][0];
}

int Gfx::spriteH(SpriteId id) const {
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(SpriteId::COUNT)) return 0;
    return spriteSize_[idx][1];
}

void Gfx::tile(int biome, TileKind kind, const Rect& dst, float brightness, int alpha) {
    if (biomeTex_.empty()) return;
    int b = clampInt(biome, 0, static_cast<int>(biomeTex_.size()) - 1);
    const BiomeTextures& bt = biomeTex_[b];
    SDL_Texture* tex = nullptr;
    int k = static_cast<int>(kind);
    const int floor0 = static_cast<int>(TileKind::Floor0);
    const int wall0 = static_cast<int>(TileKind::Wall0);
    if (k >= floor0 && k < floor0 + TILE_VARIANTS) tex = bt.floor[k - floor0];
    else if (k >= wall0 && k < wall0 + TILE_VARIANTS) tex = bt.wall[k - wall0];
    else if (k == static_cast<int>(TileKind::Water)) tex = bt.water;
    else if (k == static_cast<int>(TileKind::Acid)) tex = bt.acid;
    else if (k == static_cast<int>(TileKind::Vent)) tex = bt.vent;
    else if (k >= static_cast<int>(TileKind::Lava0) && k <= static_cast<int>(TileKind::Lava3))
        tex = bt.lava[k - static_cast<int>(TileKind::Lava0)];
    else tex = bt.voidTile;
    if (!tex) return;
    int v = static_cast<int>(std::clamp(brightness, 0.0f, 1.0f) * 255.0f);
    drawTexture(tex, dst, rgba(v, v, v, 255), alpha, false);
}

void Gfx::decal(int biome, int index, const Rect& dst, float brightness, int alpha, bool flipX) {
    if (biomeTex_.empty()) return;
    int b = clampInt(biome, 0, static_cast<int>(biomeTex_.size()) - 1);
    int i = ((index % TILE_DECALS) + TILE_DECALS) % TILE_DECALS;
    SDL_Texture* tex = biomeTex_[b].decals[i];
    if (!tex) return;
    int v = static_cast<int>(std::clamp(brightness, 0.0f, 1.0f) * 255.0f);
    drawTexture(tex, dst, rgba(v, v, v, 255), alpha, flipX);
}

void Gfx::debris(int biome, int index, const Rect& dst, int alpha, bool flipX, float angle) {
    if (biomeTex_.empty()) return;
    int b = clampInt(biome, 0, static_cast<int>(biomeTex_.size()) - 1);
    int i = ((index % TILE_DEBRIS) + TILE_DEBRIS) % TILE_DEBRIS;
    SDL_Texture* tex = biomeTex_[b].debris[i];
    if (!tex) return;
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, static_cast<uint8_t>(std::clamp(modAlpha(alpha), 0, 255)));
    SDL_FRect fd = toFRect(dst);
    SDL_FPoint center{dst.w * 0.5f, dst.h * 0.5f};
    SDL_RenderTextureRotated(ren_, tex, nullptr, &fd, static_cast<double>(angle), &center,
                             flipX ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

float Gfx::fontScale(FontId font, int size) {
    FontFace& f = fonts_[static_cast<int>(font)];
    if (!f.valid) return 1.0f;
    return stbtt_ScaleForPixelHeight(&f.info, static_cast<float>(std::max(1, size)));
}

const Gfx::FontFace* Gfx::fallbackFace(FontId font) const {
    if (font == FontId::Bold && cjkBold_.valid) return &cjkBold_;
    return cjkRegular_.valid ? &cjkRegular_ : nullptr;
}

bool Gfx::hasGlyph(const FontFace& face, uint32_t codepoint) const {
    return face.valid && stbtt_FindGlyphIndex(&face.info, static_cast<int>(codepoint)) != 0;
}

float Gfx::fallbackHeight(FontId font, int size, const FontFace& face) const {
    const float pixels = static_cast<float>(std::max(1, size)) * cjkOpticalScale(font);
    return stbtt_ScaleForPixelHeight(&face.info, pixels) * static_cast<float>(face.ascent - face.descent);
}

Gfx::Glyph& Gfx::glyph(FontId font, int size, uint32_t codepoint) {
    int fi = static_cast<int>(font);
    float pixelHeight = std::max(1, size) * pixelScale_;
    int raster64 = std::clamp(static_cast<int>(std::lround(std::max(1.0f, pixelHeight) * 64.0f)), 1, 0xFFFFFF);
    uint64_t key = (static_cast<uint64_t>(fi) << 56) | (static_cast<uint64_t>(raster64) << 32) |
                   static_cast<uint64_t>(codepoint);
    auto it = glyphs_.find(key);
    if (it != glyphs_.end()) return it->second;
    Glyph g;
    FontFace& f = fonts_[fi];
    if (!f.valid) {
        auto res = glyphs_.emplace(key, g);
        return res.first->second;
    }
    const FontFace* source = &f;
    const FontFace* fb = fallbackFace(font);
    float sourcePixels = static_cast<float>(raster64) / 64.0f;
    if (!hasGlyph(f, codepoint) && fb && hasGlyph(*fb, codepoint)) {
        source = fb;
        sourcePixels = std::max(1.0f, pixelHeight * cjkOpticalScale(font));
    }
    float scale = stbtt_ScaleForPixelHeight(&source->info, sourcePixels);
    float scaleX = scale * source->widthScale;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBitmapBox(&source->info, codepoint, scaleX, scale, &x0, &y0, &x1, &y1);
    if (x1 > x0 && y1 > y0) {
        int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0) {
            std::vector<unsigned char> bmp(static_cast<size_t>(w) * h, 0);
            stbtt_MakeCodepointBitmap(&source->info, bmp.data(), w, h, w, scaleX, scale, codepoint);
            PixelArt art(w, h);
            for (int i = 0; i < w * h; ++i) {
                int a = bmp[i];
                art.px[i] = packRGBA(rgba(255, 255, 255, a));
            }
            g.tex = artToTexture(art, false);
            g.w = w;
            g.h = h;
            g.xoff = x0;
            g.yoff = y0;
            g.hasBitmap = true;
        }
    }
    auto res = glyphs_.emplace(key, g);
    return res.first->second;
}

float Gfx::textWidthRaw(FontId font, int size, const std::string& s) {
    FontFace& f = fonts_[static_cast<int>(font)];
    if (!f.valid || s.empty()) return 0.0f;
    const FontFace* fb = fallbackFace(font);
    float maxW = 0.0f;
    size_t i = 0;
    float w = 0.0f;
    uint32_t prev = 0;
    const FontFace* prevFont = nullptr;
    while (i < s.size()) {
        uint32_t cp = utf8Next(s, i);
        if (cp == '\n') {
            maxW = std::max(maxW, w);
            w = 0.0f;
            prev = 0;
            prevFont = nullptr;
            continue;
        }
        const FontFace* source = &f;
        if (!hasGlyph(f, cp) && fb && hasGlyph(*fb, cp)) source = fb;
        float scale = stbtt_ScaleForPixelHeight(
            &source->info, static_cast<float>(std::max(1, size)) *
                               (source == &f ? 1.0f : cjkOpticalScale(font)));
        float scaleX = scale * source->widthScale;
        if (prev && prevFont == source)
            w += stbtt_GetCodepointKernAdvance(&source->info, static_cast<int>(prev), static_cast<int>(cp)) * scaleX;
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&source->info, static_cast<int>(cp), &adv, &lsb);
        w += adv * scaleX;
        prev = cp;
        prevFont = source;
    }
    maxW = std::max(maxW, w);
    return maxW;
}

float Gfx::textWidth(FontId font, int size, const std::string& s) {
    return textWidthRaw(font, size, tr(s));
}

float Gfx::lineStep(FontId font, int size) {
    FontFace& f = fonts_[static_cast<int>(font)];
    if (!f.valid) return static_cast<float>(size) * 1.25f;
    float scale = fontScale(font, size);
    float step = static_cast<float>(f.ascent - f.descent) * scale;
    // Chinese glyphs come from the fallback face and need a taller line box,
    // otherwise wrapped paragraphs would collide. Other languages keep the
    // original compact rhythm of the primary fonts.
    if (i18nLanguage() == Lang::Chinese) {
        if (const FontFace* fb = fallbackFace(font)) step = std::max(step, fallbackHeight(font, size, *fb));
    }
    return std::max(static_cast<float>(size), std::round(step));
}

int Gfx::drawTextRaw(FontId font, int size, float x, float y, Color color, const std::string& s, TextAlign align,
                     bool shadow) {
    FontFace& f = fonts_[static_cast<int>(font)];
    if (!f.valid || s.empty()) return 0;
    const FontFace* fb = fallbackFace(font);
    float scale = fontScale(font, size);
    float drawScale = pixelScale_;
    int ascent = static_cast<int>(std::lround(f.ascent * scale * drawScale));
    int step = static_cast<int>(std::lround(lineStep(font, size)));
    int shadowOff = std::max(1, static_cast<int>(std::lround(static_cast<float>(size) / 18.0f * drawScale)));
    int maxW = 0;

    auto drawOneLine = [&](const std::string& line, float lineY, bool isShadow, Color colorIn) {
        float w = textWidthRaw(font, size, line);
        maxW = std::max(maxW, static_cast<int>(std::lround(w)));
        float penX = x;
        if (align == TextAlign::Center) penX = x - w * 0.5f;
        else if (align == TextAlign::Right) penX = x - w;
        int baseline = static_cast<int>(std::lround(lineY * drawScale)) + ascent;
        float pen = static_cast<float>(std::lround(penX * drawScale));
        if (isShadow) {
            pen += shadowOff;
            baseline += shadowOff;
        }
        uint32_t prev = 0;
        const FontFace* prevFont = nullptr;
        size_t i = 0;
        while (i < line.size()) {
            uint32_t cp = utf8Next(line, i);
            const FontFace* source = &f;
            if (!hasGlyph(f, cp) && fb && hasGlyph(*fb, cp)) source = fb;
            float sourceScale = stbtt_ScaleForPixelHeight(
                &source->info, static_cast<float>(std::max(1, size)) *
                                   (source == &f ? 1.0f : cjkOpticalScale(font)));
            float sourceScaleX = sourceScale * source->widthScale;
            if (prev && prevFont == source)
                pen += stbtt_GetCodepointKernAdvance(&source->info, static_cast<int>(prev), static_cast<int>(cp)) *
                       sourceScaleX * drawScale;
            Glyph& g = glyph(font, size, cp);
            if (g.hasBitmap && g.tex) {
                SDL_FRect dst{ (static_cast<float>(std::lround(pen)) + g.xoff) / drawScale,
                               (static_cast<float>(baseline) + g.yoff) / drawScale,
                               static_cast<float>(g.w) / drawScale,
                               static_cast<float>(g.h) / drawScale };
                SDL_SetTextureColorMod(g.tex, colorIn.r, colorIn.g, colorIn.b);
                SDL_SetTextureAlphaMod(g.tex, modAlpha(colorIn.a));
                SDL_RenderTexture(ren_, g.tex, nullptr, &dst);
            }
            int adv = 0, lsb = 0;
            stbtt_GetCodepointHMetrics(&source->info, static_cast<int>(cp), &adv, &lsb);
            pen += adv * sourceScaleX * drawScale;
            prev = cp;
            prevFont = source;
        }
    };

    float curY = y;
    size_t start = 0;
    while (start <= s.size()) {
        size_t nl = s.find('\n', start);
        std::string line = s.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (shadow) drawOneLine(line, curY, true, rgba(0, 4, 8, 190));
        drawOneLine(line, curY, false, color);
        if (nl == std::string::npos) break;
        start = nl + 1;
        curY += step;
    }
    return maxW;
}

int Gfx::text(FontId font, int size, float x, float y, Color color, const std::string& s, TextAlign align,
              bool shadow) {
    return drawTextRaw(font, size, x, y, color, tr(s), align, shadow);
}

std::vector<std::string> Gfx::wrapTextRaw(FontId font, int size, const std::string& s, float maxWidth) {
    std::vector<std::string> lines;
    if (s.empty()) {
        lines.push_back("");
        return lines;
    }
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t nl = s.find('\n', pos);
        std::string para = s.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (para.empty()) {
            lines.push_back("");
        } else {
            std::vector<std::string> words;
            size_t i = 0;
            std::string cur;
            while (i < para.size()) {
                if (para[i] == ' ') {
                    if (!cur.empty()) {
                        words.push_back(cur);
                        cur.clear();
                    }
                    ++i;
                } else {
                    cur += nextUtf8Chunk(para, i);
                }
            }
            if (!cur.empty()) words.push_back(cur);
            std::string line;
            std::function<void(const std::string&)> appendWord;
            appendWord = [&](const std::string& word) {
                if (line.empty()) {
                    if (textWidthRaw(font, size, word) <= maxWidth) {
                        line = word;
                        return;
                    }
                    std::string part;
                    size_t k = 0;
                    while (k < word.size()) {
                        std::string chunk = nextUtf8Chunk(word, k);
                        std::string trial = part + chunk;
                        if (!part.empty() && textWidthRaw(font, size, trial) > maxWidth) {
                            lines.push_back(part);
                            part = chunk;
                        } else {
                            part = trial;
                        }
                    }
                    line = part;
                } else {
                    std::string trial = line + " " + word;
                    if (textWidthRaw(font, size, trial) <= maxWidth) {
                        line = trial;
                    } else {
                        lines.push_back(line);
                        line.clear();
                        appendWord(word);
                    }
                }
            };
            for (const auto& w : words) appendWord(w);
            if (!line.empty()) lines.push_back(line);
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
        if (pos == s.size()) {
            lines.push_back("");
            break;
        }
    }
    if (lines.empty()) lines.push_back("");
    return lines;
}

std::vector<std::string> Gfx::wrapText(FontId font, int size, const std::string& s, float maxWidth) {
    return wrapTextRaw(font, size, tr(s), maxWidth);
}

float Gfx::wrappedHeight(FontId font, int size, const std::string& s, float maxWidth, float lineGap) {
    auto lines = wrapTextRaw(font, size, tr(s), maxWidth);
    if (lines.empty()) return 0.0f;
    return lines.size() * lineStep(font, size) + (lines.size() - 1) * lineGap;
}

float Gfx::textWrapped(FontId font, int size, float x, float y, float maxWidth, Color color, const std::string& s,
                       float lineGap, bool shadow, TextAlign align) {
    const std::string text = tr(s);
    auto lines = wrapTextRaw(font, size, text, maxWidth);
    float step = lineStep(font, size);
    float curY = y;
    for (size_t i = 0; i < lines.size(); ++i) {
        float px = x;
        float w = textWidthRaw(font, size, lines[i]);
        if (align == TextAlign::Center) px = x + w * 0.5f;
        if (align == TextAlign::Right) px = x + w;
        // text() expects x as anchor: Left -> start, Center -> center, Right -> right edge.
        float anchor = x + maxWidth * 0.5f;
        if (align == TextAlign::Left) anchor = x;
        else if (align == TextAlign::Right) anchor = x + maxWidth;
        (void)w;
        drawTextRaw(font, size, anchor, curY, color, lines[i], align, shadow);
        curY += step + (i + 1 < lines.size() ? lineGap : 0.0f);
    }
    return curY - y;
}

// ---------------------------------------------------------------------------
// Buttons
// ---------------------------------------------------------------------------

bool Gfx::button(const Rect& r, const std::string& label, int action, ButtonStyle style, bool enabled,
                 int fontSize, bool selected) {
    ensureButtonsRegistered(r, action, enabled);
    const std::string labelText = tr(label);
    bool hover = enabled && mouseIn(r);
    Color textColor = pal::Text;
    switch (style) {
        case ButtonStyle::Primary: {
            Color top = hover ? rgba(26, 120, 126, 255) : rgba(16, 86, 96, 255);
            Color bottom = hover ? rgba(12, 58, 72, 255) : rgba(8, 38, 50, 255);
            if (!enabled) {
                top = rgba(22, 42, 50, 255);
                bottom = rgba(12, 24, 32, 255);
                textColor = pal::TextMuted;
            }
            gradientRect(r, top, bottom, false);
            rectOutline(r, enabled ? (hover ? pal::CyanBright : pal::Cyan) : pal::Border, hover ? 1.5f : 1.0f);
            if (hover) glow(r.cx(), r.cy(), r.w * 0.55f, withAlpha(pal::Cyan, 45), 1.0f);
            fillRect(Rect{r.x, r.y, 3, r.h}, enabled ? (hover ? pal::White : pal::Cyan) : pal::Border);
            drawTextRaw(FontId::Bold, fontSize, r.cx() + 1, r.y + (r.h - fontSize) * 0.5f - 2, textColor, labelText,
                 TextAlign::Center, true);
            break;
        }
        case ButtonStyle::Ghost: {
            fillRect(r, hover ? pal::PanelHi : Color{7, 23, 32, 205});
            rectOutline(r, enabled ? (hover ? pal::CyanBright : pal::Border) : pal::Border, 1.0f);
            if (hover) {
                fillRect(Rect{r.x, r.y, 3, r.h}, pal::Cyan);
                glow(r.cx(), r.cy(), r.w * 0.55f, withAlpha(pal::Cyan, 25), 1.0f);
            }
            textColor = !enabled ? pal::TextMuted : (hover ? pal::White : pal::CyanBright);
            drawTextRaw(FontId::Bold, fontSize, r.cx(), r.y + (r.h - fontSize) * 0.5f - 2, textColor, labelText,
                 TextAlign::Center, true);
            break;
        }
        case ButtonStyle::Menu: {
            bool hot = hover || selected;
            if (hot) {
                gradientRect(r, rgba(16, 78, 86, 230), rgba(7, 30, 42, 210), true);
                glow(r.x + r.w * 0.6f, r.cy(), r.w * 0.55f, withAlpha(pal::Cyan, 36), 1.0f);
            } else {
                fillRect(r, rgba(5, 19, 28, 150));
            }
            rectOutline(r, hot ? pal::CyanBright : withAlpha(pal::Border, 210), 1.0f);
            fillRect(Rect{r.x, r.y, 4, r.h}, hot ? pal::CyanBright : pal::Teal);
            // Chevron.
            float ax = r.x + 20, ay = r.cy();
            if (hot) {
                fillRect(Rect{ax, ay - 2, 3, 4}, pal::CyanBright);
                fillRect(Rect{ax + 3, ay - 1, 3, 2}, pal::CyanBright);
                fillRect(Rect{ax + 6, ay, 3, 1}, pal::CyanBright);
            }
            drawTextRaw(FontId::Bold, fontSize, r.x + 38, r.y + (r.h - fontSize) * 0.5f - 2,
                 hot ? pal::White : pal::Text, labelText, TextAlign::Left, true);
            break;
        }
        case ButtonStyle::Small: {
            fillRect(r, selected ? rgba(17, 74, 82, 240) : (hover ? pal::PanelHi : rgba(6, 20, 29, 220)));
            rectOutline(r, selected ? pal::CyanBright : (hover ? pal::BorderHi : pal::Border), selected ? 1.5f : 1.0f);
            textColor = !enabled ? pal::TextMuted : (selected ? pal::White : (hover ? pal::CyanBright : pal::TextDim));
            drawTextRaw(FontId::Pixel, fontSize, r.cx(), r.y + (r.h - fontSize) * 0.5f - 1, textColor, labelText,
                 TextAlign::Center, false);
            break;
        }
        case ButtonStyle::Danger: {
            fillRect(r, hover ? rgba(95, 24, 38, 235) : rgba(54, 16, 28, 220));
            rectOutline(r, enabled ? (hover ? pal::Red : pal::Crimson) : pal::Border, 1.0f);
            if (hover) glow(r.cx(), r.cy(), r.w * 0.55f, withAlpha(pal::Red, 30), 1.0f);
            textColor = enabled ? (hover ? pal::White : rgba(255, 170, 180, 255)) : pal::TextMuted;
            drawTextRaw(FontId::Bold, fontSize, r.cx(), r.y + (r.h - fontSize) * 0.5f - 2, textColor, labelText,
                 TextAlign::Center, true);
            break;
        }
    }
    return hover;
}

void Gfx::hitRegion(const Rect& r, int action, bool enabled) {
    ensureButtonsRegistered(r, action, enabled);
}

void Gfx::ensureButtonsRegistered(const Rect& r, int action, bool enabled) {
    if (!buttons_) return;
    buttons_->push_back(UIButton{r, action, enabled});
}

}  // namespace triton
