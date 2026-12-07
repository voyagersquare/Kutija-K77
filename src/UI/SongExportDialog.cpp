#include "SongExportDialog.h"
#include <cmath>
#include <iomanip>
#include <sstream>

namespace k77 {

namespace {

const juce::Colour kBgChassis    = juce::Colour::fromRGB(16, 17, 19);
const juce::Colour kBgPanel      = juce::Colour::fromRGB(24, 26, 30);
const juce::Colour kBgControl    = juce::Colour::fromRGB(34, 37, 43);
const juce::Colour kBorderMetal  = juce::Colour::fromRGB(54, 58, 66);
const juce::Colour kOrangeAccent = juce::Colour::fromRGB(246, 130, 32);
const juce::Colour kOrangeDark   = juce::Colour::fromRGB(204, 96, 16);
const juce::Colour kLedRed       = juce::Colour::fromRGB(255, 36, 78);
const juce::Colour kLedGreen     = juce::Colour::fromRGB(70, 235, 95);
const juce::Colour kTextLight    = juce::Colour::fromRGB(232, 234, 238);
const juce::Colour kTextMuted    = juce::Colour::fromRGB(164, 170, 182);

juce::String formatDurationMMSS(double sec) {
    const int totalSec = std::max(0, static_cast<int>(std::round(sec)));
    const int mins = totalSec / 60;
    const int secs = totalSec % 60;
    return juce::String::formatted("%02d:%02d", mins, secs);
}

juce::String formatBytesHuman(int64_t bytes) {
    if (bytes >= 1024 * 1024) {
        return juce::String(static_cast<double>(bytes) / (1024.0 * 1024.0), 2) + " MB";
    }
    return juce::String(static_cast<double>(bytes) / 1024.0, 1) + " KB";
}

void styleEditor(juce::TextEditor& ed, const juce::String& placeholder) {
    ed.setColour(juce::TextEditor::backgroundColourId, kBgControl);
    ed.setColour(juce::TextEditor::textColourId, kTextLight);
    ed.setColour(juce::TextEditor::outlineColourId, kBorderMetal);
    ed.setColour(juce::TextEditor::focusedOutlineColourId, kOrangeAccent);
    ed.setColour(juce::CaretComponent::caretColourId, kOrangeAccent);
    ed.setTextToShowWhenEmpty(placeholder, kTextMuted.withAlpha(0.55f));
    ed.setFont(juce::Font(juce::FontOptions(13.5f)));
}

void styleCombo(juce::ComboBox& cb) {
    cb.setColour(juce::ComboBox::backgroundColourId, kBgControl);
    cb.setColour(juce::ComboBox::textColourId, kTextLight);
    cb.setColour(juce::ComboBox::outlineColourId, kBorderMetal);
    cb.setColour(juce::ComboBox::arrowColourId, kOrangeAccent);
}

void styleLabel(juce::Label& l, bool muted = true) {
    l.setColour(juce::Label::textColourId, muted ? kTextMuted : kTextLight);
    l.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    l.setJustificationType(juce::Justification::centredLeft);
}

void styleToggle(juce::ToggleButton& t) {
    t.setColour(juce::ToggleButton::textColourId, kTextLight);
    t.setColour(juce::ToggleButton::tickColourId, kOrangeAccent);
    t.setColour(juce::ToggleButton::tickDisabledColourId, kBorderMetal);
}

} // namespace

juce::File SongExportComponent::getSavedExportDirectory() {
    auto cfg = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("KutijaK77")
                   .getChildFile("last_export_dir.txt");
    if (cfg.existsAsFile()) {
        juce::File saved(cfg.loadFileAsString().trim());
        if (saved.isDirectory()) return saved;
    }
    auto musicDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                        .getChildFile("Kutija_K77_Exports");
    musicDir.createDirectory();
    return musicDir;
}

void SongExportComponent::saveExportDirectory(const juce::File& dir) {
    if (!dir.isDirectory()) return;
    auto cfg = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("KutijaK77")
                   .getChildFile("last_export_dir.txt");
    cfg.getParentDirectory().createDirectory();
    cfg.replaceWithText(dir.getFullPathName());
}

SongExportComponent::SongExportComponent(SamplerEngine& engine,
                                         bool defaultToArranger,
                                         std::function<void()> onRequestClose)
    : engine_(engine), onRequestClose_(std::move(onRequestClose)) {
    setSize(660, 560);

    // Metadata fields
    for (auto* l : {&lblTitle_, &lblArtist_, &lblAlbum_, &lblYear_, &lblFolder_,
                    &lblSource_, &lblFormat_, &lblSampleRate_, &lblChannels_,
                    &lblWavDepth_, &lblMp3Bitrate_, &lblMp3Mode_, &lblTail_}) {
        styleLabel(*l);
        addAndMakeVisible(*l);
    }

    styleEditor(txtTitle_, "My Kutija K-77 Beat");
    txtTitle_.setText("Kutija_K77_Song", false);
    txtTitle_.onTextChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(txtTitle_);

    styleEditor(txtArtist_, "Artist / Producer");
    addAndMakeVisible(txtArtist_);

    styleEditor(txtAlbum_, "Kutija K-77 Sessions");
    txtAlbum_.setText("Kutija K-77 Sessions", false);
    addAndMakeVisible(txtAlbum_);

    styleEditor(txtYear_, "2026");
    txtYear_.setText(juce::String(juce::Time::getCurrentTime().getYear()), false);
    txtYear_.setInputRestrictions(4, "0123456789");
    addAndMakeVisible(txtYear_);

    styleEditor(txtFolder_, "Export destination folder");
    txtFolder_.setText(getSavedExportDirectory().getFullPathName(), false);
    txtFolder_.onTextChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(txtFolder_);

    btnBrowse_.setColour(juce::TextButton::buttonColourId, kBgControl);
    btnBrowse_.setColour(juce::TextButton::textColourOffId, kTextLight);
    btnBrowse_.onClick = [this] {
        juce::File startDir(txtFolder_.getText().trim());
        if (!startDir.isDirectory()) startDir = getSavedExportDirectory();
        folderChooser_ = std::make_unique<juce::FileChooser>("Select Export Output Folder", startDir);
        folderChooser_->launchAsync(juce::FileBrowserComponent::openMode |
                                    juce::FileBrowserComponent::canSelectDirectories,
                                    [this](const juce::FileChooser& fc) {
                                        auto dir = fc.getResult();
                                        if (dir.isDirectory()) {
                                            txtFolder_.setText(dir.getFullPathName(), true);
                                            saveExportDirectory(dir);
                                            updatePreviewSummary();
                                        }
                                    });
    };
    addAndMakeVisible(btnBrowse_);

    // Source ComboBox
    styleCombo(cmbSource_);
    const int usedSteps = engine_.getArrangerUsedCount();
    const double arrDur = engine_.getArrangerDurationSeconds();
    cmbSource_.addItem("Playlist Song Arranger (" + juce::String(usedSteps) + " steps, " + formatDurationMMSS(arrDur) + ")", 100);
    for (int i = 0; i < kNumSongs; ++i) {
        const auto sum = engine_.getSongSummary(i);
        cmbSource_.addItem("Single Song " + juce::String(i + 1) + " (" + juce::String(sum.barLength) + " bars, " +
                           juce::String(sum.bpm, 0) + " BPM, " + juce::String(sum.eventCount) + " notes)", i + 1);
    }
    if (defaultToArranger && usedSteps > 0) {
        cmbSource_.setSelectedId(100, juce::dontSendNotification);
    } else if (defaultToArranger) {
        cmbSource_.setSelectedId(100, juce::dontSendNotification);
    } else {
        cmbSource_.setSelectedId(engine_.getSnapshot().currentSong + 1, juce::dontSendNotification);
    }
    cmbSource_.onChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(cmbSource_);

    // Format buttons (WAV / MP3)
    btnFmtWav_.onClick = [this] {
        selectedFormat_ = ExportAudioFormat::WAV;
        updateFormatVisibility();
        updatePreviewSummary();
    };
    btnFmtMp3_.onClick = [this] {
        selectedFormat_ = ExportAudioFormat::MP3;
        updateFormatVisibility();
        updatePreviewSummary();
    };
    addAndMakeVisible(btnFmtWav_);
    addAndMakeVisible(btnFmtMp3_);

    // Sample Rate
    styleCombo(cmbSampleRate_);
    cmbSampleRate_.addItem("32,000 Hz (Authentic K-77 Hi-Fi)", 32000);
    cmbSampleRate_.addItem("44,100 Hz (CD Standard)", 44100);
    cmbSampleRate_.addItem("48,000 Hz (Studio / Video)", 48000);
    cmbSampleRate_.setSelectedId(44100, juce::dontSendNotification);
    cmbSampleRate_.onChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(cmbSampleRate_);

    // Channels
    styleCombo(cmbChannels_);
    cmbChannels_.addItem("Stereo (2 ch)", 2);
    cmbChannels_.addItem("Mono (1 ch)", 1);
    cmbChannels_.setSelectedId(2, juce::dontSendNotification);
    cmbChannels_.onChange = [this] {
        cmbMp3Mode_.setEnabled(cmbChannels_.getSelectedId() == 2 && !exporting_.load());
        updatePreviewSummary();
    };
    addAndMakeVisible(cmbChannels_);

    // WAV Bit Depth
    styleCombo(cmbWavDepth_);
    cmbWavDepth_.addItem("16-bit PCM (CD Quality)", 16);
    cmbWavDepth_.addItem("24-bit PCM (Studio Master)", 24);
    cmbWavDepth_.addItem("32-bit IEEE Float", 32);
    cmbWavDepth_.setSelectedId(24, juce::dontSendNotification);
    cmbWavDepth_.onChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(cmbWavDepth_);

    // MP3 Bitrate
    styleCombo(cmbMp3Bitrate_);
    cmbMp3Bitrate_.addItem("128 kbps (Compact)", 128);
    cmbMp3Bitrate_.addItem("192 kbps (Good)", 192);
    cmbMp3Bitrate_.addItem("256 kbps (High Quality)", 256);
    cmbMp3Bitrate_.addItem("320 kbps (Maximum CBR)", 320);
    cmbMp3Bitrate_.setSelectedId(320, juce::dontSendNotification);
    cmbMp3Bitrate_.onChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(cmbMp3Bitrate_);

    // MP3 Stereo Mode
    styleCombo(cmbMp3Mode_);
    cmbMp3Mode_.addItem("Joint Stereo (Recommended)", 1);
    cmbMp3Mode_.addItem("Full Stereo", 2);
    cmbMp3Mode_.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(cmbMp3Mode_);

    // Tail Seconds
    styleCombo(cmbTail_);
    cmbTail_.addItem("0.0 s (Exact Cut)", 1);
    cmbTail_.addItem("1.0 s (Short Release)", 2);
    cmbTail_.addItem("2.0 s (Standard Reverb/Delay Tail)", 3);
    cmbTail_.addItem("4.0 s (Long Reverb/Delay Tail)", 4);
    cmbTail_.setSelectedId(3, juce::dontSendNotification);
    cmbTail_.onChange = [this] { updatePreviewSummary(); };
    addAndMakeVisible(cmbTail_);

    // Processing toggles
    styleToggle(chkIncludeFx_);
    chkIncludeFx_.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(chkIncludeFx_);

    styleToggle(chkVintageDac_);
    chkVintageDac_.setToggleState(engine_.getSnapshot().vintageDac18Bit, juce::dontSendNotification);
    addAndMakeVisible(chkVintageDac_);

    styleToggle(chkNormalize_);
    chkNormalize_.setToggleState(false, juce::dontSendNotification);
    addAndMakeVisible(chkNormalize_);

    // Live Summary & Status
    lblSummary_.setColour(juce::Label::textColourId, kOrangeAccent);
    lblSummary_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    addAndMakeVisible(lblSummary_);

    lblOutputPath_.setColour(juce::Label::textColourId, kTextMuted);
    lblOutputPath_.setFont(juce::Font(juce::FontOptions(11.5f)));
    addAndMakeVisible(lblOutputPath_);

    lblStatus_.setColour(juce::Label::textColourId, kTextLight);
    lblStatus_.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    lblStatus_.setText("Ready to export offline audio.", juce::dontSendNotification);
    addAndMakeVisible(lblStatus_);

    // Action Buttons
    btnExport_.setColour(juce::TextButton::buttonColourId, kOrangeAccent);
    btnExport_.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
    btnExport_.onClick = [this] { startExport(); };
    addAndMakeVisible(btnExport_);

    btnCancel_.setColour(juce::TextButton::buttonColourId, kBgControl);
    btnCancel_.setColour(juce::TextButton::textColourOffId, kTextLight);
    btnCancel_.onClick = [this] {
        if (exporting_.load()) {
            cancelExport();
        } else if (onRequestClose_) {
            onRequestClose_();
        }
    };
    addAndMakeVisible(btnCancel_);

    updateFormatVisibility();
    updatePreviewSummary();
    startTimerHz(25);
}

SongExportComponent::~SongExportComponent() {
    stopTimer();
    cancelRequested_.store(true);
    if (worker_.joinable()) {
        worker_.join();
    }
}

void SongExportComponent::updateFormatVisibility() {
    const bool isWav = (selectedFormat_ == ExportAudioFormat::WAV);
    btnFmtWav_.setColour(juce::TextButton::buttonColourId, isWav ? kOrangeAccent : kBgControl);
    btnFmtWav_.setColour(juce::TextButton::textColourOffId, isWav ? juce::Colours::black : kTextLight);
    btnFmtMp3_.setColour(juce::TextButton::buttonColourId, !isWav ? kOrangeAccent : kBgControl);
    btnFmtMp3_.setColour(juce::TextButton::textColourOffId, !isWav ? juce::Colours::black : kTextLight);

    lblWavDepth_.setVisible(isWav);
    cmbWavDepth_.setVisible(isWav);

    lblMp3Bitrate_.setVisible(!isWav);
    cmbMp3Bitrate_.setVisible(!isWav);
    lblMp3Mode_.setVisible(!isWav);
    cmbMp3Mode_.setVisible(!isWav);
    cmbMp3Mode_.setEnabled(!isWav && cmbChannels_.getSelectedId() == 2 && !exporting_.load());
    repaint();
}

SongExportOptions SongExportComponent::collectOptions() const {
    SongExportOptions opts;
    opts.title  = txtTitle_.getText().trim().toStdString();
    opts.artist = txtArtist_.getText().trim().toStdString();
    opts.album  = txtAlbum_.getText().trim().toStdString();
    opts.year   = txtYear_.getText().trim().toStdString();
    if (opts.title.empty()) opts.title = "Kutija_K77_Song";

    opts.format = selectedFormat_;
    const int srcId = cmbSource_.getSelectedId();
    opts.useArranger = (srcId == 100);
    opts.songIndex   = opts.useArranger ? 0 : std::clamp(srcId - 1, 0, kNumSongs - 1);

    opts.sampleRate = cmbSampleRate_.getSelectedId() > 0 ? cmbSampleRate_.getSelectedId() : 44100;
    opts.mono       = (cmbChannels_.getSelectedId() == 1);
    opts.wavBitDepth = cmbWavDepth_.getSelectedId() > 0 ? cmbWavDepth_.getSelectedId() : 24;
    opts.mp3Bitrate  = cmbMp3Bitrate_.getSelectedId() > 0 ? cmbMp3Bitrate_.getSelectedId() : 320;
    opts.mp3JointStereo = (cmbMp3Mode_.getSelectedId() != 2);

    const int tailId = cmbTail_.getSelectedId();
    opts.tailSeconds = (tailId == 1) ? 0.0 : (tailId == 2) ? 1.0 : (tailId == 4) ? 4.0 : 2.0;

    opts.includeFx         = chkIncludeFx_.getToggleState();
    opts.includeVintageDac = chkVintageDac_.getToggleState();
    opts.normalize         = chkNormalize_.getToggleState();

    juce::File folder(txtFolder_.getText().trim());
    if (folder == juce::File()) folder = getSavedExportDirectory();
    const juce::String ext = (opts.format == ExportAudioFormat::MP3) ? ".mp3" : ".wav";
    opts.outputFile = folder.getChildFile(SongExporter::sanitizeFilename(opts.title) + ext);
    return opts;
}

void SongExportComponent::updatePreviewSummary() {
    const auto opts = collectOptions();
    const double baseDur = opts.useArranger
                               ? engine_.getArrangerDurationSeconds()
                               : engine_.getSongDurationSeconds(opts.songIndex);
    const double totalDur = baseDur > 0.0 ? (baseDur + opts.tailSeconds) : 0.0;
    const int64_t estBytes = SongExporter::estimateFileSizeBytes(totalDur, opts);

    if (opts.useArranger && engine_.getArrangerUsedCount() == 0) {
        lblSummary_.setColour(juce::Label::textColourId, kLedRed);
        lblSummary_.setText("Playlist Arranger is empty! Add steps in the Song Arranger or select a Single Song.",
                            juce::dontSendNotification);
        btnExport_.setEnabled(false);
    } else {
        lblSummary_.setColour(juce::Label::textColourId, kOrangeAccent);
        const juce::String fmtDesc = (opts.format == ExportAudioFormat::MP3)
                                         ? ("MP3 " + juce::String(opts.mp3Bitrate) + " kbps")
                                         : ("WAV " + juce::String(opts.wavBitDepth) + "-bit");
        lblSummary_.setText("Duration: " + formatDurationMMSS(totalDur) + "  |  " +
                            fmtDesc + "  |  " + juce::String(opts.sampleRate) + " Hz " +
                            (opts.mono ? "Mono" : "Stereo") + "  |  Est. Size: ~" + formatBytesHuman(estBytes),
                            juce::dontSendNotification);
        btnExport_.setEnabled(!exporting_.load());
    }

    lblOutputPath_.setText("Output: " + opts.outputFile.getFullPathName(), juce::dontSendNotification);
}

void SongExportComponent::setControlsEnabled(bool enabled) {
    txtTitle_.setEnabled(enabled);
    txtArtist_.setEnabled(enabled);
    txtAlbum_.setEnabled(enabled);
    txtYear_.setEnabled(enabled);
    txtFolder_.setEnabled(enabled);
    btnBrowse_.setEnabled(enabled);
    cmbSource_.setEnabled(enabled);
    btnFmtWav_.setEnabled(enabled);
    btnFmtMp3_.setEnabled(enabled);
    cmbSampleRate_.setEnabled(enabled);
    cmbChannels_.setEnabled(enabled);
    cmbWavDepth_.setEnabled(enabled);
    cmbMp3Bitrate_.setEnabled(enabled);
    cmbMp3Mode_.setEnabled(enabled && cmbChannels_.getSelectedId() == 2);
    cmbTail_.setEnabled(enabled);
    chkIncludeFx_.setEnabled(enabled);
    chkVintageDac_.setEnabled(enabled);
    chkNormalize_.setEnabled(enabled);
    btnExport_.setEnabled(enabled);
    btnCancel_.setButtonText(enabled ? "Close" : "Cancel Export");
}

void SongExportComponent::startExport() {
    if (exporting_.load()) return;
    if (worker_.joinable()) worker_.join();

    const auto opts = collectOptions();
    if (opts.useArranger && engine_.getArrangerUsedCount() == 0) {
        lblStatus_.setColour(juce::Label::textColourId, kLedRed);
        lblStatus_.setText("Cannot export: Song Arranger has 0 steps.", juce::dontSendNotification);
        return;
    }

    saveExportDirectory(opts.outputFile.getParentDirectory());

    exporting_.store(true);
    cancelRequested_.store(false);
    exportFinished_.store(false);
    exportSuccess_.store(false);
    progress_.store(0.0f);
    lastExportedFile_ = opts.outputFile;

    setControlsEnabled(false);
    lblStatus_.setColour(juce::Label::textColourId, kOrangeAccent);
    lblStatus_.setText("Rendering & encoding " + opts.outputFile.getFileName() + "...", juce::dontSendNotification);

    worker_ = std::thread([this, opts]() {
        std::string err;
        const bool ok = SongExporter::exportSong(
            engine_,
            opts,
            err,
            [this](float p) { progress_.store(std::clamp(p, 0.0f, 1.0f)); },
            &cancelRequested_);
        {
            std::lock_guard<std::mutex> lock(resultMutex_);
            resultMessage_ = ok
                                 ? ("Export complete: " + opts.outputFile.getFileName().toStdString())
                                 : err;
        }
        exportSuccess_.store(ok);
        exporting_.store(false);
        exportFinished_.store(true);
    });
}

void SongExportComponent::cancelExport() {
    cancelRequested_.store(true);
    lblStatus_.setColour(juce::Label::textColourId, kTextMuted);
    lblStatus_.setText("Canceling export...", juce::dontSendNotification);
}

void SongExportComponent::timerCallback() {
    if (exporting_.load()) {
        const int pct = static_cast<int>(std::round(progress_.load() * 100.0f));
        lblStatus_.setText("Exporting " + lastExportedFile_.getFileName() + " (" + juce::String(pct) + "%)",
                           juce::dontSendNotification);
        repaint();
    } else if (exportFinished_.exchange(false)) {
        if (worker_.joinable()) worker_.join();
        setControlsEnabled(true);
        std::string msg;
        {
            std::lock_guard<std::mutex> lock(resultMutex_);
            msg = resultMessage_;
        }
        const bool ok = exportSuccess_.load();
        lblStatus_.setColour(juce::Label::textColourId, ok ? kLedGreen : kLedRed);
        lblStatus_.setText(msg, juce::dontSendNotification);
        if (ok) {
            engine_.showNotice("EXP-dn", "Exported " + lastExportedFile_.getFileName().toStdString(), 2.4);
        }
        updatePreviewSummary();
        repaint();
    }
}

void SongExportComponent::paint(juce::Graphics& g) {
    g.fillAll(kBgChassis);

    // Header banner
    auto header = getLocalBounds().removeFromTop(52);
    g.setColour(juce::Colour::fromRGB(22, 24, 28));
    g.fillRect(header);
    g.setColour(kOrangeAccent);
    g.fillRect(header.removeFromBottom(2));

    g.setColour(kOrangeAccent);
    g.setFont(juce::Font(juce::FontOptions(17.5f, juce::Font::bold)));
    g.drawText("KUTIJA K-77  //  EXPORT SONG (WAV / MP3)", 18, 10, getWidth() - 36, 22, juce::Justification::centredLeft);

    g.setColour(kTextMuted);
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    g.drawText("Offline high-precision studio bounce with ID3 / RIFF metadata tags", 18, 30, getWidth() - 36, 16, juce::Justification::centredLeft);

    // Section card boxes
    auto drawCard = [&](juce::Rectangle<int> r, const juce::String& title) {
        g.setColour(kBgPanel);
        g.fillRoundedRectangle(r.toFloat(), 6.0f);
        g.setColour(kBorderMetal);
        g.drawRoundedRectangle(r.toFloat(), 6.0f, 1.0f);
        g.setColour(kOrangeAccent.withAlpha(0.85f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(title, r.getX() + 12, r.getY() + 6, r.getWidth() - 24, 16, juce::Justification::centredLeft);
    };

    drawCard({14, 62, getWidth() - 28, 152}, "SONG INFO & DESTINATION");
    drawCard({14, 224, getWidth() - 28, 198}, "AUDIO FORMAT & MASTERING SETTINGS");
    drawCard({14, 432, getWidth() - 28, 72}, "EXPORT PREVIEW & PROGRESS");

    // Progress bar inside bottom card
    auto progRect = juce::Rectangle<float>(26.0f, 480.0f, static_cast<float>(getWidth() - 52), 14.0f);
    g.setColour(juce::Colour::fromRGB(12, 13, 16));
    g.fillRoundedRectangle(progRect, 4.0f);
    g.setColour(kBorderMetal);
    g.drawRoundedRectangle(progRect, 4.0f, 1.0f);

    const float p = exporting_.load() ? progress_.load() : (exportSuccess_.load() ? 1.0f : 0.0f);
    if (p > 0.001f) {
        auto fill = progRect.reduced(1.5f);
        fill.setWidth(fill.getWidth() * std::clamp(p, 0.0f, 1.0f));
        g.setColour(exportSuccess_.load() && !exporting_.load() ? kLedGreen : kOrangeAccent);
        g.fillRoundedRectangle(fill, 3.0f);
    }
}

void SongExportComponent::resized() {
    const int w = getWidth();
    const int x0 = 26;
    const int fullW = w - 52;

    // Card 1: Song Info & Destination (y = 62..214)
    int y = 86;
    lblTitle_.setBounds(x0, y, 86, 26);
    txtTitle_.setBounds(x0 + 88, y, 224, 26);
    lblArtist_.setBounds(x0 + 324, y, 56, 26);
    txtArtist_.setBounds(x0 + 382, y, fullW - 382, 26);

    y += 34;
    lblAlbum_.setBounds(x0, y, 86, 26);
    txtAlbum_.setBounds(x0 + 88, y, 224, 26);
    lblYear_.setBounds(x0 + 324, y, 56, 26);
    txtYear_.setBounds(x0 + 382, y, 90, 26);

    y += 34;
    lblFolder_.setBounds(x0, y, 96, 26);
    txtFolder_.setBounds(x0 + 98, y, fullW - 196, 26);
    btnBrowse_.setBounds(x0 + fullW - 90, y, 90, 26);

    // Card 2: Format & Settings (y = 224..422)
    y = 248;
    lblSource_.setBounds(x0, y, 98, 26);
    cmbSource_.setBounds(x0 + 100, y, fullW - 100, 26);

    y += 34;
    lblFormat_.setBounds(x0, y, 98, 28);
    btnFmtWav_.setBounds(x0 + 100, y, 160, 28);
    btnFmtMp3_.setBounds(x0 + 268, y, 160, 28);

    y += 36;
    lblSampleRate_.setBounds(x0, y, 98, 26);
    cmbSampleRate_.setBounds(x0 + 100, y, 212, 26);
    lblChannels_.setBounds(x0 + 324, y, 76, 26);
    cmbChannels_.setBounds(x0 + 402, y, fullW - 402, 26);

    y += 34;
    // Dynamic WAV or MP3 row
    lblWavDepth_.setBounds(x0, y, 98, 26);
    cmbWavDepth_.setBounds(x0 + 100, y, 212, 26);

    lblMp3Bitrate_.setBounds(x0, y, 98, 26);
    cmbMp3Bitrate_.setBounds(x0 + 100, y, 212, 26);
    lblMp3Mode_.setBounds(x0 + 324, y, 76, 26);
    cmbMp3Mode_.setBounds(x0 + 402, y, fullW - 402, 26);

    y += 34;
    lblTail_.setBounds(x0, y, 98, 24);
    cmbTail_.setBounds(x0 + 100, y, 212, 24);
    chkIncludeFx_.setBounds(x0 + 324, y, 146, 24);
    chkVintageDac_.setBounds(x0 + 472, y, 152, 24);

    // Normalize toggle directly below tail on left
    chkNormalize_.setBounds(x0 + 100, y + 26, 230, 22);
    // Keep it nicely tucked inside Card 2 (card ends at 422; y+26 = 412 -> fits with 10px margin!)

    // Card 3: Preview & Progress (y = 432..504)
    lblSummary_.setBounds(x0, 450, fullW, 16);
    lblOutputPath_.setBounds(x0, 464, fullW, 15);
    // Progress bar is drawn at y = 480..494

    // Footer (y = 514..548)
    lblStatus_.setBounds(16, 518, w - 260, 28);
    btnCancel_.setBounds(w - 234, 516, 102, 32);
    btnExport_.setBounds(w - 124, 516, 110, 32);
}

} // namespace k77
