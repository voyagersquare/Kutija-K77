#include "AudioPreviewPlayer.h"
#include <algorithm>
#include <cmath>

namespace k77 {

AudioPreviewPlayer::AudioPreviewPlayer() {
    formatManager_.registerBasicFormats();
}

bool AudioPreviewPlayer::loadFile(const juce::File& file, bool autoPlay) {
    if (!file.existsAsFile()) {
        clear();
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager_.createReaderFor(file));
    if (!reader || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0) {
        clear();
        return false;
    }

    // Cap preview decode at 90 seconds so huge audio tracks load instantaneously
    const int maxFrames = static_cast<int>(std::min<juce::int64>(
        reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 90.0)));
    const int ch = std::clamp(static_cast<int>(reader->numChannels), 1, 2);

    auto data = std::make_shared<ClipData>();
    data->sampleRate = reader->sampleRate;
    data->audio.setSize(ch, maxFrames);
    reader->read(&data->audio, 0, maxFrames, 0, true, ch > 1);

    data->info.loaded        = true;
    data->info.fileName      = file.getFileName().toStdString();
    data->info.sampleRate    = reader->sampleRate;
    data->info.numChannels   = static_cast<int>(reader->numChannels);
    data->info.bitsPerSample = static_cast<int>(reader->bitsPerSample);
    data->info.durationSec   = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;

    // Build 256-bin waveform peak overview for fast UI rendering
    constexpr int kBins = 256;
    data->info.waveformPeaks.assign(kBins, 0.0f);
    const float* r0 = data->audio.getReadPointer(0);
    const float* r1 = (ch > 1) ? data->audio.getReadPointer(1) : r0;
    for (int b = 0; b < kBins; ++b) {
        const int s0 = static_cast<int>((static_cast<int64_t>(b) * maxFrames) / kBins);
        const int s1 = std::max(s0 + 1, static_cast<int>((static_cast<int64_t>(b + 1) * maxFrames) / kBins));
        const int stride = std::max(1, (s1 - s0) / 64);
        float pk = 0.0f;
        for (int i = s0; i < s1 && i < maxFrames; i += stride) {
            pk = std::max(pk, std::max(std::abs(r0[i]), std::abs(r1[i])));
        }
        data->info.waveformPeaks[static_cast<size_t>(b)] = std::min(1.0f, pk);
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        clip_ = std::move(data);
        playPosFrames_ = 0.0;
    }
    playing_.store(autoPlay, std::memory_order_release);
    return true;
}

void AudioPreviewPlayer::play(double normalizedStartPos) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!clip_ || clip_->audio.getNumSamples() <= 0) {
        playing_.store(false, std::memory_order_release);
        return;
    }
    const double norm = std::clamp(normalizedStartPos, 0.0, 0.999);
    playPosFrames_ = norm * static_cast<double>(clip_->audio.getNumSamples());
    playing_.store(true, std::memory_order_release);
}

void AudioPreviewPlayer::stop() {
    playing_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mutex_);
    playPosFrames_ = 0.0;
}

void AudioPreviewPlayer::clear() {
    playing_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mutex_);
    clip_.reset();
    playPosFrames_ = 0.0;
}

void AudioPreviewPlayer::setVolume(float vol01) {
    volume_.store(std::clamp(vol01, 0.0f, 1.0f), std::memory_order_release);
}

double AudioPreviewPlayer::getProgress01() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!clip_ || clip_->audio.getNumSamples() <= 0) return 0.0;
    return std::clamp(playPosFrames_ / static_cast<double>(clip_->audio.getNumSamples()), 0.0, 1.0);
}

PreviewClipInfo AudioPreviewPlayer::getClipInfo() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!clip_) return {};
    return clip_->info;
}

void AudioPreviewPlayer::mixIntoOutput(float* outL, float* outR, int numSamples, double deviceSampleRate) {
    if (!playing_.load(std::memory_order_acquire) || numSamples <= 0) return;

    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock() || !clip_) return;

    const int totalFrames = clip_->audio.getNumSamples();
    if (totalFrames <= 1) {
        playing_.store(false, std::memory_order_release);
        return;
    }

    const float gain = volume_.load(std::memory_order_acquire);
    const double step = clip_->sampleRate / std::max(8000.0, deviceSampleRate);
    const float* ch0 = clip_->audio.getReadPointer(0);
    const float* ch1 = (clip_->audio.getNumChannels() > 1) ? clip_->audio.getReadPointer(1) : ch0;

    for (int i = 0; i < numSamples; ++i) {
        if (playPosFrames_ >= static_cast<double>(totalFrames - 1)) {
            playing_.store(false, std::memory_order_release);
            playPosFrames_ = 0.0;
            break;
        }
        const int i0 = static_cast<int>(playPosFrames_);
        const int i1 = std::min(i0 + 1, totalFrames - 1);
        const float frac = static_cast<float>(playPosFrames_ - static_cast<double>(i0));

        const float sL = (ch0[i0] + frac * (ch0[i1] - ch0[i0])) * gain;
        const float sR = (ch1[i0] + frac * (ch1[i1] - ch1[i0])) * gain;

        if (outL) outL[i] = std::clamp(outL[i] + sL, -1.0f, 1.0f);
        if (outR) outR[i] = std::clamp(outR[i] + sR, -1.0f, 1.0f);

        playPosFrames_ += step;
    }
}

} // namespace k77
