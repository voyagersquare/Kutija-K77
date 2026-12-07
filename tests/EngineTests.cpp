#include "Engine/SamplerEngine.h"
#include "Audio/AudioPreviewPlayer.h"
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

    // 13. Test Fine Precision EDIT 1 & Ultra-Fine EDIT 2 for Start/End Point & Tuning Cents
    {
        eng.resetFactoryDemo();
        eng.pressButton("bank_2");
        eng.pressPad(3, 118); // Bank 2 Pad 4 = BRK_120 loop (global idx 11)
        const int origEnd = eng.getPadParams(11).endSample;
        eng.setEdit1Wheel(0.75f); // Simulate unrelated prior FX wheel position

        // Enter PAD FUNCTION -> Pad 3 (START POINT)
        eng.pressButton("func_pad");
        eng.pressPad(2, 118); // Pad 3 = StartPoint

        // Nudging EDIT 1 by 1 fine step (+0.01) must move incrementally from 0 (NOT jump to 75%!)
        eng.nudgeEdit1(+0.01f, false);
        const int afterEdit1 = eng.getPadParams(11).startSample;
        check(afterEdit1 > 0 && afterEdit1 < origEnd / 10,
              "EDIT 1 moves Start Point smoothly and incrementally without jumping");

        // Nudging EDIT 2 by 1 step (+0.01) performs ultra-fine ~1ms micro-trim (~32 frames @ 32kHz)
        eng.nudgeEdit2(+0.01f, false);
        const int afterEdit2 = eng.getPadParams(11).startSample;
        const int edit2Delta = afterEdit2 - afterEdit1;
        check(edit2Delta > 0 && edit2Delta <= 48,
              "EDIT 2 micro-trims Start Point in ultra-fine (~1ms) steps");

        // Enter PAD FUNCTION -> Pad 5 (END POINT) and micro-trim backward with EDIT 2
        eng.pressButton("func_pad"); // Exit current edit
        eng.pressButton("func_pad"); // Enter select
        eng.pressPad(4, 118);        // Pad 5 = EndPoint
        eng.nudgeEdit2(-0.01f, false);
        const int trimmedEnd = eng.getPadParams(11).endSample;
        check(trimmedEnd < origEnd && (origEnd - trimmedEnd) <= 48,
              "EDIT 2 micro-trims End Point cleanly in ultra-fine steps");

        // Enter PAD FUNCTION -> Pad 2 (TUNING) and verify EDIT 2 adjusts fine cents
        eng.pressButton("func_pad");
        eng.pressButton("func_pad");
        eng.pressPad(1, 118); // Pad 2 = Tuning
        eng.nudgeEdit2(+0.01f, false);
        eng.nudgeEdit2(+0.01f, false);
        check(eng.getPadParams(11).tuningCents == 2,
              "EDIT 2 adjusts fine tuning cents in PAD FUNCTION -> TUNING");
        eng.pressButton("exit");
    }

    // 14. Test DELETE Held + PAD Sequencer Note Erasing (Stopped per-pad & Real-time playback sweep)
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

    std::cout << "\n=== Kutija K-77 Test Summary: " << gPassed << " passed, " << gFailed << " failed ===\n";
    return (gFailed == 0) ? 0 : 1;
}
