#pragma once

#include "SkeinParams.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <string>
#include <vector>

namespace skein {

namespace ResonatorParamID {
    inline constexpr const char* sensitivity = "sensitivity"; // Input excitation drive into the harp
    inline constexpr const char* material    = "material";    // 0 Wood -> 0.33 Wire -> 0.67 Glass -> 1.0 Stone
    inline constexpr const char* brightness  = "brightness";  // High-frequency damping of sympathetic strings
    inline constexpr const char* decay       = "decay";       // Sympathetic ring time (seconds)
    inline constexpr const char* body        = "body";        // Wooden acoustic body cavity coupling

    inline constexpr const char* sympathy    = "sympathy";    // Harp resonance coupling & sustain halo
    inline constexpr const char* harpKey     = "harp_key";    // C..B root key
    inline constexpr const char* harpTuning  = "harp_tuning"; // Diatonic Major, Natural Minor, Dorian, Mixolydian, ...
    inline constexpr const char* harpOctave  = "harp_octave"; // -1, 0, +1 octave register shift
    inline constexpr const char* age         = "age";         // Organic drift, mechanical texture, warm saturation
    inline constexpr const char* space       = "space";       // Intimate wooden chamber / stone nave FDN reverb
    inline constexpr const char* mix         = "mix";         // Dry / Wet balance
    inline constexpr const char* freeze      = "freeze";      // Latch the currently ringing sympathetic halo
    inline constexpr const char* outputDb    = "output_db";   // Master output trim
}

struct ResonatorParamSnapshot {
    float sensitivity = 0.62f;
    float material    = 0.33f;
    float brightness  = 0.56f;
    float decay       = 3.4f;
    float body        = 0.45f;

    float sympathy    = 0.72f;
    int   harpKey     = 2;       // 0=C .. 11=B (default D)
    int   harpTuning  = 0;       // Default Diatonic Major
    int   harpOctave  = 0;       // -1, 0, +1
    float age         = 0.22f;
    float space       = 0.34f;
    float mix         = 0.42f;
    bool  freeze      = false;
    float outputDb    = 0.0f;
};

struct ResonatorPreset {
    std::string name;
    std::string category;
    std::string note;
    ResonatorParamSnapshot params;
};

// Implemented in Source/ResonatorPresets.cpp
const std::vector<ResonatorPreset>& getResonatorFactoryPresets();

inline juce::AudioProcessorValueTreeState::ParameterLayout createResonatorParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto pctRange   = juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f);
    auto decayRange = juce::NormalisableRange<float>(0.25f, 14.0f, 0.01f, 0.42f);
    auto dbRange    = juce::NormalisableRange<float>(-24.0f, 6.0f, 0.1f);

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::sensitivity, 1 }, "Sensitivity", pctRange, 0.62f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::material, 1 }, "Material", pctRange, 0.33f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::brightness, 1 }, "Brightness", pctRange, 0.56f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::decay, 1 }, "Decay", decayRange, 3.4f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::body, 1 }, "Body", pctRange, 0.45f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::sympathy, 1 }, "Sympathy", pctRange, 0.72f));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ResonatorParamID::harpKey, 1 }, "Harp Key", getKeyNames(), 2));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ResonatorParamID::harpTuning, 1 }, "Harp Tuning", getHarpTuningNames(),
        static_cast<int>(HarpTuning::DiatonicMajor)));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ResonatorParamID::harpOctave, 1 }, "Harp Octave", getOctaveNames(), 1));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::age, 1 }, "Age", pctRange, 0.22f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::space, 1 }, "Space", pctRange, 0.34f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::mix, 1 }, "Mix", pctRange, 0.42f));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ ResonatorParamID::freeze, 1 }, "Freeze", false));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ResonatorParamID::outputDb, 1 }, "Output", dbRange, 0.0f));

    return { params.begin(), params.end() };
}

} // namespace skein
