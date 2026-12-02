#include "EffectsProcessor.h"
#include <algorithm>
#include <cmath>

namespace k77 {

namespace {
constexpr double kPi    = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
}

void EffectsProcessor::Biquad::setLowPass(double sr, double freq, double q) {
    freq = std::clamp(freq, 25.0, sr * 0.45);
    q    = std::clamp(q, 0.5, 14.0);
    const double w0 = kTwoPi * freq / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = static_cast<float>(((1.0 - cw) * 0.5) / a0);
    b1 = static_cast<float>((1.0 - cw) / a0);
    b2 = b0;
    a1 = static_cast<float>((-2.0 * cw) / a0);
    a2 = static_cast<float>((1.0 - alpha) / a0);
}

void EffectsProcessor::Biquad::setHighPass(double sr, double freq, double q) {
    freq = std::clamp(freq, 25.0, sr * 0.45);
    q    = std::clamp(q, 0.5, 14.0);
    const double w0 = kTwoPi * freq / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = static_cast<float>(((1.0 + cw) * 0.5) / a0);
    b1 = static_cast<float>(-(1.0 + cw) / a0);
    b2 = b0;
    a1 = static_cast<float>((-2.0 * cw) / a0);
    a2 = static_cast<float>((1.0 - alpha) / a0);
}

void EffectsProcessor::Biquad::setBandPass(double sr, double freq, double q) {
    freq = std::clamp(freq, 40.0, sr * 0.44);
    q    = std::clamp(q, 0.5, 16.0);
    const double w0 = kTwoPi * freq / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = static_cast<float>(alpha / a0);
    b1 = 0.0f;
    b2 = -b0;
    a1 = static_cast<float>((-2.0 * cw) / a0);
    a2 = static_cast<float>((1.0 - alpha) / a0);
}

void EffectsProcessor::Biquad::setLowShelf(double sr, double freq, double gainDb) {
    freq = std::clamp(freq, 30.0, sr * 0.4);
    const double A  = std::pow(10.0, gainDb / 40.0);
    const double w0 = kTwoPi * freq / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw * 0.5 * std::sqrt(2.0);
    const double twoSqrtA = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) + (A - 1.0) * cw + twoSqrtA;
    b0 = static_cast<float>((A * ((A + 1.0) - (A - 1.0) * cw + twoSqrtA)) / a0);
    b1 = static_cast<float>((2.0 * A * ((A - 1.0) - (A + 1.0) * cw)) / a0);
    b2 = static_cast<float>((A * ((A + 1.0) - (A - 1.0) * cw - twoSqrtA)) / a0);
    a1 = static_cast<float>((-2.0 * ((A - 1.0) + (A + 1.0) * cw)) / a0);
    a2 = static_cast<float>(((A + 1.0) + (A - 1.0) * cw - twoSqrtA) / a0);
}

void EffectsProcessor::Biquad::setPeak(double sr, double freq, double q, double gainDb) {
    freq = std::clamp(freq, 40.0, sr * 0.44);
    const double A  = std::pow(10.0, gainDb / 40.0);
    const double w0 = kTwoPi * freq / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::clamp(q, 0.4, 12.0));
    const double a0 = 1.0 + alpha / A;
    b0 = static_cast<float>((1.0 + alpha * A) / a0);
    b1 = static_cast<float>((-2.0 * cw) / a0);
    b2 = static_cast<float>((1.0 - alpha * A) / a0);
    a1 = b1;
    a2 = static_cast<float>((1.0 - alpha / A) / a0);
}

void EffectsProcessor::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    const int maxDelay = static_cast<int>(sampleRate_ * 2.2) + 64;
    delayL_.assign(static_cast<size_t>(maxDelay), 0.0f);
    delayR_.assign(static_cast<size_t>(maxDelay), 0.0f);

    // Freeverb-inspired room comb lengths scaled to sampleRate
    const double scale = sampleRate_ / 44100.0;
    const int combLens[4] = {1116, 1277, 1422, 1617};
    const int apLens[2]   = {225, 556};
    for (int i = 0; i < 4; ++i) {
        combL_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(16, int(combLens[i] * scale))), 0.0f);
        combR_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(16, int((combLens[i] + 23) * scale))), 0.0f);
    }
    for (int i = 0; i < 2; ++i) {
        revApL_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(16, int(apLens[i] * scale))), 0.0f);
        revApR_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(16, int((apLens[i] + 17) * scale))), 0.0f);
    }
    reset();
}

void EffectsProcessor::reset() {
    std::fill(delayL_.begin(), delayL_.end(), 0.0f);
    std::fill(delayR_.begin(), delayR_.end(), 0.0f);
    delayWrite_ = 0;
    grainPhase_ = 0.0;
    scratchPos_ = 0.0;
    scratchVel_ = 0.0f;
    lfoPhase_   = 0.0;
    ringPhase_  = 0.0;
    stepHoldVal_= 0.5f;
    stepCounter_= 0;
    filtL1_.reset(); filtL2_.reset(); filtR1_.reset(); filtR2_.reset();
    toneL_.reset(); toneR_.reset();
    apL_.fill(0.0f); apR_.fill(0.0f);
    phaserFbL_ = phaserFbR_ = 0.0f;
    for (auto& c : combL_) c.clear();
    for (auto& c : combR_) c.clear();
    for (auto& a : revApL_) a.clear();
    for (auto& a : revApR_) a.clear();
    envFollower_ = 0.0f;
    compGain_    = 1.0f;
    lofiHoldL_ = lofiHoldR_ = 0.0f;
    lofiCounter_ = 0;
}

void EffectsProcessor::setEffectType(EffectType type) {
    if (type_ != type) {
        type_ = type;
        filtL1_.reset(); filtL2_.reset(); filtR1_.reset(); filtR2_.reset();
        toneL_.reset(); toneR_.reset();
    }
}

float EffectsProcessor::readDelay(const std::vector<float>& buf, int writeIdx, float delaySamples) const {
    const int n = static_cast<int>(buf.size());
    if (n <= 2) return 0.0f;
    delaySamples = std::clamp(delaySamples, 1.0f, static_cast<float>(n - 2));
    float readPos = static_cast<float>(writeIdx) - delaySamples;
    while (readPos < 0.0f) readPos += static_cast<float>(n);
    const int i0 = static_cast<int>(readPos) % n;
    const int i1 = (i0 + 1) % n;
    const float frac = readPos - std::floor(readPos);
    return buf[static_cast<size_t>(i0)] + frac * (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]);
}

double EffectsProcessor::getSyncedLfoHz(float norm01, double minHz, double maxHz) const {
    if (!syncEnabled_) {
        return minHz * std::pow(maxHz / minHz, static_cast<double>(norm01));
    }
    // Musical BPM divisions: 2 bars, 1 bar, 1/2, 1/4, 1/8, 1/8T, 1/16
    static constexpr double kMults[] = {0.125, 0.25, 0.5, 1.0, 2.0, 3.0, 4.0};
    const int idx = std::clamp(static_cast<int>(norm01 * 6.99f), 0, 6);
    return (bpm_ / 60.0) * kMults[idx];
}

double EffectsProcessor::getSyncedDelaySeconds(float norm01) const {
    if (!syncEnabled_) {
        return 0.025 + static_cast<double>(norm01) * 1.15;
    }
    // 1/16, 1/8T, 1/8, dotted 1/8, 1/4, dotted 1/4, 1/2
    static constexpr double kBeats[] = {0.25, 0.333333, 0.5, 0.75, 1.0, 1.5, 2.0};
    const int idx = std::clamp(static_cast<int>(norm01 * 6.99f), 0, 6);
    return std::min(1.8, (60.0 / bpm_) * kBeats[idx]);
}

float EffectsProcessor::nextNoise() {
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return static_cast<float>(static_cast<int32_t>(rngState_)) / 2147483648.0f;
}

void EffectsProcessor::processSample(float& left, float& right) {
    if (delayL_.empty()) return;

    const float targetBypass = enabled_ ? 1.0f : 0.0f;
    smoothBypass_ += 0.004f * (targetBypass - smoothBypass_);
    smoothE1_     += 0.002f * (edit1_ - smoothE1_);
    smoothE2_     += 0.002f * (edit2_ - smoothE2_);

    // Always feed circular buffer so turning FX ON has instant audio history!
    const float dryL = left;
    const float dryR = right;
    const int bufSize = static_cast<int>(delayL_.size());
    delayL_[static_cast<size_t>(delayWrite_)] = dryL;
    delayR_[static_cast<size_t>(delayWrite_)] = dryR;

    if (smoothBypass_ < 0.0005f) {
        if (++delayWrite_ >= bufSize) delayWrite_ = 0;
        prevEdit1_ = edit1_;
        return;
    }

    float wetL = dryL;
    float wetR = dryR;
    const float e1 = smoothE1_;
    const float e2 = smoothE2_;

    switch (type_) {
        // 0: TIME STRETCH (Real-time granular texture / stretch + tone)
        case EffectType::TimeStretch: {
            // Real-time micro-loop / grain-rate time-stretch illusion (EDIT 1 = stretch/stutter, EDIT 2 = tone)
            const double grainLen = sampleRate_ * (0.045 + 0.08 * e1);
            const double rate = 0.55 + (1.0 - e1) * 0.90;
            grainPhase_ += (1.0 - rate) / grainLen;
            while (grainPhase_ >= 1.0) grainPhase_ -= 1.0;
            while (grainPhase_ < 0.0) grainPhase_ += 1.0;

            const double p1 = grainPhase_;
            const double p2 = std::fmod(grainPhase_ + 0.5, 1.0);
            const float w1 = static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * p1));
            const float w2 = static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * p2));
            const float d1 = static_cast<float>(p1 * grainLen) + 64.0f;
            const float d2 = static_cast<float>(p2 * grainLen) + 64.0f;

            wetL = readDelay(delayL_, delayWrite_, d1) * w1 + readDelay(delayL_, delayWrite_, d2) * w2;
            wetR = readDelay(delayR_, delayWrite_, d1) * w1 + readDelay(delayR_, delayWrite_, d2) * w2;
            toneL_.setLowPass(sampleRate_, 1200.0 + e2 * 14000.0, 0.707);
            toneR_.setLowPass(sampleRate_, 1200.0 + e2 * 14000.0, 0.707);
            wetL = toneL_.process(wetL);
            wetR = toneR_.process(wetR);
            break;
        }

        // 1: DELAY (EDIT 1 = time [sync], EDIT 2 = mix & feedback)
        case EffectType::Delay: {
            const float dSamp = static_cast<float>(getSyncedDelaySeconds(e1) * sampleRate_);
            const float fb    = 0.12f + e2 * 0.72f;
            const float mix   = 0.15f + e2 * 0.65f;
            const float delL  = readDelay(delayL_, delayWrite_, dSamp);
            const float delR  = readDelay(delayR_, delayWrite_, dSamp * 1.02f);
            delayL_[static_cast<size_t>(delayWrite_)] = std::clamp(dryL + delL * fb, -1.5f, 1.5f);
            delayR_[static_cast<size_t>(delayWrite_)] = std::clamp(dryR + delR * fb, -1.5f, 1.5f);
            wetL = dryL + delL * mix;
            wetR = dryR + delR * mix;
            break;
        }

        // 2: FLANGER (EDIT 1 = rate [sync], EDIT 2 = feedback)
        case EffectType::Flanger: {
            const double hz = getSyncedLfoHz(e1, 0.08, 6.5);
            lfoPhase_ = std::fmod(lfoPhase_ + hz / sampleRate_, 1.0);
            const float lfo = 0.5f + 0.5f * std::sin(static_cast<float>(kTwoPi * lfoPhase_));
            const float dSamp = static_cast<float>((0.0007 + 0.0075 * lfo) * sampleRate_);
            const float fb = -0.82f + e2 * 1.64f;
            const float flL = readDelay(delayL_, delayWrite_, dSamp);
            const float flR = readDelay(delayR_, delayWrite_, dSamp * 1.04f);
            delayL_[static_cast<size_t>(delayWrite_)] = std::tanh(dryL + flL * fb * 0.65f);
            delayR_[static_cast<size_t>(delayWrite_)] = std::tanh(dryR + flR * fb * 0.65f);
            wetL = 0.65f * dryL + 0.65f * flL;
            wetR = 0.65f * dryR + 0.65f * flR;
            break;
        }

        // 3: CHORUS (EDIT 1 = rate, EDIT 2 = mix)
        case EffectType::Chorus: {
            const double hz = 0.18 + e1 * 4.5;
            lfoPhase_ = std::fmod(lfoPhase_ + hz / sampleRate_, 1.0);
            const float sL = 0.5f + 0.5f * std::sin(static_cast<float>(kTwoPi * lfoPhase_));
            const float sR = 0.5f + 0.5f * std::cos(static_cast<float>(kTwoPi * lfoPhase_));
            const float dL = static_cast<float>((0.008 + 0.014 * sL) * sampleRate_);
            const float dR = static_cast<float>((0.009 + 0.014 * sR) * sampleRate_);
            const float cL = readDelay(delayL_, delayWrite_, dL);
            const float cR = readDelay(delayR_, delayWrite_, dR);
            wetL = dryL * (1.0f - 0.5f * e2) + cL * (0.25f + 0.65f * e2);
            wetR = dryR * (1.0f - 0.5f * e2) + cR * (0.25f + 0.65f * e2);
            break;
        }

        // 4: PITCH SHIFTER (EDIT 1 = +/- 36 semitones, EDIT 2 = tone)
        case EffectType::PitchShift: {
            const double semis = (static_cast<double>(e1) - 0.5) * 72.0; // -36 .. +36 st!
            const double ratio = std::pow(2.0, semis / 12.0);
            const double winLen = sampleRate_ * 0.042;
            grainPhase_ += (1.0 - ratio) / winLen;
            while (grainPhase_ >= 1.0) grainPhase_ -= 1.0;
            while (grainPhase_ < 0.0) grainPhase_ += 1.0;

            const double p1 = grainPhase_;
            const double p2 = std::fmod(grainPhase_ + 0.5, 1.0);
            const float w1 = static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * p1));
            const float w2 = static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * p2));
            const float d1 = static_cast<float>(p1 * winLen) + 32.0f;
            const float d2 = static_cast<float>(p2 * winLen) + 32.0f;

            wetL = readDelay(delayL_, delayWrite_, d1) * w1 + readDelay(delayL_, delayWrite_, d2) * w2;
            wetR = readDelay(delayR_, delayWrite_, d1) * w1 + readDelay(delayR_, delayWrite_, d2) * w2;
            toneL_.setLowPass(sampleRate_, 900.0 + e2 * 14500.0, 0.707);
            toneR_.setLowPass(sampleRate_, 900.0 + e2 * 14500.0, 0.707);
            wetL = toneL_.process(wetL);
            wetR = toneR_.process(wetR);
            break;
        }

        // 5: DISTORTION (EDIT 1 = gain, EDIT 2 = tone)
        case EffectType::Distortion: {
            const float drive = 1.5f + e1 * 38.0f;
            const float dL = std::tanh(dryL * drive + 0.08f) - std::tanh(0.08f);
            const float dR = std::tanh(dryR * drive + 0.08f) - std::tanh(0.08f);
            toneL_.setLowPass(sampleRate_, 700.0 + e2 * 11000.0, 0.85);
            toneR_.setLowPass(sampleRate_, 700.0 + e2 * 11000.0, 0.85);
            wetL = toneL_.process(dL) * 0.78f;
            wetR = toneR_.process(dR) * 0.78f;
            break;
        }

        // 6: LOW-PASS FILTER (-24 dB/oct deep resonant ST-224 LPF! EDIT 1 = cutoff, EDIT 2 = resonance)
        case EffectType::LowPass: {
            const double freq = 55.0 * std::pow(16000.0 / 55.0, static_cast<double>(e1));
            const double q    = 0.707 + static_cast<double>(e2) * 8.5;
            filtL1_.setLowPass(sampleRate_, freq, q);
            filtL2_.setLowPass(sampleRate_, freq, std::max(0.707, q * 0.65));
            filtR1_.setLowPass(sampleRate_, freq, q);
            filtR2_.setLowPass(sampleRate_, freq, std::max(0.707, q * 0.65));
            wetL = std::tanh(filtL2_.process(filtL1_.process(dryL)));
            wetR = std::tanh(filtR2_.process(filtR1_.process(dryR)));
            break;
        }

        // 7: EXTREME EQ (EDIT 1 = gain -24..+24 dB, EDIT 2 = filter type [Lo/Mid/Hi/Kill])
        case EffectType::ExtremeEQ: {
            const int mode = std::clamp(static_cast<int>(e2 * 3.99f), 0, 3);
            const double gainDb = (static_cast<double>(e1) - 0.5) * 36.0;
            if (mode == 0) {
                filtL1_.setLowShelf(sampleRate_, 160.0, gainDb);
                filtR1_.setLowShelf(sampleRate_, 160.0, gainDb);
            } else if (mode == 1) {
                filtL1_.setPeak(sampleRate_, 850.0, 1.4, gainDb);
                filtR1_.setPeak(sampleRate_, 850.0, 1.4, gainDb);
            } else if (mode == 2) {
                filtL1_.setPeak(sampleRate_, 3800.0, 1.1, gainDb);
                filtR1_.setPeak(sampleRate_, 3800.0, 1.1, gainDb);
            } else {
                // DJ Telephone / Band Kill
                filtL1_.setBandPass(sampleRate_, 300.0 + e1 * 3200.0, 2.2);
                filtR1_.setBandPass(sampleRate_, 300.0 + e1 * 3200.0, 2.2);
            }
            wetL = std::tanh(filtL1_.process(dryL));
            wetR = std::tanh(filtR1_.process(dryR));
            break;
        }

        // 8: LO-FI EFFECT (EDIT 1 = vinyl crackle & grit, EDIT 2 = bandwidth/tone)
        case EffectType::LoFiEffect: {
            // Decimation + bit grit + authentic vinyl crackle & hiss!
            const int holdN = 1 + static_cast<int>((1.0f - e2) * 8.0f);
            if (++lofiCounter_ >= holdN) {
                lofiCounter_ = 0;
                const float bits = std::pow(2.0f, 11.0f - e1 * 5.0f);
                lofiHoldL_ = std::round(dryL * bits) / bits;
                lofiHoldR_ = std::round(dryR * bits) / bits;
            }
            const float n = nextNoise();
            const float hiss = n * (0.006f + e1 * 0.032f);
            const float pop  = (std::abs(n) > (0.9992f - e1 * 0.0025f)) ? (nextNoise() * 0.45f * e1) : 0.0f;
            const double bw  = 900.0 + e2 * 7500.0;
            filtL1_.setBandPass(sampleRate_, bw * 0.65, 0.65);
            filtR1_.setBandPass(sampleRate_, bw * 0.65, 0.65);
            wetL = filtL1_.process(lofiHoldL_) * 1.45f + hiss + pop;
            wetR = filtR1_.process(lofiHoldR_) * 1.45f + hiss + pop;
            break;
        }

        // 9: TREMOLO (EDIT 1 = rate/clip [sync], EDIT 2 = depth)
        case EffectType::Tremolo: {
            const double hz = getSyncedLfoHz(e1, 0.8, 16.0);
            lfoPhase_ = std::fmod(lfoPhase_ + hz / sampleRate_, 1.0);
            const float s = std::sin(static_cast<float>(kTwoPi * lfoPhase_));
            // Clip wave slightly at higher EDIT 1 settings like ST-224
            const float shaped = std::tanh(s * (1.2f + e1 * 2.5f));
            const float gain = 1.0f - e2 * (0.5f - 0.5f * shaped);
            wetL = dryL * gain;
            wetR = dryR * gain;
            break;
        }

        // 10: VOLUME/BASS (EDIT 1 = volume, EDIT 2 = bass boost)
        case EffectType::VolumeBass: {
            const float vol = 0.25f + e1 * 1.55f;
            const double bassDb = static_cast<double>(e2) * 18.0;
            filtL1_.setLowShelf(sampleRate_, 120.0, bassDb);
            filtR1_.setLowShelf(sampleRate_, 120.0, bassDb);
            wetL = std::tanh(filtL1_.process(dryL) * vol);
            wetR = std::tanh(filtR1_.process(dryR) * vol);
            break;
        }

        // 11: SCRATCH (EDIT 1 = wheel scrub / speed, EDIT 2 = tone)
        case EffectType::Scratch: {
            const float delta = (edit1_ - prevEdit1_);
            // Combine direct wheel motion + rhythmic turntable back-spin when wheel is parked off-center
            const float autoSpin = (std::abs(e1 - 0.5f) > 0.06f) ? ((e1 - 0.5f) * 4.2f) : 0.0f;
            scratchVel_ = scratchVel_ * 0.92f + (delta * 180.0f + autoSpin) * 0.08f;
            scratchPos_ = std::clamp(scratchPos_ - scratchVel_ + 1.0, 2.0, sampleRate_ * 0.85);
            const float sL = readDelay(delayL_, delayWrite_, static_cast<float>(scratchPos_));
            const float sR = readDelay(delayR_, delayWrite_, static_cast<float>(scratchPos_));
            toneL_.setLowPass(sampleRate_, 900.0 + e2 * 12000.0, 0.9);
            toneR_.setLowPass(sampleRate_, 900.0 + e2 * 12000.0, 0.9);
            wetL = toneL_.process(sL);
            wetR = toneR_.process(sR);
            break;
        }

        // 12: REVERB (EDIT 1 = time, EDIT 2 = mix)
        case EffectType::Reverb: {
            const float fb   = 0.52f + e1 * 0.41f;
            const float damp = 0.28f;
            const float inM  = 0.5f * (dryL + dryR) * 0.35f;
            float rL = 0.0f, rR = 0.0f;
            for (int i = 0; i < 4; ++i) {
                rL += combL_[static_cast<size_t>(i)].process(inM, fb, damp);
                rR += combR_[static_cast<size_t>(i)].process(inM, fb, damp);
            }
            for (int i = 0; i < 2; ++i) {
                rL = revApL_[static_cast<size_t>(i)].process(rL);
                rR = revApR_[static_cast<size_t>(i)].process(rR);
            }
            wetL = dryL * (1.0f - 0.45f * e2) + rL * (0.20f + 0.75f * e2);
            wetR = dryR * (1.0f - 0.45f * e2) + rR * (0.20f + 0.75f * e2);
            break;
        }

        // 13: STEP CRY (Iconic Zoom S&H stepped resonant filter [sync]! EDIT 1 = rate, EDIT 2 = sensitivity)
        case EffectType::StepCry: {
            const double stepHz = getSyncedLfoHz(e1, 1.2, 18.0);
            const int stepPeriod = std::max(64, static_cast<int>(sampleRate_ / stepHz));
            if (++stepCounter_ >= stepPeriod) {
                stepCounter_ = 0;
                stepHoldVal_ = 0.5f + 0.5f * nextNoise();
            }
            const double freq = 180.0 * std::pow(3800.0 / 180.0, static_cast<double>(stepHoldVal_));
            const double q    = 2.2 + static_cast<double>(e2) * 9.0;
            filtL1_.setBandPass(sampleRate_, freq, q);
            filtR1_.setBandPass(sampleRate_, freq, q);
            wetL = dryL * 0.30f + std::tanh(filtL1_.process(dryL) * 2.2f);
            wetR = dryR * 0.30f + std::tanh(filtR1_.process(dryR) * 2.2f);
            break;
        }

        // 14: PHASER (6-stage allpass swirling phaser [sync]; EDIT 1 = rate, EDIT 2 = resonance)
        case EffectType::Phaser: {
            const double hz = getSyncedLfoHz(e1, 0.1, 7.0);
            lfoPhase_ = std::fmod(lfoPhase_ + hz / sampleRate_, 1.0);
            const float sweep = 0.5f + 0.5f * std::sin(static_cast<float>(kTwoPi * lfoPhase_));
            const float fHz   = 220.0f + sweep * 2600.0f;
            const float a     = (std::tan(static_cast<float>(kPi * fHz / sampleRate_)) - 1.0f) /
                                (std::tan(static_cast<float>(kPi * fHz / sampleRate_)) + 1.0f);
            const float fb = e2 * 0.78f;

            float xL = dryL + phaserFbL_ * fb;
            float xR = dryR + phaserFbR_ * fb;
            for (int i = 0; i < 6; ++i) {
                const float yL = a * xL + apL_[static_cast<size_t>(i)];
                apL_[static_cast<size_t>(i)] = xL - a * yL;
                xL = yL;
                const float yR = a * xR + apR_[static_cast<size_t>(i)];
                apR_[static_cast<size_t>(i)] = xR - a * yR;
                xR = yR;
            }
            phaserFbL_ = std::tanh(xL);
            phaserFbR_ = std::tanh(xR);
            wetL = 0.65f * dryL + 0.65f * xL;
            wetR = 0.65f * dryR - 0.65f * xR; // stereo phase spread
            break;
        }

        // 15: DIMENSION (Stereo width enhancer; EDIT 1 = rise level/width, EDIT 2 = tone)
        case EffectType::Dimension: {
            const float dL = readDelay(delayL_, delayWrite_, static_cast<float>(0.011 * sampleRate_));
            const float dR = readDelay(delayR_, delayWrite_, static_cast<float>(0.017 * sampleRate_));
            const float side = (dL - dR) * (0.4f + e1 * 1.1f);
            const float mid  = 0.5f * (dryL + dryR);
            toneL_.setLowPass(sampleRate_, 1400.0 + e2 * 14000.0, 0.707);
            toneR_.setLowPass(sampleRate_, 1400.0 + e2 * 14000.0, 0.707);
            wetL = toneL_.process(mid + side + 0.35f * e1 * (dR - mid));
            wetR = toneR_.process(mid - side + 0.35f * e1 * (dL - mid));
            break;
        }

        // 16: RING MODULATOR (EDIT 1 = carrier freq, EDIT 2 = balance)
        case EffectType::RingMod: {
            const double freq = 35.0 * std::pow(2600.0 / 35.0, static_cast<double>(e1));
            ringPhase_ = std::fmod(ringPhase_ + freq / sampleRate_, 1.0);
            const float mod = std::sin(static_cast<float>(kTwoPi * ringPhase_));
            wetL = dryL * (1.0f - e2) + (dryL * mod) * e2;
            wetR = dryR * (1.0f - e2) + (dryR * mod) * e2;
            break;
        }

        // 17: HIGH-PASS FILTER (-24 dB/oct resonant HPF; EDIT 1 = cutoff, EDIT 2 = resonance)
        case EffectType::HighPass: {
            const double freq = 35.0 * std::pow(11000.0 / 35.0, static_cast<double>(e1));
            const double q    = 0.707 + static_cast<double>(e2) * 8.0;
            filtL1_.setHighPass(sampleRate_, freq, q);
            filtL2_.setHighPass(sampleRate_, freq, std::max(0.707, q * 0.65));
            filtR1_.setHighPass(sampleRate_, freq, q);
            filtR2_.setHighPass(sampleRate_, freq, std::max(0.707, q * 0.65));
            wetL = std::tanh(filtL2_.process(filtL1_.process(dryL)));
            wetR = std::tanh(filtR2_.process(filtR1_.process(dryR)));
            break;
        }

        // 18: RESONANCE (Envelope-following resonant auto-wah; EDIT 1 = resonance, EDIT 2 = sensitivity)
        case EffectType::Resonance: {
            const float lvl = std::max(std::abs(dryL), std::abs(dryR));
            const float coeff = (lvl > envFollower_) ? 0.04f : 0.0015f;
            envFollower_ += coeff * (lvl - envFollower_);
            const double sweep = std::clamp(static_cast<double>(envFollower_) * (1.5 + e2 * 9.0), 0.0, 1.0);
            const double freq  = 160.0 * std::pow(4500.0 / 160.0, sweep);
            const double q     = 1.2 + static_cast<double>(e1) * 10.5;
            filtL1_.setPeak(sampleRate_, freq, q, 14.0 * e1);
            filtR1_.setPeak(sampleRate_, freq, q, 14.0 * e1);
            wetL = std::tanh(filtL1_.process(dryL));
            wetR = std::tanh(filtR1_.process(dryR));
            break;
        }

        // 19: COMPRESSOR (EDIT 1 = ratio, EDIT 2 = threshold)
        case EffectType::Compressor: {
            const float lvl = std::max(std::abs(dryL), std::abs(dryR));
            const float coeff = (lvl > envFollower_) ? 0.025f : 0.0008f;
            envFollower_ += coeff * (lvl - envFollower_);

            const float thresh = 0.06f + (1.0f - e2) * 0.65f;
            const float ratio  = 1.5f + e1 * 12.0f;
            float targetGain = 1.0f;
            if (envFollower_ > thresh) {
                const float over = envFollower_ / thresh;
                targetGain = std::pow(over, (1.0f / ratio) - 1.0f);
            }
            compGain_ += 0.02f * (targetGain - compGain_);
            const float makeup = 1.0f + e2 * 1.15f;
            wetL = std::tanh(dryL * compGain_ * makeup);
            wetR = std::tanh(dryR * compGain_ * makeup);
            break;
        }

        // 20: AUTO PAN (EDIT 1 = rate [sync], EDIT 2 = width)
        case EffectType::AutoPan: {
            const double hz = getSyncedLfoHz(e1, 0.25, 10.0);
            lfoPhase_ = std::fmod(lfoPhase_ + hz / sampleRate_, 1.0);
            const float pan = std::sin(static_cast<float>(kTwoPi * lfoPhase_)) * e2;
            const float gL = std::cos((pan + 1.0f) * 0.25f * static_cast<float>(kPi)) * 1.35f;
            const float gR = std::sin((pan + 1.0f) * 0.25f * static_cast<float>(kPi)) * 1.35f;
            wetL = dryL * gL;
            wetR = dryR * gR;
            break;
        }

        // 21: EXCITER (High-frequency harmonic enhancer; EDIT 1 = sensitivity, EDIT 2 = frequency)
        case EffectType::Exciter: {
            const double freq = 1800.0 + static_cast<double>(e2) * 6500.0;
            filtL1_.setHighPass(sampleRate_, freq, 0.8);
            filtR1_.setHighPass(sampleRate_, freq, 0.8);
            const float hiL = filtL1_.process(dryL);
            const float hiR = filtR1_.process(dryR);
            const float drive = 1.2f + e1 * 6.0f;
            const float harmL = std::tanh(hiL * drive) - hiL * 0.5f;
            const float harmR = std::tanh(hiR * drive) - hiR * 0.5f;
            wetL = std::tanh(dryL + harmL * (0.25f + e1 * 0.9f));
            wetR = std::tanh(dryR + harmR * (0.25f + e1 * 0.9f));
            break;
        }
    }

    if (++delayWrite_ >= bufSize) delayWrite_ = 0;
    prevEdit1_ = edit1_;

    left  = dryL + smoothBypass_ * (wetL - dryL);
    right = dryR + smoothBypass_ * (wetR - dryR);
}

} // namespace k77
