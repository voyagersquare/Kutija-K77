#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace k77 {

/**
 * Native Windows WASAPI Loopback Capture ("What U Hear" / System Audio).
 * Captures internal computer audio from the default Windows playback device
 * (YouTube, Spotify, browser, media players, DAWs, etc.) on a dedicated thread
 * so it works simultaneously even when Kutija K-77 uses an ASIO, WASAPI, or
 * DirectSound output driver.
 */
class SystemAudioLoopback {
public:
    SystemAudioLoopback();
    ~SystemAudioLoopback();

    bool start();
    void stop();

    bool isRunning() const { return running_.load(std::memory_order_acquire); }
    double getCaptureSampleRate() const { return captureSampleRate_.load(std::memory_order_acquire); }
    std::string getLastError() const;

    /**
     * Real-time audio-thread safe stereo reader with linear sample-rate conversion
     * from the Windows mix rate (typically 48 kHz) to targetSampleRate.
     */
    void readStereo(float* dstL, float* dstR, int numSamples, double targetSampleRate);

private:
    void captureThreadMain();
    void pushFrames(const float* srcL, const float* srcR, int numFrames);
    void clearFifo();

    static constexpr int kFifoCapacity = 65536;

    std::atomic<bool>   running_{false};
    std::atomic<double> captureSampleRate_{48000.0};
    std::thread         captureThread_;

    mutable std::mutex  errMutex_;
    std::string         lastError_;

    juce::AbstractFifo  fifo_{kFifoCapacity};
    std::vector<float>  ringL_;
    std::vector<float>  ringR_;

    // Audio-thread resampler state
    double resampPhase_ = 0.0;
    float  curL_        = 0.0f;
    float  curR_        = 0.0f;
    float  nextL_       = 0.0f;
    float  nextR_       = 0.0f;
    bool   haveSample_  = false;
};

} // namespace k77
