#pragma once
#include "../Audio/AudioPreviewPlayer.h"
#include "../Engine/SamplerEngine.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#include <memory>

namespace k77 {

/**
 * Custom Import Audio browser dialog with instant folder sample preview.
 * Clicking (or arrow-keying) any audio file in a folder previews it live
 * through the active ASIO / WASAPI / DirectSound output with a waveform display.
 */
class AudioImportComponent : public juce::Component,
                             private juce::FileBrowserListener,
                             private juce::Timer {
public:
    AudioImportComponent(SamplerEngine& engine,
                         AudioPreviewPlayer& previewPlayer,
                         int initialGlobalPadIdx,
                         std::function<void()> onRequestClose);
    ~AudioImportComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    static juce::File getSavedImportDirectory();
    static void       saveImportDirectory(const juce::File& dir);

private:
    void selectionChanged() override;
    void fileClicked(const juce::File& file, const juce::MouseEvent& e) override;
    void fileDoubleClicked(const juce::File& file) override;
    void browserRootChanged(const juce::File& newRoot) override;
    void timerCallback() override;

    void importSelected(bool advanceAndKeepOpen);
    void updateInfoLabel();
    juce::Rectangle<int> getWaveformBounds() const;

    SamplerEngine&        engine_;
    AudioPreviewPlayer&   preview_;
    std::function<void()> onRequestClose_;

    juce::WildcardFileFilter                 fileFilter_;
    std::unique_ptr<juce::FileBrowserComponent> browser_;

    juce::File      selectedFile_;
    PreviewClipInfo clipInfo_;

    juce::Label        infoLabel_;
    juce::TextButton   btnPlayStop_{"Play"};
    juce::ToggleButton chkAutoPlay_{"Auto-Play"};
    juce::Label        volLabel_{{}, "Vol"};
    juce::Slider       volSlider_;
    juce::Label        padLabel_{{}, "Target Pad:"};
    juce::ComboBox     padSelector_;
    juce::TextButton   btnImportNext_{"Import & Next"};
    juce::TextButton   btnImport_{"Import"};
    juce::TextButton   btnClose_{"Close"};
};

} // namespace k77
