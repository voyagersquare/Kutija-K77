#pragma once
#include "../Engine/SamplerEngine.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace k77 {

class TopUtilityBar : public juce::Component, private juce::Timer {
public:
    TopUtilityBar(SamplerEngine& engine,
                  std::function<void()> onOpenAudioMidiSettings,
                  std::function<void()> onImportAudio,
                  std::function<void()> onExportWav,
                  std::function<void()> onLoadCard,
                  std::function<void()> onSaveCard,
                  std::function<bool(bool)> onTogglePcAudio);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void showKeysPopup();

    SamplerEngine& engine_;
    std::function<bool(bool)> onTogglePcAudio_;
    juce::Image appBadgeImg_;

    juce::TextButton   btnAudioMidi_{"Audio / MIDI"};
    juce::TextButton   btnImportAudio_{"Import Audio"};
    juce::TextButton   btnExportWav_{"Export..."};
    juce::TextButton   btnLoadCard_{"Load Card"};
    juce::TextButton   btnSaveCard_{"Save Card"};
    juce::TextButton   btnPcAudio_{"PC Audio"};
    juce::ToggleButton chk18Bit_{"18-bit"};
    juce::ToggleButton chkExtRam_{"Ext RAM"};
    juce::TextButton   btnClear_{"Clear All"};
    juce::TextButton   btnKeys_{"Keys"};
    juce::Label        statusLabel_;
};

} // namespace k77
