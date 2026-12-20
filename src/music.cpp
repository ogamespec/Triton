#include "music.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace triton {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSampleRate = 48000;
constexpr double kDt = 1.0 / static_cast<double>(kSampleRate);
constexpr int kDiveSceneCount = static_cast<int>(DiveScene::Count);
constexpr int kTrackCount = 2 + kDiveSceneCount;  // menu, station, one per dive scene
constexpr float kFadeSeconds = 2.6f;
constexpr double kLookahead = 0.35;
constexpr int kTableSize = 2048;
constexpr int kTableStride = kTableSize + 1;
// Output level of the engine; the game mixer applies its own gain on top.
constexpr float kMasterGain = 0.8f;
constexpr int kMaxVoices = 192;
constexpr int kBellPartials = 4;
constexpr int kChoirFrames = 4;  // the vowels u, o, a, e
constexpr int kChoirHarmonics = 40;
constexpr double kSvfScale = 1.0 / (2.0 * kSampleRate);  // Hz -> quarter-cycle phase

// Layer levels, before the per-composition gains.
constexpr float kDroneGain = 0.11f;
constexpr float kPadGain = 0.055f;
constexpr float kChoirGain = 0.05f;
constexpr float kDreadGain = 0.035f;
constexpr float kCreakGain = 0.5f;
constexpr float kSwellGain = 2.6f;
constexpr float kBubbleGain = 2.0f;
constexpr float kBeepGain = 2.6f;
constexpr float kRumbleGain = 1.0f;
constexpr float kWindGain = 0.14f;
// The melody sits above the bed, the sequenced plucks need a push to be heard.
constexpr float kLeadGain = 2.2f;
constexpr float kPluckGain = 3.0f;
// The heartbeat warns; it must not shout over the effects of the fight.
constexpr float kHeartGain = 0.6f;

inline float smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

inline double midiHz(int midi) {
    return 440.0 * std::pow(2.0, static_cast<double>(midi - 69) / 12.0);
}

inline double centsRatio(double cents) {
    return std::pow(2.0, cents / 1200.0);
}

// Per-sample multiplier of an exponential with the given time constant.
inline double expCoef(double seconds) {
    return std::exp(-kDt / std::max(1.0e-4, seconds));
}

inline float nextNoise(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(static_cast<int32_t>(state)) / 2147483648.0f;
}

struct Rng {
    uint32_t state = 0x51ed270bu;

    uint32_t next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * unit(); }
    int below(int n) { return n > 0 ? static_cast<int>(unit() * static_cast<float>(n)) : 0; }
};

// ---------------------------------------------------------------------------
// Wavetables
// ---------------------------------------------------------------------------

// A stack of single-cycle waves ("frames"). A voice reads one frame and scans
// towards its neighbours while it plays, which is what makes the pads and the
// choir change timbre instead of sitting on a fixed waveform.
struct WaveTable {
    int frames = 1;
    std::vector<float> data;  // frames * kTableStride samples

    const float* samples() const { return data.data(); }
};

inline float lut(const float* sine, double phase) {
    const double x = phase * kTableSize;
    const int i = static_cast<int>(x);
    const float fr = static_cast<float>(x - i);
    const float a = sine[i];
    return a + (sine[i + 1] - a) * fr;
}

inline float waveSample(const float* table, int frames, double phase, float morph) {
    morph = std::clamp(morph, 0.0f, static_cast<float>(frames - 1));
    const int f0 = static_cast<int>(morph);
    const float fm = morph - static_cast<float>(f0);
    const double x = phase * kTableSize;
    const int i = static_cast<int>(x);
    const float fr = static_cast<float>(x - i);
    const float* a = table + static_cast<size_t>(f0) * kTableStride;
    const float* b = f0 + 1 < frames ? a + kTableStride : a;
    const float a0 = a[i];
    const float b0 = b[i];
    const float va = a0 + (a[i + 1] - a0) * fr;
    const float vb = b0 + (b[i + 1] - b0) * fr;
    return va + (vb - va) * fm;
}

// Adds a harmonic series with the given partial amplitudes to one cycle.
void sumHarmonics(float* out, const float* amps, int count) {
    std::fill(out, out + kTableStride, 0.0f);
    for (int h = 1; h <= count; ++h) {
        const float a = amps[h - 1];
        if (a <= 0.0f) continue;
        const double th = 2.0 * kPi * h / kTableSize;
        const double c = std::cos(th);
        const double s = std::sin(th);
        double x = 1.0;
        double y = 0.0;
        for (int i = 0; i < kTableSize; ++i) {
            out[i] += static_cast<float>(a * y);
            const double nx = x * c - y * s;
            y = x * s + y * c;
            x = nx;
        }
    }
    out[kTableSize] = out[0];
}

float rmsOf(const float* wave) {
    double sum = 0.0;
    for (int i = 0; i < kTableSize; ++i) sum += static_cast<double>(wave[i]) * wave[i];
    return static_cast<float>(std::sqrt(sum / kTableSize));
}

void normaliseFamily(WaveTable& wt) {
    // All frames share the gain of the brightest one, so scanning towards a
    // dark frame also softens the voice, like a real instrument.
    float loudest = 0.0f;
    for (int f = 0; f < wt.frames; ++f) loudest = std::max(loudest, rmsOf(&wt.data[static_cast<size_t>(f) * kTableStride]));
    const float g = 0.5f / std::max(1.0e-6f, loudest);
    for (float& s : wt.data) s *= g;
}

struct Tables {
    std::array<float, kTableStride> sine{};
    WaveTable bass;
    WaveTable pad;
    WaveTable moan;
    mutable std::vector<std::pair<int, WaveTable>> choir;  // one entry per sung pitch, filled lazily

    Tables() {
        for (int i = 0; i <= kTableSize; ++i) {
            sine[static_cast<size_t>(i)] = static_cast<float>(std::sin(2.0 * kPi * i / kTableSize));
        }
        static const float kBassDark[] = {1.0f, 0.22f, 0.08f};
        static const float kBassFull[] = {1.0f, 0.46f, 0.27f, 0.13f, 0.06f, 0.03f};
        static const float kPadDark[] = {1.0f, 0.165f, 0.055f, 0.025f, 0.013f, 0.008f};
        static const float kPadSoft[] = {1.0f, 0.27f, 0.115f, 0.063f, 0.039f, 0.026f, 0.018f, 0.013f, 0.010f, 0.007f};
        static const float kPadWarm[] = {1.0f, 0.37f, 0.19f, 0.12f, 0.081f, 0.058f, 0.043f, 0.033f, 0.026f, 0.021f,
                                         0.017f, 0.014f, 0.012f, 0.010f, 0.009f, 0.008f};
        static const float kPadBright[] = {1.0f, 0.49f, 0.32f, 0.23f, 0.18f, 0.14f, 0.11f, 0.092f, 0.078f, 0.067f,
                                           0.057f, 0.050f, 0.044f, 0.039f, 0.035f, 0.031f};
        static const float kMoanSoft[] = {1.0f, 0.30f, 0.10f, 0.03f};
        static const float kMoanOpen[] = {1.0f, 0.55f, 0.28f, 0.12f, 0.05f};
        const auto family = [](std::initializer_list<std::pair<const float*, int>> frames) {
            WaveTable wt;
            wt.frames = static_cast<int>(frames.size());
            wt.data.assign(static_cast<size_t>(wt.frames) * kTableStride, 0.0f);
            int f = 0;
            for (const auto& frame : frames) {
                sumHarmonics(&wt.data[static_cast<size_t>(f) * kTableStride], frame.first, frame.second);
                ++f;
            }
            normaliseFamily(wt);
            return wt;
        };
        bass = family({{kBassDark, 3}, {kBassFull, 6}});
        pad = family({{kPadDark, 6}, {kPadSoft, 10}, {kPadWarm, 16}, {kPadBright, 16}});
        moan = family({{kMoanSoft, 4}, {kMoanOpen, 5}});
        choir.reserve(96);
    }

    // Formant-weighted harmonics for a sung vowel at the given pitch: three
    // resonances (F1..F3) shaped by a 1/h^0.7 source spectrum. The bandwidths
    // grow with the pitch so high notes still hit their formants.
    const WaveTable& choirTable(int midi) const {
        for (const auto& entry : choir) {
            if (entry.first == midi) return entry.second;
        }
        struct Vowel {
            float f[3];
            float a[3];
        };
        static constexpr Vowel kVowels[kChoirFrames] = {
            {{320.0f, 820.0f, 2400.0f}, {1.0f, 0.30f, 0.10f}},    // "u"
            {{480.0f, 900.0f, 2550.0f}, {1.0f, 0.55f, 0.18f}},    // "o"
            {{760.0f, 1200.0f, 2800.0f}, {1.0f, 0.70f, 0.28f}},   // "a"
            {{400.0f, 1950.0f, 2650.0f}, {1.0f, 0.40f, 0.22f}},   // "e"
        };
        const double f0 = midiHz(midi);
        const int harmonics = std::min(kChoirHarmonics, static_cast<int>(9000.0 / f0));
        WaveTable wt;
        wt.frames = kChoirFrames;
        wt.data.assign(static_cast<size_t>(kChoirFrames) * kTableStride, 0.0f);
        for (int v = 0; v < kChoirFrames; ++v) {
            float amps[kChoirHarmonics] = {};
            for (int h = 1; h <= harmonics; ++h) {
                const double f = f0 * h;
                double w = 0.0;
                for (int k = 0; k < 3; ++k) {
                    const double bw = 45.0 + 0.08 * kVowels[v].f[k] + 0.5 * f0;
                    const double d = (f - kVowels[v].f[k]) / bw;
                    w += kVowels[v].a[k] * std::exp(-d * d);
                }
                amps[h - 1] = static_cast<float>((0.08 + w) / std::pow(static_cast<double>(h), 0.7));
            }
            sumHarmonics(&wt.data[static_cast<size_t>(v) * kTableStride], amps, harmonics);
        }
        normaliseFamily(wt);
        choir.emplace_back(midi, std::move(wt));
        return choir.back().second;
    }
};

const Tables& sharedTables() {
    static const Tables tables;
    return tables;
}

// ---------------------------------------------------------------------------
// Voices
// ---------------------------------------------------------------------------

enum VoiceType : uint8_t { V_OSC = 0, V_BELL, V_NOISE };
// Tension layers are always scheduled; their level follows the danger.
enum VoiceGroup : uint8_t { G_MAIN = 0, G_TENSION };
enum NoiseShape : uint8_t { N_LOWPASS = 0, N_BANDPASS };
enum VoiceLayer : uint8_t { L_NONE = 0, L_DRONE };

struct Voice {
    VoiceType type = V_OSC;
    VoiceGroup group = G_MAIN;
    uint8_t layer = 0;    // L_DRONE: a voice the scheduler keeps alive across chords
    double start = 0.0;  // track time of the first sample
    double dur = 1.0;
    // Oscillator (V_OSC).
    const float* table = nullptr;
    int frames = 1;
    double step = 0.0;       // pitch in cycles per sample
    double stepCur = 0.0;    // while gliding towards `step`
    float glideCoef = 0.0f;  // glide smoothing, 0 = no glide
    float morph = 0.0f;      // wave frame position
    float morphDepth = 0.0f;
    // Envelope: attack, optional decay to the sustain level, release at the end of `dur`.
    float attack = 0.01f, decay = 0.0f, sustain = 1.0f, release = 0.1f;
    // State-variable filter (V_OSC, V_NOISE); cutoff 0 bypasses it.
    float cutoff = 0.0f, cutoffEnv = 0.0f, cutoffLfo = 0.0f, res = 1.0f;
    float cutoffCur = 0.0f, cutoffMul = 1.0f;  // V_NOISE sweep
    NoiseShape shape = N_LOWPASS;
    float jitter = 0.0f;  // V_NOISE: random amplitude roughness
    // Slow modulation and vibrato.
    float lfoRate = 0.0f, lfoPhase = 0.0f, ampDepth = 0.0f, pitchDepth = 0.0f;
    float vibRate = 0.0f, vibDepth = 0.0f;
    // Bell partials (V_BELL).
    float ratio[kBellPartials]{};
    // Mix (the panned gains already include the voice level).
    float gl = 0.0f, gr = 0.0f, sendReverb = 0.0f, sendDelay = 0.0f;
    // Runtime state.
    double age = 0.0, phase = 0.0;
    double pPh[kBellPartials]{};
    float lfoPh = 0.0f, lfoInc = 0.0f, vibPh = 0.0f, vibInc = 0.0f;
    float dec = 1.0f, decCoef = 1.0f, invAttack = 100.0f, invRelease = 10.0f;
    float low = 0.0f, band = 0.0f, rough = 0.0f;
    float pEnv[kBellPartials]{}, pCoef[kBellPartials]{};
    uint32_t noise = 0x9e3779b9u;
};

struct Bus {
    float* dry[2];
    float* rev[2];
    float* dly[2];
};

inline void writeVoice(const Bus& bus, int i, float sl, float sr, float rev, float dly) {
    bus.dry[0][i] += sl;
    bus.dry[1][i] += sr;
    if (rev > 0.0f) {
        bus.rev[0][i] += sl * rev;
        bus.rev[1][i] += sr * rev;
    }
    if (dly > 0.0f) {
        bus.dly[0][i] += sl * dly;
        bus.dly[1][i] += sr * dly;
    }
}

void renderVoice(Voice& v, const Bus& bus, int first, int last, const float* sine, float groupGain) {
    const float outL = v.gl * groupGain;
    const float outR = v.gr * groupGain;
    const float rev = v.sendReverb;
    const float dly = v.sendDelay;
    switch (v.type) {
        case V_OSC: {
            const bool hasLfo = v.lfoRate > 0.0f;
            const bool hasFilter = v.cutoff > 0.0f;
            for (int i = first; i < last; ++i) {
                float env;
                if (v.age < v.attack) {
                    env = smooth(static_cast<float>(v.age) * v.invAttack);
                } else if (v.decCoef < 1.0f) {
                    v.dec = v.sustain + (v.dec - v.sustain) * v.decCoef;
                    env = v.dec;
                } else {
                    env = 1.0f;
                }
                const double left = v.dur - v.age;
                if (left < v.release) env *= smooth(static_cast<float>(left) * v.invRelease);
                float lfo = 0.0f;
                if (hasLfo) {
                    v.lfoPh += v.lfoInc;
                    if (v.lfoPh >= 1.0f) v.lfoPh -= 1.0f;
                    lfo = lut(sine, v.lfoPh);
                }
                double step = v.step;
                if (v.vibDepth != 0.0f) {
                    v.vibPh += v.vibInc;
                    if (v.vibPh >= 1.0f) v.vibPh -= 1.0f;
                    step *= 1.0 + v.vibDepth * lut(sine, v.vibPh);
                }
                if (v.pitchDepth != 0.0f) step *= 1.0 + v.pitchDepth * lfo;
                if (v.glideCoef > 0.0f) {
                    v.stepCur += (step - v.stepCur) * v.glideCoef;
                    if (std::abs(step - v.stepCur) < step * 1.0e-4) {
                        v.stepCur = step;
                        v.glideCoef = 0.0f;
                    }
                    step = v.stepCur;
                }
                v.phase += step;
                if (v.phase >= 1.0) v.phase -= 1.0;
                float s = waveSample(v.table, v.frames, v.phase, v.morph + v.morphDepth * lfo);
                if (hasFilter) {
                    const float cutoff = v.cutoff + v.cutoffEnv * env + v.cutoffLfo * lfo;
                    const float f = 2.0f * lut(sine, cutoff * kSvfScale);
                    v.low += f * v.band;
                    const float high = s - v.low - v.res * v.band;
                    v.band += f * high;
                    s = v.low;
                }
                const float a = env * (1.0f + v.ampDepth * lfo);
                writeVoice(bus, i, s * a * outL, s * a * outR, rev, dly);
                v.age += kDt;
            }
            break;
        }
        case V_BELL: {
            for (int i = first; i < last; ++i) {
                float env = v.age < v.attack ? smooth(static_cast<float>(v.age) * v.invAttack) : 1.0f;
                const double left = v.dur - v.age;
                if (left < v.release) env *= smooth(static_cast<float>(left) * v.invRelease);
                float s = 0.0f;
                for (int p = 0; p < kBellPartials; ++p) {
                    v.pPh[p] += v.ratio[p] * v.step;
                    if (v.pPh[p] >= 1.0) v.pPh[p] -= 1.0;
                    v.pEnv[p] *= v.pCoef[p];
                    s += lut(sine, v.pPh[p]) * v.pEnv[p];
                }
                writeVoice(bus, i, s * env * outL, s * env * outR, rev, dly);
                v.age += kDt;
            }
            break;
        }
        case V_NOISE: {
            const bool bandpass = v.shape == N_BANDPASS;
            const bool hasLfo = v.lfoRate > 0.0f;
            for (int i = first; i < last; ++i) {
                float env = v.age < v.attack ? smooth(static_cast<float>(v.age) * v.invAttack) : 1.0f;
                const double left = v.dur - v.age;
                if (left < v.release) env *= smooth(static_cast<float>(left) * v.invRelease);
                float lfo = 0.0f;
                if (hasLfo) {
                    v.lfoPh += v.lfoInc;
                    if (v.lfoPh >= 1.0f) v.lfoPh -= 1.0f;
                    lfo = lut(sine, v.lfoPh);
                }
                v.cutoffCur *= v.cutoffMul;
                const float f = 2.0f * lut(sine, (v.cutoffCur + v.cutoffLfo * lfo) * kSvfScale);
                const float n = nextNoise(v.noise);
                v.low += f * v.band;
                const float high = n - v.low - v.res * v.band;
                v.band += f * high;
                float s = bandpass ? v.band * v.res : v.low;
                if (v.jitter > 0.0f) {
                    v.rough += (nextNoise(v.noise) - v.rough) * v.jitter;
                    s *= 1.0f + 2.5f * v.rough;
                }
                writeVoice(bus, i, s * env * outL, s * env * outR, rev, dly);
                v.age += kDt;
            }
            break;
        }
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Effects
// ---------------------------------------------------------------------------

// Stereo ping-pong echo with a darkened feedback path: the sonar returns.
struct Echo {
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
        const size_t p = static_cast<size_t>(pos_);
        const float dl = left_[p];
        const float dr = right_[p];
        lpL_ += (dl - lpL_) * 0.34f;
        lpR_ += (dr - lpR_) * 0.34f;
        left_[p] = inL + lpR_ * feedback;
        right_[p] = inR + lpL_ * feedback;
        outL = dl;
        outR = dr;
        if (++pos_ >= static_cast<int>(left_.size())) pos_ = 0;
    }
};

// Schroeder allpass; a chain of them diffuses a sound before the reverb lines.
struct Allpass {
    std::vector<float> buf;
    int pos = 0;
    float g = 0.6f;

    Allpass(int delay, float gain) : buf(static_cast<size_t>(delay), 0.0f), g(gain) {}
    void clear() {
        std::fill(buf.begin(), buf.end(), 0.0f);
        pos = 0;
    }
    float process(float x) {
        const float d = buf[static_cast<size_t>(pos)];
        const float y = d - g * x;
        buf[static_cast<size_t>(pos)] = x + g * y;
        if (++pos >= static_cast<int>(buf.size())) pos = 0;
        return y;
    }
};

// Sixteen-line feedback delay network with a Hadamard mixing matrix behind a
// small allpass diffuser: a dark, very long hall (~5 s) for the drowned
// caverns. The odd lines drift by a few samples so the tail never flutters,
// and the input is band-limited so the low end stays dry.
struct Reverb {
    static constexpr int kLines = 16;
    static constexpr int kBase[kLines] = {1031, 1181, 1297, 1427, 1553, 1699, 1823, 1979,
                                          2111, 2237, 2381, 2531, 2683, 2843, 3011, 3203};
    static constexpr int kScale = 3;             // line lengths: 65..200 ms
    static constexpr int kDrift = 4;             // samples of slow length modulation
    static constexpr int kDriftPeriod = 256;     // samples between drift updates
    static constexpr int kPreDelay = 947;
    static constexpr float kFeedback = 0.851f;   // ~5 s decay
    static constexpr float kDamp = 0.30f;
    static constexpr float kInputHighpass = 0.0209f;  // ~160 Hz
    static constexpr float kInputLowpass = 0.575f;    // ~6.5 kHz
    static constexpr float kInput = 0.22f;
    static constexpr float kWet = 1.1f;  // a unit send returns about what it gave

    std::array<std::vector<float>, kLines> buf_;
    std::array<int, kLines> length_{}, pos_{}, drift_{};
    std::array<float, kLines> lp_{}, driftPh_{};
    std::array<Allpass, 4> diffL_{Allpass(142, 0.62f), Allpass(211, 0.62f), Allpass(317, 0.62f), Allpass(463, 0.62f)};
    std::array<Allpass, 4> diffR_{Allpass(157, 0.62f), Allpass(229, 0.62f), Allpass(337, 0.62f), Allpass(487, 0.62f)};
    std::array<float, kPreDelay> preL_{}, preR_{};
    int prePos_ = 0, driftClock_ = 0;
    float hpL_ = 0.0f, hpR_ = 0.0f, lpInL_ = 0.0f, lpInR_ = 0.0f;

    Reverb() {
        for (int i = 0; i < kLines; ++i) {
            length_[static_cast<size_t>(i)] = (kBase[i] * kScale) | 1;
            buf_[static_cast<size_t>(i)].assign(static_cast<size_t>(length_[static_cast<size_t>(i)]) + kDrift + 2, 0.0f);
            driftPh_[static_cast<size_t>(i)] = 0.37f * static_cast<float>(i);
        }
    }
    void reset() {
        for (int i = 0; i < kLines; ++i) {
            std::fill(buf_[static_cast<size_t>(i)].begin(), buf_[static_cast<size_t>(i)].end(), 0.0f);
        }
        for (Allpass& a : diffL_) a.clear();
        for (Allpass& a : diffR_) a.clear();
        preL_.fill(0.0f);
        preR_.fill(0.0f);
        prePos_ = driftClock_ = 0;
        pos_.fill(0);
        drift_.fill(0);
        lp_.fill(0.0f);
        hpL_ = hpR_ = lpInL_ = lpInR_ = 0.0f;
    }
    void process(float inL, float inR, float& outL, float& outR) {
        hpL_ += (inL - hpL_) * kInputHighpass;
        hpR_ += (inR - hpR_) * kInputHighpass;
        lpInL_ += ((inL - hpL_) - lpInL_) * kInputLowpass;
        lpInR_ += ((inR - hpR_) - lpInR_) * kInputLowpass;
        // Pre-delay: read the delayed input, then store the new one.
        float dl = preL_[static_cast<size_t>(prePos_)];
        float dr = preR_[static_cast<size_t>(prePos_)];
        preL_[static_cast<size_t>(prePos_)] = lpInL_;
        preR_[static_cast<size_t>(prePos_)] = lpInR_;
        if (++prePos_ >= kPreDelay) prePos_ = 0;
        for (Allpass& a : diffL_) dl = a.process(dl);
        for (Allpass& a : diffR_) dr = a.process(dr);

        if (++driftClock_ >= kDriftPeriod) {
            driftClock_ = 0;
            for (int i = 1; i < kLines; i += 2) {
                const size_t ti = static_cast<size_t>(i);
                driftPh_[ti] += (0.13f + 0.07f * static_cast<float>(i % 3)) * static_cast<float>(kDriftPeriod * kDt);
                if (driftPh_[ti] >= 1.0f) driftPh_[ti] -= 1.0f;
                drift_[ti] = static_cast<int>((0.5f + 0.5f * std::sin(2.0f * kPi * driftPh_[ti])) * kDrift);
            }
        }
        float x[kLines];
        for (int i = 0; i < kLines; ++i) {
            int read = pos_[static_cast<size_t>(i)] + drift_[static_cast<size_t>(i)];
            if (read >= length_[static_cast<size_t>(i)]) read -= length_[static_cast<size_t>(i)];
            const float d = buf_[static_cast<size_t>(i)][static_cast<size_t>(read)];
            lp_[static_cast<size_t>(i)] += (d - lp_[static_cast<size_t>(i)]) * kDamp;
            x[i] = lp_[static_cast<size_t>(i)];
        }
        // Hadamard butterflies, scaled to keep the loop energy neutral.
        for (int h = 1; h < kLines; h <<= 1) {
            for (int i = 0; i < kLines; i += h << 1) {
                for (int j = i; j < i + h; ++j) {
                    const float a = x[j];
                    const float b = x[j + h];
                    x[j] = a + b;
                    x[j + h] = a - b;
                }
            }
        }
        for (int i = 0; i < kLines; ++i) {
            const size_t ti = static_cast<size_t>(i);
            // The left channel feeds the even lines, the right the odd ones.
            const float v = x[i] * (kFeedback / 4.0f) + (i & 1 ? dr : dl) * kInput;
            // Flush values far below the noise floor before they turn denormal.
            buf_[ti][static_cast<size_t>(pos_[ti])] = std::abs(v) < 1.0e-15f ? 0.0f : v;
            if (++pos_[ti] >= length_[ti]) pos_[ti] = 0;
        }
        outL = kWet * (lp_[0] - lp_[2] + lp_[4] - lp_[6] + lp_[8] - lp_[10] + lp_[12] - lp_[14]);
        outR = kWet * (lp_[1] - lp_[3] + lp_[5] - lp_[7] + lp_[9] - lp_[11] + lp_[13] - lp_[15]);
    }
};

// Subsonic cut, a gentle roll-off of the top end (water swallows the highs) and
// a soft limiter that only touches the rare peaks.
struct MasterChain {
    static constexpr float kHighpass = 0.99581f;  // ~32 Hz, two poles
    static constexpr float kLowpass = 0.69f;     // ~9 kHz
    static constexpr float kLimit = 0.75f;

    std::array<float, 2> hpL_{}, hpR_{}, prevL_{}, prevR_{};
    std::array<float, 2> lpL_{}, lpR_{};

    void reset() {
        hpL_.fill(0.0f);
        hpR_.fill(0.0f);
        prevL_.fill(0.0f);
        prevR_.fill(0.0f);
        lpL_.fill(0.0f);
        lpR_.fill(0.0f);
    }
    static float limit(float x) {
        const float a = std::abs(x);
        if (a <= kLimit) return x;
        const float y = kLimit + (1.0f - kLimit) * std::tanh((a - kLimit) / (1.0f - kLimit));
        return std::copysign(y, x);
    }
    static float process(float x, float* hp, float* prev, float* lp) {
        for (int k = 0; k < 2; ++k) {
            const float y = x - prev[k] + kHighpass * hp[k];
            prev[k] = x;
            hp[k] = y;
            x = y;
        }
        lp[0] += (x - lp[0]) * kLowpass;
        lp[1] += (lp[0] - lp[1]) * kLowpass;
        return limit(lp[1]) * kMasterGain;
    }
    void process(float inL, float inR, float& outL, float& outR) {
        outL = process(inL, hpL_.data(), prevL_.data(), lpL_.data());
        outR = process(inR, hpR_.data(), prevR_.data(), lpR_.data());
    }
};

// ---------------------------------------------------------------------------
// Compositions
// ---------------------------------------------------------------------------

// Chords are written as MIDI notes. `root` is the chord root figures are built
// from, `bass` the drone under it, `notes` the pad voicing and `top` a quiet
// colour tone an octave higher (0 = none).
struct ChordDef {
    int8_t root;
    int8_t bass;
    int8_t notes[5];
    int8_t count;
    int8_t top;
};

// A melody: semitones above its base note, kRest for a pause.
constexpr int8_t kRest = -128;
struct Phrase {
    int8_t steps[8];
    int8_t count;
};

struct DroneDef {
    float gain = 0.0f, fifth = 0.0f, attack = 3.0f, release = 4.0f, bright = 0.5f;
};
// `cutoffLfo` < 0 means "a third of the cutoff".
struct PadDef {
    float gain = 0.0f, attack = 5.0f, release = 7.0f, cutoff = 1500.0f, cutoffEnv = 0.0f, cutoffLfo = -1.0f;
    float detune = 7.0f, bright = 1.0f, morph = 0.8f, morphRate = 0.035f, drift = 0.0016f, top = 0.0f;
};
// The Eternal Choir: a formant synth sung on the upper chord tones. `from` is
// the chord of the progression where it first enters; unless `always`, it also
// rests during the first chords of every third pass.
struct ChoirDef {
    float gain = 0.0f, attack = 6.0f, release = 8.0f, cutoff = 2800.0f;
    int8_t low = 50, high = 69, from = 1;
    bool always = false;
};
struct PingDef {
    float gain = 0.0f;
    int8_t midi = 0;  // the sonar pitch of the composition
    float interval = 14.0f, decay = 2.2f, glide = 0.03f, echo = 0.5f, detune = 0.0f;
};
enum LeadSound : uint8_t { L_FLUTE = 0, L_GLASS, L_BRASS, L_CHOIR, L_WHALE };
// The motif that makes a place recognisable: a fixed melody that returns every
// `period` seconds, answered on every second pass by `answer`.
struct LeadDef {
    float gain = 0.0f;
    const Phrase* phrase = nullptr;
    const Phrase* answer = nullptr;
    float period = 32.0f, step = 1.8f, gate = 1.4f;
    int8_t base = 24;  // semitones above the tonic
    LeadSound sound = L_FLUTE;
};
struct DripDef {
    float gain = 0.0f, interval = 6.0f;
    int8_t low = 76, high = 93;
    bool beep = false;  // terminal beeps instead of bubbles
};
struct BellDef {
    float gain = 0.0f, interval = 12.0f;
    int8_t low = 84, high = 96;
    bool metal = false;  // inharmonic plating instead of glassy tritium
};
enum CreakFlavor : uint8_t { C_HULL = 0, C_STONE, C_CRYSTAL };
struct CreakDef {
    float gain = 0.0f, interval = 14.0f;
    CreakFlavor flavor = C_HULL;
};
struct SwellDef {
    float gain = 0.0f, interval = 24.0f, seconds = 10.0f, cutoff = 800.0f;
};
struct BoomDef {
    float gain = 0.0f, interval = 16.0f, hz = 46.0f;
};
// A grid of sixteen eighth notes at `bpm`: `pattern` picks unpitched hits,
// `bassLine` (semitones above the bass, < 0 = rest) a pulsing bass figure.
struct PulseDef {
    float gain = 0.0f, bpm = 60.0f, low = 60.0f, high = 95.0f, decay = 0.3f;
    uint16_t pattern = 0;
    const int8_t* bassLine = nullptr;
    float bassGain = 0.0f, bassDecay = 0.55f;
    int8_t octave = 0;  // register of the bass line, in octaves above the tonic
};
// A sequenced figure on the chord tones walking `cycle`: the hypnotic pulse
// of the old underwater synths. `wobble` is its vibrato depth.
struct ArpDef {
    float gain = 0.0f, bpm = 90.0f, decay = 0.5f, wobble = 0.0f;
    uint16_t pattern = 0;
    int8_t octave = 24;  // above the chord root
    const int8_t* cycle = nullptr;
    bool glass = true;
};
// A bed of moved air or water: slow, band-limited noise under everything.
struct WindDef {
    float gain = 0.0f, low = 220.0f, high = 1200.0f;
};
// Dissonant sustained tones (semitones above the tonic) that follow the tension.
struct DreadDef {
    float gain = 0.0f;
    int8_t low = 0, high = 0, third = 0;
    float cutoff = 4000.0f;
};
struct HeartDef {
    float gain = 0.0f, hz = 64.0f;
};
enum Intro : uint8_t { INTRO_NONE = 0, INTRO_SURFACE, INTRO_DOCK, INTRO_SUBMERGE };

struct TrackDef {
    const char* name = "";
    int8_t tonic = 0;  // MIDI; melodies and dread intervals count up from it
    float chordSeconds = 20.0f;
    const ChordDef* chords = nullptr;
    int chordCount = 0;
    Intro intro = INTRO_SUBMERGE;
    float tensionBase = 0.0f;  // the dread of the place itself
    float rumble = 0.0f;
    float echoSeconds = 0.5f, echoFeedback = 0.4f, echoWet = 0.3f;
    DroneDef drone;
    PadDef pad;
    ChoirDef choir;
    PingDef ping;
    LeadDef lead;
    DripDef drip;
    BellDef bell;
    CreakDef creak;
    SwellDef swell;
    BoomDef boom;
    PulseDef pulse;
    ArpDef arp;
    WindDef wind;
    DreadDef dread;
    HeartDef heart;
};

// --- Melodies ----------------------------------------------------------------
constexpr Phrase kMelMenu = {{0, 7, kRest, 3, kRest, 2, 0, kRest}, 8};             // D A . F . E D
constexpr Phrase kMelMenuAnswer = {{12, kRest, 10, 8, 7, kRest, kRest, kRest}, 8};  // D5 . C5 Bb4 A4
constexpr Phrase kMelStation = {{0, 3, 7, kRest, 5, 3, kRest, kRest}, 8};          // A C E . D C
constexpr Phrase kMelStationAnswer = {{7, kRest, 5, kRest, 3, 2, 0, kRest}, 8};    // E . D . C B A
constexpr Phrase kMelBiosphere = {{0, 3, 7, kRest, 10, 7, kRest, 3}, 8};           // E G B . D B . G
constexpr Phrase kMelBiosphereAnswer = {{12, 10, 7, kRest, 5, 3, 0, kRest}, 8};    // E5 D B . G E
constexpr Phrase kMelGeothermal = {{0, kRest, 0, kRest, 3, kRest, 2, kRest}, 8};   // A . A . C . B
constexpr Phrase kMelRuins = {{0, kRest, 1, kRest, 0, kRest, 7, kRest}, 8};        // D . Eb . D . A
constexpr Phrase kMelRuinsAnswer = {{8, kRest, 7, kRest, 1, kRest, 0, kRest}, 8};  // Bb . A . Eb . D
constexpr Phrase kMelWail = {{0, 6, 1, 7}, 4};                                      // tritone and semitone
constexpr Phrase kMelWailAnswer = {{12, 6, 7, 1}, 4};
constexpr Phrase kMelWhale = {{0, kRest, 7, kRest, 10, 7, kRest, kRest}, 8};       // the necrotic whale
constexpr Phrase kMelWhaleAnswer = {{0, kRest, 5, kRest, 3, kRest, 0, kRest}, 8};
constexpr Phrase kMelReef = {{0, 4, 7, kRest, 9, 7, kRest, 4}, 8};                  // F A C . D C . A
constexpr Phrase kMelReefAnswer = {{12, kRest, 9, 7, 4, kRest, 2, 0}, 8};          // F5 . D C A . G F
constexpr Phrase kMelAnomaly = {{0, kRest, 6, kRest, 5, kRest, 0, kRest}, 8};      // Bb . E . Eb . Bb
constexpr Phrase kMelAnomalyAnswer = {{0, kRest, 3, kRest, 6, kRest, 7, kRest}, 8};
constexpr Phrase kMelGhost = {{0, kRest, kRest, kRest}, 4};                        // one far-off tone
constexpr Phrase kMelCore = {{0, 7, 12, kRest, 10, 7, kRest, kRest}, 8};           // Ab Eb Ab4 . Gb Eb
constexpr Phrase kMelCoreAnswer = {{0, 7, 5, kRest, 2, kRest, 0, kRest}, 8};
constexpr Phrase kMelLava = {{0, kRest, kRest, kRest, 1, kRest, kRest, kRest}, 8}; // D ... Eb
constexpr Phrase kMelAlert = {{12, kRest, 13, kRest, 12, kRest, 13, kRest}, 8};    // G . Ab . G . Ab

// --- Rhythm figures ----------------------------------------------------------
constexpr int8_t kDunGeothermal[16] = {0, -1, -1, -1, -1, -1, -1, -1, 0, -1, -1, -1, 0, -1, -1, -1};
constexpr int8_t kDunAnomaly[16] = {0, -1, -1, -1, 0, -1, -1, -1, -1, -1, 0, -1, -1, -1, -1, -1};
constexpr int8_t kRiffLava[16] = {0, -1, 0, -1, 0, 0, -1, 1, 0, -1, 0, -1, 3, -1, 1, -1};  // D phrygian ostinato
constexpr int8_t kRiffDefense[16] = {0, -1, 0, 0, -1, 3, -1, 5, 0, -1, 0, -1, 7, -1, 5, 3};
constexpr int8_t kCycleRoot[4] = {0, 7, 12, 7};
constexpr int8_t kCycleNinth[4] = {0, 7, 14, 12};

// --- Main menu: the ocean under the station, D minor -------------------------
constexpr ChordDef kMenuChords[] = {
    {50, 38, {50, 53, 57, 64}, 4, 76},  // Dm(add9):  D3 F3 A3 E4, drone D2, colour E5
    {46, 34, {46, 53, 57, 62}, 4, 77},  // Bbmaj7:    Bb2 F3 A3 D4, drone Bb1, colour F5
    {43, 31, {43, 50, 58, 62}, 4, 81},  // Gm(add9):  G2 D3 Bb3 D4, drone G1, colour A5
    {45, 33, {45, 52, 57, 62}, 4, 76},  // A7sus4:    A2 E3 A3 D4, drone A1, colour E5
};

// --- Station "Каллисто-II": worn machinery over a reactor hum, A minor -------
// The hum never leaves A; the chords change above it.
constexpr ChordDef kStationChords[] = {
    {45, 33, {45, 52, 60, 64}, 4, 71},  // Am(add9): A2 E3 C4 E4, colour B4
    {41, 33, {41, 48, 57, 64}, 4, 72},  // Fmaj7:    F2 C3 A3 E4, colour C5
    {48, 33, {48, 55, 59, 62}, 4, 74},  // C(add9):  C3 G3 B3 D4, colour D5
    {43, 33, {43, 50, 59, 62}, 4, 69},  // G(add9):  G2 D3 B3 D4, colour A4
};

// The descent goes down the circle of fifths: every sector a fifth lower.
// --- Sector 01, biosphere: weightless dark water, E minor --------------------
constexpr ChordDef kBiosphereChords[] = {
    {52, 40, {52, 55, 59, 62, 67}, 5, 78},  // Em9:    E3 G3 B3 D4 G4, drone E2, colour F#5
    {48, 36, {48, 55, 59, 64}, 4, 83},      // Cmaj7:  C3 G3 B3 E4, drone C2, colour B5
    {45, 33, {45, 52, 59, 64}, 4, 84},      // Am9:    A2 E3 B3 E4, drone A1, colour C6
    {47, 35, {47, 54, 59, 64}, 4, 78},      // Bsus4:  B2 F#3 B3 E4, drone B1, colour F#5
};
// --- Sector 02, geothermal: warmth and life in the emptiness, A minor --------
constexpr ChordDef kGeothermalChords[] = {
    {45, 33, {45, 52, 55, 59, 64}, 5, 76},  // Am9:     A2 E3 G3 B3 E4, drone A1, colour E5
    {41, 41, {41, 48, 55, 60, 64}, 5, 72},  // Fmaj9:   F2 C3 G3 C4 E4, drone F2, colour C5
    {48, 36, {48, 55, 59, 62}, 4, 74},      // C(add9): C3 G3 B3 D4, drone C2, colour D5
    {43, 31, {43, 50, 57, 62}, 4, 69},      // G(add9): G2 D3 A3 D4, drone G1, colour A4
};
// --- Sector 03, ruins of the derelicts: walls that remember voices, D phrygian
constexpr ChordDef kRuinsChords[] = {
    {50, 38, {50, 53, 57, 64}, 4, 76},  // Dm(add9): D3 F3 A3 E4, drone D2, colour E5
    {51, 39, {51, 58, 62, 67}, 4, 70},  // Ebmaj7:   Eb3 Bb3 D4 G4, drone Eb2, colour Bb4
    {46, 34, {46, 53, 57, 62}, 4, 77},  // Bbmaj7:   Bb2 F3 A3 D4, drone Bb1, colour F5
    {45, 33, {45, 52, 57, 62}, 4, 76},  // A7sus4:   A2 E3 A3 D4, drone A1, colour E5
};
// --- Sector 04, distortions: space that bends, G with stacked tritones -------
constexpr ChordDef kDistortionChords[] = {
    {43, 43, {43, 48, 54, 58}, 4, 79},  // G + tritone: G2 C3 F#3 Bb3, colour G5
    {42, 42, {42, 49, 55, 60}, 4, 78},  // F#:          F#2 C#3 G3 C4, colour F#5
    {43, 43, {43, 50, 53, 58}, 4, 77},  // Gm7:         G2 D3 F3 Bb3, colour F5
    {41, 41, {41, 48, 53, 56}, 4, 80},  // F + b9:      F2 C3 F3 G#3, colour G#5
};
// --- Sector 05, tidal belt: the great ebb, C with open fifths ----------------
constexpr ChordDef kTideChords[] = {
    {48, 36, {48, 55, 62, 67}, 4, 74},      // C5:       C3 G3 D4 G4, drone C2, colour D5
    {44, 32, {44, 51, 55, 60}, 4, 79},      // Abmaj7:   Ab2 Eb3 G3 C4, drone Ab1, colour G5
    {39, 39, {39, 46, 51, 55, 58}, 5, 70},  // Eb(add9): Eb2 Bb2 Eb3 G3 Bb3, drone Eb2, colour Bb4
    {46, 34, {46, 53, 58, 60}, 4, 74},      // Bb(sus2): Bb2 F3 Bb3 C4, drone Bb1, colour D5
};
// --- Sector 06, bioluminescent reef: a whole living world, F major -----------
constexpr ChordDef kReefChords[] = {
    {41, 41, {41, 48, 57, 64, 67}, 5, 81},  // Fmaj9:   F2 C3 A3 E4 G4, drone F2, colour A5
    {38, 38, {45, 53, 60, 64}, 4, 77},      // Dm9:     A2 F3 C4 E4, drone D2, colour F5
    {46, 34, {46, 53, 57, 62}, 4, 81},      // Bbmaj7:  Bb2 F3 A3 D4, drone Bb1, colour A5
    {48, 36, {48, 55, 59, 62}, 4, 84},      // C(add9): C3 G3 B3 D4, drone C2, colour C6
};
// --- Sector 07, heart of the anomaly: tritium is the blood of the planet, Bbm
constexpr ChordDef kAnomalyChords[] = {
    {46, 34, {46, 53, 58, 62, 65}, 5, 82},  // Bbm9:    Bb2 F3 Bb3 D4 F4, drone Bb1, colour Bb5
    {37, 37, {44, 49, 53, 56, 60}, 5, 73},  // Dbmaj7:  Ab2 Db3 F3 Ab3 C4, drone Db2, colour Db5
    {42, 30, {42, 49, 54, 58}, 4, 78},      // Gbmaj7:  F#2 C#3 F#3 Bb3, drone Gb1, colour F#5
    {44, 32, {44, 51, 56, 60}, 4, 80},      // Abmaj7:  Ab2 Eb3 Ab3 C4, drone Ab1, colour Ab5
};
// --- Sector 08, the last ark: the sleeper in the abyss, Eb minor -------------
constexpr ChordDef kArkChords[] = {
    {39, 27, {39, 46, 51, 55, 58}, 5, 65},  // Ebm:      Eb2 Bb2 Eb3 Gb3 Bb3, drone Eb1, colour F4
    {47, 35, {47, 51, 54, 58}, 4, 70},      // Cbmaj7:   B2 Eb3 F#3 Bb3, drone B1, colour Bb4
    {44, 32, {44, 51, 56, 60}, 4, 75},      // Abm:      Ab2 Eb3 Ab3 C4, drone Ab1, colour Eb5
    {46, 34, {46, 53, 58, 63}, 4, 70},      // Bb7sus4:  Bb2 F3 Bb3 Eb4, drone Bb1, colour Bb4
};
// --- Sector 09, core of Triton: the quiet end, Ab suspended ------------------
constexpr ChordDef kCoreChords[] = {
    {44, 32, {44, 51, 56, 58}, 4, 75},       // Absus2:   Ab2 Eb3 Ab3 Bb3, drone Ab1, colour Eb5
    {41, 29, {41, 48, 56, 60, 67}, 5, 79},   // Fm(add9): F2 C3 Ab3 C4 G4, drone F1, colour G5
    {37, 37, {37, 44, 49, 56, 60}, 5, 72},   // Dbmaj7:   Db2 Ab2 Db3 Ab3 C4, drone Db2, colour C5
    {39, 27, {39, 46, 51, 56, 58}, 5, 75},   // Ebsus4:   Eb2 Bb2 Eb3 Ab3 Bb3, drone Eb1, colour Eb5
};
// --- Contract "Лавовые рифы": the lava at your back, D phrygian --------------
constexpr ChordDef kLavaChords[] = {
    {38, 38, {38, 45, 50, 53}, 4, 74},       // Dm:      D2 A2 D3 F3, drone D2, colour D5
    {39, 39, {39, 46, 51, 55, 58}, 5, 75},   // Ebmaj7:  Eb2 Bb2 Eb3 G3 Bb3, drone Eb2, colour Eb5
    {36, 36, {36, 43, 48, 53, 58}, 5, 72},   // Cm7:     C2 G2 C3 F3 Bb3, drone C2, colour C5
    {33, 33, {45, 52, 57, 60}, 4, 69},       // A7sus4:  A2 E3 A3 C4, drone A1, colour A4
};
// --- Contract "Защита Ядра": the siege, G minor ------------------------------
constexpr ChordDef kDefenseChords[] = {
    {43, 31, {43, 50, 53, 58, 62}, 5, 74},   // Gm9:     G2 D3 F3 Bb3 D4, drone G1, colour D5
    {39, 39, {39, 46, 51, 55, 58}, 5, 74},   // Ebmaj7:  Eb2 Bb2 Eb3 G3 Bb3, drone Eb2, colour D5
    {36, 36, {36, 43, 46, 51, 55}, 5, 72},   // Cm7:     C2 G2 Bb2 Eb3 G3, drone C2, colour C5
    {38, 38, {38, 45, 50, 54, 57}, 5, 74},   // D7sus4:  D2 A2 D3 F#3 A3, drone D2, colour D5
};

TrackDef makeMenu() {
    TrackDef d;
    d.name = "menu";
    d.tonic = 38;
    d.chords = kMenuChords;
    d.chordCount = 4;
    d.chordSeconds = 20.0f;
    d.intro = INTRO_SURFACE;
    d.rumble = 0.55f;
    d.echoSeconds = 0.62f;
    d.echoFeedback = 0.42f;
    d.drone = {.gain = 1.0f, .fifth = 0.3f, .attack = 2.4f, .release = 5.0f, .bright = 0.35f};
    d.pad = {.gain = 0.9f, .attack = 6.0f, .release = 8.0f, .cutoff = 1500.0f, .detune = 8.0f, .top = 0.22f};
    d.choir = {.gain = 0.5f, .from = 1};
    // A glass piano that returns every two chords: lonely, never in a hurry.
    d.lead = {.gain = 0.085f, .phrase = &kMelMenu, .answer = &kMelMenuAnswer, .period = 40.0f, .step = 2.2f,
              .gate = 1.8f, .base = 24, .sound = L_GLASS};
    d.ping = {.gain = 0.14f, .midi = 86, .interval = 15.0f, .echo = 0.55f};  // D6: the station calls into the dark
    d.drip = {.gain = 0.05f, .interval = 11.0f, .low = 81, .high = 98};
    d.swell = {.gain = 0.2f, .interval = 27.0f, .seconds = 12.0f, .cutoff = 650.0f};
    d.wind = {.gain = 0.5f, .low = 220.0f, .high = 900.0f};
    return d;
}

TrackDef makeStation() {
    TrackDef d;
    d.name = "station";
    d.tonic = 33;
    d.chords = kStationChords;
    d.chordCount = 4;
    d.chordSeconds = 18.0f;
    d.intro = INTRO_DOCK;
    d.rumble = 0.35f;
    d.echoSeconds = 0.34f;
    d.echoFeedback = 0.3f;
    d.drone = {.gain = 1.0f, .fifth = 0.25f, .attack = 1.6f, .release = 4.0f, .bright = 0.6f};
    d.pad = {.gain = 0.8f, .attack = 5.0f, .release = 6.0f, .cutoff = 1100.0f, .detune = 6.0f, .morph = 0.5f, .top = 0.12f};
    d.choir = {.gain = 0.22f, .from = 2};
    // The ship's own quiet voice over the hum.
    d.lead = {.gain = 0.07f, .phrase = &kMelStation, .answer = &kMelStationAnswer, .period = 36.0f, .step = 2.0f,
              .gate = 1.6f, .base = 36, .sound = L_CHOIR};
    d.ping = {.gain = 0.07f, .midi = 81, .interval = 26.0f, .decay = 3.2f, .echo = 0.4f};  // a sonar far outside the hull
    d.drip = {.gain = 0.045f, .interval = 7.0f, .low = 84, .high = 96, .beep = true};
    d.creak = {.gain = 9.0f, .interval = 15.0f, .flavor = C_HULL};
    d.pulse = {.gain = 0.2f, .bpm = 56.0f, .low = 62.0f, .high = 96.0f, .decay = 0.22f, .pattern = 0x0101};  // the air circulators
    d.wind = {.gain = 0.25f, .low = 150.0f, .high = 600.0f};
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 31, .cutoff = 3200.0f};
    return d;
}

TrackDef makeBiosphere() {
    TrackDef d;
    d.name = "biosphere";
    d.tonic = 40;
    d.chords = kBiosphereChords;
    d.chordCount = 4;
    d.chordSeconds = 20.0f;
    d.rumble = 0.6f;
    d.echoSeconds = 0.52f;
    d.echoFeedback = 0.42f;
    d.drone = {.gain = 1.0f, .fifth = 0.3f, .attack = 3.0f, .release = 4.5f, .bright = 0.45f};
    d.pad = {.gain = 0.85f, .attack = 6.0f, .release = 8.0f, .cutoff = 1600.0f, .detune = 7.0f, .top = 0.16f};
    d.choir = {.gain = 0.35f, .from = 2};
    // A pan flute over the ruins: the first thing down here that answers the sonar.
    d.lead = {.gain = 0.09f, .phrase = &kMelBiosphere, .answer = &kMelBiosphereAnswer, .period = 40.0f, .step = 1.5f,
              .gate = 1.2f, .base = 24, .sound = L_FLUTE};
    d.ping = {.gain = 0.12f, .midi = 88, .interval = 16.0f, .echo = 0.5f};  // E6
    d.drip = {.gain = 0.07f, .interval = 5.0f, .low = 76, .high = 95};
    d.bell = {.gain = 0.05f, .interval = 17.0f, .low = 88, .high = 100};
    d.swell = {.gain = 0.16f, .interval = 31.0f, .seconds = 11.0f, .cutoff = 600.0f};
    d.pulse = {.gain = 0.22f, .bpm = 72.0f, .low = 55.0f, .high = 120.0f, .decay = 0.5f, .pattern = 0x0041};  // a distant drum
    d.wind = {.gain = 0.8f, .low = 300.0f, .high = 1600.0f};
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 30};
    d.heart = {.gain = 0.5f, .hz = 66.0f};
    return d;
}

TrackDef makeGeothermal() {
    TrackDef d;
    d.name = "geothermal";
    d.tonic = 33;
    d.chords = kGeothermalChords;
    d.chordCount = 4;
    d.chordSeconds = 20.0f;
    d.rumble = 0.9f;
    d.echoSeconds = 0.46f;
    d.echoFeedback = 0.38f;
    d.drone = {.gain = 1.1f, .fifth = 0.35f, .attack = 3.0f, .release = 4.0f, .bright = 0.7f};
    d.pad = {.gain = 0.95f, .attack = 5.5f, .release = 7.0f, .cutoff = 2200.0f, .cutoffEnv = 300.0f,
             .detune = 6.0f, .bright = 1.6f, .morph = 0.6f, .top = 0.14f};
    d.choir = {.gain = 0.3f, .from = 1};
    d.lead = {.gain = 0.08f, .phrase = &kMelGeothermal, .period = 40.0f, .step = 2.4f, .gate = 2.0f, .base = 24,
              .sound = L_BRASS};  // a low horn, far off
    d.ping = {.gain = 0.11f, .midi = 81, .interval = 17.0f, .echo = 0.45f};  // A5
    d.drip = {.gain = 0.075f, .interval = 2.4f, .low = 69, .high = 88};
    d.boom = {.gain = 0.32f, .interval = 15.0f, .hz = 46.0f};
    d.creak = {.gain = 3.5f, .interval = 23.0f, .flavor = C_STONE};
    d.pulse = {.bpm = 60.0f, .bassLine = kDunGeothermal, .bassGain = 0.3f, .bassDecay = 0.7f};  // the planet turns over
    d.wind = {.gain = 0.3f, .low = 120.0f, .high = 500.0f};
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 30};
    d.heart = {.gain = 0.5f, .hz = 64.0f};
    return d;
}

TrackDef makeRuins() {
    TrackDef d;
    d.name = "ruins";
    d.tonic = 38;
    d.chords = kRuinsChords;
    d.chordCount = 4;
    d.chordSeconds = 22.0f;
    d.tensionBase = 0.1f;
    d.rumble = 0.6f;
    d.echoSeconds = 0.58f;
    d.echoFeedback = 0.46f;
    d.drone = {.gain = 1.05f, .fifth = 0.25f, .attack = 3.0f, .release = 4.5f, .bright = 0.5f};
    d.pad = {.gain = 0.85f, .attack = 6.0f, .release = 8.0f, .cutoff = 1300.0f, .detune = 9.0f, .top = 0.1f};
    d.choir = {.gain = 0.7f, .attack = 7.0f, .low = 50, .high = 65, .from = 0, .always = true};  // the walls remember voices
    d.lead = {.gain = 0.075f, .phrase = &kMelRuins, .answer = &kMelRuinsAnswer, .period = 44.0f, .step = 2.6f,
              .gate = 2.2f, .base = 36, .sound = L_CHOIR};  // a ghost singing in the halls
    d.ping = {.gain = 0.13f, .midi = 86, .interval = 19.0f, .decay = 2.8f, .echo = 0.55f};  // D6
    d.bell = {.gain = 0.07f, .interval = 9.0f, .low = 86, .high = 98, .metal = true};
    d.creak = {.gain = 5.0f, .interval = 11.0f, .flavor = C_STONE};
    d.pulse = {.gain = 0.2f, .bpm = 50.0f, .low = 48.0f, .high = 90.0f, .decay = 0.7f, .pattern = 0x0001};  // one far hit
    d.wind = {.gain = 0.5f, .low = 200.0f, .high = 1000.0f};
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 31};
    d.heart = {.gain = 0.5f, .hz = 62.0f};
    return d;
}

TrackDef makeDistortions() {
    TrackDef d;
    d.name = "distortions";
    d.tonic = 43;
    d.chords = kDistortionChords;
    d.chordCount = 4;
    d.chordSeconds = 18.0f;
    d.tensionBase = 0.2f;
    d.rumble = 0.7f;
    d.echoSeconds = 0.43f;
    d.echoFeedback = 0.5f;
    d.drone = {.gain = 1.05f, .fifth = 0.5f, .attack = 3.0f, .release = 4.0f, .bright = 0.6f};
    d.pad = {.gain = 0.85f, .attack = 6.0f, .release = 7.0f, .cutoff = 1500.0f, .cutoffLfo = 700.0f,
             .detune = 16.0f, .bright = 1.3f, .morph = 1.4f, .morphRate = 0.06f, .drift = 0.0045f, .top = 0.14f};
    d.choir = {.gain = 0.4f, .low = 50, .high = 64, .from = 1};
    d.lead = {.gain = 0.075f, .phrase = &kMelWail, .answer = &kMelWailAnswer, .period = 36.0f, .step = 2.2f,
              .gate = 1.8f, .base = 24, .sound = L_WHALE};  // a call that bends wrong
    d.ping = {.gain = 0.12f, .midi = 91, .interval = 21.0f, .echo = 0.55f, .detune = 28.0f};  // G6, doubled a quarter-tone away
    d.creak = {.gain = 3.0f, .interval = 7.0f, .flavor = C_CRYSTAL};
    d.swell = {.gain = 0.2f, .interval = 14.0f, .seconds = 8.0f, .cutoff = 1400.0f};
    d.wind = {.gain = 0.5f, .low = 500.0f, .high = 2400.0f};  // an uneasy hiss
    d.dread = {.gain = 1.1f, .low = 36, .high = 37, .third = 42};  // minor second and tritone
    d.heart = {.gain = 0.5f, .hz = 64.0f};
    return d;
}

TrackDef makeTides() {
    TrackDef d;
    d.name = "tides";
    d.tonic = 36;
    d.chords = kTideChords;
    d.chordCount = 4;
    d.chordSeconds = 24.0f;
    d.rumble = 0.8f;
    d.echoSeconds = 0.6f;
    d.echoFeedback = 0.4f;
    d.drone = {.gain = 1.1f, .fifth = 0.45f, .attack = 4.0f, .release = 5.0f, .bright = 0.4f};
    d.pad = {.gain = 0.95f, .attack = 7.0f, .release = 9.0f, .cutoff = 900.0f, .detune = 9.0f, .top = 0.14f};  // muffled
    d.choir = {.gain = 0.5f, .low = 50, .high = 67, .from = 1};
    d.lead = {.gain = 0.11f, .phrase = &kMelWhale, .answer = &kMelWhaleAnswer, .period = 48.0f, .step = 2.6f,
              .gate = 2.2f, .base = 24, .sound = L_WHALE};  // the necrotic whale answers the sonar
    d.ping = {.gain = 0.11f, .midi = 84, .interval = 15.0f, .echo = 0.5f};  // C6
    d.drip = {.gain = 0.06f, .interval = 6.0f, .low = 69, .high = 88};
    d.swell = {.gain = 0.34f, .interval = 20.0f, .seconds = 15.0f, .cutoff = 900.0f};  // the tide itself
    d.wind = {.gain = 0.6f, .low = 180.0f, .high = 800.0f};
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 30};
    d.heart = {.gain = 0.5f, .hz = 60.0f};
    return d;
}

TrackDef makeReef() {
    TrackDef d;
    d.name = "reef";
    d.tonic = 41;
    d.chords = kReefChords;
    d.chordCount = 4;
    d.chordSeconds = 18.0f;
    d.rumble = 0.4f;
    d.echoSeconds = 0.39f;  // a dotted eighth at 76 BPM
    d.echoFeedback = 0.42f;
    d.drone = {.gain = 0.85f, .fifth = 0.3f, .attack = 3.0f, .release = 4.0f, .bright = 0.5f};
    d.pad = {.gain = 0.95f, .attack = 5.5f, .release = 7.0f, .cutoff = 2400.0f, .cutoffEnv = 300.0f,
             .detune = 6.0f, .bright = 1.7f, .morph = 0.6f, .top = 0.16f};
    d.choir = {.gain = 0.45f, .low = 53, .high = 69, .from = 0};
    // Glass notes over a shimmering figure: the one place down here that is simply beautiful.
    d.lead = {.gain = 0.08f, .phrase = &kMelReef, .answer = &kMelReefAnswer, .period = 36.0f, .step = 1.4f,
              .gate = 1.2f, .base = 24, .sound = L_GLASS};
    d.arp = {.gain = 0.05f, .bpm = 84.0f, .decay = 0.5f, .wobble = 0.004f, .pattern = 0x9249, .octave = 24,
             .cycle = kCycleNinth, .glass = true};
    d.ping = {.gain = 0.1f, .midi = 89, .interval = 23.0f, .echo = 0.45f};  // F6
    d.bell = {.gain = 0.05f, .interval = 13.0f, .low = 89, .high = 101};
    d.drip = {.gain = 0.05f, .interval = 9.0f, .low = 81, .high = 98};
    d.swell = {.gain = 0.12f, .interval = 33.0f, .seconds = 10.0f, .cutoff = 900.0f};
    d.wind = {.gain = 0.7f, .low = 400.0f, .high = 2400.0f};  // icy air
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 30};
    d.heart = {.gain = 0.5f, .hz = 66.0f};
    return d;
}

TrackDef makeAnomaly() {
    TrackDef d;
    d.name = "anomaly";
    d.tonic = 34;
    d.chords = kAnomalyChords;
    d.chordCount = 4;
    d.chordSeconds = 18.0f;
    d.tensionBase = 0.3f;
    d.rumble = 1.0f;
    d.echoSeconds = 0.5f;
    d.echoFeedback = 0.44f;
    d.drone = {.gain = 1.15f, .fifth = 0.4f, .attack = 3.0f, .release = 4.0f, .bright = 0.6f};
    d.pad = {.gain = 0.85f, .attack = 6.0f, .release = 7.0f, .cutoff = 1100.0f, .detune = 8.0f, .top = 0.12f};
    d.choir = {.gain = 0.4f, .low = 50, .high = 65, .from = 1};
    d.lead = {.gain = 0.08f, .phrase = &kMelAnomaly, .answer = &kMelAnomalyAnswer, .period = 36.0f, .step = 2.4f,
              .gate = 2.0f, .base = 36, .sound = L_FLUTE};
    d.pulse = {.bpm = 66.0f, .bassLine = kDunAnomaly, .bassGain = 0.32f, .bassDecay = 0.8f};  // the blood of the planet
    d.bell = {.gain = 0.065f, .interval = 7.0f, .low = 86, .high = 98};  // tritium rings
    d.ping = {.gain = 0.12f, .midi = 80, .interval = 16.0f, .echo = 0.5f};  // Ab5
    d.boom = {.gain = 0.26f, .interval = 21.0f, .hz = 42.0f};
    d.creak = {.gain = 2.0f, .interval = 19.0f, .flavor = C_CRYSTAL};
    d.wind = {.gain = 0.4f, .low = 150.0f, .high = 700.0f};
    d.dread = {.gain = 1.1f, .low = 36, .high = 37, .third = 31};
    d.heart = {.gain = 0.55f, .hz = 60.0f};
    return d;
}

TrackDef makeArk() {
    TrackDef d;
    d.name = "ark";
    d.tonic = 39;
    d.chords = kArkChords;
    d.chordCount = 4;
    d.chordSeconds = 26.0f;
    d.tensionBase = 0.35f;
    d.rumble = 1.1f;
    d.echoSeconds = 0.68f;
    d.echoFeedback = 0.4f;
    d.drone = {.gain = 1.2f, .fifth = 0.4f, .attack = 4.0f, .release = 5.0f, .bright = 0.4f};
    d.pad = {.gain = 0.95f, .attack = 9.0f, .release = 10.0f, .cutoff = 900.0f, .detune = 8.0f, .top = 0.1f};
    d.choir = {.gain = 0.75f, .attack = 8.0f, .low = 46, .high = 62, .from = 0, .always = true};
    // Hardly a melody at all: one far-off tone, like a light in a flooded corridor.
    d.lead = {.gain = 0.05f, .phrase = &kMelGhost, .period = 52.0f, .step = 4.0f, .gate = 3.5f, .base = 48,
              .sound = L_FLUTE};
    d.ping = {.gain = 0.11f, .midi = 87, .interval = 27.0f, .decay = 3.6f, .echo = 0.5f};  // Eb6, far away
    d.swell = {.gain = 0.3f, .interval = 19.0f, .seconds = 16.0f, .cutoff = 500.0f};  // slow breathing
    d.creak = {.gain = 7.0f, .interval = 13.0f, .flavor = C_HULL};  // the derelict groans
    d.bell = {.gain = 0.08f, .interval = 19.0f, .low = 62, .high = 74, .metal = true};  // something lets go
    d.boom = {.gain = 0.22f, .interval = 27.0f, .hz = 40.0f};
    d.wind = {.gain = 0.5f, .low = 120.0f, .high = 600.0f};
    d.dread = {.gain = 1.2f, .low = 36, .high = 37, .third = 31};
    d.heart = {.gain = 0.5f, .hz = 58.0f};
    return d;
}

TrackDef makeCore() {
    TrackDef d;
    d.name = "core";
    d.tonic = 32;
    d.chords = kCoreChords;
    d.chordCount = 4;
    d.chordSeconds = 26.0f;
    d.tensionBase = 0.15f;
    d.rumble = 0.7f;
    d.echoSeconds = 0.7f;
    d.echoFeedback = 0.4f;
    d.drone = {.gain = 1.0f, .fifth = 0.3f, .attack = 3.5f, .release = 5.0f, .bright = 0.3f};
    d.pad = {.gain = 0.8f, .attack = 7.0f, .release = 9.0f, .cutoff = 1200.0f, .detune = 5.0f, .morph = 0.5f, .top = 0.2f};
    d.choir = {.gain = 0.8f, .attack = 8.0f, .low = 51, .high = 68, .from = 0, .always = true};  // the Choir, whole
    d.lead = {.gain = 0.08f, .phrase = &kMelCore, .answer = &kMelCoreAnswer, .period = 52.0f, .step = 2.8f,
              .gate = 2.4f, .base = 36, .sound = L_CHOIR};
    d.ping = {.gain = 0.12f, .midi = 80, .interval = 25.0f, .decay = 3.6f, .echo = 0.55f};  // Ab5
    d.bell = {.gain = 0.05f, .interval = 27.0f, .low = 87, .high = 99};
    d.swell = {.gain = 0.18f, .interval = 30.0f, .seconds = 13.0f, .cutoff = 600.0f};
    d.pulse = {.gain = 0.18f, .bpm = 30.0f, .low = 42.0f, .high = 70.0f, .decay = 0.9f, .pattern = 0x0001};  // very slow
    d.wind = {.gain = 0.4f, .low = 250.0f, .high = 1100.0f};
    d.dread = {.gain = 1.0f, .low = 36, .high = 37, .third = 30};
    d.heart = {.gain = 0.5f, .hz = 56.0f};
    return d;
}

TrackDef makeLavaReefs() {
    TrackDef d;
    d.name = "lava";
    d.tonic = 38;
    d.chords = kLavaChords;
    d.chordCount = 4;
    d.chordSeconds = 12.0f;
    d.tensionBase = 0.35f;
    d.rumble = 1.1f;
    d.echoSeconds = 0.36f;
    d.echoFeedback = 0.42f;
    d.drone = {.gain = 1.1f, .fifth = 0.4f, .attack = 2.0f, .release = 3.5f, .bright = 0.6f};
    d.pad = {.gain = 0.9f, .attack = 4.0f, .release = 5.0f, .cutoff = 1500.0f, .cutoffEnv = 400.0f,
             .detune = 8.0f, .bright = 1.4f, .morph = 0.6f, .top = 0.12f};
    // The running ostinato of the old red-soil swamps, under a tread of drums.
    d.pulse = {.gain = 0.24f, .bpm = 104.0f, .low = 50.0f, .high = 84.0f, .decay = 0.26f, .pattern = 0x9249,
               .bassLine = kRiffLava, .bassGain = 0.27f, .bassDecay = 0.4f};
    d.lead = {.gain = 0.07f, .phrase = &kMelLava, .period = 24.0f, .step = 1.2f, .gate = 1.0f, .base = 24,
              .sound = L_BRASS};
    d.drip = {.gain = 0.07f, .interval = 1.9f, .low = 69, .high = 88};
    d.boom = {.gain = 0.28f, .interval = 9.0f, .hz = 44.0f};
    d.ping = {.gain = 0.13f, .midi = 86, .interval = 11.0f, .echo = 0.4f};  // D6, quick calls
    d.creak = {.gain = 2.5f, .interval = 13.0f, .flavor = C_STONE};
    d.wind = {.gain = 0.6f, .low = 200.0f, .high = 1400.0f};
    d.dread = {.gain = 1.1f, .low = 36, .high = 37, .third = 31};
    d.heart = {.gain = 0.55f, .hz = 66.0f};
    return d;
}

TrackDef makeCoreDefense() {
    TrackDef d;
    d.name = "defense";
    d.tonic = 31;
    d.chords = kDefenseChords;
    d.chordCount = 4;
    d.chordSeconds = 14.0f;
    d.tensionBase = 0.3f;
    d.rumble = 0.7f;
    d.echoSeconds = 0.34f;
    d.echoFeedback = 0.4f;
    d.drone = {.gain = 1.05f, .fifth = 0.35f, .attack = 2.5f, .release = 4.0f, .bright = 0.55f};
    d.pad = {.gain = 0.8f, .attack = 5.0f, .release = 6.0f, .cutoff = 1400.0f, .detune = 7.0f, .top = 0.12f};
    // The drums of the perimeter and a bass that walks the walls.
    d.pulse = {.gain = 0.3f, .bpm = 88.0f, .low = 48.0f, .high = 80.0f, .decay = 0.3f, .pattern = 0x8809,
               .bassLine = kRiffDefense, .bassGain = 0.25f, .bassDecay = 0.35f};
    d.lead = {.gain = 0.06f, .phrase = &kMelAlert, .period = 28.0f, .step = 0.8f, .gate = 0.6f, .base = 24,
              .sound = L_GLASS};  // the alert
    d.arp = {.gain = 0.04f, .bpm = 88.0f, .decay = 0.3f, .pattern = 0x1111, .octave = 24, .cycle = kCycleRoot,
             .glass = false};  // the machinery counting
    d.ping = {.gain = 0.14f, .midi = 91, .interval = 9.0f, .decay = 1.6f, .echo = 0.45f};  // G6: active sonar
    d.creak = {.gain = 4.5f, .interval = 13.0f, .flavor = C_HULL};
    d.wind = {.gain = 0.3f, .low = 150.0f, .high = 700.0f};
    d.dread = {.gain = 1.1f, .low = 36, .high = 37, .third = 31};
    d.heart = {.gain = 0.55f, .hz = 66.0f};
    return d;
}

// --- Event «Абиссаль»: the dead plain, E flat minor buried under silt ---------
constexpr ChordDef kAbyssalChords[] = {
    {39, 27, {39, 46, 51, 58}, 4, 75},       // Ebm:     Eb2 Bb2 Eb3 Bb3, drone Eb1, colour Eb5
    {34, 34, {34, 41, 46, 53, 58}, 5, 72},   // Bbm7:    Bb1 F2 Bb2 F3 Bb3, drone Bb1, colour Bb4
    {37, 25, {37, 44, 49, 56}, 4, 73},       // Csus2:   C2 G2 C3 G3, drone C1, colour C5
    {39, 27, {51, 54, 58, 63}, 4, 75},       // Ebm(add9): Eb3 Gb3 Bb3 Db4, drone Eb1, colour Eb5
};

constexpr Phrase kMelAbyssalWail = {{0, kRest, kRest, kRest, 6, kRest, kRest, kRest}, 8};  // Eb ... A (tritone)
constexpr int8_t kRiffAbyssal[16] = {0, -1, -1, -1, -1, -1, 1, -1, 0, -1, -1, -1, -1, -1, -1, -1};

TrackDef makeAbyssal() {
    TrackDef d;
    d.name = "abyssal";
    d.tonic = 39;
    d.chords = kAbyssalChords;
    d.chordCount = 4;
    d.chordSeconds = 18.0f;
    d.tensionBase = 0.42f;
    d.rumble = 1.3f;
    d.echoSeconds = 0.4f;
    d.echoFeedback = 0.5f;
    d.drone = {.gain = 1.2f, .fifth = 0.3f, .attack = 3.5f, .release = 6.0f, .bright = 0.4f};
    d.pad = {.gain = 0.75f, .attack = 6.0f, .release = 8.0f, .cutoff = 1150.0f, .cutoffEnv = 260.0f,
             .detune = 9.0f, .bright = 1.0f, .morph = 0.7f, .top = 0.08f};
    // No tread: the plain is empty. Only the buried maw knocks once in a while.
    d.pulse = {.gain = 0.14f, .bpm = 46.0f, .low = 42.0f, .high = 70.0f, .decay = 0.42f, .pattern = 0x8000,
               .bassLine = kRiffAbyssal, .bassGain = 0.22f, .bassDecay = 0.6f};
    d.lead = {.gain = 0.065f, .phrase = &kMelAbyssalWail, .period = 30.0f, .step = 1.6f, .gate = 0.8f, .base = 24,
              .sound = L_WHALE};
    d.drip = {.gain = 0.05f, .interval = 2.6f, .low = 64, .high = 84};
    d.boom = {.gain = 0.34f, .interval = 11.0f, .hz = 38.0f};
    d.ping = {.gain = 0.1f, .midi = 97, .interval = 13.0f, .decay = 2.2f, .echo = 0.55f};  // C#7: sonar
    d.creak = {.gain = 5.0f, .interval = 15.0f, .flavor = C_STONE};
    d.wind = {.gain = 0.45f, .low = 120.0f, .high = 900.0f};
    d.dread = {.gain = 1.25f, .low = 27, .high = 28, .third = 33};
    d.heart = {.gain = 0.6f, .hz = 58.0f};
    return d;
}

const TrackDef& trackDef(int index) {
    static const std::array<TrackDef, kTrackCount> kDefs{
        makeMenu(),        makeStation(),   makeBiosphere(), makeGeothermal(), makeRuins(),
        makeDistortions(), makeTides(),     makeReef(),      makeAnomaly(),    makeArk(),
        makeCore(),        makeLavaReefs(), makeCoreDefense(), makeAbyssal()};
    return kDefs[static_cast<size_t>(index)];
}

// ---------------------------------------------------------------------------
// Track scheduler and renderer
// ---------------------------------------------------------------------------

enum Gen : int { GN_PING = 0, GN_DRIP, GN_BELL, GN_CREAK, GN_SWELL, GN_BOOM, GN_COUNT };

// Additive bell presets: inharmonic ratios, amplitudes and decay times of the partials.
struct Partials {
    float ratio[kBellPartials];
    float amp[kBellPartials];
    float tau[kBellPartials];
};
constexpr Partials kMetal = {{1.0f, 2.76f, 5.40f, 8.93f}, {1.0f, 0.50f, 0.25f, 0.12f}, {3.2f, 1.9f, 1.0f, 0.55f}};
constexpr Partials kTritium = {{1.0f, 2.0f, 3.01f, 4.16f}, {1.0f, 0.42f, 0.20f, 0.10f}, {3.6f, 2.2f, 1.3f, 0.8f}};
constexpr Partials kGlass = {{1.0f, 2.0f, 3.01f, 4.16f}, {1.0f, 0.40f, 0.18f, 0.08f}, {2.0f, 1.1f, 0.6f, 0.35f}};
constexpr Partials kPluck = {{1.0f, 2.0f, 3.0f, 4.2f}, {1.0f, 0.35f, 0.12f, 0.05f}, {1.0f, 0.5f, 0.3f, 0.18f}};

struct TrackRuntime {
    const TrackDef* def = nullptr;
    const Tables* tab = nullptr;
    bool active = false;
    bool abyss = false;
    bool introDone = false;
    double time = 0.0;
    float tension = 0.0f;  // dread of the moment: the danger reported plus the dread of the place
    float alarm = 0.0f;   // the danger reported alone; it alone drives the heartbeat
    Rng rng;
    int chordIdx = 0;
    int cycle = 0;  // completed passes through the progression
    double nextChordTime = 0.0;
    double next[GN_COUNT] = {};
    double nextPulse = 0.0, nextHeart = 0.5, nextLead = 0.0, nextArp = 0.5;
    int pulseStep = 0, leadPass = 0, arpStep = 0, arpCycle = 0, swellSide = 0;
    int droneBass = -1;  // the note the running drone holds, -1 = none
    std::vector<Voice> voices;
    Echo echo;
    // Beds: the pressure of the water column and the air or water that moves in it.
    float windHpL = 0.0f, windHpR = 0.0f, windLpL[2]{}, windLpR[2]{};
    float windCoefHp = 0.03f, windCoefLp = 0.15f;
    double windPh = 0.0;
    uint32_t rumbleNoiseL = 0x2545f491u, rumbleNoiseR = 0x9e3779b9u;
    uint32_t windNoiseL = 0x85ebca6bu, windNoiseR = 0xc2b2ae35u;
    float rumbleBrownL = 0.0f, rumbleBrownR = 0.0f, rumbleShapedL = 0.0f, rumbleShapedR = 0.0f;
    double rumblePh = 0.0;

    void configure(const TrackDef* d, const Tables& tables) {
        def = d;
        tab = &tables;
        echo.configure(d->echoSeconds);
        // One-pole cut-offs of the wind bed.
        windCoefHp = static_cast<float>(1.0 - std::exp(-2.0 * kPi * d->wind.low / kSampleRate));
        windCoefLp = static_cast<float>(1.0 - std::exp(-2.0 * kPi * d->wind.high / kSampleRate));
        voices.reserve(kMaxVoices);
        reset();
    }

    void reset() {
        static uint32_t starts = 0;
        time = 0.0;
        tension = 0.0f;
        alarm = 0.0f;
        chordIdx = 0;
        cycle = 0;
        nextChordTime = 0.0;
        nextPulse = 0.0;
        nextHeart = 0.5;
        nextArp = 0.5;
        pulseStep = leadPass = arpStep = arpCycle = swellSide = 0;
        droneBass = -1;
        // The melody first arrives after a chord; the other events are staggered
        // so the layers do not all begin at once.
        nextLead = def->chordSeconds;
        next[GN_PING] = 5.0;
        next[GN_DRIP] = 2.5;
        next[GN_BELL] = 8.0;
        next[GN_CREAK] = 7.0;
        next[GN_SWELL] = 1.0;
        next[GN_BOOM] = 5.0;
        voices.clear();
        echo.clear();
        windHpL = windHpR = windLpL[0] = windLpL[1] = windLpR[0] = windLpR[1] = 0.0f;
        windPh = 0.0;
        rumbleBrownL = rumbleBrownR = rumbleShapedL = rumbleShapedR = 0.0f;
        rumblePh = 0.0;
        introDone = false;
        active = false;
        rng.state = 0x51ed270bu ^ (++starts * 0x9e3779b9u);
    }

    // --- voice helpers -----------------------------------------------------

    Voice& addVoice(VoiceType type, double start, double dur, float gain, float pan, float rev, float dly,
                    VoiceGroup group = G_MAIN) {
        Voice v;
        v.type = type;
        v.group = group;
        v.start = start;
        v.dur = dur;
        const float ang = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * 0.7853981634f;
        v.gl = std::cos(ang) * gain;
        v.gr = std::sin(ang) * gain;
        v.sendReverb = rev;
        v.sendDelay = dly;
        v.noise = rng.next() | 1u;
        if (voices.size() >= kMaxVoices) {
            // Out of voices: park the event on a silent stand-in rather than drop the mix.
            static Voice spare;
            spare = Voice{};
            return spare;
        }
        return voices.emplace_back(v);
    }
    void osc(Voice& v, const float* table, int frames, double hz, float morph) {
        v.table = table;
        v.frames = frames;
        v.step = hz / kSampleRate;
        v.stepCur = v.step;
        v.phase = rng.unit();
        v.morph = morph;
    }
    void oscSine(Voice& v, double hz) { osc(v, tab->sine.data(), 1, hz, 0.0f); }
    void env(Voice& v, float attack, float decay, float sustain, float release) {
        v.attack = attack;
        v.decay = decay;
        v.sustain = sustain;
        v.release = release;
        v.invAttack = 1.0f / std::max(1.0e-4f, attack);
        v.invRelease = 1.0f / std::max(1.0e-4f, release);
        v.decCoef = decay > 0.0f ? static_cast<float>(expCoef(decay)) : 1.0f;
        v.dec = 1.0f;
    }
    void filter(Voice& v, float cutoff, float envDepth, float lfoDepth, float res) {
        v.cutoff = std::clamp(cutoff, 30.0f, 6000.0f);
        v.cutoffEnv = envDepth;
        v.cutoffLfo = lfoDepth;
        v.res = res;
    }
    void lfo(Voice& v, float rate, float ampDepth, float pitchDepth, float morphDepth, float cutoffDepth) {
        v.lfoRate = rate;
        v.lfoInc = rate * static_cast<float>(kDt);
        v.lfoPhase = v.lfoPh = rng.unit();
        v.ampDepth = ampDepth;
        v.pitchDepth = pitchDepth;
        v.morphDepth = morphDepth;
        v.cutoffLfo = cutoffDepth;
    }
    void vibrato(Voice& v, float rate, float depth) {
        v.vibRate = rate;
        v.vibInc = rate * static_cast<float>(kDt);
        v.vibPh = rng.unit();
        v.vibDepth = depth;
    }
    void glide(Voice& v, double fromHz, double seconds) {
        v.stepCur = fromHz / kSampleRate;
        v.glideCoef = static_cast<float>(1.0 - expCoef(seconds));
    }

    const ChordDef& chordAt(double t) const {
        const int idx = static_cast<int>(t / def->chordSeconds) % def->chordCount;
        return def->chords[idx];
    }
    // A chord tone shifted by octaves into [low, high].
    int chordToneInRange(const ChordDef& chord, int low, int high) {
        int midi = chord.notes[rng.below(chord.count)];
        while (midi < low) midi += 12;
        while (midi > high) midi -= 12;
        return midi < low ? low : midi;
    }

    // --- sustained layers --------------------------------------------------

    void scheduleChord(const ChordDef& chord, double t, bool first) {
        const TrackDef& d = *def;
        const double dur = d.chordSeconds;
        if (d.drone.gain > 0.0f) {
            // While the bass note stays the same the running drone simply carries on; a fresh
            // one on top of it would beat against it.
            bool held = chord.bass == droneBass;
            if (held) {
                for (Voice& v : voices) {
                    if (v.layer == L_DRONE && v.start < t && v.start + v.dur >= t) v.dur += dur;
                }
            }
            if (!held) {
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, t, dur + d.drone.release, d.drone.gain * kDroneGain,
                                        side == 0 ? -0.4f : 0.4f, 0.15f, 0.0f);
                    v.layer = L_DRONE;
                    osc(v, tab->bass.samples(), tab->bass.frames,
                        midiHz(chord.bass) * centsRatio(side == 0 ? -4.0 : 4.0), d.drone.bright);
                    env(v, first ? 1.4f : d.drone.attack, 0.0f, 1.0f, d.drone.release);
                    lfo(v, 0.043f + 0.011f * static_cast<float>(side), 0.14f, 0.0012f, 0.25f, 0.0f);
                }
                if (d.drone.fifth > 0.0f) {
                    Voice& v = addVoice(V_OSC, t, dur + d.drone.release, d.drone.gain * d.drone.fifth * kDroneGain,
                                        0.0f, 0.2f, 0.0f);
                    v.layer = L_DRONE;
                    osc(v, tab->bass.samples(), tab->bass.frames, midiHz(chord.bass + 7), d.drone.bright);
                    env(v, first ? 1.8f : d.drone.attack, 0.0f, 1.0f, d.drone.release);
                    filter(v, 300.0f, 0.0f, 0.0f, 0.9f);
                    lfo(v, 0.031f, 0.18f, 0.0010f, 0.2f, 0.0f);
                }
            }
            droneBass = chord.bass;
        }
        if (d.pad.gain > 0.0f) {
            static constexpr float kPadWeight[5] = {0.86f, 0.96f, 1.0f, 0.94f, 0.84f};
            const float sweep = d.pad.cutoffLfo >= 0.0f ? d.pad.cutoffLfo : d.pad.cutoff * 0.3f;
            for (int i = 0; i < chord.count; ++i) {
                const float spread = 0.62f - 0.10f * static_cast<float>(i);
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, t, dur + d.pad.release, d.pad.gain * kPadGain * kPadWeight[i],
                                        side == 0 ? -spread : spread, 0.5f, 0.0f);
                    osc(v, tab->pad.samples(), tab->pad.frames,
                        midiHz(chord.notes[i]) * centsRatio(side == 0 ? -d.pad.detune : d.pad.detune), d.pad.bright);
                    env(v, first ? d.pad.attack * 0.5f : d.pad.attack, 0.0f, 1.0f, d.pad.release);
                    filter(v, d.pad.cutoff, d.pad.cutoffEnv, sweep, 0.9f);
                    lfo(v, d.pad.morphRate * (1.0f + 0.17f * static_cast<float>(i) + 0.09f * static_cast<float>(side)),
                        0.10f, d.pad.drift, d.pad.morph, sweep);
                }
            }
            if (d.pad.top > 0.0f && chord.top > 0) {
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, t, dur + 7.0, d.pad.top * kPadGain, side == 0 ? -0.78f : 0.78f,
                                        0.8f, 0.0f);
                    osc(v, tab->pad.samples(), tab->pad.frames, midiHz(chord.top) * centsRatio(side == 0 ? -6.0 : 6.0),
                        0.0f);
                    env(v, first ? 3.0f : 7.0f, 0.0f, 1.0f, 7.0f);
                    filter(v, 2600.0f, 0.0f, 500.0f, 1.0f);
                    lfo(v, 0.09f + 0.03f * static_cast<float>(side), 0.35f, 0.002f, 0.6f, 500.0f);
                }
            }
        }
        if (d.choir.gain > 0.0f && choirSings()) {
            int sung = 0;
            for (int i = 0; i < chord.count && sung < 3; ++i) {
                int midi = chord.notes[i];
                while (midi < d.choir.low) midi += 12;
                while (midi > d.choir.high) midi -= 12;
                if (midi < d.choir.low) continue;
                const WaveTable& wt = tab->choirTable(midi);
                ++sung;
                const float pan = sung == 1 ? -0.7f : (sung == 2 ? 0.7f : 0.0f);
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, t, dur + d.choir.release, d.choir.gain * kChoirGain, pan, 0.9f, 0.0f);
                    osc(v, wt.samples(), wt.frames, midiHz(midi) * centsRatio(side == 0 ? -9.0f : 9.0f),
                        rng.range(0.0f, 3.0f));
                    env(v, first ? 4.0f : d.choir.attack, 0.0f, 1.0f, d.choir.release);
                    filter(v, d.choir.cutoff, 0.0f, d.choir.cutoff * 0.25f, 0.8f);
                    lfo(v, 0.022f + 0.011f * static_cast<float>(i) + 0.007f * static_cast<float>(side), 0.12f,
                        0.0015f, 1.4f, d.choir.cutoff * 0.25f);
                    vibrato(v, 4.6f + 0.5f * static_cast<float>(side) + 0.3f * static_cast<float>(i), 0.0045f);
                }
            }
        }
        if (d.dread.gain > 0.0f && d.dread.low > 0) {
            const int8_t offsets[3] = {d.dread.low, d.dread.high, d.dread.third};
            for (int k = 0; k < 3; ++k) {
                if (offsets[k] <= 0) continue;
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, t, dur + 4.0, d.dread.gain * kDreadGain, 0.7f * static_cast<float>(k - 1),
                                        0.7f, 0.0f, G_TENSION);
                    oscSine(v, midiHz(d.tonic + offsets[k]) * centsRatio(side == 0 ? -7.0 : 7.0));
                    env(v, first ? 5.0f : 8.0f, 0.0f, 1.0f, 4.0f);
                    filter(v, d.dread.cutoff, 0.0f, 0.0f, 1.0f);
                    lfo(v, 0.31f + 0.17f * static_cast<float>(k) + 0.05f * static_cast<float>(side), 0.35f, 0.0035f,
                        0.0f, 0.0f);
                }
            }
        }
    }

    // The choir enters with chord `from` of the progression and rests during
    // the first chords of every third pass, so its arrivals stay noticeable.
    bool choirSings() const {
        if (def->choir.always) return true;
        const int pass = cycle % 3;
        const int enter = pass == 0 ? def->choir.from : (pass == 1 ? 0 : 2);
        return chordIdx >= enter;
    }

    // --- event layers ------------------------------------------------------

    void scheduleThump(double t, float gain, float fromHz, float toHz, float decay, float rev) {
        Voice& v = addVoice(V_OSC, t, decay * 6.0 + 0.05, gain, 0.0f, rev, 0.0f);
        oscSine(v, toHz);
        env(v, 0.004f, decay, 0.0f, decay * 0.5f);
        glide(v, fromHz, 0.03);
    }

    // A short low note: the pulsing figure under a tense place.
    void scheduleBassNote(double t, float gain, int midi, float decay) {
        Voice& v = addVoice(V_OSC, t, decay * 5.0 + 0.1, gain, 0.0f, 0.25f, 0.0f);
        osc(v, tab->bass.samples(), tab->bass.frames, midiHz(midi), 1.0f);
        env(v, 0.006f, decay, 0.0f, decay * 0.4f);
        filter(v, 420.0f, 0.0f, 0.0f, 1.0f);
    }

    void schedulePing(double t, float gain, int midi, float decay, float echoSend) {
        auto hit = [&](double at, int semis, float vel) {
            const PingDef& p = def->ping;
            const double hz = midiHz(midi + semis);
            const int sides = p.detune > 0.0f ? 2 : 1;
            for (int side = 0; side < sides; ++side) {
                const float pan = sides == 1 ? rng.range(-0.3f, 0.3f) : (side == 0 ? -0.3f : 0.3f);
                Voice& v = addVoice(V_OSC, at, decay * 6.5 + 0.05, gain * vel, pan, 0.5f, echoSend);
                oscSine(v, hz * centsRatio(side == 0 ? -p.detune : p.detune));
                env(v, 0.004f, decay, 0.0f, 0.25f);
                glide(v, hz * (1.0 + p.glide), 0.035);  // the "ting": the pitch settles within milliseconds
                vibrato(v, 5.2f + 0.3f * static_cast<float>(side), 0.0035f);
            }
        };
        const float r = rng.unit();
        if (r < 0.58f) {
            hit(t, 0, 1.0f);
        } else if (r < 0.84f) {
            hit(t, 0, 1.0f);
            hit(t + 0.9, 7, 0.6f);
        } else {
            hit(t, 0, 1.0f);
            hit(t + 1.2, 0, 0.75f);
            hit(t + 2.4, -5, 0.5f);
        }
    }

    void scheduleBell(double t, float gain, int midi, float pan, const Partials& set, float dur, float release,
                      float rev, float dly) {
        Voice& v = addVoice(V_BELL, t, dur, gain, pan, rev, dly);
        v.step = midiHz(midi) / kSampleRate;
        env(v, 0.003f, 0.0f, 0.0f, release);
        for (int p = 0; p < kBellPartials; ++p) {
            v.ratio[p] = set.ratio[p];
            v.pPh[p] = rng.unit();
            v.pEnv[p] = set.amp[p];
            v.pCoef[p] = static_cast<float>(expCoef(set.tau[p]));
        }
    }

    // One note of the melody in the chosen voice.
    void scheduleLeadNote(double at, const LeadDef& m, int midi, float vel, double prevHz, float pan) {
        const double hz = midiHz(midi) * centsRatio(rng.range(-2.0, 2.0));
        const float gain = m.gain * kLeadGain * vel;
        switch (m.sound) {
            case L_GLASS:
                scheduleBell(at, gain, midi, pan, kGlass, 6.0f, 1.5f, 0.9f, 0.3f);
                break;
            case L_BRASS:
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, at, m.gate + 1.1, gain * 0.5f, pan + (side == 0 ? -0.3f : 0.3f),
                                        0.75f, 0.2f);
                    // The filter opens with the attack, like breath entering a horn.
                    osc(v, tab->pad.samples(), tab->pad.frames, hz * centsRatio(side == 0 ? -5.0 : 5.0), 2.6f);
                    env(v, 0.22f, 0.0f, 1.0f, 0.9f);
                    filter(v, 700.0f, 1300.0f, 0.0f, 1.4f);
                    vibrato(v, 4.2f + 0.2f * static_cast<float>(side), 0.005f);
                }
                break;
            case L_CHOIR: {
                const WaveTable& wt = tab->choirTable(midi);
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, at, m.gate + 1.6, gain * 0.55f, pan + (side == 0 ? -0.35f : 0.35f),
                                        0.9f, 0.0f);
                    osc(v, wt.samples(), wt.frames, hz * centsRatio(side == 0 ? -8.0f : 8.0f), rng.range(0.0f, 3.0f));
                    env(v, 0.5f, 0.0f, 1.0f, 1.4f);
                    filter(v, 2800.0f, 0.0f, 600.0f, 0.8f);
                    lfo(v, 0.08f, 0.10f, 0.0015f, 1.2f, 600.0f);
                    vibrato(v, 4.6f + 0.4f * static_cast<float>(side), 0.006f);
                }
                break;
            }
            case L_WHALE:
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, at, m.gate + 2.5, gain * 0.5f, pan + (side == 0 ? -0.3f : 0.3f),
                                        0.7f, 0.2f);
                    osc(v, tab->moan.samples(), tab->moan.frames, hz * centsRatio(side == 0 ? -6.0 : 6.0), 0.6f);
                    env(v, 0.35f, 0.0f, 1.0f, 1.6f);
                    filter(v, 900.0f, 0.0f, 0.0f, 1.2f);
                    lfo(v, 0.07f, 0.15f, 0.0f, 0.6f, 0.0f);
                    vibrato(v, 4.2f + 0.2f * static_cast<float>(side), 0.006f);
                    if (prevHz > 0.0) glide(v, prevHz, 0.45);  // the call slides between its notes
                }
                break;
            default: {  // L_FLUTE: a hollow pipe with breath in it
                for (int side = 0; side < 2; ++side) {
                    Voice& v = addVoice(V_OSC, at, m.gate + 0.8, gain * 0.55f, pan + (side == 0 ? -0.3f : 0.3f),
                                        0.9f, 0.25f);
                    osc(v, tab->pad.samples(), 1, hz * centsRatio(side == 0 ? -4.0 : 4.0), 0.0f);
                    env(v, 0.09f, 0.0f, 1.0f, 0.7f);
                    filter(v, 2600.0f, 0.0f, 300.0f, 1.2f);
                    lfo(v, 0.11f, 0.08f, 0.0f, 0.0f, 300.0f);
                    vibrato(v, 4.8f + 0.3f * static_cast<float>(side), 0.0075f);
                    if (prevHz > 0.0) glide(v, prevHz, 0.07);
                }
                Voice& b = addVoice(V_NOISE, at, m.gate + 0.6, gain * 0.22f, pan, 0.9f, 0.0f);
                b.shape = N_BANDPASS;
                b.cutoffCur = static_cast<float>(std::min(5000.0, hz * 2.0));
                b.res = 0.4f;
                env(b, 0.09f, 0.5f, 0.55f, 0.5f);
                break;
            }
        }
    }

    void scheduleLead(double t) {
        const LeadDef& m = def->lead;
        const Phrase& phrase = (m.answer && (leadPass & 1)) ? *m.answer : *m.phrase;
        double prevHz = 0.0;
        int notes = 0;
        for (int i = 0; i < phrase.count; ++i) {
            const int semis = phrase.steps[i];
            if (semis == kRest) continue;
            const int midi = def->tonic + m.base + semis;
            const double hz = midiHz(midi);
            scheduleLeadNote(t + i * m.step, m, midi, notes == 0 ? 1.0f : 0.86f, prevHz, rng.range(-0.18f, 0.18f));
            prevHz = hz;
            ++notes;
        }
        ++leadPass;
    }

    void scheduleArp(double t) {
        const ArpDef& a = def->arp;
        const ChordDef& chord = chordAt(t);
        const int midi = chord.root + a.octave + a.cycle[arpCycle & 3];
        ++arpCycle;
        const float pan = (arpStep & 1) ? 0.55f : -0.55f;
        if (a.glass) {
            scheduleBell(t, a.gain * rng.range(0.7f, 1.0f), midi, pan, kPluck, 4.0f, 1.0f, 0.6f, 0.5f);
            return;
        }
        Voice& v = addVoice(V_OSC, t, a.decay * 4.0 + 0.3, a.gain * kPluckGain * rng.range(0.7f, 1.0f), pan, 0.6f,
                            0.5f);
        osc(v, tab->pad.samples(), tab->pad.frames, midiHz(midi) * centsRatio(rng.range(-5.0f, 5.0f)), 3.0f);
        env(v, 0.004f, a.decay, 0.0f, 0.3f);
        filter(v, 3000.0f, 0.0f, 0.0f, 1.0f);
        if (a.wobble > 0.0f) vibrato(v, 5.5f, a.wobble);  // the figure sways underwater
    }

    // A bubble let loose rises in pitch as it leaves the nozzle.
    void scheduleBubble(double t, float gain, int low, int high) {
        Voice& v = addVoice(V_OSC, t, 0.9, gain * kBubbleGain * rng.range(0.55f, 1.0f), rng.range(-0.85f, 0.85f),
                            0.55f, 0.3f);
        const double hz = midiHz(chordToneInRange(chordAt(t), low, high)) * centsRatio(rng.range(-18.0f, 18.0f));
        oscSine(v, hz);
        env(v, 0.003f, rng.range(0.10f, 0.22f), 0.0f, 0.2f);
        glide(v, hz * rng.range(0.52f, 0.72f), 0.045);
    }

    void scheduleBeep(double t, float gain, int low, int high) {
        Voice& v = addVoice(V_OSC, t, 0.35, gain * kBeepGain * rng.range(0.6f, 1.0f), rng.range(-0.6f, 0.6f), 0.5f,
                            0.4f);
        oscSine(v, midiHz(low + rng.below(high - low + 1)));
        env(v, 0.003f, 0.07f, 0.0f, 0.12f);
    }

    void scheduleCreak(double t) {
        const CreakDef& c = def->creak;
        float f0, f1, seconds, q, attack, tail;
        switch (c.flavor) {
            case C_HULL:
                // Long low groans of stressed plating.
                f0 = rng.range(95.0f, 170.0f);
                f1 = f0 * rng.range(0.72f, 1.3f);
                seconds = rng.range(2.2f, 4.5f);
                q = 16.0f;
                attack = 0.45f;
                tail = 0.35f;
                break;
            case C_STONE:
                // The grinding of ancient halls.
                f0 = rng.range(240.0f, 420.0f);
                f1 = f0 * rng.range(0.7f, 1.45f);
                seconds = rng.range(1.6f, 3.2f);
                q = 13.0f;
                attack = 0.4f;
                tail = 0.35f;
                break;
            default:
                // Short bright pings of tritium growths.
                f0 = rng.range(800.0f, 1500.0f);
                f1 = f0 * rng.range(0.9f, 1.12f);
                seconds = rng.range(0.5f, 1.1f);
                q = 28.0f;
                attack = 0.15f;
                tail = 0.4f;
                break;
        }
        Voice& v = addVoice(V_NOISE, t, seconds, c.gain * kCreakGain * rng.range(0.5f, 1.0f),
                            rng.range(-0.8f, 0.8f), 0.5f, 0.0f);
        v.shape = N_BANDPASS;
        v.cutoffCur = f0;
        v.cutoffMul = static_cast<float>(std::pow(f1 / f0, 1.0 / (seconds * kSampleRate)));
        v.res = 1.0f / q;
        v.jitter = 0.02f;
        env(v, seconds * attack, 0.0f, 1.0f, seconds * tail);
        lfo(v, rng.range(0.9f, 2.4f), 0.0f, 0.0f, 0.0f, f0 * 0.08f);
    }

    // A wave of moved water: the filter opens through the whole swell while
    // the volume rises and falls, so it arrives, brightens and recedes.
    void scheduleSwell(double t, float gain, float seconds, float cutoff) {
        const float pan = (swellSide++ & 1) ? rng.range(0.2f, 0.7f) : rng.range(-0.7f, -0.2f);
        seconds *= rng.range(0.8f, 1.2f);
        Voice& v = addVoice(V_NOISE, t, seconds, gain * kSwellGain * rng.range(0.7f, 1.0f), pan, 0.6f, 0.0f);
        v.shape = N_LOWPASS;
        v.res = 0.9f;
        v.cutoffCur = cutoff * 0.3f;
        v.cutoffMul = static_cast<float>(std::pow(1.0 / 0.3, 1.0 / (seconds * kSampleRate)));
        env(v, seconds * 0.5f, 0.0f, 1.0f, seconds * 0.5f);
    }

    // Something heavy gives way far below: a low boom and a wash of debris.
    void scheduleBoom(double t, float gain, float hz) {
        const float pan = rng.range(-0.3f, 0.3f);
        Voice& v = addVoice(V_OSC, t, 7.5, gain, pan, 0.45f, 0.0f);
        oscSine(v, hz);
        env(v, 0.01f, 1.1f, 0.0f, 1.2f);
        glide(v, hz * 1.9, 0.06);
        Voice& n = addVoice(V_NOISE, t, 1.6, gain * 0.35f, pan, 0.6f, 0.0f);
        n.shape = N_LOWPASS;
        n.cutoffCur = 220.0f;
        n.res = 1.0f;
        env(n, 0.08f, 0.9f, 0.0f, 0.6f);
    }

    // The first seconds of a track: the listener arrives somewhere.
    void scheduleIntro() {
        switch (def->intro) {
            case INTRO_NONE:
                break;
            case INTRO_SURFACE:
                // A long swell out of silence and one deep tone: the ocean opens.
                scheduleSwell(0.0, 0.28f, 9.0f, 650.0f);
                scheduleThump(0.3, 0.3f, 72.0f, 38.0f, 1.4f, 0.4f);
                schedulePing(1.6, def->ping.gain, def->ping.midi, def->ping.decay, def->ping.echo);
                break;
            case INTRO_DOCK:
                // The airlock: a dull clang, a breath of escaping air, then the hum.
                scheduleThump(0.05, 0.34f, 150.0f, 74.0f, 0.2f, 0.3f);
                scheduleBell(0.05, 0.07f, 57, 0.0f, kMetal, 9.0f, 2.5f, 0.85f, 0.0f);
                {
                    Voice& n = addVoice(V_NOISE, 0.05, 1.3, 0.14f, 0.0f, 0.3f, 0.0f);
                    n.shape = N_LOWPASS;
                    n.cutoffCur = 3200.0f;
                    n.res = 1.0f;
                    env(n, 0.03f, 0.45f, 0.0f, 0.4f);
                }
                break;
            default:
                // The shuttle breaks the surface: a deep boom, a rush of water, bubbles.
                scheduleBoom(0.0, 0.45f, 44.0f);
                {
                    Voice& n = addVoice(V_NOISE, 0.0, 3.0, 0.4f, 0.0f, 0.5f, 0.0f);
                    n.shape = N_LOWPASS;
                    n.cutoffCur = 2400.0f;
                    n.cutoffMul = static_cast<float>(std::pow(150.0f / 2400.0f, 1.0 / (3.0 * kSampleRate)));
                    n.res = 1.4f;
                    env(n, 0.25f, 0.0f, 1.0f, 1.9f);
                }
                for (int i = 0; i < 12; ++i) scheduleBubble(rng.range(0.15f, 2.0), 0.07f, 69, 90);
                break;
        }
    }

    // --- scheduling --------------------------------------------------------

    void scheduleUntil(double until) {
        if (!def) return;
        if (!introDone) {
            introDone = true;
            scheduleIntro();
        }
        while (nextChordTime < until) {
            scheduleChord(def->chords[chordIdx], nextChordTime, nextChordTime == 0.0);
            nextChordTime += def->chordSeconds;
            if (++chordIdx >= def->chordCount) {
                chordIdx = 0;
                ++cycle;
            }
        }
        const TrackDef& d = *def;
        if (d.lead.gain > 0.0f && d.lead.phrase) {
            while (nextLead < until) {
                scheduleLead(nextLead);
                nextLead += d.lead.period;
            }
        }
        // Danger quickens the sonar, the drops and the creaks; calm leaves them be.
        const float haste = 1.0f - 0.35f * tension;
        if (d.ping.gain > 0.0f) {
            while (next[GN_PING] < until) {
                schedulePing(next[GN_PING], d.ping.gain, d.ping.midi, d.ping.decay, d.ping.echo);
                next[GN_PING] += d.ping.interval * haste * rng.range(0.7f, 1.35f);
            }
        }
        if (d.drip.gain > 0.0f) {
            while (next[GN_DRIP] < until) {
                if (d.drip.beep) {
                    scheduleBeep(next[GN_DRIP], d.drip.gain, d.drip.low, d.drip.high);
                } else {
                    scheduleBubble(next[GN_DRIP], d.drip.gain, d.drip.low, d.drip.high);
                }
                next[GN_DRIP] += d.drip.interval * haste * rng.range(0.45f, 1.7f);
            }
        }
        if (d.bell.gain > 0.0f) {
            while (next[GN_BELL] < until) {
                const ChordDef& chord = chordAt(next[GN_BELL]);
                scheduleBell(next[GN_BELL], d.bell.gain * rng.range(0.5f, 1.0f),
                             chordToneInRange(chord, d.bell.low, d.bell.high), rng.range(-0.8f, 0.8f),
                             d.bell.metal ? kMetal : kTritium, 9.0f, 2.5f, 0.85f, 0.35f);
                next[GN_BELL] += d.bell.interval * rng.range(0.6f, 1.5f);
            }
        }
        if (d.creak.gain > 0.0f) {
            while (next[GN_CREAK] < until) {
                scheduleCreak(next[GN_CREAK]);
                next[GN_CREAK] += d.creak.interval * haste * rng.range(0.55f, 1.6f);
            }
        }
        if (d.swell.gain > 0.0f) {
            while (next[GN_SWELL] < until) {
                scheduleSwell(next[GN_SWELL], d.swell.gain, d.swell.seconds, d.swell.cutoff);
                next[GN_SWELL] += d.swell.interval * rng.range(0.7f, 1.4f);
            }
        }
        if (d.boom.gain > 0.0f) {
            while (next[GN_BOOM] < until) {
                scheduleBoom(next[GN_BOOM], d.boom.gain * rng.range(0.5f, 1.0f), d.boom.hz);
                next[GN_BOOM] += d.boom.interval * rng.range(0.6f, 1.5f);
            }
        }
        if (d.arp.gain > 0.0f && d.arp.pattern != 0 && d.arp.cycle) {
            while (nextArp < until) {
                if (d.arp.pattern & (1u << (arpStep & 15))) scheduleArp(nextArp);
                ++arpStep;
                nextArp += 30.0 / d.arp.bpm;
            }
        }
        if (d.pulse.bassLine != nullptr || d.pulse.pattern != 0) {
            while (nextPulse < until) {
                const int step = pulseStep & 15;
                if (d.pulse.bassLine != nullptr && d.pulse.bassLine[step] >= 0 && d.pulse.bassGain > 0.0f) {
                    scheduleBassNote(nextPulse, d.pulse.bassGain, d.tonic + 12 * d.pulse.octave + d.pulse.bassLine[step],
                                     d.pulse.bassDecay);
                }
                if (d.pulse.gain > 0.0f && (d.pulse.pattern & (1u << step))) {
                    // Distant hits, accented on the downbeat of every other bar.
                    scheduleThump(nextPulse, d.pulse.gain * ((step & 7) == 0 ? 1.0f : 0.72f), d.pulse.high, d.pulse.low,
                                  d.pulse.decay, 0.4f);
                }
                ++pulseStep;
                nextPulse += 30.0 / d.pulse.bpm;
            }
        }
        if (d.heart.gain > 0.0f) {
            if (alarm > 0.3f) {
                // The diver's heartbeat: faster and louder the closer the end. Only the danger
                // itself starts it, never the depth or the dread of the place.
                const float g = d.heart.gain * kHeartGain * smooth((alarm - 0.3f) / 0.6f);
                const float bpm = 50.0f + 42.0f * alarm;
                while (nextHeart < until) {
                    scheduleThump(nextHeart, g, d.heart.hz * 1.5f, d.heart.hz, 0.16f, 0.12f);
                    scheduleThump(nextHeart + 0.26f - 0.06f * alarm, g * 0.68f, d.heart.hz * 1.3f,
                                  d.heart.hz * 0.85f, 0.14f, 0.12f);
                    nextHeart += 60.0 / bpm;
                }
            } else {
                nextHeart = std::max(nextHeart, until);
            }
        }
    }

    // --- rendering ---------------------------------------------------------

    static float dreadGain(float t) { return smooth((t - 0.35f) / 0.6f); }

    void render(Bus& bus, int frames, float g0, float g1, float dread, float* outL, float* outR, float* revL,
                float* revR) {
        if (!def) return;
        for (int c = 0; c < 2; ++c) {
            std::fill(bus.dry[c], bus.dry[c] + frames, 0.0f);
            std::fill(bus.rev[c], bus.rev[c] + frames, 0.0f);
            std::fill(bus.dly[c], bus.dly[c] + frames, 0.0f);
        }
        const float* sine = tab->sine.data();
        const double tEnd = time + frames * kDt;
        for (Voice& v : voices) {
            if (v.start >= tEnd) continue;
            int first = v.start <= time ? 0 : static_cast<int>(std::ceil((v.start - time) * kSampleRate));
            if (first >= frames) continue;
            int last = static_cast<int>((v.start + v.dur - time) * kSampleRate);
            last = std::clamp(last, first, frames);
            if (last <= first) continue;
            renderVoice(v, bus, first, last, sine, v.group == G_TENSION ? dread : 1.0f);
        }
        // Two beds under everything: brown noise below 100 Hz (the pressure) and
        // a band of noise that slowly rises and falls (air or water on the move).
        const float rumbleGain = def->rumble * kRumbleGain * (1.0f + 0.5f * tension);
        const float windGain = def->wind.gain * kWindGain;
        const bool hasRumble = rumbleGain > 0.0f;
        const bool hasWind = windGain > 0.0f;
        for (int i = 0; i < frames && (hasRumble || hasWind); ++i) {
            if (hasRumble) {
                rumbleBrownL += (nextNoise(rumbleNoiseL) - rumbleBrownL) * 0.010f;
                rumbleBrownR += (nextNoise(rumbleNoiseR) - rumbleBrownR) * 0.010f;
                rumbleShapedL += (rumbleBrownL - rumbleShapedL) * 0.070f;
                rumbleShapedR += (rumbleBrownR - rumbleShapedR) * 0.070f;
                rumblePh += 0.06 * kDt;
                if (rumblePh >= 1.0) rumblePh -= 1.0;
                const float a = rumbleGain * (1.0f + 0.4f * lut(sine, rumblePh));
                bus.dry[0][i] += rumbleShapedL * a;
                bus.dry[1][i] += rumbleShapedR * a;
                bus.rev[0][i] += rumbleShapedL * a * 0.3f;
                bus.rev[1][i] += rumbleShapedR * a * 0.3f;
            }
            if (hasWind) {
                const float nL = nextNoise(windNoiseL);
                const float nR = nextNoise(windNoiseR);
                windHpL += (nL - windHpL) * windCoefHp;
                windHpR += (nR - windHpR) * windCoefHp;
                const float hL = nL - windHpL;
                const float hR = nR - windHpR;
                windLpL[0] += (hL - windLpL[0]) * windCoefLp;
                windLpR[0] += (hR - windLpR[0]) * windCoefLp;
                windLpL[1] += (windLpL[0] - windLpL[1]) * windCoefLp;
                windLpR[1] += (windLpR[0] - windLpR[1]) * windCoefLp;
                windPh += 0.05 * kDt;
                if (windPh >= 1.0) windPh -= 1.0;
                const float a = windGain * (0.6f + 0.4f * (0.5f + 0.5f * lut(sine, windPh)));
                bus.dry[0][i] += windLpL[1] * a;
                bus.dry[1][i] += windLpR[1] * a;
                bus.rev[0][i] += windLpL[1] * a * 0.4f;
                bus.rev[1][i] += windLpR[1] * a * 0.4f;
            }
        }
        const bool hasEcho = !echo.left_.empty();
        const float feedback = def->echoFeedback;
        const float wet = def->echoWet;
        for (int i = 0; i < frames; ++i) {
            float eL = 0.0f, eR = 0.0f;
            if (hasEcho) echo.process(bus.dly[0][i], bus.dly[1][i], feedback, eL, eR);
            const float g = g0 + (g1 - g0) * (static_cast<float>(i) + 1.0f) / static_cast<float>(frames);
            outL[i] += (bus.dry[0][i] + eL * wet) * g;
            outR[i] += (bus.dry[1][i] + eR * wet) * g;
            revL[i] += bus.rev[0][i] * g;
            revR[i] += bus.rev[1][i] * g;
        }
        time = tEnd;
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
    DiveScene dive = DiveScene::Biosphere;
    bool abyss = false;
    float tension = 0.0f, tensionTarget = 0.0f;
    int tailBlocks = 0;
    Reverb reverb;
    MasterChain master;
    std::vector<float> dryL, dryR, revL, revR;
    std::vector<float> busDry, busRev, busDly;

    Impl() {
        const Tables& tables = sharedTables();
        for (int i = 0; i < kTrackCount; ++i) tracks[static_cast<size_t>(i)].configure(&trackDef(i), tables);
    }

    int indexOf(MusicMode m) const {
        switch (m) {
            case MusicMode::Menu: return 0;
            case MusicMode::Station: return 1;
            case MusicMode::Dive: return 2 + static_cast<int>(dive);
            default: return -1;
        }
    }

    void retarget() {
        const int idx = indexOf(mode);
        for (int i = 0; i < kTrackCount; ++i) target[static_cast<size_t>(i)] = (i == idx);
        if (idx >= 0) {
            TrackRuntime& tr = tracks[static_cast<size_t>(idx)];
            tr.abyss = abyss && mode == MusicMode::Dive;
            if (!tr.active) {
                tr.reset();
                tr.active = true;
            }
        }
    }

    void setMode(MusicMode m) {
        if (m == mode) return;
        mode = m;
        retarget();
    }

    void setDive(DiveScene scene, bool inAbyss) {
        if (scene == dive && inAbyss == abyss) return;
        dive = scene;
        abyss = inAbyss;
        if (mode == MusicMode::Dive) retarget();
    }

    void setTension(float t) {
        tensionTarget = std::clamp(t, 0.0f, 1.0f);
        if (mode == MusicMode::Silent) tension = tensionTarget;
    }

    void reset() {
        mode = MusicMode::Silent;
        for (int i = 0; i < kTrackCount; ++i) {
            gain[static_cast<size_t>(i)] = 0.0f;
            target[static_cast<size_t>(i)] = false;
            tracks[static_cast<size_t>(i)].reset();
        }
        reverb.reset();
        master.reset();
        tailBlocks = 0;
        tension = tensionTarget;
    }

    void render(float* out, int frames) {
        if (!out || frames <= 0) return;
        const size_t n = static_cast<size_t>(frames);
        if (dryL.size() < n) {
            dryL.resize(n);
            dryR.resize(n);
            revL.resize(n);
            revR.resize(n);
            busDry.resize(2 * n);
            busRev.resize(2 * n);
            busDly.resize(2 * n);
        }
        bool any = false;
        for (int i = 0; i < kTrackCount; ++i) {
            if (tracks[static_cast<size_t>(i)].active) any = true;
        }
        if (!any) {
            // Let the last tail ring out, then go silent.
            if (tailBlocks++ > 200) {
                std::fill(out, out + frames * 2, 0.0f);
                return;
            }
        } else {
            tailBlocks = 0;
        }
        std::fill(dryL.begin(), dryL.begin() + frames, 0.0f);
        std::fill(dryR.begin(), dryR.begin() + frames, 0.0f);
        std::fill(revL.begin(), revL.begin() + frames, 0.0f);
        std::fill(revR.begin(), revR.begin() + frames, 0.0f);

        const float blockSeconds = static_cast<float>(frames * kDt);
        // Danger eases in and out; a jump of the dissonant layer would be heard as a step.
        const float follow = 1.0f - std::exp(-blockSeconds / 1.5f);
        tension += (tensionTarget - tension) * follow;
        const float step = blockSeconds / kFadeSeconds;
        Bus bus{ {busDry.data(), busDry.data() + n}, {busRev.data(), busRev.data() + n},
                 {busDly.data(), busDly.data() + n} };
        for (int i = 0; i < kTrackCount; ++i) {
            const size_t ti = static_cast<size_t>(i);
            TrackRuntime& tr = tracks[ti];
            if (!tr.active) continue;
            const float g0 = gain[ti];
            const float g1 = std::clamp(g0 + (target[ti] ? step : -step), 0.0f, 1.0f);
            // Dread is what the game reports plus the dread of the place itself.
            const float wanted = std::clamp(tension + tr.def->tensionBase + (tr.abyss ? 0.2f : 0.0f), 0.0f, 1.0f);
            tr.tension += (wanted - tr.tension) * follow;
            tr.alarm += (tension - tr.alarm) * follow;
            tr.scheduleUntil(tr.time + blockSeconds + kLookahead);
            tr.render(bus, frames, shape(g0), shape(g1), TrackRuntime::dreadGain(tr.tension), dryL.data(),
                      dryR.data(), revL.data(), revR.data());
            gain[ti] = g1;
            if (!target[ti] && g1 <= 0.0f) tr.reset();
        }

        for (int i = 0; i < frames; ++i) {
            float wetL = 0.0f, wetR = 0.0f;
            reverb.process(revL[static_cast<size_t>(i)], revR[static_cast<size_t>(i)], wetL, wetR);
            master.process(dryL[static_cast<size_t>(i)] + wetL, dryR[static_cast<size_t>(i)] + wetR,
                           out[2 * i], out[2 * i + 1]);
        }
    }

    static float shape(float g) { return std::sin(g * 1.5707963268f); }
};

MusicEngine::MusicEngine() : impl_(std::make_unique<Impl>()) {}
MusicEngine::~MusicEngine() = default;
void MusicEngine::setMode(MusicMode mode) { impl_->setMode(mode); }
MusicMode MusicEngine::mode() const { return impl_->mode; }
void MusicEngine::setDive(DiveScene scene, bool abyss) { impl_->setDive(scene, abyss); }
DiveScene MusicEngine::dive() const { return impl_->dive; }
void MusicEngine::setTension(float tension) { impl_->setTension(tension); }
void MusicEngine::reset() { impl_->reset(); }
void MusicEngine::render(float* out, int frames) { impl_->render(out, frames); }

}  // namespace triton
