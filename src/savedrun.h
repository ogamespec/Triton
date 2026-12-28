#pragma once

#include "game.h"

#include <ctime>
#include <string>
#include <vector>

namespace triton {

// A mid-dive snapshot stores a small gameplay thumbnail alongside the full
// deterministic state. The menu draws it at its native size in the programme
// journal card, so the capture code and the card share these dimensions.
constexpr int RUN_THUMBNAIL_W = 360;
constexpr int RUN_THUMBNAIL_H = 219;

// Preview of a resumable dive. Only this small prefix is decoded to draw the
// main menu; loading the actual snapshot happens when the player continues.
struct SavedRunPreview {
    bool valid = false;
    GameMode mode = GameMode::Campaign;
    int shuttleIdx = 0;
    int sector = 1;
    int turns = 0;
    int wave = 0;
    int hp = 0;
    int maxHp = 0;
    int oxygenPercent = 0;
    int carried = 0;
    int thumbnailWidth = 0;
    int thumbnailHeight = 0;
    std::vector<uint8_t> thumbnail;  // RGBA32 pixels, row-major
    std::time_t savedAt = 0;
};

// Path of the single suspended-dive file, next to the profile.
std::string defaultRunPath();

// Small menu-facing description derived from the live state.
SavedRunPreview makeSavedRunPreview(const Game& game);

// Serialise an active Game (all modes, including RNG and level state). The
// on-disk format is versioned and guarded by a checksum; writes are atomic.
bool saveRunSnapshot(const Game& game, int resumeOverlay, int resumeLoreIndex,
                     const std::vector<uint8_t>& thumbnail, int thumbnailWidth, int thumbnailHeight,
                     const std::string& path);

// Decode only the preview prefix. Returns false for a missing, truncated,
// corrupt or incompatible file and leaves `preview` untouched on failure.
bool loadRunPreview(const std::string& path, SavedRunPreview& preview);

// Restore the full run into `out`. The restored Game is rebound to `profile`
// and, for the Abyssal event, to `world` (whose seed must match the snapshot).
// `resumeOverlay` uses Overlay's integer value; only Lore and Choice are
// persisted, other overlays resume directly into play.
bool loadRunSnapshot(Game& out, Profile& profile, AbyssalWorld* world, int& resumeOverlay, int& resumeLoreIndex,
                     const std::string& path);

bool deleteRunSnapshot(const std::string& path);

// Localised one-line description ("СЕКТОР 03 · ХОД 42 · КИСЛОРОД 72%") for
// the resume card under the thumbnail.
std::string savedRunStatusLine(const SavedRunPreview& preview);

}  // namespace triton
