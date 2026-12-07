#include "Sequencer.h"
#include <algorithm>
#include <cmath>

namespace k77 {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
}

Sequencer::Sequencer() {
    arrangerSteps_.fill(-1);
    loadFactoryDemoSongs();
}

void Sequencer::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
}

void Sequencer::selectSong(int songIdx) {
    currentSong_ = std::clamp(songIdx, 0, kNumSongs - 1);
    if (!playing_) {
        tickPos_ = 0.0;
        lastTick_ = -1;
        currentMeasure_ = 1;
        currentBeat_ = 1;
    }
}

void Sequencer::startPlayback(bool record, bool loopPlayback) {
    arrangerPlaying_ = false;
    arrangerCurrentStep_ = -1;

    auto& song = getCurrentSong();
    const int bpb = std::max(2, song.beatsPerBar);
    playing_ = true;
    recording_ = record;
    songLoop_ = record ? true : loopPlayback;
    tickPos_ = 0.0;
    lastTick_ = -1;
    lastBeatPlayed_ = -1;
    clickEnv_ = 0.0f;
    for (auto& ev : song.events) ev.skipOnce = false;

    if (record && song.preCount > 0) {
        inPreCount_         = true;
        preCountPosTicks_   = 0.0;
        preCountLastBeat_   = -1;
        preCountTotalBeats_ = song.preCount * bpb;
        currentMeasure_     = -song.preCount;
        currentBeat_        = 1;
    } else {
        inPreCount_         = false;
        preCountPosTicks_   = 0.0;
        preCountLastBeat_   = -1;
        preCountTotalBeats_ = 0;
        currentMeasure_     = 1;
        currentBeat_        = 1;
    }
}

void Sequencer::stop() {
    playing_ = false;
    recording_ = false;
    songLoop_ = false;
    inPreCount_ = false;
    arrangerPlaying_ = false;
    arrangerCurrentStep_ = -1;
    tickPos_ = 0.0;
    lastTick_ = -1;
    lastBeatPlayed_ = -1;
    preCountPosTicks_ = 0.0;
    preCountLastBeat_ = -1;
    preCountTotalBeats_ = 0;
    currentMeasure_ = 1;
    currentBeat_ = 1;
    clickEnv_ = 0.0f;
    for (auto& ev : getCurrentSong().events) ev.skipOnce = false;
}

void Sequencer::setRecording(bool record) {
    if (!playing_) return;
    recording_ = record;
    if (record) {
        songLoop_ = true; // Recording/Overdub always loops continuously
    }
}

void Sequencer::setPlaylistMode(bool on) {
    playlistMode_ = on;
    if (!on) {
        playlistLoop_ = false;
        if (arrangerPlaying_) {
            stop();
        }
    }
}

void Sequencer::triggerPlaylistSong(int songIdx) {
    songIdx = std::clamp(songIdx, 0, kNumSongs - 1);
    currentSong_ = songIdx;
    // Authentic ST-224 DJ-style immediate switch from Measure 1 Beat 1
    startPlayback(false, true);
}

void Sequencer::setArrangerStep(int stepIdx, int songIdx) {
    if (stepIdx < 0 || stepIdx >= kArrangerSteps) return;
    if (songIdx < 0 || songIdx >= kNumSongs) {
        arrangerSteps_[static_cast<size_t>(stepIdx)] = -1;
    } else {
        arrangerSteps_[static_cast<size_t>(stepIdx)] = songIdx;
    }
}

int Sequencer::getArrangerStep(int stepIdx) const {
    if (stepIdx < 0 || stepIdx >= kArrangerSteps) return -1;
    return arrangerSteps_[static_cast<size_t>(stepIdx)];
}

void Sequencer::clearArranger() {
    arrangerSteps_.fill(-1);
    if (arrangerPlaying_) {
        stop();
    }
}

int Sequencer::getArrangerLastUsedStep() const {
    for (int i = kArrangerSteps - 1; i >= 0; --i) {
        if (arrangerSteps_[static_cast<size_t>(i)] >= 0) return i;
    }
    return -1;
}

int Sequencer::getArrangerUsedCount() const {
    int count = 0;
    for (int s : arrangerSteps_) {
        if (s >= 0 && s < kNumSongs) ++count;
    }
    return count;
}

double Sequencer::getSongDurationSeconds(int songIdx) const {
    const auto& s = getSong(songIdx);
    const double bpm = std::max(40.0, s.bpm);
    const double beats = static_cast<double>(std::max(1, s.barLength) * std::max(2, s.beatsPerBar));
    return beats * (60.0 / bpm);
}

double Sequencer::getArrangerDurationSeconds() const {
    double total = 0.0;
    for (int s : arrangerSteps_) {
        if (s >= 0 && s < kNumSongs) {
            total += getSongDurationSeconds(s);
        }
    }
    return total;
}

void Sequencer::setArrangerSteps(const std::array<int, kArrangerSteps>& steps) {
    for (int i = 0; i < kArrangerSteps; ++i) {
        const int v = steps[static_cast<size_t>(i)];
        arrangerSteps_[static_cast<size_t>(i)] = (v >= 0 && v < kNumSongs) ? v : -1;
    }
}

bool Sequencer::startArrangerPlayback(int startStep, bool loop) {
    int firstStep = -1;
    const int beginIdx = std::clamp(startStep, 0, kArrangerSteps - 1);
    for (int i = beginIdx; i < kArrangerSteps; ++i) {
        if (arrangerSteps_[static_cast<size_t>(i)] >= 0) {
            firstStep = i;
            break;
        }
    }
    if (firstStep < 0) {
        for (int i = 0; i < beginIdx; ++i) {
            if (arrangerSteps_[static_cast<size_t>(i)] >= 0) {
                firstStep = i;
                break;
            }
        }
    }
    if (firstStep < 0) return false;

    currentSong_         = arrangerSteps_[static_cast<size_t>(firstStep)];
    arrangerPlaying_     = true;
    arrangerLoop_        = loop;
    arrangerCurrentStep_ = firstStep;
    playing_             = true;
    recording_           = false;
    songLoop_            = false;
    inPreCount_          = false;
    tickPos_             = 0.0;
    lastTick_            = -1;
    lastBeatPlayed_      = -1;
    preCountPosTicks_    = 0.0;
    preCountLastBeat_    = -1;
    preCountTotalBeats_  = 0;
    currentMeasure_      = 1;
    currentBeat_         = 1;
    clickEnv_            = 0.0f;
    for (auto& ev : getCurrentSong().events) ev.skipOnce = false;
    return true;
}

void Sequencer::stopArrangerPlayback() {
    if (arrangerPlaying_) {
        stop();
    } else {
        arrangerCurrentStep_ = -1;
    }
}

void Sequencer::setBpm(double bpm) {
    songs_[static_cast<size_t>(currentSong_)].bpm = std::clamp(bpm, 40.0, 250.0);
}

void Sequencer::tapBpm(double nowSeconds) {
    if (tapCount_ > 0 && (nowSeconds - tapTimes_[static_cast<size_t>(tapCount_ - 1)]) > 2.0) {
        tapCount_ = 0;
    }
    if (tapCount_ < 4) {
        tapTimes_[static_cast<size_t>(tapCount_++)] = nowSeconds;
    } else {
        for (int i = 0; i < 3; ++i) tapTimes_[static_cast<size_t>(i)] = tapTimes_[static_cast<size_t>(i + 1)];
        tapTimes_[3] = nowSeconds;
    }
    if (tapCount_ >= 2) {
        double sum = 0.0;
        for (int i = 1; i < tapCount_; ++i) sum += (tapTimes_[static_cast<size_t>(i)] - tapTimes_[static_cast<size_t>(i - 1)]);
        const double avg = sum / static_cast<double>(tapCount_ - 1);
        if (avg > 0.15 && avg < 2.0) {
            setBpm(std::round((60.0 / avg) * 10.0) / 10.0);
        }
    }
}

int64_t Sequencer::applyQuantizeAndSwing(int64_t rawTick, const SongData& song) const {
    int64_t t = rawTick + song.shiftTicks;
    const int64_t total = std::max<int64_t>(kPpqn, song.totalTicks());
    while (t < 0) t += total;
    t %= total;

    const int step = quantizeStepTicks(song.quantize);
    if (step > 1) {
        t = ((t + step / 2) / step) * step;
        t %= total;
    }

    // Apply swing to off-beat 16th/8th subdivisions
    if (song.swingPct > 50) {
        const int swingGrid = (song.quantize == QuantizeMode::Q_8) ? (kPpqn / 2) : (kPpqn / 4);
        const int64_t pairLen = swingGrid * 2;
        const int64_t posInPair = t % pairLen;
        if (std::abs(posInPair - swingGrid) <= swingGrid / 3) {
            const int64_t delay = static_cast<int64_t>(std::round(((song.swingPct - 50.0) / 50.0) * (swingGrid * 0.65)));
            t = (t + delay) % total;
        }
    }
    return t;
}

void Sequencer::recordPadEvent(int padIndex, uint8_t velocity, bool isNoteOn) {
    if (!playing_ || !recording_) return;
    if (getTotalEventCount() >= kMaxSeqEvents) return;

    auto& song = getCurrentSong();
    const int64_t total = std::max<int64_t>(kPpqn, song.totalTicks());
    int64_t tick = 0;
    bool shouldSkipOnce = false;

    if (inPreCount_) {
        // Capture slightly early downbeat hits (within the last 16th-note of pre-count) onto Measure 1 Beat 1!
        const double totalPreTicks = static_cast<double>(preCountTotalBeats_ * kPpqn);
        if (totalPreTicks - preCountPosTicks_ > static_cast<double>(kPpqn / 4)) {
            return;
        }
        tick = 0;
        shouldSkipOnce = true; // Already heard live; don't re-trigger 10ms later at tick 0!
    } else {
        tick = applyQuantizeAndSwing(static_cast<int64_t>(std::round(tickPos_)), song);
        // If quantization/rounding placed the event ahead of the current playhead (within 1 beat, including loop wrap),
        // skip firing it on THIS pass because the user already heard the live pad trigger!
        const int64_t refTick = std::max<int64_t>(0, lastTick_);
        const int64_t forwardDist = (tick - refTick + total) % total;
        if ((tick > lastTick_ && (tick - lastTick_) <= kPpqn) ||
            (forwardDist > 0 && forwardDist <= kPpqn)) {
            shouldSkipOnce = true;
        }
    }

    const int clampedPad = std::clamp(padIndex, 0, kTotalPads - 1);
    const uint8_t clampedVel = std::clamp<uint8_t>(velocity, 1, 127);

    // Avoid stacking duplicate events on the exact same tick & pad
    for (auto& existing : song.events) {
        if (existing.tick == tick && existing.padIndex == clampedPad && existing.isNoteOn == isNoteOn) {
            existing.velocity = clampedVel;
            if (shouldSkipOnce) existing.skipOnce = true;
            return;
        }
    }

    SongEvent ev;
    ev.tick     = tick;
    ev.padIndex = clampedPad;
    ev.velocity = clampedVel;
    ev.isNoteOn = isNoteOn;
    ev.skipOnce = shouldSkipOnce;

    song.events.push_back(ev);
    std::stable_sort(song.events.begin(), song.events.end(),
                     [](const SongEvent& a, const SongEvent& b) { return a.tick < b.tick; });
}

int Sequencer::getTotalEventCount() const {
    int total = 0;
    for (const auto& s : songs_) total += static_cast<int>(s.events.size());
    return total;
}

bool Sequencer::copySong(int srcIdx, int dstIdx) {
    if (srcIdx < 0 || srcIdx >= kNumSongs || dstIdx < 0 || dstIdx >= kNumSongs || srcIdx == dstIdx)
        return false;
    const auto& src = songs_[static_cast<size_t>(srcIdx)];
    auto& dst = songs_[static_cast<size_t>(dstIdx)];
    const int projected = getTotalEventCount() - static_cast<int>(dst.events.size()) + static_cast<int>(src.events.size());
    if (projected > kMaxSeqEvents) return false;
    dst = src;
    return true;
}

void Sequencer::clearSong(int idx) {
    if (idx < 0 || idx >= kNumSongs) return;
    songs_[static_cast<size_t>(idx)].events.clear();
}

int Sequencer::erasePadEventsNearCurrentTick(int padIndex, int64_t windowTicks) {
    if (padIndex < 0 || padIndex >= kTotalPads) return 0;
    auto& song = getCurrentSong();
    const int64_t total = std::max<int64_t>(kPpqn, song.totalTicks());
    const int64_t cur = static_cast<int64_t>(std::llround(tickPos_)) % total;
    const size_t before = song.events.size();

    song.events.erase(
        std::remove_if(song.events.begin(), song.events.end(),
                       [&](const SongEvent& ev) {
                           if (ev.padIndex != padIndex) return false;
                           int64_t diff = std::abs((ev.tick % total) - cur);
                           diff = std::min(diff, total - diff);
                           return diff <= windowTicks;
                       }),
        song.events.end());
    return static_cast<int>(before - song.events.size());
}

int Sequencer::eraseAllPadEventsInCurrentSong(int padIndex) {
    if (padIndex < 0 || padIndex >= kTotalPads) return 0;
    auto& events = getCurrentSong().events;
    const size_t before = events.size();
    events.erase(
        std::remove_if(events.begin(), events.end(),
                       [padIndex](const SongEvent& ev) { return ev.padIndex == padIndex; }),
        events.end());
    return static_cast<int>(before - events.size());
}

void Sequencer::setRealtimeErasePad(int padIndex, bool active) {
    if (padIndex >= 0 && padIndex < kTotalPads) {
        realtimeErasePads_[static_cast<size_t>(padIndex)] = active;
    }
}

void Sequencer::clearRealtimeErasePads() {
    realtimeErasePads_.fill(false);
}

void Sequencer::loadFactoryDemoSongs() {
    for (auto& s : songs_) {
        s = SongData{};
    }

    // Demo Song 1 (index 0): 2-bar 92 BPM classic 90s Boom-Bap groove using Bank 1 pads!
    {
        auto& s = songs_[0];
        s.barLength = 2;
        s.beatsPerBar = 4;
        s.bpm = 92.0;
        s.swingPct = 58;
        s.quantize = QuantizeMode::Q_16;
        auto add = [&](int bar, int step16, int pad, uint8_t vel) {
            SongEvent e;
            e.tick = static_cast<int64_t>(bar) * 4 * kPpqn + static_cast<int64_t>(step16) * (kPpqn / 4);
            e.padIndex = pad;
            e.velocity = vel;
            e.isNoteOn = true;
            s.events.push_back(e);
        };
        for (int b = 0; b < 2; ++b) {
            // Kick (Pad 1 = idx 0)
            add(b, 0, 0, 122);
            add(b, 7, 0, 108);
            add(b, 10, 0, 118);
            if (b == 1) add(b, 14, 0, 98);
            // Snare (Pad 2 = idx 1)
            add(b, 4, 1, 118);
            add(b, 12, 1, 122);
            // Closed Hat (Pad 3 = idx 2) on 8ths
            for (int h = 0; h < 16; h += 2) add(b, h, 2, (h % 4 == 0) ? 95 : 74);
            // Open Hat (Pad 4 = idx 3) on last 16th of bar 2
            if (b == 1) add(b, 14, 3, 88);
            // Sub Bass (Pad 7 = idx 6) + Rhodes Cm9 (Pad 8 = idx 7)
            add(b, 0, 6, 110);
            add(b, 10, 6, 100);
            if (b == 0) add(b, 0, 7, 104);
            if (b == 1) add(b, 6, 7, 94);
        }
        std::stable_sort(s.events.begin(), s.events.end(),
                         [](const SongEvent& a, const SongEvent& b) { return a.tick < b.tick; });
    }

    // Demo Song 2 (index 1): 2-bar 124 BPM Jungle/Breakbeat chop groove
    {
        auto& s = songs_[1];
        s.barLength = 2;
        s.beatsPerBar = 4;
        s.bpm = 124.0;
        s.swingPct = 52;
        auto add = [&](int bar, int step16, int pad, uint8_t vel) {
            SongEvent e;
            e.tick = static_cast<int64_t>(bar) * 4 * kPpqn + static_cast<int64_t>(step16) * (kPpqn / 4);
            e.padIndex = pad;
            e.velocity = vel;
            e.isNoteOn = true;
            s.events.push_back(e);
        };
        for (int b = 0; b < 2; ++b) {
            add(b, 0, 0, 124);
            add(b, 6, 0, 112);
            add(b, 10, 0, 116);
            add(b, 4, 4, 112);  // Clap
            add(b, 12, 1, 120); // Snare
            add(b, 15, 5, 92);  // Rimshot ghost
            for (int h = 0; h < 16; h += 2) add(b, h, 2, 85);
            if (b == 0) add(b, 0, 8, 100);  // Bank 2 Rhodes F13
            if (b == 1) add(b, 8, 9, 98);   // Bank 2 Brass Hit
        }
        std::stable_sort(s.events.begin(), s.events.end(),
                         [](const SongEvent& a, const SongEvent& b) { return a.tick < b.tick; });
    }
}

void Sequencer::handleMidiClockTick(double nowSeconds) {
    if (!midiClockSync_) return;
    if (lastClockTime_ > 0.0) {
        const double dt = nowSeconds - lastClockTime_;
        // 24 MIDI clock pulses per quarter note
        if (dt > 0.002 && dt < 0.2) {
            const double instBpm = 60.0 / (dt * 24.0);
            const double cur = getBpm();
            setBpm(cur * 0.85 + instBpm * 0.15);
        }
    }
    lastClockTime_ = nowSeconds;
}

void Sequencer::handleMidiStart() {
    if (midiClockSync_) startPlayback(false);
}

void Sequencer::handleMidiStop() {
    if (midiClockSync_) stop();
}

void Sequencer::handleMidiContinue() {
    if (midiClockSync_) playing_ = true;
}

void Sequencer::handleMidiSongPosition(int sixteenthNotes) {
    if (!midiClockSync_) return;
    tickPos_ = static_cast<double>(sixteenthNotes * (kPpqn / 4));
    lastTick_ = static_cast<int64_t>(tickPos_) - 1;
}

void Sequencer::triggerClick(bool accented) {
    clickEnv_   = 1.0f;
    clickGain_  = accented ? 1.0f : 0.45f;
    clickPhase_ = 0.0;
    clickFreq_  = accented ? 1760.0 : 1046.5; // High A6 (LOUD) on Beat 1, softer C6 on Beats 2..4
}

void Sequencer::fireEventsInTickRange(int64_t fromTick, int64_t toTick) {
    auto& events = getCurrentSong().events;

    bool anyErase = false;
    for (bool b : realtimeErasePads_) {
        if (b) { anyErase = true; break; }
    }
    if (anyErase) {
        events.erase(
            std::remove_if(events.begin(), events.end(),
                           [&](const SongEvent& ev) {
                               return ev.tick > fromTick && ev.tick <= toTick &&
                                      ev.padIndex >= 0 && ev.padIndex < kTotalPads &&
                                      realtimeErasePads_[static_cast<size_t>(ev.padIndex)];
                           }),
            events.end());
    }

    if (!padCallback_) return;
    for (auto& ev : events) {
        if (ev.tick > fromTick && ev.tick <= toTick) {
            if (ev.skipOnce) {
                ev.skipOnce = false;
                continue;
            }
            padCallback_(ev.padIndex, ev.velocity, ev.isNoteOn);
        }
    }
}

float Sequencer::processSample() {
    auto renderClick = [&]() -> float {
        const auto& s = getCurrentSong();
        if (clickEnv_ > 0.0005f && s.clickVolume > 0) {
            clickPhase_ += kTwoPi * clickFreq_ / sampleRate_;
            const float out = static_cast<float>(std::sin(clickPhase_)) * clickEnv_ * clickGain_ *
                              (s.clickVolume / 10.0f) * 0.50f;
            clickEnv_ *= static_cast<float>(std::exp(-1.0 / (sampleRate_ * 0.016)));
            return out;
        }
        return 0.0f;
    };

    if (!playing_) return renderClick();

    const auto& song = getCurrentSong();
    const int bpb = std::max(2, song.beatsPerBar);
    const double ticksPerSample = (song.bpm / 60.0) * kPpqn / sampleRate_;

    // Phase 1: Forward-counting Pre-Count (-1.1, -1.2, -1.3, -1.4 -> exact transition to 1.1!)
    bool justExitedPreCount = false;
    if (inPreCount_) {
        const double totalPreTicks = static_cast<double>(preCountTotalBeats_ * kPpqn);
        if (preCountPosTicks_ < totalPreTicks) {
            const int beatIdx = static_cast<int>(std::floor(preCountPosTicks_ / kPpqn));
            if (beatIdx < preCountTotalBeats_ && beatIdx != preCountLastBeat_) {
                preCountLastBeat_ = beatIdx;
                const int beatInBar = (beatIdx % bpb) + 1;
                const int barsRemaining = std::max(1, song.preCount - (beatIdx / bpb));
                currentMeasure_ = -barsRemaining;
                currentBeat_    = beatInBar;
                if (song.clickVolume > 0) {
                    triggerClick(beatInBar == 1); // Beat 1 LOUD, Beats 2..4 softer!
                }
            }
            preCountPosTicks_ += ticksPerSample;
            return renderClick();
        }

        // Exact sample transition from Pre-Count into Measure 1, Beat 1 (preserving sub-sample phase!)
        const double overflow = preCountPosTicks_ - totalPreTicks;
        inPreCount_ = false;
        tickPos_ = overflow;
        lastTick_ = -1;
        lastBeatPlayed_ = -1;
        justExitedPreCount = true;
    }

    // Phase 2: Main Song Timeline (Measure 1 Beat 1 onward)
    const int64_t total = std::max<int64_t>(kPpqn, song.totalTicks());
    if (!justExitedPreCount && lastTick_ >= 0) {
        tickPos_ += ticksPerSample;
    }

    int64_t curTick = static_cast<int64_t>(std::floor(tickPos_));

    if (curTick >= total) {
        // Fire remaining events up to end of song
        fireEventsInTickRange(lastTick_, total - 1);

        if (arrangerPlaying_) {
            // Advance to the next populated step in the 256-step Song Arranger
            int nextStep = -1;
            for (int i = arrangerCurrentStep_ + 1; i < kArrangerSteps; ++i) {
                if (arrangerSteps_[static_cast<size_t>(i)] >= 0) {
                    nextStep = i;
                    break;
                }
            }
            if (nextStep < 0 && arrangerLoop_) {
                for (int i = 0; i < kArrangerSteps; ++i) {
                    if (arrangerSteps_[static_cast<size_t>(i)] >= 0) {
                        nextStep = i;
                        break;
                    }
                }
            }
            if (nextStep >= 0) {
                const double oldBpm = std::max(40.0, song.bpm);
                arrangerCurrentStep_ = nextStep;
                currentSong_ = arrangerSteps_[static_cast<size_t>(nextStep)];
                auto& nextSong = getCurrentSong();
                for (auto& ev : nextSong.events) ev.skipOnce = false;
                // Scale sub-sample overflow proportionally if the next Song has a different BPM
                const double overflowTicks = tickPos_ - static_cast<double>(total);
                tickPos_ = overflowTicks * (std::max(40.0, nextSong.bpm) / oldBpm);
                lastTick_ = -1;
                lastBeatPlayed_ = -1;
                curTick = static_cast<int64_t>(std::floor(tickPos_));
            } else {
                stop();
                return renderClick();
            }
        } else if (recording_ || playlistMode_ || songLoop_) {
            // Authentic ST-224 end-of-song rules:
            // - SONG REC (Overdub): always loops continuously
            // - PLAYLIST: loops seamlessly while pad is held (Option A) or while LOOP/MARK Hold is ON
            // - SONG PLAY: loops only when Song Loop (LOOP/MARK) is active; otherwise plays once and stops!
            tickPos_ -= static_cast<double>(total);
            lastTick_ = -1;
            lastBeatPlayed_ = -1;
            curTick = static_cast<int64_t>(std::floor(tickPos_));
        } else {
            stop();
            return renderClick();
        }
    }

    if (curTick > lastTick_) {
        fireEventsInTickRange(lastTick_, curTick);
        const int64_t curBeatTotal = curTick / kPpqn;
        if (curBeatTotal != lastBeatPlayed_) {
            lastBeatPlayed_ = curBeatTotal;
            const int curBpb = std::max(2, getCurrentSong().beatsPerBar);
            currentMeasure_ = static_cast<int>(curBeatTotal / curBpb) + 1;
            currentBeat_    = static_cast<int>(curBeatTotal % curBpb) + 1;
            if (recording_ && getCurrentSong().clickVolume > 0) {
                triggerClick(currentBeat_ == 1); // Beat 1 LOUD (1.1, 2.1, 3.1...), Beats 2..4 softer!
            }
        }
        lastTick_ = curTick;
    }

    return renderClick();
}

} // namespace k77
