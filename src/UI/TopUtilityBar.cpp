#include "TopUtilityBar.h"

namespace k77 {

TopUtilityBar::TopUtilityBar(SamplerEngine& engine,
                             std::function<void()> onOpenAudioMidiSettings,
                             std::function<void()> onImportWav,
                             std::function<void()> onExportWav,
                             std::function<void()> onLoadCard,
                             std::function<void()> onSaveCard)
    : engine_(engine) {
    auto styleBtn = [](juce::TextButton& b) {
        b.setColour(juce::TextButton::buttonColourId, juce::Colour::fromRGB(36, 38, 42));
        b.setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(240, 124, 30));
        b.setColour(juce::TextButton::textColourOffId, juce::Colour::fromRGB(224, 226, 230));
    };

    for (auto* b : {&btnAudioMidi_, &btnImportWav_, &btnExportWav_, &btnLoadCard_, &btnSaveCard_, &btnDemo_}) {
        styleBtn(*b);
        addAndMakeVisible(*b);
    }

    btnAudioMidi_.onClick = std::move(onOpenAudioMidiSettings);
    btnImportWav_.onClick = std::move(onImportWav);
    btnExportWav_.onClick = std::move(onExportWav);
    btnLoadCard_.onClick  = std::move(onLoadCard);
    btnSaveCard_.onClick  = std::move(onSaveCard);
    btnDemo_.onClick      = [this] { engine_.resetFactoryDemo(); };

    chk18Bit_.setToggleState(true, juce::dontSendNotification);
    chk18Bit_.setColour(juce::ToggleButton::textColourId, juce::Colour::fromRGB(238, 134, 42));
    chk18Bit_.setColour(juce::ToggleButton::tickColourId, juce::Colour::fromRGB(246, 130, 32));
    chk18Bit_.onClick = [this] { engine_.setVintageDac18Bit(chk18Bit_.getToggleState()); };
    addAndMakeVisible(chk18Bit_);

    chkExtRam_.setToggleState(false, juce::dontSendNotification);
    chkExtRam_.setColour(juce::ToggleButton::textColourId, juce::Colour::fromRGB(190, 194, 200));
    chkExtRam_.setColour(juce::ToggleButton::tickColourId, juce::Colour::fromRGB(246, 130, 32));
    chkExtRam_.onClick = [this] { engine_.setExtendedMemory(chkExtRam_.getToggleState()); };
    addAndMakeVisible(chkExtRam_);

    statusLabel_.setFont(juce::FontOptions(12.5f));
    statusLabel_.setColour(juce::Label::textColourId, juce::Colour::fromRGB(205, 208, 214));
    statusLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(statusLabel_);

    startTimerHz(15);
}

void TopUtilityBar::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour::fromRGB(20, 21, 24));
    g.setColour(juce::Colour::fromRGB(48, 50, 56));
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
}

void TopUtilityBar::resized() {
    auto r = getLocalBounds().reduced(6, 4);
    const int gap = 5;
    btnAudioMidi_.setBounds(r.removeFromLeft(90)); r.removeFromLeft(gap);
    btnImportWav_.setBounds(r.removeFromLeft(82)); r.removeFromLeft(gap);
    btnExportWav_.setBounds(r.removeFromLeft(82)); r.removeFromLeft(gap);
    btnLoadCard_.setBounds(r.removeFromLeft(78));  r.removeFromLeft(gap);
    btnSaveCard_.setBounds(r.removeFromLeft(78));  r.removeFromLeft(gap);
    chk18Bit_.setBounds(r.removeFromLeft(66));     r.removeFromLeft(gap);
    chkExtRam_.setBounds(r.removeFromLeft(78));    r.removeFromLeft(gap);
    btnDemo_.setBounds(r.removeFromLeft(74));      r.removeFromLeft(8);
    statusLabel_.setBounds(r);
}

void TopUtilityBar::timerCallback() {
    const auto snap = engine_.getSnapshot();
    statusLabel_.setText(snap.statusHint, juce::dontSendNotification);
}

} // namespace k77
