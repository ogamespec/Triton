// Offline exporter for the 32 ancient-artifact sprites from the SDL build.
// From the repository root (SDL3 headers come from the configured CMake build):
//   g++ -std=c++20 -O2 -I src -I build/_deps/sdl3-src/include \
//       web/tools/export_artifacts.cpp -o /tmp/export_artifacts
//   /tmp/export_artifacts > build/artifact-sprites.json
// Wrap the JSON rows into `export const ARTIFACT_ART = [...]` to refresh
// web/frontend/js/artifact-sprites-data.js. The sprite routine only needs the
// palette colours that mirror artifactDefs() in src/artifacts.cpp.
#include "artifacts.h"
#include "sprites.h"

#include <cstdio>
#include <string>
#include <vector>

namespace triton {

PixelArt::PixelArt(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, 0) {}
uint32_t& PixelArt::at(int x, int y) { return px[static_cast<size_t>(y) * w + x]; }
uint32_t PixelArt::at(int x, int y) const { return px[static_cast<size_t>(y) * w + x]; }

// Mirrors artifactDefs() colours from src/artifacts.cpp (makeBaseDefs).
const std::vector<ArtifactDef>& artifactDefs() {
    static const std::vector<ArtifactDef> defs = {
        {"", "", {}, pal::Red}, {"", "", {}, pal::Cyan}, {"", "", {}, pal::Amber}, {"", "", {}, pal::Text},
        {"", "", {}, pal::Green}, {"", "", {}, pal::Violet}, {"", "", {}, pal::Cyan}, {"", "", {}, pal::Cyan},
        {"", "", {}, pal::Cyan}, {"", "", {}, pal::Violet}, {"", "", {}, pal::Violet}, {"", "", {}, pal::Amber},
        {"", "", {}, pal::Violet}, {"", "", {}, pal::Red}, {"", "", {}, pal::Green}, {"", "", {}, pal::Violet},
        {"", "", {}, pal::Text}, {"", "", {}, pal::Green}, {"", "", {}, pal::Amber}, {"", "", {}, pal::Violet},
        {"", "", {}, pal::Amber}, {"", "", {}, pal::Amber}, {"", "", {}, pal::Amber}, {"", "", {}, pal::Yellow},
        {"", "", {}, pal::Red}, {"", "", {}, pal::Green}, {"", "", {}, pal::Green}, {"", "", {}, pal::Cyan},
        {"", "", {}, pal::Text}, {"", "", {}, pal::Red}, {"", "", {}, pal::Cyan}, {"", "", {}, pal::Yellow},
    };
    return defs;
}

}  // namespace triton

#include "artifact_sprites.cpp"

static void emitBase64(const unsigned char* data, int len) {
    static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < len; i += 3) {
        const int b0 = data[i];
        const int b1 = i + 1 < len ? data[i + 1] : 0;
        const int b2 = i + 2 < len ? data[i + 2] : 0;
        std::putchar(alphabet[b0 >> 2]);
        std::putchar(alphabet[((b0 & 3) << 4) | (b1 >> 4)]);
        std::putchar(i + 1 < len ? alphabet[((b1 & 15) << 2) | (b2 >> 6)] : '=');
        std::putchar(i + 2 < len ? alphabet[b2 & 63] : '=');
    }
}

int main() {
    std::puts("[");
    for (int i = 0; i < triton::ARTIFACT_COUNT; ++i) {
        triton::PixelArt art = triton::artifactSpriteArt(i);
        std::vector<unsigned char> rgba(static_cast<size_t>(art.w) * art.h * 4);
        for (size_t p = 0; p < art.px.size(); ++p) {
            const triton::Color c = triton::unpackRGBA(art.px[p]);
            rgba[p * 4 + 0] = static_cast<unsigned char>(c.r);
            rgba[p * 4 + 1] = static_cast<unsigned char>(c.g);
            rgba[p * 4 + 2] = static_cast<unsigned char>(c.b);
            rgba[p * 4 + 3] = static_cast<unsigned char>(c.a);
        }
        std::printf("  { \"w\": %d, \"h\": %d, \"data\": \"", art.w, art.h);
        emitBase64(rgba.data(), static_cast<int>(rgba.size()));
        std::printf("\" }%s\n", i + 1 < triton::ARTIFACT_COUNT ? "," : "");
    }
    std::puts("]");
    return 0;
}
