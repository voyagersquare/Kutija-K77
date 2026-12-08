#pragma once
#include "../Engine/SamplerEngine.h"
#include "SevenSegDisplay.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <string>
#include <vector>

namespace k77 {

class HardwareFaceplate : public juce::Component,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer {
public:
    explicit HardwareFaceplate(SamplerEngine& engine);
    ~HardwareFaceplate() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

    // FileDragAndDropTarget (drag WAV/AIFF/FLAC directly onto any pad!)
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    float getAspectRatio() const { return aspect_; }

private:
    struct KnobDef {
        std::string id;
        float cx, cy, rx, ry, capRx, capRy;
        bool isSelector = false;
    };
    struct RectDef {
        std::string id;
        float cx, cy, w, h;
        float angleDeg = 0.0f;
    };
    struct LedDef {
        std::string id;
        float cx, cy;
        std::string color;
    };

    void timerCallback() override;
    void loadAssetsAndLayout();
    juce::Rectangle<float> getFaceplateRect() const;
    juce::Point<float> toNorm(juce::Point<float> px) const;

    int hitTestPad(juce::Point<float> normPt) const;
    std::string hitTestButton(juce::Point<float> normPt) const;
    std::string hitTestKnob(juce::Point<float> normPt) const;
    bool hitTestEdit1(juce::Point<float> normPt) const;

    void drawRotatedKnob(juce::Graphics& g,
                         const juce::Image& sprite,
                         juce::Rectangle<float> fp,
                         const KnobDef& k,
                         float angleDegFrom12OClock);
    void drawLedGlow(juce::Graphics& g, juce::Point<float> center, float radius,
                     const std::string& colorName, bool lit);

    SamplerEngine& engine_;
    HardwareUiSnapshot snap_;

    juce::Image baseImg_;
    juce::Image selectorKnobImg_;
    juce::Image potKnobImg_;
    juce::Image appBadgeImg_;

    float aspect_ = 1.45f;
    juce::Rectangle<float> ledWindowNorm_;
    RectDef edit1Norm_;
    std::vector<KnobDef> knobs_;
    std::vector<RectDef> buttons_;
    std::vector<RectDef> pads_;
    std::vector<LedDef> leds_;
    std::array<float, kNumEffectsPerBank> effectAngles_{};

    // Active pointer interaction
    std::string activeControlId_;
    int         activePadIdx_     = -1;
    bool        draggingKnob_     = false;
    bool        draggingEdit1_    = false;
    float       dragStartY_       = 0.0f;
    float       dragStartVal_     = 0.0f;
    int         dragHoverPadIdx_  = -1;

    // Right-click latch / hold state (emulates holding a button or pad continuously for 2-button combos)
    std::vector<std::string> latchedButtons_;
    std::array<bool, 8>      latchedPads_{};
    bool                     latchedSource_   = false;
    bool                     latchedLoopMark_ = false;
    bool isButtonLatched(const std::string& id) const;
    void releaseAllLatched();

    // Keyboard held key tracking (for GATE/Playlist pads, SOURCE, SPECIAL, TAP BPM, and LOOP/MARK)
    std::array<bool, 8> keyPadHeld_{};
    bool keySourceHeld_   = false;
    bool keySpecialHeld_  = false;
    bool keyTapBpmHeld_   = false;
    bool keyLoopMarkHeld_ = false;
};

} // namespace k77
