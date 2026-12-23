#include "audio.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace triton {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int CHUNK = 1024;
// The music keeps its own headroom; the effects sit on top of it, well clear of
// its average level so a shot or a sonar ping is never buried under a pad.
constexpr float kMusicGain = 0.62f;
constexpr float kSfxGain = 0.98f;
}  // namespace

bool Audio::init() {
    if (ready_) return true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return false;
    }
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = SAMPLE_RATE;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        SDL_Log("TRITON: audio unavailable: %s", SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(stream_);
    ready_ = true;
    rngState_ = 0x1234567u;
    music_.reset();
    music_.setDive(dive_, abyss_);
    music_.setTension(tension_);
    music_.setMode(mode_);
    return true;
}

void Audio::shutdown() {
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    ready_ = false;
    voices_.clear();
    music_.reset();
}

void Audio::setMuted(bool muted) {
    muted_ = muted;
    if (stream_) {
        SDL_SetAudioStreamGain(stream_, muted_ ? 0.0f : 0.8f);
    }
}

float Audio::noise() {
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return static_cast<float>(static_cast<int32_t>(rngState_)) / 2147483648.0f;
}

void Audio::play(Sfx sfx, float gain) {
    if (!ready_ || muted_) return;
    auto add = [&](int type, float f0, float f1, float dur, float vol, float delay = 0.0f, float pan = 0.0f) {
        Voice v;
        v.type = type;
        v.f0 = f0;
        v.f1 = f1;
        v.dur = dur;
        v.gain = vol * gain;
        v.delay = delay;
        v.pan = pan;
        v.phase = 0.0;
        voices_.push_back(v);
    };
    switch (sfx) {
        case Sfx::UiMove:
            add(0, 620.0f, 740.0f, 0.055f, 0.055f);
            break;
        case Sfx::UiClick:
            add(0, 520.0f, 880.0f, 0.10f, 0.10f);
            add(1, 0.0f, 0.0f, 0.05f, 0.035f);
            break;
        case Sfx::Error:
            add(2, 150.0f, 120.0f, 0.16f, 0.08f);
            break;
        case Sfx::Shoot:
            add(0, 980.0f, 240.0f, 0.24f, 0.10f);
            add(1, 0.0f, 0.0f, 0.20f, 0.07f);
            break;
        case Sfx::Hit:
            add(1, 0.0f, 0.0f, 0.13f, 0.11f);
            add(0, 190.0f, 80.0f, 0.16f, 0.10f);
            break;
        case Sfx::Hurt:
            add(2, 155.0f, 70.0f, 0.30f, 0.12f);
            add(1, 0.0f, 0.0f, 0.20f, 0.08f);
            break;
        case Sfx::Pickup:
            add(0, 880.0f, 880.0f, 0.11f, 0.085f);
            add(0, 1320.0f, 1320.0f, 0.18f, 0.07f, 0.07f);
            break;
        case Sfx::Sonar:
            add(0, 1320.0f, 980.0f, 0.75f, 0.12f);
            add(0, 1320.0f, 900.0f, 0.45f, 0.055f, 0.28f);
            add(0, 990.0f, 760.0f, 0.35f, 0.03f, 0.55f);
            break;
        case Sfx::Shock:
            add(1, 0.0f, 0.0f, 0.22f, 0.11f);
            add(2, 420.0f, 90.0f, 0.32f, 0.08f);
            add(2, 1500.0f, 320.0f, 0.24f, 0.05f);
            break;
        case Sfx::Heal:
            add(0, 420.0f, 820.0f, 0.32f, 0.08f);
            add(0, 630.0f, 1230.0f, 0.32f, 0.045f, 0.05f);
            break;
        case Sfx::Descend:
            add(0, 220.0f, 55.0f, 0.85f, 0.13f);
            add(1, 0.0f, 0.0f, 0.6f, 0.05f);
            break;
        case Sfx::Death:
            add(0, 220.0f, 58.0f, 1.5f, 0.13f);
            add(2, 110.0f, 48.0f, 1.4f, 0.06f, 0.15f);
            break;
        case Sfx::Alert:
            add(2, 880.0f, 880.0f, 0.10f, 0.065f);
            add(2, 660.0f, 660.0f, 0.14f, 0.065f, 0.13f);
            break;
        case Sfx::Lore:
            add(0, 523.25f, 523.25f, 0.5f, 0.06f);
            add(0, 659.25f, 659.25f, 0.55f, 0.055f, 0.08f);
            add(0, 783.99f, 783.99f, 0.65f, 0.055f, 0.16f);
            break;
        case Sfx::Confirm:
            add(0, 392.0f, 523.25f, 0.20f, 0.085f);
            add(0, 523.25f, 783.99f, 0.25f, 0.06f, 0.08f);
            break;
        case Sfx::Boss:
            add(0, 82.4f, 61.7f, 1.3f, 0.15f);
            add(2, 123.5f, 92.5f, 1.0f, 0.06f, 0.08f);
            add(1, 0.0f, 0.0f, 0.7f, 0.05f);
            break;
        case Sfx::Bubbling: {
            // Underwater bubbling: a burst of short rising "bloops" whose pitch,
            // spacing and stereo position are randomized (deterministic take),
            // sitting on a soft noise wash of entrained air.
            unsigned st = 0xB00B1E5u;
            auto rnd = [&st]() {
                st ^= st << 13;
                st ^= st >> 17;
                st ^= st << 5;
                return static_cast<float>(static_cast<int32_t>(st)) / 2147483648.0f;
            };
            auto rnd01 = [&rnd]() { return 0.5f + 0.5f * rnd(); };
            for (int i = 0; i < 15; ++i) {
                const float f0 = std::max(140.0f, 520.0f - i * 24.0f) + rnd01() * 220.0f;
                const float f1 = f0 * (2.1f + rnd01() * 1.7f);
                const float dur = 0.06f + rnd01() * 0.07f;
                const float delay = rnd01() * 1.45f;
                const float pan = rnd01() * 1.7f - 0.85f;
                add(0, f0, f1, dur, 0.05f + rnd01() * 0.05f, delay, pan);
            }
            add(1, 0.0f, 0.0f, 1.6f, 0.03f);
            break;
        }
        case Sfx::MawHowl: {
            // A long infra-sound wail: a descending growl, a second voice a
            // fifth above it and a breathy noise bed. The type-3 voice adds a
            // slow vibrato so it reads as a living howl, not a synth sweep.
            add(3, 118.0f, 54.0f, 2.6f, 0.16f);
            add(3, 176.0f, 82.0f, 2.1f, 0.085f, 0.18f, -0.25f);
            add(3, 74.0f, 41.0f, 3.0f, 0.11f, 0.35f, 0.2f);
            add(1, 0.0f, 0.0f, 2.4f, 0.05f, 0.05f);
            add(2, 57.0f, 31.0f, 2.8f, 0.055f, 0.1f);
            break;
        }
    }
    if (voices_.size() > 40) voices_.erase(voices_.begin(), voices_.begin() + (voices_.size() - 40));
}

void Audio::renderChunk(float* out, int frames) {
    music_.render(out, frames);
    const double dt = 1.0 / SAMPLE_RATE;
    for (int i = 0; i < frames; ++i) {
        float sL = 0.0f, sR = 0.0f;

        // --- sound effect voices ---
        for (Voice& v : voices_) {
            if (!v.active) continue;
            if (v.delay > 0.0f) {
                v.delay -= static_cast<float>(dt);
                continue;
            }
            if (v.t >= v.dur) {
                v.active = false;
                continue;
            }
            float u = v.t / v.dur;
            float env = std::min(1.0f, u / 0.02f) * std::pow(1.0f - u, 1.7f);
            float freq = v.f0 * std::pow(v.f1 / std::max(1.0f, v.f0), u);
            if (v.type == 3) {
                const float t = v.t;
                freq *= 1.0f + 0.055f * std::sin(static_cast<float>(2.0 * kPi * 3.1) * t) +
                        0.02f * std::sin(static_cast<float>(2.0 * kPi * 7.3) * t);
                env = std::min(1.0f, u / 0.12f) * std::pow(1.0f - u, 1.35f);
            }
            v.phase += freq * dt;
            float s = 0.0f;
            if (v.type == 0) {
                s = std::sin(static_cast<float>(2.0 * kPi * v.phase));
            } else if (v.type == 1) {
                s = noise() * 0.8f + std::sin(static_cast<float>(2.0 * kPi * v.phase)) * 0.2f;
            } else if (v.type == 3) {
                const float ph = static_cast<float>(2.0 * kPi * v.phase);
                s = std::sin(ph) * 0.62f + std::sin(ph * 2.0f + 0.5f) * 0.22f +
                    std::sin(ph * 3.0f) * 0.08f + noise() * 0.18f;
            } else {
                s = std::tanh(3.0f * std::sin(static_cast<float>(2.0 * kPi * v.phase)));
            }
            float sample = s * env * v.gain;
            sL += sample * (1.0f - v.pan * 0.5f);
            sR += sample * (1.0f + v.pan * 0.5f);
            v.t += static_cast<float>(dt);
        }
        out[i * 2] = std::clamp(out[i * 2] * kMusicGain + sL * kSfxGain, -1.0f, 1.0f);
        out[i * 2 + 1] = std::clamp(out[i * 2 + 1] * kMusicGain + sR * kSfxGain, -1.0f, 1.0f);
    }
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [](const Voice& v) { return !v.active; }),
                  voices_.end());
}

void Audio::update() {
    if (!ready_ || muted_ || !stream_) return;
    float buffer[CHUNK * 2];
    int queued = SDL_GetAudioStreamQueued(stream_);
    int guard = 0;
    while (queued < 16384 && guard++ < 4) {
        renderChunk(buffer, CHUNK);
        SDL_PutAudioStreamData(stream_, buffer, static_cast<int>(sizeof(buffer)));
        queued += static_cast<int>(sizeof(buffer));
    }
}

}  // namespace triton
