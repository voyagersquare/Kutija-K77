#pragma once
#include "../Engine/SamplerEngine.h"
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <string>

namespace k77 {

enum class ExportAudioFormat {
    WAV = 0,
    MP3 = 1
};

struct SongExportOptions {
    juce::File        outputFile;
    std::string       title       = "Kutija K-77 Song";
    std::string       artist      = "";
    std::string       album       = "Kutija K-77 Sessions";
    std::string       year        = "2026";

    ExportAudioFormat format      = ExportAudioFormat::WAV;
    bool              useArranger = true;   // true = 256-step Playlist Arranger, false = single song
    int               songIndex   = 0;      // 0..7 when useArranger == false

    int               sampleRate  = 44100;  // 32000, 44100, 48000
    bool              mono        = false;

    // WAV-specific
    int               wavBitDepth = 24;     // 16, 24, or 32 (32 = IEEE float)

    // MP3-specific
    int               mp3Bitrate     = 320; // 128, 192, 256, 320 kbps
    bool              mp3JointStereo = true;

    // Processing
    double            tailSeconds       = 2.0;  // 0..4s
    bool              includeFx         = true;
    bool              includeVintageDac = true;
    bool              normalize         = false;
};

class SongExporter {
public:
    // Offline renders the arranged (or single) song and encodes to WAV or MP3 with metadata tags.
    // progressCb receives 0.0..1.0 across render + encode phases.
    static bool exportSong(const SamplerEngine& engine,
                           const SongExportOptions& opts,
                           std::string& errorOut,
                           std::function<void(float)> progressCb = nullptr,
                           std::atomic<bool>* cancelFlag = nullptr);

    // Estimates resulting file size in bytes for live preview in the Export dialog.
    static int64_t estimateFileSizeBytes(double totalDurationSec, const SongExportOptions& opts);

    // Sanitizes a user song title into a safe Windows/cross-platform filename stem.
    static juce::String sanitizeFilename(const juce::String& title);
};

} // namespace k77
