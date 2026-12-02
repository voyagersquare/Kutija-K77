#include "MainComponent.h"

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
    utilityBar_ = std::make_unique<TopUtilityBar>(
        engine_,
        [this] { openAudioMidiDialog(); },
        [this] { openImportWavDialog(); },
        [this] { openExportWavDialog(); },
        [this] { openLoadCardDialog(); },
        [this] { openSaveCardDialog(); }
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
}

MainComponent::~MainComponent() {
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

    engine_.processAudio(inputChannelData, numInputChannels,
                         outputChannelData, std::min(2, numOutputChannels),
                         numSamples, incomingMidi);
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
    opts.dialogTitle = "Kutija K-77 — Audio (ASIO / WASAPI / DirectSound) & MIDI";
    opts.dialogBackgroundColour = juce::Colour::fromRGB(26, 28, 32);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;
    opts.launchAsync();
}

void MainComponent::openImportWavDialog() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Import Audio Sample to Selected Pad",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory),
        "*.wav;*.aif;*.aiff;*.flac");

    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            const auto file = fc.getResult();
            if (file.existsAsFile()) {
                const auto snap = engine_.getSnapshot();
                engine_.importWavToPad(file, snap.selectedPad % 8);
            }
        });
}

void MainComponent::openExportWavDialog() {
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
