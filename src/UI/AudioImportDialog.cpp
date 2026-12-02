#include "AudioImportDialog.h"
#include <iomanip>
#include <sstream>

namespace k77 {

namespace {
juce::File getLastDirConfigFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("KutijaK77");
    dir.createDirectory();
    return dir.getChildFile("last_import_dir.txt");
}
} // namespace

juce::File AudioImportComponent::getSavedImportDirectory() {
    auto cfg = getLastDirConfigFile();
    if (cfg.existsAsFile()) {
        const auto path = cfg.loadFileAsString().trim();
        if (path.isNotEmpty()) {
            juce::File f(path);
            if (f.isDirectory()) return f;
        }
    }
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory);
}

void AudioImportComponent::saveImportDirectory(const juce::File& dir) {
    if (!dir.isDirectory()) return;
    getLastDirConfigFile().replaceWithText(dir.getFullPathName());
}

AudioImportComponent::AudioImportComponent(SamplerEngine& engine,
                                           AudioPreviewPlayer& previewPlayer,
                                           int initialGlobalPadIdx,
                                           std::function<void()> onRequestClose)
    : engine_(engine),
      preview_(previewPlayer),
      onRequestClose_(std::move(onRequestClose)),
      fileFilter_("*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.wma", "*", "Audio Files") {
    setWantsKeyboardFocus(true);

    const auto startDir = getSavedImportDirectory();
    browser_ = std::make_unique<juce::FileBrowserComponent>(
        juce::FileBrowserComponent::openMode |
        juce::FileBrowserComponent::canSelectFiles |
        juce::FileBrowserComponent::filenameBoxIsReadOnly,
        startDir,
        &fileFilter_,
        nullptr);

    browser_->setColour(juce::FileBrowserComponent::currentPathBoxBackgroundColourId, juce::Colour::fromRGB(32, 34, 38));
    browser_->setColour(juce::FileBrowserComponent::currentPathBoxTextColourId, juce::Colour::fromRGB(232, 234, 238));
    browser_->setColour(juce::FileBrowserComponent::filenameBoxBackgroundColourId, juce::Colour::fromRGB(32, 34, 38));
    browser_->setColour(juce::FileBrowserComponent::filenameBoxTextColourId, juce::Colour::fromRGB(232, 234, 238));
    browser_->setColour(juce::DirectoryContentsDisplayComponent::highlightColourId, juce::Colour::fromRGB(220, 108, 24));
    browser_->setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId, juce::Colours::white);
    browser_->setColour(juce::DirectoryContentsDisplayComponent::textColourId, juce::Colour::fromRGB(226, 228, 232));
    browser_->addListener(this);
    addAndMakeVisible(*browser_);

    infoLabel_.setFont(juce::FontOptions(13.0f));
    infoLabel_.setColour(juce::Label::textColourId, juce::Colour::fromRGB(226, 228, 232));
    infoLabel_.setText("Select an audio file in the folder above to preview it live.", juce::dontSendNotification);
    addAndMakeVisible(infoLabel_);

    auto styleBtn = [](juce::TextButton& b, bool accent = false) {
        b.setColour(juce::TextButton::buttonColourId,
                    accent ? juce::Colour::fromRGB(232, 114, 24) : juce::Colour::fromRGB(42, 45, 50));
        b.setColour(juce::TextButton::textColourOffId,
                    accent ? juce::Colours::white : juce::Colour::fromRGB(230, 232, 236));
    };

    styleBtn(btnPlayStop_, false);
    styleBtn(btnImportNext_, false);
    styleBtn(btnImport_, true);
    styleBtn(btnClose_, false);

    btnPlayStop_.onClick = [this] {
        if (preview_.isPlaying()) {
            preview_.stop();
        } else if (selectedFile_.existsAsFile()) {
            if (!clipInfo_.loaded) {
                preview_.loadFile(selectedFile_, true);
                clipInfo_ = preview_.getClipInfo();
            } else {
                preview_.play(0.0);
            }
        }
        repaint();
    };
    addAndMakeVisible(btnPlayStop_);

    chkAutoPlay_.setToggleState(true, juce::dontSendNotification);
    chkAutoPlay_.setColour(juce::ToggleButton::textColourId, juce::Colour::fromRGB(238, 138, 46));
    chkAutoPlay_.setColour(juce::ToggleButton::tickColourId, juce::Colour::fromRGB(246, 130, 32));
    addAndMakeVisible(chkAutoPlay_);

    volLabel_.setFont(juce::FontOptions(12.5f));
    volLabel_.setColour(juce::Label::textColourId, juce::Colour::fromRGB(195, 198, 205));
    volLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(volLabel_);

    volSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    volSlider_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    volSlider_.setRange(0.0, 1.0, 0.01);
    volSlider_.setValue(preview_.getVolume(), juce::dontSendNotification);
    volSlider_.setColour(juce::Slider::thumbColourId, juce::Colour::fromRGB(246, 130, 32));
    volSlider_.setColour(juce::Slider::trackColourId, juce::Colour::fromRGB(220, 108, 24));
    volSlider_.onValueChange = [this] {
        preview_.setVolume(static_cast<float>(volSlider_.getValue()));
    };
    addAndMakeVisible(volSlider_);

    padLabel_.setFont(juce::FontOptions(12.5f));
    padLabel_.setColour(juce::Label::textColourId, juce::Colour::fromRGB(195, 198, 205));
    padLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(padLabel_);

    for (int b = 0; b < kNumBanks; ++b) {
        for (int p = 0; p < kPadsPerBank; ++p) {
            const int globalIdx = b * kPadsPerBank + p;
            padSelector_.addItem("Bank " + juce::String(b + 1) + " · Pad " + juce::String(p + 1), globalIdx + 1);
        }
    }
    const int clampedPad = std::clamp(initialGlobalPadIdx, 0, kTotalPads - 1);
    padSelector_.setSelectedId(clampedPad + 1, juce::dontSendNotification);
    padSelector_.setColour(juce::ComboBox::backgroundColourId, juce::Colour::fromRGB(34, 36, 42));
    padSelector_.setColour(juce::ComboBox::textColourId, juce::Colour::fromRGB(235, 237, 240));
    addAndMakeVisible(padSelector_);

    btnImportNext_.setTooltip("Import sample to Target Pad and advance to the next pad");
    btnImportNext_.onClick = [this] { importSelected(true); };
    addAndMakeVisible(btnImportNext_);

    btnImport_.setTooltip("Import sample to Target Pad and close");
    btnImport_.onClick = [this] { importSelected(false); };
    addAndMakeVisible(btnImport_);

    btnClose_.onClick = [this] {
        preview_.stop();
        if (onRequestClose_) onRequestClose_();
    };
    addAndMakeVisible(btnClose_);

    setSize(800, 560);
    startTimerHz(30);
}

AudioImportComponent::~AudioImportComponent() {
    stopTimer();
    preview_.stop();
    if (browser_) browser_->removeListener(this);
}

juce::Rectangle<int> AudioImportComponent::getWaveformBounds() const {
    auto r = getLocalBounds().reduced(10);
    auto bottom = r.removeFromBottom(146);
    bottom.removeFromTop(24); // info label
    return bottom.removeFromTop(66);
}

void AudioImportComponent::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour::fromRGB(22, 24, 28));

    // Bottom audition panel background
    auto panelRect = getLocalBounds().removeFromBottom(158);
    g.setColour(juce::Colour::fromRGB(16, 17, 20));
    g.fillRect(panelRect);
    g.setColour(juce::Colour::fromRGB(52, 55, 62));
    g.drawHorizontalLine(panelRect.getY(), 0.0f, static_cast<float>(getWidth()));

    // Recessed waveform preview box
    const auto wf = getWaveformBounds().toFloat();
    g.setColour(juce::Colour::fromRGB(11, 12, 15));
    g.fillRoundedRectangle(wf, 5.0f);
    g.setColour(juce::Colour::fromRGB(48, 52, 60));
    g.drawRoundedRectangle(wf, 5.0f, 1.0f);

    const float midY = wf.getCentreY();
    g.setColour(juce::Colour::fromRGBA(255, 255, 255, 22));
    g.drawHorizontalLine(static_cast<int>(midY), wf.getX() + 4.0f, wf.getRight() - 4.0f);

    if (clipInfo_.loaded && !clipInfo_.waveformPeaks.empty()) {
        const auto& peaks = clipInfo_.waveformPeaks;
        const int bins = static_cast<int>(peaks.size());
        const float innerX = wf.getX() + 4.0f;
        const float innerW = wf.getWidth() - 8.0f;
        const float maxHalfH = wf.getHeight() * 0.44f;
        const float barW = std::max(1.2f, innerW / static_cast<float>(bins));
        const double prog = preview_.getProgress01();
        const bool playing = preview_.isPlaying();

        for (int b = 0; b < bins; ++b) {
            const float normX = static_cast<float>(b) / static_cast<float>(bins);
            const float x = innerX + normX * innerW;
            const float h = std::max(1.5f, peaks[static_cast<size_t>(b)] * maxHalfH);
            const bool behindPlayhead = playing && (normX <= prog);
            g.setColour(behindPlayhead
                            ? juce::Colour::fromRGB(255, 160, 56)
                            : juce::Colour::fromRGB(224, 110, 26));
            g.fillRect(x, midY - h, std::max(1.0f, barW - 0.5f), h * 2.0f);
        }

        if (playing) {
            const float px = innerX + static_cast<float>(prog) * innerW;
            g.setColour(juce::Colours::white.withAlpha(0.92f));
            g.drawVerticalLine(static_cast<int>(px), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
        }
    } else {
        g.setColour(juce::Colour::fromRGB(115, 120, 130));
        g.setFont(juce::FontOptions(12.5f));
        g.drawFittedText("Click any audio file above to hear it immediately (click waveform to scrub)",
                         wf.toNearestInt(), juce::Justification::centred, 1);
    }
}

void AudioImportComponent::resized() {
    auto r = getLocalBounds().reduced(10);
    auto bottom = r.removeFromBottom(146);

    if (browser_) {
        browser_->setBounds(r.withTrimmedBottom(6));
    }

    infoLabel_.setBounds(bottom.removeFromTop(22));
    bottom.removeFromTop(70); // waveform area + spacing

    auto ctrlRow = bottom.removeFromTop(32);
    const int gap = 6;

    btnPlayStop_.setBounds(ctrlRow.removeFromLeft(66)); ctrlRow.removeFromLeft(gap);
    chkAutoPlay_.setBounds(ctrlRow.removeFromLeft(88)); ctrlRow.removeFromLeft(gap);
    volLabel_.setBounds(ctrlRow.removeFromLeft(26));
    volSlider_.setBounds(ctrlRow.removeFromLeft(90));   ctrlRow.removeFromLeft(10);

    btnClose_.setBounds(ctrlRow.removeFromRight(66));       ctrlRow.removeFromRight(gap);
    btnImport_.setBounds(ctrlRow.removeFromRight(84));      ctrlRow.removeFromRight(gap);
    btnImportNext_.setBounds(ctrlRow.removeFromRight(104)); ctrlRow.removeFromRight(10);

    padSelector_.setBounds(ctrlRow.removeFromRight(124));   ctrlRow.removeFromRight(4);
    padLabel_.setBounds(ctrlRow);
}

void AudioImportComponent::mouseDown(const juce::MouseEvent& e) {
    const auto wf = getWaveformBounds();
    if (wf.contains(e.getPosition()) && clipInfo_.loaded) {
        const double norm = std::clamp(
            static_cast<double>(e.x - wf.getX()) / std::max(1.0, static_cast<double>(wf.getWidth())),
            0.0, 0.995);
        preview_.play(norm);
        repaint();
    }
}

bool AudioImportComponent::keyPressed(const juce::KeyPress& key) {
    if (key.getKeyCode() == juce::KeyPress::spaceKey) {
        btnPlayStop_.triggerClick();
        return true;
    }
    return false;
}

void AudioImportComponent::selectionChanged() {
    if (!browser_) return;
    const auto f = browser_->getSelectedFile(0);
    if (f.existsAsFile() && f != selectedFile_) {
        selectedFile_ = f;
        saveImportDirectory(f.getParentDirectory());
        if (preview_.loadFile(f, chkAutoPlay_.getToggleState())) {
            clipInfo_ = preview_.getClipInfo();
        } else {
            clipInfo_ = {};
        }
        updateInfoLabel();
        repaint();
    }
}

void AudioImportComponent::fileClicked(const juce::File& file, const juce::MouseEvent&) {
    if (!file.existsAsFile()) return;
    if (file == selectedFile_) {
        if (chkAutoPlay_.getToggleState() && clipInfo_.loaded) {
            preview_.play(0.0);
            repaint();
        }
        return;
    }
    selectedFile_ = file;
    saveImportDirectory(file.getParentDirectory());
    if (preview_.loadFile(file, chkAutoPlay_.getToggleState())) {
        clipInfo_ = preview_.getClipInfo();
    } else {
        clipInfo_ = {};
    }
    updateInfoLabel();
    repaint();
}

void AudioImportComponent::fileDoubleClicked(const juce::File& file) {
    if (file.existsAsFile()) {
        selectedFile_ = file;
        importSelected(false);
    }
}

void AudioImportComponent::browserRootChanged(const juce::File& newRoot) {
    if (newRoot.isDirectory()) {
        saveImportDirectory(newRoot);
    }
}

void AudioImportComponent::timerCallback() {
    const bool playing = preview_.isPlaying();
    btnPlayStop_.setButtonText(playing ? "Stop" : "Play");
    if (playing) {
        repaint(getWaveformBounds());
    }
}

void AudioImportComponent::updateInfoLabel() {
    if (!clipInfo_.loaded) {
        infoLabel_.setText(selectedFile_.existsAsFile()
                               ? ("Unsupported or unreadable audio file: " + selectedFile_.getFileName())
                               : "Select an audio file in the folder above to preview it live.",
                           juce::dontSendNotification);
        return;
    }

    std::ostringstream oss;
    oss << clipInfo_.fileName << "   |   "
        << std::fixed << std::setprecision(2) << clipInfo_.durationSec << " s   |   "
        << std::setprecision(1) << (clipInfo_.sampleRate / 1000.0) << " kHz   |   "
        << (clipInfo_.numChannels > 1 ? "Stereo" : "Mono");
    if (clipInfo_.bitsPerSample > 0) {
        oss << "   |   " << clipInfo_.bitsPerSample << "-bit";
    }
    infoLabel_.setText(oss.str(), juce::dontSendNotification);
}

void AudioImportComponent::importSelected(bool advanceAndKeepOpen) {
    if (!selectedFile_.existsAsFile()) return;

    const int globalPadIdx = std::clamp(padSelector_.getSelectedId() - 1, 0, kTotalPads - 1);
    preview_.stop();
    saveImportDirectory(selectedFile_.getParentDirectory());

    if (engine_.importAudioToGlobalPad(selectedFile_, globalPadIdx)) {
        if (advanceAndKeepOpen) {
            const int nextPad = (globalPadIdx + 1) % kTotalPads;
            padSelector_.setSelectedId(nextPad + 1, juce::dontSendNotification);
            infoLabel_.setText("Imported '" + selectedFile_.getFileName() + "' -> Bank " +
                               juce::String((globalPadIdx / 8) + 1) + " Pad " +
                               juce::String((globalPadIdx % 8) + 1) + " (ready for next!)",
                               juce::dontSendNotification);
        } else if (onRequestClose_) {
            onRequestClose_();
        }
    } else {
        infoLabel_.setText("RAM full! Enable Ext RAM in the top bar or erase a sample slot.",
                           juce::dontSendNotification);
    }
}

} // namespace k77
