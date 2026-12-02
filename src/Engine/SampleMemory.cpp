#include "SampleMemory.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace k77 {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
}

SampleMemory::SampleMemory() {
    formatManager_.registerBasicFormats();
    for (auto& s : slots_) {
        s = std::make_shared<SampleSlot>();
    }
}

float SampleMemory::process18BitADC(float x, bool enabled) {
    if (!enabled) return x;
    // Gentle warm late-90s analog input stage soft clip
    const float driven = std::tanh(x * 1.06f) / 0.992f;
    // 18-bit signed quantization (2^17 = 131072 levels per polarity)
    constexpr float levels = 131072.0f;
    return std::round(std::clamp(driven, -1.0f, 1.0f) * levels) / levels;
}

float SampleMemory::process18BitDAC(float x, bool enabled) {
    if (!enabled) return x;
    constexpr float levels = 131072.0f;
    const float q = std::round(std::clamp(x, -1.0f, 1.0f) * levels) / levels;
    // Subtle analog output warmth
    return std::tanh(q * 1.04f);
}

std::shared_ptr<const SampleSlot> SampleMemory::getSlot(int index) const {
    if (index < 0 || index >= kMaxSampleSlots) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    return slots_[static_cast<size_t>(index)];
}

int SampleMemory::findFirstFreeSlot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (int i = 0; i < kMaxSampleSlots; ++i) {
        if (!slots_[static_cast<size_t>(i)]->occupied)
            return i;
    }
    return -1;
}

int64_t SampleMemory::getUsedMemoryUnits() const {
    std::lock_guard<std::mutex> lock(mutex_);
    int64_t used = 0;
    for (const auto& s : slots_) {
        if (s && s->occupied)
            used += s->memoryUnits();
    }
    return used;
}

int64_t SampleMemory::getFreeMemoryUnits(bool extendedMemory) const {
    const int64_t cap = extendedMemory ? (kAuthenticRamUnits * 32) : kAuthenticRamUnits;
    return std::max<int64_t>(0, cap - getUsedMemoryUnits());
}

double SampleMemory::getRemainingSeconds(SampleGrade grade, bool stereo, bool extendedMemory) const {
    const int64_t freeUnits = getFreeMemoryUnits(extendedMemory);
    const double rate = gradeToSampleRate(grade);
    const double chMul = stereo ? 2.0 : 1.0;
    return static_cast<double>(freeUnits) / (rate * chMul);
}

int SampleMemory::getUsedPercent(bool extendedMemory) const {
    const int64_t cap = extendedMemory ? (kAuthenticRamUnits * 32) : kAuthenticRamUnits;
    const double pct = 100.0 * static_cast<double>(getUsedMemoryUnits()) / static_cast<double>(cap);
    return std::clamp(static_cast<int>(std::round(pct)), 0, 100);
}

juce::AudioBuffer<float> SampleMemory::resampleBuffer(const juce::AudioBuffer<float>& src,
                                                      double srcRate,
                                                      double dstRate,
                                                      bool dstStereo,
                                                      bool apply18BitAdc) {
    const int srcFrames = src.getNumSamples();
    const int srcCh = std::max(1, src.getNumChannels());
    const int dstCh = dstStereo ? 2 : 1;

    if (srcFrames <= 0 || srcRate <= 0.0 || dstRate <= 0.0)
        return juce::AudioBuffer<float>(dstCh, 0);

    const double ratio = srcRate / dstRate;
    const int dstFrames = std::max(1, static_cast<int>(std::floor(srcFrames / ratio)));
    juce::AudioBuffer<float> dst(dstCh, dstFrames);

    // Simple gentle pre-decimation 1-pole LPF to emulate ST-224 anti-aliasing filter (keeps gritty character!)
    const double cutoff = std::min(dstRate * 0.44, srcRate * 0.48);
    const double alpha = std::clamp(1.0 - std::exp(-kTwoPi * cutoff / srcRate), 0.05, 1.0);

    juce::AudioBuffer<float> filtered(dstCh, srcFrames);
    for (int ch = 0; ch < dstCh; ++ch) {
        float lp = 0.0f;
        const float* in0 = src.getReadPointer(0);
        const float* in1 = (srcCh > 1) ? src.getReadPointer(1) : in0;
        float* fOut = filtered.getWritePointer(ch);
        for (int i = 0; i < srcFrames; ++i) {
            float sample = 0.0f;
            if (!dstStereo && srcCh > 1)
                sample = 0.5f * (in0[i] + in1[i]);
            else
                sample = (ch == 0) ? in0[i] : in1[i];
            lp += static_cast<float>(alpha) * (sample - lp);
            fOut[i] = lp;
        }
    }

    for (int ch = 0; ch < dstCh; ++ch) {
        const float* fIn = filtered.getReadPointer(ch);
        float* out = dst.getWritePointer(ch);
        for (int i = 0; i < dstFrames; ++i) {
            const double pos = i * ratio;
            const int i0 = std::min(srcFrames - 1, static_cast<int>(pos));
            const int i1 = std::min(srcFrames - 1, i0 + 1);
            const float frac = static_cast<float>(pos - i0);
            const float v = fIn[i0] + frac * (fIn[i1] - fIn[i0]);
            out[i] = process18BitADC(v, apply18BitAdc);
        }
    }
    return dst;
}

int SampleMemory::storeAudio(int preferredSlot,
                             const juce::AudioBuffer<float>& src,
                             double srcSampleRate,
                             SampleGrade targetGrade,
                             bool stereo,
                             const std::string& name,
                             bool apply18BitAdc,
                             bool extendedMemory) {
    int slotIdx = preferredSlot;
    if (slotIdx < 0 || slotIdx >= kMaxSampleSlots)
        slotIdx = findFirstFreeSlot();
    if (slotIdx < 0) return -1;

    const double dstRate = gradeToSampleRate(targetGrade);
    auto converted = resampleBuffer(src, srcSampleRate, dstRate, stereo, apply18BitAdc);

    // Enforce authentic ST-224 max single sample length (half total memory) unless extendedMemory
    int maxFrames = static_cast<int>(gradeMaxSecondsMono(targetGrade) * dstRate) / (stereo ? 2 : 1);
    if (extendedMemory) maxFrames *= 8;

    const int64_t availUnits = getFreeMemoryUnits(extendedMemory) +
                               (getSlot(slotIdx) ? getSlot(slotIdx)->memoryUnits() : 0);
    const int maxByRam = static_cast<int>(availUnits / (stereo ? 2 : 1));
    const int allowedFrames = std::min(maxFrames, std::max(0, maxByRam));

    if (allowedFrames <= 0) return -1;
    if (converted.getNumSamples() > allowedFrames) {
        converted.setSize(converted.getNumChannels(), allowedFrames, true, false, true);
    }

    auto slot = std::make_shared<SampleSlot>();
    slot->occupied   = true;
    slot->isStereo   = stereo;
    slot->grade      = targetGrade;
    slot->sampleRate = dstRate;
    slot->name       = name;
    slot->audio      = std::move(converted);

    std::lock_guard<std::mutex> lock(mutex_);
    slots_[static_cast<size_t>(slotIdx)] = slot;
    return slotIdx;
}

bool SampleMemory::storeNativeSlot(int slotIndex,
                                   juce::AudioBuffer<float>&& nativeAudio,
                                   SampleGrade grade,
                                   bool stereo,
                                   const std::string& name) {
    if (slotIndex < 0 || slotIndex >= kMaxSampleSlots) return false;
    auto slot = std::make_shared<SampleSlot>();
    slot->occupied   = nativeAudio.getNumSamples() > 0;
    slot->isStereo   = stereo && (nativeAudio.getNumChannels() >= 2);
    slot->grade      = grade;
    slot->sampleRate = gradeToSampleRate(grade);
    slot->name       = name;
    slot->audio      = std::move(nativeAudio);

    std::lock_guard<std::mutex> lock(mutex_);
    slots_[static_cast<size_t>(slotIndex)] = slot;
    return true;
}

int SampleMemory::importAudioFile(const juce::File& file,
                                  int preferredSlot,
                                  SampleGrade targetGrade,
                                  bool stereo,
                                  bool apply18BitAdc,
                                  bool extendedMemory) {
    if (!file.existsAsFile()) return -1;
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager_.createReaderFor(file));
    if (!reader || reader->lengthInSamples <= 0) return -1;

    // Limit read to 120 seconds safety cap
    const int maxRead = static_cast<int>(std::min<juce::int64>(
        reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 120.0)));
    const int ch = std::clamp(static_cast<int>(reader->numChannels), 1, 2);
    juce::AudioBuffer<float> temp(ch, maxRead);
    reader->read(&temp, 0, maxRead, 0, true, ch > 1);

    return storeAudio(preferredSlot, temp, reader->sampleRate, targetGrade,
                      stereo && ch > 1, file.getFileNameWithoutExtension().toStdString(),
                      apply18BitAdc, extendedMemory);
}

bool SampleMemory::exportSlotToWav(int slotIndex, const juce::File& outFile) const {
    auto slot = getSlot(slotIndex);
    if (!slot || !slot->occupied || slot->numFrames() <= 0) return false;

    outFile.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(outFile.createOutputStream());
    if (!stream) return false;

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(), slot->sampleRate,
                            static_cast<unsigned int>(slot->numChannels()),
                            16, {}, 0));
    if (!writer) return false;
    stream.release(); // owned by writer
    return writer->writeFromAudioSampleBuffer(slot->audio, 0, slot->numFrames());
}

bool SampleMemory::eraseSlot(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= kMaxSampleSlots) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    slots_[static_cast<size_t>(slotIndex)] = std::make_shared<SampleSlot>();
    return true;
}

bool SampleMemory::optimizeSlot(int slotIndex, int startFrame, int endFrame) {
    auto oldSlot = getSlot(slotIndex);
    if (!oldSlot || !oldSlot->occupied) return false;

    const int total = oldSlot->numFrames();
    const int s = std::clamp(startFrame, 0, std::max(0, total - 1));
    const int e = (endFrame <= 0 || endFrame > total) ? total : std::max(s + 1, endFrame);
    const int newLen = e - s;
    if (newLen <= 0) return false;

    juce::AudioBuffer<float> trimmed(oldSlot->numChannels(), newLen);
    for (int ch = 0; ch < oldSlot->numChannels(); ++ch) {
        trimmed.copyFrom(ch, 0, oldSlot->audio, ch, s, newLen);
    }

    auto updated = std::make_shared<SampleSlot>();
    updated->occupied   = true;
    updated->isStereo   = oldSlot->isStereo;
    updated->grade      = oldSlot->grade;
    updated->sampleRate = oldSlot->sampleRate;
    updated->name       = oldSlot->name;
    updated->audio      = std::move(trimmed);

    std::lock_guard<std::mutex> lock(mutex_);
    slots_[static_cast<size_t>(slotIndex)] = updated;
    return true;
}

int SampleMemory::timeStretchSlot(int srcSlotIndex, int dstSlotIndex,
                                  double stretchRatio, bool extendedMemory) {
    auto src = getSlot(srcSlotIndex);
    if (!src || !src->occupied || src->numFrames() < 256) return -1;

    stretchRatio = std::clamp(stretchRatio, 0.45, 2.25);
    const int inLen = src->numFrames();
    const int outLen = std::max(256, static_cast<int>(std::round(inLen * stretchRatio)));
    const int chCount = src->numChannels();

    // WSOLA overlap-add pitch-preserving time stretch (vintage 90s granular charm!)
    const int winLen = std::clamp(static_cast<int>(src->sampleRate * 0.036), 256, 1024);
    const int hopOut = winLen / 2;
    const double hopInF = hopOut / stretchRatio;
    const int searchRange = winLen / 4;

    juce::AudioBuffer<float> out(chCount, outLen);
    out.clear();
    std::vector<float> norm(static_cast<size_t>(outLen), 0.0f);

    std::vector<float> hann(static_cast<size_t>(winLen));
    for (int i = 0; i < winLen; ++i)
        hann[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(static_cast<float>(kTwoPi * i / (winLen - 1))));

    double readPos = 0.0;
    int prevBestIn = 0;
    const float* refCh = src->audio.getReadPointer(0);

    for (int writePos = 0; writePos + winLen <= outLen; writePos += hopOut) {
        const int targetIn = std::clamp(static_cast<int>(std::round(readPos)), 0, std::max(0, inLen - winLen));
        int bestIn = targetIn;

        if (writePos > 0) {
            const int refPos = std::clamp(prevBestIn + hopOut, 0, std::max(0, inLen - winLen));
            float bestCorr = -1e30f;
            const int sLo = std::max(0, targetIn - searchRange);
            const int sHi = std::min(std::max(0, inLen - winLen), targetIn + searchRange);
            for (int cand = sLo; cand <= sHi; cand += 4) {
                float corr = 0.0f;
                for (int k = 0; k < winLen; k += 4) {
                    corr += refCh[refPos + k] * refCh[cand + k];
                }
                if (corr > bestCorr) {
                    bestCorr = corr;
                    bestIn = cand;
                }
            }
        }
        prevBestIn = bestIn;

        for (int i = 0; i < winLen; ++i) {
            const float w = hann[static_cast<size_t>(i)];
            norm[static_cast<size_t>(writePos + i)] += w;
            for (int ch = 0; ch < chCount; ++ch) {
                out.addSample(ch, writePos + i, src->audio.getSample(ch, bestIn + i) * w);
            }
        }
        readPos += hopInF;
    }

    for (int i = 0; i < outLen; ++i) {
        const float n = norm[static_cast<size_t>(i)];
        if (n > 1e-4f) {
            for (int ch = 0; ch < chCount; ++ch)
                out.setSample(ch, i, out.getSample(ch, i) / n);
        }
    }

    return storeAudio(dstSlotIndex, out, src->sampleRate, src->grade,
                      src->isStereo, src->name + "_TS", true, extendedMemory);
}

float SampleMemory::estimateLoopBpm(int slotIndex, int startFrame, int endFrame) const {
    auto s = getSlot(slotIndex);
    if (!s || !s->occupied || s->sampleRate <= 0.0) return 120.0f;
    const int total = s->numFrames();
    const int a = std::clamp(startFrame, 0, std::max(0, total - 1));
    const int b = (endFrame <= 0 || endFrame > total) ? total : std::max(a + 1, endFrame);
    const double dur = (b - a) / s->sampleRate;
    if (dur < 0.25) return 120.0f;

    // Find power-of-two beat count (1, 2, 4, 8, 16) that places BPM closest to [75..160]
    double bestBpm = 120.0;
    double bestDist = 1e9;
    for (int beats : {1, 2, 4, 8, 16, 32}) {
        const double bpm = (60.0 * beats) / dur;
        if (bpm >= 55.0 && bpm <= 210.0) {
            const double dist = std::abs(bpm - 115.0);
            if (dist < bestDist) {
                bestDist = dist;
                bestBpm = bpm;
            }
        }
    }
    return static_cast<float>(std::clamp(bestBpm, 40.0, 250.0));
}

void SampleMemory::clearAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& s : slots_) s = std::make_shared<SampleSlot>();
}

void SampleMemory::loadFactoryDemoSamples() {
    clearAll();
    constexpr double sr = 32000.0;
    std::mt19937 rng(2241999);
    std::uniform_real_distribution<float> noiseDist(-1.0f, 1.0f);

    auto makeMono = [&](int slot, const std::string& name, double sec, auto&& gen) {
        const int n = static_cast<int>(sr * sec);
        juce::AudioBuffer<float> buf(1, n);
        float* p = buf.getWritePointer(0);
        for (int i = 0; i < n; ++i) {
            p[i] = process18BitADC(gen(i, i / sr), true);
        }
        storeNativeSlot(slot, std::move(buf), SampleGrade::HiFi_32k, false, name);
    };

    // 0: Boom-Bap 90s Kick
    makeMono(0, "KICK_99", 0.38, [&](int, double t) {
        const double f = 46.0 + 130.0 * std::exp(-t * 34.0);
        const double env = std::exp(-t * 8.5);
        const double click = std::exp(-t * 140.0) * noiseDist(rng) * 0.35;
        return static_cast<float>(std::tanh((std::sin(kTwoPi * f * t * 0.85) * env + click) * 1.6));
    });

    // 1: Dusty Crunch Snare
    makeMono(1, "SNARE_CR", 0.30, [&](int, double t) {
        const double body = std::sin(kTwoPi * (185.0 + 55.0 * std::exp(-t * 40.0)) * t) * std::exp(-t * 18.0);
        const double snap = noiseDist(rng) * std::exp(-t * 13.0) * 0.85;
        return static_cast<float>(std::tanh((body * 0.8 + snap) * 1.35));
    });

    // 2: Closed Hi-Hat
    float hpPrev = 0.0f;
    makeMono(2, "CH_HAT", 0.11, [&](int, double t) {
        const float n = noiseDist(rng);
        const float hp = n - 0.85f * hpPrev;
        hpPrev = n;
        const float metal = std::sin(static_cast<float>(kTwoPi * 3800.0 * t)) * 0.25f;
        return (hp * 0.7f + metal) * std::exp(static_cast<float>(-t * 42.0));
    });

    // 3: Open Hi-Hat
    hpPrev = 0.0f;
    makeMono(3, "OH_HAT", 0.42, [&](int, double t) {
        const float n = noiseDist(rng);
        const float hp = n - 0.88f * hpPrev;
        hpPrev = n;
        const float ring = std::sin(static_cast<float>(kTwoPi * 4420.0 * t)) * 0.2f;
        return (hp * 0.65f + ring) * std::exp(static_cast<float>(-t * 7.2));
    });

    // 4: Vintage Clap
    makeMono(4, "CLAP_224", 0.32, [&](int, double t) {
        double burst = 0.0;
        for (double d : {0.0, 0.011, 0.022, 0.034}) {
            if (t >= d) burst += std::exp(-(t - d) * 110.0);
        }
        const double tail = (t > 0.030) ? std::exp(-(t - 0.030) * 11.0) * 0.7 : 0.0;
        return static_cast<float>(std::tanh(noiseDist(rng) * (burst * 0.55 + tail) * 1.4));
    });

    // 5: Woody Rimshot
    makeMono(5, "RIMSHOT", 0.12, [&](int, double t) {
        const double s1 = std::sin(kTwoPi * 470.0 * t) * std::exp(-t * 38.0);
        const double s2 = std::sin(kTwoPi * 1680.0 * t) * std::exp(-t * 65.0);
        return static_cast<float>(std::tanh((s1 * 0.7 + s2 * 0.5) * 1.5));
    });

    // 6: Warm 808 Sub Bass (C2)
    makeMono(6, "SUB_BASS", 0.75, [&](int, double t) {
        const double f = 65.41 * (1.0 + 0.12 * std::exp(-t * 35.0));
        const double env = std::min(1.0, t * 200.0) * std::exp(-t * 3.1);
        return static_cast<float>(std::tanh(std::sin(kTwoPi * f * t) * 1.45) * env * 0.9);
    });

    // 7: Dusty Rhodes Minor 9 Chord Stab (Cm9)
    makeMono(7, "RHOD_CM9", 0.95, [&](int, double t) {
        const double freqs[] = {261.63, 311.13, 392.00, 466.16, 587.33};
        double sum = 0.0;
        for (double f : freqs) {
            sum += std::sin(kTwoPi * f * t + 0.3 * std::sin(kTwoPi * f * 2.0 * t) * std::exp(-t * 6.0));
        }
        const double trem = 0.85 + 0.15 * std::sin(kTwoPi * 5.2 * t);
        const double env = std::min(1.0, t * 140.0) * std::exp(-t * 2.6);
        return static_cast<float>(sum * 0.21 * env * trem);
    });

    // 8: Dusty Rhodes F13 Chord Stab (Bank 2 Pad 1)
    makeMono(8, "RHOD_F13", 0.95, [&](int, double t) {
        const double freqs[] = {174.61, 220.00, 311.13, 392.00, 440.00};
        double sum = 0.0;
        for (double f : freqs) sum += std::sin(kTwoPi * f * t);
        const double env = std::min(1.0, t * 120.0) * std::exp(-t * 2.5);
        return static_cast<float>(sum * 0.22 * env);
    });

    // 9: Vinyl Brass Hit
    makeMono(9, "BRASS_HT", 0.45, [&](int, double t) {
        const double freqs[] = {261.63, 329.63, 392.00, 523.25};
        double sum = 0.0;
        for (double f : freqs) {
            const double ph = std::fmod(f * t, 1.0);
            sum += (2.0 * ph - 1.0);
        }
        const double env = std::min(1.0, t * 65.0) * std::exp(-t * 5.5);
        return static_cast<float>(std::tanh(sum * 0.28 * env));
    });

    // 10: Funk Percussion Tom
    makeMono(10, "TOM_LO", 0.35, [&](int, double t) {
        const double f = 92.0 + 75.0 * std::exp(-t * 16.0);
        return static_cast<float>(std::sin(kTwoPi * f * t) * std::exp(-t * 9.0) * 0.9);
    });

    // 11: 1-Bar 120 BPM Breakbeat Loop (exact 2.000s @ 120 BPM!)
    makeMono(11, "BRK_120", 2.0, [&](int, double t) {
        const double beat = std::fmod(t, 0.5);
        const int idx = static_cast<int>(t / 0.25) % 8;
        double s = 0.0;
        // Kick on 0, 5
        if (idx == 0 || idx == 5) {
            const double kt = t - idx * 0.25;
            s += std::sin(kTwoPi * (50.0 + 110.0 * std::exp(-kt * 32.0)) * kt) * std::exp(-kt * 11.0);
        }
        // Snare on 2, 6
        if (idx == 2 || idx == 6) {
            const double st = t - idx * 0.25;
            s += (std::sin(kTwoPi * 195.0 * st) * 0.5 + noiseDist(rng) * 0.7) * std::exp(-st * 16.0);
        }
        // 8th note hats
        const double ht = std::fmod(t, 0.25);
        s += noiseDist(rng) * 0.25 * std::exp(-ht * 35.0) * (beat < 0.05 ? 1.2 : 0.7);
        return static_cast<float>(std::tanh(s * 1.15) * 0.85);
    });

    // 12: Acid Pluck Lead (C3)
    makeMono(12, "SYN_PLK", 0.40, [&](int, double t) {
        const double f = 261.63;
        const double saw = 2.0 * std::fmod(f * t, 1.0) - 1.0;
        const double env = std::exp(-t * 9.5);
        return static_cast<float>(std::tanh(saw * 1.3) * env * 0.75);
    });

    // 13: Formant Vocal Chop ("Ah")
    makeMono(13, "VOX_AH", 0.55, [&](int, double t) {
        const double f0 = 220.0;
        const double a1 = std::sin(kTwoPi * f0 * t) * 0.5;
        const double a2 = std::sin(kTwoPi * 730.0 * t) * 0.35;
        const double a3 = std::sin(kTwoPi * 1090.0 * t) * 0.25;
        const double env = std::min(1.0, t * 40.0) * std::exp(-t * 4.2);
        return static_cast<float>((a1 + a2 + a3) * env * 0.85);
    });

    // 14: 808 Sub Drop FX
    makeMono(14, "SUB_DRP", 0.90, [&](int, double t) {
        const double f = 140.0 * std::exp(-t * 1.8) + 28.0;
        return static_cast<float>(std::sin(kTwoPi * f * t) * std::exp(-t * 2.2) * 0.88);
    });

    // 15: Lo-Fi Vinyl Scratch / Crackle FX (stored at 8 kHz Lo-Fi grade!)
    {
        constexpr double lofiSr = 8000.0;
        const int n = static_cast<int>(lofiSr * 0.65);
        juce::AudioBuffer<float> buf(1, n);
        float* p = buf.getWritePointer(0);
        for (int i = 0; i < n; ++i) {
            const double t = i / lofiSr;
            const double chirp = std::sin(kTwoPi * (350.0 + 950.0 * std::sin(kTwoPi * 4.5 * t)) * t);
            const double crackle = (noiseDist(rng) > 0.985f) ? noiseDist(rng) * 0.9 : noiseDist(rng) * 0.08;
            p[i] = process18BitADC(static_cast<float>((chirp * 0.55 + crackle) * std::exp(-t * 2.5)), true);
        }
        storeNativeSlot(15, std::move(buf), SampleGrade::LoFi_8k, false, "VINYL_FX");
    }
}

} // namespace k77
