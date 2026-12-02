#pragma once
#include "Types.h"
#include <array>
#include <cstdint>
#include <vector>

namespace k77 {

class EffectsProcessor {
public:
    EffectsProcessor() = default;

    void prepare(double sampleRate);
    void reset();

    void setEffectType(EffectType type);
    EffectType getEffectType() const { return type_; }

    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool isEnabled() const { return enabled_; }

    void setSyncEnabled(bool sync) { syncEnabled_ = sync; }
    bool isSyncEnabled() const { return syncEnabled_; }

    void setBpm(double bpm) { bpm_ = std::clamp(bpm, 40.0, 250.0); }
    void setEdit1(float norm01) { edit1_ = std::clamp(norm01, 0.0f, 1.0f); }
    void setEdit2(float norm01) { edit2_ = std::clamp(norm01, 0.0f, 1.0f); }

    float getEdit1() const { return edit1_; }
    float getEdit2() const { return edit2_; }

    // Process stereo pair in-place
    void processSample(float& left, float& right);

private:
    struct Biquad {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
        float a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() { z1 = z2 = 0.0f; }
        void setLowPass(double sr, double freq, double q);
        void setHighPass(double sr, double freq, double q);
        void setBandPass(double sr, double freq, double q);
        void setLowShelf(double sr, double freq, double gainDb);
        void setPeak(double sr, double freq, double q, double gainDb);

        float process(float x) {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    float readDelay(const std::vector<float>& buf, int writeIdx, float delaySamples) const;
    double getSyncedLfoHz(float norm01, double minHz, double maxHz) const;
    double getSyncedDelaySeconds(float norm01) const;
    float nextNoise();

    double sampleRate_ = 44100.0;
    EffectType type_   = EffectType::TimeStretch;
    bool  enabled_     = false;
    bool  syncEnabled_ = false;
    double bpm_        = 120.0;
    float edit1_       = 0.5f;
    float edit2_       = 0.5f;
    float smoothBypass_= 0.0f;
    float smoothE1_    = 0.5f;
    float smoothE2_    = 0.5f;

    // Circular delay buffers (2 seconds stereo for Delay, Flanger, Chorus, PitchShift, TimeStretch, Scratch, Dimension)
    std::vector<float> delayL_, delayR_;
    int delayWrite_ = 0;

    // Granular pitch-shift / time-stretch / scratch phase
    double grainPhase_   = 0.0;
    double scratchPos_   = 0.0;
    float  prevEdit1_    = 0.5f;
    float  scratchVel_   = 0.0f;

    // LFO / Step Cry / Ring Mod state
    double lfoPhase_     = 0.0;
    double ringPhase_    = 0.0;
    float  stepHoldVal_  = 0.5f;
    int    stepCounter_  = 0;

    // 4-pole ladder LPF/HPF (cascaded biquads for deep -24 dB/oct ST-224 filter!)
    Biquad filtL1_, filtL2_, filtR1_, filtR2_;
    Biquad toneL_, toneR_;

    // 6-stage allpass phaser state
    std::array<float, 6> apL_{}, apR_{};
    float phaserFbL_ = 0.0f, phaserFbR_ = 0.0f;

    // Reverb (4 stereo combs + 2 allpasses)
    struct Comb {
        std::vector<float> buf;
        int idx = 0;
        float lp = 0.0f;
        float process(float x, float fb, float damp) {
            const float out = buf[static_cast<size_t>(idx)];
            lp = out * (1.0f - damp) + lp * damp;
            buf[static_cast<size_t>(idx)] = x + lp * fb;
            if (++idx >= static_cast<int>(buf.size())) idx = 0;
            return out;
        }
        void clear() { std::fill(buf.begin(), buf.end(), 0.0f); idx = 0; lp = 0.0f; }
    };
    struct Allpass {
        std::vector<float> buf;
        int idx = 0;
        float process(float x) {
            const float b = buf[static_cast<size_t>(idx)];
            const float y = -x + b;
            buf[static_cast<size_t>(idx)] = x + b * 0.5f;
            if (++idx >= static_cast<int>(buf.size())) idx = 0;
            return y;
        }
        void clear() { std::fill(buf.begin(), buf.end(), 0.0f); idx = 0; }
    };
    std::array<Comb, 4> combL_, combR_;
    std::array<Allpass, 2> revApL_, revApR_;

    // Envelope follower (Resonance / Compressor / Exciter)
    float envFollower_ = 0.0f;
    float compGain_    = 1.0f;

    // Lo-Fi state
    float lofiHoldL_   = 0.0f, lofiHoldR_ = 0.0f;
    int   lofiCounter_ = 0;
    uint32_t rngState_ = 0x19990224u;
};

} // namespace k77
