#pragma once
#include "Types.h"
#include <array>
#include <functional>
#include <vector>

namespace k77 {

class Sequencer {
public:
    using PadTriggerCallback = std::function<void(int padIndex, uint8_t velocity, bool isNoteOn)>;

    Sequencer();

    void prepare(double sampleRate);
    void setPadCallback(PadTriggerCallback cb) { padCallback_ = std::move(cb); }

    // Transport & Song selection
    void selectSong(int songIdx);
    int  getCurrentSongIndex() const { return currentSong_; }
    SongData& getCurrentSong() { return songs_[static_cast<size_t>(currentSong_)]; }
    const SongData& getCurrentSong() const { return songs_[static_cast<size_t>(currentSong_)]; }
    SongData& getSong(int idx) { return songs_[static_cast<size_t>(std::clamp(idx, 0, kNumSongs - 1))]; }
    const SongData& getSong(int idx) const { return songs_[static_cast<size_t>(std::clamp(idx, 0, kNumSongs - 1))]; }

    void startPlayback(bool record, bool loopPlayback = false);
    void stop();
    void setRecording(bool record);
    void setSongLoop(bool loop) { songLoop_ = loop; }
    bool isSongLoop() const { return songLoop_; }
    bool isPlaying() const { return playing_; }
    bool isRecording() const { return recording_; }
    bool isInPreCount() const { return inPreCount_; }

    // Playlist mode: pads 1..8 trigger songs 1..8 immediately; playlistLoop = Hold/Loop mode
    void setPlaylistMode(bool on);
    bool isPlaylistMode() const { return playlistMode_; }
    void setPlaylistLoop(bool loop) { playlistLoop_ = loop; }
    bool isPlaylistLoop() const { return playlistLoop_; }
    void triggerPlaylistSong(int songIdx);

    // 256-Step Song Arranger (extended Playlist chain sequencer)
    void   setArrangerStep(int stepIdx, int songIdx); // songIdx: -1 = empty, 0..7 = Song 1..8
    int    getArrangerStep(int stepIdx) const;
    void   clearArranger();
    int    getArrangerLastUsedStep() const;
    int    getArrangerUsedCount() const;
    double getSongDurationSeconds(int songIdx) const;
    double getArrangerDurationSeconds() const;
    const std::array<int, kArrangerSteps>& getArrangerSteps() const { return arrangerSteps_; }
    void   setArrangerSteps(const std::array<int, kArrangerSteps>& steps);
    bool   startArrangerPlayback(int startStep = 0, bool loop = true);
    void   stopArrangerPlayback();
    bool   isArrangerPlaying() const { return arrangerPlaying_; }
    void   setArrangerLoop(bool loop) { arrangerLoop_ = loop; }
    bool   isArrangerLoop() const { return arrangerLoop_; }
    int    getArrangerCurrentStep() const { return arrangerCurrentStep_; }

    // Tempo & Tap BPM
    void   setBpm(double bpm);
    double getBpm() const { return songs_[static_cast<size_t>(currentSong_)].bpm; }
    void   tapBpm(double nowSeconds);

    // Real-time event recording from pad/MIDI presses
    void recordPadEvent(int padIndex, uint8_t velocity, bool isNoteOn);

    // Song management (COPY, DELETE, real-time note erase, capacity)
    int  getTotalEventCount() const;
    bool copySong(int srcIdx, int dstIdx);
    void clearSong(int idx);
    int  erasePadEventsNearCurrentTick(int padIndex, int64_t windowTicks = kPpqn / 4);
    int  eraseAllPadEventsInCurrentSong(int padIndex);
    void setRealtimeErasePad(int padIndex, bool active);
    void clearRealtimeErasePads();
    void loadFactoryDemoSongs();

    // MIDI Clock sync
    void setMidiClockSync(bool enable) { midiClockSync_ = enable; }
    bool isMidiClockSync() const { return midiClockSync_; }
    void handleMidiClockTick(double nowSeconds);
    void handleMidiStart();
    void handleMidiStop();
    void handleMidiContinue();
    void handleMidiSongPosition(int sixteenthNotes);

    // Current position readout (1-based measure & beat)
    int getCurrentMeasure() const { return currentMeasure_; }
    int getCurrentBeat() const { return currentBeat_; }

    // Advance sequencer by 1 audio sample and return metronome click audio (mono)
    float processSample();

private:
    int64_t applyQuantizeAndSwing(int64_t rawTick, const SongData& song) const;
    void fireEventsInTickRange(int64_t fromTick, int64_t toTick);
    void triggerClick(bool accented);

    std::array<SongData, kNumSongs>        songs_;
    std::array<int, kArrangerSteps>        arrangerSteps_{};
    std::array<bool, kTotalPads>           realtimeErasePads_{};
    int    currentSong_   = 0;
    double sampleRate_    = 44100.0;
    bool   playing_       = false;
    bool   recording_     = false;
    bool   songLoop_      = false;
    bool   inPreCount_    = false;
    bool   playlistMode_  = false;
    bool   playlistLoop_  = false;
    bool   arrangerPlaying_     = false;
    bool   arrangerLoop_        = true;
    int    arrangerCurrentStep_ = -1;

    double  tickPos_            = 0.0;
    int64_t lastTick_           = -1;
    int64_t lastBeatPlayed_     = -1;
    double  preCountPosTicks_   = 0.0;
    int     preCountLastBeat_   = -1;
    int     preCountTotalBeats_ = 0;

    int currentMeasure_   = 1;
    int currentBeat_      = 1;

    // Metronome click synth state
    float  clickEnv_      = 0.0f;
    float  clickGain_     = 1.0f;
    double clickPhase_    = 0.0;
    double clickFreq_     = 1760.0;

    // Tap BPM history
    std::array<double, 4> tapTimes_{};
    int tapCount_         = 0;

    // MIDI Clock
    bool   midiClockSync_ = false;
    double lastClockTime_ = -1.0;

    PadTriggerCallback padCallback_;
};

} // namespace k77
