#pragma once
#include "Types.h"
#include "SampleMemory.h"
#include "EffectsProcessor.h"
#include "Sequencer.h"
#include "SmartMediaStore.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace k77 {

class SamplerEngine {
public:
    SamplerEngine();

    void prepare(double sampleRate, int maxBlockSize);
    void processAudio(const float* const* inChannels, int numInCh,
                      float* const* outChannels, int numOutCh,
                      int numSamples,
                      const juce::MidiBuffer& incomingMidi);

    // Hardware Controls (UI thread -> thread-safe via engine lock)
    void pressButton(const std::string& id);
    void releaseButton(const std::string& id);
    void pressPad(int padInBank0to7, uint8_t velocity = 115);
    void releasePad(int padInBank0to7);
    void pressSourcePad();
    void releaseSourcePad();
    void pressLoopMark();
    void releaseLoopMark();

    void setEffectDial(int pos0to10);
    void setEdit1Wheel(float norm01);
    void nudgeEdit1(float delta);
    void setEdit2Knob(float norm01);
    void setOutputKnob(float norm01);
    void setInputKnob(float norm01);

    // Direct MIDI input (from Windows MIDI In or tests)
    void handleMidiMessage(const juce::MidiMessage& msg);

    // Windows utility actions (Import Audio, drag-and-drop, Virtual SmartMedia, toggles)
    bool importWavToPad(const juce::File& file, int padInCurrentBank0to7);
    bool importAudioToGlobalPad(const juce::File& file, int globalPadIdx);
    bool exportSelectedPadToWav(const juce::File& outFile) const;
    bool saveSmartMediaCard(const juce::File& cardFile);
    bool loadSmartMediaCard(const juce::File& cardFile);
    void setActiveCardFile(const juce::File& cardFile);
    juce::File getActiveCardFile() const { return activeCardFile_; }

    void setVintageDac18Bit(bool on) { vintageDac18Bit_ = on; }
    void setExtendedMemory(bool on)  { extendedMemory_ = on; }
    void resetEmpty();
    void resetFactoryDemo();
    void showNotice(const std::string& code6, const std::string& hint, double seconds = 2.0);

    // UI snapshot for 60Hz hardware faceplate & 7-segment display repaint
    HardwareUiSnapshot getSnapshot() const;

    // 256-Step Song Arranger API (thread-safe for floating Song Arranger window)
    struct SongSummary {
        int    songIndex = 0;
        int    barLength = 2;
        int    beatsPerBar = 4;
        double bpm = 120.0;
        int    eventCount = 0;
        double durationSeconds = 4.0;
    };

    struct OfflineRenderSpec {
        bool   useArranger       = true;    // true = 256-step Song Arranger; false = single songIndex
        int    songIndex         = 0;       // 0..7 when useArranger == false
        double sampleRate        = 44100.0; // 32000, 44100, or 48000 Hz
        bool   mono              = false;
        bool   includeFx         = true;
        bool   includeVintageDac = true;
        bool   normalize         = false;   // peak normalize to -0.3 dBFS
        double tailSeconds       = 2.0;     // post-song voice & FX tail
    };

    void   setArrangerStep(int stepIdx, int songIdx);
    int    getArrangerStep(int stepIdx) const;
    std::array<int, kArrangerSteps> getArrangerSteps() const;
    void   clearArranger();
    int    getArrangerUsedCount() const;
    double getArrangerDurationSeconds() const;
    double getSongDurationSeconds(int songIdx) const;
    SongSummary getSongSummary(int songIdx) const;
    bool   startArrangerPlayback(int startStep = 0, bool loop = true);
    void   stopArrangerPlayback();
    void   setArrangerLoop(bool loop);
    bool   isArrangerLoop() const;
    bool   isArrangerPlaying() const;
    int    getArrangerCurrentStep() const;
    void   exitPlaylistMode();

    bool   renderSongOffline(const OfflineRenderSpec& spec,
                             juce::AudioBuffer<float>& outBuffer,
                             std::string& errorOut,
                             std::function<void(float)> progressCb = nullptr,
                             std::atomic<bool>* cancelFlag = nullptr) const;

    // Direct subsystem access for unit tests
    SampleMemory& getMemory() { return memory_; }
    Sequencer& getSequencer() { return sequencer_; }
    EffectsProcessor& getEffects() { return effects_; }
    const PadParams& getPadParams(int globalPadIdx) const { return pads_[static_cast<size_t>(globalPadIdx)]; }
    PadParams& getPadParamsMutable(int globalPadIdx) { return pads_[static_cast<size_t>(globalPadIdx)]; }

private:
    struct Voice {
        bool   active     = false;
        int    padIndex   = -1;
        int    slotIndex  = -1;
        bool   isStereo   = false;
        double playPos    = 0.0;
        double startFrame = 0.0;
        double endFrame   = 0.0;
        bool   reverse    = false;
        bool   looping    = false;
        bool   gateMode   = false;
        bool   fxEnabled  = true;
        float  gainL      = 1.0f;
        float  gainR      = 1.0f;
        float  velocity   = 1.0f;
        uint64_t age      = 0;
        std::shared_ptr<const SampleSlot> sample;
    };

    void triggerPadInternal(int globalPadIdx, uint8_t velocity, bool fromSequencer);
    void releasePadInternal(int globalPadIdx, bool fromSequencer);
    void stopAllVoices();
    void stopVoicesForPad(int globalPadIdx);
    int  activeVoiceSlotCount() const;
    void allocateVoice(int globalPadIdx, uint8_t velocity);

    void finishRecording();
    void applyPadAssignMajorScale(int baseSlot);
    void assignSlotToPadUnlocked(int slotIdx, int globalPadIdx, bool autoAssigned);
    int  findNextFreeSampleSlot() const;
    int  stepOccupiedSlot(int currentSlot, int delta) const;
    int  findNextFreePadInBank(int bankIdx) const;
    double getMaxRecordSecondsForGrade() const;
    void triggerBufferSampleAudition(int slotIdx);
    void stopBufferAudition();
    bool isBufferAuditionPlaying() const;

    void stepValueParameter(int delta);
    void updateEffectSelection();
    void setTransientDisplay(const std::string& code6, const std::string& hint, double seconds = 1.6);
    std::string buildDisplay6Unlocked() const;
    std::string buildStatusHintUnlocked() const;

    mutable std::mutex mutex_;

    SampleMemory     memory_;
    EffectsProcessor effects_;
    Sequencer        sequencer_;

    double sampleRate_    = 44100.0;
    double elapsedSec_    = 0.0;
    uint64_t voiceCounter_= 0;

    std::array<PadParams, kTotalPads> pads_;
    std::array<Voice, kMaxVoicesMono> voices_;

    // Hardware state
    OperatingMode     mode_            = OperatingMode::Normal;
    PadFunctionParam  padFuncParam_    = PadFunctionParam::None;
    SongFunctionParam songFuncParam_   = SongFunctionParam::None;

    int   currentBank_      = 0;      // 0..2
    int   selectedPad_      = 0;      // 0..23
    int   effectDial_       = 0;      // 0..10
    bool  effectBankB_      = false;
    bool  effectOn_         = false;
    bool  effectSync_       = false;
    bool  specialHeld_      = false;
    bool  deleteHeld_       = false;
    bool  tapBpmHeld_       = false;
    bool  loopMarkHeld_     = false;
    bool  songRecArmed_     = false;
    std::array<bool, kPadsPerBank> playlistPadHeld_{};
    bool  sourceActive_     = false;
    bool  sourceFxEnabled_  = true;
    int   sourceMixLevel_   = 80;     // 0..100
    bool  backupToCard_     = false;  // false = INTERNAL, true = DATA CARD
    bool  vintageDac18Bit_  = true;
    bool  extendedMemory_   = false;

    SampleGrade samplingGrade_ = SampleGrade::HiFi_32k;
    bool  stereoSampling_   = false;
    int   autoRecThreshold_ = 0;      // 0=Manual, 1..3=Auto-start sensitivity
    int   midiChannel_      = 0;      // 0=OMNI, 1..16 = specific channel
    int   padAssignSlot_    = 0;
    int   bufferSlot_       = 0;      // Selected recorded sample in Buffer (0..31)
    int   recTargetSlot_    = 0;      // Target slot shown as SMPL 1..32 in Standby
    double recMaxSeconds_   = 30.0;   // Max record duration for current GRADE & RAM
    int   autoSyncMasterPad_= -1;
    int   autoSyncSlavePad_ = -1;
    bool  autoSyncPitchMode_= false;  // false=TimeStretch, true=Pitch
    int   copyTargetSong_   = 1;

    float outputLevel_      = 0.85f;
    float inputGain_        = 0.70f;
    float peakHold_         = 0.0f;

    // Recording / Resampling capture buffer (on audio thread)
    bool  recArmed_         = false;
    bool  recActive_        = false;
    bool  recIsResample_    = false;
    std::vector<float> recBufL_;
    std::vector<float> recBufR_;
    int   lastRecordedSlot_ = -1;

    // Temporary display message
    std::string transientCode_;
    std::string transientHint_;
    double transientUntilSec_ = 0.0;

    // Virtual SmartMedia file
    juce::File activeCardFile_;
};

} // namespace k77
