#pragma once

#include "core.h"
#include "sprites.h"
#include "stb_truetype.h"

#include <stack>

namespace triton {

enum class FontId : int { Regular = 0, Bold = 1, Pixel = 2 };
enum class TextAlign : int { Left = 0, Center = 1, Right = 2 };
enum class ButtonStyle : int { Primary, Ghost, Menu, Small, Danger };
// The Abyssal event's tile art set («Мёртвая равнина») is appended after the
// campaign biome sets — this is its index in the texture table.
constexpr int ABYSSAL_ART_INDEX = 9;  // == biomeDefs().size()
// «Перелом ковчегов»: the second appended set, used by seed-ark tiles (TF_ARK).
constexpr int ARK_ART_INDEX = 10;     // == biomeDefs().size() + 1
enum class TileKind : int {
    Floor0 = 0,
    Floor1 = 1,
    Floor2 = 2,
    Floor3 = 3,
    Floor4 = 4,
    Floor5 = 5,
    Floor6 = 6,
    Floor7 = 7,
    Wall0 = 8,
    Wall1 = 9,
    Wall2 = 10,
    Wall3 = 11,
    Wall4 = 12,
    Wall5 = 13,
    Wall6 = 14,
    Wall7 = 15,
    Water = 16,
    Acid = 17,
    Vent = 18,
    Void = 19,
    Lava0 = 20,
    Lava1 = 21,
    Lava2 = 22,
    Lava3 = 23
};

struct UIButton {
    Rect rect;
    int action = 0;
    bool enabled = true;
};

class Gfx {
public:
    bool init(SDL_Renderer* renderer, const std::string& assetDir);
    void shutdown();

    SDL_Renderer* raw() const { return ren_; }
    const std::string& assetDir() const { return assetDir_; }

    void setButtons(std::vector<UIButton>* buttons) { buttons_ = buttons; }
    void setMouse(float x, float y) {
        mouseX_ = x;
        mouseY_ = y;
    }
    void setTime(float t) { time_ = t; }
    float time() const { return time_; }
    bool mouseIn(const Rect& r) const { return r.contains(mouseX_, mouseY_); }
    // Device pixels per logical (1280x720) pixel. Text is rasterized at this
    // scale so glyphs are never resampled when the window is larger than 720p.
    void setPixelScale(float s) { pixelScale_ = s > 0.0f ? s : 1.0f; }
    float pixelScale() const { return pixelScale_; }

    // Primitive drawing (logical 1280x720 coordinates).
    void clear(Color c);
    void fillRect(const Rect& r, Color color);
    void rectOutline(const Rect& r, Color color, float thickness = 1.0f);
    void line(float x0, float y0, float x1, float y1, Color color, float thickness = 1.0f);
    void gradientRect(const Rect& r, Color top, Color bottom, bool horizontal = false);
    void circle(float cx, float cy, float radius, Color color);
    void ring(float cx, float cy, float radius, Color color, float thickness = 1.0f);
    void panel(const Rect& r, Color fill = pal::Panel, Color border = pal::Border, bool corners = true);
    void cornerBrackets(const Rect& r, Color color, float len = 10.0f, float thick = 2.0f);
    void scanlines(const Rect& r, Color color, int spacing = 4, int alpha = 24);
    void vignette(float alpha = 1.0f);
    void glow(float cx, float cy, float radius, Color color, float strength = 1.0f);
    void backdrop(float alpha);
    void pushClip(const Rect& r);
    void popClip();
    // Layered transparency: everything drawn between pushAlpha/popAlpha is
    // faded by the given factor (multiplied with any outer layer).
    void pushAlpha(float a);
    void popAlpha();
    float alpha() const { return alphaStack_.empty() ? 1.0f : alphaStack_.back(); }

    // Textures and sprites.
    void drawTexture(SDL_Texture* tex, const Rect& dst, Color tint = {255, 255, 255, 255}, int alpha = 255,
                     bool flipX = false);
    void drawBackground(SDL_Texture* tex, float darken = 0.0f);
    void sprite(SpriteId id, float x, float y, float scale = 1.0f, Color tint = {255, 255, 255, 255},
                int alpha = 255, bool flipX = false);
    void spriteAnchored(SpriteId id, float cx, float bottomY, float scale = 1.0f,
                        Color tint = {255, 255, 255, 255}, int alpha = 255, bool flipX = false);
    int spriteW(SpriteId id) const;
    int spriteH(SpriteId id) const;
    void tile(int biome, TileKind kind, const Rect& dst, float brightness = 1.0f, int alpha = 255);
    // Translucent floor overlay scattered by the map renderer.
    void decal(int biome, int index, const Rect& dst, float brightness = 1.0f, int alpha = 255,
               bool flipX = false);
    // Small drifting debris piece. `angle` is in degrees, rotating around the
    // centre of `dst`.
    void debris(int biome, int index, const Rect& dst, int alpha = 255, bool flipX = false,
                float angle = 0.0f);

    SDL_Texture* titleBg() const { return titleBg_; }
    SDL_Texture* stationBg() const { return stationBg_; }
    SDL_Texture* transportBg() const { return transportBg_; }
    SDL_Texture* lavaBg() const { return lavaBg_; }
    SDL_Texture* abyssalBg() const { return abyssalBg_; }
    SDL_Texture* abyssalCave() const { return abyssalCave_; }
    SDL_Texture* abyssalArk() const { return abyssalArk_; }
    SDL_Texture* abyssalSchool() const { return abyssalSchool_; }
    // Story Mode event art from design/necropolis_event_assets_full_pack.zip.
    // kind: 0 = background, 1 = card, 2 = motif. The source crops are
    // low-resolution placeholders; the screens stretch them to their target
    // rectangles and higher-resolution BMPs can replace them in place.
    static constexpr int STORY_ART_COUNT = 15;
    SDL_Texture* storyArt(int eventIndex, int kind) const {
        if (eventIndex < 0 || eventIndex >= STORY_ART_COUNT || kind < 0 || kind > 2) return nullptr;
        return storyArt_[eventIndex][kind];
    }

    // Text.
    int text(FontId font, int size, float x, float y, Color color, const std::string& s,
             TextAlign align = TextAlign::Left, bool shadow = false);
    float textWidth(FontId font, int size, const std::string& s);
    float lineStep(FontId font, int size);
    std::vector<std::string> wrapText(FontId font, int size, const std::string& s, float maxWidth);
    float wrappedHeight(FontId font, int size, const std::string& s, float maxWidth, float lineGap = 2.0f);
    float textWrapped(FontId font, int size, float x, float y, float maxWidth, Color color,
                      const std::string& s, float lineGap = 2.0f, bool shadow = false,
                      TextAlign align = TextAlign::Left);

    // Immediate-mode-ish button: registers itself for the next click dispatch and returns hovered state.
    bool button(const Rect& r, const std::string& label, int action, ButtonStyle style = ButtonStyle::Primary,
                bool enabled = true, int fontSize = 22, bool selected = false);
    void hitRegion(const Rect& r, int action, bool enabled = true);

    int screenW() const { return SCREEN_W; }
    int screenH() const { return SCREEN_H; }

private:
    struct FontFace {
        std::vector<unsigned char> data;
        stbtt_fontinfo info{};
        int ascent = 0, descent = 0, lineGap = 0;
        bool valid = false;
        // Horizontal stretch for fonts whose native advance is too condensed.
        float widthScale = 1.0f;
    };
    struct Glyph {
        SDL_Texture* tex = nullptr;
        int w = 0, h = 0;
        int xoff = 0, yoff = 0;
        bool hasBitmap = false;
    };
    struct BiomeTextures {
        SDL_Texture* floor[TILE_VARIANTS]{};
        SDL_Texture* wall[TILE_VARIANTS]{};
        SDL_Texture* water = nullptr;
        SDL_Texture* acid = nullptr;
        SDL_Texture* vent = nullptr;
        SDL_Texture* lava[4]{};
        SDL_Texture* voidTile = nullptr;
        SDL_Texture* decals[TILE_DECALS]{};
        SDL_Texture* debris[TILE_DEBRIS]{};
    };

    SDL_Texture* artToTexture(const PixelArt& art, bool linear = false);
    SDL_Texture* loadBmpTexture(const std::string& path);
    bool loadFontFace(FontFace& face, const std::string& path, float widthScale);
    void registerOwned(SDL_Texture* tex);
    Glyph& glyph(FontId font, int size, uint32_t codepoint);
    float fontScale(FontId font, int size);
    const FontFace* fallbackFace(FontId font) const;
    float fallbackHeight(FontId font, int size, const FontFace& face) const;
    bool hasGlyph(const FontFace& face, uint32_t codepoint) const;
    int drawTextRaw(FontId font, int size, float x, float y, Color color, const std::string& s, TextAlign align,
                    bool shadow);
    float textWidthRaw(FontId font, int size, const std::string& s);
    std::vector<std::string> wrapTextRaw(FontId font, int size, const std::string& s, float maxWidth);
    std::string joinPath(const std::string& a, const std::string& b) const;
    void ensureButtonsRegistered(const Rect& r, int action, bool enabled);
    int modAlpha(int a) const;

    SDL_Renderer* ren_ = nullptr;
    std::string assetDir_;
    float mouseX_ = -1000, mouseY_ = -1000;
    float time_ = 0;
    float pixelScale_ = 1.0f;
    std::vector<UIButton>* buttons_ = nullptr;

    std::vector<SDL_Texture*> owned_;
    std::array<FontFace, 3> fonts_{};
    // CJK fallback faces for the Regular and Bold families. The UI font
    // (Handjet) reuses the Regular fallback; its glyphs are condensed, so the
    // fallback is drawn slightly smaller to keep the same optical size.
    FontFace cjkRegular_{};
    FontFace cjkBold_{};
    std::unordered_map<uint64_t, Glyph> glyphs_;
    std::array<std::array<SDL_Texture*, 3>, static_cast<int>(SpriteId::COUNT)> spriteTex_{};
    std::array<std::array<int, 2>, static_cast<int>(SpriteId::COUNT)> spriteSize_{};
    std::vector<BiomeTextures> biomeTex_;
    SDL_Texture* glowTex_ = nullptr;
    SDL_Texture* vignetteTex_ = nullptr;
    SDL_Texture* titleBg_ = nullptr;
    SDL_Texture* stationBg_ = nullptr;
    SDL_Texture* transportBg_ = nullptr;
    SDL_Texture* lavaBg_ = nullptr;
    SDL_Texture* abyssalBg_ = nullptr;
    SDL_Texture* abyssalCave_ = nullptr;
    SDL_Texture* abyssalArk_ = nullptr;
    SDL_Texture* abyssalSchool_ = nullptr;
    SDL_Texture* storyArt_[STORY_ART_COUNT][3]{};
    std::vector<Rect> clipStack_;
    std::vector<float> alphaStack_;
    std::vector<SDL_Texture*> cursorIconCache_;
};

}  // namespace triton
