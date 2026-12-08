#include "SongArrangerWindow.h"
#include "KutijaAssets.h"
#include <algorithm>
#include <cmath>

namespace k77 {

namespace {

const juce::Colour kBgChassis    = juce::Colour::fromRGB(16, 17, 19);
const juce::Colour kBgPanel      = juce::Colour::fromRGB(24, 26, 30);
const juce::Colour kBgControl    = juce::Colour::fromRGB(34, 37, 43);
const juce::Colour kBorderMetal  = juce::Colour::fromRGB(54, 58, 66);
const juce::Colour kOrangeAccent = juce::Colour::fromRGB(246, 130, 32);
const juce::Colour kLedRed       = juce::Colour::fromRGB(255, 36, 78);
const juce::Colour kLedGreen     = juce::Colour::fromRGB(70, 235, 95);
const juce::Colour kTextLight    = juce::Colour::fromRGB(232, 234, 238);
const juce::Colour kTextMuted    = juce::Colour::fromRGB(164, 170, 182);

// FL-Studio-inspired 4-step alternating empty pad shades harmonized with Kutija K-77 charcoal
const juce::Colour kStepEmptyA   = juce::Colour::fromRGB(38, 41, 48);
const juce::Colour kStepEmptyB   = juce::Colour::fromRGB(54, 42, 40); // warm bronze-slate beat group

// Distinct high-contrast colors for SONG 1 .. SONG 8 (starting with Kutija K-77 Signature Orange!)
const juce::Colour kSongColors[kNumSongs] = {
    juce::Colour::fromRGB(246, 130, 32), // SONG 1 - Kutija K-77 Orange
    juce::Colour::fromRGB(230, 182, 42), // SONG 2 - Vintage Amber Gold
    juce::Colour::fromRGB(232, 62, 88),  // SONG 3 - Crimson LED Red
    juce::Colour::fromRGB(64, 206, 108), // SONG 4 - Pad LED Green
    juce::Colour::fromRGB(52, 184, 224), // SONG 5 - Studio Cyan
    juce::Colour::fromRGB(224, 102, 178),// SONG 6 - Magenta Rose
    juce::Colour::fromRGB(146, 118, 240),// SONG 7 - Electric Violet
    juce::Colour::fromRGB(180, 190, 204) // SONG 8 - Brushed Titanium
};

constexpr int kStepW       = 58;
constexpr int kStepGap     = 4;
constexpr int kGroupExtra  = 8; // Extra spacing between every 4 steps (FL Studio bar grouping!)
constexpr int kStripPadX   = 12;

int stepIndexToX(int stepIdx) {
    const int groupsBefore = stepIdx / 4;
    return kStripPadX + stepIdx * (kStepW + kStepGap) + groupsBefore * kGroupExtra;
}

int totalStripWidth() {
    return stepIndexToX(kArrangerSteps - 1) + kStepW + kStripPadX;
}

juce::String formatDuration(double sec) {
    const int totalSec = std::max(0, static_cast<int>(std::round(sec)));
    const int m = totalSec / 60;
    const int s = totalSec % 60;
    return juce::String::formatted("%02d:%02d", m, s);
}

} // namespace

// ============================================================================
// Single-Row 256-Step FL-Studio-Style Sequencer Strip
// ============================================================================
class SongArrangerComponent::StepStripComponent : public juce::Component {
public:
    StepStripComponent(SamplerEngine& engine,
                       int& activeBrushSong,
                       std::function<void()> onStepsChanged)
        : engine_(engine),
          activeBrushSong_(activeBrushSong),
          onStepsChanged_(std::move(onStepsChanged)) {
        setSize(totalStripWidth(), 132);
    }

    void setPlaybackState(bool playing, int activeStep) {
        if (playing_ != playing || activeStep_ != activeStep) {
            playing_ = playing;
            activeStep_ = activeStep;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour::fromRGB(18, 19, 23));

        const auto steps = engine_.getArrangerSteps();
        const auto clip = g.getClipBounds();

        // Draw subtle vertical bar separators & 4-step group header labels
        for (int gIdx = 0; gIdx < kArrangerSteps / 4; ++gIdx) {
            const int firstStep = gIdx * 4;
            const int gx = stepIndexToX(firstStep);
            const int gw = 4 * kStepW + 3 * kStepGap;
            if (gx + gw < clip.getX() - 20 || gx > clip.getRight() + 20) continue;

            // Group background tray
            g.setColour((gIdx % 2 == 0) ? juce::Colour::fromRGB(22, 24, 29)
                                        : juce::Colour::fromRGB(26, 24, 27));
            g.fillRoundedRectangle(static_cast<float>(gx - 3), 20.0f,
                                   static_cast<float>(gw + 6), 104.0f, 6.0f);

            // Group index tag ("1-4", "5-8", ...)
            g.setColour(kTextMuted.withAlpha(0.75f));
            g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
            g.drawText(juce::String(firstStep + 1) + "-" + juce::String(firstStep + 4),
                       gx, 4, gw, 14, juce::Justification::centredLeft);
        }

        // Draw each visible step button (0..255)
        for (int i = 0; i < kArrangerSteps; ++i) {
            const int x = stepIndexToX(i);
            if (x + kStepW < clip.getX() - 4 || x > clip.getRight() + 4) continue;

            const int assignedSong = steps[static_cast<size_t>(i)]; // -1 or 0..7
            const bool isCurrent = (playing_ && activeStep_ == i);
            const bool isHovered = (hoveredStep_ == i);
            const bool altGroup  = ((i / 4) % 2 == 1);

            // 1. Top Playhead LED indicator (FL Studio step light!)
            juce::Rectangle<float> ledRect(static_cast<float>(x + 10), 26.0f,
                                           static_cast<float>(kStepW - 20), 6.0f);
            if (isCurrent) {
                g.setColour(kLedGreen.withAlpha(0.35f));
                g.fillRoundedRectangle(ledRect.expanded(3.0f, 2.0f), 4.0f);
                g.setColour(kLedGreen);
                g.fillRoundedRectangle(ledRect, 3.0f);
            } else {
                g.setColour(juce::Colour::fromRGB(14, 15, 18));
                g.fillRoundedRectangle(ledRect, 3.0f);
                g.setColour(kBorderMetal.withAlpha(0.6f));
                g.drawRoundedRectangle(ledRect, 3.0f, 0.75f);
            }

            // 2. Step keycap button (FL Studio beveled step pad)
            juce::Rectangle<float> btnRect(static_cast<float>(x), 38.0f,
                                           static_cast<float>(kStepW), 66.0f);

            if (assignedSong >= 0 && assignedSong < kNumSongs) {
                const auto col = kSongColors[assignedSong];
                // Glowing dark body tinted with Song color
                juce::ColourGradient grad(col.darker(0.35f), btnRect.getTopLeft(),
                                          col.darker(0.75f), btnRect.getBottomLeft(), false);
                g.setGradientFill(grad);
                g.fillRoundedRectangle(btnRect, 5.0f);

                // Bright FL-style top accent bar inside keycap
                g.setColour(col.brighter(0.15f));
                g.fillRoundedRectangle(btnRect.getX() + 3.0f, btnRect.getY() + 3.0f,
                                       btnRect.getWidth() - 6.0f, 8.0f, 3.0f);

                // Border highlight
                g.setColour(isCurrent ? kLedGreen : (isHovered ? juce::Colours::white : col));
                g.drawRoundedRectangle(btnRect, 5.0f, isCurrent ? 2.2f : 1.2f);

                // Label: "SONG" + big number "1..8"
                g.setColour(juce::Colours::white.withAlpha(0.88f));
                g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
                g.drawText("SONG", btnRect.toNearestInt().withTrimmedTop(15).withHeight(14),
                           juce::Justification::centred);

                g.setColour(juce::Colours::white);
                g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
                g.drawText(juce::String(assignedSong + 1),
                           btnRect.toNearestInt().withTrimmedTop(27).withHeight(30),
                           juce::Justification::centred);
            } else {
                // Empty FL-Studio-style step button (alternating 4-step shading)
                const auto base = altGroup ? kStepEmptyB : kStepEmptyA;
                juce::ColourGradient grad(base.brighter(isHovered ? 0.14f : 0.04f), btnRect.getTopLeft(),
                                          base.darker(0.28f), btnRect.getBottomLeft(), false);
                g.setGradientFill(grad);
                g.fillRoundedRectangle(btnRect, 5.0f);

                g.setColour(isHovered ? kOrangeAccent.withAlpha(0.75f) : kBorderMetal);
                g.drawRoundedRectangle(btnRect, 5.0f, isHovered ? 1.4f : 1.0f);

                // Subtle recessed indicator line
                g.setColour(juce::Colour::fromRGB(22, 24, 28));
                g.fillRoundedRectangle(btnRect.getX() + 10.0f, btnRect.getY() + 8.0f,
                                       btnRect.getWidth() - 20.0f, 4.0f, 2.0f);

                g.setColour(kTextMuted.withAlpha(0.35f));
                g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
                g.drawText("--", btnRect.toNearestInt().withTrimmedTop(24).withHeight(22),
                           juce::Justification::centred);
            }

            // 3. Step number beneath button (1 .. 256)
            g.setColour(isCurrent ? kLedGreen : ((i % 4 == 0) ? kOrangeAccent.withAlpha(0.85f) : kTextMuted.withAlpha(0.70f)));
            g.setFont(juce::Font(juce::FontOptions(10.5f, (i % 4 == 0 || isCurrent) ? juce::Font::bold : juce::Font::plain)));
            g.drawText(juce::String(i + 1), x, 107, kStepW, 16, juce::Justification::centred);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const int hit = hitTestStep(e.x, e.y);
        if (hit != hoveredStep_) {
            hoveredStep_ = hit;
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override {
        if (hoveredStep_ != -1) {
            hoveredStep_ = -1;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const int step = hitTestStep(e.x, e.y);
        if (step < 0) return;

        // Right-click on step -> Popup Menu with SONG 1 .. SONG 8 + Clear Step!
        if (e.mods.isPopupMenu()) {
            showSongPopupMenu(step);
            return;
        }

        // Shift + Left-click -> Immediately erase/clear the step!
        if (e.mods.isShiftDown()) {
            shiftErasing_ = true;
            engine_.setArrangerStep(step, -1);
            repaint();
            if (onStepsChanged_) onStepsChanged_();
            return;
        }

        // Plain Left-click on empty step -> Quick-fill with active brush Song
        // Plain Left-click on filled step while playing -> Jump playback to this step
        shiftErasing_ = false;
        const int currentVal = engine_.getArrangerStep(step);
        if (currentVal < 0) {
            engine_.setArrangerStep(step, activeBrushSong_);
            repaint();
            if (onStepsChanged_) onStepsChanged_();
        } else if (engine_.isArrangerPlaying()) {
            engine_.startArrangerPlayback(step, engine_.isArrangerLoop());
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (!shiftErasing_ || !e.mods.isShiftDown()) return;
        const int step = hitTestStep(e.x, e.y);
        if (step >= 0 && engine_.getArrangerStep(step) >= 0) {
            engine_.setArrangerStep(step, -1);
            repaint();
            if (onStepsChanged_) onStepsChanged_();
        }
    }

    void mouseUp(const juce::MouseEvent&) override {
        shiftErasing_ = false;
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (e.mods.isShiftDown() || e.mods.isPopupMenu()) return;
        const int step = hitTestStep(e.x, e.y);
        if (step >= 0 && engine_.getArrangerStep(step) >= 0) {
            engine_.startArrangerPlayback(step, engine_.isArrangerLoop());
        }
    }

private:
    int hitTestStep(int x, int y) const {
        if (y < 20 || y > 122) return -1;
        for (int i = 0; i < kArrangerSteps; ++i) {
            const int sx = stepIndexToX(i);
            if (x >= sx && x <= sx + kStepW) return i;
            if (sx > x) break;
        }
        return -1;
    }

    void showSongPopupMenu(int stepIdx) {
        juce::PopupMenu menu;
        menu.addSectionHeader("Step " + juce::String(stepIdx + 1) + " - Assign Song");

        const int currentAssigned = engine_.getArrangerStep(stepIdx);
        for (int s = 0; s < kNumSongs; ++s) {
            const auto sum = engine_.getSongSummary(s);
            const juce::String label = "SONG " + juce::String(s + 1) +
                                       "   (" + juce::String(sum.barLength) + " bars | " +
                                       juce::String(sum.bpm, 0) + " BPM | " +
                                       juce::String(sum.eventCount) + " notes)";
            menu.addItem(s + 1, label, true, currentAssigned == s);
        }
        menu.addSeparator();
        menu.addItem(99, "Clear Step  (Shift + Left-Click)", currentAssigned >= 0, false);

        auto safeThis = juce::Component::SafePointer<StepStripComponent>(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                           [safeThis, stepIdx](int result) {
                               if (!safeThis || result == 0) return;
                               if (result >= 1 && result <= kNumSongs) {
                                   const int songIdx = result - 1;
                                   safeThis->activeBrushSong_ = songIdx;
                                   safeThis->engine_.setArrangerStep(stepIdx, songIdx);
                                   safeThis->repaint();
                                   if (safeThis->onStepsChanged_) safeThis->onStepsChanged_();
                               } else if (result == 99) {
                                   safeThis->engine_.setArrangerStep(stepIdx, -1);
                                   safeThis->repaint();
                                   if (safeThis->onStepsChanged_) safeThis->onStepsChanged_();
                               }
                           });
    }

    SamplerEngine&        engine_;
    int&                  activeBrushSong_;
    std::function<void()> onStepsChanged_;
    int                   hoveredStep_  = -1;
    bool                  playing_      = false;
    int                   activeStep_   = -1;
    bool                  shiftErasing_ = false;
};

// ============================================================================
// SongArrangerComponent (Header + Controls + 256-Step Single-Row Viewport)
// ============================================================================
SongArrangerComponent::SongArrangerComponent(SamplerEngine& engine,
                                             std::function<void()> onOpenExportDialog)
    : engine_(engine), onOpenExportDialog_(std::move(onOpenExportDialog)) {
    setSize(1080, 290);
    setWantsKeyboardFocus(true);

    // Ensure Loop is ON by default so the arranged song plays continuously while open!
    engine_.setArrangerLoop(true);

    // Transport & Action Buttons
    btnPlayStop_.onClick = [this] {
        if (engine_.isArrangerPlaying() || engine_.getSnapshot().leds.songPlay) {
            engine_.stopArrangerPlayback();
        } else {
            if (engine_.getArrangerUsedCount() == 0) {
                engine_.showNotice("EnPtY ", "Song Arranger is empty! Right-click any step to add SONG 1-8.", 2.2);
            } else {
                engine_.startArrangerPlayback(0, engine_.isArrangerLoop());
            }
        }
        updateTransportUi();
    };
    addAndMakeVisible(btnPlayStop_);

    btnLoop_.onClick = [this] {
        const bool next = !engine_.isArrangerLoop();
        engine_.setArrangerLoop(next);
        updateTransportUi();
    };
    addAndMakeVisible(btnLoop_);

    btnFollow_.onClick = [this] {
        autoFollow_ = !autoFollow_;
        updateTransportUi();
    };
    addAndMakeVisible(btnFollow_);

    btnClearAll_.setColour(juce::TextButton::buttonColourId, juce::Colour::fromRGB(58, 28, 34));
    btnClearAll_.setColour(juce::TextButton::textColourOffId, kTextLight);
    btnClearAll_.onClick = [this] {
        engine_.clearArranger();
        if (stepStrip_) stepStrip_->repaint();
        updateTransportUi();
        repaint();
    };
    addAndMakeVisible(btnClearAll_);

    btnExport_.setColour(juce::TextButton::buttonColourId, kOrangeAccent);
    btnExport_.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
    btnExport_.onClick = [this] {
        if (onOpenExportDialog_) onOpenExportDialog_();
    };
    addAndMakeVisible(btnExport_);

    // 8 Quick Page Jump Buttons (1-32 .. 225-256)
    for (int p = 0; p < 8; ++p) {
        const int s1 = p * 32 + 1;
        const int s2 = (p + 1) * 32;
        pageButtons_[static_cast<size_t>(p)].setButtonText(juce::String(s1) + "-" + juce::String(s2));
        pageButtons_[static_cast<size_t>(p)].setColour(juce::TextButton::buttonColourId, kBgControl);
        pageButtons_[static_cast<size_t>(p)].setColour(juce::TextButton::textColourOffId, kTextLight);
        pageButtons_[static_cast<size_t>(p)].onClick = [this, p] { jumpToPage(p); };
        addAndMakeVisible(pageButtons_[static_cast<size_t>(p)]);
    }

    // Horizontal Single-Row 256-Step Viewport
    stepStrip_ = std::make_unique<StepStripComponent>(
        engine_, activeBrushSong_,
        [this] {
            cachedReadout_.clear();
            updateTransportUi();
            repaint(0, 0, getWidth(), 72);
        });
    viewport_.setViewedComponent(stepStrip_.get(), false);
    viewport_.setScrollBarsShown(false, true, false, true);
    viewport_.setScrollBarThickness(14);
    addAndMakeVisible(viewport_);

    updateTransportUi();
    startTimerHz(30);
}

SongArrangerComponent::~SongArrangerComponent() {
    stopTimer();
}

void SongArrangerComponent::jumpToPage(int pageIdx0to7) {
    const int stepIdx = std::clamp(pageIdx0to7, 0, 7) * 32;
    viewport_.setViewPosition(std::max(0, stepIndexToX(stepIdx) - 10), 0);
}

void SongArrangerComponent::ensureStepVisible(int stepIdx) {
    if (stepIdx < 0 || stepIdx >= kArrangerSteps) return;
    const int sx = stepIndexToX(stepIdx);
    const int viewX = viewport_.getViewPositionX();
    const int viewW = viewport_.getViewWidth();
    if (sx < viewX + 20 || sx + kStepW > viewX + viewW - 20) {
        viewport_.setViewPosition(std::max(0, sx - viewW / 3), 0);
    }
}

void SongArrangerComponent::updateTransportUi() {
    const auto snap = engine_.getSnapshot();
    const bool playing = snap.arrangerPlaying;
    const bool loopOn  = engine_.isArrangerLoop();

    if (!uiInitialized_ || playing != cachedPlayingUi_) {
        cachedPlayingUi_ = playing;
        btnPlayStop_.setButtonText(playing ? "STOP" : "PLAY");
        btnPlayStop_.setColour(juce::TextButton::buttonColourId,
                               playing ? kLedRed : juce::Colour::fromRGB(44, 150, 70));
        btnPlayStop_.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    }

    if (!uiInitialized_ || loopOn != cachedLoopUi_) {
        cachedLoopUi_ = loopOn;
        btnLoop_.setButtonText(loopOn ? "LOOP: ON" : "LOOP: OFF");
        btnLoop_.setColour(juce::TextButton::buttonColourId, loopOn ? kOrangeAccent : kBgControl);
        btnLoop_.setColour(juce::TextButton::textColourOffId, loopOn ? juce::Colours::black : kTextLight);
    }

    if (!uiInitialized_ || autoFollow_ != cachedFollowUi_) {
        cachedFollowUi_ = autoFollow_;
        btnFollow_.setColour(juce::TextButton::buttonColourId,
                             autoFollow_ ? juce::Colour::fromRGB(52, 76, 62) : kBgControl);
        btnFollow_.setColour(juce::TextButton::textColourOffId, autoFollow_ ? kLedGreen : kTextMuted);
    }

    uiInitialized_ = true;
}

bool SongArrangerComponent::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::spaceKey) {
        btnPlayStop_.triggerClick();
        return true;
    }
    return false;
}

void SongArrangerComponent::timerCallback() {
    const auto snap = engine_.getSnapshot();
    isPlaying_   = snap.arrangerPlaying;
    currentStep_ = snap.arrangerCurrentStep;
    currentSong_ = snap.currentSong;
    currentBar_  = snap.currentMeasure;
    currentBeat_ = snap.currentBeat;
    currentBpm_  = snap.bpm;

    if (stepStrip_) {
        stepStrip_->setPlaybackState(isPlaying_, currentStep_);
    }
    if (isPlaying_ && currentStep_ != lastPlayingStep_) {
        lastPlayingStep_ = currentStep_;
        if (autoFollow_) ensureStepVisible(currentStep_);
    } else if (!isPlaying_) {
        lastPlayingStep_ = -1;
    }

    updateTransportUi();

    // Build exact readout string safely (no printf %s / wchar_t mismatch!) and repaint ONLY if text changed!
    const int usedSteps = engine_.getArrangerUsedCount();
    const double totalDur = engine_.getArrangerDurationSeconds();
    juce::String nextReadout;
    if (isPlaying_ && currentStep_ >= 0) {
        nextReadout = "STEP " + juce::String(currentStep_ + 1).paddedLeft('0', 3) +
                      "  |  SONG " + juce::String(currentSong_ + 1) +
                      "  |  BAR " + juce::String(std::max(1, currentBar_)) + "." + juce::String(std::max(1, currentBeat_)) +
                      "  |  " + juce::String(std::round(currentBpm_), 0) + " BPM" +
                      "  |  " + formatDuration(totalDur);
    } else {
        nextReadout = "READY  |  " + juce::String(usedSteps) + " / 256 STEPS" +
                      "  |  LEN " + formatDuration(totalDur) +
                      "  |  BRUSH: SONG " + juce::String(activeBrushSong_ + 1);
    }

    if (nextReadout != cachedReadout_) {
        cachedReadout_ = nextReadout;
        repaint(14, 32, 425, 30);
    }
}

void SongArrangerComponent::paint(juce::Graphics& g) {
    g.fillAll(kBgChassis);

    // Top Header Bar (height 68)
    auto topBar = getLocalBounds().removeFromTop(68);
    g.setColour(juce::Colour::fromRGB(22, 24, 29));
    g.fillRect(topBar);
    g.setColour(kOrangeAccent);
    g.fillRect(topBar.removeFromBottom(2));

    // Title + 7-segment style status box
    g.setColour(kOrangeAccent);
    g.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
    g.drawText("KUTIJA K-77  //  SONG ARRANGER (256 STEPS)", 16, 8, 420, 22, juce::Justification::centredLeft);

    // Recessed Crimson/Green LED Status Readout
    juce::Rectangle<int> ledBox(16, 34, 415, 26);
    g.setColour(juce::Colour::fromRGB(10, 11, 13));
    g.fillRoundedRectangle(ledBox.toFloat(), 4.0f);
    g.setColour(kBorderMetal);
    g.drawRoundedRectangle(ledBox.toFloat(), 4.0f, 1.0f);

    juce::String readout = cachedReadout_;
    if (readout.isEmpty()) {
        const int usedSteps = engine_.getArrangerUsedCount();
        const double totalDur = engine_.getArrangerDurationSeconds();
        readout = "READY  |  " + juce::String(usedSteps) + " / 256 STEPS" +
                  "  |  LEN " + formatDuration(totalDur) +
                  "  |  BRUSH: SONG " + juce::String(activeBrushSong_ + 1);
    }
    g.setColour((isPlaying_ && currentStep_ >= 0) ? kLedGreen : kLedRed);
    g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    g.drawText(readout, ledBox.reduced(8, 0), juce::Justification::centredLeft);

    // Subtle divider above step strip
    g.setColour(kBgPanel);
    g.fillRect(0, 68, getWidth(), 34);
    g.setColour(kBorderMetal.withAlpha(0.6f));
    g.drawHorizontalLine(101, 0.0f, static_cast<float>(getWidth()));

    g.setColour(kTextMuted);
    g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    g.drawText("STEPS:", 16, 75, 56, 20, juce::Justification::centredLeft);

    // Bottom Legend / Instruction Footer
    auto footer = getLocalBounds().removeFromBottom(30);
    g.setColour(juce::Colour::fromRGB(20, 22, 26));
    g.fillRect(footer);
    g.setColour(kBorderMetal.withAlpha(0.7f));
    g.drawHorizontalLine(footer.getY(), 0.0f, static_cast<float>(getWidth()));

    g.setColour(kTextMuted);
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    g.drawText("Right-Click Step = Select SONG 1-8   |   Shift + Left-Click (or Drag) = Erase Step   |   Left-Click Empty = Quick Fill   |   Space = Play/Stop   |   Loops while window is open",
               footer.reduced(14, 0), juce::Justification::centredLeft);
}

void SongArrangerComponent::resized() {
    const int w = getWidth();

    // Right side of Header Bar (controls)
    int rx = w - 16;
    btnExport_.setBounds(rx - 156, 18, 156, 34);
    rx -= 166;
    btnClearAll_.setBounds(rx - 82, 18, 82, 34);
    rx -= 92;
    btnFollow_.setBounds(rx - 74, 18, 74, 34);
    rx -= 82;
    btnLoop_.setBounds(rx - 86, 18, 86, 34);
    rx -= 94;
    btnPlayStop_.setBounds(rx - 90, 18, 90, 34);

    // Quick page-jump buttons row (y = 72..98)
    int px = 72;
    const int btnW = 74;
    for (int p = 0; p < 8; ++p) {
        pageButtons_[static_cast<size_t>(p)].setBounds(px, 73, btnW, 24);
        px += btnW + 6;
    }

    // Horizontal single-row 256-step viewport
    viewport_.setBounds(8, 106, w - 16, getHeight() - 140);
}

// ============================================================================
// Floating DocumentWindow wrapper
// ============================================================================
SongArrangerWindow::SongArrangerWindow(SamplerEngine& engine,
                                       std::function<void()> onOpenExportDialog,
                                       std::function<void()> onWindowClosed)
    : juce::DocumentWindow("Kutija K-77 - Playlist Song Arranger (256 Steps)",
                           kBgChassis,
                           juce::DocumentWindow::minimiseButton | juce::DocumentWindow::closeButton),
      onWindowClosed_(std::move(onWindowClosed)) {
    setUsingNativeTitleBar(true);
    auto appIcon = juce::ImageCache::getFromMemory(
        KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);
    if (appIcon.isValid()) {
        setIcon(appIcon);
    }
    setContentOwned(new SongArrangerComponent(engine, std::move(onOpenExportDialog)), true);
    setResizable(true, true);
    setResizeLimits(820, 278, 2400, 340);
    centreWithSize(1100, 290);
    setVisible(true);
}

void SongArrangerWindow::closeButtonPressed() {
    if (onWindowClosed_) {
        onWindowClosed_();
    }
}

} // namespace k77
