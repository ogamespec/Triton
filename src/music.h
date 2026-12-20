#pragma once

#include <memory>

namespace triton {

enum class MusicMode : int { Silent = 0, Menu, Station, Dive };

// Where a dive happens. Every location has its own palette of the dive music:
// the nine campaign biomes, the two contract maps and the abyssal plain of the
// event. The Abyss contract reuses the biome palettes with a darker setting.
enum class DiveScene : int {
    Biosphere = 0,
    Geothermal,
    Ruins,
    Distortions,
    Tides,
    Reef,
    Anomaly,
    Ark,
    Core,
    LavaReefs,
    CoreDefense,
    Abyssal,
    Count
};

// Procedural soundtrack in the manner of the classic lonely sci-fi ambience:
// slow pads and a drone, a fixed melody that keeps returning, environmental
// noise, a sonar ping and the creaks of the deep. Everything is synthesized on
// the CPU from scanning wavetables (including a formant "choir") and crossfades
// between locations: main menu, station and one palette per dive scene. The
// dive palettes react to danger — a heartbeat and a dissonant layer fade in with
// the tension — and the places themselves decide how much dread they carry.
// No external audio files are required.
class MusicEngine {
public:
    MusicEngine();
    ~MusicEngine();
    MusicEngine(const MusicEngine&) = delete;
    MusicEngine& operator=(const MusicEngine&) = delete;

    void setMode(MusicMode mode);
    MusicMode mode() const;
    // Palette used by MusicMode::Dive (ignored by the other modes).
    void setDive(DiveScene scene, bool abyss);
    DiveScene dive() const;
    // 0 = calm, 1 = mortal danger. Smoothed by the engine; fades in the
    // heartbeat and the dissonant layer of the current composition.
    void setTension(float tension);
    // Forget the current mode and release all voices/effects (audio shutdown).
    void reset();
    // Overwrite `out` with `frames` stereo frames at 48000 Hz.
    void render(float* out, int frames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace triton
