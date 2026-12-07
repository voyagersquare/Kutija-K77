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
    sequencer_.clearArranger();
    for (int i = 0; i < kTotalPads; ++i) {
        pads_[static_cast<size_t>(i)] = PadParams{};
    }
    currentBank_ = 0;
    selectedPad_ = 0;
    mode_ = OperatingMode::Normal;
    sequencer_.selectSong(0);
    sequencer_.setPlaylistMode(false);
    songRecArmed_ = false;
    tapBpmHeld_ = false;
    loopMarkHeld_ = false;
    playlistPadHeld_.fill(false);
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
    sequencer_.clearArranger();
    sequencer_.selectSong(0);
    sequencer_.setPlaylistMode(false);
    songRecArmed_ = false;
    tapBpmHeld_ = false;
    loopMarkHeld_ = false;
    playlistPadHeld_.fill(false);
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

int SamplerEngine::findNextFreeSampleSlot() const {
    for (int i = 0; i < kMaxSampleSlots; ++i) {
        auto s = memory_.getSlot(i);
        if (!s || !s->occupied) return i;
    }
    return -1;
}

int SamplerEngine::stepOccupiedSlot(int currentSlot, int delta) const {
    if (delta == 0) return std::clamp(currentSlot, 0, kMaxSampleSlots - 1);
    const int dir = (delta > 0) ? 1 : -1;
    int idx = std::clamp(currentSlot, 0, kMaxSampleSlots - 1);
    for (int step = 0; step < kMaxSampleSlots; ++step) {
        idx = (idx + dir + kMaxSampleSlots) % kMaxSampleSlots;
        auto s = memory_.getSlot(idx);
        if (s && s->occupied) return idx;
    }
    return std::clamp(currentSlot, 0, kMaxSampleSlots - 1);
}

int SamplerEngine::findNextFreePadInBank(int bankIdx) const {
    bankIdx = std::clamp(bankIdx, 0, kNumBanks - 1);
    const int base = bankIdx * kPadsPerBank;
    for (int i = 0; i < kPadsPerBank; ++i) {
        if (pads_[static_cast<size_t>(base + i)].sampleIndex < 0) return base + i;
    }
    return base;
}

double SamplerEngine::getMaxRecordSecondsForGrade() const {
    // Authentic ST-224 single-sample duration limit per GRADE & Mono/Stereo, capped by remaining RAM
    double gradeMax = 30.0;
    if (extendedMemory_) {
        gradeMax = stereoSampling_ ? 60.0 : 120.0;
    } else {
        switch (samplingGrade_) {
            case SampleGrade::HiFi_32k:     gradeMax = stereoSampling_ ? 15.0 : 30.0;  break;
            case SampleGrade::Standard_16k: gradeMax = stereoSampling_ ? 30.0 : 60.0;  break;
            case SampleGrade::LoFi_8k:      gradeMax = stereoSampling_ ? 60.0 : 120.0; break;
        }
    }
    const double rem = memory_.getRemainingSeconds(samplingGrade_, stereoSampling_, extendedMemory_);
    return std::max(0.0, std::min(gradeMax, rem));
}

void SamplerEngine::stopBufferAudition() {
    for (auto& v : voices_) {
        if (v.active && v.padIndex < 0) v.active = false;
    }
}

bool SamplerEngine::isBufferAuditionPlaying() const {
    for (const auto& v : voices_) {
        if (v.active && v.padIndex < 0) return true;
    }
    return false;
}

void SamplerEngine::triggerBufferSampleAudition(int slotIdx) {
    stopBufferAudition();
    auto sample = memory_.getSlot(slotIdx);
    if (!sample || !sample->occupied || sample->numFrames() <= 0) return;

    int freeIdx = -1;
    for (int i = 0; i < kMaxVoicesMono; ++i) {
        if (!voices_[static_cast<size_t>(i)].active) { freeIdx = i; break; }
    }
    if (freeIdx < 0) freeIdx = 0;

    Voice& v = voices_[static_cast<size_t>(freeIdx)];
    v.active     = true;
    v.padIndex   = -1; // Dedicated Sample Buffer audition voice
    v.slotIndex  = slotIdx;
    v.isStereo   = sample->isStereo;
    v.startFrame = 0.0;
    v.endFrame   = static_cast<double>(sample->numFrames());
    v.reverse    = false;
    v.playPos    = 0.0;
    v.looping    = false;
    v.gateMode   = false;
    v.fxEnabled  = false;
    v.velocity   = 1.0f;
    v.gainL      = 1.0f;
    v.gainR      = 1.0f;
    v.age        = ++voiceCounter_;
    v.sample     = sample;
}

void SamplerEngine::assignSlotToPadUnlocked(int slotIdx, int globalPadIdx, bool autoAssigned) {
    auto s = memory_.getSlot(slotIdx);
    if (!s || !s->occupied) return;
    globalPadIdx = std::clamp(globalPadIdx, 0, kTotalPads - 1);
    const int bankIdx = globalPadIdx / kPadsPerBank;
    const int padInBank = globalPadIdx % kPadsPerBank;

    stopBufferAudition();
    auto& p = pads_[static_cast<size_t>(globalPadIdx)];
    p.sampleIndex   = slotIdx;
    p.startSample   = 0;
    p.offsetSamples = 0;
    p.endSample     = s->numFrames();
    p.estimatedBpm  = memory_.estimateLoopBpm(slotIdx, 0, p.endSample);

    currentBank_ = bankIdx;
    selectedPad_ = globalPadIdx;
    triggerPadInternal(globalPadIdx, 118, false);

    setTransientDisplay("b" + std::to_string(bankIdx + 1) + "-Pd" + std::to_string(padInBank + 1),
                        std::string(autoAssigned ? "Auto-Assigned SMPL " : "Assigned SMPL ") +
                        std::to_string(slotIdx + 1) + " -> Bank " + std::to_string(bankIdx + 1) +
                        " Pad " + std::to_string(padInBank + 1), 1.9);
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

    const int preferredSlot = recIsResample_ ? -1 : recTargetSlot_;
    const std::string name = (recIsResample_ ? "RESAMP " : "SMPL ") +
                             std::to_string((preferredSlot >= 0 ? preferredSlot : std::max(0, findNextFreeSampleSlot())) + 1);
    const int slot = memory_.storeAudio(preferredSlot, cap, sampleRate_, samplingGrade_,
                                        stereoSampling_, name, vintageDac18Bit_, extendedMemory_);
    recBufL_.clear();
    recBufR_.clear();

    if (slot >= 0) {
        lastRecordedSlot_ = slot;
        bufferSlot_       = slot;
        padAssignSlot_    = slot;
        mode_ = OperatingMode::SampleBuffer;
        setTransientDisplay("SnPL" + fmtInt(slot + 1, 2),
                            (recIsResample_ ? "Resampled into Buffer: SMPL " : "Recorded into Buffer: SMPL ") +
                            std::to_string(slot + 1) + " — PLAY/STOP to listen, +/- to browse, BANK + PAD ASSIGN", 2.4);
    } else {
        setTransientDisplay("FULL  ", "Memory full! Erase or Optimize samples.", 2.2);
        mode_ = OperatingMode::Normal;
    }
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
        playlistPadHeld_[static_cast<size_t>(padInBank0to7)] = true;
        stopAllVoices(); // Crisp DJ-style immediate cut to new Song
        sequencer_.triggerPlaylistSong(padInBank0to7);
        effects_.setBpm(sequencer_.getBpm());
        transientUntilSec_ = 0.0;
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
        transientUntilSec_ = 0.0;
        return;
    }

    if (mode_ == OperatingMode::SongFunctionSelect) {
        songFuncParam_ = static_cast<SongFunctionParam>(padInBank0to7);
        mode_ = OperatingMode::SongFunctionEdit;
        transientUntilSec_ = 0.0;
        return;
    }

    if (mode_ == OperatingMode::PadAssign || mode_ == OperatingMode::PadAssignChoosePad) {
        assignSlotToPadUnlocked(padAssignSlot_, globalIdx, false);
        mode_ = OperatingMode::SampleBuffer;
        return;
    }

    if (mode_ == OperatingMode::SampleBuffer) {
        // Pressing any pad exits Buffer preview and triggers the pad normally
        stopBufferAudition();
        mode_ = OperatingMode::Normal;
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

    if (deleteHeld_) {
        selectedPad_ = globalIdx;
        if (sequencer_.isPlaying()) {
            // Real-time note erase: erase any wrong notes near current playhead AND sweep while held!
            const int erasedNow = sequencer_.erasePadEventsNearCurrentTick(globalIdx, kPpqn / 4);
            sequencer_.setRealtimeErasePad(globalIdx, true);
            setTransientDisplay("dEL-P" + std::to_string(padInBank0to7 + 1),
                                "Real-time Erasing Bank " + std::to_string(currentBank_ + 1) +
                                " Pad " + std::to_string(padInBank0to7 + 1) +
                                (erasedNow > 0 ? (" (" + std::to_string(erasedNow) + " erased)") : " while held"), 1.2);
        } else {
            // Stopped: DELETE + PAD erases all notes of this specific Pad from the current Song!
            const int erased = sequencer_.eraseAllPadEventsInCurrentSong(globalIdx);
            mode_ = OperatingMode::Normal;
            setTransientDisplay("dEL-P" + std::to_string(padInBank0to7 + 1),
                                "Erased " + std::to_string(erased) + " note(s) for Bank " +
                                std::to_string(currentBank_ + 1) + " Pad " + std::to_string(padInBank0to7 + 1) +
                                " from Song " + std::to_string(sequencer_.getCurrentSongIndex() + 1), 1.8);
        }
        return;
    }

    selectedPad_ = globalIdx;
    triggerPadInternal(globalIdx, velocity, false);
}

void SamplerEngine::releasePad(int padInBank0to7) {
    std::lock_guard<std::mutex> lock(mutex_);
    padInBank0to7 = std::clamp(padInBank0to7, 0, kPadsPerBank - 1);

    if (mode_ == OperatingMode::Playlist) {
        playlistPadHeld_[static_cast<size_t>(padInBank0to7)] = false;
        // Option A (100% hardware Gate-Hold): when LOOP/MARK Hold is OFF, releasing the active Song's pad stops immediately!
        if (!sequencer_.isPlaylistLoop() && sequencer_.isPlaying() &&
            sequencer_.getCurrentSongIndex() == padInBank0to7) {
            sequencer_.stop();
            stopAllVoices();
        }
        return;
    }

    const int globalIdx = currentBank_ * kPadsPerBank + padInBank0to7;
    sequencer_.setRealtimeErasePad(globalIdx, false);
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
    loopMarkHeld_ = true;

    if (mode_ == OperatingMode::Playlist) {
        const bool nextHold = !sequencer_.isPlaylistLoop();
        sequencer_.setPlaylistLoop(nextHold);
        if (!nextHold && sequencer_.isPlaying()) {
            const int curSong = sequencer_.getCurrentSongIndex();
            const bool stillHeld = (curSong >= 0 && curSong < kPadsPerBank &&
                                    playlistPadHeld_[static_cast<size_t>(curSong)]);
            if (!stillHeld) {
                sequencer_.stop();
                stopAllVoices();
            }
        }
        setTransientDisplay(nextHold ? "HoLdon" : "HoLdoF",
                            nextHold ? "Playlist HOLD/LOOP ON: Songs loop hands-free until next pad or STOP"
                                     : "Playlist HOLD/LOOP OFF: Hold pad to play (Gate-Hold)", 1.6);
        return;
    }

    // Authentic ST-224: Pressing LOOP/MARK during Song Playback toggles Song Loop ON/OFF (without altering pad loop!)
    if (sequencer_.isPlaying() && !sequencer_.isRecording()) {
        const bool nextLoop = !sequencer_.isSongLoop();
        sequencer_.setSongLoop(nextLoop);
        setTransientDisplay(nextLoop ? "LP  on" : "LP oFF",
                            nextLoop ? "Song Loop Playback ON (repeats continuously)"
                                     : "Song Loop Playback OFF (plays once)", 1.4);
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

void SamplerEngine::releaseLoopMark() {
    std::lock_guard<std::mutex> lock(mutex_);
    loopMarkHeld_ = false;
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
                for (auto& v : voices_) {
                    if (v.active && v.padIndex == selectedPad_) v.gateMode = p.gateMode;
                }
                break;
            case PadFunctionParam::SourceMix:
                sourceMixLevel_ = std::clamp(sourceMixLevel_ + delta * 2, 0, 100);
                break;
            default: break;
        }
        transientUntilSec_ = 0.0;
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
        transientUntilSec_ = 0.0;
        return;
    }

    if (mode_ == OperatingMode::SamplingStandby) {
        recTargetSlot_ = (recTargetSlot_ + delta + kMaxSampleSlots) % kMaxSampleSlots;
        transientUntilSec_ = 0.0;
        return;
    }

    if (mode_ == OperatingMode::SampleBuffer) {
        stopBufferAudition();
        bufferSlot_ = stepOccupiedSlot(bufferSlot_, delta);
        padAssignSlot_ = bufferSlot_;
        transientUntilSec_ = 0.0;
        return;
    }

    if (mode_ == OperatingMode::PadAssign || mode_ == OperatingMode::PadAssignChoosePad) {
        stopBufferAudition();
        padAssignSlot_ = stepOccupiedSlot(padAssignSlot_, delta);
        bufferSlot_ = padAssignSlot_;
        transientUntilSec_ = 0.0;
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

    if (mode_ == OperatingMode::DeleteSongConfirm) {
        sequencer_.selectSong((sequencer_.getCurrentSongIndex() + delta + kNumSongs) % kNumSongs);
        effects_.setBpm(sequencer_.getBpm());
        setTransientDisplay("dEL-S" + std::to_string(sequencer_.getCurrentSongIndex() + 1),
                            "DELETE Song " + std::to_string(sequencer_.getCurrentSongIndex() + 1) +
                            "? Press DELETE again to confirm, or EXIT to cancel", 2.0);
        return;
    }

    // Authentic ST-224 (Manual p. 49 Step 5): Hold TAP BPM + press [-]/[+] adjusts Song BPM!
    if (tapBpmHeld_) {
        const double step = specialHeld_ ? 0.1 : 1.0;
        sequencer_.setBpm(std::round((sequencer_.getBpm() + delta * step) * 10.0) / 10.0);
        effects_.setBpm(sequencer_.getBpm());
        transientUntilSec_ = 0.0;
        return;
    }

    // Authentic ST-224 (Manual p. 48): In Normal mode (stopped), [-]/[+] selects Song 1..8 directly!
    if (mode_ == OperatingMode::Normal && !sequencer_.isPlaying()) {
        sequencer_.selectSong((sequencer_.getCurrentSongIndex() + delta + kNumSongs) % kNumSongs);
        effects_.setBpm(sequencer_.getBpm());
        transientUntilSec_ = 0.0;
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
    // Authentic ST-224 (Manual p. 49 Step 6 & p. 50 Step 9):
    // Press (or hold) SONG REC -> arms Song Record (red LED blinks) -> press SONG PLAY/STOP -> starts Pre-Count & Overdub Recording!
    // Press SONG REC or SONG PLAY/STOP while recording -> stops recording cleanly.
    if (id == "song_rec") {
        if (sequencer_.isPlaying() && sequencer_.isRecording()) {
            sequencer_.stop();
            songRecArmed_ = false;
        } else if (sequencer_.isPlaying()) {
            // Punch into live Overdub recording while Song is already playing
            sequencer_.setRecording(true);
            songRecArmed_ = false;
            transientUntilSec_ = 0.0;
        } else {
            if (mode_ == OperatingMode::Playlist) {
                mode_ = OperatingMode::Normal;
                sequencer_.setPlaylistMode(false);
                playlistPadHeld_.fill(false);
            }
            songRecArmed_ = !songRecArmed_;
            transientUntilSec_ = 0.0;
        }
        return;
    }
    if (id == "song_play") {
        if (sequencer_.isPlaying()) {
            sequencer_.stop();
            stopAllVoices();
            songRecArmed_ = false;
        } else if (songRecArmed_) {
            songRecArmed_ = false;
            sequencer_.startPlayback(true, true);
            transientUntilSec_ = 0.0;
        } else if (mode_ == OperatingMode::Playlist && sequencer_.getArrangerUsedCount() > 0) {
            sequencer_.startArrangerPlayback(0, sequencer_.isArrangerLoop());
            transientUntilSec_ = 0.0;
        } else {
            // Plays once by default; holding LOOP/MARK + SONG PLAY/STOP (or pressing LOOP/MARK during play) loops continuously!
            sequencer_.startPlayback(false, loopMarkHeld_);
            transientUntilSec_ = 0.0;
        }
        return;
    }
    if (id == "playlist") {
        const bool next = (mode_ != OperatingMode::Playlist);
        if (sequencer_.isPlaying()) {
            sequencer_.stop();
            stopAllVoices();
        }
        songRecArmed_ = false;
        playlistPadHeld_.fill(false);
        mode_ = next ? OperatingMode::Playlist : OperatingMode::Normal;
        sequencer_.setPlaylistMode(next);
        setTransientDisplay(next ? "PL-on " : "PL-oFF",
                            next ? "PLAYLIST ON: Song Arranger opened! Right-click step = Song 1-8 | Shift+Click = Erase | Pads 1-8 = Live DJ"
                                 : "Exited Playlist Mode", 2.0);
        return;
    }
    if (id == "tap_bpm") {
        tapBpmHeld_ = true;
        sequencer_.tapBpm(elapsedSec_);
        effects_.setBpm(sequencer_.getBpm());
        transientUntilSec_ = 0.0;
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
        if (mode_ == OperatingMode::Playlist && sequencer_.isPlaying()) {
            sequencer_.stop();
            stopAllVoices();
        }
        songRecArmed_ = false;
        tapBpmHeld_ = false;
        loopMarkHeld_ = false;
        playlistPadHeld_.fill(false);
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
        deleteHeld_ = true;
        if (sequencer_.isPlaying()) {
            // Holding DELETE during Song playback/recording enables real-time note erasing!
            setTransientDisplay("dEL-nt",
                                "DELETE HELD: Hold or click any PAD (1-8) to erase wrong notes! (Right-click DELETE to release)", 2.2);
        } else if (specialHeld_ || mode_ == OperatingMode::DeleteSongConfirm) {
            sequencer_.clearSong(sequencer_.getCurrentSongIndex());
            setTransientDisplay("dEL-dn", "Deleted Song " + std::to_string(sequencer_.getCurrentSongIndex() + 1), 1.8);
            mode_ = OperatingMode::Normal;
        } else {
            mode_ = OperatingMode::DeleteSongConfirm;
            setTransientDisplay("dEL-S" + std::to_string(sequencer_.getCurrentSongIndex() + 1),
                                "DELETE: Hold+PAD erases 1 pad's notes, or press DELETE again to clear entire Song", 2.2);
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
            recMaxSeconds_ = getMaxRecordSecondsForGrade();
            recBufL_.clear(); recBufR_.clear();
            mode_ = OperatingMode::ResampleRecording;
            transientUntilSec_ = 0.0;
        } else {
            stopBufferAudition();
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
            recMaxSeconds_ = getMaxRecordSecondsForGrade();
            recBufL_.clear(); recBufR_.clear();
            mode_ = OperatingMode::ResampleRecording;
            transientUntilSec_ = 0.0;
        } else if (mode_ == OperatingMode::SamplingStandby) {
            recMaxSeconds_ = getMaxRecordSecondsForGrade();
            if (recMaxSeconds_ < 0.1) {
                setTransientDisplay("FULL  ", "Memory full! Erase a sample or enable Ext RAM.", 2.2);
                mode_ = OperatingMode::Normal;
                return;
            }
            recIsResample_ = false;
            recBufL_.clear(); recBufR_.clear();
            if (autoRecThreshold_ > 0) {
                recArmed_ = true;
                recActive_ = false;
            } else {
                recArmed_ = false;
                recActive_ = true;
            }
            mode_ = OperatingMode::SamplingRecording;
            transientUntilSec_ = 0.0;
        } else {
            stopBufferAudition();
            if (specialHeld_) {
                autoRecThreshold_ = (autoRecThreshold_ + 1) % 4; // 0=Man, 1..3=Auto levels
            }
            const int freeSlot = findNextFreeSampleSlot();
            if (freeSlot < 0) {
                setTransientDisplay("FULL  ", "All 32 sample slots full! Erase a sample first.", 2.4);
                return;
            }
            recTargetSlot_ = freeSlot;
            recMaxSeconds_ = getMaxRecordSecondsForGrade();
            mode_ = OperatingMode::SamplingStandby;
            recIsResample_ = false;
            transientUntilSec_ = 0.0;
            if (specialHeld_) {
                setTransientDisplay(autoRecThreshold_ > 0 ? ("At-" + std::to_string(autoRecThreshold_) + "  ") : "nAnuAL",
                                    autoRecThreshold_ > 0 ? "Auto-Sample Threshold Level " + std::to_string(autoRecThreshold_)
                                                          : "Manual Record Standby", 1.2);
            }
        }
        return;
    }
    if (id == "sample_play") {
        if (mode_ == OperatingMode::SamplingRecording || mode_ == OperatingMode::ResampleRecording) {
            finishRecording();
        } else if (isBufferAuditionPlaying()) {
            stopBufferAudition();
        } else if (mode_ == OperatingMode::SampleBuffer ||
                   mode_ == OperatingMode::PadAssign ||
                   mode_ == OperatingMode::PadAssignChoosePad) {
            const int targetSlot = (mode_ == OperatingMode::SampleBuffer) ? bufferSlot_ : padAssignSlot_;
            auto s = memory_.getSlot(targetSlot);
            if (s && s->occupied) {
                triggerBufferSampleAudition(targetSlot);
            } else {
                setTransientDisplay("no-SnP", "Buffer slot empty — press +/- to choose a recorded sample", 1.6);
            }
        } else if (activeVoiceSlotCount() > 0) {
            stopAllVoices();
        } else {
            // In Normal mode: play selected pad if assigned, otherwise audition last Buffer sample!
            if (pads_[static_cast<size_t>(selectedPad_)].sampleIndex >= 0) {
                triggerPadInternal(selectedPad_, 120, false);
            } else {
                auto bs = memory_.getSlot(bufferSlot_);
                if (bs && bs->occupied) {
                    mode_ = OperatingMode::SampleBuffer;
                    triggerBufferSampleAudition(bufferSlot_);
                }
            }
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

        // Ensure padAssignSlot_ points to an occupied sample in memory
        auto cur = memory_.getSlot(padAssignSlot_);
        if (!cur || !cur->occupied) {
            auto buf = memory_.getSlot(bufferSlot_);
            if (buf && buf->occupied) {
                padAssignSlot_ = bufferSlot_;
            } else if (lastRecordedSlot_ >= 0 && memory_.getSlot(lastRecordedSlot_)->occupied) {
                padAssignSlot_ = lastRecordedSlot_;
            } else {
                int firstOcc = -1;
                for (int i = 0; i < kMaxSampleSlots; ++i) {
                    if (memory_.getSlot(i)->occupied) { firstOcc = i; break; }
                }
                if (firstOcc < 0) {
                    setTransientDisplay("no-SnP", "No recorded samples in buffer! Record or Import Audio first.", 2.0);
                    return;
                }
                padAssignSlot_ = firstOcc;
            }
        }
        bufferSlot_ = padAssignSlot_;

        if (mode_ == OperatingMode::PadAssign) {
            // 2nd click on PAD ASSIGN -> Ready to pick target Bank (1-3) + desired PAD (1-8)!
            mode_ = OperatingMode::PadAssignChoosePad;
            transientUntilSec_ = 0.0;
        } else if (mode_ == OperatingMode::PadAssignChoosePad) {
            // 3rd click on PAD ASSIGN (no manual pad chosen) -> Auto-assign sequentially (PAD 1, PAD 2, PAD 3...) in current Bank!
            const int nextPadGlobal = findNextFreePadInBank(currentBank_);
            assignSlotToPadUnlocked(padAssignSlot_, nextPadGlobal, true);
            // Advance bufferSlot_ to next occupied slot if available
            bufferSlot_ = stepOccupiedSlot(padAssignSlot_, +1);
            padAssignSlot_ = bufferSlot_;
            mode_ = OperatingMode::SampleBuffer;
        } else {
            // 1st click on PAD ASSIGN -> Enter Pad Assign mode for selected Buffer sample
            mode_ = OperatingMode::PadAssign;
            transientUntilSec_ = 0.0;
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
        const int slotIdx = (mode_ == OperatingMode::SampleBuffer || mode_ == OperatingMode::PadAssign)
                                ? bufferSlot_
                                : pads_[static_cast<size_t>(selectedPad_)].sampleIndex;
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
            setTransientDisplay("PAd-Fn", "PAD FUNCTION: Press Pad 1-8 (Pad 8 = TRIGGER/GATE) or SOURCE", 2.2);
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
    } else if (id == "delete") {
        deleteHeld_ = false;
        sequencer_.clearRealtimeErasePads();
    } else if (id == "tap_bpm") {
        tapBpmHeld_ = false;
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

    // In PAD FUNCTION edit mode, EDIT 1 wheel smoothly edits parameter values (including Reverse & Trigger/Gate!)
    if (mode_ == OperatingMode::PadFunctionEdit) {
        auto& p = pads_[static_cast<size_t>(selectedPad_)];
        auto slot = memory_.getSlot(p.sampleIndex);
        const int maxLen = (slot && slot->occupied) ? slot->numFrames() : 32000;
        switch (padFuncParam_) {
            case PadFunctionParam::Level:       p.level = static_cast<int>(std::round(norm01 * 100.0f)); break;
            case PadFunctionParam::Tuning:      p.tuningSemitones = static_cast<int>(std::round((norm01 - 0.5f) * 72.0f)); break;
            case PadFunctionParam::StartPoint:  p.startSample = std::min(std::max(0, maxLen - 64), static_cast<int>(norm01 * maxLen)); break;
            case PadFunctionParam::EndPoint:    p.endSample = std::max(p.startSample + 64, static_cast<int>(norm01 * maxLen)); break;
            case PadFunctionParam::Panning:     p.pan = static_cast<int>(std::round((norm01 - 0.5f) * 30.0f)); break;
            case PadFunctionParam::Reverse:     p.reverse = (norm01 >= 0.5f); break;
            case PadFunctionParam::TriggerGate:
                p.gateMode = (norm01 >= 0.5f);
                for (auto& v : voices_) {
                    if (v.active && v.padIndex == selectedPad_) v.gateMode = p.gateMode;
                }
                break;
            case PadFunctionParam::SourceMix:   sourceMixLevel_ = static_cast<int>(std::round(norm01 * 100.0f)); break;
            default: break;
        }
        transientUntilSec_ = 0.0;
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
    const size_t maxRecFrames = static_cast<size_t>(std::max(64.0, sampleRate_ * std::max(0.25, recMaxSeconds_)));
    bool reachedMaxRecLen = false;

    for (int i = 0; i < numSamples; ++i) {
        elapsedSec_ += 1.0 / sampleRate_;

        // 1. Advance Sequencer & Metronome Click
        const float click = sequencer_.processSample();

        // 2. External Audio Input (with INPUT knob & PEAK LED)
        float inL = (numInCh >= 1 && inChannels && inChannels[0]) ? inChannels[0][i] * inGainLin : 0.0f;
        float inR = (numInCh >= 2 && inChannels && inChannels[1]) ? inChannels[1][i] * inGainLin : inL;
        const float inPeak = std::max(std::abs(inL), std::abs(inR));
        peakHold_ = std::max(inPeak, peakHold_ * 0.9994f);

        // Input Sampling Capture (Manual or Auto-start threshold, capped by GRADE/RAM duration)
        if ((recArmed_ || recActive_) && !recIsResample_) {
            if (recArmed_ && inPeak >= autoThresh[std::clamp(autoRecThreshold_, 1, 3)]) {
                recArmed_ = false;
                recActive_ = true;
            }
            if (recActive_) {
                if (recBufL_.size() < maxRecFrames) {
                    recBufL_.push_back(inL);
                    if (stereoSampling_) recBufR_.push_back(inR);
                }
                if (recBufL_.size() >= maxRecFrames) {
                    reachedMaxRecLen = true;
                }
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

            double pitchMul = 1.0;
            bool voiceFxEnabled = false;
            if (v.padIndex >= 0 && v.padIndex < kTotalPads) {
                const auto& p = pads_[static_cast<size_t>(v.padIndex)];
                const double semis = static_cast<double>(p.tuningSemitones) + static_cast<double>(p.tuningCents) / 100.0;
                pitchMul = std::pow(2.0, semis / 12.0);
                voiceFxEnabled = p.effectEnabled;
            }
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

            if (voiceFxEnabled) {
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
        if (recActive_ && recIsResample_) {
            if (recBufL_.size() < maxRecFrames) {
                recBufL_.push_back(mixL);
                if (stereoSampling_) recBufR_.push_back(mixR);
            }
            if (recBufL_.size() >= maxRecFrames) {
                reachedMaxRecLen = true;
            }
        }

        const float finalL = std::clamp(mixL + click, -1.0f, 1.0f);
        const float finalR = std::clamp(mixR + click, -1.0f, 1.0f);

        if (numOutCh >= 1 && outChannels[0]) outChannels[0][i] = finalL;
        if (numOutCh >= 2 && outChannels[1]) outChannels[1][i] = finalR;
    }

    if (reachedMaxRecLen && (mode_ == OperatingMode::SamplingRecording || mode_ == OperatingMode::ResampleRecording)) {
        finishRecording();
    }
}

std::string SamplerEngine::buildDisplay6Unlocked() const {
    if (elapsedSec_ < transientUntilSec_ && !transientCode_.empty()) {
        std::string s = transientCode_;
        s.resize(6, ' ');
        return s;
    }

    if (mode_ == OperatingMode::SamplingStandby)    return "SnPL" + fmtInt(recTargetSlot_ + 1, 2);
    if (mode_ == OperatingMode::SamplingRecording)  return recArmed_ ? "At-rdy" : "rECord";
    if (mode_ == OperatingMode::ResampleStandby)    return "rES-rd";
    if (mode_ == OperatingMode::ResampleRecording)  return "rES-rC";
    if (mode_ == OperatingMode::SampleBuffer)       return "SnPL" + fmtInt(bufferSlot_ + 1, 2);
    if (mode_ == OperatingMode::PadAssign)          return "ASn-" + fmtInt(padAssignSlot_ + 1, 2);
    if (mode_ == OperatingMode::PadAssignChoosePad) return "PAd-? ";
    if (mode_ == OperatingMode::AutoSyncMaster)     return "nAStEr";
    if (mode_ == OperatingMode::AutoSyncSlave)      return "SLAVE ";
    if (mode_ == OperatingMode::AutoSyncModeChoose) return autoSyncPitchMode_ ? "PItCH " : "StrtCH";
    if (mode_ == OperatingMode::CopySongSelect)     return "CPY-S" + std::to_string(copyTargetSong_ + 1);

    if (mode_ == OperatingMode::PadFunctionEdit) {
        const auto& p = pads_[static_cast<size_t>(selectedPad_)];
        switch (padFuncParam_) {
            case PadFunctionParam::Level:       return "LV " + fmtInt(p.level, 3);
            case PadFunctionParam::Tuning: {
                std::ostringstream oss;
                oss << "tn" << (p.tuningSemitones >= 0 ? " " : "-") << std::setw(2) << std::setfill('0') << std::abs(p.tuningSemitones) << " ";
                return oss.str();
            }
            case PadFunctionParam::StartPoint: {
                const int dispVal = (p.startSample <= 99999) ? p.startSample : (p.startSample / 10);
                return "S" + fmtInt(std::min(99999, dispVal), 5);
            }
            case PadFunctionParam::Offset:      return "oF " + fmtInt(p.offsetSamples, 3);
            case PadFunctionParam::EndPoint: {
                auto slot = memory_.getSlot(p.sampleIndex);
                const int maxLen = (slot && slot->occupied) ? slot->numFrames() : 0;
                const int effEnd = (p.endSample <= 0 || (maxLen > 0 && p.endSample > maxLen)) ? maxLen : p.endSample;
                const int dispVal = (effEnd <= 99999) ? effEnd : (effEnd / 10);
                return "E" + fmtInt(std::min(99999, dispVal), 5);
            }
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

    // Authentic ST-224 (Manual p. 49 Step 5): Holding TAP BPM shows current Song BPM ("bP 120")
    if (tapBpmHeld_) {
        return "bP " + fmtInt(static_cast<int>(std::round(sequencer_.getBpm())), 3);
    }

    // Sequencer Playing Display: Pre-Count ("-011-1") or Measure[3] Beat[1] - Song[1] ("0011-1")
    if (sequencer_.isPlaying()) {
        std::ostringstream oss;
        if (sequencer_.isInPreCount()) {
            const int barsLeft = std::clamp(std::abs(sequencer_.getCurrentMeasure()), 1, 9);
            oss << "-0" << barsLeft << std::clamp(sequencer_.getCurrentBeat(), 1, 9)
                << "-" << (sequencer_.getCurrentSongIndex() + 1);
        } else {
            oss << std::setw(3) << std::setfill('0') << std::clamp(sequencer_.getCurrentMeasure(), 1, 999)
                << std::clamp(sequencer_.getCurrentBeat(), 1, 9)
                << "-" << (sequencer_.getCurrentSongIndex() + 1);
        }
        return oss.str();
    }

    // Playlist idle display: "PL  -1" (Gate-Hold) or "PLH -1" (HOLD/LOOP active)
    if (mode_ == OperatingMode::Playlist) {
        return std::string(sequencer_.isPlaylistLoop() ? "PLH -" : "PL  -") +
               std::to_string(sequencer_.getCurrentSongIndex() + 1);
    }

    // Authentic ST-224 Idle Display (Manual p. 48): Measure Beat - Song# ("0011-1" .. "0011-8")
    return "0011-" + std::to_string(sequencer_.getCurrentSongIndex() + 1);
}

std::string SamplerEngine::buildStatusHintUnlocked() const {
    if (elapsedSec_ < transientUntilSec_ && !transientHint_.empty())
        return transientHint_;

    if (tapBpmHeld_) {
        std::ostringstream oss;
        oss << "TAP BPM [Song " << (sequencer_.getCurrentSongIndex() + 1) << "]  |  BPM: "
            << std::fixed << std::setprecision(1) << sequencer_.getBpm()
            << "  |  Tap rhythm OR hold TAP BPM + (- / +) to adjust (SPECIAL = 0.1)";
        return oss.str();
    }

    if (sequencer_.isPlaying() && sequencer_.isInPreCount()) {
        std::ostringstream oss;
        oss << "PRE-COUNT  Bar " << sequencer_.getCurrentMeasure()
            << " · Beat " << sequencer_.getCurrentBeat()
            << "  |  BPM: " << std::fixed << std::setprecision(1) << sequencer_.getBpm()
            << "  |  Song " << (sequencer_.getCurrentSongIndex() + 1)
            << "  |  Get ready for Measure 1 Beat 1!";
        return oss.str();
    }

    if (songRecArmed_ && !sequencer_.isPlaying()) {
        const auto& s = sequencer_.getCurrentSong();
        std::ostringstream oss;
        oss << "SONG REC ARMED [Song " << (sequencer_.getCurrentSongIndex() + 1)
            << " · " << s.barLength << " bars · " << std::fixed << std::setprecision(1) << s.bpm
            << " BPM]  |  Press SONG PLAY/STOP to start recording!";
        return oss.str();
    }

    if (mode_ == OperatingMode::Playlist) {
        std::ostringstream oss;
        oss << "PLAYLIST [Song " << (sequencer_.getCurrentSongIndex() + 1)
            << " · " << std::fixed << std::setprecision(1) << sequencer_.getBpm() << " BPM]  |  "
            << "HOLD/LOOP: " << (sequencer_.isPlaylistLoop() ? "ON (hands-free loop)" : "OFF (hold pad to play)")
            << "  |  Pads 1-8 = Songs 1-8  |  LOOP/MARK = Hold";
        return oss.str();
    }

    if (sequencer_.isPlaying()) {
        const auto& s = sequencer_.getCurrentSong();
        std::ostringstream oss;
        oss << (sequencer_.isRecording() ? "SONG REC (OVERDUB)" : "SONG PLAY")
            << " [Song " << (sequencer_.getCurrentSongIndex() + 1)
            << " · Bar " << sequencer_.getCurrentMeasure() << "/" << s.barLength
            << " Beat " << sequencer_.getCurrentBeat() << "]  |  "
            << "BPM: " << std::fixed << std::setprecision(1) << s.bpm << "  |  ";
        if (sequencer_.isRecording()) {
            oss << "Tap pads to overdub  |  DELETE+Pad to erase  |  SONG PLAY/STOP to finish";
        } else {
            oss << "LOOP: " << (sequencer_.isSongLoop() ? "ON" : "OFF (1x)")
                << " (press LOOP/MARK to toggle)  |  SONG REC = punch-in Overdub";
        }
        return oss.str();
    }

    if (mode_ == OperatingMode::SamplingStandby) {
        std::ostringstream oss;
        oss << "STANDBY [SMPL " << (recTargetSlot_ + 1) << "]  |  "
            << gradeShortName(samplingGrade_) << " "
            << static_cast<int>(gradeToSampleRate(samplingGrade_) / 1000) << "kHz "
            << (stereoSampling_ ? "ST" : "MONO")
            << " (max " << static_cast<int>(std::round(getMaxRecordSecondsForGrade())) << "s)  |  Press RECORD to start";
        return oss.str();
    }
    if (mode_ == OperatingMode::SamplingRecording) {
        const double recSec = static_cast<double>(recBufL_.size()) / std::max(8000.0, sampleRate_);
        std::ostringstream oss;
        oss << (recArmed_ ? "AUTO-REC ARMED [SMPL " : "RECORDING [SMPL ") << (recTargetSlot_ + 1) << "]  "
            << std::fixed << std::setprecision(1) << recSec << "s / " << recMaxSeconds_ << "s  |  "
            << "Press RECORD or PLAY/STOP to finish";
        return oss.str();
    }
    if (mode_ == OperatingMode::SampleBuffer) {
        auto s = memory_.getSlot(bufferSlot_);
        std::ostringstream oss;
        oss << "BUFFER [SMPL " << (bufferSlot_ + 1) << "]";
        if (s && s->occupied) {
            oss << " (" << std::fixed << std::setprecision(1) << s->durationSeconds() << "s, "
                << static_cast<int>(s->sampleRate / 1000.0) << "kHz " << (s->isStereo ? "ST" : "MONO") << ")";
        }
        oss << "  |  PLAY/STOP: Listen  |  +/-: Browse  |  Bank " << (currentBank_ + 1) << " + PAD ASSIGN";
        return oss.str();
    }
    if (mode_ == OperatingMode::PadAssign) {
        std::ostringstream oss;
        oss << "PAD ASSIGN [SMPL " << (padAssignSlot_ + 1) << "] -> Bank " << (currentBank_ + 1)
            << "  |  Click PAD ASSIGN again & pick PAD (or press PAD 1-8 now)";
        return oss.str();
    }
    if (mode_ == OperatingMode::PadAssignChoosePad) {
        std::ostringstream oss;
        oss << "CHOOSE PAD [SMPL " << (padAssignSlot_ + 1) << "] -> Bank " << (currentBank_ + 1)
            << "  |  Press PAD 1-8 (or PAD ASSIGN again for Auto Pad 1..8)";
        return oss.str();
    }
    if (mode_ == OperatingMode::PadFunctionEdit) {
        const auto& p = pads_[static_cast<size_t>(selectedPad_)];
        auto slot = memory_.getSlot(p.sampleIndex);
        const int maxLen = (slot && slot->occupied) ? slot->numFrames() : 0;
        const double sr  = (slot && slot->occupied && slot->sampleRate > 0.0) ? slot->sampleRate : 32000.0;
        const int effEnd = (p.endSample <= 0 || (maxLen > 0 && p.endSample > maxLen)) ? maxLen : p.endSample;
        const std::string prefix = "Bank " + std::to_string(currentBank_ + 1) +
                                   " Pad " + std::to_string((selectedPad_ % 8) + 1) + "  |  ";

        if (padFuncParam_ == PadFunctionParam::StartPoint) {
            std::ostringstream oss;
            oss << prefix << "START: " << std::fixed << std::setprecision(1)
                << (p.startSample * 1000.0 / sr) << " ms (" << p.startSample << "/" << maxLen
                << " smp)  |  EDIT 1 or +/- (SPECIAL +/- coarse)";
            return oss.str();
        }
        if (padFuncParam_ == PadFunctionParam::EndPoint) {
            const int lenSmp = std::max(0, effEnd - p.startSample);
            std::ostringstream oss;
            oss << prefix << "END: " << std::fixed << std::setprecision(1)
                << (effEnd * 1000.0 / sr) << " ms (Len: " << (lenSmp * 1000.0 / sr)
                << " ms)  |  EDIT 1 or +/- (SPECIAL +/- coarse)";
            return oss.str();
        }
        if (padFuncParam_ == PadFunctionParam::Offset) {
            std::ostringstream oss;
            oss << prefix << "OFFSET: " << p.offsetSamples << " smp ("
                << std::fixed << std::setprecision(2) << (p.offsetSamples * 1000.0 / sr)
                << " ms)  |  +/-";
            return oss.str();
        }
        if (padFuncParam_ == PadFunctionParam::Tuning) {
            std::ostringstream oss;
            oss << prefix << "TUNING: " << (p.tuningSemitones >= 0 ? "+" : "") << p.tuningSemitones
                << " st  |  EDIT 1 or +/-";
            return oss.str();
        }
        if (padFuncParam_ == PadFunctionParam::TriggerGate) {
            return prefix + "TRIGGER/GATE: " + (p.gateMode ? "GATE (plays while held)" : "TRIGGER (one-shot)") +
                   "  |  +/- or EDIT 1 to switch";
        }
        if (padFuncParam_ == PadFunctionParam::Reverse) {
            return prefix + "REVERSE: " + (p.reverse ? "ON" : "OFF") + "  |  +/- or EDIT 1 to switch";
        }
    }

    const auto& fx = getEffectCatalog()[static_cast<size_t>(effects_.getEffectType())];
    const auto& p = pads_[static_cast<size_t>(selectedPad_)];
    auto slot = memory_.getSlot(p.sampleIndex);
    std::ostringstream oss;
    oss << "Bank " << (currentBank_ + 1) << " Pad " << ((selectedPad_ % 8) + 1)
        << " [" << (slot && slot->occupied ? slot->name : "Empty")
        << (p.gateMode ? " · GATE" : "") << "]  |  "
        << "FX: " << fx.name << (effectOn_ ? " (ON)" : " (OFF)")
        << "  |  Song " << (sequencer_.getCurrentSongIndex() + 1)
        << " · BPM: " << std::fixed << std::setprecision(1) << sequencer_.getBpm()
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
    snap.currentMeasure      = sequencer_.getCurrentMeasure();
    snap.currentBeat         = sequencer_.getCurrentBeat();
    snap.arrangerPlaying     = sequencer_.isArrangerPlaying();
    snap.arrangerCurrentStep = sequencer_.getArrangerCurrentStep();

    snap.leds.effectA       = !effectBankB_;
    snap.leds.effectB       = effectBankB_;
    snap.leds.effectOn      = effectOn_;
    snap.leds.padEnable     = (mode_ == OperatingMode::PadEnableAssign);
    snap.leds.songRec       = sequencer_.isRecording();
    snap.leds.songRecArmed  = (songRecArmed_ && !sequencer_.isRecording());
    snap.leds.songPlay      = sequencer_.isPlaying();
    snap.leds.playlist      = (mode_ == OperatingMode::Playlist);
    snap.leds.autoSync      = (mode_ == OperatingMode::AutoSyncMaster ||
                               mode_ == OperatingMode::AutoSyncSlave ||
                               mode_ == OperatingMode::AutoSyncModeChoose);
    snap.leds.peak          = (peakHold_ > 0.88f);
    snap.leds.bank[0]       = (currentBank_ == 0);
    snap.leds.bank[1]       = (currentBank_ == 1);
    snap.leds.bank[2]       = (currentBank_ == 2);
    snap.leds.sourceActive  = sourceActive_;
    if (mode_ == OperatingMode::Playlist) {
        snap.leds.loopMark = sequencer_.isPlaylistLoop();
    } else if (sequencer_.isPlaying() && !sequencer_.isRecording()) {
        snap.leds.loopMark = sequencer_.isSongLoop();
    } else {
        snap.leds.loopMark = pads_[static_cast<size_t>(selectedPad_)].loopPlayback;
    }
    snap.leds.recordStandby = (mode_ == OperatingMode::SamplingStandby ||
                               (mode_ == OperatingMode::SamplingRecording && recArmed_));
    snap.leds.recordActive  = (mode_ == OperatingMode::SamplingRecording && recActive_);
    snap.leds.recordLed     = (snap.leds.recordStandby || snap.leds.recordActive);
    snap.leds.resampleLed   = (mode_ == OperatingMode::ResampleStandby || mode_ == OperatingMode::ResampleRecording);
    snap.leds.padAssignLed  = (mode_ == OperatingMode::PadAssign || mode_ == OperatingMode::PadAssignChoosePad);
    snap.leds.samplePlayLed = isBufferAuditionPlaying();
    snap.leds.padFuncLed    = (mode_ == OperatingMode::PadFunctionSelect || mode_ == OperatingMode::PadFunctionEdit);
    snap.leds.songFuncLed   = (mode_ == OperatingMode::SongFunctionSelect || mode_ == OperatingMode::SongFunctionEdit);
    snap.leds.effectSync    = effectSync_;

    for (const auto& v : voices_) {
        if (v.active && v.padIndex >= 0 && (v.padIndex / kPadsPerBank) == currentBank_) {
            snap.leds.padActive[v.padIndex % kPadsPerBank] = true;
        }
    }

    return snap;
}

// ============================================================================
// 256-Step Song Arranger API (thread-safe) & Offline Song Renderer
// ============================================================================

void SamplerEngine::setArrangerStep(int stepIdx, int songIdx) {
    std::lock_guard<std::mutex> lock(mutex_);
    sequencer_.setArrangerStep(stepIdx, songIdx);
}

int SamplerEngine::getArrangerStep(int stepIdx) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.getArrangerStep(stepIdx);
}

std::array<int, kArrangerSteps> SamplerEngine::getArrangerSteps() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.getArrangerSteps();
}

void SamplerEngine::clearArranger() {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool wasPlaying = sequencer_.isArrangerPlaying();
    sequencer_.clearArranger();
    if (wasPlaying) stopAllVoices();
}

int SamplerEngine::getArrangerUsedCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.getArrangerUsedCount();
}

double SamplerEngine::getArrangerDurationSeconds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.getArrangerDurationSeconds();
}

double SamplerEngine::getSongDurationSeconds(int songIdx) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.getSongDurationSeconds(songIdx);
}

SamplerEngine::SongSummary SamplerEngine::getSongSummary(int songIdx) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const int idx = std::clamp(songIdx, 0, kNumSongs - 1);
    const auto& s = sequencer_.getSong(idx);
    SongSummary sum;
    sum.songIndex       = idx;
    sum.barLength       = s.barLength;
    sum.beatsPerBar     = s.beatsPerBar;
    sum.bpm             = s.bpm;
    sum.eventCount      = static_cast<int>(s.events.size());
    sum.durationSeconds = sequencer_.getSongDurationSeconds(idx);
    return sum;
}

bool SamplerEngine::startArrangerPlayback(int startStep, bool loop) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sequencer_.isPlaying()) {
        sequencer_.stop();
        stopAllVoices();
    }
    songRecArmed_ = false;
    const bool ok = sequencer_.startArrangerPlayback(startStep, loop);
    if (ok) {
        effects_.setBpm(sequencer_.getBpm());
        transientUntilSec_ = 0.0;
    }
    return ok;
}

void SamplerEngine::stopArrangerPlayback() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sequencer_.isArrangerPlaying() || sequencer_.isPlaying()) {
        sequencer_.stop();
        stopAllVoices();
    }
}

void SamplerEngine::setArrangerLoop(bool loop) {
    std::lock_guard<std::mutex> lock(mutex_);
    sequencer_.setArrangerLoop(loop);
}

bool SamplerEngine::isArrangerLoop() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.isArrangerLoop();
}

bool SamplerEngine::isArrangerPlaying() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.isArrangerPlaying();
}

int SamplerEngine::getArrangerCurrentStep() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequencer_.getArrangerCurrentStep();
}

void SamplerEngine::exitPlaylistMode() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sequencer_.isPlaying()) {
        sequencer_.stop();
        stopAllVoices();
    }
    songRecArmed_ = false;
    playlistPadHeld_.fill(false);
    if (mode_ == OperatingMode::Playlist) {
        mode_ = OperatingMode::Normal;
    }
    sequencer_.setPlaylistMode(false);
}

bool SamplerEngine::renderSongOffline(const OfflineRenderSpec& spec,
                                      juce::AudioBuffer<float>& outBuffer,
                                      std::string& errorOut,
                                      std::function<void(float)> progressCb,
                                      std::atomic<bool>* cancelFlag) const {
    // 1. Take a fast, thread-safe snapshot of all engine state so live audio never blocks
    std::array<std::shared_ptr<const SampleSlot>, kMaxSampleSlots> slotsSnap;
    std::array<PadParams, kTotalPads> padsSnap;
    std::array<SongData, kNumSongs> songsSnap;
    std::array<int, kArrangerSteps> arrSnap{};
    EffectType fxTypeSnap = EffectType::Reverb;
    bool fxOnSnap = false;
    bool fxSyncSnap = false;
    float fxEdit1Snap = 0.5f;
    float fxEdit2Snap = 0.5f;
    float outLevelSnap = 0.85f;
    bool dac18Snap = true;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (int i = 0; i < kMaxSampleSlots; ++i) {
            slotsSnap[static_cast<size_t>(i)] = memory_.getSlot(i);
        }
        padsSnap = pads_;
        for (int i = 0; i < kNumSongs; ++i) {
            songsSnap[static_cast<size_t>(i)] = sequencer_.getSong(i);
            songsSnap[static_cast<size_t>(i)].clickVolume = 0; // Never bake metronome click into export!
        }
        arrSnap = sequencer_.getArrangerSteps();
        fxTypeSnap  = effects_.getEffectType();
        fxOnSnap    = effectOn_;
        fxSyncSnap  = effectSync_;
        fxEdit1Snap = effects_.getEdit1();
        fxEdit2Snap = effects_.getEdit2();
        outLevelSnap = outputLevel_;
        dac18Snap    = vintageDac18Bit_;
    }

    const double sr = std::clamp(spec.sampleRate, 8000.0, 96000.0);
    const double tailSec = std::clamp(spec.tailSeconds, 0.0, 10.0);

    // 2. Build offline Sequencer configured for either 256-step Arranger or Single Song
    Sequencer offSeq;
    offSeq.prepare(sr);
    for (int i = 0; i < kNumSongs; ++i) {
        offSeq.getSong(i) = songsSnap[static_cast<size_t>(i)];
    }

    double songDurSec = 0.0;
    if (spec.useArranger) {
        offSeq.setArrangerSteps(arrSnap);
        if (offSeq.getArrangerUsedCount() <= 0) {
            errorOut = "Song Arranger is empty. Add at least one step (right-click a step to pick SONG 1-8).";
            return false;
        }
        songDurSec = offSeq.getArrangerDurationSeconds();
        if (!offSeq.startArrangerPlayback(0, false)) {
            errorOut = "Failed to start offline Arranger render.";
            return false;
        }
    } else {
        const int sIdx = std::clamp(spec.songIndex, 0, kNumSongs - 1);
        offSeq.selectSong(sIdx);
        songDurSec = offSeq.getSongDurationSeconds(sIdx);
        offSeq.startPlayback(false, false);
    }

    const int64_t songFrames = std::max<int64_t>(1, static_cast<int64_t>(std::ceil(songDurSec * sr)));
    const int64_t tailFrames = static_cast<int64_t>(std::round(tailSec * sr));
    const int64_t totalFrames64 = songFrames + tailFrames;
    // Cap at 60 minutes to guard against accidental huge allocation
    if (totalFrames64 <= 0 || totalFrames64 > static_cast<int64_t>(sr * 3600.0)) {
        errorOut = "Song duration exceeds maximum export limit (60 minutes).";
        return false;
    }
    const int totalFrames = static_cast<int>(totalFrames64);

    // 3. Local voice bank + local EffectsProcessor (exact parity with live SamplerEngine::processAudio)
    std::array<Voice, kMaxVoicesMono> offVoices;
    uint64_t offVoiceCounter = 0;

    auto offActiveVoiceSlots = [&]() -> int {
        int c = 0;
        for (const auto& v : offVoices) if (v.active) c += (v.isStereo ? 2 : 1);
        return c;
    };

    auto offAllocateVoice = [&](int globalPadIdx, uint8_t velocity) {
        if (globalPadIdx < 0 || globalPadIdx >= kTotalPads) return;
        const auto& p = padsSnap[static_cast<size_t>(globalPadIdx)];
        if (p.sampleIndex < 0 || p.sampleIndex >= kMaxSampleSlots) return;
        const auto& sample = slotsSnap[static_cast<size_t>(p.sampleIndex)];
        if (!sample || !sample->occupied || sample->numFrames() <= 0) return;

        for (auto& v : offVoices) {
            if (v.active && v.padIndex == globalPadIdx) v.active = false;
        }

        const int neededSlots = sample->isStereo ? 2 : 1;
        while (offActiveVoiceSlots() + neededSlots > kMaxVoicesMono) {
            int oldestIdx = -1;
            uint64_t oldestAge = UINT64_MAX;
            for (int i = 0; i < kMaxVoicesMono; ++i) {
                if (offVoices[static_cast<size_t>(i)].active && offVoices[static_cast<size_t>(i)].age < oldestAge) {
                    oldestAge = offVoices[static_cast<size_t>(i)].age;
                    oldestIdx = i;
                }
            }
            if (oldestIdx < 0) break;
            offVoices[static_cast<size_t>(oldestIdx)].active = false;
        }

        int freeIdx = -1;
        for (int i = 0; i < kMaxVoicesMono; ++i) {
            if (!offVoices[static_cast<size_t>(i)].active) {
                freeIdx = i;
                break;
            }
        }
        if (freeIdx < 0) return;

        const int totalSampleFrames = sample->numFrames();
        const int sFrame = std::clamp(p.startSample + p.offsetSamples, 0, std::max(0, totalSampleFrames - 1));
        const int eFrame = (p.endSample <= 0 || p.endSample > totalSampleFrames)
                               ? totalSampleFrames
                               : std::clamp(p.endSample, sFrame + 1, totalSampleFrames);

        const float pan01 = (static_cast<float>(p.pan) + 15.0f) / 30.0f;
        const float lvl   = static_cast<float>(p.level) / 100.0f;
        const float velG  = 0.30f + 0.70f * (static_cast<float>(velocity) / 127.0f);

        Voice& v = offVoices[static_cast<size_t>(freeIdx)];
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
        v.age        = ++offVoiceCounter;
        v.sample     = sample;
    };

    offSeq.setPadCallback([&](int padIdx, uint8_t vel, bool isNoteOn) {
        if (isNoteOn) {
            offAllocateVoice(padIdx, vel);
        } else {
            for (auto& v : offVoices) {
                if (v.active && v.padIndex == padIdx && v.gateMode) {
                    v.active = false;
                }
            }
        }
    });

    EffectsProcessor offFx;
    offFx.prepare(sr);
    offFx.setEffectType(fxTypeSnap);
    offFx.setEnabled(spec.includeFx && fxOnSnap);
    offFx.setSyncEnabled(fxSyncSnap);
    offFx.setEdit1(fxEdit1Snap);
    offFx.setEdit2(fxEdit2Snap);
    offFx.setBpm(offSeq.getBpm());

    juce::AudioBuffer<float> stereoBuf(2, totalFrames);
    stereoBuf.clear();
    float* outL = stereoBuf.getWritePointer(0);
    float* outR = stereoBuf.getWritePointer(1);

    const float outGainLin = outLevelSnap * 1.25f;
    const bool useDac18 = spec.includeVintageDac && dac18Snap;
    float peakVal = 0.0f;

    // 4. Sample-accurate offline render loop
    for (int f = 0; f < totalFrames; ++f) {
        if ((f & 4095) == 0) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                errorOut = "Export canceled by user.";
                return false;
            }
            if (progressCb) {
                progressCb(static_cast<float>(f) / static_cast<float>(totalFrames));
            }
            offFx.setBpm(offSeq.getBpm());
        }

        if (offSeq.isPlaying()) {
            (void)offSeq.processSample();
            // After song finishes, release any looping voices so the tail decays cleanly
            if (!offSeq.isPlaying()) {
                for (auto& v : offVoices) {
                    if (v.active && v.looping) v.looping = false;
                }
            }
        }

        float fxBusL = 0.0f, fxBusR = 0.0f;
        float dryBusL = 0.0f, dryBusR = 0.0f;

        for (auto& v : offVoices) {
            if (!v.active || !v.sample || !v.sample->occupied) continue;

            double pitchMul = 1.0;
            bool voiceFxEnabled = false;
            if (v.padIndex >= 0 && v.padIndex < kTotalPads) {
                const auto& p = padsSnap[static_cast<size_t>(v.padIndex)];
                const double semis = static_cast<double>(p.tuningSemitones) + static_cast<double>(p.tuningCents) / 100.0;
                pitchMul = std::pow(2.0, semis / 12.0);
                voiceFxEnabled = p.effectEnabled;
            }
            const double step = (v.sample->sampleRate / sr) * pitchMul;
            const int sampleFrames = v.sample->numFrames();
            const int i0 = std::clamp(static_cast<int>(v.playPos), 0, sampleFrames - 1);
            const int i1 = std::clamp(i0 + 1, 0, sampleFrames - 1);
            const float frac = static_cast<float>(v.playPos - std::floor(v.playPos));

            const float* ch0 = v.sample->audio.getReadPointer(0);
            const float* ch1 = (v.sample->numChannels() > 1) ? v.sample->audio.getReadPointer(1) : ch0;
            const float sL = (ch0[i0] + frac * (ch0[i1] - ch0[i0])) * v.gainL;
            const float sR = (ch1[i0] + frac * (ch1[i1] - ch1[i0])) * v.gainR;

            if (voiceFxEnabled) {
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

        offFx.processSample(fxBusL, fxBusR);

        const float mixL = SampleMemory::process18BitDAC((dryBusL + fxBusL) * outGainLin, useDac18);
        const float mixR = SampleMemory::process18BitDAC((dryBusR + fxBusR) * outGainLin, useDac18);

        outL[f] = mixL;
        outR[f] = mixR;
        peakVal = std::max(peakVal, std::max(std::abs(mixL), std::abs(mixR)));
    }

    // 5. Optional peak normalization to -0.3 dBFS (0.96605) & final hard clip safety
    float gainNorm = 1.0f;
    if (spec.normalize && peakVal > 1e-5f) {
        gainNorm = 0.96605f / peakVal;
    }

    if (spec.mono) {
        outBuffer.setSize(1, totalFrames, false, false, true);
        float* m = outBuffer.getWritePointer(0);
        for (int f = 0; f < totalFrames; ++f) {
            m[f] = std::clamp(0.5f * (outL[f] + outR[f]) * gainNorm, -1.0f, 1.0f);
        }
    } else {
        outBuffer.setSize(2, totalFrames, false, false, true);
        float* dL = outBuffer.getWritePointer(0);
        float* dR = outBuffer.getWritePointer(1);
        for (int f = 0; f < totalFrames; ++f) {
            dL[f] = std::clamp(outL[f] * gainNorm, -1.0f, 1.0f);
            dR[f] = std::clamp(outR[f] * gainNorm, -1.0f, 1.0f);
        }
    }

    if (progressCb) progressCb(1.0f);
    return true;
}

} // namespace k77
