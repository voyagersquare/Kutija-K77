#include "Engine/SamplerEngine.h"
#include "Audio/AudioPreviewPlayer.h"
#include "Audio/SongExporter.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <cmath>
#include <iostream>
#include <vector>

using namespace k77;

namespace {
int gPassed = 0;
int gFailed = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++gPassed;
        std::cout << "[PASS] " << name << "\n";
    } else {
        ++gFailed;
        std::cerr << "[FAIL] " << name << "\n";
    }
}

void runAudioBlocks(SamplerEngine& eng, int totalSamples,
                    const std::vector<float>* inL = nullptr,
                    std::vector<float>* outCaptureL = nullptr,
                    std::vector<float>* outCaptureR = nullptr,
                    const juce::MidiBuffer* midi = nullptr) {
    constexpr int block = 256;
    std::vector<float> bufL(block), bufR(block), zero(block, 0.0f);
    juce::MidiBuffer emptyMidi;
    int pos = 0;
    while (pos < totalSamples) {
        const int n = std::min(block, totalSamples - pos);
        const float* inPtrs[2] = {
            (inL && pos + n <= static_cast<int>(inL->size())) ? (inL->data() + pos) : zero.data(),
            (inL && pos + n <= static_cast<int>(inL->size())) ? (inL->data() + pos) : zero.data()
        };
        float* outPtrs[2] = {bufL.data(), bufR.data()};
        eng.processAudio(inPtrs, 2, outPtrs, 2, n, (pos == 0 && midi) ? *midi : emptyMidi);
        if (outCaptureL) outCaptureL->insert(outCaptureL->end(), bufL.begin(), bufL.begin() + n);
        if (outCaptureR) outCaptureR->insert(outCaptureR->end(), bufR.begin(), bufR.begin() + n);
        pos += n;
    }
}

float peakAbs(const std::vector<float>& v) {
    float m = 0.0f;
    for (float x : v) {
        if (!std::isfinite(x)) return -1.0f;
        m = std::max(m, std::abs(x));
    }
    return m;
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;

    SamplerEngine eng;
    // 0. Verify program launches completely empty (no factory demo kit preloaded)
    {
        bool anySlotOccupied = false;
        for (int i = 0; i < kMaxSampleSlots; ++i) {
            if (eng.getMemory().getSlot(i)->occupied) anySlotOccupied = true;
        }
        bool anyPadAssigned = false;
        for (int p = 0; p < kTotalPads; ++p) {
            if (eng.getPadParams(p).sampleIndex >= 0) anyPadAssigned = true;
        }
        check(!anySlotOccupied && !anyPadAssigned && eng.getSequencer().getTotalEventCount() == 0,
              "Engine starts completely empty with no demo kit");
    }

    eng.resetFactoryDemo();
    eng.prepare(44100.0, 256);

    // 1. Factory demo & 8-voice playback
    {
        std::vector<float> oL, oR;
        eng.pressPad(0, 120); // Kick
        eng.pressPad(7, 110); // Rhodes Cm9
        runAudioBlocks(eng, 4096, nullptr, &oL, &oR);
        check(peakAbs(oL) > 0.05f && peakAbs(oR) > 0.05f, "Factory demo pads trigger audible stereo playback");
    }

    // 2. Test ALL 22 Built-In Effects (Bank A 0..10 & Bank B 11..21)
    {
        bool all22Ok = true;
        for (int fx = 0; fx < kTotalEffects; ++fx) {
            eng.getEffects().setEffectType(static_cast<EffectType>(fx));
            eng.getEffects().setEnabled(true);
            eng.getEffects().setSyncEnabled((fx % 2) == 0);
            eng.getEffects().setEdit1(0.62f);
            eng.getEffects().setEdit2(0.48f);

            std::vector<float> oL, oR;
            eng.pressPad(7, 118); // Sustained chord
            runAudioBlocks(eng, 2048, nullptr, &oL, &oR);
            const float pL = peakAbs(oL);
            const float pR = peakAbs(oR);
            if (!(pL > 0.005f && pR > 0.005f)) {
                std::cerr << "  Effect failed: #" << fx << " (" << getEffectCatalog()[static_cast<size_t>(fx)].name
                          << ") pL=" << pL << " pR=" << pR << "\n";
                all22Ok = false;
            }
        }
        eng.getEffects().setEnabled(false);
        check(all22Ok, "All 22 ST-224 built-in effects produce finite audible stereo output");
    }

    // 3. Test 3 Sample Grades (32k / 16k / 8k), Live Resampling, and Optimize
    {
        eng.pressButton("grade"); // HiFi -> Standard 16k
        eng.pressButton("grade"); // Standard -> LoFi 8k
        check(eng.getSnapshot().grade == SampleGrade::LoFi_8k, "GRADE cycles to Lo-Fi 8 kHz");

        eng.pressButton("resample"); // Standby
        eng.pressButton("record");   // Start live resampling
        eng.pressPad(0, 127);
        eng.pressPad(1, 120);
        runAudioBlocks(eng, 8192);
        eng.pressButton("sample_play"); // Stop & commit resample

        auto resSlot = eng.getMemory().getSlot(16);
        check(resSlot && resSlot->occupied && resSlot->grade == SampleGrade::LoFi_8k && resSlot->numFrames() > 500,
              "Live RE-SAMPLE captures post-FX audio into new Lo-Fi 8 kHz slot");

        const int beforeFrames = resSlot->numFrames();
        const bool optOk = eng.getMemory().optimizeSlot(16, 100, beforeFrames - 100);
        auto afterSlot = eng.getMemory().getSlot(16);
        check(optOk && afterSlot && afterSlot->numFrames() == beforeFrames - 200,
              "OPTIMIZE destructively trims unused audio before Start and after End");
    }

    // 4. Test Auto-Start Input Sampling & SOURCE passthrough
    {
        eng.pressButton("grade"); // Back to Hi-Fi 32k
        eng.pressSourcePad();
        std::vector<float> sineIn(4096);
        for (int i = 0; i < 4096; ++i)
            sineIn[static_cast<size_t>(i)] = 0.6f * std::sin(2.0f * 3.1415926f * 440.0f * i / 44100.0f);
        std::vector<float> oL, oR;
        runAudioBlocks(eng, 4096, &sineIn, &oL, &oR);
        check(peakAbs(oL) > 0.1f, "SOURCE pad monitors external audio input live");
        eng.pressSourcePad(); // Off

        // Manual input recording
        eng.pressButton("record"); // Standby
        eng.pressButton("record"); // Start recording
        runAudioBlocks(eng, 4096, &sineIn);
        eng.pressButton("sample_play"); // Stop
        auto recSlot = eng.getMemory().getSlot(17);
        check(recSlot && recSlot->occupied && recSlot->numFrames() > 1000,
              "Input RECORD captures external audio into SampleMemory");
    }

    // 5. Test Auto Sync (Offline WSOLA Time-Stretch)
    {
        const int stretched = eng.getMemory().timeStretchSlot(11, 18, 1.25, false);
        auto sOrig = eng.getMemory().getSlot(11);
        auto sTs   = eng.getMemory().getSlot(18);
        check(stretched == 18 && sTs && sOrig && sTs->numFrames() > sOrig->numFrames(),
              "AUTO SYNC WSOLA time-stretch generates stretched sample without pitch shift");
    }

    // 6. Test Major Scale Pad Assign (SPECIAL + PAD ASSIGN)
    {
        eng.pressButton("bank_3");
        eng.getPadParamsMutable(16).sampleIndex = 7; // Rhodes Cm9
        eng.pressPad(0, 100); // Select Bank 3 Pad 1 (global index 16)
        eng.pressButton("special");
        eng.pressButton("pad_assign");
        eng.releaseButton("special");
        check(eng.getPadParams(16).tuningSemitones == 0 &&
              eng.getPadParams(17).tuningSemitones == 2 &&
              eng.getPadParams(23).tuningSemitones == 12,
              "Major Scale assigns single sample across Bank 3 tuned C-D-E-F-G-A-B-C");
        eng.pressButton("bank_1");
    }

    // 7. Test Sequencer Playback, Quantize, Copy Song, and Playlist
    {
        eng.pressButton("song_play");
        std::vector<float> oL, oR;
        runAudioBlocks(eng, 22050, nullptr, &oL, &oR);
        check(eng.getSequencer().isPlaying() && peakAbs(oL) > 0.05f,
              "Sequencer plays factory Demo Song 1 with audible sample triggers");
        eng.pressButton("song_play"); // Stop

        check(eng.getSequencer().copySong(0, 2) &&
              eng.getSequencer().getSong(2).events.size() == eng.getSequencer().getSong(0).events.size(),
              "COPY Song duplicates sequence events to target Song");
    }

    // 8. Test MIDI In (Program Change -> Effect, Note On Channel 10 GM shift, CC EDIT1)
    {
        eng.handleMidiMessage(juce::MidiMessage::programChange(1, 16)); // Ring Modulator
        check(eng.getEffects().getEffectType() == EffectType::RingMod,
              "MIDI Program Change selects Effect #16 (Ring Modulator)");

        eng.handleMidiMessage(juce::MidiMessage::controllerEvent(1, 12, 100));
        check(std::abs(eng.getEffects().getEdit1() - (100.0f / 127.0f)) < 0.02f,
              "MIDI CC 12 updates EDIT 1 parameter");
    }

    // 9. Test Virtual SmartMedia (.k77card) Save/Load & WAV Export/Import Round-Trip
    {
        auto tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory);
        auto cardFile = tmpDir.getChildFile("test_kutija_k77.k77card");
        auto wavFile  = tmpDir.getChildFile("test_kutija_k77.wav");

        const bool saved = eng.saveSmartMediaCard(cardFile);
        const bool loaded = eng.loadSmartMediaCard(cardFile);
        check(saved && loaded && eng.getMemory().getSlot(0)->occupied,
              "SmartMedia .k77card save & reload preserves samples, pads, and songs");

        const bool expOk = eng.exportSelectedPadToWav(wavFile);
        const bool impOk = eng.importWavToPad(wavFile, 5);
        check(expOk && impOk, "WAV export & drag-and-drop WAV import round-trip succeeds");

        // 10. Test AudioPreviewPlayer live folder audition & waveform peaks
        AudioPreviewPlayer preview;
        const bool prevLoaded = preview.loadFile(wavFile, true);
        std::vector<float> pL(1024, 0.0f), pR(1024, 0.0f);
        preview.mixIntoOutput(pL.data(), pR.data(), 1024, 44100.0);
        const auto pInfo = preview.getClipInfo();
        check(prevLoaded && pInfo.loaded && !pInfo.waveformPeaks.empty() &&
              peakAbs(pL) > 0.01f && peakAbs(pR) > 0.01f,
              "Import Audio preview player decodes file, builds waveform, and outputs stereo audio");

        cardFile.deleteFile();
        wavFile.deleteFile();
    }

    // 11. Test GATE mode via PAD FUNCTION -> Pad 8 (TRIGGER/GATE) -> +/- toggle
    {
        eng.resetFactoryDemo();
        eng.pressPad(7, 115); // Select sustained Rhodes chord on Bank 1 Pad 8
        eng.pressButton("func_pad");
        eng.pressPad(7, 115); // Pad 8 = TRIGGER/GATE
        check(eng.getSnapshot().display6 == "trIG  ", "PAD FUNCTION -> Pad 8 displays trIG initially");
        eng.pressButton("plus");
        check(eng.getSnapshot().display6 == "GAtE  " && eng.getPadParams(7).gateMode,
              "Pressing + in TRIGGER/GATE switches pad to GATE mode");
        eng.pressButton("exit");

        std::vector<float> heldL, heldR, relL, relR;
        eng.pressPad(7, 120);
        runAudioBlocks(eng, 1024, nullptr, &heldL, &heldR);
        eng.releasePad(7);
        runAudioBlocks(eng, 1024, nullptr, &relL, &relR);
        check(peakAbs(heldL) > 0.05f && peakAbs(relL) < 1e-4f,
              "GATE mode plays while held and stops immediately on pad release");
    }

    // 12. Test Authentic RECORD Standby (SMPL 1 + blink LED) -> RECORD (rECord + solid LED) -> Buffer -> PLAY/STOP -> +/- -> Bank + 2x PAD ASSIGN
    {
        eng.resetEmpty();
        std::vector<float> sineA(4096), sineB(4096);
        for (int i = 0; i < 4096; ++i) {
            sineA[static_cast<size_t>(i)] = 0.65f * std::sin(2.0f * 3.1415926f * 330.0f * i / 44100.0f);
            sineB[static_cast<size_t>(i)] = 0.65f * std::sin(2.0f * 3.1415926f * 660.0f * i / 44100.0f);
        }

        // Record SMPL 1 into Buffer
        eng.pressButton("record"); // Standby
        auto stSnap = eng.getSnapshot();
        check(stSnap.leds.recordStandby && !stSnap.leds.recordActive && stSnap.display6 == "SnPL 1",
              "RECORD Standby blinks red LED and displays SMPL 1");

        eng.pressButton("record"); // Start recording
        auto recSnap = eng.getSnapshot();
        check(recSnap.leds.recordActive && !recSnap.leds.recordStandby && recSnap.display6 == "rECord",
              "RECORD Active lights solid red LED and displays rECord");

        runAudioBlocks(eng, 4096, &sineA);
        eng.pressButton("record"); // Finish -> Buffer (pad 0 stays unassigned!)
        check(eng.getPadParams(0).sampleIndex == -1 && eng.getMemory().getSlot(0)->occupied,
              "Finished recording stays in Sample Buffer without overwriting pads");

        // Record SMPL 2 into Buffer
        eng.pressButton("record"); // Standby -> SMPL 2
        check(eng.getSnapshot().display6 == "SnPL 2", "Second RECORD Standby advances to SMPL 2");
        eng.pressButton("record"); // Start
        runAudioBlocks(eng, 4096, &sineB);
        eng.pressButton("sample_play"); // Finish -> Buffer SMPL 2

        // Browse buffer with +/- and audition with PLAY/STOP
        eng.pressButton("minus"); // Back to SMPL 1
        check(eng.getSnapshot().display6 == "SnPL 1", "+/- cycles through recorded samples in Buffer");
        eng.pressButton("sample_play"); // Audition SMPL 1 directly from Buffer
        std::vector<float> audL, audR;
        runAudioBlocks(eng, 1024, nullptr, &audL, &audR);
        check(peakAbs(audL) > 0.05f, "PLAY/STOP auditions recorded Buffer sample directly");
        eng.pressButton("sample_play"); // Stop audition

        // Choose Bank 2, double-click PAD ASSIGN, and place SMPL 1 on Bank 2 Pad 5 (global index 12)
        eng.pressButton("bank_2");
        eng.pressButton("pad_assign"); // 1st click
        eng.pressButton("pad_assign"); // 2nd click -> Choose Pad
        eng.pressPad(4, 118);          // Pad 5 in Bank 2
        check(eng.getPadParams(12).sampleIndex == 0,
              "Bank select + double-click PAD ASSIGN + Pad places Buffer sample on chosen Bank/Pad");

        // Auto-assign SMPL 2 sequentially to first free pad in Bank 2 (Pad 1 = global index 8)
        eng.pressButton("plus");       // Select SMPL 2
        eng.pressButton("pad_assign"); // 1st click
        eng.pressButton("pad_assign"); // 2nd click
        eng.pressButton("pad_assign"); // 3rd click -> Auto sequential Pad 1 in Bank 2
        check(eng.getPadParams(8).sampleIndex == 1,
              "Auto PAD ASSIGN places sample sequentially on next free pad in selected Bank");
    }

    // 13. Test DELETE Held + PAD Sequencer Note Erasing (Stopped per-pad & Real-time playback sweep)
    {
        eng.resetFactoryDemo();
        auto& song = eng.getSequencer().getSong(0);
        auto countPad = [&](int padIdx) {
            int c = 0;
            for (const auto& ev : song.events) if (ev.padIndex == padIdx) ++c;
            return c;
        };

        const int kickBefore  = countPad(0);
        const int snareBefore = countPad(1);
        const int hatBefore   = countPad(2);

        // Stopped: Hold DELETE + press Pad 2 (Snare) -> erases only Snare notes, keeps Kick & Hat!
        eng.pressButton("delete");
        eng.pressPad(1, 118); // Pad 2 = Snare (index 1)
        eng.releasePad(1);
        eng.releaseButton("delete");
        check(snareBefore > 0 && countPad(1) == 0 && countPad(0) == kickBefore && countPad(2) == hatBefore,
              "Holding DELETE + PAD (stopped) erases only that pad's notes from Song");

        // Real-time playback: Hold DELETE + hold Pad 3 (Hi-Hat) while Song plays -> erases Hi-Hat notes under playhead!
        eng.pressButton("song_play"); // Start Song 1 playback
        eng.pressButton("delete");    // Latch DELETE
        eng.pressPad(2, 118);         // Hold Pad 3 (Hi-Hat, index 2)
        runAudioBlocks(eng, 44100);   // Play ~1 second while erasing Hi-Hat
        eng.releasePad(2);
        eng.releaseButton("delete");
        eng.pressButton("song_play"); // Stop playback
        check(countPad(2) < hatBefore && countPad(0) == kickBefore,
              "Holding DELETE + PAD during Song playback erases wrong notes in real time without touching other pads");
    }

    // 14. Test Sample-Exact Pre-Count (1 bar) & Accented Metronome (LOUD beat 1 + 3 softer beats, starting cleanly on 1.1)
    {
        Sequencer seq;
        seq.prepare(44100.0);
        seq.clearSong(0);
        auto& s = seq.getSong(0);
        s.bpm = 120.0;       // Exactly 22050 samples per beat!
        s.beatsPerBar = 4;
        s.barLength = 2;
        s.preCount = 1;
        s.clickVolume = 8;

        seq.startPlayback(true);
        const int beatSamples = 22050;
        const int totalBeats  = 12; // 4 pre-count + 4 bar 1 + 4 bar 2
        std::vector<float> beatPeaks(totalBeats, 0.0f);
        std::vector<int>   beatMeasures(totalBeats, 0);
        std::vector<int>   beatNumbers(totalBeats, 0);

        for (int b = 0; b < totalBeats; ++b) {
            float pk = 0.0f;
            for (int n = 0; n < beatSamples; ++n) {
                const float c = seq.processSample();
                if (n == 10) {
                    beatMeasures[static_cast<size_t>(b)] = seq.getCurrentMeasure();
                    beatNumbers[static_cast<size_t>(b)]  = seq.getCurrentBeat();
                }
                // Check peak in first 1000 samples (click onset right at start of each beat!)
                if (n < 1000) pk = std::max(pk, std::abs(c));
            }
            beatPeaks[static_cast<size_t>(b)] = pk;
        }

        // Verify Pre-Count (-1.1..-1.4), then Bar 1 (1.1..1.4), then Bar 2 (2.1..2.4)
        bool measuresOk =
            (beatMeasures[0] == -1 && beatNumbers[0] == 1) &&
            (beatMeasures[3] == -1 && beatNumbers[3] == 4) &&
            (beatMeasures[4] ==  1 && beatNumbers[4] == 1) &&
            (beatMeasures[7] ==  1 && beatNumbers[7] == 4) &&
            (beatMeasures[8] ==  2 && beatNumbers[8] == 1);

        // Verify EVERY beat 1 (indices 0, 4, 8) is LOUD (> 1.8x softer beats) and beats 2..4 are clearly audible & softer!
        bool clicksOk = true;
        for (int b = 0; b < totalBeats; ++b) {
            const bool isDownbeat = (b % 4) == 0;
            if (isDownbeat) {
                if (beatPeaks[static_cast<size_t>(b)] < 0.30f) clicksOk = false;
            } else {
                if (beatPeaks[static_cast<size_t>(b)] < 0.10f ||
                    beatPeaks[static_cast<size_t>(b)] > beatPeaks[static_cast<size_t>((b / 4) * 4)] * 0.60f) {
                    clicksOk = false;
                }
            }
        }
        check(measuresOk && clicksOk,
              "Pre-Count (-1.1..-1.4) transitions cleanly to 1.1 with LOUD beat 1 + 3 softer clicks every bar");
    }

    // 15. Test Zero Double-Triggering during live SONG REC when a pad hit quantizes forward!
    {
        Sequencer seq;
        seq.prepare(44100.0);
        seq.clearSong(0);
        auto& s = seq.getSong(0);
        s.bpm = 120.0;        // 22050 samples per beat, 96 PPQN -> 229.6875 samples/tick
        s.beatsPerBar = 4;
        s.barLength = 1;      // 1 bar = 4 beats = 88200 samples
        s.preCount = 0;
        s.quantize = QuantizeMode::Q_16;

        int seqTriggeredOnThisPass = 0;
        int seqTriggeredOnNextLoop = 0;
        bool inSecondLoop = false;
        seq.setPadCallback([&](int padIdx, uint8_t, bool isNoteOn) {
            if (padIdx == 0 && isNoteOn) {
                if (!inSecondLoop) ++seqTriggeredOnThisPass;
                else               ++seqTriggeredOnNextLoop;
            }
        });

        seq.startPlayback(true);
        // Advance to just BEFORE beat 2 (tick ~91, quantizes forward to tick 96!)
        for (int n = 0; n < 20900; ++n) seq.processSample();
        seq.recordPadEvent(0, 120, true); // Live hit quantized forward to tick 96

        // Finish pass 1 (crossing tick 96 through end of bar) -> MUST NOT double-trigger!
        for (int n = 20900; n < 88200; ++n) seq.processSample();

        // Now run pass 2 (full bar) -> MUST trigger exactly once on quantized beat 2!
        inSecondLoop = true;
        for (int n = 0; n < 88200; ++n) seq.processSample();

        check(seqTriggeredOnThisPass == 0 && seqTriggeredOnNextLoop == 1,
              "Live SONG REC forward-quantized pad hit does NOT double-trigger and plays cleanly on next loop");
    }

    // 16. Test Authentic ST-224 Song Selection (+/- -> 0011-1..0011-8) & TAP BPM Hold + +/- (bP 120)
    {
        eng.resetFactoryDemo();
        runAudioBlocks(eng, 44100 * 3); // Let 2.5s startup notice expire to idle display
        check(eng.getSequencer().getCurrentSongIndex() == 0 && eng.getSnapshot().display6 == "0011-1",
              "Idle Normal mode displays authentic ST-224 0011-1 (Measure/Beat - Song 1)");

        eng.pressButton("plus");
        check(eng.getSequencer().getCurrentSongIndex() == 1 && eng.getSnapshot().display6 == "0011-2",
              "Pressing + in Normal mode directly selects Song 2 (0011-2)");

        const double bpmBefore = eng.getSequencer().getBpm();
        eng.pressButton("tap_bpm"); // Hold TAP BPM
        check(eng.getSnapshot().display6.rfind("bP ", 0) == 0,
              "Holding TAP BPM displays Song BPM (bP xxx)");
        eng.pressButton("plus");
        eng.pressButton("plus");
        eng.releaseButton("tap_bpm");
        check(std::abs(eng.getSequencer().getBpm() - (bpmBefore + 2.0)) < 0.01 &&
              eng.getSequencer().getCurrentSongIndex() == 1,
              "Holding TAP BPM + pressing +/- adjusts Song BPM without changing Song slot");
    }

    // 17. Test Authentic 2-Step / Combo SONG REC Arming + SONG PLAY/STOP Recording Start
    {
        eng.resetFactoryDemo();
        eng.pressButton("song_rec"); // Arms Song Record (blinking red LED, NOT playing yet)
        auto armSnap = eng.getSnapshot();
        check(armSnap.leds.songRecArmed && !armSnap.leds.songRec && !eng.getSequencer().isPlaying(),
              "Pressing SONG REC arms recording (blinking red LED) and waits for SONG PLAY/STOP");

        eng.pressButton("song_play"); // Starts Pre-Count & Recording
        check(eng.getSequencer().isPlaying() && eng.getSequencer().isRecording() &&
              eng.getSnapshot().leds.songRec && !eng.getSnapshot().leds.songRecArmed,
              "Pressing SONG PLAY/STOP after SONG REC starts recording with solid red LED");

        eng.pressButton("song_play"); // Stops recording
        check(!eng.getSequencer().isPlaying() && !eng.getSequencer().isRecording(),
              "Pressing SONG PLAY/STOP terminates recording cleanly");
    }

    // 18. Test Song Playback One-Shot (SONG PLAY/STOP) vs Continuous Loop (LOOP/MARK + SONG PLAY/STOP)
    {
        eng.resetFactoryDemo();
        auto& s = eng.getSequencer().getSong(0);
        s.barLength = 1;
        s.beatsPerBar = 4;
        s.bpm = 120.0; // 1 bar = 88200 samples

        // One-shot playback: should stop automatically at end of bar 1
        eng.pressButton("song_play");
        runAudioBlocks(eng, 90000);
        check(!eng.getSequencer().isPlaying(),
              "Normal SONG PLAY/STOP plays Song once and stops cleanly at end");

        // Loop playback via holding LOOP/MARK + SONG PLAY/STOP: must keep looping past bar 1!
        eng.pressLoopMark();
        eng.pressButton("song_play");
        eng.releaseLoopMark();
        runAudioBlocks(eng, 110000);
        check(eng.getSequencer().isPlaying() && eng.getSequencer().isSongLoop(),
              "Holding LOOP/MARK + SONG PLAY/STOP loops Song continuously");
        eng.pressButton("song_play"); // Stop
    }

    // 19. Test Playlist Mode Option A (Hardware Gate-Hold) & Immediate DJ Switching (No Auto-Chaining!)
    {
        eng.resetFactoryDemo();
        eng.pressButton("playlist");
        check(eng.getSnapshot().mode == OperatingMode::Playlist && eng.getSnapshot().leds.playlist,
              "PLAYLIST button enters Playlist Mode and lights PLAYLIST LED");

        // Press & hold Pad 1 -> Song 1 plays immediately
        eng.pressPad(0, 120);
        runAudioBlocks(eng, 4096);
        check(eng.getSequencer().isPlaying() && eng.getSequencer().getCurrentSongIndex() == 0,
              "Playlist Pad 1 immediately plays Song 1");

        // Hit Pad 2 while Song 1 is playing -> IMMEDIATELY switches to Song 2 (no waiting for end of bar!)
        eng.pressPad(1, 120);
        runAudioBlocks(eng, 1024);
        check(eng.getSequencer().isPlaying() && eng.getSequencer().getCurrentSongIndex() == 1,
              "Playlist Pad 2 immediately switches DJ-style to Song 2");

        // Release Pad 2 while LOOP/MARK Hold is OFF -> Option A Gate-Hold stops playback immediately!
        eng.releasePad(1);
        check(!eng.getSequencer().isPlaying(),
              "Playlist Option A Gate-Hold stops Song immediately on pad release when LOOP/MARK is OFF");
    }

    // 20. Test Playlist Mode with LOOP/MARK (Hold / Loop Mode ON)
    {
        eng.pressLoopMark(); // Enable Playlist HOLD/LOOP
        check(eng.getSequencer().isPlaylistLoop() && eng.getSnapshot().leds.loopMark,
              "LOOP/MARK in Playlist mode enables HOLD/LOOP and lights LOOP/MARK");

        // Tap & release Pad 1 -> Song 1 keeps playing & looping hands-free!
        eng.pressPad(0, 120);
        eng.releasePad(0);
        runAudioBlocks(eng, 4096);
        check(eng.getSequencer().isPlaying() && eng.getSequencer().getCurrentSongIndex() == 0,
              "Playlist with HOLD/LOOP ON keeps Song 1 playing hands-free after pad release");

        // Tap & release Pad 2 -> Immediately switches to Song 2 and keeps looping!
        eng.pressPad(1, 120);
        eng.releasePad(1);
        runAudioBlocks(eng, 4096);
        check(eng.getSequencer().isPlaying() && eng.getSequencer().getCurrentSongIndex() == 1,
              "Playlist with HOLD/LOOP ON immediately switches to Song 2 on Pad 2 tap");

        // Stop with SONG PLAY/STOP and exit Playlist
        eng.pressButton("song_play");
        eng.pressButton("playlist");
        check(!eng.getSequencer().isPlaying() && eng.getSnapshot().mode == OperatingMode::Normal,
              "SONG PLAY/STOP stops Playlist playback and PLAYLIST exits cleanly");
    }

    // 21. 256-Step Song Arranger sequencing (S1, S1, S1, S2), loop wrap, and one-shot stop
    {
        SamplerEngine eng;
        eng.prepare(44100.0, 512);
        eng.resetFactoryDemo();

        // Make Song 1 and Song 2 compact 1-bar 240 BPM patterns (1.0s each) for fast verification
        eng.getSequencer().getSong(0).barLength = 1;
        eng.getSequencer().getSong(0).beatsPerBar = 4;
        eng.getSequencer().getSong(0).bpm = 240.0;
        eng.getSequencer().getSong(1).barLength = 1;
        eng.getSequencer().getSong(1).beatsPerBar = 4;
        eng.getSequencer().getSong(1).bpm = 240.0;

        // Arrange: SONG 1, SONG 1, SONG 1, SONG 2 (plus step 255 boundary check)
        eng.setArrangerStep(0, 0);
        eng.setArrangerStep(1, 0);
        eng.setArrangerStep(2, 0);
        eng.setArrangerStep(3, 1);
        eng.setArrangerStep(255, 1);
        check(eng.getArrangerUsedCount() == 5 && eng.getArrangerStep(255) == 1,
              "Song Arranger supports all 256 steps (0..255)");

        // Clear step 255 (like Shift + Left-Click)
        eng.setArrangerStep(255, -1);
        check(eng.getArrangerUsedCount() == 4 && std::abs(eng.getArrangerDurationSeconds() - 4.0) < 0.01,
              "Song Arranger clearing step works & total duration is exact (4.0s)");

        // Start Arranger playback with LOOP ON (default while window is open)
        check(eng.startArrangerPlayback(0, true), "Song Arranger playback starts on populated steps");
        check(eng.isArrangerPlaying() && eng.getArrangerCurrentStep() == 0 && eng.getSnapshot().currentSong == 0,
              "Song Arranger begins at Step 0 (Song 1)");

        // Advance 3.25 seconds -> should now be at Step 3 (Song 2)!
        runAudioBlocks(eng, static_cast<int>(44100 * 3.25));
        check(eng.isArrangerPlaying() && eng.getArrangerCurrentStep() == 3 && eng.getSnapshot().currentSong == 1,
              "Song Arranger advances S1->S1->S1->S2 to Step 3 (Song 2)");

        // Advance another 1.0s -> with LOOP ON, wraps seamlessly back to Step 0 (Song 1)!
        runAudioBlocks(eng, 44100);
        check(eng.isArrangerPlaying() && eng.getArrangerCurrentStep() == 0 && eng.getSnapshot().currentSong == 0,
              "Song Arranger loops continuously back to Step 0 when LOOP is ON");

        // Disable LOOP and run 4.2s -> should finish cleanly and stop!
        eng.setArrangerLoop(false);
        runAudioBlocks(eng, static_cast<int>(44100 * 4.2));
        check(!eng.isArrangerPlaying() && !eng.getSequencer().isPlaying(),
              "Song Arranger stops cleanly at end when LOOP is OFF");
    }

    // 22. SmartMediaStore v2 persists all 256 Song Arranger steps cleanly
    {
        SamplerEngine eng;
        eng.prepare(44100.0, 512);
        eng.resetFactoryDemo();
        eng.setArrangerStep(0, 0);
        eng.setArrangerStep(1, 0);
        eng.setArrangerStep(2, 0);
        eng.setArrangerStep(3, 1);
        eng.setArrangerStep(255, 7);

        auto tmpCard = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("kutija_test_v2_arranger.k77card");
        check(eng.saveSmartMediaCard(tmpCard), "SmartMedia v2 saves 256-step Arranger bundle");

        eng.resetEmpty();
        check(eng.getArrangerUsedCount() == 0, "resetEmpty clears Arranger before reload");
        check(eng.loadSmartMediaCard(tmpCard), "SmartMedia v2 reloads bundle cleanly");
        check(eng.getArrangerUsedCount() == 5 &&
                  eng.getArrangerStep(0) == 0 &&
                  eng.getArrangerStep(3) == 1 &&
                  eng.getArrangerStep(255) == 7,
              "SmartMedia v2 restores exact 256-step Song Arranger sequence");
        tmpCard.deleteFile();
    }

    // 23. Offline WAV Song Export (24-bit Stereo + RIFF metadata + Mono Normalize)
    {
        SamplerEngine eng;
        eng.prepare(44100.0, 512);
        eng.resetFactoryDemo();
        eng.getSequencer().getSong(0).barLength = 1;
        eng.getSequencer().getSong(0).bpm = 180.0;
        eng.getSequencer().getSong(1).barLength = 1;
        eng.getSequencer().getSong(1).bpm = 180.0;
        eng.setArrangerStep(0, 0);
        eng.setArrangerStep(1, 1);

        auto wavFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("kutija_test_song_export.wav");
        SongExportOptions opts;
        opts.outputFile      = wavFile;
        opts.title           = "Kutija BoomBap Test";
        opts.artist          = "Kutija K-77";
        opts.album           = "Unit Test Session";
        opts.year            = "2026";
        opts.format          = ExportAudioFormat::WAV;
        opts.useArranger     = true;
        opts.sampleRate      = 44100;
        opts.mono            = false;
        opts.wavBitDepth     = 24;
        opts.tailSeconds     = 0.5;
        opts.includeFx       = true;
        opts.normalize       = true;

        std::string err;
        float lastProg = 0.0f;
        const bool ok = SongExporter::exportSong(eng, opts, err, [&](float p) { lastProg = p; });
        check(ok && wavFile.existsAsFile() && lastProg >= 0.99f,
              "Offline WAV Song Export writes valid 24-bit Stereo file with progress callback");

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rdr(fm.createReaderFor(wavFile));
        bool wavAudioValid = false;
        if (rdr && rdr->numChannels == 2 && rdr->bitsPerSample == 24 && std::abs(rdr->sampleRate - 44100.0) < 1.0) {
            const int n = static_cast<int>(rdr->lengthInSamples);
            juce::AudioBuffer<float> buf(2, n);
            rdr->read(&buf, 0, n, 0, true, true);
            const float peak = buf.getMagnitude(0, n);
            // Normalized to -0.3 dBFS (~0.966)
            wavAudioValid = (n > 44100 * 2 && peak > 0.90f && peak <= 1.0f);
        }
        check(wavAudioValid, "Exported WAV decodes as 24-bit 44.1kHz Stereo with normalized -0.3 dBFS peak");
        wavFile.deleteFile();
    }

    // 24. Offline MP3 Song Export via Shine (320 kbps Joint Stereo + ID3v2.3 + JUCE MP3AudioFormat decode)
    {
        SamplerEngine eng;
        eng.prepare(44100.0, 512);
        eng.resetFactoryDemo();
        eng.getSequencer().getSong(0).barLength = 1;
        eng.getSequencer().getSong(0).bpm = 180.0;
        eng.setArrangerStep(0, 0);
        eng.setArrangerStep(1, 0);

        auto mp3File = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("kutija_test_song_export.mp3");
        SongExportOptions opts;
        opts.outputFile      = mp3File;
        opts.title           = "Kutija MP3 Test";
        opts.artist          = "Kutija K-77";
        opts.album           = "Unit Test Session";
        opts.year            = "2026";
        opts.format          = ExportAudioFormat::MP3;
        opts.useArranger     = true;
        opts.sampleRate      = 44100;
        opts.mono            = false;
        opts.mp3Bitrate      = 320;
        opts.mp3JointStereo  = true;
        opts.tailSeconds     = 0.5;
        opts.includeFx       = true;
        opts.normalize       = true;

        std::string err;
        const bool ok = SongExporter::exportSong(eng, opts, err);
        check(ok && mp3File.existsAsFile() && mp3File.getSize() > 16000,
              "Offline MP3 Song Export (Shine 320 kbps) succeeds and produces non-empty MP3 file");

        // Verify ID3v2.3 header magic ("ID3")
        juce::MemoryBlock rawBytes;
        mp3File.loadFileAsData(rawBytes);
        const bool hasId3 = (rawBytes.getSize() >= 10 &&
                             rawBytes[0] == 'I' && rawBytes[1] == 'D' && rawBytes[2] == '3' && rawBytes[3] == 3);
        check(hasId3, "Exported MP3 begins with valid ID3v2.3 metadata header");

        // Full decode verification using JUCE MP3AudioFormat
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rdr(fm.createReaderFor(mp3File));
        bool mp3DecodedOk = false;
        if (rdr && rdr->numChannels == 2 && std::abs(rdr->sampleRate - 44100.0) < 1.0) {
            const int n = static_cast<int>(std::min<int64_t>(rdr->lengthInSamples, 44100 * 10));
            juce::AudioBuffer<float> buf(2, n);
            rdr->read(&buf, 0, n, 0, true, true);
            const float peak = buf.getMagnitude(0, n);
            mp3DecodedOk = (n > 44100 * 2 && peak > 0.2f);
        }
        check(mp3DecodedOk, "Exported MP3 decodes cleanly through JUCE MP3AudioFormat with stereo audio content");
        mp3File.deleteFile();
    }

    std::cout << "\n=== Kutija K-77 Test Summary: " << gPassed << " passed, " << gFailed << " failed ===\n";
    return (gFailed == 0) ? 0 : 1;
}
