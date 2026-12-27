#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <string>
#include <vector>

namespace skein {

inline constexpr int kNumSympatheticStrings = 12;
inline constexpr int kMaxVoices = 12;

namespace ParamID {
    inline constexpr const char* bow        = "bow";
    inline constexpr const char* strike     = "strike";
    inline constexpr const char* pluck      = "pluck";
    inline constexpr const char* position   = "position";
    inline constexpr const char* attack     = "attack";

    inline constexpr const char* material   = "material";
    inline constexpr const char* brightness = "brightness";
    inline constexpr const char* decay      = "decay";
    inline constexpr const char* body       = "body";

    inline constexpr const char* sympathy   = "sympathy";
    inline constexpr const char* harpKey    = "harp_key";
    inline constexpr const char* harpTuning = "harp_tuning";
    inline constexpr const char* harpOctave = "harp_octave";
    inline constexpr const char* age        = "age";
    inline constexpr const char* space      = "space";
    inline constexpr const char* drone      = "drone";
    inline constexpr const char* outputDb   = "output_db";
}

enum class HarpTuning : int {
    DiatonicMajor   = 0,
    NaturalMinor    = 1,
    Dorian          = 2,
    Mixolydian      = 3,
    PentatonicMinor = 4,
    OpenChord       = 5,
    DadgadSus4      = 6,
    Fifths          = 7,
    Lydian          = 8,
    Shadow          = 9
};

inline const juce::StringArray& getKeyNames() {
    static const juce::StringArray names {
        "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
    };
    return names;
}

inline const juce::StringArray& getHarpTuningNames() {
    static const juce::StringArray names {
        "Diatonic Major",
        "Natural Minor",
        "Dorian",
        "Mixolydian",
        "Pentatonic Minor",
        "Open Chord",
        "DADGAD / Sus4",
        "Fifths",
        "Lydian",
        "Shadow"
    };
    return names;
}

inline const juce::StringArray& getOctaveNames() {
    static const juce::StringArray names { "-1", "0", "+1" };
    return names;
}

// MIDI note numbers for the 12 sympathetic strings in any key (0=C .. 11=B),
// tuning, and octave shift (-1, 0, +1). Shadow tracks shadowRootMidi dynamically.
inline std::array<int, kNumSympatheticStrings> getHarpMidiNotes(
    HarpTuning tuning,
    int keySemitone = 2,
    int octaveShift = 0,
    int shadowRootMidi = 50)
{
    const int key = ((keySemitone % 12) + 12) % 12;
    const int oct = juce::jlimit(-1, 1, octaveShift) * 12;
    const int baseRoot = 36 + key + oct; // C2..B2 at octaveShift == 0

    auto build = [&](const std::array<int, kNumSympatheticStrings>& intervals, int root) {
        std::array<int, kNumSympatheticStrings> notes {};
        for (size_t i = 0; i < kNumSympatheticStrings; ++i)
            notes[i] = juce::jlimit(28, 96, root + intervals[i]);
        return notes;
    };

    switch (tuning) {
        case HarpTuning::DiatonicMajor:
            // Harmonica-style diatonic major: low R+5 anchor, then full 7-note scale + upper 3rd & 5th
            return build({ 0, 7, 12, 14, 16, 17, 19, 21, 23, 24, 28, 31 }, baseRoot);
        case HarpTuning::NaturalMinor:
            // Full Aeolian diatonic minor with low R+5 anchor
            return build({ 0, 7, 12, 14, 15, 17, 19, 20, 22, 24, 27, 31 }, baseRoot);
        case HarpTuning::Dorian:
            // Folk/indie minor with raised 6th
            return build({ 0, 7, 12, 14, 15, 17, 19, 21, 22, 24, 27, 31 }, baseRoot);
        case HarpTuning::Mixolydian:
            // Cross-harp (2nd position blues/rock harmonica): major 3rd + flat 7th
            return build({ 0, 7, 12, 14, 16, 17, 19, 21, 22, 24, 28, 31 }, baseRoot);
        case HarpTuning::PentatonicMinor:
            // Soulful blues/minor pentatonic across three octaves
            return build({ 0, 7, 10, 12, 15, 17, 19, 22, 24, 27, 31, 34 }, baseRoot);
        case HarpTuning::OpenChord:
            // Classic Open D / Open G acoustic harp voicing transposed to any key
            return build({ 0, 7, 12, 16, 19, 24, 26, 28, 31, 33, 36, 43 }, baseRoot);
        case HarpTuning::DadgadSus4:
            // Modal suspended-4th guitar tuning (1-5-1-2-4-5...)
            return build({ 0, 7, 12, 14, 17, 19, 24, 26, 29, 31, 36, 43 }, baseRoot);
        case HarpTuning::Fifths:
            // Viola/cello open-string pure fifth stack
            return build({ 0, 7, 14, 21, 28, 35, 19, 26, 33, 40, 47, 42 }, baseRoot);
        case HarpTuning::Lydian:
            // Shimmering raised-4th diatonic mode
            return build({ 0, 7, 12, 14, 16, 18, 19, 21, 23, 24, 28, 30 }, baseRoot);
        case HarpTuning::Shadow: {
            const int root = juce::jlimit(28, 67, juce::jlimit(36, 55, shadowRootMidi) + oct);
            return build({ 0, 7, 12, 14, 19, 24, 26, 31, 33, 36, 38, 43 }, root);
        }
    }
    return build({ 0, 7, 12, 14, 16, 17, 19, 21, 23, 24, 28, 31 }, baseRoot);
}

struct SkeinParamSnapshot {
    float bow        = 0.35f;
    float strike     = 0.55f;
    float pluck      = 0.25f;
    float position   = 0.32f;
    float attack     = 0.06f;   // seconds

    float material   = 0.28f;   // 0 Wood -> 0.33 Wire -> 0.67 Glass -> 1.0 Stone
    float brightness = 0.58f;
    float decay      = 2.8f;    // seconds
    float body       = 0.52f;

    float sympathy   = 0.48f;
    int   harpKey    = 2;       // 0=C .. 11=B (default D)
    int   harpTuning = 5;       // HarpTuning index (default OpenChord)
    int   harpOctave = 0;       // -1, 0, +1
    float age        = 0.24f;
    float space      = 0.36f;
    bool  drone      = false;
    float outputDb   = -2.0f;
};

struct SkeinPreset {
    std::string name;
    std::string category;
    std::string note;
    SkeinParamSnapshot params;
};

// Implemented in Source/SkeinPresets.cpp
const std::vector<SkeinPreset>& getFactoryPresets();

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto pctRange    = juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f);
    auto attackRange = juce::NormalisableRange<float>(0.002f, 2.5f, 0.001f, 0.35f);
    auto decayRange  = juce::NormalisableRange<float>(0.15f, 12.0f, 0.01f, 0.42f);
    auto dbRange     = juce::NormalisableRange<float>(-24.0f, 6.0f, 0.1f);

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::bow, 1 }, "Bow", pctRange, 0.35f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::strike, 1 }, "Strike", pctRange, 0.55f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::pluck, 1 }, "Pluck", pctRange, 0.25f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::position, 1 }, "Position", pctRange, 0.32f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::attack, 1 }, "Attack", attackRange, 0.06f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::material, 1 }, "Material", pctRange, 0.28f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::brightness, 1 }, "Brightness", pctRange, 0.58f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::decay, 1 }, "Decay", decayRange, 2.8f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::body, 1 }, "Body", pctRange, 0.52f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::sympathy, 1 }, "Sympathy", pctRange, 0.48f));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ParamID::harpKey, 1 }, "Harp Key", getKeyNames(), 2));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ParamID::harpTuning, 1 }, "Harp Tuning", getHarpTuningNames(),
        static_cast<int>(HarpTuning::OpenChord)));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ ParamID::harpOctave, 1 }, "Harp Octave", getOctaveNames(), 1));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::age, 1 }, "Age", pctRange, 0.24f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::space, 1 }, "Space", pctRange, 0.36f));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ ParamID::drone, 1 }, "Drone Latch", false));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ ParamID::outputDb, 1 }, "Output", dbRange, -2.0f));

    return { params.begin(), params.end() };
}

} // namespace skein
