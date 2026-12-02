#include "MainComponent.h"

namespace k77 {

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

    // Initialize default Windows/Linux full-duplex audio (2 in, 2 out) + all available MIDI inputs
    auto err = deviceManager_.initialiseWithDefaultDevices(2, 2);
    if (err.isNotEmpty()) {
        // Fallback to output-only if no microphone/line-in is connected
        deviceManager_.initialiseWithDefaultDevices(0, 2);
    }
    deviceManager_.addAudioCallback(this);
    deviceManager_.addMidiInputDeviceCallback({}, this);
    for (const auto& info : juce::MidiInput::getAvailableDevices()) {
        deviceManager_.setMidiInputDeviceEnabled(info.identifier, true);
    }

    setSize(1160, 832);
}

MainComponent::~MainComponent() {
    deviceManager_.removeMidiInputDeviceCallback({}, this);
    deviceManager_.removeAudioCallback(this);
    deviceManager_.closeAudioDevice();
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
    engine_.processAudio(inputChannelData, numInputChannels,
                         outputChannelData, numOutputChannels,
                         numSamples, incomingMidi);
}

void MainComponent::openAudioMidiDialog() {
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent>(
        deviceManager_, 0, 2, 1, 2, true, false, true, false);
    selector->setSize(520, 440);

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(selector.release());
    opts.dialogTitle = "Kutija K-77 — Audio & MIDI Settings";
    opts.dialogBackgroundColour = juce::Colour::fromRGB(26, 28, 32);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = false;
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
