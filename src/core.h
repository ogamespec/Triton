#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "i18n.h"

namespace triton {

constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr int TILE = 32;

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

inline constexpr Color rgba(int r, int g, int b, int a = 255) {
    return Color{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b),
                 static_cast<uint8_t>(a)};
}

inline Color withAlpha(Color c, int a) {
    c.a = static_cast<uint8_t>(std::clamp(a, 0, 255));
    return c;
}

inline Color mixColor(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return rgba(static_cast<int>(a.r + (b.r - a.r) * t + 0.5f),
                static_cast<int>(a.g + (b.g - a.g) * t + 0.5f),
                static_cast<int>(a.b + (b.b - a.b) * t + 0.5f),
                static_cast<int>(a.a + (b.a - a.a) * t + 0.5f));
}

inline Color scaleColor(Color c, float k) {
    return rgba(static_cast<int>(std::clamp(c.r * k, 0.0f, 255.0f)),
                static_cast<int>(std::clamp(c.g * k, 0.0f, 255.0f)),
                static_cast<int>(std::clamp(c.b * k, 0.0f, 255.0f)), c.a);
}

namespace pal {
inline constexpr Color Bg{3, 8, 15, 255};
inline constexpr Color BgDeep{2, 5, 10, 255};
inline constexpr Color Panel{6, 18, 27, 238};
inline constexpr Color PanelHi{10, 31, 41, 246};
inline constexpr Color PanelSoft{7, 23, 32, 220};
inline constexpr Color Border{24, 72, 88, 255};
inline constexpr Color BorderHi{64, 180, 186, 255};
inline constexpr Color Cyan{79, 227, 224, 255};
inline constexpr Color CyanBright{166, 252, 250, 255};
inline constexpr Color CyanDim{90, 148, 158, 255};
inline constexpr Color Teal{34, 140, 146, 255};
inline constexpr Color Green{69, 214, 141, 255};
inline constexpr Color GreenDim{42, 112, 86, 255};
inline constexpr Color Text{214, 240, 238, 255};
inline constexpr Color TextDim{132, 170, 178, 255};
inline constexpr Color TextMuted{82, 112, 124, 255};
inline constexpr Color White{240, 252, 250, 255};
inline constexpr Color Amber{255, 190, 92, 255};
inline constexpr Color Orange{240, 138, 70, 255};
inline constexpr Color Red{255, 92, 110, 255};
inline constexpr Color Crimson{188, 44, 78, 255};
inline constexpr Color Violet{157, 120, 255, 255};
inline constexpr Color Magenta{224, 102, 255, 255};
inline constexpr Color Yellow{255, 224, 130, 255};
inline constexpr Color Black{0, 0, 0, 255};
}  // namespace pal

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    Rect() = default;
    template <typename A, typename B, typename C, typename D,
              typename = std::enable_if_t<std::is_arithmetic_v<A> && std::is_arithmetic_v<B> &&
                                          std::is_arithmetic_v<C> && std::is_arithmetic_v<D>>>
    Rect(A x_, B y_, C w_, D h_)
        : x(static_cast<float>(x_)), y(static_cast<float>(y_)), w(static_cast<float>(w_)),
          h(static_cast<float>(h_)) {}

    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    Rect inset(float d) const { return Rect{x + d, y + d, w - 2 * d, h - 2 * d}; }
};

struct Vec2i {
    int x = 0, y = 0;
    bool operator==(const Vec2i& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Vec2i& o) const { return !(*this == o); }
};

class RNG {
public:
    explicit RNG(uint64_t seed = 0x9e3779b97f4a7c15ULL) : s_(seed ? seed : 0x9e3779b97f4a7c15ULL) { nextU64(); }

    uint64_t nextU64() {
        uint64_t z = (s_ += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    uint32_t next() { return static_cast<uint32_t>(nextU64() >> 32); }
    int range(int lo, int hi) {
        if (hi <= lo) return lo;
        return lo + static_cast<int>(nextU64() % static_cast<uint64_t>(hi - lo + 1));
    }
    float unit() { return static_cast<float>(nextU64() >> 40) * (1.0f / 16777216.0f); }
    bool chance(float p) { return unit() < p; }
    // Raw SplitMix64 state, used by the mid-dive snapshot. The constructor
    // warms up the generator once, so restoring must bypass it via setState().
    uint64_t state() const { return s_; }
    void setState(uint64_t state) { s_ = state ? state : 0x9e3779b97f4a7c15ULL; }
    template <class T>
    const T& pick(const std::vector<T>& v) {
        return v[static_cast<size_t>(nextU64() % v.size())];
    }
    template <class T>
    void shuffle(std::vector<T>& v) {
        for (size_t i = v.size(); i > 1; --i) {
            size_t j = static_cast<size_t>(nextU64() % i);
            std::swap(v[i - 1], v[j]);
        }
    }

private:
    uint64_t s_;
};

inline std::string fmt(const char* format, ...) {
    // Human-readable messages keep their Russian source text as the catalog
    // key. Internal/non-format strings simply pass through unchanged.
    std::string translated = tr(format);
    char buffer[4096];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), translated.c_str(), args);
    va_end(args);
    return std::string(buffer);
}

inline bool isUpperRu(unsigned char c) { return false; (void)c; }

inline int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }
inline float clampF(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

inline uint64_t nowSeed() {
    uint64_t t = static_cast<uint64_t>(SDL_GetPerformanceCounter());
    uint64_t x = static_cast<uint64_t>(SDL_GetTicksNS());
    return (t * 0x9e3779b97f4a7c15ULL) ^ (x << 1) ^ 0x72697454ULL;
}

}  // namespace triton
