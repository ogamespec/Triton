#include "music.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace triton {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSampleRate = 48000;
constexpr double kDt = 1.0 / static_cast<double>(kSampleRate);
constexpr int kTrackCount = 3;
constexpr float kFadeSeconds = 2.6f;
constexpr double kLookahead = 0.35;
constexpr int kTableSize = 2048;

inline float smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

inline double midiHz(int midi) {
    return 440.0 * std::pow(2.0, static_cast<double>(midi - 69) / 12.0);
}

inline float nextNoise(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(static_cast<int32_t>(state)) / 2147483648.0f;
}

// ---------------------------------------------------------------------------
// Voices
// ---------------------------------------------------------------------------

enum VoiceType : uint8_t { V_PAD = 0, V_ARP, V_SHIMMER, V_BASS, V_THUMP, V_LEAD };
enum EventKind : uint8_t { EV_ARP = 0, EV_SHIMMER, EV_THUMP, EV_BASSPULSE, EV_LEAD, EV_KIND_COUNT };

struct Voice {
    uint8_t type = V_ARP;
    uint8_t shape = 0;
    double start = 0.0;
    double dur = 1.0;
    double freq = 440.0;
    double phase = 0.0;
    double step = 0.0;  // phase increment per sample (cycles)
    double lfoPhase = 0.0;
    double lfoRate = 0.0;
    float attack = 0.01f;
    float decay = 0.0f;
    float sustain = 1.0f;
    float release = 0.1f;
    float gain = 0.1f;
    float pan = 0.0f;
    float detune = 0.0f;
    float ampDepth = 0.0f;
    float pitchDepth = 0.0f;
    float glide = 0.0f;
    float glideRate = 14.0f;
    float noiseLp = 0.0f;
    uint32_t noiseState = 0x9e3779b9u;
};

// One-cycle wavetables shared by all voices of a track. Keeping the tonal
// layers in small tables makes the soundtrack cheap enough to render on the
// main thread alongside the game.
struct ToneTables {
    std::array<float, kTableSize + 1> pad{};
    std::array<float, kTableSize + 1> air{};
    std::array<float, kTableSize + 1> lead{};
    std::array<float, kTableSize + 1> bass{};
    std::array<float, kTableSize + 1> synth{};
    std::array<float, kTableSize + 1> shimmer{};
};

// Attack, optional exponential decay to a sustain level, then a smooth release.
float voiceEnvelope(const Voice& v, double age) {
    if (age <= 0.0 || age >= v.dur) return 0.0f;
    const float a = v.attack > 0.0f ? smooth(static_cast<float>(age / v.attack)) : 1.0f;
    if (a <= 0.0f) return 0.0f;
    float d = 1.0f;
    if (v.decay > 0.0f && age > v.attack) {
        d = v.sustain + (1.0f - v.sustain) * static_cast<float>(std::exp(-(age - v.attack) / v.decay));
    }
    float rel = 1.0f;
    if (v.release > 0.0f) {
        const double relStart = v.dur - v.release;
        if (age > relStart) rel = smooth(static_cast<float>((v.dur - age) / v.release));
    }
    return a * d * rel;
}

float tableSample(const float* table, double phase) {
    const double x = phase * kTableSize;
    const int i = static_cast<int>(x);
    const float frac = static_cast<float>(x - i);
    const float a = table[i];
    return a + (table[i + 1] - a) * frac;
}

float voiceSample(Voice& v, double age, const ToneTables& tables) {
    const double lfo = 2.0 * kPi * (v.lfoRate * age) + v.lfoPhase;
    const float lfoSin = (v.pitchDepth != 0.0f || v.ampDepth != 0.0f) ? static_cast<float>(std::sin(lfo)) : 0.0f;
    switch (v.type) {
        case V_PAD: {
            double inc = v.step;
            if (v.pitchDepth != 0.0f) inc *= 1.0 + v.pitchDepth * lfoSin;
            v.phase += inc;
            if (v.phase >= 1.0) v.phase -= 1.0;
            const float* table = (v.shape == 0 ? tables.pad : tables.air).data();
            return tableSample(table, v.phase) * (1.0f + v.ampDepth * lfoSin);
        }
        case V_ARP:
        case V_SHIMMER: {
            // Analogue-style detuned synth notes with a slow chorus LFO.
            double inc = v.step;
            if (v.pitchDepth != 0.0f) inc *= 1.0 + v.pitchDepth * lfoSin;
            v.phase += inc;
            if (v.phase >= 1.0) v.phase -= 1.0;
            const float* table = (v.type == V_ARP ? tables.synth : tables.shimmer).data();
            return tableSample(table, v.phase) * (1.0f + v.ampDepth * lfoSin);
        }
        case V_LEAD: {
            double inc = v.step;
            if (v.pitchDepth != 0.0f) inc *= 1.0 + v.pitchDepth * lfoSin;
            v.phase += inc;
            if (v.phase >= 1.0) v.phase -= 1.0;
            return tableSample(tables.lead.data(), v.phase) * (1.0f + v.ampDepth * lfoSin);
        }
        case V_BASS: {
            v.phase += v.step;
            if (v.phase >= 1.0) v.phase -= 1.0;
            return tableSample(tables.bass.data(), v.phase);
        }
        case V_THUMP: {
            const double f = v.freq * (1.0 + v.glide * std::exp(-age * v.glideRate));
            v.phase += f / kSampleRate;
            if (v.phase >= 1.0) v.phase -= 1.0;
            const double th = 2.0 * kPi * v.phase;
            const float n = nextNoise(v.noiseState);
            v.noiseLp += (n - v.noiseLp) * 0.055f;
            float s = static_cast<float>(std::sin(th));
            s += 0.13f * static_cast<float>(std::sin(2.0 * th + 0.1));
            s += v.noiseLp * 0.32f;
            return s * 0.82f;
        }
        default:
            return 0.0f;
    }
}

// ---------------------------------------------------------------------------
// Effects
// ---------------------------------------------------------------------------

struct PingPongDelay {
    std::vector<float> left_, right_;
    int pos_ = 0;
    float lpL_ = 0.0f, lpR_ = 0.0f;

    void configure(double seconds) {
        const int n = std::max(2, static_cast<int>(std::lround(seconds * kSampleRate)));
        left_.assign(static_cast<size_t>(n), 0.0f);
        right_.assign(static_cast<size_t>(n), 0.0f);
        pos_ = 0;
        lpL_ = lpR_ = 0.0f;
    }
    void clear() {
        std::fill(left_.begin(), left_.end(), 0.0f);
        std::fill(right_.begin(), right_.end(), 0.0f);
        pos_ = 0;
        lpL_ = lpR_ = 0.0f;
    }
    void process(float inL, float inR, float feedback, float& outL, float& outR) {
        if (left_.empty()) {
            outL = outR = 0.0f;
            return;
        }
        const float dl = left_[static_cast<size_t>(pos_)];
        const float dr = right_[static_cast<size_t>(pos_)];
        lpL_ += (dl - lpL_) * 0.42f;
        lpR_ += (dr - lpR_) * 0.42f;
        left_[static_cast<size_t>(pos_)] = 0.5f * (inL + inR) + lpR_ * feedback;
        right_[static_cast<size_t>(pos_)] = lpL_;
        outL = dl;
        outR = dr;
        if (++pos_ >= static_cast<int>(left_.size())) pos_ = 0;
    }
};

// Four-line feedback delay network with a Hadamard mixing matrix. Damping in
// the feedback path keeps the tail dark and soft, which suits an ambient mix.
struct Reverb {
    static constexpr int kLines = 4;
    static constexpr int kLengths[kLines] = {1499, 1877, 2267, 2749};
    static constexpr float kDamp[kLines] = {0.36f, 0.30f, 0.33f, 0.26f};
    static constexpr float kFeedback = 0.86f;
    static constexpr float kInput = 0.28f;
    static constexpr float kDry = 0.82f;
    static constexpr float kWet = 0.42f;
    static constexpr float kHighpass = 0.018f;

    std::array<std::vector<float>, kLines> buf_;
    std::array<int, kLines> pos_{};
    std::array<float, kLines> lp_{};
    float hpL_ = 0.0f, hpR_ = 0.0f;

    Reverb() {
        for (int i = 0; i < kLines; ++i) buf_[static_cast<size_t>(i)].assign(kLengths[i], 0.0f);
    }
    void reset() {
        for (int i = 0; i < kLines; ++i) std::fill(buf_[static_cast<size_t>(i)].begin(), buf_[static_cast<size_t>(i)].end(), 0.0f);
        pos_.fill(0);
        lp_.fill(0.0f);
        hpL_ = hpR_ = 0.0f;
    }
    void process(float inL, float inR, float& outL, float& outR) {
        hpL_ += (inL - hpL_) * kHighpass;
        hpR_ += (inR - hpR_) * kHighpass;
        const float sL = inL - hpL_;
        const float sR = inR - hpR_;

        float d[kLines];
        for (int i = 0; i < kLines; ++i) d[i] = buf_[static_cast<size_t>(i)][static_cast<size_t>(pos_[static_cast<size_t>(i)])];
        for (int i = 0; i < kLines; ++i) lp_[static_cast<size_t>(i)] += (d[i] - lp_[static_cast<size_t>(i)]) * kDamp[i];

        const float a0 = lp_[0] + lp_[1];
        const float a1 = lp_[0] - lp_[1];
        const float a2 = lp_[2] + lp_[3];
        const float a3 = lp_[2] - lp_[3];
        const float h0 = (a0 + a2) * 0.5f;
        const float h1 = (a1 + a3) * 0.5f;
        const float h2 = (a0 - a2) * 0.5f;
        const float h3 = (a1 - a3) * 0.5f;

        buf_[0][static_cast<size_t>(pos_[0])] = sL * kInput + h0 * kFeedback;
        buf_[1][static_cast<size_t>(pos_[1])] = sR * kInput + h1 * kFeedback;
        buf_[2][static_cast<size_t>(pos_[2])] = (sL * 0.65f + sR * 0.35f) * kInput + h2 * kFeedback;
        buf_[3][static_cast<size_t>(pos_[3])] = (sR * 0.65f + sL * 0.35f) * kInput + h3 * kFeedback;
        for (int i = 0; i < kLines; ++i) {
            if (++pos_[static_cast<size_t>(i)] >= kLengths[i]) pos_[static_cast<size_t>(i)] = 0;
        }

        const float wL = lp_[0] + 0.60f * lp_[2] - 0.35f * lp_[1] + 0.20f * lp_[3];
        const float wR = lp_[1] + 0.60f * lp_[3] + 0.35f * lp_[0] - 0.20f * lp_[2];
        outL = inL * kDry + wL * kWet;
        outR = inR * kDry + wR * kWet;
    }
};

// ---------------------------------------------------------------------------
// Compositions
// ---------------------------------------------------------------------------

struct ChordDef {
    int pad[5];
    int count;
    int bass;
    int air;  // upper colour tone (octave 4-5), sustained by a quiet shimmer pad
};

struct EventDef {
    double beat;
    int midi;
    float vel;
    uint8_t kind;
    double gate;  // in beats, used by lead / bass pulse events
};

struct TrackDef {
    double bpm;
    int beatsPerChord;
    const ChordDef* chords;
    int chordCount;
    const EventDef* events;
    int eventCount;
    const EventDef* perc;
    int percCount;
    float padGain, padAttack, padRelease, padDetune, padBright;
    float bassGain, bassAttack, bassRelease;
    float eventGain[EV_KIND_COUNT];
    float thumpFreq, thumpGlide;
    double delayBeats;
    float delayFeedback, delayWet;
};

// --- Main menu: cosmic Dm9 / Bbmaj7#11, 70 BPM, two bars per chord ----------
// Wide eighth-note arpeggios with legato envelopes and long reverb/delay tails.
constexpr ChordDef kMenuChords[] = {
    {{50, 53, 57, 60, 64}, 5, 38, 76},  // Dm9:       D3 F3 A3 C4 E4, bass D2, air E5
    {{46, 53, 57, 62, 64}, 5, 34, 76},  // Bbmaj7#11: Bb2 F3 A3 D4 E4, bass Bb1, air E5
};
constexpr EventDef kMenuEvents[] = {
    // "Deep space" Dm9 (bars 1-2): D2 A2 E3 F3 A3 C4 E4 A3, eighth notes.
    // The wide D2 -> E3 leap and the E over D minor give the feeling of scale.
    {0.0, 38, 0.62f, EV_ARP, 0.0},      {0.5, 45, 0.42f, EV_ARP, 0.0},      {1.0, 52, 0.40f, EV_ARP, 0.0},
    {1.5, 53, 0.46f, EV_ARP, 0.0},      {2.0, 57, 0.38f, EV_ARP, 0.0},      {2.5, 60, 0.44f, EV_ARP, 0.0},
    {3.0, 64, 0.50f, EV_ARP, 0.0},      {3.5, 57, 0.38f, EV_ARP, 0.0},      {3.5, 81, 0.18f, EV_SHIMMER, 0.0},
    {4.0, 38, 0.54f, EV_ARP, 0.0},      {4.5, 45, 0.36f, EV_ARP, 0.0},      {5.0, 52, 0.34f, EV_ARP, 0.0},
    {5.5, 53, 0.40f, EV_ARP, 0.0},      {6.0, 57, 0.33f, EV_ARP, 0.0},      {6.5, 60, 0.38f, EV_ARP, 0.0},
    {7.0, 64, 0.44f, EV_ARP, 0.0},      {7.5, 57, 0.33f, EV_ARP, 0.0},
    // Lydian tension Bbmaj7#11 (bars 3-4): Bb1 F2 D3 E3 A3 D4 E4 A3.
    // E natural over Bb is the tritone (#11) that colours the alien sky.
    {8.0, 34, 0.62f, EV_ARP, 0.0},      {8.5, 41, 0.42f, EV_ARP, 0.0},      {9.0, 50, 0.40f, EV_ARP, 0.0},
    {9.5, 52, 0.46f, EV_ARP, 0.0},      {10.0, 57, 0.38f, EV_ARP, 0.0},     {10.5, 62, 0.44f, EV_ARP, 0.0},
    {11.0, 64, 0.50f, EV_ARP, 0.0},     {11.5, 57, 0.38f, EV_ARP, 0.0},     {11.5, 86, 0.16f, EV_SHIMMER, 0.0},
    {12.0, 34, 0.54f, EV_ARP, 0.0},     {12.5, 41, 0.36f, EV_ARP, 0.0},     {13.0, 50, 0.34f, EV_ARP, 0.0},
    {13.5, 52, 0.40f, EV_ARP, 0.0},     {14.0, 57, 0.33f, EV_ARP, 0.0},     {14.5, 62, 0.38f, EV_ARP, 0.0},
    {15.0, 64, 0.44f, EV_ARP, 0.0},     {15.5, 57, 0.33f, EV_ARP, 0.0},
};
constexpr EventDef kMenuPerc[] = {
    // Just a barely-there low heartbeat at the start of each bar.
    {0.0, 0, 0.32f, EV_THUMP, 0.0}, {4.0, 0, 0.22f, EV_THUMP, 0.0},
};

// --- Station / hub: calm synth arpeggio, A minor ----------------------------
// Am(add9) | Fmaj9 | Cmaj9 | G(add9) — 66 BPM.
constexpr ChordDef kStationChords[] = {
    {{45, 52, 60, 64, 71}, 5, 33, 71},  // Am(add9): A2 E3 C4 E4 B4, bass A1, air B4
    {{41, 48, 57, 64, 67}, 5, 29, 72},  // Fmaj9:    F2 C3 A3 E4 G4, bass F1, air C5
    {{48, 55, 59, 62, 64}, 5, 36, 74},  // Cmaj9:    C3 G3 B3 D4 E4, bass C2, air D5
    {{43, 50, 59, 62, 69}, 5, 31, 69},  // G(add9):  G2 D3 B3 D4 A4, bass G1, air A4
};
constexpr EventDef kStationEvents[] = {
    {0.0, 69, 0.55f, EV_ARP, 0.0},     {1.0, 64, 0.34f, EV_ARP, 0.0},     {2.0, 72, 0.40f, EV_ARP, 0.0},
    {2.5, 71, 0.28f, EV_ARP, 0.0},     {3.5, 81, 0.22f, EV_SHIMMER, 0.0}, {4.0, 76, 0.48f, EV_ARP, 0.0},
    {5.0, 69, 0.34f, EV_ARP, 0.0},     {6.0, 72, 0.40f, EV_ARP, 0.0},     {6.5, 71, 0.28f, EV_ARP, 0.0},
    {8.0, 72, 0.55f, EV_ARP, 0.0},     {9.0, 69, 0.34f, EV_ARP, 0.0},     {10.0, 65, 0.40f, EV_ARP, 0.0},
    {10.5, 67, 0.28f, EV_ARP, 0.0},    {11.5, 86, 0.20f, EV_SHIMMER, 0.0}, {12.0, 76, 0.48f, EV_ARP, 0.0},
    {13.0, 72, 0.34f, EV_ARP, 0.0},    {14.0, 69, 0.40f, EV_ARP, 0.0},    {14.5, 67, 0.28f, EV_ARP, 0.0},
    {16.0, 76, 0.55f, EV_ARP, 0.0},    {17.0, 72, 0.34f, EV_ARP, 0.0},    {18.0, 67, 0.40f, EV_ARP, 0.0},
    {18.5, 74, 0.28f, EV_ARP, 0.0},    {19.5, 79, 0.22f, EV_SHIMMER, 0.0}, {20.0, 71, 0.48f, EV_ARP, 0.0},
    {21.0, 76, 0.34f, EV_ARP, 0.0},    {22.0, 72, 0.40f, EV_ARP, 0.0},    {22.5, 74, 0.28f, EV_ARP, 0.0},
    {24.0, 74, 0.55f, EV_ARP, 0.0},    {25.0, 71, 0.34f, EV_ARP, 0.0},    {26.0, 67, 0.40f, EV_ARP, 0.0},
    {26.5, 69, 0.28f, EV_ARP, 0.0},    {27.5, 86, 0.20f, EV_SHIMMER, 0.0}, {28.0, 74, 0.48f, EV_ARP, 0.0},
    {29.0, 67, 0.34f, EV_ARP, 0.0},    {30.0, 71, 0.40f, EV_ARP, 0.0},    {30.5, 69, 0.28f, EV_ARP, 0.0},
};
constexpr EventDef kStationPerc[] = {
    {0.0, 0, 0.38f, EV_THUMP, 0.0}, {2.0, 0, 0.23f, EV_THUMP, 0.0},
    {4.0, 0, 0.30f, EV_THUMP, 0.0}, {6.0, 0, 0.23f, EV_THUMP, 0.0},
};

// --- Dive: deep, spacious synth layer, D minor with a suspended last chord --
// Dm9 | Bbmaj7 | Gm9 | A7sus4 — 52 BPM.
constexpr ChordDef kDiveChords[] = {
    {{50, 53, 57, 60, 64}, 5, 38, 69},  // Dm9:    D3 F3 A3 C4 E4, bass D2, air A4
    {{46, 53, 57, 62}, 4, 34, 65},      // Bbmaj7: Bb2 F3 A3 D4, bass Bb1, air F4
    {{43, 50, 58, 65, 69}, 5, 31, 74},  // Gm9:    G2 D3 Bb3 F4 A4, bass G1, air D5
    {{45, 52, 57, 62, 67}, 5, 33, 76},  // A7sus4: A2 E3 A3 D4 G4, bass A1, air E5
};
constexpr EventDef kDiveEvents[] = {
    // Slow 3+3+2 pulse: 0 . . 1.5 . 3 . 4 . . 5.5 . 7 .
    {0.0, 74, 0.50f, EV_ARP, 0.0},     {0.5, 62, 0.52f, EV_LEAD, 4.5},    {1.5, 65, 0.34f, EV_ARP, 0.0},
    {2.5, 81, 0.20f, EV_SHIMMER, 0.0}, {3.0, 69, 0.40f, EV_ARP, 0.0},     {4.0, 76, 0.46f, EV_ARP, 0.0},
    {5.5, 72, 0.34f, EV_ARP, 0.0},     {6.0, 64, 0.48f, EV_LEAD, 2.5},    {7.0, 69, 0.40f, EV_ARP, 0.0},
    {8.0, 65, 0.48f, EV_ARP, 0.0},     {8.5, 62, 0.50f, EV_LEAD, 4.5},    {9.5, 74, 0.36f, EV_ARP, 0.0},
    {10.5, 86, 0.18f, EV_SHIMMER, 0.0}, {11.0, 69, 0.40f, EV_ARP, 0.0},   {12.0, 70, 0.46f, EV_ARP, 0.0},
    {13.5, 65, 0.34f, EV_ARP, 0.0},    {14.5, 57, 0.44f, EV_LEAD, 2.5},   {15.0, 74, 0.40f, EV_ARP, 0.0},
    {16.0, 67, 0.48f, EV_ARP, 0.0},    {16.5, 58, 0.50f, EV_LEAD, 4.5},   {17.5, 74, 0.36f, EV_ARP, 0.0},
    {18.5, 81, 0.20f, EV_SHIMMER, 0.0}, {19.0, 70, 0.40f, EV_ARP, 0.0},   {20.0, 65, 0.46f, EV_ARP, 0.0},
    {21.5, 69, 0.34f, EV_ARP, 0.0},    {22.0, 57, 0.44f, EV_LEAD, 3.0},   {23.0, 67, 0.40f, EV_ARP, 0.0},
    {24.0, 69, 0.48f, EV_ARP, 0.0},    {24.5, 55, 0.50f, EV_LEAD, 4.5},   {25.5, 76, 0.36f, EV_ARP, 0.0},
    {26.5, 81, 0.20f, EV_SHIMMER, 0.0}, {27.0, 74, 0.40f, EV_ARP, 0.0},   {28.0, 67, 0.46f, EV_ARP, 0.0},
    {29.5, 74, 0.34f, EV_ARP, 0.0},    {30.0, 62, 0.44f, EV_LEAD, 3.0},   {31.0, 69, 0.40f, EV_ARP, 0.0},
};
constexpr EventDef kDivePerc[] = {
    {0.0, 0, 0.48f, EV_THUMP, 0.0}, {0.75, 0, 0.24f, EV_THUMP, 0.0},
    {2.0, 0, 0.34f, EV_THUMP, 0.0}, {2.75, 0, 0.18f, EV_THUMP, 0.0},
    {4.0, 0, 0.42f, EV_THUMP, 0.0}, {4.75, 0, 0.22f, EV_THUMP, 0.0},
    {6.0, 0, 0.34f, EV_THUMP, 0.0}, {6.75, 0, 0.18f, EV_THUMP, 0.0},
};

const TrackDef& menuDef() {
    static const TrackDef def{
        70.0, 8, kMenuChords, 2, kMenuEvents, static_cast<int>(std::size(kMenuEvents)),
        kMenuPerc, static_cast<int>(std::size(kMenuPerc)),
        0.031f, 2.6f, 4.2f, 5.5f, 1.12f,  // pad
        0.048f, 1.2f, 2.2f,               // bass
        {0.230f, 0.080f, 0.100f, 0.0f, 0.0f},
        62.0f, 1.0f,
        1.0, 0.45f, 0.32f,                // delay
    };
    return def;
}

const TrackDef& stationDef() {
    static const TrackDef def{
        66.0, 8, kStationChords, 4, kStationEvents, static_cast<int>(std::size(kStationEvents)),
        kStationPerc, static_cast<int>(std::size(kStationPerc)),
        0.030f, 2.2f, 3.6f, 5.0f, 1.00f,
        0.042f, 0.9f, 1.6f,
        {0.230f, 0.100f, 0.100f, 0.0f, 0.0f},
        64.0f, 0.9f,
        0.5, 0.38f, 0.28f,
    };
    return def;
}

const TrackDef& diveDef() {
    static const TrackDef def{
        52.0, 8, kDiveChords, 4, kDiveEvents, static_cast<int>(std::size(kDiveEvents)),
        kDivePerc, static_cast<int>(std::size(kDivePerc)),
        0.036f, 4.0f, 6.0f, 7.0f, 0.82f,
        0.052f, 2.0f, 3.0f,
        {0.240f, 0.100f, 0.120f, 0.0f, 0.140f},
        56.0f, 1.1f,
        1.0, 0.44f, 0.38f,
    };
    return def;
}

const TrackDef& trackDefFor(int index) {
    if (index == 0) return menuDef();
    if (index == 1) return stationDef();
    return diveDef();
}

// ---------------------------------------------------------------------------
// Track scheduler and renderer
// ---------------------------------------------------------------------------

struct TrackRuntime {
    const TrackDef* def = nullptr;
    bool active = false;
    double time = 0.0;
    double nextChordTime = 0.0;
    int chordIdx = 0;
    double nextCycleTime = 0.0;
    int eventIdx = 0;
    std::vector<Voice> voices;
    PingPongDelay delay;
    ToneTables tables;
    double beatDur = 1.0, chordSeconds = 8.0, loopBeats = 32.0;

    void configure(const TrackDef* d) {
        def = d;
        beatDur = 60.0 / d->bpm;
        chordSeconds = d->beatsPerChord * beatDur;
        loopBeats = static_cast<double>(d->chordCount * d->beatsPerChord);
        delay.configure(d->delayBeats * beatDur);
        voices.reserve(128);
        for (int i = 0; i < kTableSize; ++i) {
            const double th = 2.0 * kPi * static_cast<double>(i) / kTableSize;
            auto padWave = [th](float b) {
                float s = static_cast<float>(std::sin(th));
                s += 0.42f * b * static_cast<float>(std::sin(2.0 * th + 0.2));
                s += 0.22f * b * static_cast<float>(std::sin(3.0 * th + 0.5));
                s += 0.12f * b * static_cast<float>(std::sin(4.0 * th + 0.9));
                s += 0.065f * b * static_cast<float>(std::sin(5.0 * th + 1.3));
                s += 0.035f * b * b * static_cast<float>(std::sin(6.0 * th + 0.7));
                return s * 0.52f;
            };
            const float b = d->padBright;
            tables.pad[static_cast<size_t>(i)] = padWave(b);
            tables.air[static_cast<size_t>(i)] = padWave(b * 1.15f);
            float lead = static_cast<float>(std::sin(th));
            lead += 0.34f * b * static_cast<float>(std::sin(2.0 * th + 0.3));
            lead += 0.16f * b * static_cast<float>(std::sin(3.0 * th + 0.6));
            lead += 0.075f * b * static_cast<float>(std::sin(4.0 * th + 0.9));
            lead += 0.035f * b * static_cast<float>(std::sin(5.0 * th + 1.2));
            tables.lead[static_cast<size_t>(i)] = lead * 0.58f;
            float bass = static_cast<float>(std::sin(th));
            bass += 0.20f * static_cast<float>(std::sin(2.0 * th + 0.2));
            bass += 0.06f * static_cast<float>(std::sin(3.0 * th + 0.4));
            tables.bass[static_cast<size_t>(i)] = bass * 0.75f;
            // Cosmic synth arpeggio: warm band-limited saw, rounded on top.
            float synth = static_cast<float>(std::sin(th));
            synth += 0.45f * b * static_cast<float>(std::sin(2.0 * th + 0.15));
            synth += 0.22f * b * static_cast<float>(std::sin(3.0 * th + 0.35));
            synth += 0.12f * b * static_cast<float>(std::sin(4.0 * th + 0.55));
            synth += 0.06f * b * static_cast<float>(std::sin(5.0 * th + 0.85));
            synth += 0.03f * b * b * static_cast<float>(std::sin(6.0 * th + 1.1));
            tables.synth[static_cast<size_t>(i)] = synth * 0.60f;
            // Soft glassy halo for sparse "star" notes.
            float shimmer = static_cast<float>(std::sin(th));
            shimmer += 0.28f * b * static_cast<float>(std::sin(2.0 * th + 0.5));
            shimmer += 0.12f * b * static_cast<float>(std::sin(3.0 * th + 0.9));
            shimmer += 0.05f * b * static_cast<float>(std::sin(4.0 * th + 1.4));
            shimmer += 0.025f * b * b * static_cast<float>(std::sin(5.0 * th + 0.7));
            tables.shimmer[static_cast<size_t>(i)] = shimmer * 0.58f;
        }
        tables.pad[kTableSize] = tables.pad[0];
        tables.air[kTableSize] = tables.air[0];
        tables.lead[kTableSize] = tables.lead[0];
        tables.bass[kTableSize] = tables.bass[0];
        tables.synth[kTableSize] = tables.synth[0];
        tables.shimmer[kTableSize] = tables.shimmer[0];
        reset();
    }

    void reset() {
        time = 0.0;
        nextChordTime = 0.0;
        chordIdx = 0;
        nextCycleTime = 0.0;
        eventIdx = 0;
        voices.clear();
        delay.clear();
        active = false;
    }

    float autoPan(int index, int midi, uint8_t kind) const {
        if (kind == EV_THUMP || kind == EV_BASSPULSE) return 0.0f;
        if (kind == EV_LEAD) return static_cast<float>((midi % 3) - 1) * 0.12f;
        uint32_t h = static_cast<uint32_t>(index) * 2654435761u ^ static_cast<uint32_t>(midi) * 40503u;
        h ^= h >> 15;
        h *= 0x2c1b3c6du;
        h ^= h >> 12;
        return (static_cast<float>(h & 0xffffu) / 65535.0f * 2.0f - 1.0f) * 0.55f;
    }

    void schedulePad(const ChordDef& chord, double t) {
        const int n = std::min(chord.count, 5);
        for (int i = 0; i < n; ++i) {
            const double f = midiHz(chord.pad[i]);
            for (int side = 0; side < 2; ++side) {
                Voice v;
                v.type = V_PAD;
                v.start = t;
                v.dur = chordSeconds + def->padRelease;
                v.freq = f;
                v.detune = side == 0 ? -def->padDetune : def->padDetune;
                v.step = (v.freq / kSampleRate) * std::pow(2.0, v.detune / 1200.0);
                v.phase = std::fmod(0.173 * (chord.pad[i] + 11) + 0.37 * (i + 1) + 0.29 * side, 1.0);
                v.attack = def->padAttack;
                v.decay = 0.0f;
                v.sustain = 1.0f;
                v.release = def->padRelease;
                static constexpr float kPadWeight[5] = {0.82f, 0.90f, 0.98f, 1.06f, 1.14f};
                v.gain = def->padGain * kPadWeight[std::min(i, 4)];
                v.pan = (side == 0 ? -0.65f : 0.65f) * ((i & 1) ? 0.85f : 1.0f);
                v.lfoRate = 0.041 + 0.011 * i + 0.007 * side;
                v.lfoPhase = 0.9 * i + 1.7 * side + 0.11 * chord.pad[0];
                v.ampDepth = 0.14f;
                v.pitchDepth = 0.0018f;
                voices.push_back(v);
            }
        }
        if (chord.air > 0) {
            for (int side = 0; side < 2; ++side) {
                Voice v;
                v.type = V_PAD;
                v.shape = 1;
                v.start = t;
                v.dur = chordSeconds + def->padRelease;
                v.freq = midiHz(chord.air);
                v.detune = side == 0 ? -def->padDetune * 1.5f : def->padDetune * 1.5f;
                v.step = (v.freq / kSampleRate) * std::pow(2.0, v.detune / 1200.0);
                v.phase = std::fmod(0.271 * (chord.air + 5) + 0.41 * side, 1.0);
                v.attack = def->padAttack * 1.12f;
                v.decay = 0.0f;
                v.sustain = 1.0f;
                v.release = def->padRelease;
                v.gain = def->padGain * 0.75f;
                v.pan = side == 0 ? -0.82f : 0.82f;
                v.lfoRate = 0.067 + 0.011 * side;
                v.lfoPhase = 0.7 + 1.9 * side;
                v.ampDepth = 0.22f;
                v.pitchDepth = 0.0026f;
                voices.push_back(v);
            }
        }
    }

    void scheduleBass(const ChordDef& chord, double t) {
        Voice v;
        v.type = V_BASS;
        v.start = t;
        v.dur = chordSeconds + def->bassRelease;
        v.freq = midiHz(chord.bass);
        v.step = v.freq / kSampleRate;
        v.phase = 0.0;
        v.attack = def->bassAttack;
        v.decay = 0.0f;
        v.sustain = 1.0f;
        v.release = def->bassRelease;
        v.gain = def->bassGain;
        v.pan = 0.0f;
        voices.push_back(v);
    }

    void scheduleEvent(const EventDef& ev, double t, int index) {
        const float pan = autoPan(index, ev.midi, ev.kind);
        if (ev.kind == EV_ARP || ev.kind == EV_SHIMMER) {
            const bool shimmer = ev.kind == EV_SHIMMER;
            for (int side = 0; side < 2; ++side) {
                Voice v;
                v.type = shimmer ? V_SHIMMER : V_ARP;
                v.start = t;
                v.freq = midiHz(ev.midi);
                v.detune = static_cast<float>(side == 0 ? -1 : 1) * (shimmer ? 9.0f : 6.5f);
                v.step = (v.freq / kSampleRate) * std::pow(2.0, v.detune / 1200.0);
                v.phase = std::fmod(0.23 * (ev.midi + 1) + 0.37 * side + 0.11 * index, 1.0);
                // Keep the low end of wide arpeggios under the sustained bass.
                const float lowScale = shimmer ? 1.0f : (ev.midi <= 45 ? 0.60f : (ev.midi <= 52 ? 0.80f : 1.0f));
                v.gain = def->eventGain[ev.kind] * ev.vel * 0.62f * lowScale;
                if (shimmer) {
                    v.attack = 0.20f;
                    v.decay = 0.85f;
                    v.sustain = 0.55f;
                    v.release = 2.2f;
                    v.dur = 2.2 * beatDur + v.release;
                    v.pan = std::clamp(pan * 0.75f + (side == 0 ? -0.38f : 0.38f), -0.95f, 0.95f);
                    v.lfoRate = 0.63f + 0.19f * (index % 3) + 0.07f * side;
                    v.lfoPhase = 0.6 * index + 1.7 * side;
                    v.ampDepth = 0.16f;
                    v.pitchDepth = 0.0020f;
                } else {
                    v.attack = 0.03f;
                    v.decay = 0.45f;
                    v.sustain = 0.12f;
                    v.release = 1.05f;
                    v.dur = 1.7 * beatDur + v.release;
                    v.pan = std::clamp(pan + (side == 0 ? -0.32f : 0.32f), -0.95f, 0.95f);
                    v.lfoRate = 0.09f + 0.025f * (index % 4) + 0.013f * side;
                    v.lfoPhase = 0.8 * index + 1.3 * side;
                    v.ampDepth = 0.11f;
                    v.pitchDepth = 0.0015f;
                }
                voices.push_back(v);
            }
            return;
        }
        Voice v;
        v.start = t;
        switch (ev.kind) {
            case EV_THUMP: {
                v.type = V_THUMP;
                v.freq = def->thumpFreq;
                v.glide = def->thumpGlide;
                v.glideRate = 15.0f;
                v.attack = 0.006f;
                v.decay = 0.19f;
                v.sustain = 0.0f;
                v.release = 0.22f;
                v.dur = 0.9f;
                v.gain = def->eventGain[EV_THUMP] * ev.vel;
                v.pan = 0.0f;
                v.noiseState = 0x9e3779b9u ^ (static_cast<uint32_t>(index) * 7919u) ^
                               (static_cast<uint32_t>(t * kSampleRate) * 40503u);
                break;
            }
            case EV_BASSPULSE: {
                v.type = V_BASS;
                v.freq = midiHz(ev.midi);
                v.step = v.freq / kSampleRate;
                v.attack = 0.025f;
                v.decay = 0.75f;
                v.sustain = 0.30f;
                v.release = 0.35f;
                v.dur = (ev.gate > 0.0 ? ev.gate : 2.0) * beatDur + v.release;
                v.gain = def->eventGain[EV_BASSPULSE] * ev.vel;
                v.pan = 0.0f;
                break;
            }
            case EV_LEAD: {
                v.type = V_LEAD;
                v.freq = midiHz(ev.midi);
                v.step = v.freq / kSampleRate;
                v.attack = 0.55f;
                v.decay = 0.0f;
                v.sustain = 1.0f;
                v.release = 1.5f;
                v.dur = (ev.gate > 0.0 ? ev.gate : 4.0) * beatDur + v.release;
                v.gain = def->eventGain[EV_LEAD] * ev.vel;
                v.pan = pan;
                v.lfoRate = 4.4;
                v.lfoPhase = 0.3 * index;
                v.pitchDepth = 0.0024f;
                v.ampDepth = 0.05f;
                break;
            }
            default:
                return;
        }
        voices.push_back(v);
    }

    void scheduleUntil(double until) {
        if (!def) return;
        while (nextChordTime < until) {
            const ChordDef& chord = def->chords[chordIdx];
            schedulePad(chord, nextChordTime);
            scheduleBass(chord, nextChordTime);
            for (int k = 0; k < def->percCount; ++k) {
                scheduleEvent(def->perc[k], nextChordTime + def->perc[k].beat * beatDur, k);
            }
            nextChordTime += chordSeconds;
            chordIdx = (chordIdx + 1) % def->chordCount;
        }
        if (def->eventCount <= 0) return;
        for (;;) {
            const EventDef& ev = def->events[eventIdx];
            const double t = nextCycleTime + ev.beat * beatDur;
            if (t >= until) break;
            scheduleEvent(ev, t, eventIdx);
            if (++eventIdx >= def->eventCount) {
                eventIdx = 0;
                nextCycleTime += loopBeats * beatDur;
            }
        }
    }

    void render(float* mixL, float* mixR, int frames, float gainStart, float gainEnd) {
        if (!def) return;
        const double t0 = time;
        for (int i = 0; i < frames; ++i) {
            const double tl = t0 + i * kDt;
            float dryL = 0.0f, dryR = 0.0f, sendL = 0.0f, sendR = 0.0f;
            for (Voice& v : voices) {
                if (tl < v.start) continue;
                const double age = tl - v.start;
                if (age >= v.dur) continue;
                const float env = voiceEnvelope(v, age);
                if (env <= 0.0f) continue;
                const float s = voiceSample(v, age, tables) * env * v.gain;
                const float ang = (v.pan + 1.0f) * 0.7853981634f;
                const float gl = std::cos(ang);
                const float gr = std::sin(ang);
                dryL += s * gl;
                dryR += s * gr;
                if (v.type == V_ARP || v.type == V_SHIMMER) {
                    sendL += s * gl;
                    sendR += s * gr;
                }
            }
            float wetL = 0.0f, wetR = 0.0f;
            delay.process(sendL, sendR, def->delayFeedback, wetL, wetR);
            const float outL = dryL + wetL * def->delayWet;
            const float outR = dryR + wetR * def->delayWet;
            const float k = static_cast<float>(i + 1) / static_cast<float>(frames);
            const float g = gainStart + (gainEnd - gainStart) * k;
            mixL[i] += outL * g;
            mixR[i] += outR * g;
        }
        time = t0 + frames * kDt;
        voices.erase(std::remove_if(voices.begin(), voices.end(),
                                    [this](const Voice& v) { return time >= v.start + v.dur; }),
                     voices.end());
    }
};

}  // namespace

// ---------------------------------------------------------------------------
// MusicEngine
// ---------------------------------------------------------------------------

struct MusicEngine::Impl {
    std::array<TrackRuntime, kTrackCount> tracks;
    std::array<float, kTrackCount> gain{};
    std::array<bool, kTrackCount> target{};
    MusicMode mode = MusicMode::Silent;
    Reverb reverb;
    std::vector<float> mixL, mixR;

    Impl() {
        for (int i = 0; i < kTrackCount; ++i) tracks[static_cast<size_t>(i)].configure(&trackDefFor(i));
    }

    static int indexOf(MusicMode m) {
        switch (m) {
            case MusicMode::Menu: return 0;
            case MusicMode::Station: return 1;
            case MusicMode::Dive: return 2;
            default: return -1;
        }
    }

    static float shape(float g) { return std::sin(g * 1.5707963268f); }

    void setMode(MusicMode m) {
        if (m == mode) return;
        mode = m;
        const int idx = indexOf(m);
        for (int i = 0; i < kTrackCount; ++i) target[static_cast<size_t>(i)] = (i == idx);
        if (idx >= 0) {
            TrackRuntime& tr = tracks[static_cast<size_t>(idx)];
            if (!tr.active) {
                tr.reset();
                tr.active = true;
            }
        }
    }

    void reset() {
        mode = MusicMode::Silent;
        for (int i = 0; i < kTrackCount; ++i) {
            gain[static_cast<size_t>(i)] = 0.0f;
            target[static_cast<size_t>(i)] = false;
            tracks[static_cast<size_t>(i)].reset();
        }
        reverb.reset();
    }

    void render(float* out, int frames) {
        if (!out || frames <= 0) return;
        const size_t n = static_cast<size_t>(frames);
        if (mixL.size() < n) {
            mixL.resize(n);
            mixR.resize(n);
        }
        std::fill(mixL.begin(), mixL.begin() + frames, 0.0f);
        std::fill(mixR.begin(), mixR.begin() + frames, 0.0f);

        bool any = false;
        for (int i = 0; i < kTrackCount; ++i) {
            if (tracks[static_cast<size_t>(i)].active) any = true;
        }
        if (!any) {
            reverb.reset();
            std::fill(out, out + frames * 2, 0.0f);
            return;
        }

        const float step = static_cast<float>(frames) / (kFadeSeconds * static_cast<float>(kSampleRate));
        for (int i = 0; i < kTrackCount; ++i) {
            const size_t ti = static_cast<size_t>(i);
            TrackRuntime& tr = tracks[ti];
            if (!tr.active) continue;
            const float g0 = gain[ti];
            const float g1 = std::clamp(g0 + (target[ti] ? step : -step), 0.0f, 1.0f);
            tr.scheduleUntil(tr.time + frames * kDt + kLookahead);
            tr.render(mixL.data(), mixR.data(), frames, shape(g0), shape(g1));
            gain[ti] = g1;
            if (!target[ti] && g1 <= 0.0f) {
                tr.reset();
            }
        }

        for (int i = 0; i < frames; ++i) {
            float l = 0.0f, r = 0.0f;
            reverb.process(mixL[static_cast<size_t>(i)], mixR[static_cast<size_t>(i)], l, r);
            out[2 * i] = l;
            out[2 * i + 1] = r;
        }
    }
};

MusicEngine::MusicEngine() : impl_(std::make_unique<Impl>()) {}
MusicEngine::~MusicEngine() = default;
void MusicEngine::setMode(MusicMode mode) { impl_->setMode(mode); }
MusicMode MusicEngine::mode() const { return impl_->mode; }
void MusicEngine::reset() { impl_->reset(); }
void MusicEngine::render(float* out, int frames) { impl_->render(out, frames); }

}  // namespace triton
