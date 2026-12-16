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

enum VoiceType : uint8_t { V_PAD = 0, V_PLUCK, V_BASS, V_THUMP, V_LEAD };
enum PluckShape : uint8_t { P_GLASS = 0, P_MALLET, P_BELL };
enum EventKind : uint8_t { EV_GLASS = 0, EV_MALLET, EV_BELL, EV_THUMP, EV_BASSPULSE, EV_LEAD, EV_KIND_COUNT };

struct Voice {
    uint8_t type = V_PLUCK;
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

float voiceSample(Voice& v, double age, const float* padTable, const float* airTable, const float* leadTable,
                  const float* bassTable) {
    const double lfo = 2.0 * kPi * (v.lfoRate * age) + v.lfoPhase;
    const float lfoSin = (v.pitchDepth != 0.0f || v.ampDepth != 0.0f) ? static_cast<float>(std::sin(lfo)) : 0.0f;
    switch (v.type) {
        case V_PAD: {
            double inc = v.step;
            if (v.pitchDepth != 0.0f) inc *= 1.0 + v.pitchDepth * lfoSin;
            v.phase += inc;
            if (v.phase >= 1.0) v.phase -= 1.0;
            const float* table = v.shape == 0 ? padTable : airTable;
            return tableSample(table, v.phase) * (1.0f + v.ampDepth * lfoSin);
        }
        case V_LEAD: {
            double inc = v.step;
            if (v.pitchDepth != 0.0f) inc *= 1.0 + v.pitchDepth * lfoSin;
            v.phase += inc;
            if (v.phase >= 1.0) v.phase -= 1.0;
            return tableSample(leadTable, v.phase) * (1.0f + v.ampDepth * lfoSin);
        }
        case V_BASS: {
            v.phase += v.step;
            if (v.phase >= 1.0) v.phase -= 1.0;
            return tableSample(bassTable, v.phase);
        }
        case V_PLUCK: {
            v.phase += v.step;
            if (v.phase >= 1.0) v.phase -= 1.0;
            const double th = 2.0 * kPi * v.phase;
            const double x = age - v.attack;
            float s = static_cast<float>(std::sin(th));
            if (v.shape == P_GLASS) {
                s += 0.30f * static_cast<float>(std::exp(-x * 2.4)) * static_cast<float>(std::sin(2.004 * th + 0.3));
                s += 0.12f * static_cast<float>(std::exp(-x * 4.8)) * static_cast<float>(std::sin(3.012 * th + 0.7));
                s += 0.05f * static_cast<float>(std::exp(-x * 8.5)) * static_cast<float>(std::sin(4.21 * th + 0.2));
            } else if (v.shape == P_MALLET) {
                s += 0.22f * static_cast<float>(std::exp(-x * 7.0)) * static_cast<float>(std::sin(3.94 * th + 0.2));
                s += 0.06f * static_cast<float>(std::exp(-x * 16.0)) * static_cast<float>(std::sin(9.35 * th + 0.5));
            } else {
                s += 0.36f * static_cast<float>(std::exp(-x * 1.4)) * static_cast<float>(std::sin(2.76 * th + 0.4));
                s += 0.15f * static_cast<float>(std::exp(-x * 2.9)) * static_cast<float>(std::sin(5.40 * th + 0.9));
                s += 0.065f * static_cast<float>(std::exp(-x * 5.5)) * static_cast<float>(std::sin(8.93 * th + 0.3));
            }
            return s * 0.72f;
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

struct Svf {
    float low = 0.0f, band = 0.0f;
    float lowpass(float in, float f, float damp) {
        low += f * band;
        const float high = in - low - damp * band;
        band += f * high;
        return low;
    }
    float bandpass(float in, float f, float damp) {
        low += f * band;
        const float high = in - low - damp * band;
        band += f * high;
        return band;
    }
    void clear() { low = band = 0.0f; }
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
    float padGain, padAttack, padRelease, padDetune, padBright;
    float bassGain, bassAttack, bassRelease;
    float eventGain[EV_KIND_COUNT];
    float thumpFreq, thumpGlide;
    double delayBeats;
    float delayFeedback, delayWet;
    float bedGain, bedAirGain, bedCutoff, bedAirCutoff, bedQ, bedRate;
    uint32_t rngSeed;
};

// --- Main menu: warm, slow, D minor -----------------------------------------
// Dm(add9) | Bbmaj7 | Fmaj9 | C(add9) — 60 BPM, one chord per 8 beats.
constexpr ChordDef kMenuChords[] = {
    {{50, 53, 57, 64}, 4, 38, 76},  // Dm(add9): D3 F3 A3 E4, bass D2, air E5
    {{46, 53, 57, 62}, 4, 34, 69},  // Bbmaj7:    Bb2 F3 A3 D4, bass Bb1, air A4
    {{48, 57, 64, 67}, 4, 41, 72},  // Fmaj9:     C3 A3 E4 G4, bass F2, air C5
    {{48, 55, 62, 64}, 4, 36, 74},  // C(add9):   C3 G3 D4 E4, bass C2, air D5
};
constexpr EventDef kMenuEvents[] = {
    {0.0, 74, 0.62f, EV_GLASS, 0.0},  {1.0, 69, 0.46f, EV_GLASS, 0.0},  {2.0, 65, 0.40f, EV_GLASS, 0.0},
    {2.5, 76, 0.46f, EV_GLASS, 0.0},  {4.0, 74, 0.50f, EV_GLASS, 0.0},  {5.5, 69, 0.38f, EV_GLASS, 0.0},
    {6.5, 72, 0.42f, EV_GLASS, 0.0},  {8.0, 70, 0.58f, EV_GLASS, 0.0},  {9.0, 65, 0.40f, EV_GLASS, 0.0},
    {10.0, 74, 0.46f, EV_GLASS, 0.0}, {11.0, 72, 0.38f, EV_GLASS, 0.0}, {12.0, 69, 0.50f, EV_GLASS, 0.0},
    {13.5, 65, 0.36f, EV_GLASS, 0.0}, {15.0, 74, 0.38f, EV_GLASS, 0.0}, {16.0, 72, 0.58f, EV_GLASS, 0.0},
    {17.0, 69, 0.40f, EV_GLASS, 0.0}, {18.0, 65, 0.40f, EV_GLASS, 0.0}, {19.0, 67, 0.40f, EV_GLASS, 0.0},
    {20.0, 69, 0.50f, EV_GLASS, 0.0}, {21.5, 76, 0.42f, EV_GLASS, 0.0}, {23.0, 72, 0.38f, EV_GLASS, 0.0},
    {24.0, 67, 0.54f, EV_GLASS, 0.0}, {25.0, 64, 0.40f, EV_GLASS, 0.0}, {26.0, 74, 0.46f, EV_GLASS, 0.0},
    {27.0, 72, 0.40f, EV_GLASS, 0.0}, {28.0, 74, 0.44f, EV_GLASS, 0.0}, {29.0, 76, 0.50f, EV_GLASS, 0.0},
    {30.5, 67, 0.36f, EV_GLASS, 0.0}, {31.5, 62, 0.30f, EV_GLASS, 0.0},
};

// --- Station / hub: gentle mallet motion, A minor ---------------------------
// Am(add9) | Fmaj9 | Cmaj9 | G(add9) — 66 BPM.
constexpr ChordDef kStationChords[] = {
    {{45, 52, 60, 64, 71}, 5, 33, 71},  // Am(add9): A2 E3 C4 E4 B4, bass A1, air B4
    {{41, 48, 57, 64, 67}, 5, 29, 72},  // Fmaj9:    F2 C3 A3 E4 G4, bass F1, air C5
    {{48, 55, 59, 62, 64}, 5, 36, 74},  // Cmaj9:    C3 G3 B3 D4 E4, bass C2, air D5
    {{43, 50, 59, 62, 69}, 5, 31, 69},  // G(add9):  G2 D3 B3 D4 A4, bass G1, air A4
};
constexpr EventDef kStationEvents[] = {
    {0.0, 69, 0.55f, EV_MALLET, 0.0},  {0.0, 0, 0.38f, EV_THUMP, 0.0},
    {1.0, 64, 0.42f, EV_MALLET, 0.0},  {1.5, 71, 0.35f, EV_MALLET, 0.0},
    {2.5, 72, 0.42f, EV_GLASS, 0.0},   {4.0, 69, 0.45f, EV_MALLET, 0.0},
    {4.0, 0, 0.30f, EV_THUMP, 0.0},    {5.0, 76, 0.38f, EV_BELL, 0.0},
    {6.5, 71, 0.32f, EV_MALLET, 0.0},  {8.0, 72, 0.55f, EV_MALLET, 0.0},
    {8.0, 0, 0.38f, EV_THUMP, 0.0},    {8.5, 69, 0.35f, EV_MALLET, 0.0},
    {9.5, 65, 0.40f, EV_MALLET, 0.0},  {10.5, 67, 0.36f, EV_MALLET, 0.0},
    {12.0, 69, 0.46f, EV_MALLET, 0.0}, {12.0, 0, 0.30f, EV_THUMP, 0.0},
    {13.0, 76, 0.36f, EV_GLASS, 0.0},  {14.5, 72, 0.34f, EV_MALLET, 0.0},
    {16.0, 76, 0.50f, EV_BELL, 0.0},   {16.0, 0, 0.38f, EV_THUMP, 0.0},
    {17.0, 67, 0.38f, EV_MALLET, 0.0}, {17.5, 72, 0.38f, EV_MALLET, 0.0},
    {18.5, 71, 0.38f, EV_MALLET, 0.0}, {20.0, 74, 0.44f, EV_MALLET, 0.0},
    {20.0, 0, 0.30f, EV_THUMP, 0.0},   {21.0, 67, 0.32f, EV_MALLET, 0.0},
    {22.0, 76, 0.38f, EV_GLASS, 0.0},  {23.5, 74, 0.30f, EV_MALLET, 0.0},
    {24.0, 74, 0.52f, EV_MALLET, 0.0}, {24.0, 0, 0.38f, EV_THUMP, 0.0},
    {24.5, 71, 0.36f, EV_MALLET, 0.0}, {25.5, 67, 0.38f, EV_MALLET, 0.0},
    {26.5, 69, 0.38f, EV_MALLET, 0.0}, {28.0, 71, 0.42f, EV_MALLET, 0.0},
    {28.0, 0, 0.30f, EV_THUMP, 0.0},   {29.0, 74, 0.36f, EV_GLASS, 0.0},
    {30.5, 67, 0.30f, EV_MALLET, 0.0}, {31.5, 69, 0.28f, EV_MALLET, 0.0},
};

// --- Dive: deep, spacious, D minor with a suspended last chord --------------
// Dm9 | Bbmaj7 | Gm9 | A7sus4 — 52 BPM.
constexpr ChordDef kDiveChords[] = {
    {{50, 53, 57, 60, 64}, 5, 38, 69},  // Dm9:    D3 F3 A3 C4 E4, bass D2, air A4
    {{46, 53, 57, 62}, 4, 34, 65},      // Bbmaj7: Bb2 F3 A3 D4, bass Bb1, air F4
    {{43, 50, 58, 65, 69}, 5, 31, 74},  // Gm9:    G2 D3 Bb3 F4 A4, bass G1, air D5
    {{45, 52, 57, 62, 67}, 5, 33, 76},  // A7sus4: A2 E3 A3 D4 G4, bass A1, air E5
};
constexpr EventDef kDiveEvents[] = {
    {0.0, 0, 0.55f, EV_THUMP, 0.0},    {0.0, 74, 0.50f, EV_GLASS, 0.0},
    {0.5, 62, 0.52f, EV_LEAD, 4.5},    {0.75, 0, 0.28f, EV_THUMP, 0.0},
    {1.5, 69, 0.35f, EV_GLASS, 0.0},   {3.0, 65, 0.34f, EV_GLASS, 0.0},
    {5.0, 76, 0.38f, EV_BELL, 0.0},    {6.0, 64, 0.48f, EV_LEAD, 2.5},
    {6.5, 69, 0.30f, EV_GLASS, 0.0},   {8.0, 0, 0.50f, EV_THUMP, 0.0},
    {8.0, 65, 0.48f, EV_GLASS, 0.0},   {8.5, 62, 0.50f, EV_LEAD, 4.5},
    {8.75, 0, 0.26f, EV_THUMP, 0.0},   {9.0, 74, 0.40f, EV_GLASS, 0.0},
    {11.0, 69, 0.34f, EV_GLASS, 0.0},  {12.5, 70, 0.42f, EV_GLASS, 0.0},
    {14.0, 65, 0.30f, EV_GLASS, 0.0},  {14.5, 57, 0.44f, EV_LEAD, 2.5},
    {16.0, 0, 0.50f, EV_THUMP, 0.0},   {16.0, 67, 0.48f, EV_GLASS, 0.0},
    {16.5, 58, 0.50f, EV_LEAD, 4.5},   {16.75, 0, 0.26f, EV_THUMP, 0.0},
    {17.5, 74, 0.40f, EV_GLASS, 0.0},  {19.0, 70, 0.36f, EV_GLASS, 0.0},
    {21.0, 69, 0.32f, EV_GLASS, 0.0},  {22.0, 57, 0.44f, EV_LEAD, 3.0},
    {22.5, 67, 0.30f, EV_GLASS, 0.0},  {24.0, 0, 0.50f, EV_THUMP, 0.0},
    {24.0, 69, 0.46f, EV_GLASS, 0.0},  {24.5, 55, 0.50f, EV_LEAD, 4.5},
    {24.75, 0, 0.26f, EV_THUMP, 0.0},  {25.5, 76, 0.38f, EV_GLASS, 0.0},
    {27.0, 74, 0.36f, EV_GLASS, 0.0},  {28.5, 67, 0.34f, EV_GLASS, 0.0},
    {30.0, 69, 0.30f, EV_GLASS, 0.0},  {30.0, 62, 0.44f, EV_LEAD, 3.0},
};

const TrackDef& menuDef() {
    static const TrackDef def{
        60.0, 8, kMenuChords, 4, kMenuEvents, static_cast<int>(std::size(kMenuEvents)),
        0.038f, 2.6f, 4.2f, 5.5f, 1.12f,  // pad
        0.052f, 1.2f, 2.2f,               // bass
        {0.210f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
        62.0f, 1.0f,
        0.75, 0.45f, 0.35f,               // delay
        0.16f, 0.055f, 520.0f, 1900.0f, 1.1f, 0.045f,  // noise bed
        0x1A2B3C4Du,
    };
    return def;
}

const TrackDef& stationDef() {
    static const TrackDef def{
        66.0, 8, kStationChords, 4, kStationEvents, static_cast<int>(std::size(kStationEvents)),
        0.034f, 2.2f, 3.6f, 5.0f, 1.00f,
        0.044f, 0.9f, 1.6f,
        {0.170f, 0.190f, 0.170f, 0.055f, 0.0f, 0.0f},
        64.0f, 0.9f,
        0.75, 0.42f, 0.32f,
        0.13f, 0.045f, 380.0f, 1400.0f, 1.2f, 0.050f,
        0x2B3C4D5Eu,
    };
    return def;
}

const TrackDef& diveDef() {
    static const TrackDef def{
        52.0, 8, kDiveChords, 4, kDiveEvents, static_cast<int>(std::size(kDiveEvents)),
        0.040f, 4.0f, 6.0f, 7.0f, 0.82f,
        0.055f, 2.0f, 3.0f,
        {0.180f, 0.0f, 0.160f, 0.070f, 0.0f, 0.130f},
        56.0f, 1.1f,
        1.5, 0.48f, 0.42f,
        0.17f, 0.045f, 260.0f, 900.0f, 1.4f, 0.032f,
        0x3C4D5E6Fu,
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
    Svf lowFilter[2];
    Svf airFilter[2];
    std::array<float, kTableSize + 1> padTable_{};
    std::array<float, kTableSize + 1> airTable_{};
    std::array<float, kTableSize + 1> leadTable_{};
    std::array<float, kTableSize + 1> bassTable_{};
    uint32_t rng = 0x1234567u;
    float fLow = 0.0f, fAir = 0.0f, dampLow = 1.25f, dampAir = 1.0f;
    double beatDur = 1.0, chordSeconds = 8.0, loopBeats = 32.0;
    double bedW1 = 0.0, bedW2 = 0.0;

    void configure(const TrackDef* d) {
        def = d;
        beatDur = 60.0 / d->bpm;
        chordSeconds = d->beatsPerChord * beatDur;
        loopBeats = static_cast<double>(d->chordCount * d->beatsPerChord);
        fLow = 2.0f * static_cast<float>(std::sin(kPi * d->bedCutoff / kSampleRate));
        fAir = 2.0f * static_cast<float>(std::sin(kPi * d->bedAirCutoff / kSampleRate));
        dampAir = 1.0f / std::max(0.3f, d->bedQ);
        bedW1 = 2.0 * kPi * d->bedRate;
        bedW2 = bedW1 * 0.41;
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
            padTable_[static_cast<size_t>(i)] = padWave(b);
            airTable_[static_cast<size_t>(i)] = padWave(b * 1.15f);
            float lead = static_cast<float>(std::sin(th));
            lead += 0.34f * b * static_cast<float>(std::sin(2.0 * th + 0.3));
            lead += 0.16f * b * static_cast<float>(std::sin(3.0 * th + 0.6));
            lead += 0.075f * b * static_cast<float>(std::sin(4.0 * th + 0.9));
            lead += 0.035f * b * static_cast<float>(std::sin(5.0 * th + 1.2));
            leadTable_[static_cast<size_t>(i)] = lead * 0.58f;
            float bass = static_cast<float>(std::sin(th));
            bass += 0.20f * static_cast<float>(std::sin(2.0 * th + 0.2));
            bass += 0.06f * static_cast<float>(std::sin(3.0 * th + 0.4));
            bassTable_[static_cast<size_t>(i)] = bass * 0.75f;
        }
        padTable_[kTableSize] = padTable_[0];
        airTable_[kTableSize] = airTable_[0];
        leadTable_[kTableSize] = leadTable_[0];
        bassTable_[kTableSize] = bassTable_[0];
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
        for (int i = 0; i < 2; ++i) {
            lowFilter[i].clear();
            airFilter[i].clear();
        }
        rng = def ? def->rngSeed : 1u;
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
        Voice v;
        v.start = t;
        switch (ev.kind) {
            case EV_GLASS:
            case EV_MALLET:
            case EV_BELL: {
                v.type = V_PLUCK;
                v.shape = ev.kind == EV_GLASS ? P_GLASS : (ev.kind == EV_MALLET ? P_MALLET : P_BELL);
                v.freq = midiHz(ev.midi);
                v.step = v.freq / kSampleRate;
                v.attack = 0.005f;
                v.sustain = 0.0f;
                if (v.shape == P_GLASS) {
                    v.decay = 1.5f;
                    v.release = 0.25f;
                } else if (v.shape == P_MALLET) {
                    v.decay = 0.75f;
                    v.release = 0.18f;
                } else {
                    v.decay = 2.0f;
                    v.release = 0.35f;
                }
                v.dur = v.decay * 5.0 + v.release;
                v.gain = def->eventGain[ev.kind] * ev.vel;
                v.pan = pan;
                v.phase = 0.0;
                v.detune = 0.0f;
                break;
            }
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
                v.noiseState = 0x9e3779b9u ^ (static_cast<uint32_t>(index) * 7919u);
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
        const float* padTable = padTable_.data();
        const float* airTable = airTable_.data();
        const float* leadTable = leadTable_.data();
        const float* bassTable = bassTable_.data();
        for (int i = 0; i < frames; ++i) {
            const double tl = t0 + i * kDt;
            const float nL = nextNoise(rng);
            const float nR = nextNoise(rng);
            const float lowL = lowFilter[0].lowpass(nL, fLow, dampLow);
            const float lowR = lowFilter[1].lowpass(nR, fLow, dampLow);
            const float airL = airFilter[0].bandpass(nL, fAir, dampAir);
            const float airR = airFilter[1].bandpass(nR, fAir, dampAir);
            const float swellL = 0.66f + 0.24f * static_cast<float>(std::sin(bedW1 * tl)) +
                                 0.10f * static_cast<float>(std::sin(bedW2 * tl + 1.3));
            const float swellR = 0.66f + 0.24f * static_cast<float>(std::sin(bedW1 * tl + 0.9)) +
                                 0.10f * static_cast<float>(std::sin(bedW2 * tl + 2.2));
            const float bedL = (lowL * def->bedGain + airL * def->bedAirGain) * swellL;
            const float bedR = (lowR * def->bedGain + airR * def->bedAirGain) * swellR;

            float dryL = 0.0f, dryR = 0.0f, sendL = 0.0f, sendR = 0.0f;
            for (Voice& v : voices) {
                if (tl < v.start) continue;
                const double age = tl - v.start;
                if (age >= v.dur) continue;
                const float env = voiceEnvelope(v, age);
                if (env <= 0.0f) continue;
                const float s = voiceSample(v, age, padTable, airTable, leadTable, bassTable) * env * v.gain;
                const float ang = (v.pan + 1.0f) * 0.7853981634f;
                const float gl = std::cos(ang);
                const float gr = std::sin(ang);
                dryL += s * gl;
                dryR += s * gr;
                if (v.type == V_PLUCK) {
                    sendL += s * gl;
                    sendR += s * gr;
                }
            }
            float wetL = 0.0f, wetR = 0.0f;
            delay.process(sendL, sendR, def->delayFeedback, wetL, wetR);
            const float outL = bedL + dryL + wetL * def->delayWet;
            const float outR = bedR + dryR + wetR * def->delayWet;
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
