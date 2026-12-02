#include "SamplerEngine.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace k77 {

namespace {
std::string fmtInt(int v, int width = 3) {
    std::ostringstream oss;
    oss << std::setw(width) << std::setfill(' ') << v;
    return oss.str();
}
}

SamplerEngine::SamplerEngine() {
    activeCardFile_ = SmartMediaStore::getDefaultCardsDirectory().getChildFile("Card_01.k77card");

    sequencer_.setPadCallback([this](int padIndex, uint8_t velocity, bool isNoteOn) {
        if (isNoteOn)
            triggerPadInternal(padIndex, velocity, true);
        else
            releasePadInternal(padIndex, true);
    });

    // Try loading Internal Backup automatically on power-up (if user previously saved one)
    auto internalFile = SmartMediaStore::getInternalBackupFile();
    float e1 = 0.5f, e2 = 0.5f;
    if (internalFile.existsAsFile() &&
        SmartMediaStore::loadBundle(internalFile, memory_, pads_, sequencer_,
                                    effectDial_, effectBankB_, e1, e2, effectSync_)) {
        effects_.setEdit1(e1);
        effects_.setEdit2(e2);
        effects_.setSyncEnabled(effectSync_);
        updateEffectSelection();
    } else {
        resetEmpty();
    }
}

void SamplerEngine::resetEmpty() {
    std::lock_guard<std::mutex> lock(mutex_);
    stopAllVoices();
    sequencer_.stop();
    memory_.clearAll();
    for (int s = 0; s < kNumSongs; ++s) {
        sequencer_.clearSong(s);
    }
    for (int i = 0; i < kTotalPads; ++i) {
        pads_[static_cast<size_t>(i)] = PadParams{};
    }
    currentBank_ = 0;
    selectedPad_ = 0;
    mode_ = OperatingMode::Normal;
    recArmed_ = false;
    recActive_ = false;
    recIsResample_ = false;
    sourceActive_ = false;
    effectDial_ = 0;
    effectBankB_ = false;
    effectOn_ = false;
    effects_.setEdit1(0.5f);
    effects_.setEdit2(0.5f);
    updateEffectSelection();
    setTransientDisplay("H77-00", "Kutija K-77 Ready - Empty (Use Import Audio or PC Audio / Record)", 3.0);
}

void SamplerEngine::showNotice(const std::string& code6, const std::string& hint, double seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    setTransientDisplay(code6, hint, seconds);
}

void SamplerEngine::resetFactoryDemo() {
    std::lock_guard<std::mutex> lock(mutex_);
    stopAllVoices();
    sequencer_.stop();
    memory_.loadFactoryDemoSamples();
    sequencer_.loadFactoryDemoSongs();

    for (int i = 0; i < kTotalPads; ++i) {
        pads_[static_cast<size_t>(i)] = PadParams{};
        if (i < 16) {
            pads_[static_cast<size_t>(i)].sampleIndex = i;
            auto slot = memory_.getSlot(i);
            if (slot && slot->occupied) {
                pads_[static_cast<size_t>(i)].endSample = slot->numFrames();
                pads_[static_cast<size_t>(i)].estimatedBpm =
                    memory_.estimateLoopBpm(i, 0, slot->numFrames());
            }
        }
    }
    // Loop playback enabled on Bank 2 Pad 4 (BRK_120 breakbeat loop, slot 11)
    pads_[11].loopPlayback = true;
    pads_[11].estimatedBpm = 120.0f;

    currentBank_ = 0;
    selectedPad_ = 0;
    mode_ = OperatingMode::Normal;
    effectDial_ = 6; // Low-Pass filter ready for instant hands-on fun
    effectBankB_ = false;
    effectOn_ = false;
    effects_.setEdit1(0.65f);
    effects_.setEdit2(0.35f);
    updateEffectSelection();
    setTransientDisplay("H77-01", "Kutija K-77 Ready - 16 Demo Samples & 2 Songs Loaded", 2.5);
}

void SamplerEngine::prepare(double sampleRate, int /*maxBlockSize*/) {
    std::lock_guard<std::mutex> lock(mutex_);
    sampleRate_ = std::max(8000.0, sampleRate);
    effects_.prepare(sampleRate_);
    sequencer_.prepare(sampleRate_);
    effects_.setBpm(sequencer_.getBpm());
}

void SamplerEngine::updateEffectSelection() {
    const int idx = std::clamp(effectDial_, 0, kNumEffectsPerBank - 1) + (effectBankB_ ? kNumEffectsPerBank : 0);
    effects_.setEffectType(static_cast<EffectType>(idx));
    effects_.setEnabled(effectOn_);
    effects_.setSyncEnabled(effectSync_);
}

void SamplerEngine::setTransientDisplay(const std::string& code6, const std::string& hint, double seconds) {
    transientCode_ = code6;
    transientHint_ = hint;
    transientUntilSec_ = elapsedSec_ + seconds;
}

int SamplerEngine::activeVoiceSlotCount() const {
    int count = 0;
    for (const auto& v : voices_) {
        if (v.active) count += (v.isStereo ? 2 : 1);
    }
    return count;
}

void SamplerEngine::stopAllVoices() {
    for (auto& v : voices_) v.active = false;
}

void SamplerEngine::stopVoicesForPad(int globalPadIdx) {
    for (auto& v : voices_) {
        if (v.active && v.padIndex == globalPadIdx)
            v.active = false;
    }
}

void SamplerEngine::allocateVoice(int globalPadIdx, uint8_t velocity) {
    if (globalPadIdx < 0 || globalPadIdx >= kTotalPads) return;
    const auto& p = pads_[static_cast<size_t>(globalPadIdx)];
    if (p.sampleIndex < 0 || p.sampleIndex >= kMaxSampleSlots) return;
    auto sample = memory_.getSlot(p.sampleIndex);
    if (!sample || !sample->occupied || sample->numFrames() <= 0) return;

    // Retrigger same pad cleanly (no phase doubling)
    stopVoicesForPad(globalPadIdx);

    const int neededSlots = sample->isStereo ? 2 : 1;
    // Enforce authentic 8-mono / 4-stereo voice polyphony limit via oldest-voice stealing
    while (activeVoiceSlotCount() + neededSlots > kMaxVoicesMono) {
        int oldestIdx = -1;
        uint64_t oldestAge = UINT64_MAX;
        for (int i = 0; i < kMaxVoicesMono; ++i) {
            if (voices_[static_cast<size_t>(i)].active && voices_[static_cast<size_t>(i)].age < oldestAge) {
                oldestAge = voices_[static_cast<size_t>(i)].age;
                oldestIdx = i;
            }
        }
        if (oldestIdx < 0) break;
        voices_[static_cast<size_t>(oldestIdx)].active = false;
    }

    int freeIdx = -1;
    for (int i = 0; i < kMaxVoicesMono; ++i) {
        if (!voices_[static_cast<size_t>(i)].active) {
            freeIdx = i;
            break;
        }
    }
    if (freeIdx < 0) return;

    const int totalFrames = sample->numFrames();
    const int sFrame = std::clamp(p.startSample + p.offsetSamples, 0, std::max(0, totalFrames - 1));
    const int eFrame = (p.endSample <= 0 || p.endSample > totalFrames)
                           ? totalFrames
                           : std::clamp(p.endSample, sFrame + 1, totalFrames);

    // Constant-power pan (-15..+15)
    const float pan01 = (static_cast<float>(p.pan) + 15.0f) / 30.0f;
    const float lvl   = static_cast<float>(p.level) / 100.0f;
    const float velG  = 0.30f + 0.70f * (static_cast<float>(velocity) / 127.0f);

    Voice& v = voices_[static_cast<size_t>(freeIdx)];
    v.active     = true;
    v.padIndex   = globalPadIdx;
    v.slotIndex  = p.sampleIndex;
    v.isStereo   = sample->isStereo;
    v.startFrame = static_cast<double>(sFrame);
    v.endFrame   = static_cast<double>(eFrame);
    v.reverse    = p.reverse;
    v.playPos    = p.reverse ? (v.endFrame - 1.0) : v.startFrame;
    v.looping    = p.loopPlayback;
    v.gateMode   = p.gateMode;
    v.fxEnabled  = p.effectEnabled;
    v.velocity   = velG;
    v.gainL      = lvl * velG * std::cos(pan01 * 1.5707963f) * 1.414f;
    v.gainR      = lvl * velG * std::sin(pan01 * 1.5707963f) * 1.414f;
    v.age        = ++voiceCounter_;
    v.sample     = sample;
}

void SamplerEngine::triggerPadInternal(int globalPadIdx, uint8_t velocity, bool fromSequencer) {
    if (globalPadIdx < 0 || globalPadIdx >= kTotalPads) return;
    if (!fromSequencer) {
        sequencer_.recordPadEvent(globalPadIdx, velocity, true);
    }
    allocateVoice(globalPadIdx, velocity);
}

void SamplerEngine::releasePadInternal(int globalPadIdx, bool fromSequencer) {
    if (globalPadIdx < 0 || globalPadIdx >= kTotalPads) return;
    if (!fromSequencer) {
        sequencer_.recordPadEvent(globalPadIdx, 0, false);
    }
    for (auto& v : voices_) {
        if (v.active && v.padIndex == globalPadIdx && v.gateMode) {
            v.active = false;
        }
    }
}

void SamplerEngine::finishRecording() {
    recArmed_ = false;
    recActive_ = false;
    const int n = static_cast<int>(recBufL_.size());
    if (n < 64) {
        setTransientDisplay("Short ", "Recording too short - discarded", 1.5);
        mode_ = OperatingMode::Normal;
        return;
    }

    const int ch = stereoSampling_ ? 2 : 1;
    juce::AudioBuffer<float> cap(ch, n);
    std::copy(recBufL_.begin(), recBufL_.end(), cap.getWritePointer(0));
    if (stereoSampling_ && recBufR_.size() >= static_cast<size_t>(n)) {
        std::copy(recBufR_.begin(), recBufR_.begin() + n, cap.getWritePointer(1));
    }

    const std::string name = recIsResample_ ? "RESAMP" : "SAMPLE";
    const int slot = memory_.storeAudio(-1, cap, sampleRate_, samplingGrade_,
                                        stereoSampling_, name, vintageDac18Bit_, extendedMemory_);
    recBufL_.clear();
    recBufR_.clear();

    if (slot >= 0) {
        lastRecordedSlot_ = slot;
        // Automatically assign to selected pad if unassigned, or enter Pad Assign
        auto& selPad = pads_[static_cast<size_t>(selectedPad_)];
        if (selPad.sampleIndex < 0) {
            selPad.sampleIndex = slot;
            auto s = memory_.getSlot(slot);
            selPad.startSample = 0;
            selPad.offsetSamples = 0;
            selPad.endSample = s ? s->numFrames() : 0;
            selPad.estimatedBpm = memory_.estimateLoopBpm(slot, 0, selPad.endSample);
        }
        padAssignSlot_ = slot;
        setTransientDisplay("S-" + fmtInt(slot + 1, 2) + "  ",
                            (recIsResample_ ? "Resampled to Slot " : "Recorded to Slot ") + std::to_string(slot + 1), 2.0);
    } else {
        setTransientDisplay("FULL  ", "Memory full! Erase or Optimize samples.", 2.2);
    }
    mode_ = OperatingMode::Normal;
}

void SamplerEngine::applyPadAssignMajorScale(int baseSlot) {
    auto s = memory_.getSlot(baseSlot);
    if (!s || !s->occupied) return;
    // Diatonic Major Scale across all 8 pads of current bank: C D E F G A B C (+0,2,4,5,7,9,11,12)
    static constexpr int kMajorSemis[8] = {0, 2, 4, 5, 7, 9, 11, 12};
    for (int i = 0; i < kPadsPerBank; ++i) {
        auto& p = pads_[static_cast<size_t>(currentBank_ * kPadsPerBank + i)];
        p.sampleIndex     = baseSlot;
        p.tuningSemitones = kMajorSemis[i];
        p.tuningCents     = 0;
        p.startSample     = 0;
        p.offsetSamples   = 0;
        p.endSample       = s->numFrames();
    }
    setTransientDisplay("SCAL  ", "Major Scale assigned across Bank " + std::to_string(currentBank_ + 1), 2.0);
}

void SamplerEngine::pressPad(int padInBank0to7, uint8_t velocity) {
    std::lock_guard<std::mutex> lock(mutex_);
    padInBank0to7 = std::clamp(padInBank0to7, 0, kPadsPerBank - 1);
    const int globalIdx = currentBank_ * kPadsPerBank + padInBank0to7;

    if (mode_ == OperatingMode::Playlist) {
        sequencer_.triggerPlaylistSong(padInBank0to7);
        setTransientDisplay("PL  -" + std::to_string(padInBank0to7 + 1),
                            "Playlist: Triggering Song " + std::to_string(padInBank0to7 + 1), 1.4);
        return;
    }

    if (mode_ == OperatingMode::PadEnableAssign) {
        auto& p = pads_[static_cast<size_t>(globalIdx)];
        p.effectEnabled = !p.effectEnabled;
        selectedPad_ = globalIdx;
        setTransientDisplay(p.effectEnabled ? "EF  on" : "EF oFF",
                            "Pad " + std::to_string(padInBank0to7 + 1) + " FX " + (p.effectEnabled ? "ENABLED" : "BYPASSED"), 1.2);
        return;
    }

    if (mode_ == OperatingMode::PadFunctionSelect) {
        // Pads 1..8 map directly to LEVEL, TUNING, START, OFFSET, END, PAN, REVERSE, TRIG/GATE!
        padFuncParam_ = static_cast<PadFunctionParam>(padInBank0to7);
        mode_ = OperatingMode::PadFunctionEdit;
        return;
    }

    if (mode_ == OperatingMode::SongFunctionSelect) {
        songFuncParam_ = static_cast<SongFunctionParam>(padInBank0to7);
        mode_ = OperatingMode::SongFunctionEdit;
        return;
    }

    if (mode_ == OperatingMode::PadAssign) {
        auto s = memory_.getSlot(padAssignSlot_);
        if (s && s->occupied) {
            auto& p = pads_[static_cast<size_t>(globalIdx)];
            p.sampleIndex   = padAssignSlot_;
            p.startSample   = 0;
            p.offsetSamples = 0;
            p.endSample     = s->numFrames();
            p.estimatedBpm  = memory_.estimateLoopBpm(padAssignSlot_, 0, p.endSample);
            selectedPad_ = globalIdx;
            triggerPadInternal(globalIdx, velocity, false);
            setTransientDisplay("ASn-" + fmtInt(padAssignSlot_ + 1, 2),
                                "Assigned Slot " + std::to_string(padAssignSlot_ + 1) + " to Pad " + std::to_string(padInBank0to7 + 1), 1.5);
        }
        return;
    }

    if (mode_ == OperatingMode::AutoSyncMaster) {
        autoSyncMasterPad_ = globalIdx;
        mode_ = OperatingMode::AutoSyncSlave;
        triggerPadInternal(globalIdx, velocity, false);
        setTransientDisplay("SLAVE ", "Auto Sync: Now press SLAVE pad to match Master", 2.0);
        return;
    }

    if (mode_ == OperatingMode::AutoSyncSlave) {
        if (globalIdx != autoSyncMasterPad_) {
            autoSyncSlavePad_ = globalIdx;
            mode_ = OperatingMode::AutoSyncModeChoose;
            setTransientDisplay(autoSyncPitchMode_ ? "PItCH " : "StrtCH",
                                "Auto Sync: +/- choose TimeStretch/Pitch, press AUTO SYNC to execute", 2.5);
        }
        return;
    }

    selectedPad_ = globalIdx;
    triggerPadInternal(globalIdx, velocity, false);
}

void SamplerEngine::releasePad(int padInBank0to7) {
    std::lock_guard<std::mutex> lock(mutex_);
    padInBank0to7 = std::clamp(padInBank0to7, 0, kPadsPerBank - 1);
    const int globalIdx = currentBank_ * kPadsPerBank + padInBank0to7;
    releasePadInternal(globalIdx, false);
}

void SamplerEngine::pressSourcePad() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (mode_ == OperatingMode::PadFunctionSelect) {
        padFuncParam_ = PadFunctionParam::SourceMix;
        mode_ = OperatingMode::PadFunctionEdit;
        return;
    }
    if (mode_ == OperatingMode::PadEnableAssign) {
        sourceFxEnabled_ = !sourceFxEnabled_;
        setTransientDisplay(sourceFxEnabled_ ? "Sr  on" : "Sr oFF",
                            std::string("SOURCE Input FX ") + (sourceFxEnabled_ ? "ENABLED" : "DRY"), 1.3);
        return;
    }
    sourceActive_ = !sourceActive_;
    setTransientDisplay(sourceActive_ ? "SrC on" : "SrCoFF",
                        std::string("External Audio Input (SOURCE) ") + (sourceActive_ ? "ON" : "OFF"), 1.3);
}

void SamplerEngine::releaseSourcePad() {}

void SamplerEngine::pressLoopMark() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (mode_ == OperatingMode::Playlist) {
        sequencer_.setPlaylistLoop(!sequencer_.isPlaylistLoop());
        setTransientDisplay(sequencer_.isPlaylistLoop() ? "LP  on" : "LP oFF",
                            std::string("Playlist Song Loop ") + (sequencer_.isPlaylistLoop() ? "ON" : "OFF"), 1.4);
        return;
    }

    // Real-time Start/End marking when editing START POINT or END POINT!
    auto& p = pads_[static_cast<size_t>(selectedPad_)];
    if (mode_ == OperatingMode::PadFunctionEdit &&
        (padFuncParam_ == PadFunctionParam::StartPoint || padFuncParam_ == PadFunctionParam::EndPoint)) {
        for (const auto& v : voices_) {
            if (v.active && v.padIndex == selectedPad_) {
                const int curFrame = static_cast<int>(v.playPos);
                if (padFuncParam_ == PadFunctionParam::StartPoint) {
                    p.startSample = std::clamp(curFrame, 0, std::max(0, p.endSample - 64));
                    setTransientDisplay("St-nrk", "Marked Start Point on the fly!", 1.2);
                } else {
                    p.endSample = std::max(p.startSample + 64, curFrame);
                    setTransientDisplay("Ed-nrk", "Marked End Point on the fly!", 1.2);
                }
                return;
            }
        }
    }

    // Otherwise toggle Loop Playback on selected pad!
    p.loopPlayback = !p.loopPlayback;
    for (auto& v : voices_) {
        if (v.active && v.padIndex == selectedPad_) v.looping = p.loopPlayback;
    }
    setTransientDisplay(p.loopPlayback ? "LP  on" : "LP oFF",
                        "Pad Loop Playback " + std::string(p.loopPlayback ? "ON" : "OFF"), 1.3);
}

void SamplerEngine::stepValueParameter(int delta) {
    if (mode_ == OperatingMode::PadFunctionEdit) {
        auto& p = pads_[static_cast<size_t>(selectedPad_)];
        auto slot = memory_.getSlot(p.sampleIndex);
        const int maxLen = (slot && slot->occupied) ? slot->numFrames() : 32000;
        switch (padFuncParam_) {
            case PadFunctionParam::Level:
                p.level = std::clamp(p.level + delta, 0, 100);
                break;
            case PadFunctionParam::Tuning:
                p.tuningSemitones = std::clamp(p.tuningSemitones + delta, -36, 36);
                break;
            case PadFunctionParam::StartPoint: {
                const int step = specialHeld_ ? 256 : 16;
                p.startSample = std::clamp(p.startSample + delta * step, 0, std::max(0, maxLen - 64));
                if (p.endSample > 0 && p.startSample >= p.endSample)
                    p.endSample = std::min(maxLen, p.startSample + 64);
                break;
            }
            case PadFunctionParam::Offset:
                p.offsetSamples = std::clamp(p.offsetSamples + delta * 4, -2048, 2048);
                break;
            case PadFunctionParam::EndPoint: {
                const int step = specialHeld_ ? 256 : 16;
                if (p.endSample <= 0) p.endSample = maxLen;
                p.endSample = std::clamp(p.endSample + delta * step, p.startSample + 64, maxLen);
                break;
            }
            case PadFunctionParam::Panning:
                p.pan = std::clamp(p.pan + delta, -15, 15);
                break;
            case PadFunctionParam::Reverse:
                p.reverse = !p.reverse;
                break;
            case PadFunctionParam::TriggerGate:
                p.gateMode = !p.gateMode;
                break;
            case PadFunctionParam::SourceMix:
                sourceMixLevel_ = std::clamp(sourceMixLevel_ + delta * 2, 0, 100);
                break;
            default: break;
        }
        return;
    }

    if (mode_ == OperatingMode::SongFunctionEdit) {
        auto& song = sequencer_.getCurrentSong();
        switch (songFuncParam_) {
            case SongFunctionParam::BarLength:
                song.barLength = std::clamp(song.barLength + delta, 1, kMaxSongBars);
                break;
            case SongFunctionParam::Quantize: {
                const int q = std::clamp(static_cast<int>(song.quantize) + delta, 0, 6);
                song.quantize = static_cast<QuantizeMode>(q);
                break;
            }
            case SongFunctionParam::TimeSig:
                song.beatsPerBar = std::clamp(song.beatsPerBar + delta, 2, 4);
                break;
            case SongFunctionParam::Shift:
                song.shiftTicks = std::clamp(song.shiftTicks + delta, -48, 48);
                break;
            case SongFunctionParam::PreCount:
                song.preCount = std::clamp(song.preCount + delta, 0, 2);
                break;
            case SongFunctionParam::Swing:
                song.swingPct = std::clamp(song.swingPct + delta, 50, 75);
                break;
            case SongFunctionParam::ClickVolume:
                song.clickVolume = std::clamp(song.clickVolume + delta, 0, 10);
                break;
            case SongFunctionParam::MidiConfig:
                midiChannel_ = std::clamp(midiChannel_ + delta, 0, 16);
                break;
            default: break;
        }
        return;
    }

    if (mode_ == OperatingMode::PadAssign) {
        padAssignSlot_ = (padAssignSlot_ + delta + kMaxSampleSlots) % kMaxSampleSlots;
        return;
    }

    if (mode_ == OperatingMode::AutoSyncModeChoose) {
        autoSyncPitchMode_ = !autoSyncPitchMode_;
        return;
    }

    if (mode_ == OperatingMode::CopySongSelect) {
        copyTargetSong_ = (copyTargetSong_ + delta + kNumSongs) % kNumSongs;
        return;
    }

    if (mode_ == OperatingMode::Normal) {
        if (specialHeld_) {
            // SPECIAL + +/- switches current Song (1..8)!
            sequencer_.selectSong((sequencer_.getCurrentSongIndex() + delta + kNumSongs) % kNumSongs);
            setTransientDisplay("Sng-" + std::to_string(sequencer_.getCurrentSongIndex() + 1) + " ",
                                "Selected Song " + std::to_string(sequencer_.getCurrentSongIndex() + 1), 1.3);
        } else {
            // Adjust BPM cleanly
            sequencer_.setBpm(std::round((sequencer_.getBpm() + delta * 1.0) * 10.0) / 10.0);
            effects_.setBpm(sequencer_.getBpm());
        }
    }
}

void SamplerEngine::pressButton(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (id == "special") {
        specialHeld_ = true;
        return;
    }

    // --- Banks ---
    if (id == "bank_1") { currentBank_ = 0; selectedPad_ = currentBank_ * 8 + (selectedPad_ % 8); return; }
    if (id == "bank_2") { currentBank_ = 1; selectedPad_ = currentBank_ * 8 + (selectedPad_ % 8); return; }
    if (id == "bank_3") { currentBank_ = 2; selectedPad_ = currentBank_ * 8 + (selectedPad_ % 8); return; }

    // --- Effect Controls ---
    if (id == "effect_ab") {
        effectBankB_ = !effectBankB_;
        updateEffectSelection();
        const auto& info = getEffectCatalog()[static_cast<size_t>(effects_.getEffectType())];
        setTransientDisplay(std::string(info.shortCode) + (effectBankB_ ? "-b " : "-A "),
                            std::string("Effect: ") + info.name + " (" + info.edit1Label + " / " + info.edit2Label + ")", 1.8);
        return;
    }
    if (id == "effect_onoff") {
        effectOn_ = !effectOn_;
        effects_.setEnabled(effectOn_);
        const auto& info = getEffectCatalog()[static_cast<size_t>(effects_.getEffectType())];
        setTransientDisplay(effectOn_ ? std::string(info.shortCode) + " on" : "EF oFF",
                            std::string("FX ") + info.name + (effectOn_ ? " ON" : " OFF"), 1.3);
        return;
    }
    if (id == "pad_enable") {
        mode_ = (mode_ == OperatingMode::PadEnableAssign) ? OperatingMode::Normal : OperatingMode::PadEnableAssign;
        setTransientDisplay(mode_ == OperatingMode::PadEnableAssign ? "PEnAbL" : "norMAL",
                            mode_ == OperatingMode::PadEnableAssign ? "Press pads to toggle FX send per pad" : "Normal mode", 1.6);
        return;
    }
    if (id == "effect_sync") {
        effectSync_ = !effectSync_;
        effects_.setSyncEnabled(effectSync_);
        setTransientDisplay(effectSync_ ? "SYn on" : "SYnoFF",
                            std::string("Effect BPM Sync ") + (effectSync_ ? "ON" : "OFF"), 1.3);
        return;
    }

    // --- Sequencer & Song Controls ---
    if (id == "song_rec") {
        if (sequencer_.isPlaying() && sequencer_.isRecording()) {
            sequencer_.stop();
        } else {
            sequencer_.startPlayback(true);
            setTransientDisplay("SrEC  ", "Song Recording (Song " + std::to_string(sequencer_.getCurrentSongIndex() + 1) + ")", 1.4);
        }
        return;
    }
    if (id == "song_play") {
        if (sequencer_.isPlaying()) {
            sequencer_.stop();
        } else {
            sequencer_.startPlayback(false);
        }
        return;
    }
    if (id == "playlist") {
        const bool next = (mode_ != OperatingMode::Playlist);
        mode_ = next ? OperatingMode::Playlist : OperatingMode::Normal;
        sequencer_.setPlaylistMode(next);
        setTransientDisplay(next ? "PL-on " : "PL-oFF",
                            next ? "Playlist Mode: Pads 1-8 trigger Songs 1-8" : "Exited Playlist Mode", 1.6);
        return;
    }
    if (id == "tap_bpm") {
        sequencer_.tapBpm(elapsedSec_);
        effects_.setBpm(sequencer_.getBpm());
        return;
    }
    if (id == "auto_sync") {
        if (mode_ == OperatingMode::AutoSyncModeChoose && autoSyncMasterPad_ >= 0 && autoSyncSlavePad_ >= 0) {
            const auto& mPad = pads_[static_cast<size_t>(autoSyncMasterPad_)];
            auto& sPad = pads_[static_cast<size_t>(autoSyncSlavePad_)];
            const float mBpm = std::max(40.0f, mPad.estimatedBpm);
            const float sBpm = std::max(40.0f, sPad.estimatedBpm);
            const double ratio = static_cast<double>(sBpm) / static_cast<double>(mBpm);
            if (autoSyncPitchMode_) {
                const int semi = std::clamp(static_cast<int>(std::round(12.0 * std::log2(mBpm / sBpm))), -36, 36);
                sPad.tuningSemitones = semi;
                sPad.estimatedBpm = mBpm;
                setTransientDisplay("SYn-dn", "Auto Sync (Pitch): tuned Slave to match Master BPM", 2.0);
            } else {
                const int newSlot = memory_.timeStretchSlot(sPad.sampleIndex, -1, ratio, extendedMemory_);
                if (newSlot >= 0) {
                    auto ns = memory_.getSlot(newSlot);
                    sPad.sampleIndex = newSlot;
                    sPad.startSample = 0;
                    sPad.offsetSamples = 0;
                    sPad.endSample = ns ? ns->numFrames() : 0;
                    sPad.estimatedBpm = mBpm;
                    setTransientDisplay("SYn-dn", "Auto Sync (Time-Stretch): created matched sample in Slot " + std::to_string(newSlot + 1), 2.2);
                } else {
                    setTransientDisplay("FULL  ", "Auto Sync failed: memory full", 2.0);
                }
            }
            mode_ = OperatingMode::Normal;
            autoSyncMasterPad_ = autoSyncSlavePad_ = -1;
        } else if (mode_ == OperatingMode::AutoSyncMaster || mode_ == OperatingMode::AutoSyncSlave) {
            mode_ = OperatingMode::Normal;
        } else {
            mode_ = OperatingMode::AutoSyncMaster;
            autoSyncMasterPad_ = autoSyncSlavePad_ = -1;
            setTransientDisplay("nAStEr", "Auto Sync: Press MASTER pad first", 2.2);
        }
        return;
    }

    // --- Edit / Navigation / Backup ---
    if (id == "exit") {
        if (recActive_ || recArmed_) {
            recArmed_ = recActive_ = false;
            recBufL_.clear(); recBufR_.clear();
        }
        mode_ = OperatingMode::Normal;
        padFuncParam_ = PadFunctionParam::None;
        songFuncParam_ = SongFunctionParam::None;
        sequencer_.setPlaylistMode(false);
        return;
    }
    if (id == "minus") { stepValueParameter(-1); return; }
    if (id == "plus")  { stepValueParameter(+1); return; }

    if (id == "copy") {
        if (mode_ == OperatingMode::CopySongSelect) {
            const bool ok = sequencer_.copySong(sequencer_.getCurrentSongIndex(), copyTargetSong_);
            setTransientDisplay(ok ? "CPY-dn" : "FULL  ",
                                ok ? ("Copied Song to Song " + std::to_string(copyTargetSong_ + 1)) : "Copy failed", 1.8);
            mode_ = OperatingMode::Normal;
        } else {
            copyTargetSong_ = (sequencer_.getCurrentSongIndex() + 1) % kNumSongs;
            mode_ = OperatingMode::CopySongSelect;
            setTransientDisplay("CPY-" + std::to_string(copyTargetSong_ + 1) + " ",
                                "Select target Song with +/- then press COPY", 2.0);
        }
        return;
    }
    if (id == "delete") {
        if (specialHeld_ || mode_ == OperatingMode::DeleteSongConfirm) {
            sequencer_.clearSong(sequencer_.getCurrentSongIndex());
            setTransientDisplay("dEL-dn", "Deleted Song " + std::to_string(sequencer_.getCurrentSongIndex() + 1), 1.8);
            mode_ = OperatingMode::Normal;
        } else {
            mode_ = OperatingMode::DeleteSongConfirm;
            setTransientDisplay("dEL-S" + std::to_string(sequencer_.getCurrentSongIndex() + 1),
                                "Press DELETE again (or SPECIAL+DELETE) to clear Song", 2.0);
        }
        return;
    }
    if (id == "backup_media") {
        backupToCard_ = !backupToCard_;
        setTransientDisplay(backupToCard_ ? "CArd  " : "IntErn",
                            backupToCard_ ? "Backup Media: Virtual SmartMedia Card (.k77card)" : "Backup Media: Internal Memory", 1.8);
        return;
    }
    if (id == "backup_save") {
        const auto target = backupToCard_ ? activeCardFile_ : SmartMediaStore::getInternalBackupFile();
        const bool ok = SmartMediaStore::saveBundle(target, memory_, pads_, sequencer_,
                                                    effectDial_, effectBankB_,
                                                    effects_.getEdit1(), effects_.getEdit2(), effectSync_);
        setTransientDisplay(ok ? "SAd-dn" : "Err-SA",
                            ok ? ("Saved to " + target.getFileName().toStdString()) : "Save failed", 2.0);
        return;
    }
    if (id == "backup_load") {
        const auto target = backupToCard_ ? activeCardFile_ : SmartMediaStore::getInternalBackupFile();
        float e1 = 0.5f, e2 = 0.5f;
        const bool ok = SmartMediaStore::loadBundle(target, memory_, pads_, sequencer_,
                                                    effectDial_, effectBankB_, e1, e2, effectSync_);
        if (ok) {
            effects_.setEdit1(e1);
            effects_.setEdit2(e2);
            updateEffectSelection();
        }
        setTransientDisplay(ok ? "Lod-dn" : "no-FLL",
                            ok ? ("Loaded " + target.getFileName().toStdString()) : "No backup file found", 2.0);
        return;
    }

    // --- Sampling & Resampling ---
    if (id == "grade") {
        samplingGrade_ = static_cast<SampleGrade>((static_cast<int>(samplingGrade_) + 1) % 3);
        const char* code = (samplingGrade_ == SampleGrade::HiFi_32k) ? "HI  32"
                         : (samplingGrade_ == SampleGrade::Standard_16k) ? "St  16" : "Lo  08";
        setTransientDisplay(code, std::string("Sampling Grade: ") + gradeShortName(samplingGrade_) +
                            " (" + std::to_string(static_cast<int>(gradeToSampleRate(samplingGrade_) / 1000)) + " kHz)", 1.6);
        return;
    }
    if (id == "mono_stereo") {
        stereoSampling_ = !stereoSampling_;
        setTransientDisplay(stereoSampling_ ? "StErEo" : "nono  ",
                            std::string("Sampling Channels: ") + (stereoSampling_ ? "STEREO" : "MONO"), 1.5);
        return;
    }
    if (id == "resample") {
        if (mode_ == OperatingMode::ResampleRecording) {
            finishRecording();
        } else if (mode_ == OperatingMode::ResampleStandby) {
            recIsResample_ = true;
            recArmed_ = false;
            recActive_ = true;
            recBufL_.clear(); recBufR_.clear();
            mode_ = OperatingMode::ResampleRecording;
            setTransientDisplay("rES-rC", "Resampling LIVE! Play pads/FX, press PLAY/STOP to finish", 2.0);
        } else {
            mode_ = OperatingMode::ResampleStandby;
            recIsResample_ = true;
            setTransientDisplay("rES-rd", "Re-Sample Standby: press RECORD or RE-SAMPLE to start", 2.0);
        }
        return;
    }
    if (id == "record") {
        if (mode_ == OperatingMode::SamplingRecording || mode_ == OperatingMode::ResampleRecording) {
            finishRecording();
        } else if (mode_ == OperatingMode::ResampleStandby) {
            recIsResample_ = true;
            recArmed_ = false;
            recActive_ = true;
            recBufL_.clear(); recBufR_.clear();
            mode_ = OperatingMode::ResampleRecording;
            setTransientDisplay("rES-rC", "Resampling LIVE! Press PLAY/STOP to stop", 1.8);
        } else if (mode_ == OperatingMode::SamplingStandby) {
            recIsResample_ = false;
            recBufL_.clear(); recBufR_.clear();
            if (autoRecThreshold_ > 0) {
                recArmed_ = true;
                recActive_ = false;
                setTransientDisplay("At-rdy", "Auto-Sampling Armed: waiting for input audio...", 2.0);
            } else {
                recArmed_ = false;
                recActive_ = true;
                setTransientDisplay("rEC   ", "Recording audio input... Press PLAY/STOP to stop", 1.8);
            }
            mode_ = OperatingMode::SamplingRecording;
        } else {
            if (specialHeld_) {
                autoRecThreshold_ = (autoRecThreshold_ + 1) % 4; // 0=Man, 1..3=Auto levels
            }
            mode_ = OperatingMode::SamplingStandby;
            recIsResample_ = false;
            setTransientDisplay(autoRecThreshold_ > 0 ? ("At-" + std::to_string(autoRecThreshold_) + "  ") : "rEC-rd",
                                autoRecThreshold_ > 0 ? "Auto-Sample Ready (Level " + std::to_string(autoRecThreshold_) + ")"
                                                      : "Sampling Standby: press RECORD to start", 2.0);
        }
        return;
    }
    if (id == "sample_play") {
        if (mode_ == OperatingMode::SamplingRecording || mode_ == OperatingMode::ResampleRecording) {
            finishRecording();
        } else if (activeVoiceSlotCount() > 0) {
            stopAllVoices();
        } else {
            triggerPadInternal(selectedPad_, 120, false);
        }
        return;
    }
    if (id == "pad_assign") {
        if (specialHeld_) {
            int base = pads_[static_cast<size_t>(selectedPad_)].sampleIndex;
            if (base < 0) base = padAssignSlot_;
            if (base >= 0) applyPadAssignMajorScale(base);
            return;
        }
        if (mode_ == OperatingMode::PadAssign) {
            mode_ = OperatingMode::Normal;
        } else {
            mode_ = OperatingMode::PadAssign;
            if (lastRecordedSlot_ >= 0) padAssignSlot_ = lastRecordedSlot_;
            setTransientDisplay("ASn-" + fmtInt(padAssignSlot_ + 1, 2),
                                "Pad Assign: +/- selects sample slot (1-32), press Pad to assign", 2.0);
        }
        return;
    }
    if (id == "capacity") {
        const double remSec = memory_.getRemainingSeconds(samplingGrade_, stereoSampling_, extendedMemory_);
        const int pct = memory_.getUsedPercent(extendedMemory_);
        std::ostringstream oss;
        oss << std::setw(3) << std::min(999, static_cast<int>(std::round(remSec))) << "-" << std::setw(2) << std::setfill('0') << std::min(99, pct);
        setTransientDisplay(oss.str(),
                            "Remaining: " + std::to_string(static_cast<int>(remSec)) + "s (" +
                            std::to_string(pct) + "% RAM used, " +
                            std::to_string(sequencer_.getTotalEventCount()) + "/5000 seq events)", 2.8);
        return;
    }
    if (id == "erase") {
        const int slotIdx = pads_[static_cast<size_t>(selectedPad_)].sampleIndex;
        if ((specialHeld_ || mode_ == OperatingMode::EraseConfirm) && slotIdx >= 0) {
            stopAllVoices();
            memory_.eraseSlot(slotIdx);
            for (auto& p : pads_) {
                if (p.sampleIndex == slotIdx) p.sampleIndex = -1;
            }
            setTransientDisplay("ErS-dn", "Erased Sample Slot " + std::to_string(slotIdx + 1), 1.8);
            mode_ = OperatingMode::Normal;
        } else if (slotIdx >= 0) {
            mode_ = OperatingMode::EraseConfirm;
            setTransientDisplay("ErS-" + fmtInt(slotIdx + 1, 2), "Press ERASE again to confirm erasing Slot " + std::to_string(slotIdx + 1), 2.0);
        }
        return;
    }
    if (id == "optimize") {
        auto& p = pads_[static_cast<size_t>(selectedPad_)];
        if ((specialHeld_ || mode_ == OperatingMode::OptimizeConfirm) && p.sampleIndex >= 0) {
            stopAllVoices();
            if (memory_.optimizeSlot(p.sampleIndex, p.startSample + p.offsetSamples, p.endSample)) {
                auto ns = memory_.getSlot(p.sampleIndex);
                p.startSample = 0;
                p.offsetSamples = 0;
                p.endSample = ns ? ns->numFrames() : 0;
                setTransientDisplay("oPt-dn", "Optimized Sample (freed unused memory before Start & after End)", 2.0);
            }
            mode_ = OperatingMode::Normal;
        } else if (p.sampleIndex >= 0) {
            mode_ = OperatingMode::OptimizeConfirm;
            setTransientDisplay("oPt-? ", "Press OPTIMIZE again to permanently trim unused audio", 2.0);
        }
        return;
    }

    // --- PAD / SONG FUNCTION ---
    if (id == "func_pad") {
        if (mode_ == OperatingMode::PadFunctionSelect || mode_ == OperatingMode::PadFunctionEdit) {
            mode_ = OperatingMode::Normal;
            padFuncParam_ = PadFunctionParam::None;
        } else {
            mode_ = OperatingMode::PadFunctionSelect;
            setTransientDisplay("PAd-Fn", "PAD FUNCTION: Press Pad 1-8 or SOURCE to edit parameter", 2.0);
        }
        return;
    }
    if (id == "func_song") {
        if (mode_ == OperatingMode::SongFunctionSelect || mode_ == OperatingMode::SongFunctionEdit) {
            mode_ = OperatingMode::Normal;
            songFuncParam_ = SongFunctionParam::None;
        } else {
            mode_ = OperatingMode::SongFunctionSelect;
            setTransientDisplay("Sng-Fn", "SONG FUNCTION: Press Pad 1-8 (Bar/Quant/TS/Shift/Pre/Swing/Click/MIDI)", 2.2);
        }
        return;
    }
}

void SamplerEngine::releaseButton(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (id == "special") {
        specialHeld_ = false;
    }
}

void SamplerEngine::setEffectDial(int pos0to10) {
    std::lock_guard<std::mutex> lock(mutex_);
    effectDial_ = std::clamp(pos0to10, 0, kNumEffectsPerBank - 1);
    updateEffectSelection();
    const auto& info = getEffectCatalog()[static_cast<size_t>(effects_.getEffectType())];
    setTransientDisplay(std::string(info.shortCode) + (effectBankB_ ? "-b " : "-A "),
                        std::string("Effect: ") + info.name + " [" + info.edit1Label + " / " + info.edit2Label + "]", 1.6);
}

void SamplerEngine::setEdit1Wheel(float norm01) {
    std::lock_guard<std::mutex> lock(mutex_);
    norm01 = std::clamp(norm01, 0.0f, 1.0f);
    effects_.setEdit1(norm01);

    // In PAD FUNCTION edit mode, EDIT 1 wheel smoothly edits coarse parameter values too!
    if (mode_ == OperatingMode::PadFunctionEdit) {
        auto& p = pads_[static_cast<size_t>(selectedPad_)];
        auto slot = memory_.getSlot(p.sampleIndex);
        const int maxLen = (slot && slot->occupied) ? slot->numFrames() : 32000;
        switch (padFuncParam_) {
            case PadFunctionParam::Level:      p.level = static_cast<int>(std::round(norm01 * 100.0f)); break;
            case PadFunctionParam::Tuning:     p.tuningSemitones = static_cast<int>(std::round((norm01 - 0.5f) * 72.0f)); break;
            case PadFunctionParam::StartPoint: p.startSample = std::min(std::max(0, maxLen - 64), static_cast<int>(norm01 * maxLen)); break;
            case PadFunctionParam::EndPoint:   p.endSample = std::max(p.startSample + 64, static_cast<int>(norm01 * maxLen)); break;
            case PadFunctionParam::Panning:    p.pan = static_cast<int>(std::round((norm01 - 0.5f) * 30.0f)); break;
            case PadFunctionParam::SourceMix:  sourceMixLevel_ = static_cast<int>(std::round(norm01 * 100.0f)); break;
            default: break;
        }
    }
}

void SamplerEngine::nudgeEdit1(float delta) {
    setEdit1Wheel(effects_.getEdit1() + delta);
}

void SamplerEngine::setEdit2Knob(float norm01) {
    std::lock_guard<std::mutex> lock(mutex_);
    effects_.setEdit2(std::clamp(norm01, 0.0f, 1.0f));
}

void SamplerEngine::setOutputKnob(float norm01) {
    std::lock_guard<std::mutex> lock(mutex_);
    outputLevel_ = std::clamp(norm01, 0.0f, 1.0f);
}

void SamplerEngine::setInputKnob(float norm01) {
    std::lock_guard<std::mutex> lock(mutex_);
    inputGain_ = std::clamp(norm01, 0.0f, 1.0f);
}

void SamplerEngine::handleMidiMessage(const juce::MidiMessage& msg) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (msg.isMidiClock())        { sequencer_.handleMidiClockTick(elapsedSec_); return; }
    if (msg.isMidiStart())        { sequencer_.handleMidiStart(); return; }
    if (msg.isMidiStop())         { sequencer_.handleMidiStop(); return; }
    if (msg.isMidiContinue())     { sequencer_.handleMidiContinue(); return; }
    if (msg.isSongPositionPointer()) { sequencer_.handleMidiSongPosition(msg.getSongPositionPointerMidiBeat()); return; }

    if (midiChannel_ > 0 && msg.getChannel() != midiChannel_) return;

    // Authentic ST-224 Channel 10 GM drum octave shift!
    const int baseNote = (msg.getChannel() == 10) ? 60 : 36;

    if (msg.isNoteOn()) {
        const int padIdx = msg.getNoteNumber() - baseNote;
        if (padIdx >= 0 && padIdx < kTotalPads) {
            triggerPadInternal(padIdx, static_cast<uint8_t>(msg.getVelocity()), false);
        }
    } else if (msg.isNoteOff()) {
        const int padIdx = msg.getNoteNumber() - baseNote;
        if (padIdx >= 0 && padIdx < kTotalPads) {
            releasePadInternal(padIdx, false);
        }
    } else if (msg.isProgramChange()) {
        const int pc = std::clamp(msg.getProgramChangeNumber(), 0, kTotalEffects - 1);
        effectBankB_ = (pc >= kNumEffectsPerBank);
        effectDial_  = pc % kNumEffectsPerBank;
        updateEffectSelection();
    } else if (msg.isController()) {
        const int cc = msg.getControllerNumber();
        const float v = msg.getControllerValue() / 127.0f;
        if (cc == 1 || cc == 12) effects_.setEdit1(v);
        else if (cc == 13)       effects_.setEdit2(v);
        else if (cc == 14)       { sequencer_.setBpm(40.0 + v * 210.0); effects_.setBpm(sequencer_.getBpm()); }
        else if (cc == 80 || cc == 91) { effectOn_ = (msg.getControllerValue() >= 64); effects_.setEnabled(effectOn_); }
    } else if (msg.isAftertouch()) {
        // ST-224 Polyphonic Aftertouch: modulates pad level / FX enable / reverse per note
        const int padIdx = msg.getNoteNumber() - baseNote;
        if (padIdx >= 0 && padIdx < kTotalPads) {
            const int val = msg.getAfterTouchValue();
            pads_[static_cast<size_t>(padIdx)].level = std::clamp(static_cast<int>(val * 100 / 127), 0, 100);
        }
    }
}

bool SamplerEngine::importWavToPad(const juce::File& file, int padInCurrentBank0to7) {
    int globalIdx = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        padInCurrentBank0to7 = std::clamp(padInCurrentBank0to7, 0, kPadsPerBank - 1);
        globalIdx = currentBank_ * kPadsPerBank + padInCurrentBank0to7;
    }
    return importAudioToGlobalPad(file, globalIdx);
}

bool SamplerEngine::importAudioToGlobalPad(const juce::File& file, int globalPadIdx) {
    std::lock_guard<std::mutex> lock(mutex_);
    globalPadIdx = std::clamp(globalPadIdx, 0, kTotalPads - 1);
    const int bankIdx = globalPadIdx / kPadsPerBank;
    const int padInBank = globalPadIdx % kPadsPerBank;

    const int slotIdx = memory_.importAudioFile(file, -1, samplingGrade_, stereoSampling_,
                                                vintageDac18Bit_, extendedMemory_);
    if (slotIdx < 0) {
        setTransientDisplay("FULL  ", "Cannot import audio: RAM full (enable Ext RAM in top bar if needed)", 2.5);
        return false;
    }
    auto s = memory_.getSlot(slotIdx);
    auto& p = pads_[static_cast<size_t>(globalPadIdx)];
    p.sampleIndex   = slotIdx;
    p.startSample   = 0;
    p.offsetSamples = 0;
    p.endSample     = s ? s->numFrames() : 0;
    p.estimatedBpm  = memory_.estimateLoopBpm(slotIdx, 0, p.endSample);
    currentBank_    = bankIdx;
    selectedPad_    = globalPadIdx;
    setTransientDisplay("Lod-" + fmtInt(slotIdx + 1, 2),
                        "Imported '" + file.getFileName().toStdString() + "' -> Bank " +
                        std::to_string(bankIdx + 1) + " Pad " + std::to_string(padInBank + 1), 2.2);
    return true;
}

bool SamplerEngine::exportSelectedPadToWav(const juce::File& outFile) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const int slotIdx = pads_[static_cast<size_t>(selectedPad_)].sampleIndex;
    return memory_.exportSlotToWav(slotIdx, outFile);
}

bool SamplerEngine::saveSmartMediaCard(const juce::File& cardFile) {
    std::lock_guard<std::mutex> lock(mutex_);
    activeCardFile_ = cardFile;
    const bool ok = SmartMediaStore::saveBundle(cardFile, memory_, pads_, sequencer_,
                                                effectDial_, effectBankB_,
                                                effects_.getEdit1(), effects_.getEdit2(), effectSync_);
    setTransientDisplay(ok ? "Crd-SA" : "Err-SA",
                        ok ? ("Saved SmartMedia card: " + cardFile.getFileName().toStdString()) : "Card save failed", 2.0);
    return ok;
}

bool SamplerEngine::loadSmartMediaCard(const juce::File& cardFile) {
    std::lock_guard<std::mutex> lock(mutex_);
    activeCardFile_ = cardFile;
    float e1 = 0.5f, e2 = 0.5f;
    const bool ok = SmartMediaStore::loadBundle(cardFile, memory_, pads_, sequencer_,
                                                effectDial_, effectBankB_, e1, e2, effectSync_);
    if (ok) {
        effects_.setEdit1(e1);
        effects_.setEdit2(e2);
        updateEffectSelection();
    }
    setTransientDisplay(ok ? "Crd-Ld" : "Err-Ld",
                        ok ? ("Loaded SmartMedia card: " + cardFile.getFileName().toStdString()) : "Card load failed", 2.0);
    return ok;
}

void SamplerEngine::setActiveCardFile(const juce::File& cardFile) {
    std::lock_guard<std::mutex> lock(mutex_);
    activeCardFile_ = cardFile;
}

void SamplerEngine::processAudio(const float* const* inChannels, int numInCh,
                                 float* const* outChannels, int numOutCh,
                                 int numSamples,
                                 const juce::MidiBuffer& incomingMidi) {
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        for (int ch = 0; ch < numOutCh; ++ch)
            if (outChannels[ch]) std::fill(outChannels[ch], outChannels[ch] + numSamples, 0.0f);
        return;
    }

    // Handle incoming MIDI messages
    for (const auto meta : incomingMidi) {
        const auto msg = meta.getMessage();
        // Unlock-free inline processing since we already hold mutex_
        if (msg.isMidiClock())           sequencer_.handleMidiClockTick(elapsedSec_);
        else if (msg.isMidiStart())      sequencer_.handleMidiStart();
        else if (msg.isMidiStop())       sequencer_.handleMidiStop();
        else if (msg.isMidiContinue())   sequencer_.handleMidiContinue();
        else if (msg.isSongPositionPointer()) sequencer_.handleMidiSongPosition(msg.getSongPositionPointerMidiBeat());
        else if (midiChannel_ == 0 || msg.getChannel() == midiChannel_) {
            const int baseNote = (msg.getChannel() == 10) ? 60 : 36;
            if (msg.isNoteOn()) {
                const int padIdx = msg.getNoteNumber() - baseNote;
                if (padIdx >= 0 && padIdx < kTotalPads)
                    triggerPadInternal(padIdx, static_cast<uint8_t>(msg.getVelocity()), false);
            } else if (msg.isNoteOff()) {
                const int padIdx = msg.getNoteNumber() - baseNote;
                if (padIdx >= 0 && padIdx < kTotalPads)
                    releasePadInternal(padIdx, false);
            } else if (msg.isProgramChange()) {
                const int pc = std::clamp(msg.getProgramChangeNumber(), 0, kTotalEffects - 1);
                effectBankB_ = (pc >= kNumEffectsPerBank);
                effectDial_  = pc % kNumEffectsPerBank;
                updateEffectSelection();
            } else if (msg.isController()) {
                const int cc = msg.getControllerNumber();
                const float v = msg.getControllerValue() / 127.0f;
                if (cc == 1 || cc == 12) effects_.setEdit1(v);
                else if (cc == 13)       effects_.setEdit2(v);
                else if (cc == 14)       { sequencer_.setBpm(40.0 + v * 210.0); effects_.setBpm(sequencer_.getBpm()); }
                else if (cc == 80 || cc == 91) { effectOn_ = (msg.getControllerValue() >= 64); effects_.setEnabled(effectOn_); }
            }
        }
    }

    effects_.setBpm(sequencer_.getBpm());
    const float inGainLin = inputGain_ * 2.0f;
    const float outGainLin = outputLevel_ * 1.25f;
    const float srcMixLin = static_cast<float>(sourceMixLevel_) / 100.0f;
    const float autoThresh[4] = {0.0f, 0.03f, 0.08f, 0.18f};
    const size_t maxRecFrames = static_cast<size_t>(sampleRate_ * 120.0);

    for (int i = 0; i < numSamples; ++i) {
        elapsedSec_ += 1.0 / sampleRate_;

        // 1. Advance Sequencer & Metronome Click
        const float click = sequencer_.processSample();

        // 2. External Audio Input (with INPUT knob & PEAK LED)
        float inL = (numInCh >= 1 && inChannels && inChannels[0]) ? inChannels[0][i] * inGainLin : 0.0f;
        float inR = (numInCh >= 2 && inChannels && inChannels[1]) ? inChannels[1][i] * inGainLin : inL;
        const float inPeak = std::max(std::abs(inL), std::abs(inR));
        peakHold_ = std::max(inPeak, peakHold_ * 0.9994f);

        // Input Sampling Capture (Manual or Auto-start threshold)
        if ((recArmed_ || recActive_) && !recIsResample_) {
            if (recArmed_ && inPeak >= autoThresh[std::clamp(autoRecThreshold_, 1, 3)]) {
                recArmed_ = false;
                recActive_ = true;
            }
            if (recActive_ && recBufL_.size() < maxRecFrames) {
                recBufL_.push_back(inL);
                if (stereoSampling_) recBufR_.push_back(inR);
            }
        }

        // 3. Mix 8 Voices into FX Send Bus and Dry Bus
        float fxBusL = 0.0f, fxBusR = 0.0f;
        float dryBusL = 0.0f, dryBusR = 0.0f;

        if (sourceActive_) {
            if (sourceFxEnabled_) {
                fxBusL += inL * srcMixLin;
                fxBusR += inR * srcMixLin;
            } else {
                dryBusL += inL * srcMixLin;
                dryBusR += inR * srcMixLin;
            }
        }

        for (auto& v : voices_) {
            if (!v.active || !v.sample || !v.sample->occupied) continue;

            const auto& p = pads_[static_cast<size_t>(v.padIndex)];
            const double semis = static_cast<double>(p.tuningSemitones) + static_cast<double>(p.tuningCents) / 100.0;
            const double pitchMul = std::pow(2.0, semis / 12.0);
            const double step = (v.sample->sampleRate / sampleRate_) * pitchMul;

            const int totalFrames = v.sample->numFrames();
            const int i0 = std::clamp(static_cast<int>(v.playPos), 0, totalFrames - 1);
            const int i1 = std::clamp(i0 + 1, 0, totalFrames - 1);
            const float frac = static_cast<float>(v.playPos - std::floor(v.playPos));

            // Authentic ST-224 linear interpolation (gives signature gritty SP-1200-like pitch-down crunch!)
            const float* ch0 = v.sample->audio.getReadPointer(0);
            const float* ch1 = (v.sample->numChannels() > 1) ? v.sample->audio.getReadPointer(1) : ch0;
            const float sL = (ch0[i0] + frac * (ch0[i1] - ch0[i0])) * v.gainL;
            const float sR = (ch1[i0] + frac * (ch1[i1] - ch1[i0])) * v.gainR;

            if (p.effectEnabled) {
                fxBusL += sL;
                fxBusR += sR;
            } else {
                dryBusL += sL;
                dryBusR += sR;
            }

            if (v.reverse) {
                v.playPos -= step;
                if (v.playPos < v.startFrame) {
                    if (v.looping) v.playPos = v.endFrame - 1.0;
                    else v.active = false;
                }
            } else {
                v.playPos += step;
                if (v.playPos >= v.endFrame) {
                    if (v.looping) v.playPos = v.startFrame;
                    else v.active = false;
                }
            }
        }

        // 4. Process Active Effect (22 built-in DSP algorithms)
        effects_.processSample(fxBusL, fxBusR);

        // 5. Sum Dry + Wet + 18-bit D/A stage + Master Output
        float mixL = SampleMemory::process18BitDAC((dryBusL + fxBusL) * outGainLin, vintageDac18Bit_);
        float mixR = SampleMemory::process18BitDAC((dryBusR + fxBusR) * outGainLin, vintageDac18Bit_);

        // Live Resampling captures post-FX mix (without metronome click!)
        if (recActive_ && recIsResample_ && recBufL_.size() < maxRecFrames) {
            recBufL_.push_back(mixL);
            if (stereoSampling_) recBufR_.push_back(mixR);
        }

        const float finalL = std::clamp(mixL + click, -1.0f, 1.0f);
        const float finalR = std::clamp(mixR + click, -1.0f, 1.0f);

        if (numOutCh >= 1 && outChannels[0]) outChannels[0][i] = finalL;
        if (numOutCh >= 2 && outChannels[1]) outChannels[1][i] = finalR;
    }
}

std::string SamplerEngine::buildDisplay6Unlocked() const {
    if (elapsedSec_ < transientUntilSec_ && !transientCode_.empty()) {
        std::string s = transientCode_;
        s.resize(6, ' ');
        return s;
    }

    if (mode_ == OperatingMode::SamplingRecording) return recArmed_ ? "At-rdy" : "rEC   ";
    if (mode_ == OperatingMode::ResampleRecording) return "rES-rC";
    if (mode_ == OperatingMode::PadAssign) return "ASn-" + fmtInt(padAssignSlot_ + 1, 2);
    if (mode_ == OperatingMode::AutoSyncMaster) return "nAStEr";
    if (mode_ == OperatingMode::AutoSyncSlave)  return "SLAVE ";
    if (mode_ == OperatingMode::AutoSyncModeChoose) return autoSyncPitchMode_ ? "PItCH " : "StrtCH";
    if (mode_ == OperatingMode::CopySongSelect) return "CPY-S" + std::to_string(copyTargetSong_ + 1);

    if (mode_ == OperatingMode::PadFunctionEdit) {
        const auto& p = pads_[static_cast<size_t>(selectedPad_)];
        switch (padFuncParam_) {
            case PadFunctionParam::Level:       return "LV " + fmtInt(p.level, 3);
            case PadFunctionParam::Tuning: {
                std::ostringstream oss;
                oss << "tn" << (p.tuningSemitones >= 0 ? " " : "-") << std::setw(2) << std::setfill('0') << std::abs(p.tuningSemitones) << " ";
                return oss.str();
            }
            case PadFunctionParam::StartPoint:  return "S" + fmtInt(std::min(99999, p.startSample / 10), 5);
            case PadFunctionParam::Offset:      return "oF " + fmtInt(p.offsetSamples, 3);
            case PadFunctionParam::EndPoint:    return "E" + fmtInt(std::min(99999, p.endSample / 10), 5);
            case PadFunctionParam::Panning:
                if (p.pan == 0) return "PAn  C";
                return std::string(p.pan < 0 ? "PAn L" : "PAn r") + std::to_string(std::abs(p.pan));
            case PadFunctionParam::Reverse:     return p.reverse ? "rEv on" : "rEvoFF";
            case PadFunctionParam::TriggerGate: return p.gateMode ? "GAtE  " : "trIG  ";
            case PadFunctionParam::SourceMix:   return "Sr " + fmtInt(sourceMixLevel_, 3);
            default: break;
        }
    }

    if (mode_ == OperatingMode::SongFunctionEdit) {
        const auto& s = sequencer_.getCurrentSong();
        switch (songFuncParam_) {
            case SongFunctionParam::BarLength:   return "br " + fmtInt(s.barLength, 3);
            case SongFunctionParam::Quantize:    return "qt " + std::string(quantizeLabel(s.quantize));
            case SongFunctionParam::TimeSig:     return "tS " + std::to_string(s.beatsPerBar) + "-4";
            case SongFunctionParam::Shift:       return "SH " + fmtInt(s.shiftTicks, 3);
            case SongFunctionParam::PreCount:    return "PrC  " + std::to_string(s.preCount);
            case SongFunctionParam::Swing:       return "Sgn " + fmtInt(s.swingPct, 2);
            case SongFunctionParam::ClickVolume: return "CL " + fmtInt(s.clickVolume, 3);
            case SongFunctionParam::MidiConfig:  return midiChannel_ == 0 ? "nIdALL" : ("nId-" + fmtInt(midiChannel_, 2));
            default: break;
        }
    }

    // Default / Sequencer Playing Display: "0011-1" (Measure[3] Beat[1] - Song[1]) when playing, or BPM!
    if (sequencer_.isPlaying()) {
        std::ostringstream oss;
        oss << std::setw(3) << std::setfill('0') << std::min(999, sequencer_.getCurrentMeasure())
            << std::min(9, sequencer_.getCurrentBeat())
            << "-" << (sequencer_.getCurrentSongIndex() + 1);
        return oss.str();
    }

    // Idle: Show BPM + Song/Sample slot cleanly (e.g., "120-01")
    std::ostringstream oss;
    oss << std::setw(3) << std::setfill(' ') << static_cast<int>(std::round(sequencer_.getBpm()))
        << "-" << std::setw(2) << std::setfill('0') << (sequencer_.getCurrentSongIndex() + 1);
    return oss.str();
}

std::string SamplerEngine::buildStatusHintUnlocked() const {
    if (elapsedSec_ < transientUntilSec_ && !transientHint_.empty())
        return transientHint_;

    const auto& fx = getEffectCatalog()[static_cast<size_t>(effects_.getEffectType())];
    const auto& p = pads_[static_cast<size_t>(selectedPad_)];
    auto slot = memory_.getSlot(p.sampleIndex);
    std::ostringstream oss;
    oss << "Bank " << (currentBank_ + 1) << " Pad " << ((selectedPad_ % 8) + 1)
        << " [" << (slot && slot->occupied ? slot->name : "Empty") << "]  |  "
        << "FX: " << fx.name << (effectOn_ ? " (ON)" : " (OFF)")
        << "  |  BPM: " << std::fixed << std::setprecision(1) << sequencer_.getBpm()
        << "  |  Song " << (sequencer_.getCurrentSongIndex() + 1)
        << "  |  " << gradeShortName(samplingGrade_) << " "
        << static_cast<int>(gradeToSampleRate(samplingGrade_) / 1000) << "kHz "
        << (stereoSampling_ ? "ST" : "MONO");
    return oss.str();
}

HardwareUiSnapshot SamplerEngine::getSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    HardwareUiSnapshot snap;
    snap.display6        = buildDisplay6Unlocked();
    snap.statusHint      = buildStatusHintUnlocked();
    snap.effectDialIndex = effectDial_;
    snap.edit1Value      = effects_.getEdit1();
    snap.edit2Value      = effects_.getEdit2();
    snap.outputLevel     = outputLevel_;
    snap.inputGain       = inputGain_;
    snap.currentBank     = currentBank_;
    snap.selectedPad     = selectedPad_;
    snap.currentSong     = sequencer_.getCurrentSongIndex();
    snap.backupToCard    = backupToCard_;
    snap.vintageDac18Bit = vintageDac18Bit_;
    snap.extendedMemory  = extendedMemory_;
    snap.stereoSampling  = stereoSampling_;
    snap.grade           = samplingGrade_;
    snap.mode            = mode_;
    snap.bpm             = sequencer_.getBpm();
    snap.currentMeasure  = sequencer_.getCurrentMeasure();
    snap.currentBeat     = sequencer_.getCurrentBeat();

    snap.leds.effectA      = !effectBankB_;
    snap.leds.effectB      = effectBankB_;
    snap.leds.effectOn     = effectOn_;
    snap.leds.padEnable    = (mode_ == OperatingMode::PadEnableAssign);
    snap.leds.songRec      = sequencer_.isRecording();
    snap.leds.songPlay     = sequencer_.isPlaying();
    snap.leds.playlist     = (mode_ == OperatingMode::Playlist);
    snap.leds.autoSync     = (mode_ == OperatingMode::AutoSyncMaster ||
                              mode_ == OperatingMode::AutoSyncSlave ||
                              mode_ == OperatingMode::AutoSyncModeChoose);
    snap.leds.peak         = (peakHold_ > 0.88f);
    snap.leds.bank[0]      = (currentBank_ == 0);
    snap.leds.bank[1]      = (currentBank_ == 1);
    snap.leds.bank[2]      = (currentBank_ == 2);
    snap.leds.sourceActive = sourceActive_;
    snap.leds.loopMark     = pads_[static_cast<size_t>(selectedPad_)].loopPlayback;
    snap.leds.recordLed    = (mode_ == OperatingMode::SamplingStandby || mode_ == OperatingMode::SamplingRecording);
    snap.leds.resampleLed  = (mode_ == OperatingMode::ResampleStandby || mode_ == OperatingMode::ResampleRecording);
    snap.leds.padFuncLed   = (mode_ == OperatingMode::PadFunctionSelect || mode_ == OperatingMode::PadFunctionEdit);
    snap.leds.songFuncLed  = (mode_ == OperatingMode::SongFunctionSelect || mode_ == OperatingMode::SongFunctionEdit);
    snap.leds.effectSync   = effectSync_;

    for (const auto& v : voices_) {
        if (v.active && (v.padIndex / kPadsPerBank) == currentBank_) {
            snap.leds.padActive[v.padIndex % kPadsPerBank] = true;
        }
    }

    return snap;
}

} // namespace k77
