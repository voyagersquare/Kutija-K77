#pragma once
#include "../Engine/SamplerEngine.h"
#include "HardwareFaceplate.h"
#include "TopUtilityBar.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>

namespace k77 {

class MainComponent : public juce::Component,
                      private juce::AudioIODeviceCallback,
                      private juce::MidiInputCallback,
                      private juce::ChangeListener {
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void audioDeviceIOCallbackWithContext(const float* const* inputChannelData,
                                          int numInputChannels,
                                          float* const* outputChannelData,
                                          int numOutputChannels,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    static juce::File getAudioSettingsFile();
    void saveAudioSettings() const;

    void openAudioMidiDialog();
    void openImportWavDialog();
    void openExportWavDialog();
    void openLoadCardDialog();
    void openSaveCardDialog();

    SamplerEngine engine_;
    juce::AudioDeviceManager deviceManager_;
    juce::MidiMessageCollector midiCollector_;

    std::unique_ptr<TopUtilityBar>     utilityBar_;
    std::unique_ptr<HardwareFaceplate> faceplate_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace k77
