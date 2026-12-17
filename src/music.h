#pragma once

#include <memory>

namespace triton {

enum class MusicMode : int { Silent = 0, Menu, Station, Dive };

// Procedural ambient soundtrack. Three generative compositions (main menu,
// station, dive levels) are synthesized on the CPU and crossfaded when the
// current mode changes. The background is built only from tonal layers
// (pads, detuned synth arpeggios, soft percussion) and reverb — no continuous
// noise bed, so there is no constant hiss under the music. No external audio
// files are required.
class MusicEngine {
public:
    MusicEngine();
    ~MusicEngine();
    MusicEngine(const MusicEngine&) = delete;
    MusicEngine& operator=(const MusicEngine&) = delete;

    void setMode(MusicMode mode);
    MusicMode mode() const;
    // Forget the current mode and release all voices/effects (audio shutdown).
    void reset();
    // Overwrite `out` with `frames` stereo frames at 48000 Hz.
    void render(float* out, int frames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace triton
