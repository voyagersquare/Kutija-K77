#include "SongExporter.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

extern "C" {
#include "shine.h"
}

namespace k77 {

namespace {

// Build an ID3v2.3 header with UTF-8/ISO-8859-1 text frames (TIT2, TPE1, TALB, TYER, TSSE).
std::vector<uint8_t> buildId3v23Tag(const SongExportOptions& opts) {
    std::vector<uint8_t> frames;

    auto appendTextFrame = [&](const char id[4], const std::string& text) {
        if (text.empty()) return;
        // Convert to clean ASCII/Latin-1 bytes (ID3v2.3 text encoding 0x00 = ISO-8859-1)
        std::string clean;
        clean.reserve(text.size());
        for (unsigned char c : text) {
            if (c >= 0x20 && c != 0x7F) clean.push_back(static_cast<char>(c));
        }
        if (clean.empty()) return;

        const uint32_t frameSize = static_cast<uint32_t>(1 + clean.size());
        frames.push_back(static_cast<uint8_t>(id[0]));
        frames.push_back(static_cast<uint8_t>(id[1]));
        frames.push_back(static_cast<uint8_t>(id[2]));
        frames.push_back(static_cast<uint8_t>(id[3]));
        // Big-endian 32-bit frame size (ID3v2.3 uses regular 32-bit BE, NOT syncsafe)
        frames.push_back(static_cast<uint8_t>((frameSize >> 24) & 0xFF));
        frames.push_back(static_cast<uint8_t>((frameSize >> 16) & 0xFF));
        frames.push_back(static_cast<uint8_t>((frameSize >> 8)  & 0xFF));
        frames.push_back(static_cast<uint8_t>(frameSize & 0xFF));
        // Frame flags (0, 0)
        frames.push_back(0x00);
        frames.push_back(0x00);
        // Encoding byte: 0x00 = ISO-8859-1
        frames.push_back(0x00);
        for (char c : clean) frames.push_back(static_cast<uint8_t>(c));
    };

    appendTextFrame("TIT2", opts.title);
    appendTextFrame("TPE1", opts.artist);
    appendTextFrame("TALB", opts.album);
    appendTextFrame("TYER", opts.year);
    appendTextFrame("TSSE", "Kutija K-77 Sampler");

    if (frames.empty()) return {};

    // Header: "ID3", version 3.0, flags 0, syncsafe 28-bit size
    const uint32_t tagSize = static_cast<uint32_t>(frames.size());
    std::vector<uint8_t> out;
    out.reserve(10 + frames.size());
    out.push_back('I');
    out.push_back('D');
    out.push_back('3');
    out.push_back(0x03);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(static_cast<uint8_t>((tagSize >> 21) & 0x7F));
    out.push_back(static_cast<uint8_t>((tagSize >> 14) & 0x7F));
    out.push_back(static_cast<uint8_t>((tagSize >> 7)  & 0x7F));
    out.push_back(static_cast<uint8_t>(tagSize & 0x7F));
    out.insert(out.end(), frames.begin(), frames.end());
    return out;
}

bool writeWavFile(const juce::AudioBuffer<float>& buffer,
                  const SongExportOptions& opts,
                  std::string& errorOut,
                  const std::function<void(float)>& progressCb,
                  std::atomic<bool>* cancelFlag) {
    if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
        errorOut = "Export canceled by user.";
        return false;
    }

    opts.outputFile.getParentDirectory().createDirectory();
    opts.outputFile.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(opts.outputFile.createOutputStream());
    if (!stream || !stream->openedOk()) {
        errorOut = "Cannot open output WAV file for writing: " + opts.outputFile.getFullPathName().toStdString();
        return false;
    }

    const int bitDepth = (opts.wavBitDepth == 16 || opts.wavBitDepth == 24 || opts.wavBitDepth == 32)
                             ? opts.wavBitDepth
                             : 24;

    juce::StringPairArray meta;
    if (!opts.title.empty())  meta.set(juce::WavAudioFormat::riffInfoTitle,   juce::String(opts.title));
    if (!opts.artist.empty()) meta.set(juce::WavAudioFormat::riffInfoArtist,  juce::String(opts.artist));
    if (!opts.album.empty())  meta.set(juce::WavAudioFormat::riffInfoProductName, juce::String(opts.album));
    if (!opts.year.empty())   meta.set(juce::WavAudioFormat::riffInfoDateCreated, juce::String(opts.year));
    meta.set(juce::WavAudioFormat::riffInfoSoftware, "Kutija K-77 Sampler");

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(),
                            static_cast<double>(opts.sampleRate),
                            static_cast<unsigned int>(buffer.getNumChannels()),
                            bitDepth,
                            meta,
                            0));
    if (!writer) {
        errorOut = "Failed to initialize WAV writer.";
        return false;
    }
    stream.release(); // owned by writer now

    const int totalFrames = buffer.getNumSamples();
    constexpr int kChunk = 16384;
    for (int offset = 0; offset < totalFrames; offset += kChunk) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            writer.reset();
            opts.outputFile.deleteFile();
            errorOut = "Export canceled by user.";
            return false;
        }
        const int count = std::min(kChunk, totalFrames - offset);
        if (!writer->writeFromAudioSampleBuffer(buffer, offset, count)) {
            errorOut = "Error writing audio frames to WAV file.";
            return false;
        }
        if (progressCb) {
            const float encFrac = static_cast<float>(offset + count) / static_cast<float>(std::max(1, totalFrames));
            progressCb(0.65f + 0.35f * encFrac);
        }
    }

    writer.reset();
    return true;
}

bool writeMp3File(const juce::AudioBuffer<float>& buffer,
                  const SongExportOptions& opts,
                  std::string& errorOut,
                  const std::function<void(float)>& progressCb,
                  std::atomic<bool>* cancelFlag) {
    const int numCh = std::clamp(buffer.getNumChannels(), 1, 2);
    const int sr = (opts.sampleRate == 32000 || opts.sampleRate == 44100 || opts.sampleRate == 48000)
                       ? opts.sampleRate
                       : 44100;
    const int bitrate = (opts.mp3Bitrate == 128 || opts.mp3Bitrate == 192 ||
                         opts.mp3Bitrate == 256 || opts.mp3Bitrate == 320)
                            ? opts.mp3Bitrate
                            : 320;

    if (shine_check_config(sr, bitrate) < 0) {
        errorOut = "Unsupported MP3 sample rate / bitrate combination.";
        return false;
    }

    shine_config_t cfg{};
    shine_set_config_mpeg_defaults(&cfg.mpeg);
    cfg.wave.channels   = numCh;
    cfg.wave.samplerate = sr;
    cfg.mpeg.bitrate    = bitrate;
    cfg.mpeg.mode       = (numCh == 1)
                              ? SHINE_MONO
                              : (opts.mp3JointStereo ? SHINE_JOINT_STEREO : SHINE_STEREO);
    cfg.mpeg.quality    = SHINE_QUALITY_MAX;
    cfg.mpeg.original   = 1;

    shine_t encoder = shine_initialise(&cfg);
    if (!encoder) {
        errorOut = "Failed to initialize Shine MP3 encoder.";
        return false;
    }

    opts.outputFile.getParentDirectory().createDirectory();
    opts.outputFile.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out(opts.outputFile.createOutputStream());
    if (!out || !out->openedOk()) {
        shine_close(encoder);
        errorOut = "Cannot open output MP3 file for writing: " + opts.outputFile.getFullPathName().toStdString();
        return false;
    }

    // 1. Prepend ID3v2.3 metadata tag
    const auto id3 = buildId3v23Tag(opts);
    if (!id3.empty()) {
        out->write(id3.data(), id3.size());
    }

    const int totalFrames = buffer.getNumSamples();
    const int samplesPerPass = shine_samples_per_pass(encoder);

    // 2. Reserve gapless LAME/Xing Info frame at start of MP3 stream
    const int64_t infoFrameOffset = out->getPosition();
    int infoBytes = 0;
    unsigned char* initInfo = shine_info_frame(encoder, SHINE_INFO_FORMAT, static_cast<long>(totalFrames), &infoBytes);
    if (initInfo && infoBytes > 0) {
        out->write(initInfo, static_cast<size_t>(infoBytes));
    }

    // 3. Encode interleaved 16-bit PCM chunks with TPDF dithering
    std::vector<int16_t> pcmInterleaved(static_cast<size_t>(samplesPerPass * numCh), 0);
    const float* ch0 = buffer.getReadPointer(0);
    const float* ch1 = (numCh > 1) ? buffer.getReadPointer(1) : ch0;

    uint32_t rngState = 0x12345678u;
    auto nextTpdfDither = [&]() -> float {
        rngState = rngState * 1664525u + 1013904223u;
        const float r1 = static_cast<float>(rngState >> 8) * (1.0f / 16777216.0f);
        rngState = rngState * 1664525u + 1013904223u;
        const float r2 = static_cast<float>(rngState >> 8) * (1.0f / 16777216.0f);
        return (r1 - r2) * (1.0f / 32768.0f);
    };

    for (int offset = 0; offset < totalFrames; offset += samplesPerPass) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            shine_close(encoder);
            out.reset();
            opts.outputFile.deleteFile();
            errorOut = "Export canceled by user.";
            return false;
        }

        const int count = std::min(samplesPerPass, totalFrames - offset);
        if (numCh == 2) {
            for (int i = 0; i < count; ++i) {
                const float sL = std::clamp(ch0[offset + i] + nextTpdfDither(), -1.0f, 1.0f);
                const float sR = std::clamp(ch1[offset + i] + nextTpdfDither(), -1.0f, 1.0f);
                pcmInterleaved[static_cast<size_t>(i * 2)]     = static_cast<int16_t>(std::lround(sL * 32767.0f));
                pcmInterleaved[static_cast<size_t>(i * 2 + 1)] = static_cast<int16_t>(std::lround(sR * 32767.0f));
            }
            if (count < samplesPerPass) {
                std::fill(pcmInterleaved.begin() + static_cast<ptrdiff_t>(count * 2), pcmInterleaved.end(), int16_t{0});
            }
        } else {
            for (int i = 0; i < count; ++i) {
                const float s = std::clamp(ch0[offset + i] + nextTpdfDither(), -1.0f, 1.0f);
                pcmInterleaved[static_cast<size_t>(i)] = static_cast<int16_t>(std::lround(s * 32767.0f));
            }
            if (count < samplesPerPass) {
                std::fill(pcmInterleaved.begin() + static_cast<ptrdiff_t>(count), pcmInterleaved.end(), int16_t{0});
            }
        }

        int written = 0;
        unsigned char* data = shine_encode_buffer_interleaved(encoder, pcmInterleaved.data(), &written);
        if (written < 0) {
            shine_close(encoder);
            out.reset();
            opts.outputFile.deleteFile();
            errorOut = "MP3 encoder error during frame encoding.";
            return false;
        }
        if (data && written > 0) {
            out->write(data, static_cast<size_t>(written));
        }

        if (progressCb && ((offset / samplesPerPass) % 8 == 0)) {
            const float encFrac = static_cast<float>(offset + count) / static_cast<float>(std::max(1, totalFrames));
            progressCb(0.65f + 0.34f * encFrac);
        }
    }

    // 4. Flush remaining MP3 frames from filterbank/reservoir
    int flushBytes = 0;
    unsigned char* flushData = shine_flush(encoder, &flushBytes);
    if (flushData && flushBytes > 0) {
        out->write(flushData, static_cast<size_t>(flushBytes));
    }

    // 5. Seek back and overwrite finalized LAME/Xing Info frame (frame count, length, seek table, end padding)
    if (infoBytes > 0) {
        int finalInfoBytes = 0;
        unsigned char* finalInfo = shine_info_frame(encoder, SHINE_INFO_FORMAT, static_cast<long>(totalFrames), &finalInfoBytes);
        if (finalInfo && finalInfoBytes == infoBytes) {
            out->flush();
            if (out->setPosition(infoFrameOffset)) {
                out->write(finalInfo, static_cast<size_t>(finalInfoBytes));
            }
        }
    }

    out->flush();
    shine_close(encoder);
    if (progressCb) progressCb(1.0f);
    return true;
}

} // namespace

bool SongExporter::exportSong(const SamplerEngine& engine,
                              const SongExportOptions& opts,
                              std::string& errorOut,
                              std::function<void(float)> progressCb,
                              std::atomic<bool>* cancelFlag) {
    if (opts.outputFile == juce::File()) {
        errorOut = "No output file path selected.";
        return false;
    }

    SamplerEngine::OfflineRenderSpec spec;
    spec.useArranger       = opts.useArranger;
    spec.songIndex         = opts.songIndex;
    spec.sampleRate        = static_cast<double>(opts.sampleRate);
    spec.mono              = opts.mono;
    spec.includeFx         = opts.includeFx;
    spec.includeVintageDac = opts.includeVintageDac;
    spec.normalize         = opts.normalize;
    spec.tailSeconds       = opts.tailSeconds;

    juce::AudioBuffer<float> rendered;
    auto renderProg = [&](float p) {
        if (progressCb) progressCb(0.65f * std::clamp(p, 0.0f, 1.0f));
    };

    if (!engine.renderSongOffline(spec, rendered, errorOut, renderProg, cancelFlag)) {
        return false;
    }

    if (opts.format == ExportAudioFormat::MP3) {
        return writeMp3File(rendered, opts, errorOut, progressCb, cancelFlag);
    }
    return writeWavFile(rendered, opts, errorOut, progressCb, cancelFlag);
}

int64_t SongExporter::estimateFileSizeBytes(double totalDurationSec, const SongExportOptions& opts) {
    const double dur = std::max(0.0, totalDurationSec);
    if (opts.format == ExportAudioFormat::MP3) {
        return static_cast<int64_t>(std::ceil(dur * (static_cast<double>(opts.mp3Bitrate) * 1000.0 / 8.0))) + 4096;
    }
    const int ch = opts.mono ? 1 : 2;
    const int bytesPerSample = std::max(2, opts.wavBitDepth / 8);
    return static_cast<int64_t>(std::ceil(dur * static_cast<double>(opts.sampleRate) * ch * bytesPerSample)) + 256;
}

juce::String SongExporter::sanitizeFilename(const juce::String& title) {
    juce::String s = title.trim();
    const juce::String illegal = "<>:\"/\\|?*";
    juce::String out;
    for (int i = 0; i < s.length(); ++i) {
        const auto ch = s[i];
        if (ch < 32 || illegal.containsChar(ch)) {
            out += '_';
        } else {
            out += ch;
        }
    }
    out = out.trim();
    return out.isEmpty() ? juce::String("Kutija_K77_Song") : out;
}

} // namespace k77
