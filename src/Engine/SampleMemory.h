#pragma once
#include "Types.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <memory>
#include <mutex>
#include <vector>

namespace k77 {

struct SampleSlot {
    bool        occupied   = false;
    bool        isStereo   = false;
    SampleGrade grade      = SampleGrade::HiFi_32k;
    double      sampleRate = 32000.0;
    std::string name;
    juce::AudioBuffer<float> audio; // 1 or 2 channels at native grade sampleRate

    int numFrames() const { return occupied ? audio.getNumSamples() : 0; }
    int numChannels() const { return occupied ? audio.getNumChannels() : 0; }

    // Memory units consumed in authentic ST-224 RAM accounting
    int64_t memoryUnits() const {
        if (!occupied) return 0;
        return static_cast<int64_t>(audio.getNumSamples()) * (isStereo ? 2 : 1);
    }

    double durationSeconds() const {
        return (occupied && sampleRate > 0.0) ? (audio.getNumSamples() / sampleRate) : 0.0;
    }
};

class SampleMemory {
public:
    SampleMemory();

    // 18-bit A/D converter modeling (quantization + warm 90s soft saturation)
    static float process18BitADC(float x, bool enabled);
    static float process18BitDAC(float x, bool enabled);

    // Slot access (thread-safe via shared_ptr snapshot for lock-free audio reads)
    std::shared_ptr<const SampleSlot> getSlot(int index) const;
    int findFirstFreeSlot() const;

    // Memory capacity accounting
    int64_t getUsedMemoryUnits() const;
    int64_t getFreeMemoryUnits(bool extendedMemory) const;
    double  getRemainingSeconds(SampleGrade grade, bool stereo, bool extendedMemory) const;
    int     getUsedPercent(bool extendedMemory) const;

    // Store raw recorded/resampled audio (converts from srcSampleRate -> grade rate + 18-bit ADC)
    int storeAudio(int preferredSlot,
                   const juce::AudioBuffer<float>& src,
                   double srcSampleRate,
                   SampleGrade targetGrade,
                   bool stereo,
                   const std::string& name,
                   bool apply18BitAdc,
                   bool extendedMemory);

    // Directly store already-converted native-grade audio (used by SmartMedia load & demo kit)
    bool storeNativeSlot(int slotIndex,
                         juce::AudioBuffer<float>&& nativeAudio,
                         SampleGrade grade,
                         bool stereo,
                         const std::string& name);

    // WAV / AIFF / FLAC import & WAV export
    int  importAudioFile(const juce::File& file,
                         int preferredSlot,
                         SampleGrade targetGrade,
                         bool stereo,
                         bool apply18BitAdc,
                         bool extendedMemory);
    bool exportSlotToWav(int slotIndex, const juce::File& outFile) const;

    // Sample editing operations
    bool eraseSlot(int slotIndex);
    bool optimizeSlot(int slotIndex, int startFrame, int endFrame);

    // Offline WSOLA time-stretch (for Auto Sync without pitch shift)
    int timeStretchSlot(int srcSlotIndex,
                        int dstSlotIndex,
                        double stretchRatio, // >1.0 = slower/longer, <1.0 = faster/shorter
                        bool extendedMemory);

    // Estimate BPM of a loop sample via autocorrelation/duration heuristics (60..190 BPM)
    float estimateLoopBpm(int slotIndex, int startFrame, int endFrame) const;

    // Populate 16 vintage synthesized 90s demo samples (slots 0..15)
    void loadFactoryDemoSamples();
    void clearAll();

private:
    static juce::AudioBuffer<float> resampleBuffer(const juce::AudioBuffer<float>& src,
                                                   double srcRate,
                                                   double dstRate,
                                                   bool dstStereo,
                                                   bool apply18BitAdc);

    mutable std::mutex mutex_;
    std::array<std::shared_ptr<const SampleSlot>, kMaxSampleSlots> slots_;
    juce::AudioFormatManager formatManager_;
};

} // namespace k77
