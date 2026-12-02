#pragma once
#include "Types.h"
#include "SampleMemory.h"
#include "Sequencer.h"
#include <juce_core/juce_core.h>
#include <array>

namespace k77 {

// Virtual 4MB SmartMedia (.k77card) & Internal Backup Persistence
class SmartMediaStore {
public:
    static juce::File getInternalBackupFile();
    static juce::File getDefaultCardsDirectory();

    static bool saveBundle(const juce::File& file,
                           const SampleMemory& memory,
                           const std::array<PadParams, kTotalPads>& pads,
                           const Sequencer& sequencer,
                           int effectDialIndex,
                           bool effectBankB,
                           float edit1,
                           float edit2,
                           bool effectSync);

    static bool loadBundle(const juce::File& file,
                           SampleMemory& memory,
                           std::array<PadParams, kTotalPads>& pads,
                           Sequencer& sequencer,
                           int& effectDialIndex,
                           bool& effectBankB,
                           float& edit1,
                           float& edit2,
                           bool& effectSync);
};

} // namespace k77
