#pragma once

#include "core.h"
#include "music.h"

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
    Boss,
    Bubbling,
    MawHowl
};

class Audio {
public:
    bool init();
    void shutdown();
    void setMode(MusicMode mode) {
        mode_ = mode;
        music_.setMode(mode);
    }
    MusicMode mode() const { return mode_; }
    // Palette of the dive music and the danger it should express (0 = calm, 1 = mortal).
    void setDive(DiveScene scene, bool abyss) {
        dive_ = scene;
        abyss_ = abyss;
        music_.setDive(scene, abyss);
    }
    void setTension(float tension) {
        tension_ = tension;
        music_.setTension(tension);
    }
    void play(Sfx sfx, float gain = 1.0f);
    void update();
    bool ready() const { return ready_; }
    void setMuted(bool muted);
    bool muted() const { return muted_; }
    void toggleMute() { setMuted(!muted_); }

private:
    struct Voice {
        int type = 0;  // 0 sine sweep, 1 noise, 2 buzz, 3 vibrato wail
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
    DiveScene dive_ = DiveScene::Biosphere;
    bool abyss_ = false;
    float tension_ = 0.0f;
    uint32_t rngState_ = 0x1234567u;
    std::vector<Voice> voices_;
    MusicEngine music_;
    static constexpr int SAMPLE_RATE = 48000;
};

}  // namespace triton
