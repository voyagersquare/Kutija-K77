#pragma once
#include "../Engine/SamplerEngine.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#include <memory>

namespace k77 {

/**
 * Floating FL-Studio-style single-row 256-step Song Arranger window.
 * Opens automatically when PLAYLIST mode is enabled on Kutija K-77.
 *  - Right-click any step  -> Popup menu (SONG 1 .. SONG 8, Clear Step)
 *  - Shift + Left-click/drag -> Erase step(s)
 *  - Left-click empty step -> Quick-fill with active Song brush
 *  - Plays continuously (LOOP ON) while the Song Arranger window stays open
 *  - Includes direct "Export WAV / MP3..." launcher
 */
class SongArrangerComponent : public juce::Component,
                              private juce::Timer {
public:
    SongArrangerComponent(SamplerEngine& engine,
                          std::function<void()> onOpenExportDialog);
    ~SongArrangerComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class StepStripComponent;

    void timerCallback() override;
    void jumpToPage(int pageIdx0to7);
    void ensureStepVisible(int stepIdx);
    void updateTransportUi();

    SamplerEngine&        engine_;
    std::function<void()> onOpenExportDialog_;

    int  activeBrushSong_ = 0; // 0..7 (Song 1..8)
    int  lastPlayingStep_ = -1;
    bool autoFollow_      = true;

    // Top transport & action bar
    juce::TextButton   btnPlayStop_{"PLAY"};
    juce::TextButton   btnLoop_{"LOOP: ON"};
    juce::TextButton   btnFollow_{"FOLLOW"};
    juce::TextButton   btnClearAll_{"Clear All"};
    juce::TextButton   btnExport_{"Export WAV / MP3..."};

    // Quick page-jump buttons for 256 steps (8 pages x 32 steps)
    std::array<juce::TextButton, 8> pageButtons_;

    // Horizontal single-row 256-step FL-Studio-style strip inside Viewport
    juce::Viewport                       viewport_;
    std::unique_ptr<StepStripComponent>  stepStrip_;

    // Cached snapshot info for header LED readout (repaints only when changed)
    bool         isPlaying_       = false;
    int          currentStep_     = -1;
    int          currentSong_     = 0;
    int          currentBar_      = 1;
    int          currentBeat_     = 1;
    double       currentBpm_      = 120.0;
    juce::String cachedReadout_;
    bool         cachedPlayingUi_ = false;
    bool         cachedLoopUi_    = true;
    bool         cachedFollowUi_  = true;
    bool         uiInitialized_   = false;
};

class SongArrangerWindow : public juce::DocumentWindow {
public:
    SongArrangerWindow(SamplerEngine& engine,
                       std::function<void()> onOpenExportDialog,
                       std::function<void()> onWindowClosed);
    ~SongArrangerWindow() override = default;

    void closeButtonPressed() override;

private:
    std::function<void()> onWindowClosed_;
};

} // namespace k77
