#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>
#include <string>

namespace k77 {

static constexpr int kNumBanks           = 3;
static constexpr int kPadsPerBank        = 8;
static constexpr int kTotalPads          = kNumBanks * kPadsPerBank; // 24 active pads
static constexpr int kMaxSampleSlots     = 32;                       // 32 samples in memory
static constexpr int kMaxVoicesMono      = 8;                        // 8 mono or 4 stereo
static constexpr int kNumEffectsPerBank  = 11;
static constexpr int kTotalEffects       = 22;
static constexpr int kNumSongs           = 8;
static constexpr int kArrangerSteps      = 256; // Extended Song Arranger step sequencer slots
static constexpr int kMaxSeqEvents       = 5000;
static constexpr int kMaxSongBars        = 300;
static constexpr int kPpqn               = 96;

// Authentic ST-224 RAM capacity: 60s mono @ 32 kHz = 1,920,000 mono sample units
static constexpr int64_t kAuthenticRamUnits = 60 * 32000;

enum class SampleGrade : int {
    HiFi_32k     = 0, // 32 kHz: 60s total mono, 30s max/sample
    Standard_16k = 1, // 16 kHz: 120s total mono, 60s max/sample
    LoFi_8k      = 2  // 8 kHz:  240s total mono, 120s max/sample
};

inline double gradeToSampleRate(SampleGrade g) {
    switch (g) {
        case SampleGrade::HiFi_32k:     return 32000.0;
        case SampleGrade::Standard_16k: return 16000.0;
        case SampleGrade::LoFi_8k:      return 8000.0;
    }
    return 32000.0;
}

inline int gradeMemoryWeight(SampleGrade g) {
    // At 32 kHz, 1 second = 32000 units; at 16 kHz, 1 second = 16000 units; at 8 kHz = 8000 units
    return static_cast<int>(gradeToSampleRate(g));
}

inline int gradeMaxSecondsMono(SampleGrade g) {
    switch (g) {
        case SampleGrade::HiFi_32k:     return 30;
        case SampleGrade::Standard_16k: return 60;
        case SampleGrade::LoFi_8k:      return 120;
    }
    return 30;
}

inline const char* gradeShortName(SampleGrade g) {
    switch (g) {
        case SampleGrade::HiFi_32k:     return "HI";
        case SampleGrade::Standard_16k: return "St";
        case SampleGrade::LoFi_8k:      return "Lo";
    }
    return "HI";
}

// 22 Built-In Effects: 0..10 = Bank A, 11..21 = Bank B
enum class EffectType : int {
    // Bank A (Green LED)
    TimeStretch = 0,
    Delay       = 1,
    Flanger     = 2,
    Chorus      = 3,
    PitchShift  = 4,
    Distortion  = 5,
    LowPass     = 6,
    ExtremeEQ   = 7,
    LoFiEffect  = 8,
    Tremolo     = 9,
    VolumeBass  = 10,

    // Bank B (Amber/Orange LED)
    Scratch     = 11,
    Reverb      = 12,
    StepCry     = 13,
    Phaser      = 14,
    Dimension   = 15,
    RingMod     = 16,
    HighPass    = 17,
    Resonance   = 18,
    Compressor  = 19,
    AutoPan     = 20,
    Exciter     = 21
};

struct EffectInfo {
    EffectType type;
    const char* name;
    const char* shortCode;
    const char* edit1Label;
    const char* edit2Label;
    bool syncable;
};

inline const std::array<EffectInfo, kTotalEffects>& getEffectCatalog() {
    static const std::array<EffectInfo, kTotalEffects> kCatalog = {{
        // Bank A
        {EffectType::TimeStretch, "TIME STRETCH",   "tSt", "Amount",       "Tone",            false},
        {EffectType::Delay,       "DELAY",          "dLY", "Time",         "Mix & Feedback",  true},
        {EffectType::Flanger,     "FLANGER",        "FLG", "Rate",         "Feedback",        true},
        {EffectType::Chorus,      "CHORUS",         "CHr", "Rate",         "Mix",             false},
        {EffectType::PitchShift,  "PITCH SHIFTER",  "PIt", "Pitch +-36st", "Tone",            false},
        {EffectType::Distortion,  "DISTORTION",     "dSt", "Gain",         "Tone",            false},
        {EffectType::LowPass,     "LOW-PASS",       "LPF", "Cutoff",       "Resonance",       false},
        {EffectType::ExtremeEQ,   "EXTREME EQ",     "EEq", "Gain",         "Filter Type",     false},
        {EffectType::LoFiEffect,  "LO-FI EFFECT",   "LoF", "Vinyl Noise",  "Tone/Bandwidth",  false},
        {EffectType::Tremolo,     "TREMOLO",        "trE", "Rate/Clip",    "Depth",           true},
        {EffectType::VolumeBass,  "VOLUME/BASS",    "bAS", "Volume",       "Bass Boost",      false},
        // Bank B
        {EffectType::Scratch,     "SCRATCH",        "SCr", "Speed/Scrub",  "Tone",            false},
        {EffectType::Reverb,      "REVERB",         "rEb", "Time",         "Mix",             false},
        {EffectType::StepCry,     "STEP CRY",       "StC", "Rate/Wave",    "Sensitivity",     true},
        {EffectType::Phaser,      "PHASER",         "PHS", "Rate",         "Resonance",       true},
        {EffectType::Dimension,   "DIMENSION",      "dIn", "Rise/Width",   "Tone",            false},
        {EffectType::RingMod,     "RING MODULATOR", "rnG", "Frequency",    "Balance",         false},
        {EffectType::HighPass,    "HIGH-PASS",      "HPF", "Cutoff",       "Resonance",       false},
        {EffectType::Resonance,   "RESONANCE",      "rES", "Resonance",    "Sensitivity",     false},
        {EffectType::Compressor,  "COMPRESSOR",     "CnP", "Ratio",        "Threshold",       false},
        {EffectType::AutoPan,     "AUTO PAN",       "PAn", "Rate",         "Width",           true},
        {EffectType::Exciter,     "EXCITER",        "ECt", "Sensitivity",  "Frequency",       false},
    }};
    return kCatalog;
}

enum class PadFunctionParam : int {
    None = -1,
    Level       = 0, // Pad 1
    Tuning      = 1, // Pad 2
    StartPoint  = 2, // Pad 3
    Offset      = 3, // Pad 4
    EndPoint    = 4, // Pad 5
    Panning     = 5, // Pad 6
    Reverse     = 6, // Pad 7
    TriggerGate = 7, // Pad 8
    SourceMix   = 8  // SOURCE pad
};

enum class SongFunctionParam : int {
    None = -1,
    BarLength   = 0, // Pad 1
    Quantize    = 1, // Pad 2
    TimeSig     = 2, // Pad 3
    Shift       = 3, // Pad 4
    PreCount    = 4, // Pad 5
    Swing       = 5, // Pad 6
    ClickVolume = 6, // Pad 7
    MidiConfig  = 7  // Pad 8
};

enum class QuantizeMode : int {
    Off = 0,
    Q_4,    // 1/4
    Q_8,    // 1/8
    Q_8T,   // 1/8 triplet
    Q_16,   // 1/16
    Q_16T,  // 1/16 triplet
    Q_32    // 1/32
};

inline int quantizeStepTicks(QuantizeMode q) {
    switch (q) {
        case QuantizeMode::Off:   return 1;
        case QuantizeMode::Q_4:   return kPpqn;       // 96
        case QuantizeMode::Q_8:   return kPpqn / 2;   // 48
        case QuantizeMode::Q_8T:  return kPpqn / 3;   // 32
        case QuantizeMode::Q_16:  return kPpqn / 4;   // 24
        case QuantizeMode::Q_16T: return kPpqn / 6;   // 16
        case QuantizeMode::Q_32:  return kPpqn / 8;   // 12
    }
    return 1;
}

inline const char* quantizeLabel(QuantizeMode q) {
    switch (q) {
        case QuantizeMode::Off:   return "OFF";
        case QuantizeMode::Q_4:   return "4";
        case QuantizeMode::Q_8:   return "8";
        case QuantizeMode::Q_8T:  return "8t";
        case QuantizeMode::Q_16:  return "16";
        case QuantizeMode::Q_16T: return "16t";
        case QuantizeMode::Q_32:  return "32";
    }
    return "OFF";
}

struct PadParams {
    int   sampleIndex     = -1;   // -1 = unassigned, 0..31 = SampleMemory slot
    int   level           = 100;  // 0..100
    int   tuningSemitones = 0;    // -36..+36 (+/- 3 octaves)
    int   tuningCents     = 0;    // -50..+50
    int   startSample     = 0;    // in native sample frames
    int   offsetSamples   = 0;    // fine trim offset (+/- samples)
    int   endSample       = 0;    // 0 = full sample length
    int   pan             = 0;    // -15 (L15) .. 0 (C) .. +15 (R15)
    bool  reverse         = false;
    bool  gateMode        = false; // false = TRIGGER (one-shot), true = GATE
    bool  loopPlayback    = false; // LOOP/MARK playback loop toggle
    bool  effectEnabled   = true;  // PAD ENABLE routing to FX engine
    float estimatedBpm    = 120.0f;
};

struct SongEvent {
    int64_t tick     = 0;      // 96 PPQN ticks from song start
    int     padIndex = 0;      // 0..23
    uint8_t velocity = 110;    // 1..127
    bool    isNoteOn = true;   // true = press, false = release (for GATE mode)
    bool    skipOnce = false;  // Runtime-only: avoids double-trigger when live rec quantizes forward
};

struct SongData {
    int          barLength   = 4;               // 1..300
    int          beatsPerBar = 4;               // 2, 3, or 4 (2/4, 3/4, 4/4)
    QuantizeMode quantize    = QuantizeMode::Q_16;
    int          shiftTicks  = 0;               // -48..+48
    int          preCount    = 1;               // 0=OFF, 1=1 bar, 2=2 bars
    int          swingPct    = 50;              // 50..75%
    int          clickVolume = 6;               // 0..10
    double       bpm         = 120.0;           // 40.0..250.0
    std::vector<SongEvent> events;

    int64_t totalTicks() const {
        return static_cast<int64_t>(barLength) * beatsPerBar * kPpqn;
    }
};

enum class OperatingMode : int {
    Normal = 0,
    PadFunctionSelect,
    PadFunctionEdit,
    SongFunctionSelect,
    SongFunctionEdit,
    SampleBuffer,
    PadAssign,
    PadAssignChoosePad,
    SamplingStandby,
    SamplingRecording,
    ResampleStandby,
    ResampleRecording,
    Playlist,
    AutoSyncMaster,
    AutoSyncSlave,
    AutoSyncModeChoose, // TimeStretch vs Pitch
    PadEnableAssign,
    CapacityView,
    EraseConfirm,
    OptimizeConfirm,
    CopySongSelect,
    DeleteSongConfirm,
    BackupLoadConfirm,
    BackupSaveConfirm
};

struct HardwareLeds {
    bool effectA       = true;
    bool effectB       = false;
    bool effectOn      = false;
    bool padEnable     = false;
    bool songRec       = false;
    bool songRecArmed  = false; // Blinks red LED above SONG REC while armed (waiting for SONG PLAY/STOP)
    bool songPlay      = false;
    bool playlist      = false;
    bool autoSync      = false;
    bool peak          = false;
    bool bank[3]       = {true, false, false};
    bool padActive[8]  = {false, false, false, false, false, false, false, false};
    bool sourceActive  = false;
    bool loopMark      = false;
    bool recordLed     = false;
    bool recordStandby = false; // Blinks red LED above RECORD
    bool recordActive  = false; // Solid red LED above RECORD
    bool resampleLed   = false;
    bool padAssignLed  = false;
    bool samplePlayLed = false;
    bool padFuncLed    = false;
    bool songFuncLed   = false;
    bool effectSync    = false;
};

struct HardwareUiSnapshot {
    std::string display6 = "120.0 ";
    std::string statusHint;
    HardwareLeds leds;
    int   effectDialIndex = 0;     // 0..10
    float edit1Value      = 0.5f;  // 0..1
    float edit2Value      = 0.5f;  // 0..1
    float outputLevel     = 0.85f; // 0..1
    float inputGain       = 0.70f; // 0..1
    int   currentBank     = 0;     // 0..2
    int   selectedPad     = 0;     // 0..23
    int   currentSong     = 0;     // 0..7
    bool  backupToCard    = false; // false = INTERNAL, true = DATA CARD
    bool  vintageDac18Bit = true;
    bool  extendedMemory  = false;
    bool  stereoSampling  = false;
    SampleGrade grade     = SampleGrade::HiFi_32k;
    OperatingMode mode    = OperatingMode::Normal;
    double bpm            = 120.0;
    int   currentMeasure  = 1;
    int   currentBeat     = 1;
    bool  arrangerPlaying = false;
    int   arrangerCurrentStep = -1;
};

} // namespace k77
