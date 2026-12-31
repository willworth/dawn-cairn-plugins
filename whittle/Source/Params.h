#pragma once

// Whittle's single list of controls. The panel, the engine, the lessons, the
// comparison, the host and the command line all read this and nothing else.
// Pure C++20. No JUCE.
//
// FROZEN once a session has been saved: ids, order, ranges, curves and the order
// of choices. Add new controls at the end and never reuse an id.
//
// Units in a Patch are always plain ones:
//   percentages 0..1 (signed ones -1..1), times ms, rates and cutoff Hz, tuning
//   semitones or cents, filter movement octaves, drive and output dB, choices the
//   zero-based position in `choices`. Whole numbers with no `choices` (unison,
//   octave1, subOct, bendRange, coarse2) hold the number itself.
#include "Sound.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace whittle {
using std::size_t;

enum Param : size_t {
    // Stage 1 and 2
    wave1, cutoff, resonance, envAmount, filterA, filterD, filterS, filterR,
    // Stage 3
    ampA, ampD, ampS, ampR, width1,
    // Stage 4
    wave2, coarse2, fine2, width2, level1, level2, subLevel, noiseLevel,
    // Stage 5
    lfo1Wave, lfo1Rate, lfo1Pitch, lfo1Width, lfo2Wave, lfo2Rate, lfo2Cut, lfo2Amp, velAmp, velCut,
    // Stage 6
    unison, detune, spread, glide, mode, drive,
    // Stage 7
    src1, dst1, amt1, src2, dst2, amt2, src3, dst3, amt3, src4, dst4, amt4,
    chorusRate, chorusDepth, chorusMix, delayTime, delayFeedback, delayMix,
    // Stage 8
    filterModel, slope, response, keyTrack, sync2, ringLevel, octave1, subWave, subOct, noiseColour,
    lfo1Div, lfo1Reset, lfo1Fade, lfo2Div, lfo2Reset, lfo2Fade, delayDiv, pingPong, tone, bendRange,
    src5, dst5, amt5, src6, dst6, amt6, src7, dst7, amt7, src8, dst8, amt8,
    // Always there, never scored
    output, paramCount
};

using Patch = std::array<float, paramCount>;

enum Wave { saw, pulse, triangle, sine };
enum LfoWave { lfoSine, lfoTriangle, lfoSaw, lfoSquare, lfoHold };
enum VoiceMode { poly, mono, legato };
enum Model { ladder, svf };
enum Response { lowPass, bandPass, highPass };
enum Source { off, fromLfo1, fromLfo2, fromFilterEnv, fromAmpEnv, fromVelocity, fromKey, fromWheel, fromPressure, sourceCount };
enum Destination { toPitch, toPitch2, toWidth1, toWidth2, toLevel2, toNoise, toCutoff, toResonance,
                   toDrive, toAmp, toPan, toDetune, destinationCount };
enum LfoReset { freeRunning, firstKey, eachKey };

// Full scale (amount = 100%, source = 1) of each matrix destination, in the units
// of the control it moves. Pan runs -1..1. Amp is a gain change, 1 + amount * source,
// held at or above zero. Sources: LFOs -1..1, envelopes, velocity, wheel and
// pressure 0..1, key (note - 60) / 60 limited to -1..1.
inline constexpr std::array<float, destinationCount> fullScale {
    12.f, 24.f, .45f, .45f, 1.f, 1.f, 5.f, 1.f, 24.f, 1.f, 1.f, 50.f};

inline constexpr int stageCount = 8;
inline constexpr float resonanceStop = .90f; // where the dial stops until Stage 8

// Beats per step for the tempo choices. Free is 0.
inline constexpr std::array<float, 9> divisionBeats {0.f, .25f, 1.f / 3.f, .5f, .75f, 1.f, 1.5f, 2.f, 4.f};

// How the dial (0..1) turns into a value.
//   linear     even steps of `step` plain units
//   octave     even ratios. `step` is a fraction of the dial's travel
//   cubic      lo + (hi - lo) * dial^3, for times that need a true zero. `step` as above
//   bipolar    centre-weighted either side of zero, for vibrato. `step` as above
enum class Curve { linear, octave, cubic, bipolar };

struct Spec {
    const char *id, *name, *unit, *choices, *tip;
    float lo, hi, initial, step;
    int stage;          // plate comes off here. 0 is a utility that is never covered
    Curve curve;
    const char* label;  // short name for under the dial
};

inline constexpr const char* waveNames = "Saw|Pulse|Triangle|Sine";
inline constexpr const char* lfoNames = "Sine|Triangle|Saw|Square|S&H";
inline constexpr const char* switchNames = "Off|On";
inline constexpr const char* divisionNames = "Free|1/16|1/8T|1/8|1/8.|1/4|1/4.|1/2|1/1";
inline constexpr const char* resetNames = "Free|First key|Each key";
inline constexpr const char* sourceNames = "Off|LFO 1|LFO 2|Filter env|Amp env|Velocity|Key|Mod wheel|Pressure";
inline constexpr const char* destinationNames =
    "Pitch|Osc 2 pitch|Osc 1 width|Osc 2 width|Osc 2 level|Noise level|Cutoff|Resonance|Drive|Amp|Pan|Unison detune";

namespace detail {
constexpr auto L = Curve::linear;
constexpr auto O = Curve::octave;
constexpr auto C = Curve::cubic;
constexpr auto B = Curve::bipolar;

constexpr Spec pick(const char* id, const char* name, const char* label, const char* choices, float initial, int stage, const char* tip) {
    int count = 1;
    for (const char* c = choices; *c != 0; ++c) count += *c == '|';
    return {id, name, "", choices, tip, 0.f, static_cast<float>(count - 1), initial, 1.f, stage, L, label};
}
constexpr Spec percent(const char* id, const char* name, const char* label, float initial, int stage, const char* tip,
                       float lo = 0.f, float hi = 1.f) {
    return {id, name, "%", "", tip, lo, hi, initial, .01f, stage, L, label};
}
constexpr Spec time(const char* id, const char* name, const char* label, float lo, float hi, float initial, int stage,
                    const char* tip, Curve curve = O) {
    return {id, name, "ms", "", tip, lo, hi, initial, .001f, stage, curve, label};
}
constexpr Spec plain(const char* id, const char* name, const char* label, const char* unit, float lo, float hi, float initial,
                     float step, int stage, const char* tip, Curve curve = L) {
    return {id, name, unit, "", tip, lo, hi, initial, step, stage, curve, label};
}
constexpr const char* sourceTip = "What does the moving";
constexpr const char* destinationTip = "What gets moved";
constexpr const char* amountTip = "How far, and which way. Below zero turns the movement upside down";
} // namespace detail

inline constexpr std::array<Spec, paramCount> specs {{
    detail::pick("wave1", "Osc 1 Wave", "Wave", waveNames, saw, 1,
        "The raw block. Saw has every harmonic, pulse at 50% only the odd ones, triangle fewer still, sine just one"),
    detail::plain("cutoff", "Cutoff", "Cutoff", "Hz", 20.f, 20000.f, 20000.f, .001f, 1,
        "Where the blade sits. Harmonics above it are cut away", detail::O),

    detail::percent("resonance", "Resonance", "Resonance", 0.f, 2, "Rings the harmonics nearest the cutoff"),
    detail::plain("envAmount", "Filter Env Amount", "Amount", "oct", -5.f, 5.f, 0.f, .05f, 2,
        "How far each key throws the filter open, or shut below zero"),
    detail::time("filterA", "Filter Attack", "Attack", 1.f, 10000.f, 1.f, 2, "How long the filter takes to reach its furthest point"),
    detail::time("filterD", "Filter Decay", "Decay", 1.f, 20000.f, 400.f, 2, "How long it takes to settle"),
    detail::percent("filterS", "Filter Sustain", "Sustain", 0.f, 2, "Where it settles while you hold the key"),
    detail::time("filterR", "Filter Release", "Release", 1.f, 20000.f, 200.f, 2, "How long it takes to return once you let go"),

    detail::time("ampA", "Amp Attack", "Attack", 1.f, 10000.f, 3.f, 3, "How long the note takes to arrive"),
    detail::time("ampD", "Amp Decay", "Decay", 1.f, 20000.f, 200.f, 3, "How long it takes to fall to the sustain level"),
    detail::percent("ampS", "Amp Sustain", "Sustain", 1.f, 3, "How loud it stays while you hold the key"),
    detail::time("ampR", "Amp Release", "Release", 1.f, 20000.f, 120.f, 3, "How long it rings after you let go"),
    detail::percent("width1", "Osc 1 Pulse Width", "Width", .5f, 3,
        "Square in the middle, thin and nasal towards either end. Pulse wave only", .05f, .95f),

    detail::pick("wave2", "Osc 2 Wave", "Wave", waveNames, saw, 4, "The second oscillator's raw shape"),
    detail::plain("coarse2", "Osc 2 Tune", "Tune", "st", -24.f, 24.f, 0.f, 1.f, 4, "Osc 2 against Osc 1, in semitones"),
    detail::plain("fine2", "Osc 2 Fine", "Fine", "cents", -50.f, 50.f, 0.f, .5f, 4,
        "A few cents either way makes the two oscillators beat"),
    detail::percent("width2", "Osc 2 Pulse Width", "Width", .5f, 4, "Osc 2's pulse width. Pulse wave only", .05f, .95f),
    detail::percent("level1", "Osc 1 Level", "Osc 1", 1.f, 4, "Osc 1 into the filter"),
    detail::percent("level2", "Osc 2 Level", "Osc 2", 0.f, 4, "Osc 2 into the filter"),
    detail::percent("subLevel", "Sub Level", "Sub", 0.f, 4, "Weight from below Osc 1"),
    detail::percent("noiseLevel", "Noise Level", "Noise", 0.f, 4, "Air, breath and grit"),

    detail::pick("lfo1Wave", "LFO 1 Wave", "Wave", lfoNames, lfoSine, 5, "The shape of the first slow movement"),
    detail::plain("lfo1Rate", "LFO 1 Rate", "Rate", "Hz", .03f, 30.f, 5.f, .001f, 5, "How fast it goes round", detail::O),
    detail::plain("lfo1Pitch", "LFO 1 to Pitch", "Pitch", "st", -2.f, 2.f, 0.f, .0025f, 5,
        "Vibrato. A little goes a long way", detail::B),
    detail::percent("lfo1Width", "LFO 1 to Width", "Width", 0.f, 5,
        "Sweeps Osc 1's pulse width. Needs the pulse wave", -.45f, .45f),
    detail::pick("lfo2Wave", "LFO 2 Wave", "Wave", lfoNames, lfoTriangle, 5, "The shape of the second slow movement"),
    detail::plain("lfo2Rate", "LFO 2 Rate", "Rate", "Hz", .03f, 30.f, .5f, .001f, 5, "How fast it goes round", detail::O),
    detail::plain("lfo2Cut", "LFO 2 to Cutoff", "Cutoff", "oct", -5.f, 5.f, 0.f, .05f, 5, "Opens and closes the filter"),
    detail::percent("lfo2Amp", "LFO 2 to Amp", "Amp", 0.f, 5, "Tremolo. Movement in loudness alone"),
    detail::percent("velAmp", "Velocity to Amp", "Loudness", 0.f, 5, "How much softer a soft key sounds"),
    detail::plain("velCut", "Velocity to Cutoff", "Brightness", "oct", -4.f, 4.f, 0.f, .05f, 5, "How much brighter a hard key sounds"),

    detail::plain("unison", "Unison Voices", "Voices", "", 1.f, 4.f, 1.f, 1.f, 6, "Copies of both oscillators on every key"),
    detail::plain("detune", "Unison Detune", "Detune", "cents", 0.f, 50.f, 12.f, .5f, 6, "How far apart the outer copies are tuned"),
    detail::percent("spread", "Unison Spread", "Spread", .6f, 6, "How far apart the copies sit from left to right"),
    detail::time("glide", "Glide", "Glide", 0.f, 2000.f, 0.f, 6, "How long the pitch takes to slide from the last key", detail::C),
    detail::pick("mode", "Voice Mode", "Mode", "Poly|Mono|Legato", poly, 6,
        "Mono strikes every key afresh. Legato slides without a new strike while keys overlap"),
    detail::plain("drive", "Filter Drive", "Drive", "dB", 0.f, 24.f, 0.f, .1f, 6, "Pushes the sound into the filter until it growls"),

    detail::pick("src1", "Route 1 Source", "From", sourceNames, off, 7, detail::sourceTip),
    detail::pick("dst1", "Route 1 Destination", "To", destinationNames, toCutoff, 7, detail::destinationTip),
    detail::percent("amt1", "Route 1 Amount", "Amount", 0.f, 7, detail::amountTip, -1.f),
    detail::pick("src2", "Route 2 Source", "From", sourceNames, off, 7, detail::sourceTip),
    detail::pick("dst2", "Route 2 Destination", "To", destinationNames, toCutoff, 7, detail::destinationTip),
    detail::percent("amt2", "Route 2 Amount", "Amount", 0.f, 7, detail::amountTip, -1.f),
    detail::pick("src3", "Route 3 Source", "From", sourceNames, off, 7, detail::sourceTip),
    detail::pick("dst3", "Route 3 Destination", "To", destinationNames, toCutoff, 7, detail::destinationTip),
    detail::percent("amt3", "Route 3 Amount", "Amount", 0.f, 7, detail::amountTip, -1.f),
    detail::pick("src4", "Route 4 Source", "From", sourceNames, off, 7, detail::sourceTip),
    detail::pick("dst4", "Route 4 Destination", "To", destinationNames, toCutoff, 7, detail::destinationTip),
    detail::percent("amt4", "Route 4 Amount", "Amount", 0.f, 7, detail::amountTip, -1.f),
    detail::plain("chorusRate", "Chorus Rate", "Rate", "Hz", .05f, 5.f, .4f, .001f, 7, "How fast the chorus drifts", detail::O),
    detail::percent("chorusDepth", "Chorus Depth", "Depth", .35f, 7, "How far it drifts"),
    detail::percent("chorusMix", "Chorus Mix", "Mix", 0.f, 7, "How much chorus you hear"),
    detail::time("delayTime", "Delay Time", "Time", 1.f, 2000.f, 320.f, 7, "The gap before the echo"),
    detail::percent("delayFeedback", "Delay Feedback", "Repeats", .25f, 7, "How many times it comes back", 0.f, .95f),
    detail::percent("delayMix", "Delay Mix", "Mix", 0.f, 7, "How loud the echoes are"),

    detail::pick("filterModel", "Filter Model", "Model", "Ladder|SVF", ladder, 8,
        "Ladder is rounder and thins out as it rings. SVF is cleaner and keeps its low end"),
    detail::pick("slope", "Filter Slope", "Slope", "12 dB|24 dB", 1.f, 8, "How steeply the blade cuts, per octave"),
    detail::pick("response", "Filter Response", "Response", "Low-pass|Band-pass|High-pass", lowPass, 8,
        "Which side survives. Band-pass and high-pass need the SVF"),
    detail::percent("keyTrack", "Key Tracking", "Key track", 0.f, 8, "Raises the cutoff as you play higher, measured from middle C"),
    detail::pick("sync2", "Osc 2 Sync", "Sync", switchNames, 0.f, 8, "Osc 1 restarts Osc 2 every cycle. Then sweep Osc 2's pitch"),
    detail::percent("ringLevel", "Ring Mod Level", "Ring", 0.f, 8, "Osc 1 multiplied by Osc 2. Bells and clangs"),
    detail::plain("octave1", "Osc 1 Octave", "Octave", "oct", -2.f, 2.f, 0.f, 1.f, 8, "Moves Osc 1 and the sub in octaves"),
    detail::pick("subWave", "Sub Wave", "Sub wave", "Square|Sine", 0.f, 8, "Square has an edge, sine is only weight"),
    detail::plain("subOct", "Sub Octave", "Sub octave", "oct", -2.f, -1.f, -1.f, 1.f, 8, "One or two octaves below Osc 1"),
    detail::pick("noiseColour", "Noise Colour", "Noise", "White|Pink", 0.f, 8, "White hisses, pink is softer and lower"),
    detail::pick("lfo1Div", "LFO 1 Tempo", "Tempo", divisionNames, 0.f, 8, "Locks LFO 1 to the song's tempo"),
    detail::pick("lfo1Reset", "LFO 1 Restart", "Restart", resetNames, firstKey, 8, "When LFO 1 goes back to its start"),
    detail::time("lfo1Fade", "LFO 1 Fade-in", "Fade in", 0.f, 10000.f, 0.f, 8, "Lets the movement arrive after the note", detail::C),
    detail::pick("lfo2Div", "LFO 2 Tempo", "Tempo", divisionNames, 0.f, 8, "Locks LFO 2 to the song's tempo"),
    detail::pick("lfo2Reset", "LFO 2 Restart", "Restart", resetNames, firstKey, 8, "When LFO 2 goes back to its start"),
    detail::time("lfo2Fade", "LFO 2 Fade-in", "Fade in", 0.f, 10000.f, 0.f, 8, "Lets the movement arrive after the note", detail::C),
    detail::pick("delayDiv", "Delay Tempo", "Tempo", divisionNames, 0.f, 8, "Locks the echo to the song's tempo"),
    detail::pick("pingPong", "Delay Ping-pong", "Ping-pong", switchNames, 0.f, 8, "Echoes step from side to side"),
    detail::plain("tone", "Delay Tone", "Tone", "Hz", 500.f, 20000.f, 20000.f, .001f, 8, "Each echo comes back darker", detail::O),
    detail::plain("bendRange", "Pitch Bend Range", "Bend", "st", 1.f, 24.f, 2.f, 1.f, 8, "How far the pitch wheel reaches"),
    detail::pick("src5", "Route 5 Source", "From", sourceNames, off, 8, detail::sourceTip),
    detail::pick("dst5", "Route 5 Destination", "To", destinationNames, toCutoff, 8, detail::destinationTip),
    detail::percent("amt5", "Route 5 Amount", "Amount", 0.f, 8, detail::amountTip, -1.f),
    detail::pick("src6", "Route 6 Source", "From", sourceNames, off, 8, detail::sourceTip),
    detail::pick("dst6", "Route 6 Destination", "To", destinationNames, toCutoff, 8, detail::destinationTip),
    detail::percent("amt6", "Route 6 Amount", "Amount", 0.f, 8, detail::amountTip, -1.f),
    detail::pick("src7", "Route 7 Source", "From", sourceNames, off, 8, detail::sourceTip),
    detail::pick("dst7", "Route 7 Destination", "To", destinationNames, toCutoff, 8, detail::destinationTip),
    detail::percent("amt7", "Route 7 Amount", "Amount", 0.f, 8, detail::amountTip, -1.f),
    detail::pick("src8", "Route 8 Source", "From", sourceNames, off, 8, detail::sourceTip),
    detail::pick("dst8", "Route 8 Destination", "To", destinationNames, toCutoff, 8, detail::destinationTip),
    detail::percent("amt8", "Route 8 Amount", "Amount", 0.f, 8, detail::amountTip, -1.f),

    detail::plain("output", "Output", "Output", "dB", -24.f, 6.f, 0.f, .1f, 0, "Listening level. Never part of a match"),
}};

namespace detail {
constexpr bool at(size_t i, std::string_view id) { return specs[i].id == id; }
constexpr int openAt(int stage) {
    int n = 0;
    for (const auto& s : specs) n += s.stage > 0 && s.stage <= stage;
    return n;
}
static_assert(at(wave1, "wave1") && at(filterR, "filterR") && at(width1, "width1") && at(noiseLevel, "noiseLevel") &&
              at(velCut, "velCut") && at(drive, "drive") && at(amt4, "amt4") && at(delayMix, "delayMix") &&
              at(noiseColour, "noiseColour") && at(bendRange, "bendRange") && at(amt8, "amt8") && at(output, "output"));
static_assert(openAt(1) == 2 && openAt(2) == 8 && openAt(3) == 13 && openAt(4) == 21 && openAt(5) == 31 &&
              openAt(6) == 37 && openAt(7) == 55 && openAt(8) == 87 && paramCount == 88);
} // namespace detail

// The eight matrix rows aren't contiguous, so ask for them by number (0..7).
struct Route { size_t source, destination, amount; };
inline constexpr std::array<Route, 8> routes {{
    {src1, dst1, amt1}, {src2, dst2, amt2}, {src3, dst3, amt3}, {src4, dst4, amt4},
    {src5, dst5, amt5}, {src6, dst6, amt6}, {src7, dst7, amt7}, {src8, dst8, amt8}}};

constexpr bool isChoice(size_t i) { return specs[i].choices[0] != 0; }
constexpr bool isWhole(size_t i) { return specs[i].curve == Curve::linear && specs[i].step == 1.f; } // includes choices
constexpr bool isSigned(size_t i) { return specs[i].lo < 0.f && specs[i].hi > 0.f; }

// Dial position 0..1 for a plain value, and back. Neither snaps.
inline float toDial(size_t i, float v) noexcept {
    const auto& s = specs[i];
    v = std::clamp(dawn::clean(v, s.initial), s.lo, s.hi);
    switch (s.curve) {
        case Curve::linear: return (v - s.lo) / (s.hi - s.lo);
        case Curve::octave: return std::log(v / s.lo) / std::log(s.hi / s.lo);
        case Curve::cubic: return std::cbrt((v - s.lo) / (s.hi - s.lo));
        case Curve::bipolar: return .5f + std::copysign(.5f * std::sqrt(std::abs(v) / s.hi), v);
    }
    return 0.f;
}
inline float toPlain(size_t i, float dial) noexcept {
    const auto& s = specs[i];
    dial = dawn::unit(dawn::clean(dial));
    float v = s.initial;
    switch (s.curve) {
        case Curve::linear: v = s.lo + (s.hi - s.lo) * dial; break;
        case Curve::octave: v = s.lo * std::pow(s.hi / s.lo, dial); break;
        case Curve::cubic: v = s.lo + (s.hi - s.lo) * dial * dial * dial; break;
        case Curve::bipolar: { const float t = 2.f * dial - 1.f; v = s.hi * t * std::abs(t); break; }
    }
    return std::clamp(v, s.lo, s.hi);
}

// The nearest value the dial can actually reach. Idempotent. The initial value is
// always exactly reachable, so zero is a true zero.
inline float snap(size_t i, float v) noexcept {
    const auto& s = specs[i];
    if (!std::isfinite(v)) return s.initial;
    v = std::clamp(v, s.lo, s.hi);
    if (s.curve == Curve::linear) {
        const float k = std::round((v - s.lo) / s.step);
        return std::abs(k - std::round((s.initial - s.lo) / s.step)) < .5f ? s.initial : std::clamp(s.lo + k * s.step, s.lo, s.hi);
    }
    // The step nearest the initial value is the initial value.
    const float k = std::round(toDial(i, v) / s.step);
    return std::abs(k - std::round(toDial(i, s.initial) / s.step)) < .5f ? s.initial : toPlain(i, k * s.step);
}

inline Patch defaults() {
    Patch p {};
    for (size_t i = 0; i < paramCount; ++i) p[i] = specs[i].initial;
    return p;
}

// What the engine should hear at a stage. Covered controls take their neutral value
// and the caller keeps the stored one. Bad numbers become neutral.
inline Patch effective(Patch p, int stage) {
    stage = std::clamp(stage, 1, stageCount);
    for (size_t i = 0; i < paramCount; ++i)
        p[i] = specs[i].stage > stage ? specs[i].initial : snap(i, p[i]);
    if (stage < stageCount) p[resonance] = std::min(p[resonance], resonanceStop);
    if (p[filterModel] < .5f) p[response] = lowPass; // the ladder only has one response
    return p;
}

inline bool isOpen(size_t i, int stage) { return specs[i].stage <= stage; }

// How far a dial may travel at this stage (only resonance has an early stop).
inline float highest(size_t i, int stage) {
    return i == resonance && stage < stageCount ? resonanceStop : specs[i].hi;
}

inline bool routeLive(const Patch& p, const Route& r) { return p[r.source] > .5f && p[r.amount] != 0.f; }
inline bool isDestination(const Patch& p, int destination) {
    for (const auto& r : routes) if (routeLive(p, r) && static_cast<int>(p[r.destination]) == destination) return true;
    return false;
}
inline bool isSource(const Patch& p, int source) {
    for (const auto& r : routes) if (routeLive(p, r) && static_cast<int>(p[r.source]) == source) return true;
    return false;
}

// Could turning this control alone change what you hear from this EFFECTIVE patch?
// Pulse width on a saw, the decay under a full sustain and a silent source can't.
// Output and bend range always answer no: neither belongs in a match.
inline bool audible(const Patch& p, size_t i) {
    const auto is = [&](size_t k, int v) { return static_cast<int>(std::lround(p[k])) == v; };
    const bool ring = p[ringLevel] > 0.f;
    const bool one = p[level1] > 0.f || ring;
    const bool two = p[level2] > 0.f || ring || isDestination(p, toLevel2);
    const bool sub = p[subLevel] > 0.f, hiss = p[noiseLevel] > 0.f || isDestination(p, toNoise);
    const bool filterEnv = p[envAmount] != 0.f || isSource(p, fromFilterEnv);
    const bool lfo1 = p[lfo1Pitch] != 0.f || (p[lfo1Width] != 0.f && one && is(wave1, pulse)) || isSource(p, fromLfo1);
    const bool lfo2 = p[lfo2Cut] != 0.f || p[lfo2Amp] != 0.f || isSource(p, fromLfo2);
    const bool copies = p[unison] > 1.5f, echo = p[delayMix] > 0.f;
    for (const auto& r : routes) {
        if (i == r.source) return p[r.amount] != 0.f;
        if (i == r.amount) return p[r.source] > .5f;
        if (i == r.destination) return routeLive(p, r);
    }
    switch (i) {
        case wave1: return one;
        case width1: return one && is(wave1, pulse);
        case wave2: case coarse2: case fine2: return two;
        case width2: return two && is(wave2, pulse);
        case sync2: return two;
        case octave1: return one || sub || (two && p[sync2] > .5f);
        case subWave: case subOct: return sub;
        case noiseColour: return hiss;
        case filterA: case filterS: case filterR: return filterEnv;
        case filterD: return filterEnv && p[filterS] < 1.f;
        case ampD: return p[ampS] < 1.f;
        case lfo1Wave: case lfo1Reset: case lfo1Fade: case lfo1Div: return lfo1;
        case lfo1Rate: return lfo1 && is(lfo1Div, 0);
        case lfo1Width: return one && is(wave1, pulse);
        case lfo2Wave: case lfo2Reset: case lfo2Fade: case lfo2Div: return lfo2;
        case lfo2Rate: return lfo2 && is(lfo2Div, 0);
        case detune: case spread: return copies;
        case chorusRate: case chorusDepth: return p[chorusMix] > 0.f;
        case delayTime: return echo && is(delayDiv, 0);
        case delayFeedback: case delayDiv: case pingPong: case tone: return echo;
        case response: return is(filterModel, svf);
        case bendRange: case output: return false;
        default: return true;
    }
}

inline int choiceCount(size_t i) { return isChoice(i) ? static_cast<int>(specs[i].hi) + 1 : 0; }
inline std::string choice(size_t i, int index) {
    std::string_view all = specs[i].choices;
    for (; index > 0; --index) {
        const auto bar = all.find('|');
        if (bar == std::string_view::npos) return {};
        all.remove_prefix(bar + 1);
    }
    return std::string(all.substr(0, all.find('|')));
}

// One way to write a value for the panel, the host and the command line.
inline std::string display(size_t i, float v) {
    const auto& s = specs[i];
    v = dawn::clean(v, s.initial);
    if (isChoice(i)) return choice(i, static_cast<int>(std::lround(std::clamp(v, s.lo, s.hi))));
    const std::string_view unit = s.unit;
    const char* plus = isSigned(i) && v > 0.f ? "+" : "";
    char text[48] {};
    const auto print = [&](int places, float x, const char* suffix) {
        const float half = .5f * std::pow(10.f, static_cast<float>(-places));
        if (std::abs(x) < half) { x = 0.f; plus = ""; }
        std::snprintf(text, sizeof(text), "%s%.*f%s", plus, places, static_cast<double>(x), suffix);
    };
    if (unit == "%") print(0, v * 100.f, "%");
    else if (unit == "Hz") {
        if (v >= 9995.f) print(1, v * .001f, " kHz");
        else if (v >= 999.5f) print(2, v * .001f, " kHz");
        else print(v < 10.f ? 2 : (v < 99.95f ? 1 : 0), v, " Hz");
    } else if (unit == "ms") {
        if (v >= 9995.f) print(1, v * .001f, " s");
        else if (v >= 999.5f) print(2, v * .001f, " s");
        else print(v < 9.95f && v > 0.f ? 1 : 0, v, " ms");
    } else if (unit == "dB") print(1, v, " dB");
    else if (unit == "oct") print(isWhole(i) ? 0 : 2, v, " oct");
    else if (unit == "cents") print(1, v, " cents");
    else if (unit == "st" && !isWhole(i)) print(std::abs(v) < .9995f ? 1 : 2, std::abs(v) < .9995f ? v * 100.f : v,
                                                std::abs(v) < .9995f ? " cents" : " st");
    else if (unit == "st") print(0, v, " st");
    else print(0, v, "");
    return text;
}

// Reads a typed value back: "2.4k", "1.2 s", "35%", "-3", "Square". False leaves v alone.
inline bool parse(size_t i, std::string_view typed, float& v) {
    std::string t;
    for (const char c : typed) if (c != ' ' && c != '\t') t += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (t.empty()) return false;
    if (isChoice(i)) {
        for (int k = 0; k < choiceCount(i); ++k) {
            std::string name;
            for (const char c : choice(i, k)) if (c != ' ') name += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            if (name == t) { v = static_cast<float>(k); return true; }
        }
    }
    char* end = nullptr;
    float x = std::strtof(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(x)) return false;
    const std::string_view rest = end, unit = specs[i].unit;
    if (unit == "%") x *= .01f;
    else if (unit == "Hz" && rest.starts_with('k')) x *= 1000.f;
    else if (unit == "ms" && rest.starts_with('s')) x *= 1000.f;
    else if (unit == "st" && !isWhole(i) && rest.starts_with('c')) x *= .01f;
    v = snap(i, x);
    return true;
}

inline int find(std::string_view id) { // -1 when unknown
    for (size_t i = 0; i < paramCount; ++i) if (specs[i].id == id) return static_cast<int>(i);
    return -1;
}
} // namespace whittle
