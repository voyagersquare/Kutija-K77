#pragma once
#include "../Engine/SamplerEngine.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace k77 {

class TopUtilityBar : public juce::Component, private juce::Timer {
public:
    TopUtilityBar(SamplerEngine& engine,
                  std::function<void()> onOpenAudioMidiSettings,
                  std::function<void()> onImportWav,
                  std::function<void()> onExportWav,
                  std::function<void()> onLoadCard,
                  std::function<void()> onSaveCard);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void showKeysPopup();

    SamplerEngine& engine_;
    juce::TextButton btnAudioMidi_{"Audio / MIDI"};
    juce::TextButton btnImportWav_{"Import WAV"};
    juce::TextButton btnExportWav_{"Export WAV"};
    juce::TextButton btnLoadCard_{"Load Card"};
    juce::TextButton btnSaveCard_{"Save Card"};
    juce::ToggleButton chk18Bit_{"18-bit"};
    juce::ToggleButton chkExtRam_{"Ext RAM"};
    juce::TextButton btnDemo_{"Demo Kit"};
    juce::TextButton btnKeys_{"Keys"};
    juce::Label      statusLabel_;
};

} // namespace k77
