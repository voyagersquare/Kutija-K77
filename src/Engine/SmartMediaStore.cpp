#include "SmartMediaStore.h"
#include <algorithm>
#include <cmath>

namespace k77 {

namespace {
constexpr uint32_t kMagic   = 0x37374B53u; // "SK77"
constexpr uint32_t kVersion = 2;
}

juce::File SmartMediaStore::getInternalBackupFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("KutijaK77");
    dir.createDirectory();
    return dir.getChildFile("internal_backup.k77");
}

juce::File SmartMediaStore::getDefaultCardsDirectory() {
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("KutijaK77_SmartMedia");
    dir.createDirectory();
    return dir;
}

bool SmartMediaStore::saveBundle(const juce::File& file,
                                 const SampleMemory& memory,
                                 const std::array<PadParams, kTotalPads>& pads,
                                 const Sequencer& sequencer,
                                 int effectDialIndex,
                                 bool effectBankB,
                                 float edit1,
                                 float edit2,
                                 bool effectSync) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out(file.createOutputStream());
    if (!out || !out->openedOk()) return false;

    out->writeInt(static_cast<int>(kMagic));
    out->writeInt(static_cast<int>(kVersion));

    // Effect state
    out->writeInt(effectDialIndex);
    out->writeBool(effectBankB);
    out->writeFloat(edit1);
    out->writeFloat(edit2);
    out->writeBool(effectSync);

    // 24 Pad configs
    for (const auto& p : pads) {
        out->writeInt(p.sampleIndex);
        out->writeInt(p.level);
        out->writeInt(p.tuningSemitones);
        out->writeInt(p.tuningCents);
        out->writeInt(p.startSample);
        out->writeInt(p.offsetSamples);
        out->writeInt(p.endSample);
        out->writeInt(p.pan);
        out->writeBool(p.reverse);
        out->writeBool(p.gateMode);
        out->writeBool(p.loopPlayback);
        out->writeBool(p.effectEnabled);
        out->writeFloat(p.estimatedBpm);
    }

    // 8 Songs
    for (int i = 0; i < kNumSongs; ++i) {
        const auto& s = sequencer.getSong(i);
        out->writeInt(s.barLength);
        out->writeInt(s.beatsPerBar);
        out->writeInt(static_cast<int>(s.quantize));
        out->writeInt(s.shiftTicks);
        out->writeInt(s.preCount);
        out->writeInt(s.swingPct);
        out->writeInt(s.clickVolume);
        out->writeDouble(s.bpm);
        out->writeInt(static_cast<int>(s.events.size()));
        for (const auto& ev : s.events) {
            out->writeInt64(ev.tick);
            out->writeInt(ev.padIndex);
            out->writeByte(static_cast<char>(ev.velocity));
            out->writeBool(ev.isNoteOn);
        }
    }

    // 32 Sample slots (compact 16-bit PCM matching SmartMedia footprint)
    for (int i = 0; i < kMaxSampleSlots; ++i) {
        auto slot = memory.getSlot(i);
        const bool occ = (slot && slot->occupied && slot->numFrames() > 0);
        out->writeBool(occ);
        if (!occ) continue;

        out->writeBool(slot->isStereo);
        out->writeInt(static_cast<int>(slot->grade));
        out->writeString(slot->name);
        const int ch = slot->numChannels();
        const int frames = slot->numFrames();
        out->writeInt(ch);
        out->writeInt(frames);
        for (int c = 0; c < ch; ++c) {
            const float* ptr = slot->audio.getReadPointer(c);
            for (int f = 0; f < frames; ++f) {
                const int16_t pcm = static_cast<int16_t>(std::round(std::clamp(ptr[f], -1.0f, 1.0f) * 32767.0f));
                out->writeShort(pcm);
            }
        }
    }

    // Version 2: 256-step Song Arranger sequence (-1 = empty, 0..7 = Song 1..8)
    const auto& arrSteps = sequencer.getArrangerSteps();
    for (int i = 0; i < kArrangerSteps; ++i) {
        out->writeByte(static_cast<char>(static_cast<int8_t>(arrSteps[static_cast<size_t>(i)])));
    }

    out->flush();
    return true;
}

bool SmartMediaStore::loadBundle(const juce::File& file,
                                 SampleMemory& memory,
                                 std::array<PadParams, kTotalPads>& pads,
                                 Sequencer& sequencer,
                                 int& effectDialIndex,
                                 bool& effectBankB,
                                 float& edit1,
                                 float& edit2,
                                 bool& effectSync) {
    if (!file.existsAsFile()) return false;
    std::unique_ptr<juce::FileInputStream> in(file.createInputStream());
    if (!in || !in->openedOk()) return false;

    const uint32_t magic = static_cast<uint32_t>(in->readInt());
    const uint32_t ver   = static_cast<uint32_t>(in->readInt());
    if (magic != kMagic || (ver != 1 && ver != kVersion)) return false;

    effectDialIndex = std::clamp(in->readInt(), 0, kNumEffectsPerBank - 1);
    effectBankB     = in->readBool();
    edit1           = std::clamp(in->readFloat(), 0.0f, 1.0f);
    edit2           = std::clamp(in->readFloat(), 0.0f, 1.0f);
    effectSync      = in->readBool();

    for (auto& p : pads) {
        p.sampleIndex     = in->readInt();
        p.level           = std::clamp(in->readInt(), 0, 100);
        p.tuningSemitones = std::clamp(in->readInt(), -36, 36);
        p.tuningCents     = std::clamp(in->readInt(), -50, 50);
        p.startSample     = std::max(0, in->readInt());
        p.offsetSamples   = in->readInt();
        p.endSample       = std::max(0, in->readInt());
        p.pan             = std::clamp(in->readInt(), -15, 15);
        p.reverse         = in->readBool();
        p.gateMode        = in->readBool();
        p.loopPlayback    = in->readBool();
        p.effectEnabled   = in->readBool();
        p.estimatedBpm    = std::clamp(in->readFloat(), 40.0f, 250.0f);
    }

    sequencer.stop();
    sequencer.clearArranger();
    for (int i = 0; i < kNumSongs; ++i) {
        auto& s = sequencer.getSong(i);
        s.barLength   = std::clamp(in->readInt(), 1, kMaxSongBars);
        s.beatsPerBar = std::clamp(in->readInt(), 2, 4);
        s.quantize    = static_cast<QuantizeMode>(std::clamp(in->readInt(), 0, 6));
        s.shiftTicks  = std::clamp(in->readInt(), -48, 48);
        s.preCount    = std::clamp(in->readInt(), 0, 2);
        s.swingPct    = std::clamp(in->readInt(), 50, 75);
        s.clickVolume = std::clamp(in->readInt(), 0, 10);
        s.bpm         = std::clamp(in->readDouble(), 40.0, 250.0);
        const int nEv = std::clamp(in->readInt(), 0, kMaxSeqEvents);
        s.events.clear();
        s.events.reserve(static_cast<size_t>(nEv));
        for (int e = 0; e < nEv; ++e) {
            SongEvent ev;
            ev.tick     = in->readInt64();
            ev.padIndex = std::clamp(in->readInt(), 0, kTotalPads - 1);
            ev.velocity = static_cast<uint8_t>(in->readByte());
            ev.isNoteOn = in->readBool();
            s.events.push_back(ev);
        }
    }

    memory.clearAll();
    for (int i = 0; i < kMaxSampleSlots; ++i) {
        const bool occ = in->readBool();
        if (!occ) continue;
        const bool stereo = in->readBool();
        const auto grade  = static_cast<SampleGrade>(std::clamp(in->readInt(), 0, 2));
        const auto name   = in->readString().toStdString();
        const int ch      = std::clamp(in->readInt(), 1, 2);
        const int frames  = std::clamp(in->readInt(), 0, 32000 * 240);

        juce::AudioBuffer<float> buf(ch, frames);
        for (int c = 0; c < ch; ++c) {
            float* ptr = buf.getWritePointer(c);
            for (int f = 0; f < frames; ++f) {
                ptr[f] = static_cast<float>(in->readShort()) / 32767.0f;
            }
        }
        memory.storeNativeSlot(i, std::move(buf), grade, stereo, name);
    }

    if (ver >= 2 && !in->isExhausted()) {
        std::array<int, kArrangerSteps> arrSteps{};
        arrSteps.fill(-1);
        for (int i = 0; i < kArrangerSteps && !in->isExhausted(); ++i) {
            const int8_t raw = static_cast<int8_t>(in->readByte());
            arrSteps[static_cast<size_t>(i)] = (raw >= 0 && raw < kNumSongs) ? static_cast<int>(raw) : -1;
        }
        sequencer.setArrangerSteps(arrSteps);
    }

    return true;
}

} // namespace k77
