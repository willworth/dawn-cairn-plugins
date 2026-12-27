#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace footboard {

inline constexpr int kNumVoices = 6;
inline constexpr int kMaxSteps  = 16;

enum class VoiceId : int {
    Stomp  = 0, // Hollow timber stage floorboard under a boot heel (MIDI 36 / C1)
    Brush  = 1, // Wire brush on coated calfskin snare — sweep + snap (MIDI 38 / D1)
    Box    = 2, // Vintage suitcase / cardboard stompbox slap (MIDI 40 / E1)
    Block  = 3, // Hollow oak block / wooden rim cross-stick (MIDI 37 / C#1)
    Jingle = 4, // Muted brass pocket tambourine jingles (MIDI 42 / F#1, 54 / F#2)
    Shaker = 5  // Grainy rice/sand-in-a-tin hand shaker (MIDI 44 / G#1, 70 / A#3)
};

inline const juce::StringArray& getVoiceNames() {
    static const juce::StringArray names {
        "Stomp", "Brush", "Box", "Block", "Jingle", "Shaker"
    };
    return names;
}

inline constexpr std::array<int, kNumVoices> kVoicePrimaryMidi { 36, 38, 40, 37, 42, 44 };

// Per-step hit strength in a groove pattern:
// 0 = Off, 1 = Ghost (scales with Density!), 2 = Normal, 3 = Accent
using PatternMatrix = std::array<std::array<uint8_t, kMaxSteps>, kNumVoices>;

enum class MeterId : int {
    FourFour   = 0, // 16 steps (4 beats x 4 subdivisions)
    Shuffle    = 1, // 12 steps (4 beats x 3 triplet subdivisions — blues/train)
    ThreeFour  = 2, // 12 steps (3 beats x 4 subdivisions — waltz: ONE-two-three)
    SixEight   = 3, // 12 steps (2 compound beats x 6 / 2 groups of 3 — ONE-two-three FOUR-five-six)
    TwelveEight= 4, // 12 steps (4 compound beats x 3 — slow soul/blues ballad)
    FiveFour   = 5  // 10 steps (3 + 2 asymmetric — 5 beats x 2)
};

inline const juce::StringArray& getMeterNames() {
    static const juce::StringArray names {
        "4/4 Straight",
        "4/4 Shuffle",
        "3/4 Waltz",
        "6/8 Compound",
        "12/8 Slow Blues",
        "5/4 (3+2)"
    };
    return names;
}

struct MeterSpec {
    int   stepsPerBar    = 16; // Active columns in the grid (10, 12, or 16)
    int   pulsesPerBar   = 4;  // Main pendulum swings per bar (2 for 6/8, 3 for 3/4, 4 for 4/4, 5 for 5/4)
    int   groupSize      = 4;  // Visual step grouping (4 for 4/4 & 3/4, 3 for Shuffle/6/8/12/8, 2 for 5/4)
    float beatsPerBar    = 4.0f; // Quarter-note equivalent beats per bar at nominal BPM
    bool  usesTriplets   = false;
};

inline MeterSpec getMeterSpec(MeterId meter) noexcept {
    switch (meter) {
        case MeterId::FourFour:    return { 16, 4, 4, 4.0f, false };
        case MeterId::Shuffle:     return { 12, 4, 3, 4.0f, true  };
        case MeterId::ThreeFour:   return { 12, 3, 4, 3.0f, false };
        case MeterId::SixEight:    return { 12, 2, 3, 3.0f, true  }; // 2 big compound swings (6 eighth-like subdivisions, 12 sixteenth-ish / 2x6)
        case MeterId::TwelveEight: return { 12, 4, 3, 4.0f, true  };
        case MeterId::FiveFour:    return { 10, 5, 2, 5.0f, false };
    }
    return { 16, 4, 4, 4.0f, false };
}

namespace ParamID {
    inline constexpr const char* playing     = "playing";      // Internal groove transport play/stop
    inline constexpr const char* hostSync    = "host_sync";    // Sync tempo & transport to DAW host
    inline constexpr const char* tempo       = "tempo";        // 45..180 BPM (used when hostSync is off or Standalone)
    inline constexpr const char* meter       = "meter";        // MeterId choice 0..5

    inline constexpr const char* swing       = "swing";        // 0..1 offbeat lilt / shuffle amount
    inline constexpr const char* pocket      = "pocket";       // -1..+1 (-1 lay back / lazy, +1 push / urgent)
    inline constexpr const char* humanize    = "humanize";     // 0..1 organic micro-timing, velocity & tone drift
    inline constexpr const char* density     = "density";      // 0..1 scales ghost notes & subtle fills (verse <-> chorus)

    inline constexpr const char* stompLevel  = "stomp_level";
    inline constexpr const char* brushLevel  = "brush_level";
    inline constexpr const char* boxLevel    = "box_level";
    inline constexpr const char* blockLevel  = "block_level";
    inline constexpr const char* jingleLevel = "jingle_level";
    inline constexpr const char* shakerLevel = "shaker_level";

    inline constexpr const char* tone        = "tone";         // 0..1 dark cellar <-> crisp close-mic acoustic
    inline constexpr const char* room        = "room";         // 0..1 dead dry <-> warm wooden stage chamber
    inline constexpr const char* wear        = "wear";         // 0..1 clean wood <-> warm tape saturation & grit
    inline constexpr const char* outputDb    = "output_db";    // -24..+6 dB
}

struct FootboardParamSnapshot {
    bool  playing     = false;
    bool  hostSync    = true;
    float tempo       = 92.0f;
    int   meter       = 0;

    float swing       = 0.16f;
    float pocket      = -0.10f;
    float humanize    = 0.34f;
    float density     = 0.68f;

    std::array<float, kNumVoices> levels { 0.84f, 0.72f, 0.62f, 0.54f, 0.42f, 0.48f };

    float tone        = 0.52f;
    float room        = 0.36f;
    float wear        = 0.24f;
    float outputDb    = -1.5f;
};

struct FootboardPreset {
    std::string name;
    std::string category;
    std::string note;
    FootboardParamSnapshot params;
    PatternMatrix pattern {};
};

// Implemented in Source/FootboardPresets.cpp
const std::vector<FootboardPreset>& getFactoryPresets();

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto pctRange    = juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f);
    auto bipolar     = juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f);
    auto tempoRange  = juce::NormalisableRange<float>(45.0f, 180.0f, 0.1f);
    auto dbRange     = juce::NormalisableRange<float>(-24.0f, 6.0f, 0.1f);

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ ParamID::playing, 1 }, "Play", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ ParamID::hostSync, 1 }, "Host Sync", true));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::tempo, 1 }, "Tempo", tempoRange, 92.0f));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ParamID::meter, 1 }, "Meter", getMeterNames(), 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::swing, 1 }, "Swing", pctRange, 0.16f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::pocket, 1 }, "Pocket", bipolar, -0.10f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::humanize, 1 }, "Humanize", pctRange, 0.34f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::density, 1 }, "Density", pctRange, 0.68f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::stompLevel, 1 }, "Stomp", pctRange, 0.84f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::brushLevel, 1 }, "Brush", pctRange, 0.72f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::boxLevel, 1 }, "Box", pctRange, 0.62f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::blockLevel, 1 }, "Block", pctRange, 0.54f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::jingleLevel, 1 }, "Jingle", pctRange, 0.42f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::shakerLevel, 1 }, "Shaker", pctRange, 0.48f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::tone, 1 }, "Tone", pctRange, 0.52f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::room, 1 }, "Room", pctRange, 0.36f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::wear, 1 }, "Wear", pctRange, 0.24f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::outputDb, 1 }, "Output", dbRange, -1.5f));

    return { params.begin(), params.end() };
}

} // namespace footboard
