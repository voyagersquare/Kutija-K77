#pragma once
#include "../Audio/AudioPreviewPlayer.h"
#include "../Audio/SystemAudioLoopback.h"
#include "../Engine/SamplerEngine.h"
#include "AudioImportDialog.h"
#include "HardwareFaceplate.h"
#include "SongArrangerWindow.h"
#include "SongExportDialog.h"
#include "TopUtilityBar.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <memory>
#include <vector>

namespace k77 {

class MainComponent : public juce::Component,
                      private juce::AudioIODeviceCallback,
                      private juce::MidiInputCallback,
                      private juce::ChangeListener,
                      private juce::Timer {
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
    void timerCallback() override;

    static juce::File getAudioSettingsFile();
    void saveAudioSettings() const;

    void openAudioMidiDialog();
    void openImportAudioDialog();
    void openExportWavDialog();
    void openExportPadWavDialog();
    void openExportSongDialog(bool defaultToArranger);
    void openSongArrangerWindow();
    void closeSongArrangerWindow();
    void openLoadCardDialog();
    void openSaveCardDialog();
    bool togglePcAudio(bool enable);

    SamplerEngine             engine_;
    SystemAudioLoopback       pcAudioLoopback_;
    AudioPreviewPlayer        previewPlayer_;
    juce::AudioDeviceManager  deviceManager_;
    juce::MidiMessageCollector midiCollector_;

    std::atomic<bool>   pcAudioEnabled_{false};
    std::atomic<double> currentSampleRate_{44100.0};
    std::vector<float>  pcAudioL_;
    std::vector<float>  pcAudioR_;

    std::unique_ptr<TopUtilityBar>      utilityBar_;
    std::unique_ptr<HardwareFaceplate>  faceplate_;
    std::unique_ptr<juce::FileChooser>  fileChooser_;
    std::unique_ptr<SongArrangerWindow> arrangerWindow_;
    juce::Component::SafePointer<juce::DialogWindow> importDialog_;
    juce::Component::SafePointer<juce::DialogWindow> songExportDialog_;
};

} // namespace k77
