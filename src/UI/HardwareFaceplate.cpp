#include "HardwareFaceplate.h"
#include "KutijaAssets.h"
#include <algorithm>
#include <cmath>

namespace k77 {

namespace {
constexpr float kDegToRad = 0.01745329251994329577f;
}

HardwareFaceplate::HardwareFaceplate(SamplerEngine& engine) : engine_(engine) {
    setWantsKeyboardFocus(true);
    loadAssetsAndLayout();
    snap_ = engine_.getSnapshot();
    startTimerHz(45);
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<HardwareFaceplate>(this)] {
        if (safe != nullptr) safe->grabKeyboardFocus();
    });
}

void HardwareFaceplate::loadAssetsAndLayout() {
    baseImg_ = juce::ImageCache::getFromMemory(
        KutijaAssets::faceplate_base_png, KutijaAssets::faceplate_base_pngSize);
    selectorKnobImg_ = juce::ImageCache::getFromMemory(
        KutijaAssets::knob_selector_png, KutijaAssets::knob_selector_pngSize);
    potKnobImg_ = juce::ImageCache::getFromMemory(
        KutijaAssets::knob_pot_png, KutijaAssets::knob_pot_pngSize);
    appBadgeImg_ = juce::ImageCache::getFromMemory(
        KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);

    const juce::String jsonText = juce::String::fromUTF8(
        KutijaAssets::layout_json, KutijaAssets::layout_jsonSize);
    auto root = juce::JSON::parse(jsonText);
    if (!root.isObject()) return;

    aspect_ = static_cast<float>(root.getProperty("aspect", 1.45));

    if (auto* lw = root.getProperty("led_window", {}).getDynamicObject()) {
        ledWindowNorm_ = {
            static_cast<float>(lw->getProperty("x")),
            static_cast<float>(lw->getProperty("y")),
            static_cast<float>(lw->getProperty("w")),
            static_cast<float>(lw->getProperty("h"))
        };
    }

    if (auto* ew = root.getProperty("edit1_wheel", {}).getDynamicObject()) {
        edit1Norm_ = {
            ew->getProperty("id").toString().toStdString(),
            static_cast<float>(ew->getProperty("cx")),
            static_cast<float>(ew->getProperty("cy")),
            static_cast<float>(ew->getProperty("w")),
            static_cast<float>(ew->getProperty("h")),
            0.0f
        };
    }

    if (auto* arr = root.getProperty("knobs", {}).getArray()) {
        for (const auto& item : *arr) {
            if (auto* o = item.getDynamicObject()) {
                KnobDef k;
                k.id         = o->getProperty("id").toString().toStdString();
                k.cx         = static_cast<float>(o->getProperty("cx"));
                k.cy         = static_cast<float>(o->getProperty("cy"));
                k.rx         = static_cast<float>(o->getProperty("r_x"));
                k.ry         = static_cast<float>(o->getProperty("r_y"));
                k.capRx      = static_cast<float>(o->getProperty("cap_r_x"));
                k.capRy      = static_cast<float>(o->getProperty("cap_r_y"));
                k.isSelector = (o->getProperty("style").toString() == "selector");
                knobs_.push_back(k);
            }
        }
    }

    if (auto* arr = root.getProperty("buttons", {}).getArray()) {
        for (const auto& item : *arr) {
            if (auto* o = item.getDynamicObject()) {
                buttons_.push_back({
                    o->getProperty("id").toString().toStdString(),
                    static_cast<float>(o->getProperty("cx")),
                    static_cast<float>(o->getProperty("cy")),
                    static_cast<float>(o->getProperty("w")),
                    static_cast<float>(o->getProperty("h")),
                    0.0f
                });
            }
        }
    }

    if (auto* arr = root.getProperty("pads", {}).getArray()) {
        for (const auto& item : *arr) {
            if (auto* o = item.getDynamicObject()) {
                pads_.push_back({
                    o->getProperty("id").toString().toStdString(),
                    static_cast<float>(o->getProperty("cx")),
                    static_cast<float>(o->getProperty("cy")),
                    static_cast<float>(o->getProperty("w")),
                    static_cast<float>(o->getProperty("h")),
                    static_cast<float>(o->getProperty("angle_deg"))
                });
            }
        }
    }

    if (auto* arr = root.getProperty("leds", {}).getArray()) {
        for (const auto& item : *arr) {
            if (auto* o = item.getDynamicObject()) {
                leds_.push_back({
                    o->getProperty("id").toString().toStdString(),
                    static_cast<float>(o->getProperty("cx")),
                    static_cast<float>(o->getProperty("cy")),
                    o->getProperty("color").toString().toStdString()
                });
            }
        }
    }

    if (auto* arr = root.getProperty("effects", {}).getArray()) {
        for (const auto& item : *arr) {
            if (auto* o = item.getDynamicObject()) {
                const int idx = static_cast<int>(o->getProperty("index"));
                if (idx >= 0 && idx < kNumEffectsPerBank) {
                    effectAngles_[static_cast<size_t>(idx)] = static_cast<float>(o->getProperty("angle_deg"));
                }
            }
        }
    }
}

void HardwareFaceplate::timerCallback() {
    snap_ = engine_.getSnapshot();
    repaint();
}

juce::Rectangle<float> HardwareFaceplate::getFaceplateRect() const {
    const float w = static_cast<float>(getWidth());
    const float h = static_cast<float>(getHeight());
    if (w <= 0.0f || h <= 0.0f) return {};

    float targetW = w;
    float targetH = w / aspect_;
    if (targetH > h) {
        targetH = h;
        targetW = h * aspect_;
    }
    return {(w - targetW) * 0.5f, (h - targetH) * 0.5f, targetW, targetH};
}

juce::Point<float> HardwareFaceplate::toNorm(juce::Point<float> px) const {
    const auto fp = getFaceplateRect();
    if (fp.isEmpty()) return {-1.0f, -1.0f};
    return {(px.x - fp.getX()) / fp.getWidth(), (px.y - fp.getY()) / fp.getHeight()};
}

int HardwareFaceplate::hitTestPad(juce::Point<float> normPt) const {
    for (int i = 0; i < static_cast<int>(pads_.size()); ++i) {
        const auto& p = pads_[static_cast<size_t>(i)];
        // Transform into pad-local coordinates accounting for aspect & pad rotation
        const float dx = (normPt.x - p.cx) * aspect_;
        const float dy = (normPt.y - p.cy);
        const float rad = p.angleDeg * kDegToRad;
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        // Blender positive angle rotates CCW in Y-up, which is CW in screen Y-down => invert sign
        const float lx =  dx * c - dy * s;
        const float ly =  dx * s + dy * c;
        if (std::abs(lx) <= (p.w * aspect_ * 0.52f) && std::abs(ly) <= (p.h * 0.52f)) {
            return i;
        }
    }
    return -1;
}

std::string HardwareFaceplate::hitTestButton(juce::Point<float> normPt) const {
    for (const auto& b : buttons_) {
        if (std::abs(normPt.x - b.cx) <= b.w * 0.56f && std::abs(normPt.y - b.cy) <= b.h * 0.62f) {
            return b.id;
        }
    }
    return {};
}

std::string HardwareFaceplate::hitTestKnob(juce::Point<float> normPt) const {
    for (const auto& k : knobs_) {
        const float dx = (normPt.x - k.cx) / (k.rx * 1.15f);
        const float dy = (normPt.y - k.cy) / (k.ry * 1.15f);
        if (dx * dx + dy * dy <= 1.0f) return k.id;
    }
    return {};
}

bool HardwareFaceplate::hitTestEdit1(juce::Point<float> normPt) const {
    return std::abs(normPt.x - edit1Norm_.cx) <= edit1Norm_.w * 0.65f &&
           std::abs(normPt.y - edit1Norm_.cy) <= edit1Norm_.h * 0.56f;
}

void HardwareFaceplate::drawRotatedKnob(juce::Graphics& g,
                                        const juce::Image& sprite,
                                        juce::Rectangle<float> fp,
                                        const KnobDef& k,
                                        float mathAngleDeg) {
    if (!sprite.isValid()) return;
    // Sprite points straight UP (mathAngle = 90 deg).
    // Screen rotation clockwise = (90 - mathAngleDeg) degrees!
    const float rotRad = (90.0f - mathAngleDeg) * kDegToRad;
    const float cx = fp.getX() + k.cx * fp.getWidth();
    const float cy = fp.getY() + k.cy * fp.getHeight();
    // Matches Blender camera ortho_scale = cap_r * 2.55
    const float diaPx = (k.capRx * 2.55f) * fp.getWidth();
    const float scale = diaPx / static_cast<float>(sprite.getWidth());

    auto xform = juce::AffineTransform::translation(-sprite.getWidth() * 0.5f, -sprite.getHeight() * 0.5f)
                     .scaled(scale)
                     .rotated(rotRad)
                     .translated(cx, cy);
    g.drawImageTransformed(sprite, xform, false);
}

void HardwareFaceplate::drawLedGlow(juce::Graphics& g, juce::Point<float> center, float radius,
                                    const std::string& colorName, bool lit) {
    if (!lit) return;
    juce::Colour core, halo;
    if (colorName == "green") {
        core = juce::Colour::fromRGB(160, 255, 140);
        halo = juce::Colour::fromRGBA(40, 255, 50, 210);
    } else if (colorName == "amber") {
        core = juce::Colour::fromRGB(255, 215, 110);
        halo = juce::Colour::fromRGBA(255, 120, 20, 220);
    } else {
        core = juce::Colour::fromRGB(255, 195, 205);
        halo = juce::Colour::fromRGBA(255, 24, 58, 225);
    }

    juce::ColourGradient grad(halo, center.x, center.y,
                              halo.withAlpha(0.0f), center.x + radius * 3.0f, center.y, true);
    g.setGradientFill(grad);
    g.fillEllipse(center.x - radius * 3.0f, center.y - radius * 3.0f, radius * 6.0f, radius * 6.0f);

    g.setColour(core);
    g.fillEllipse(center.x - radius * 0.9f, center.y - radius * 0.9f, radius * 1.8f, radius * 1.8f);
}

void HardwareFaceplate::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour::fromRGB(16, 17, 19));

    const auto fp = getFaceplateRect();
    if (fp.isEmpty()) return;

    // 1. Photorealistic 90-degree Blender 3D Faceplate Base
    if (baseImg_.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(baseImg_, fp);
    }

    // 1b. Kutija K-77 Signature Navy-Blue K Emblem right beside the embossed KUTIJA K-77 logo
    if (appBadgeImg_.isValid()) {
        const float diam = fp.getHeight() * 0.078f;
        const float cx   = fp.getX() + fp.getWidth()  * 0.305f;
        const float cy   = fp.getY() + fp.getHeight() * 0.143f;
        const juce::Rectangle<float> badgeRect(cx - diam * 0.5f, cy - diam * 0.5f, diam, diam);
        // Subtle recessed dark bezel shadow for realistic hardware look
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(badgeRect.expanded(1.5f).translated(0.0f, 1.5f));
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(appBadgeImg_, badgeRect);
    }

    // 2. Live 6-Digit Crimson 7-Segment LED Display
    const juce::Rectangle<float> ledRect(
        fp.getX() + ledWindowNorm_.getX() * fp.getWidth(),
        fp.getY() + ledWindowNorm_.getY() * fp.getHeight(),
        ledWindowNorm_.getWidth() * fp.getWidth(),
        ledWindowNorm_.getHeight() * fp.getHeight()
    );
    SevenSegDisplay::draw(g, ledRect, snap_.display6);

    // 3. Rotating 3D Blender Knobs (EFFECT, EDIT 2, OUTPUT, INPUT)
    for (const auto& k : knobs_) {
        if (k.id == "effect_selector") {
            const float ang = effectAngles_[static_cast<size_t>(std::clamp(snap_.effectDialIndex, 0, kNumEffectsPerBank - 1))];
            drawRotatedKnob(g, selectorKnobImg_, fp, k, ang);
        } else {
            float normVal = 0.5f;
            if (k.id == "edit2")  normVal = snap_.edit2Value;
            if (k.id == "output") normVal = snap_.outputLevel;
            if (k.id == "input")  normVal = snap_.inputGain;
            // Standard 270-degree potentiometer sweep: 225 deg (7:30) -> -45 deg (4:30)
            const float ang = 225.0f - normVal * 270.0f;
            drawRotatedKnob(g, potKnobImg_, fp, k, ang);
        }
    }

    // 4. EDIT 1 Vertical Thumbwheel Position Indicator (subtle orange-lit groove sheen + position bar)
    {
        const float wx = fp.getX() + (edit1Norm_.cx - edit1Norm_.w * 0.36f) * fp.getWidth();
        const float wy = fp.getY() + (edit1Norm_.cy - edit1Norm_.h * 0.44f) * fp.getHeight();
        const float ww = edit1Norm_.w * 0.72f * fp.getWidth();
        const float wh = edit1Norm_.h * 0.88f * fp.getHeight();
        const float markerY = wy + (1.0f - snap_.edit1Value) * (wh - 5.0f);
        g.setColour(juce::Colour::fromRGBA(246, 130, 32, 185));
        g.fillRoundedRectangle(wx + ww * 0.12f, markerY, ww * 0.76f, 4.0f, 1.8f);
    }

    // 5. All 12 Panel Indicator LEDs
    const bool blinkPhase = ((juce::Time::getMillisecondCounter() / 200) % 2) == 0;
    auto isLedLit = [&](const std::string& id) -> bool {
        if (id == "led_effect_a")   return snap_.leds.effectA;
        if (id == "led_effect_b")   return snap_.leds.effectB;
        if (id == "led_effect_on")  return snap_.leds.effectOn;
        if (id == "led_pad_enable") return snap_.leds.padEnable;
        if (id == "led_song_rec")   return snap_.leds.songRec || (snap_.leds.songRecArmed && blinkPhase);
        if (id == "led_song_play")  return snap_.leds.songPlay;
        if (id == "led_playlist")   return snap_.leds.playlist;
        if (id == "led_auto_sync")  return snap_.leds.autoSync;
        if (id == "led_peak")       return snap_.leds.peak;
        if (id == "led_bank_1")     return snap_.leds.bank[0];
        if (id == "led_bank_2")     return snap_.leds.bank[1];
        if (id == "led_bank_3")     return snap_.leds.bank[2];
        return false;
    };

    const float ledR = fp.getWidth() * 0.0050f;
    for (const auto& led : leds_) {
        const juce::Point<float> pt(fp.getX() + led.cx * fp.getWidth(),
                                    fp.getY() + led.cy * fp.getHeight());
        drawLedGlow(g, pt, ledR, led.color, isLedLit(led.id));
    }

    // 6. Per-Pad Small Green Hardware LEDs (above each PAD) & Active / Pressed / Drag-Hover Highlights
    const float padLedR = fp.getWidth() * 0.0040f;
    for (int i = 0; i < static_cast<int>(pads_.size()); ++i) {
        const auto& p = pads_[static_cast<size_t>(i)];
        bool playing = false;
        bool selected = false;
        bool hasTopGreenLed = false;
        bool topGreenLedLit = false;

        if (p.id.rfind("pad_", 0) == 0) {
            const int padNum0 = std::stoi(p.id.substr(4)) - 1;
            if (snap_.mode == OperatingMode::Playlist) {
                // In Playlist Mode, Pads 1..8 map directly to Songs 1..8!
                selected       = (snap_.currentSong == padNum0);
                playing        = (snap_.leds.songPlay && snap_.currentSong == padNum0);
                hasTopGreenLed = true;
                topGreenLedLit = selected;
            } else {
                playing        = snap_.leds.padActive[padNum0];
                selected       = ((snap_.selectedPad % 8) == padNum0);
                hasTopGreenLed = true;
                topGreenLedLit = selected;
            }
        } else if (p.id == "source") {
            playing        = snap_.leds.sourceActive;
            hasTopGreenLed = true;
            topGreenLedLit = playing;
        } else if (p.id == "loop_mark") {
            playing = snap_.leds.loopMark;
        }
        const bool pressed = (activePadIdx_ == i);
        const bool dropHover = (dragHoverPadIdx_ == i);

        const float px = fp.getX() + p.cx * fp.getWidth();
        const float py = fp.getY() + p.cy * fp.getHeight();
        const float pw = p.w * fp.getWidth();
        const float ph = p.h * fp.getHeight();

        // Small green hardware LED centered directly above the pad (follows pad angle)
        if (hasTopGreenLed) {
            const float upDist = ph * 0.5f + fp.getHeight() * 0.0155f;
            const float rotRad = -p.angleDeg * kDegToRad;
            // Local (0, -upDist) rotated by rotRad around (px, py)
            const juce::Point<float> ledPt(
                px + upDist * std::sin(rotRad),
                py - upDist * std::cos(rotRad)
            );

            // Recessed dark metal/ABS LED bezel ring
            const float bezelR = padLedR * 1.45f;
            g.setColour(juce::Colour::fromRGB(10, 11, 13));
            g.fillEllipse(ledPt.x - bezelR, ledPt.y - bezelR, bezelR * 2.0f, bezelR * 2.0f);
            g.setColour(juce::Colour::fromRGBA(255, 255, 255, 28));
            g.drawEllipse(ledPt.x - bezelR, ledPt.y - bezelR, bezelR * 2.0f, bezelR * 2.0f, 0.8f);

            // Unlit dark-green translucent LED dome
            g.setColour(juce::Colour::fromRGB(16, 44, 20));
            g.fillEllipse(ledPt.x - padLedR, ledPt.y - padLedR, padLedR * 2.0f, padLedR * 2.0f);
            g.setColour(juce::Colour::fromRGBA(140, 210, 150, 65));
            g.fillEllipse(ledPt.x - padLedR * 0.45f, ledPt.y - padLedR * 0.55f, padLedR * 0.55f, padLedR * 0.45f);

            // Bright green glow when this PAD (or Song in Playlist mode) is selected
            if (topGreenLedLit) {
                drawLedGlow(g, ledPt, padLedR, "green", true);
            }
        }

        bool padLatchedCheck = false;
        if (p.id.rfind("pad_", 0) == 0) {
            padLatchedCheck = latchedPads_[static_cast<size_t>(std::stoi(p.id.substr(4)) - 1)];
        } else if (p.id == "source") {
            padLatchedCheck = latchedSource_;
        } else if (p.id == "loop_mark") {
            padLatchedCheck = latchedLoopMark_;
        }

        if (playing || pressed || dropHover || selected || padLatchedCheck) {
            juce::Graphics::ScopedSaveState ss(g);
            g.addTransform(juce::AffineTransform::rotation(-p.angleDeg * kDegToRad, px, py));
            juce::Rectangle<float> r(px - pw * 0.5f, py - ph * 0.5f, pw, ph);

            const bool padLatched = padLatchedCheck;

            if (dropHover) {
                g.setColour(juce::Colour::fromRGBA(246, 130, 32, 90));
                g.fillRoundedRectangle(r, 9.0f);
                g.setColour(juce::Colour::fromRGB(255, 165, 60));
                g.drawRoundedRectangle(r, 9.0f, 2.4f);
            } else if (padLatched) {
                g.setColour(juce::Colour::fromRGBA(0, 225, 255, 58));
                g.fillRoundedRectangle(r, 8.0f);
                g.setColour(juce::Colour::fromRGB(80, 238, 255));
                g.drawRoundedRectangle(r.reduced(0.8f), 8.0f, 2.2f);
                g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                g.setColour(juce::Colour::fromRGB(160, 250, 255));
                g.drawText("HOLD", r.withTrimmedTop(2.0f).withHeight(12.0f), juce::Justification::centredTop, false);
            } else if (pressed || playing) {
                g.setColour(juce::Colour::fromRGBA(255, 95, 36, pressed ? 68 : 42));
                g.fillRoundedRectangle(r, 8.0f);
                g.setColour(juce::Colour::fromRGBA(255, 130, 48, 190));
                g.drawRoundedRectangle(r.reduced(1.0f), 8.0f, 1.8f);
            } else if (selected) {
                g.setColour(juce::Colour::fromRGBA(70, 235, 95, 70));
                g.drawRoundedRectangle(r.reduced(1.0f), 8.0f, 1.1f);
            }
        }
    }

    // 7. Small Red Hardware LED directly above RECORD (blinks in Standby, solid red while Recording)
    {
        const float recLedR = fp.getWidth() * 0.0046f;
        const juce::Point<float> recLedPt(fp.getX() + 0.790f * fp.getWidth(),
                                          fp.getY() + 0.351f * fp.getHeight());
        const float bezelR = recLedR * 1.45f;
        g.setColour(juce::Colour::fromRGB(10, 11, 13));
        g.fillEllipse(recLedPt.x - bezelR, recLedPt.y - bezelR, bezelR * 2.0f, bezelR * 2.0f);
        g.setColour(juce::Colour::fromRGBA(255, 255, 255, 30));
        g.drawEllipse(recLedPt.x - bezelR, recLedPt.y - bezelR, bezelR * 2.0f, bezelR * 2.0f, 0.8f);

        // Unlit dark-red translucent LED dome
        g.setColour(juce::Colour::fromRGB(52, 12, 16));
        g.fillEllipse(recLedPt.x - recLedR, recLedPt.y - recLedR, recLedR * 2.0f, recLedR * 2.0f);
        g.setColour(juce::Colour::fromRGBA(215, 140, 145, 60));
        g.fillEllipse(recLedPt.x - recLedR * 0.45f, recLedPt.y - recLedR * 0.55f, recLedR * 0.55f, recLedR * 0.45f);

        // Blink (~2.5 Hz) during Standby / Auto-Rec Armed; Solid bright red while Recording
        const bool blinkPhase = ((juce::Time::getMillisecondCounter() / 200) % 2) == 0;
        const bool recLit = snap_.leds.recordActive || (snap_.leds.recordStandby && blinkPhase);
        if (recLit) {
            drawLedGlow(g, recLedPt, recLedR, "red", true);
        }
    }

    // 8. Active highlight rings for toggleable & right-click HELD (latched) buttons
    const bool blinkOn = ((juce::Time::getMillisecondCounter() / 200) % 2) == 0;
    for (const auto& b : buttons_) {
        bool litBtn = false;
        if (b.id == "record")      litBtn = snap_.leds.recordActive || (snap_.leds.recordStandby && blinkOn);
        if (b.id == "resample")    litBtn = snap_.leds.resampleLed;
        if (b.id == "pad_assign")  litBtn = snap_.leds.padAssignLed;
        if (b.id == "sample_play") litBtn = snap_.leds.samplePlayLed;
        if (b.id == "func_pad")    litBtn = snap_.leds.padFuncLed;
        if (b.id == "func_song")   litBtn = snap_.leds.songFuncLed;
        if (b.id == "effect_sync") litBtn = snap_.leds.effectSync;
        const bool held    = (!activeControlId_.empty() && activeControlId_ == b.id);
        const bool latched = isButtonLatched(b.id);
        if (litBtn || held || latched) {
            const float bx = fp.getX() + (b.cx - b.w * 0.5f) * fp.getWidth();
            const float by = fp.getY() + (b.cy - b.h * 0.5f) * fp.getHeight();
            const float bw = b.w * fp.getWidth();
            const float bh = b.h * fp.getHeight();
            if (latched) {
                g.setColour(juce::Colour::fromRGBA(0, 225, 255, 76));
                g.fillRoundedRectangle(bx, by, bw, bh, bh * 0.42f);
                g.setColour(juce::Colour::fromRGB(90, 240, 255));
                g.drawRoundedRectangle(bx, by, bw, bh, bh * 0.42f, 2.1f);

                // Crisp mini "HOLD" badge directly on the latched button
                const float pillW = std::max(30.0f, bw * 0.72f);
                const float pillH = 11.5f;
                const juce::Rectangle<float> pill(bx + (bw - pillW) * 0.5f, by - pillH - 1.5f, pillW, pillH);
                g.setColour(juce::Colour::fromRGBA(8, 22, 28, 220));
                g.fillRoundedRectangle(pill, 4.0f);
                g.setColour(juce::Colour::fromRGB(80, 238, 255));
                g.drawRoundedRectangle(pill, 4.0f, 1.0f);
                g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
                g.drawText("HOLD", pill, juce::Justification::centred, false);
            } else {
                g.setColour(held ? juce::Colour::fromRGBA(255, 255, 255, 52)
                                 : juce::Colour::fromRGBA(255, 110, 32, 75));
                g.fillRoundedRectangle(bx, by, bw, bh, bh * 0.42f);
                g.setColour(juce::Colour::fromRGBA(255, 145, 55, 210));
                g.drawRoundedRectangle(bx, by, bw, bh, bh * 0.42f, 1.6f);
            }
        }
    }
}

void HardwareFaceplate::resized() {}

bool HardwareFaceplate::isButtonLatched(const std::string& id) const {
    return std::find(latchedButtons_.begin(), latchedButtons_.end(), id) != latchedButtons_.end();
}

void HardwareFaceplate::releaseAllLatched() {
    auto btns = latchedButtons_;
    latchedButtons_.clear();
    for (const auto& id : btns) {
        engine_.releaseButton(id);
    }
    for (int i = 0; i < 8; ++i) {
        if (latchedPads_[static_cast<size_t>(i)]) {
            latchedPads_[static_cast<size_t>(i)] = false;
            engine_.releasePad(i);
        }
    }
    if (latchedSource_) {
        latchedSource_ = false;
        engine_.releaseSourcePad();
    }
    if (latchedLoopMark_) {
        latchedLoopMark_ = false;
        engine_.releaseLoopMark();
    }
}

void HardwareFaceplate::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    const auto norm = toNorm(e.position);
    const bool isRightClick = e.mods.isRightButtonDown();

    // Right-click on any Button or Pad toggles a continuous HOLD / LATCH for 2-button combos!
    if (isRightClick) {
        const auto btnId = hitTestButton(norm);
        if (!btnId.empty()) {
            if (isButtonLatched(btnId)) {
                latchedButtons_.erase(std::remove(latchedButtons_.begin(), latchedButtons_.end(), btnId),
                                      latchedButtons_.end());
                engine_.releaseButton(btnId);
            } else {
                latchedButtons_.push_back(btnId);
                engine_.pressButton(btnId);
            }
            repaint();
            return;
        }

        const int pIdx = hitTestPad(norm);
        if (pIdx >= 0) {
            const auto& p = pads_[static_cast<size_t>(pIdx)];
            if (p.id.rfind("pad_", 0) == 0) {
                const int padNum0 = std::stoi(p.id.substr(4)) - 1;
                auto& latched = latchedPads_[static_cast<size_t>(padNum0)];
                if (latched) {
                    latched = false;
                    engine_.releasePad(padNum0);
                } else {
                    latched = true;
                    engine_.pressPad(padNum0, 118);
                }
            } else if (p.id == "source") {
                if (latchedSource_) {
                    latchedSource_ = false;
                    engine_.releaseSourcePad();
                } else {
                    latchedSource_ = true;
                    engine_.pressSourcePad();
                }
            } else if (p.id == "loop_mark") {
                if (latchedLoopMark_) {
                    latchedLoopMark_ = false;
                    engine_.releaseLoopMark();
                } else {
                    latchedLoopMark_ = true;
                    engine_.pressLoopMark();
                }
            }
            repaint();
            return;
        }
        return;
    }

    // 1. Check Knobs
    const auto knobId = hitTestKnob(norm);
    if (!knobId.empty()) {
        activeControlId_ = knobId;
        draggingKnob_ = true;
        dragStartY_ = e.position.y;
        if (knobId == "effect_selector") {
            // Direct click angle jump OR drag!
            for (const auto& k : knobs_) {
                if (k.id == knobId) {
                    const float dx = (norm.x - k.cx) * aspect_;
                    const float dy = -(norm.y - k.cy);
                    float deg = std::atan2(dy, dx) / kDegToRad;
                    if (deg < 0.0f) deg += 360.0f;
                    int bestIdx = 0;
                    float bestDiff = 999.0f;
                    for (int i = 0; i < kNumEffectsPerBank; ++i) {
                        float diff = std::abs(deg - effectAngles_[static_cast<size_t>(i)]);
                        if (diff > 180.0f) diff = 360.0f - diff;
                        if (diff < bestDiff) { bestDiff = diff; bestIdx = i; }
                    }
                    engine_.setEffectDial(bestIdx);
                    dragStartVal_ = static_cast<float>(bestIdx);
                }
            }
        } else if (knobId == "edit2")  dragStartVal_ = snap_.edit2Value;
        else if (knobId == "output")   dragStartVal_ = snap_.outputLevel;
        else if (knobId == "input")    dragStartVal_ = snap_.inputGain;
        return;
    }

    // 2. Check EDIT 1 Vertical Wheel
    if (hitTestEdit1(norm)) {
        draggingEdit1_ = true;
        dragStartY_ = e.position.y;
        dragStartVal_ = snap_.edit1Value;
        return;
    }

    // 3. Check Pads (1..8, SOURCE, LOOP/MARK)
    const int pIdx = hitTestPad(norm);
    if (pIdx >= 0) {
        const auto& p = pads_[static_cast<size_t>(pIdx)];
        // Left-clicking a right-click-latched pad releases its latch cleanly
        if (p.id.rfind("pad_", 0) == 0) {
            const int padNum0 = std::stoi(p.id.substr(4)) - 1;
            if (latchedPads_[static_cast<size_t>(padNum0)]) {
                latchedPads_[static_cast<size_t>(padNum0)] = false;
                engine_.releasePad(padNum0);
                repaint();
                return;
            }
        } else if (p.id == "source" && latchedSource_) {
            latchedSource_ = false;
            engine_.releaseSourcePad();
            repaint();
            return;
        } else if (p.id == "loop_mark" && latchedLoopMark_) {
            latchedLoopMark_ = false;
            engine_.releaseLoopMark();
            repaint();
            return;
        }

        activePadIdx_ = pIdx;
        // Velocity-sensitive vertical strike position on pad (bottom = louder, top = softer)
        const float relY = std::clamp((norm.y - (p.cy - p.h * 0.5f)) / std::max(0.001f, p.h), 0.0f, 1.0f);
        const uint8_t vel = static_cast<uint8_t>(std::clamp(static_cast<int>(78 + relY * 49), 40, 127));
        if (p.id == "source")         engine_.pressSourcePad();
        else if (p.id == "loop_mark") engine_.pressLoopMark();
        else if (p.id.rfind("pad_", 0) == 0) engine_.pressPad(std::stoi(p.id.substr(4)) - 1, vel);
        repaint();
        return;
    }

    // 4. Check Buttons
    const auto btnId = hitTestButton(norm);
    if (!btnId.empty()) {
        // Left-clicking an already-latched button releases it cleanly
        if (isButtonLatched(btnId)) {
            latchedButtons_.erase(std::remove(latchedButtons_.begin(), latchedButtons_.end(), btnId),
                                  latchedButtons_.end());
            engine_.releaseButton(btnId);
            repaint();
            return;
        }
        if (btnId == "exit") {
            releaseAllLatched();
        }
        activeControlId_ = btnId;
        engine_.pressButton(btnId);
        repaint();
    }
}

void HardwareFaceplate::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown()) return;
    const float dy = dragStartY_ - e.position.y;
    if (draggingKnob_) {
        if (activeControlId_ == "effect_selector") {
            const int idx = std::clamp(static_cast<int>(std::round(dragStartVal_ + dy / 22.0f)), 0, kNumEffectsPerBank - 1);
            engine_.setEffectDial(idx);
        } else {
            const float val = std::clamp(dragStartVal_ + dy / 140.0f, 0.0f, 1.0f);
            if (activeControlId_ == "edit2")  engine_.setEdit2Knob(val);
            if (activeControlId_ == "output") engine_.setOutputKnob(val);
            if (activeControlId_ == "input")  engine_.setInputKnob(val);
        }
        return;
    }
    if (draggingEdit1_) {
        engine_.setEdit1Wheel(std::clamp(dragStartVal_ + dy / 150.0f, 0.0f, 1.0f));
    }
}

void HardwareFaceplate::mouseUp(const juce::MouseEvent&) {
    if (activePadIdx_ >= 0) {
        const auto& p = pads_[static_cast<size_t>(activePadIdx_)];
        if (p.id == "source" && !latchedSource_) {
            engine_.releaseSourcePad();
        } else if (p.id == "loop_mark" && !latchedLoopMark_) {
            engine_.releaseLoopMark();
        } else if (p.id.rfind("pad_", 0) == 0) {
            const int padNum0 = std::stoi(p.id.substr(4)) - 1;
            if (!latchedPads_[static_cast<size_t>(padNum0)]) {
                engine_.releasePad(padNum0);
            }
        }
        activePadIdx_ = -1;
    }
    if (!activeControlId_.empty() && !draggingKnob_ && !isButtonLatched(activeControlId_)) {
        engine_.releaseButton(activeControlId_);
    }
    activeControlId_.clear();
    draggingKnob_ = false;
    draggingEdit1_ = false;
    repaint();
}

void HardwareFaceplate::mouseDoubleClick(const juce::MouseEvent& e) {
    const auto norm = toNorm(e.position);
    const auto knobId = hitTestKnob(norm);
    if (knobId == "edit2")       engine_.setEdit2Knob(0.5f);
    else if (knobId == "output") engine_.setOutputKnob(0.85f);
    else if (knobId == "input")  engine_.setInputKnob(0.70f);
    else if (hitTestEdit1(norm)) engine_.setEdit1Wheel(0.5f);
}

void HardwareFaceplate::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    const auto norm = toNorm(e.position);
    const float delta = (wheel.deltaY >= 0.0f) ? 1.0f : -1.0f;
    const auto knobId = hitTestKnob(norm);
    if (knobId == "effect_selector") {
        engine_.setEffectDial((snap_.effectDialIndex + (delta > 0 ? 1 : -1) + kNumEffectsPerBank) % kNumEffectsPerBank);
    } else if (knobId == "edit2") {
        engine_.setEdit2Knob(snap_.edit2Value + delta * 0.04f);
    } else if (knobId == "output") {
        engine_.setOutputKnob(snap_.outputLevel + delta * 0.04f);
    } else if (knobId == "input") {
        engine_.setInputKnob(snap_.inputGain + delta * 0.04f);
    } else if (hitTestEdit1(norm)) {
        engine_.nudgeEdit1(delta * 0.04f);
    }
}

bool HardwareFaceplate::keyPressed(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    const int ch = std::tolower(static_cast<unsigned char>(key.getTextCharacter()));
    const bool shift = key.getModifiers().isShiftDown();

    // Top row: Q W E R -> Pads 1, 3, 5, 7 (matching physical ST-224 layout!)
    // Bottom row: A S D F -> Pads 2, 4, 6, 8
    int padIdx = -1;
    if (ch == 'q') padIdx = 0;
    else if (ch == 'a') padIdx = 1;
    else if (ch == 'w') padIdx = 2;
    else if (ch == 's') padIdx = 3;
    else if (ch == 'e') padIdx = 4;
    else if (ch == 'd') padIdx = 5;
    else if (ch == 'r') padIdx = 6;
    else if (ch == 'f') padIdx = 7;

    if (padIdx >= 0) {
        if (!keyPadHeld_[static_cast<size_t>(padIdx)]) {
            keyPadHeld_[static_cast<size_t>(padIdx)] = true;
            engine_.pressPad(padIdx, 118);
        }
        return true;
    }

    // EDIT 1 wheel (Up / Down arrows, Shift = fine 1% step)
    const float editStep = shift ? 0.01f : 0.05f;
    if (code == juce::KeyPress::upKey)    { engine_.nudgeEdit1(+editStep); return true; }
    if (code == juce::KeyPress::downKey)  { engine_.nudgeEdit1(-editStep); return true; }

    // EDIT 2 knob (Left / Right arrows, Shift = fine 1% step)
    if (code == juce::KeyPress::rightKey) { engine_.setEdit2Knob(snap_.edit2Value + editStep); return true; }
    if (code == juce::KeyPress::leftKey)  { engine_.setEdit2Knob(snap_.edit2Value - editStep); return true; }

    // EFFECT 11-position dial (PageUp/PageDown or ',' / '.')
    if (code == juce::KeyPress::pageUpKey || ch == '.') {
        engine_.setEffectDial((snap_.effectDialIndex + 1) % kNumEffectsPerBank);
        return true;
    }
    if (code == juce::KeyPress::pageDownKey || ch == ',') {
        engine_.setEffectDial((snap_.effectDialIndex + kNumEffectsPerBank - 1) % kNumEffectsPerBank);
        return true;
    }

    // Value '-' / '+' (works on both QWERTY, Croatian QWERTZ, and Numpad)
    if (ch == '-' || code == juce::KeyPress::numberPadSubtract) {
        engine_.pressButton("minus"); return true;
    }
    if (ch == '+' || ch == '=' || code == juce::KeyPress::numberPadAdd) {
        engine_.pressButton("plus"); return true;
    }

    // SOURCE pad (both Z and Y so bottom-left key works on both QWERTY and Croatian QWERTZ!)
    if (ch == 'z' || ch == 'y') {
        if (!keySourceHeld_) {
            keySourceHeld_ = true;
            engine_.pressSourcePad();
        }
        return true;
    }

    // Banks 1 / 2 / 3 and SPECIAL modifier (0)
    if (ch == '1') { engine_.pressButton("bank_1"); return true; }
    if (ch == '2') { engine_.pressButton("bank_2"); return true; }
    if (ch == '3') { engine_.pressButton("bank_3"); return true; }
    if (ch == '0') {
        if (!keySpecialHeld_) {
            keySpecialHeld_ = true;
            engine_.pressButton("special");
        }
        return true;
    }

    // Effect switches
    if (ch == 'x') { engine_.pressButton("effect_onoff"); return true; }
    if (ch == 'v') { engine_.pressButton("effect_ab");    return true; }
    if (ch == 'c') { engine_.pressButton("effect_sync");  return true; }
    if (ch == 'n') { engine_.pressButton("pad_enable");   return true; }

    // Pad & Song Function modes
    if (ch == 'p') { engine_.pressButton("func_pad");  return true; }
    if (ch == 'o') { engine_.pressButton("func_song"); return true; }

    // Sampling controls
    if (ch == 'i') { engine_.pressButton("record");      return true; }
    if (ch == 'u') { engine_.pressButton("resample");    return true; }
    if (ch == 'k') { engine_.pressButton("sample_play"); return true; }
    if (ch == 'g') { engine_.pressButton("grade");       return true; }
    if (ch == 'm') { engine_.pressButton("mono_stereo"); return true; }
    if (ch == 'h') { engine_.pressButton("pad_assign");  return true; }

    // Sequencer & Loop/Exit
    if (ch == 'l') {
        if (!keyLoopMarkHeld_) {
            keyLoopMarkHeld_ = true;
            engine_.pressLoopMark();
        }
        return true;
    }
    if (ch == 't') {
        if (!keyTapBpmHeld_) {
            keyTapBpmHeld_ = true;
            engine_.pressButton("tap_bpm");
        }
        return true;
    }
    if (ch == 'j') { engine_.pressButton("auto_sync"); return true; }
    if (ch == 'b') { engine_.pressButton("playlist");  return true; }
    if (code == juce::KeyPress::spaceKey)  { engine_.pressButton("song_play"); return true; }
    if (code == juce::KeyPress::returnKey) { engine_.pressButton("song_rec");  return true; }
    if (code == juce::KeyPress::escapeKey) { releaseAllLatched(); engine_.pressButton("exit"); repaint(); return true; }
    return false;
}

bool HardwareFaceplate::keyStateChanged(bool /*isKeyDown*/) {
    static constexpr char kKeys[8] = {'Q', 'A', 'W', 'S', 'E', 'D', 'R', 'F'};
    for (int i = 0; i < 8; ++i) {
        const bool down = juce::KeyPress::isKeyCurrentlyDown(kKeys[i]);
        if (keyPadHeld_[static_cast<size_t>(i)] && !down) {
            keyPadHeld_[static_cast<size_t>(i)] = false;
            engine_.releasePad(i);
        }
    }
    if (keySourceHeld_ && !juce::KeyPress::isKeyCurrentlyDown('Z') && !juce::KeyPress::isKeyCurrentlyDown('Y')) {
        keySourceHeld_ = false;
        engine_.releaseSourcePad();
    }
    if (keySpecialHeld_ && !juce::KeyPress::isKeyCurrentlyDown('0')) {
        keySpecialHeld_ = false;
        engine_.releaseButton("special");
    }
    if (keyTapBpmHeld_ && !juce::KeyPress::isKeyCurrentlyDown('T')) {
        keyTapBpmHeld_ = false;
        engine_.releaseButton("tap_bpm");
    }
    if (keyLoopMarkHeld_ && !juce::KeyPress::isKeyCurrentlyDown('L')) {
        keyLoopMarkHeld_ = false;
        engine_.releaseLoopMark();
    }
    return false;
}

bool HardwareFaceplate::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& f : files) {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" ||
            ext == ".mp3" || ext == ".ogg" || ext == ".m4a" || ext == ".wma" ||
            ext == ".k77card")
            return true;
    }
    return false;
}

void HardwareFaceplate::fileDragMove(const juce::StringArray&, int x, int y) {
    dragHoverPadIdx_ = hitTestPad(toNorm({static_cast<float>(x), static_cast<float>(y)}));
    repaint();
}

void HardwareFaceplate::fileDragExit(const juce::StringArray&) {
    dragHoverPadIdx_ = -1;
    repaint();
}

void HardwareFaceplate::filesDropped(const juce::StringArray& files, int x, int y) {
    const int pIdx = hitTestPad(toNorm({static_cast<float>(x), static_cast<float>(y)}));
    dragHoverPadIdx_ = -1;

    int targetPad0to7 = snap_.selectedPad % 8;
    if (pIdx >= 0 && pads_[static_cast<size_t>(pIdx)].id.rfind("pad_", 0) == 0) {
        targetPad0to7 = std::stoi(pads_[static_cast<size_t>(pIdx)].id.substr(4)) - 1;
    }

    for (const auto& path : files) {
        juce::File file(path);
        if (file.hasFileExtension(".k77card")) {
            engine_.loadSmartMediaCard(file);
        } else {
            engine_.importWavToPad(file, targetPad0to7);
            targetPad0to7 = (targetPad0to7 + 1) % 8;
        }
    }
    repaint();
}

} // namespace k77
