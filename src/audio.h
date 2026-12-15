#pragma once

#include "core.h"

namespace triton {

enum class Sfx : int {
    UiMove = 0,
    UiClick,
    Error,
    Shoot,
    Hit,
    Hurt,
    Pickup,
    Sonar,
    Shock,
    Heal,
    Descend,
    Death,
    Alert,
    Lore,
    Confirm,
    Boss
};

enum class MusicMode : int { Silent = 0, Menu, Station, Dive };

class Audio {
public:
    bool init();
    void shutdown();
    void setMode(MusicMode mode) { mode_ = mode; }
    MusicMode mode() const { return mode_; }
    void play(Sfx sfx, float gain = 1.0f);
    void update();
    bool ready() const { return ready_; }
    void setMuted(bool muted);
    bool muted() const { return muted_; }
    void toggleMute() { setMuted(!muted_); }

private:
    struct Voice {
        int type = 0;  // 0 sine sweep, 1 noise, 2 buzz
        double phase = 0.0;
        float t = 0.0f, delay = 0.0f, dur = 0.1f, f0 = 440.0f, f1 = 440.0f, gain = 0.1f, pan = 0.0f;
        bool active = true;
    };
    void renderChunk(float* out, int frames);
    float noise();

    SDL_AudioStream* stream_ = nullptr;
    bool ready_ = false;
    bool muted_ = false;
    MusicMode mode_ = MusicMode::Silent;
    double t_ = 0.0;
    double ph_[8]{};
    float mixMenu_ = 0.0f, mixStation_ = 0.0f, mixDive_ = 0.0f;
    float noiseLpL_ = 0.0f, noiseLpR_ = 0.0f;
    uint32_t rngState_ = 0x1234567u;
    std::vector<Voice> voices_;
    static constexpr int SAMPLE_RATE = 48000;
};

}  // namespace triton
