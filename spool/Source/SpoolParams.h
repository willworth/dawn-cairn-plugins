#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace spool {

inline constexpr int   kNumLoops         = 4;
inline constexpr float kInchesPerSecond  = 7.5f;  // tape speed with the varispeed lever at 0
inline constexpr float kMinLoopSeconds   = 1.2f;  // 9 inches
inline constexpr float kMaxLoopSeconds   = 24.0f; // 180 inches
inline constexpr float kVarispeedRange   = 12.0f; // semitones either way

namespace ParamID {
    // One of each per loop
    inline constexpr std::array<const char*, kNumLoops> length { "length_1", "length_2", "length_3", "length_4" };
    inline constexpr std::array<const char*, kNumLoops> level  { "level_1", "level_2", "level_3", "level_4" };
    inline constexpr std::array<const char*, kNumLoops> pan    { "pan_1", "pan_2", "pan_3", "pan_4" };
    inline constexpr std::array<const char*, kNumLoops> arm    { "arm_1", "arm_2", "arm_3", "arm_4" };
    inline constexpr std::array<const char*, kNumLoops> mute   { "mute_1", "mute_2", "mute_3", "mute_4" };

    // The transport: performance switches, which presets never touch
    inline constexpr const char* record    = "record";    // Overdub new input onto every armed loop
    inline constexpr const char* freeze    = "freeze";    // Hold: seal the loops and circulate them without wear
    inline constexpr const char* reverse   = "reverse";   // Brake, then run the tape backwards
    inline constexpr const char* motor     = "motor";     // Off is a tape stop, on spins back up

    // The tape
    inline constexpr const char* varispeed = "varispeed"; // -12..+12 semitones, pitch and speed together
    inline constexpr const char* feedback  = "feedback";  // 0 plays once, 1 goes round for ever
    inline constexpr const char* wear      = "wear";      // Saturation, head bump and oxide loss on every pass
    inline constexpr const char* flutter   = "flutter";   // Capstan wow and pinch-roller flutter, separate per loop
    inline constexpr const char* dropouts  = "dropouts";  // Flaking oxide and the breath of the splice
    inline constexpr const char* bleed     = "bleed";     // How much each loop prints onto its neighbours per pass

    // The way out
    inline constexpr const char* room      = "room";      // Warm acoustic chamber
    inline constexpr const char* mix       = "mix";       // Dry to wet, both at unity in the middle
    inline constexpr const char* outputDb  = "output_db"; // Final level, before the safety limiter
}

struct LoopSettings {
    float lengthSeconds = 6.0f;
    float level         = 0.80f; // 0..1, 1 = unity
    float pan           = 0.0f;  // -1..+1
    bool  armed         = true;
    bool  muted         = false;
};

struct SpoolParamSnapshot {
    std::array<LoopSettings, kNumLoops> loops {{
        { 5.3f, 0.80f, -0.45f }, { 7.9f, 0.80f, 0.40f }, { 11.7f, 0.75f, -0.15f }, { 16.9f, 0.70f, 0.20f }
    }};

    bool  record    = true;
    bool  freeze    = false; // the engine also freezes while CC64 is held
    bool  reverse   = false;
    bool  motor     = true;

    float varispeed = 0.0f;
    float feedback  = 0.86f;
    float wear      = 0.34f;
    float flutter   = 0.22f;
    float dropouts  = 0.14f;
    float bleed     = 0.12f;

    float room      = 0.20f;
    float mix       = 0.50f;
    float outputDb  = 0.0f;
};

struct SpoolPreset {
    std::string name;
    std::string category;
    std::string note;
    SpoolParamSnapshot params; // the transport, arm and mute fields are ignored when a preset loads
};

// Implemented in Source/SpoolPresets.cpp
const std::vector<SpoolPreset>& getFactoryPresets();

// Starting, holding, reversing, arming and muting are the player's business, so no preset stores them.
inline bool isTransport(const juce::String& parameterID) {
    for (const auto* id : { ParamID::record, ParamID::freeze, ParamID::reverse, ParamID::motor })
        if (parameterID == id)
            return true;
    for (size_t i = 0; i < kNumLoops; ++i)
        if (parameterID == ParamID::arm[i] || parameterID == ParamID::mute[i])
            return true;
    return false;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    const auto percent = juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f);
    const auto seconds = juce::NormalisableRange<float>(kMinLoopSeconds, kMaxLoopSeconds, 0.01f, 0.55f);
    const auto balance = juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f);
    const auto semis   = juce::NormalisableRange<float>(-kVarispeedRange, kVarispeedRange, 0.01f);
    const auto trim    = juce::NormalisableRange<float>(-24.0f, 6.0f, 0.1f);

    const auto addFloat = [&params](const char* id, const juce::String& name,
                                    const juce::NormalisableRange<float>& range, float value) {
        params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name, range, value));
    };
    const auto addBool = [&params](const char* id, const juce::String& name, bool value) {
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id, 1 }, name, value));
    };

    const SpoolParamSnapshot defaults;

    addBool(ParamID::record, "Record", defaults.record);
    addBool(ParamID::freeze, "Hold", defaults.freeze);
    addBool(ParamID::reverse, "Reverse", defaults.reverse);
    addBool(ParamID::motor, "Motor", defaults.motor);
    addFloat(ParamID::varispeed, "Varispeed", semis, defaults.varispeed);

    addFloat(ParamID::feedback, "Feedback", percent, defaults.feedback);
    addFloat(ParamID::wear, "Wear", percent, defaults.wear);
    addFloat(ParamID::flutter, "Flutter", percent, defaults.flutter);
    addFloat(ParamID::dropouts, "Dropouts", percent, defaults.dropouts);
    addFloat(ParamID::bleed, "Bleed", percent, defaults.bleed);
    addFloat(ParamID::room, "Room", percent, defaults.room);
    addFloat(ParamID::mix, "Mix", percent, defaults.mix);
    addFloat(ParamID::outputDb, "Output", trim, defaults.outputDb);

    for (size_t i = 0; i < kNumLoops; ++i) {
        const auto prefix = "Loop " + juce::String(static_cast<int>(i) + 1) + " ";
        const auto& loop = defaults.loops[i];
        addFloat(ParamID::length[i], prefix + "Length", seconds, loop.lengthSeconds);
        addFloat(ParamID::level[i], prefix + "Level", percent, loop.level);
        addFloat(ParamID::pan[i], prefix + "Pan", balance, loop.pan);
        addBool(ParamID::arm[i], prefix + "Record", loop.armed);
        addBool(ParamID::mute[i], prefix + "Mute", loop.muted);
    }

    return { params.begin(), params.end() };
}

} // namespace spool
