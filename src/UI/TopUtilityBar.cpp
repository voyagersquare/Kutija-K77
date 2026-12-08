#include "TopUtilityBar.h"
#include "KutijaAssets.h"

namespace k77 {

TopUtilityBar::TopUtilityBar(SamplerEngine& engine,
                             std::function<void()> onOpenAudioMidiSettings,
                             std::function<void()> onImportAudio,
                             std::function<void()> onExportWav,
                             std::function<void()> onLoadCard,
                             std::function<void()> onSaveCard,
                             std::function<bool(bool)> onTogglePcAudio)
    : engine_(engine),
      onTogglePcAudio_(std::move(onTogglePcAudio)) {
    appBadgeImg_ = juce::ImageCache::getFromMemory(
        KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);

    auto styleBtn = [](juce::TextButton& b) {
        b.setColour(juce::TextButton::buttonColourId, juce::Colour::fromRGB(36, 38, 42));
        b.setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(235, 92, 24));
        b.setColour(juce::TextButton::textColourOffId, juce::Colour::fromRGB(224, 226, 230));
        b.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    };

    for (auto* b : {&btnAudioMidi_, &btnImportAudio_, &btnExportWav_,
                    &btnLoadCard_, &btnSaveCard_, &btnPcAudio_, &btnClear_, &btnKeys_}) {
        styleBtn(*b);
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }

    btnAudioMidi_.onClick   = std::move(onOpenAudioMidiSettings);
    btnImportAudio_.onClick = std::move(onImportAudio);
    btnExportWav_.onClick   = std::move(onExportWav);
    btnLoadCard_.onClick    = std::move(onLoadCard);
    btnSaveCard_.onClick    = std::move(onSaveCard);
    btnClear_.onClick       = [this] { engine_.resetEmpty(); };
    btnKeys_.onClick        = [this] { showKeysPopup(); };

    btnPcAudio_.setClickingTogglesState(true);
    btnPcAudio_.setColour(juce::TextButton::buttonOnColourId, juce::Colour::fromRGB(214, 46, 36));
    btnPcAudio_.setTooltip("Capture internal computer audio (YouTube, Spotify, browser, etc.) via Windows WASAPI Loopback, then press RECORD (I) to sample it");
    btnPcAudio_.onClick = [this] {
        const bool wantOn = btnPcAudio_.getToggleState();
        if (onTogglePcAudio_) {
            const bool actualOn = onTogglePcAudio_(wantOn);
            btnPcAudio_.setToggleState(actualOn, juce::dontSendNotification);
            btnPcAudio_.setButtonText(actualOn ? "PC Audio ON" : "PC Audio");
        }
    };

    btnImportAudio_.setTooltip("Browse folders and preview audio files (WAV/AIFF/FLAC/MP3/OGG) before importing to a pad");
    btnClear_.setTooltip("Clear all samples, pads, and songs back to an empty sampler");

    chk18Bit_.setToggleState(true, juce::dontSendNotification);
    chk18Bit_.setWantsKeyboardFocus(false);
    chk18Bit_.setColour(juce::ToggleButton::textColourId, juce::Colour::fromRGB(238, 134, 42));
    chk18Bit_.setColour(juce::ToggleButton::tickColourId, juce::Colour::fromRGB(246, 130, 32));
    chk18Bit_.onClick = [this] { engine_.setVintageDac18Bit(chk18Bit_.getToggleState()); };
    addAndMakeVisible(chk18Bit_);

    chkExtRam_.setToggleState(false, juce::dontSendNotification);
    chkExtRam_.setWantsKeyboardFocus(false);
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

void TopUtilityBar::showKeysPopup() {
    const juce::String helpText =
        "PADS & BANKS\n"
        "  Q / W / E / R       Pads 1, 3, 5, 7 (top row)\n"
        "  A / S / D / F       Pads 2, 4, 6, 8 (bottom row)\n"
        "  Z or Y              SOURCE pad (live external / PC audio input)\n"
        "  L                   LOOP / MARK\n"
        "  1 / 2 / 3           BANK 1 / BANK 2 / BANK 3\n\n"
        "EFFECTS & EDIT CONTROLS\n"
        "  Up / Down           EDIT 1 wheel (Shift = fine step)\n"
        "  Left / Right        EDIT 2 knob  (Shift = fine step)\n"
        "  , / .  or PgDn/Up   EFFECT 11-position selector\n"
        "  X / V / C / N       EFFECT ON-OFF / Bank A-B / SYNC / PAD ENABLE\n\n"
        "FUNCTIONS, SAMPLING & SEQUENCER\n"
        "  P / O               PAD FUNCTION / SONG FUNCTION\n"
        "  - / + (or =)        Select Song 1-8 (Normal) or edit value\n"
        "  T (hold) + (- / +)  Set Song BPM (or tap T repeatedly for Tap BPM)\n"
        "  0 (hold)            SPECIAL modifier (e.g. 0+H = Major Scale)\n"
        "  I / U / K           RECORD / RE-SAMPLE / SAMPLE PLAY-STOP\n"
        "  G / M / H           GRADE / MONO-STEREO / PAD ASSIGN\n"
        "  Enter -> Space      SONG REC (arm) -> SONG PLAY/STOP (start recording)\n"
        "  Space / L+Space     SONG PLAY (1x) / LOOP SONG PLAY (continuous)\n"
        "  B / L (in Playlist) PLAYLIST mode (opens 256-step Song Arranger) / HOLD-LOOP\n"
        "  J / Esc             AUTO SYNC / EXIT\n\n"
        "TOP BAR & MOUSE CONTROLS\n"
        "  Right-Click Button  HOLD / LATCH button (e.g. TAP BPM + +/-, DELETE + Pad, SONG REC + PLAY)\n"
        "  Right-Click Pad     HOLD / LATCH pad (great for GATE pads, Playlist Hold, or DELETE erase)\n"
        "  Import Audio        Browse & audition samples live before loading\n"
        "  PC Audio            Record computer audio (YouTube/Spotify/etc.) + press RECORD (I)";

    juce::AlertWindow::showMessageBoxAsync(
        juce::MessageBoxIconType::InfoIcon,
        "Kutija K-77 - Keyboard Shortcuts",
        helpText,
        "OK");
}

void TopUtilityBar::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour::fromRGB(20, 21, 24));
    if (appBadgeImg_.isValid()) {
        const float sz = static_cast<float>(getHeight() - 8);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(appBadgeImg_, juce::Rectangle<float>(7.0f, 4.0f, sz, sz));
    }
    g.setColour(juce::Colour::fromRGB(48, 50, 56));
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
}

void TopUtilityBar::resized() {
    auto r = getLocalBounds().reduced(6, 4);
    r.removeFromLeft(28); // space for Kutija K-77 emblem badge
    const int gap = 4;
    btnAudioMidi_.setBounds(r.removeFromLeft(84));   r.removeFromLeft(gap);
    btnImportAudio_.setBounds(r.removeFromLeft(88)); r.removeFromLeft(gap);
    btnExportWav_.setBounds(r.removeFromLeft(74));   r.removeFromLeft(gap);
    btnLoadCard_.setBounds(r.removeFromLeft(70));    r.removeFromLeft(gap);
    btnSaveCard_.setBounds(r.removeFromLeft(70));    r.removeFromLeft(gap);
    btnPcAudio_.setBounds(r.removeFromLeft(86));     r.removeFromLeft(gap);
    chk18Bit_.setBounds(r.removeFromLeft(60));       r.removeFromLeft(gap);
    chkExtRam_.setBounds(r.removeFromLeft(72));      r.removeFromLeft(gap);
    btnClear_.setBounds(r.removeFromLeft(66));       r.removeFromLeft(gap);
    btnKeys_.setBounds(r.removeFromLeft(46));        r.removeFromLeft(8);
    statusLabel_.setBounds(r);
}

void TopUtilityBar::timerCallback() {
    const auto snap = engine_.getSnapshot();
    statusLabel_.setText(snap.statusHint, juce::dontSendNotification);
}

} // namespace k77
