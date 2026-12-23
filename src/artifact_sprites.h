#pragma once

#include "sprites.h"

namespace triton {

// Pixel art for the 32 ancient artifacts (32×32). Kept out of the main sprite
// module so the artifact collection stays an isolated visual set.
PixelArt artifactSpriteArt(int index);

}  // namespace triton
