#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace k77 {

struct PreviewClipInfo {
    bool        loaded        = false;
    std::string fileName;
    double      sampleRate    = 0.0;
    int         numChannels   = 0;
    int         bitsPerSample = 0;
    double      durationSec   = 0.0;
    std::vector<float> waveformPeaks; // 256 normalized peak bins [0..1]
};

/**
 * Lightweight, ASIO-safe sample preview player.
 * Mixes directly into MainComponent's existing AudioIODeviceCallback so audio
 * files in the Import Audio browser can be auditioned reliably with ASIO,
 * WASAPI, or DirectSound without opening a second audio device.
 */
class AudioPreviewPlayer {
public:
    AudioPreviewPlayer();

    bool loadFile(const juce::File& file, bool autoPlay);
    void play(double normalizedStartPos = 0.0);
    void stop();
    void clear();

    void  setVolume(float vol01);
    float getVolume() const { return volume_.load(std::memory_order_acquire); }

    bool   isPlaying() const { return playing_.load(std::memory_order_acquire); }
    double getProgress01() const;
    PreviewClipInfo getClipInfo() const;

    /**
     * Real-time audio-thread safe stereo mixer. Adds preview audio into outL/outR.
     */
    void mixIntoOutput(float* outL, float* outR, int numSamples, double deviceSampleRate);

private:
    struct ClipData {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        PreviewClipInfo info;
    };

    juce::AudioFormatManager formatManager_;

    mutable std::mutex mutex_;
    std::shared_ptr<const ClipData> clip_;
    double playPosFrames_ = 0.0;

    std::atomic<bool>  playing_{false};
    std::atomic<float> volume_{0.85f};
};

} // namespace k77
