#pragma once

#include "core.h"
#include "sprites.h"
#include "stb_truetype.h"

#include <stack>

namespace triton {

enum class FontId : int { Regular = 0, Bold = 1, Pixel = 2 };
enum class TextAlign : int { Left = 0, Center = 1, Right = 2 };
enum class ButtonStyle : int { Primary, Ghost, Menu, Small, Danger };
enum class TileKind : int {
    Floor0 = 0,
    Floor1 = 1,
    Floor2 = 2,
    Floor3 = 3,
    Wall0 = 4,
    Wall1 = 5,
    Wall2 = 6,
    Wall3 = 7,
    Water = 8,
    Acid = 9,
    Vent = 10,
    Void = 11,
    Lava0 = 12,
    Lava1 = 13,
    Lava2 = 14,
    Lava3 = 15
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

    SDL_Texture* titleBg() const { return titleBg_; }
    SDL_Texture* stationBg() const { return stationBg_; }
    SDL_Texture* transportBg() const { return transportBg_; }
    SDL_Texture* lavaBg() const { return lavaBg_; }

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
        bool crisp = false;
    };
    struct Glyph {
        SDL_Texture* tex = nullptr;
        int w = 0, h = 0;
        int xoff = 0, yoff = 0;
        bool hasBitmap = false;
    };
    struct BiomeTextures {
        SDL_Texture* floor[4]{};
        SDL_Texture* wall[4]{};
        SDL_Texture* water = nullptr;
        SDL_Texture* acid = nullptr;
        SDL_Texture* vent = nullptr;
        SDL_Texture* lava[4]{};
        SDL_Texture* voidTile = nullptr;
    };

    SDL_Texture* artToTexture(const PixelArt& art, bool linear = false);
    SDL_Texture* loadBmpTexture(const std::string& path);
    void registerOwned(SDL_Texture* tex);
    Glyph& glyph(FontId font, int size, uint32_t codepoint);
    float fontScale(FontId font, int size);
    std::string joinPath(const std::string& a, const std::string& b) const;
    void ensureButtonsRegistered(const Rect& r, int action, bool enabled);

    SDL_Renderer* ren_ = nullptr;
    std::string assetDir_;
    float mouseX_ = -1000, mouseY_ = -1000;
    float time_ = 0;
    float pixelScale_ = 1.0f;
    std::vector<UIButton>* buttons_ = nullptr;

    std::vector<SDL_Texture*> owned_;
    std::array<FontFace, 3> fonts_{};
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
    std::vector<Rect> clipStack_;
    std::vector<SDL_Texture*> cursorIconCache_;
};

}  // namespace triton
