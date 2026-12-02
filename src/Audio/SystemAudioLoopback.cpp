#include "SystemAudioLoopback.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <mmdeviceapi.h>
  #include <audioclient.h>
  #include <mmreg.h>
#endif

namespace k77 {

SystemAudioLoopback::SystemAudioLoopback()
    : ringL_(static_cast<size_t>(kFifoCapacity), 0.0f),
      ringR_(static_cast<size_t>(kFifoCapacity), 0.0f) {}

SystemAudioLoopback::~SystemAudioLoopback() {
    stop();
}

std::string SystemAudioLoopback::getLastError() const {
    std::lock_guard<std::mutex> lock(errMutex_);
    return lastError_;
}

void SystemAudioLoopback::clearFifo() {
    fifo_.reset();
    resampPhase_ = 0.0;
    curL_ = curR_ = nextL_ = nextR_ = 0.0f;
    haveSample_ = false;
}

bool SystemAudioLoopback::start() {
    if (running_.load(std::memory_order_acquire)) return true;

#ifdef _WIN32
    clearFifo();
    {
        std::lock_guard<std::mutex> lock(errMutex_);
        lastError_.clear();
    }
    running_.store(true, std::memory_order_release);
    captureThread_ = std::thread([this] { captureThreadMain(); });
    return true;
#else
    {
        std::lock_guard<std::mutex> lock(errMutex_);
        lastError_ = "PC Audio Loopback requires Windows WASAPI";
    }
    return false;
#endif
}

void SystemAudioLoopback::stop() {
    running_.store(false, std::memory_order_release);
    if (captureThread_.joinable()) {
        captureThread_.join();
    }
    clearFifo();
}

void SystemAudioLoopback::pushFrames(const float* srcL, const float* srcR, int numFrames) {
    if (numFrames <= 0) return;

    // Prevent excessive latency accumulation if audio callback paused
    const int ready = fifo_.getNumReady();
    if (ready + numFrames > kFifoCapacity - 256) {
        const int drop = std::min(ready, (ready + numFrames) - (kFifoCapacity / 4));
        fifo_.finishedRead(drop);
    }

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    fifo_.prepareToWrite(numFrames, start1, size1, start2, size2);
    if (size1 > 0) {
        std::memcpy(ringL_.data() + start1, srcL, static_cast<size_t>(size1) * sizeof(float));
        std::memcpy(ringR_.data() + start1, srcR, static_cast<size_t>(size1) * sizeof(float));
    }
    if (size2 > 0) {
        std::memcpy(ringL_.data() + start2, srcL + size1, static_cast<size_t>(size2) * sizeof(float));
        std::memcpy(ringR_.data() + start2, srcR + size1, static_cast<size_t>(size2) * sizeof(float));
    }
    fifo_.finishedWrite(size1 + size2);
}

void SystemAudioLoopback::readStereo(float* dstL, float* dstR, int numSamples, double targetSampleRate) {
    if (!dstL || !dstR || numSamples <= 0) return;

    if (!running_.load(std::memory_order_acquire)) {
        std::fill(dstL, dstL + numSamples, 0.0f);
        std::fill(dstR, dstR + numSamples, 0.0f);
        return;
    }

    // Keep latency low (< ~120ms) if loopback thread ran slightly ahead
    const double srcRate = std::max(8000.0, captureSampleRate_.load(std::memory_order_acquire));
    const int maxBuffered = static_cast<int>(srcRate * 0.14);
    const int currentlyReady = fifo_.getNumReady();
    if (currentlyReady > maxBuffered) {
        const int skip = currentlyReady - static_cast<int>(srcRate * 0.04);
        if (skip > 0) fifo_.finishedRead(skip);
    }

    auto popOne = [this](float& outL, float& outR) -> bool {
        int s1 = 0, sz1 = 0, s2 = 0, sz2 = 0;
        fifo_.prepareToRead(1, s1, sz1, s2, sz2);
        if (sz1 > 0) {
            outL = ringL_[static_cast<size_t>(s1)];
            outR = ringR_[static_cast<size_t>(s1)];
            fifo_.finishedRead(1);
            return true;
        }
        return false;
    };

    const double ratio = srcRate / std::max(8000.0, targetSampleRate);

    if (!haveSample_) {
        if (popOne(curL_, curR_)) {
            if (!popOne(nextL_, nextR_)) {
                nextL_ = curL_;
                nextR_ = curR_;
            }
            haveSample_ = true;
            resampPhase_ = 0.0;
        }
    }

    for (int i = 0; i < numSamples; ++i) {
        if (!haveSample_) {
            dstL[i] = 0.0f;
            dstR[i] = 0.0f;
            continue;
        }

        const float frac = static_cast<float>(std::clamp(resampPhase_, 0.0, 1.0));
        dstL[i] = curL_ + frac * (nextL_ - curL_);
        dstR[i] = curR_ + frac * (nextR_ - curR_);

        resampPhase_ += ratio;
        while (resampPhase_ >= 1.0) {
            resampPhase_ -= 1.0;
            curL_ = nextL_;
            curR_ = nextR_;
            if (!popOne(nextL_, nextR_)) {
                // No new WASAPI packets right now (Windows silent) -> fade smoothly to zero
                nextL_ *= 0.85f;
                nextR_ *= 0.85f;
                if (std::abs(curL_) < 1e-5f && std::abs(curR_) < 1e-5f &&
                    std::abs(nextL_) < 1e-5f && std::abs(nextR_) < 1e-5f) {
                    curL_ = curR_ = nextL_ = nextR_ = 0.0f;
                    haveSample_ = false;
                    resampPhase_ = 0.0;
                    break;
                }
            }
        }
    }
}

void SystemAudioLoopback::captureThreadMain() {
#ifdef _WIN32
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInitHere = SUCCEEDED(hrCom);

    std::vector<float> tmpL;
    std::vector<float> tmpR;

    while (running_.load(std::memory_order_acquire)) {
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device               = nullptr;
        IAudioClient* audioClient       = nullptr;
        IAudioCaptureClient* capClient  = nullptr;
        WAVEFORMATEX* pwfx              = nullptr;

        auto releaseAll = [&]() {
            if (audioClient) audioClient->Stop();
            if (capClient)   { capClient->Release(); capClient = nullptr; }
            if (audioClient) { audioClient->Release(); audioClient = nullptr; }
            if (device)      { device->Release(); device = nullptr; }
            if (enumerator)  { enumerator->Release(); enumerator = nullptr; }
            if (pwfx)        { CoTaskMemFree(pwfx); pwfx = nullptr; }
        };

        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
        if (FAILED(hr) || !enumerator) {
            std::lock_guard<std::mutex> lock(errMutex_);
            lastError_ = "Failed to initialize Windows Audio enumerator";
            releaseAll();
            break;
        }

        hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        if (FAILED(hr) || !device) {
            std::lock_guard<std::mutex> lock(errMutex_);
            lastError_ = "No default Windows playback device found";
            releaseAll();
            Sleep(250);
            continue;
        }

        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(&audioClient));
        if (FAILED(hr) || !audioClient) {
            releaseAll();
            Sleep(250);
            continue;
        }

        hr = audioClient->GetMixFormat(&pwfx);
        if (FAILED(hr) || !pwfx) {
            releaseAll();
            Sleep(250);
            continue;
        }

        captureSampleRate_.store(static_cast<double>(pwfx->nSamplesPerSec), std::memory_order_release);

        bool isFloat = (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
        bool isPcm   = (pwfx->wFormatTag == WAVE_FORMAT_PCM);
        if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
            static constexpr GUID kSubformatIeeeFloat = {
                0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
            };
            static constexpr GUID kSubformatPcm = {
                0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
            };
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(pwfx);
            if (IsEqualGUID(ext->SubFormat, kSubformatIeeeFloat)) isFloat = true;
            else if (IsEqualGUID(ext->SubFormat, kSubformatPcm))  isPcm   = true;
        }

        const int channels = std::max(1, static_cast<int>(pwfx->nChannels));
        const int bits     = static_cast<int>(pwfx->wBitsPerSample);

        // Initialize shared-mode WASAPI loopback capture (100ms ring)
        hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_LOOPBACK,
                                     1000000,
                                     0,
                                     pwfx,
                                     nullptr);
        if (FAILED(hr)) {
            std::lock_guard<std::mutex> lock(errMutex_);
            lastError_ = "WASAPI Loopback Initialize failed";
            releaseAll();
            Sleep(300);
            continue;
        }

        hr = audioClient->GetService(__uuidof(IAudioCaptureClient),
                                     reinterpret_cast<void**>(&capClient));
        if (FAILED(hr) || !capClient) {
            releaseAll();
            Sleep(250);
            continue;
        }

        hr = audioClient->Start();
        if (FAILED(hr)) {
            releaseAll();
            Sleep(250);
            continue;
        }

        while (running_.load(std::memory_order_acquire)) {
            UINT32 packetLength = 0;
            hr = capClient->GetNextPacketSize(&packetLength);
            if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) {
                // Default Windows output device changed -> reconnect cleanly
                break;
            }

            if (packetLength == 0) {
                Sleep(4);
                continue;
            }

            while (packetLength > 0 && running_.load(std::memory_order_acquire)) {
                BYTE*  data      = nullptr;
                UINT32 numFrames = 0;
                DWORD  flags     = 0;

                hr = capClient->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr);
                if (FAILED(hr)) break;

                const int n = static_cast<int>(numFrames);
                if (n > 0) {
                    tmpL.resize(static_cast<size_t>(n));
                    tmpR.resize(static_cast<size_t>(n));

                    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || data == nullptr) {
                        std::fill(tmpL.begin(), tmpL.end(), 0.0f);
                        std::fill(tmpR.begin(), tmpR.end(), 0.0f);
                    } else if (isFloat && bits == 32) {
                        const float* f = reinterpret_cast<const float*>(data);
                        for (int i = 0; i < n; ++i) {
                            const float l = f[i * channels];
                            const float r = (channels >= 2) ? f[i * channels + 1] : l;
                            tmpL[static_cast<size_t>(i)] = l;
                            tmpR[static_cast<size_t>(i)] = r;
                        }
                    } else if (isPcm && bits == 16) {
                        const int16_t* s = reinterpret_cast<const int16_t*>(data);
                        constexpr float kScale = 1.0f / 32768.0f;
                        for (int i = 0; i < n; ++i) {
                            const float l = static_cast<float>(s[i * channels]) * kScale;
                            const float r = (channels >= 2) ? static_cast<float>(s[i * channels + 1]) * kScale : l;
                            tmpL[static_cast<size_t>(i)] = l;
                            tmpR[static_cast<size_t>(i)] = r;
                        }
                    } else if (isPcm && bits == 32) {
                        const int32_t* s = reinterpret_cast<const int32_t*>(data);
                        constexpr float kScale = 1.0f / 2147483648.0f;
                        for (int i = 0; i < n; ++i) {
                            const float l = static_cast<float>(s[i * channels]) * kScale;
                            const float r = (channels >= 2) ? static_cast<float>(s[i * channels + 1]) * kScale : l;
                            tmpL[static_cast<size_t>(i)] = l;
                            tmpR[static_cast<size_t>(i)] = r;
                        }
                    } else if (isPcm && bits == 24) {
                        constexpr float kScale = 1.0f / 8388608.0f;
                        const int frameBytes = channels * 3;
                        for (int i = 0; i < n; ++i) {
                            auto read24 = [](const BYTE* p) -> float {
                                int32_t v = (static_cast<int32_t>(p[0])) |
                                            (static_cast<int32_t>(p[1]) << 8) |
                                            (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16);
                                return static_cast<float>(v) * kScale;
                            };
                            const BYTE* fp = data + i * frameBytes;
                            const float l = read24(fp);
                            const float r = (channels >= 2) ? read24(fp + 3) : l;
                            tmpL[static_cast<size_t>(i)] = l;
                            tmpR[static_cast<size_t>(i)] = r;
                        }
                    } else {
                        std::fill(tmpL.begin(), tmpL.end(), 0.0f);
                        std::fill(tmpR.begin(), tmpR.end(), 0.0f);
                    }

                    pushFrames(tmpL.data(), tmpR.data(), n);
                }

                capClient->ReleaseBuffer(numFrames);

                hr = capClient->GetNextPacketSize(&packetLength);
                if (FAILED(hr)) break;
            }
        }

        releaseAll();
    }

    if (comInitHere) CoUninitialize();
#endif
}

} // namespace k77
