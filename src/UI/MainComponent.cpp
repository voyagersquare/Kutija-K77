#include "MainComponent.h"
#include "KutijaAssets.h"

namespace k77 {

juce::File MainComponent::getAudioSettingsFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("KutijaK77");
    dir.createDirectory();
    return dir.getChildFile("audio_settings.xml");
}

void MainComponent::saveAudioSettings() const {
    if (auto xml = deviceManager_.createStateXml()) {
        xml->writeTo(getAudioSettingsFile());
    }
}

MainComponent::MainComponent() {
    pcAudioL_.assign(4096, 0.0f);
    pcAudioR_.assign(4096, 0.0f);

    utilityBar_ = std::make_unique<TopUtilityBar>(
        engine_,
        [this] { openAudioMidiDialog(); },
        [this] { openImportAudioDialog(); },
        [this] { openExportWavDialog(); },
        [this] { openLoadCardDialog(); },
        [this] { openSaveCardDialog(); },
        [this](bool enable) { return togglePcAudio(enable); }
    );
    faceplate_ = std::make_unique<HardwareFaceplate>(engine_);

    addAndMakeVisible(*utilityBar_);
    addAndMakeVisible(*faceplate_);

    // Restore previously selected ASIO / WASAPI / DirectSound & MIDI setup if saved
    std::unique_ptr<juce::XmlElement> savedState;
    if (auto f = getAudioSettingsFile(); f.existsAsFile()) {
        savedState = juce::parseXML(f);
    }

    auto err = deviceManager_.initialise(2, 2, savedState.get(), true);
    if (err.isNotEmpty()) {
        // Fallback to default output-only if saved device is unplugged or no input exists
        err = deviceManager_.initialiseWithDefaultDevices(2, 2);
        if (err.isNotEmpty()) {
            deviceManager_.initialiseWithDefaultDevices(0, 2);
        }
    }

    deviceManager_.addChangeListener(this);
    deviceManager_.addAudioCallback(this);
    deviceManager_.addMidiInputDeviceCallback({}, this);
    for (const auto& info : juce::MidiInput::getAvailableDevices()) {
        deviceManager_.setMidiInputDeviceEnabled(info.identifier, true);
    }

    setSize(1160, 832);
    startTimerHz(20);
}

MainComponent::~MainComponent() {
    stopTimer();
    arrangerWindow_.reset();
    if (songExportDialog_ != nullptr) {
        songExportDialog_->exitModalState(0);
        delete songExportDialog_.getComponent();
    }
    if (importDialog_ != nullptr) {
        importDialog_->exitModalState(0);
        delete importDialog_.getComponent();
    }
    previewPlayer_.stop();
    pcAudioEnabled_.store(false, std::memory_order_release);
    pcAudioLoopback_.stop();
    saveAudioSettings();
    deviceManager_.removeChangeListener(this);
    deviceManager_.removeMidiInputDeviceCallback({}, this);
    deviceManager_.removeAudioCallback(this);
    deviceManager_.closeAudioDevice();
}

void MainComponent::changeListenerCallback(juce::ChangeBroadcaster* source) {
    if (source == &deviceManager_) {
        saveAudioSettings();
    }
}

void MainComponent::timerCallback() {
    const bool playlistOn = (engine_.getSnapshot().mode == OperatingMode::Playlist);
    if (playlistOn && arrangerWindow_ == nullptr) {
        openSongArrangerWindow();
    } else if (!playlistOn && arrangerWindow_ != nullptr) {
        closeSongArrangerWindow();
    }
}

void MainComponent::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour::fromRGB(16, 17, 19));
}

void MainComponent::resized() {
    auto r = getLocalBounds();
    utilityBar_->setBounds(r.removeFromTop(32));
    faceplate_->setBounds(r);
}

void MainComponent::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    const double sr = device ? device->getCurrentSampleRate() : 44100.0;
    const int bs    = device ? device->getCurrentBufferSizeSamples() : 512;
    currentSampleRate_.store(sr, std::memory_order_release);
    const size_t cap = static_cast<size_t>(std::max(4096, bs * 2));
    if (pcAudioL_.size() < cap) {
        pcAudioL_.assign(cap, 0.0f);
        pcAudioR_.assign(cap, 0.0f);
    }
    midiCollector_.reset(sr);
    engine_.prepare(sr, bs);
}

void MainComponent::audioDeviceStopped() {}

void MainComponent::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) {
    midiCollector_.addMessageToQueue(message);
}

void MainComponent::audioDeviceIOCallbackWithContext(const float* const* inputChannelData,
                                                     int numInputChannels,
                                                     float* const* outputChannelData,
                                                     int numOutputChannels,
                                                     int numSamples,
                                                     const juce::AudioIODeviceCallbackContext&) {
    juce::MidiBuffer incomingMidi;
    midiCollector_.removeNextBlockOfMessages(incomingMidi, numSamples);

    // Clear extra channels beyond stereo pair for multi-channel ASIO interfaces
    for (int ch = 2; ch < numOutputChannels; ++ch) {
        if (outputChannelData && outputChannelData[ch]) {
            juce::FloatVectorOperations::clear(outputChannelData[ch], numSamples);
        }
    }

    const double sr = currentSampleRate_.load(std::memory_order_acquire);

    // If PC Audio Loopback is active, feed internal computer audio into sampler's external input
    const float* const* effectiveIn = inputChannelData;
    int effectiveInCh = numInputChannels;
    const float* pcPtrs[2] = {nullptr, nullptr};

    if (pcAudioEnabled_.load(std::memory_order_acquire) &&
        static_cast<size_t>(numSamples) <= pcAudioL_.size()) {
        pcAudioLoopback_.readStereo(pcAudioL_.data(), pcAudioR_.data(), numSamples, sr);
        pcPtrs[0] = pcAudioL_.data();
        pcPtrs[1] = pcAudioR_.data();
        effectiveIn = pcPtrs;
        effectiveInCh = 2;
    }

    engine_.processAudio(effectiveIn, effectiveInCh,
                         outputChannelData, std::min(2, numOutputChannels),
                         numSamples, incomingMidi);

    // Mix live sample audition preview (Import Audio browser) into main stereo output
    if (numOutputChannels >= 1 && outputChannelData) {
        float* outL = outputChannelData[0];
        float* outR = (numOutputChannels >= 2) ? outputChannelData[1] : nullptr;
        previewPlayer_.mixIntoOutput(outL, outR, numSamples, sr);
    }
}

bool MainComponent::togglePcAudio(bool enable) {
    if (enable) {
        if (pcAudioLoopback_.start()) {
            pcAudioEnabled_.store(true, std::memory_order_release);
            engine_.showNotice("PC-in ", "PC Audio Loopback ON — Play PC audio & press RECORD (I) to sample", 3.2);
            return true;
        }
        pcAudioEnabled_.store(false, std::memory_order_release);
        engine_.showNotice("no-PC ", pcAudioLoopback_.getLastError().empty()
                                         ? "PC Audio Loopback unavailable"
                                         : pcAudioLoopback_.getLastError(), 3.0);
        return false;
    }

    pcAudioEnabled_.store(false, std::memory_order_release);
    pcAudioLoopback_.stop();
    engine_.showNotice("Lin-in", "Audio Input: External Mic / Line / ASIO", 2.2);
    return false;
}

void MainComponent::openAudioMidiDialog() {
    // Full ASIO / WASAPI / DirectSound selector with up to 32 stereo-paired I/O channels & ASIO Control Panel!
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent>(
        deviceManager_,
        0, 32,   // min/max input channels (supports multi-channel ASIO interfaces)
        1, 32,   // min/max output channels
        true,    // show MIDI inputs
        false,   // show MIDI output selector
        true,    // show channels as stereo pairs
        false    // show all advanced options (buffer size, sample rate, ASIO Control Panel) immediately
    );
    selector->setSize(560, 540);

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(selector.release());
    opts.dialogTitle = "Kutija K-77 - Audio (ASIO / WASAPI / DirectSound) & MIDI";
    opts.dialogBackgroundColour = juce::Colour::fromRGB(26, 28, 32);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;
    if (auto* w = opts.launchAsync()) {
        auto ic = juce::ImageCache::getFromMemory(KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);
        if (ic.isValid()) w->setIcon(ic);
    }
}

void MainComponent::openImportAudioDialog() {
    if (importDialog_ != nullptr) {
        importDialog_->toFront(true);
        return;
    }

    const auto snap = engine_.getSnapshot();

    auto closeFn = [safe = juce::Component::SafePointer<MainComponent>(this)] {
        if (safe == nullptr) return;
        safe->previewPlayer_.stop();
        if (safe->importDialog_ != nullptr) {
            safe->importDialog_->closeButtonPressed();
        }
        if (safe->faceplate_) {
            safe->faceplate_->grabKeyboardFocus();
        }
    };

    auto content = std::make_unique<AudioImportComponent>(
        engine_, previewPlayer_, snap.selectedPad, std::move(closeFn));

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content.release());
    opts.dialogTitle = "Kutija K-77 - Import Audio (Click file to preview)";
    opts.dialogBackgroundColour = juce::Colour::fromRGB(22, 24, 28);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;
    importDialog_ = opts.launchAsync();
    if (importDialog_ != nullptr) {
        auto ic = juce::ImageCache::getFromMemory(KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);
        if (ic.isValid()) importDialog_->setIcon(ic);
    }
}

void MainComponent::openExportWavDialog() {
    juce::PopupMenu menu;
    menu.addSectionHeader("Kutija K-77 Export");
    menu.addItem(1, "Export Song / Playlist (WAV / MP3)...");
    menu.addItem(2, "Export Selected Pad Sample (WAV)...");

    auto safe = juce::Component::SafePointer<MainComponent>(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe](int choice) {
        if (safe == nullptr) return;
        if (choice == 1) {
            safe->openExportSongDialog(safe->engine_.getArrangerUsedCount() > 0);
        } else if (choice == 2) {
            safe->openExportPadWavDialog();
        }
    });
}

void MainComponent::openExportPadWavDialog() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export Selected Pad Sample as WAV",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("kutija_sample.wav"),
        "*.wav");

    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            auto file = fc.getResult();
            if (file != juce::File{}) {
                if (!file.hasFileExtension(".wav")) file = file.withFileExtension(".wav");
                engine_.exportSelectedPadToWav(file);
            }
        });
}

void MainComponent::openExportSongDialog(bool defaultToArranger) {
    if (songExportDialog_ != nullptr) {
        songExportDialog_->toFront(true);
        return;
    }

    auto closeFn = [safe = juce::Component::SafePointer<MainComponent>(this)] {
        if (safe == nullptr) return;
        if (safe->songExportDialog_ != nullptr) {
            safe->songExportDialog_->closeButtonPressed();
        }
    };

    auto content = std::make_unique<SongExportComponent>(
        engine_, defaultToArranger, std::move(closeFn));

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content.release());
    opts.dialogTitle = "Kutija K-77 - Export Song (WAV / MP3)";
    opts.dialogBackgroundColour = juce::Colour::fromRGB(16, 17, 19);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = false;
    songExportDialog_ = opts.launchAsync();
    if (songExportDialog_ != nullptr) {
        auto ic = juce::ImageCache::getFromMemory(KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);
        if (ic.isValid()) songExportDialog_->setIcon(ic);
    }
}

void MainComponent::openSongArrangerWindow() {
    if (arrangerWindow_ != nullptr) {
        arrangerWindow_->toFront(true);
        return;
    }

    auto safe = juce::Component::SafePointer<MainComponent>(this);
    arrangerWindow_ = std::make_unique<SongArrangerWindow>(
        engine_,
        [safe] {
            if (safe != nullptr) safe->openExportSongDialog(true);
        },
        [safe] {
            if (safe == nullptr) return;
            // Closing Song Arranger stops playback and exits Playlist mode cleanly
            safe->engine_.exitPlaylistMode();
            juce::MessageManager::callAsync([safe] {
                if (safe != nullptr) {
                    safe->closeSongArrangerWindow();
                }
            });
        });

    if (auto* topWin = getTopLevelComponent()) {
        const auto mainBounds = topWin->getScreenBounds();
        const int targetW = std::min(1140, std::max(860, mainBounds.getWidth()));
        const int targetH = 290;
        const int targetX = mainBounds.getX() + (mainBounds.getWidth() - targetW) / 2;
        const int targetY = std::max(40, mainBounds.getBottom() - targetH - 24);
        arrangerWindow_->setBounds(targetX, targetY, targetW, targetH);
    }
    arrangerWindow_->toFront(true);
}

void MainComponent::closeSongArrangerWindow() {
    if (arrangerWindow_ != nullptr) {
        arrangerWindow_.reset();
    }
    if (faceplate_) {
        faceplate_->grabKeyboardFocus();
    }
}

void MainComponent::openLoadCardDialog() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Load Virtual SmartMedia Card (.k77card)",
        SmartMediaStore::getDefaultCardsDirectory(),
        "*.k77card;*.k77");

    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            const auto file = fc.getResult();
            if (file.existsAsFile()) engine_.loadSmartMediaCard(file);
        });
}

void MainComponent::openSaveCardDialog() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save Virtual SmartMedia Card (.k77card)",
        engine_.getActiveCardFile(),
        "*.k77card");

    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            auto file = fc.getResult();
            if (file != juce::File{}) {
                if (!file.hasFileExtension(".k77card")) file = file.withFileExtension(".k77card");
                engine_.saveSmartMediaCard(file);
            }
        });
}

} // namespace k77
