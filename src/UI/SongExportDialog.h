#pragma once
#include "../Audio/SongExporter.h"
#include "../Engine/SamplerEngine.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace k77 {

/**
 * Full-featured Export Song dialog (WAV / MP3) styled in Kutija K-77 colors.
 * Supports exporting the 256-Step Playlist Song Arranger or any single Song 1-8,
 * with Song Title, Artist, Album, Year tags, Sample Rate, Channels, WAV Bit Depth,
 * MP3 Bitrate & Stereo Mode, Release Tail, Active FX, 18-bit DAC, and Peak Normalize.
 */
class SongExportComponent : public juce::Component,
                            private juce::Timer {
public:
    SongExportComponent(SamplerEngine& engine,
                        bool defaultToArranger,
                        std::function<void()> onRequestClose);
    ~SongExportComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    static juce::File getSavedExportDirectory();
    static void       saveExportDirectory(const juce::File& dir);

private:
    void timerCallback() override;
    void updateFormatVisibility();
    void updatePreviewSummary();
    SongExportOptions collectOptions() const;
    void startExport();
    void cancelExport();
    void setControlsEnabled(bool enabled);

    SamplerEngine&        engine_;
    std::function<void()> onRequestClose_;

    // Metadata & file destination
    juce::Label      lblTitle_{{}, "Song Title:"};
    juce::TextEditor txtTitle_;
    juce::Label      lblArtist_{{}, "Artist:"};
    juce::TextEditor txtArtist_;
    juce::Label      lblAlbum_{{}, "Album:"};
    juce::TextEditor txtAlbum_;
    juce::Label      lblYear_{{}, "Year:"};
    juce::TextEditor txtYear_;

    juce::Label      lblFolder_{{}, "Output Folder:"};
    juce::TextEditor txtFolder_;
    juce::TextButton btnBrowse_{"Browse..."};

    // Source & Format
    juce::Label    lblSource_{{}, "Export Source:"};
    juce::ComboBox cmbSource_;

    juce::Label      lblFormat_{{}, "Format:"};
    juce::TextButton btnFmtWav_{"WAV (Lossless)"};
    juce::TextButton btnFmtMp3_{"MP3 (Compressed)"};
    ExportAudioFormat selectedFormat_ = ExportAudioFormat::WAV;

    // Audio Settings
    juce::Label    lblSampleRate_{{}, "Sample Rate:"};
    juce::ComboBox cmbSampleRate_;
    juce::Label    lblChannels_{{}, "Channels:"};
    juce::ComboBox cmbChannels_;

    // Format-specific controls
    juce::Label    lblWavDepth_{{}, "WAV Bit Depth:"};
    juce::ComboBox cmbWavDepth_;
    juce::Label    lblMp3Bitrate_{{}, "MP3 Bitrate:"};
    juce::ComboBox cmbMp3Bitrate_;
    juce::Label    lblMp3Mode_{{}, "MP3 Mode:"};
    juce::ComboBox cmbMp3Mode_;

    // Tail & DSP options
    juce::Label        lblTail_{{}, "Release Tail:"};
    juce::ComboBox     cmbTail_;
    juce::ToggleButton chkIncludeFx_{"Include Active FX"};
    juce::ToggleButton chkVintageDac_{"18-bit Vintage DAC"};
    juce::ToggleButton chkNormalize_{"Normalize Peak (-0.3 dBFS)"};

    // Live summary & Progress
    juce::Label lblSummary_;
    juce::Label lblOutputPath_;
    juce::Label lblStatus_;

    // Bottom buttons
    juce::TextButton btnExport_{"Export Song"};
    juce::TextButton btnCancel_{"Close"};

    // Background export thread state
    std::unique_ptr<juce::FileChooser> folderChooser_;
    std::thread       worker_;
    std::atomic<bool> exporting_{false};
    std::atomic<bool> cancelRequested_{false};
    std::atomic<float> progress_{0.0f};
    std::atomic<bool> exportFinished_{false};
    std::atomic<bool> exportSuccess_{false};
    std::mutex        resultMutex_;
    std::string       resultMessage_;
    juce::File        lastExportedFile_;
};

} // namespace k77
