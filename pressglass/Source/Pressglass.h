#pragma once

#include "Glass.h"

namespace pressglass {

// A compressor you can see through. Four families of gain cell behind one set of
// controls, an exact "what was shaved" signal, and a loudness match so that louder
// never passes for better.
class Pressglass {
public:
    static constexpr auto name = "Pressglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr double tail = 0;
    enum Parameter : size_t { topology, threshold, ratio, attack, release, knee, sidechain, makeup, mix,
                              listen, match, learn, count };
    enum Topology { opto, fet, vca, variMu };
    enum Listen { output, dry, delta };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"topology", "Type", "The kind of gain cell. Each one reacts to the same knobs in its own way.", Unit::choice, 0, 3, 1,
         "Opto|FET|VCA|Vari-Mu"},
        {"threshold", "Threshold", "Sound above this level gets turned down. Lower it until the curtain starts to move.",
         Unit::db, -60, 0},
        {"ratio", "Ratio", "How firmly sound above the threshold is held. 2 is gentle, 4 is firm, 10 and up is a limiter.",
         Unit::factor, 1, 20, .45f},
        {"attack", "Attack", "How long the start of a note gets through before the gain comes down. Slow keeps the pick and the snap.",
         Unit::fine, .05f, 250, .3f},
        {"release", "Release", "How long the gain takes to come back. Too fast pumps, too slow never lets go.",
         Unit::fine, 20, 2500, .4f},
        {"knee", "Knee", "How gradually compression starts around the threshold. Wide is smooth, zero is a corner.",
         Unit::db, 0, 24},
        {"sidechain", "Low cut", "Stops bass in the detector from pulling everything else down. The sound itself is not filtered.",
         Unit::freq, 20, 400, .5f},
        {"makeup", "Make-up", "Level after compression. Match takes this over while it is on.", Unit::db, -12, 24},
        {"mix", "Mix", "Blend the compressed sound with the untouched one. Under 100% is parallel compression."},
        {"listen", "Listen", "Output, the untouched input, or only what the compressor removed.", Unit::choice, 0, 2, 1,
         "Output|Dry|Delta", false},
        {"match", "Match", "Keeps the output as loud as the input, so you judge the compression and not the volume.",
         Unit::toggle, 0, 1, 1, "", false},
        {"learn", "Learn", "Show the full X-ray and the Guided Ears exercises. Turn off for a plain working compressor.",
         Unit::toggle, 0, 1, 1, "", false}
    }};
    // Type, Threshold, Ratio, Attack ms, Release ms, Knee dB, Low cut Hz, Make-up dB, Mix, then the three session switches.
    static constexpr std::array<Patch, 12> presets {{
        {"Start Here", "Pull Threshold down until the curtain moves, then switch Listen to Delta.",
         {vca, -18, 4, 10, 120, 6, 20, 0, 1, output, 1, 1}},
        {"Steady Voice", "Slow, kind levelling for a sung line. Aim for 3 to 6 dB on the loud words.",
         {opto, -17, 3, 10, 400, 12, 80, 3, 1, output, 1, 1}},
        {"Pinned Voice", "Fast and firm. Listen between the phrases for breath rushing up.",
         {fet, -18, 8, .8f, 60, 3, 100, 4, 1, output, 1, 1}},
        {"Pick, Kept", "A slow attack lets the pick through and holds the body of the note.",
         {vca, -22, 3, 30, 150, 6, 60, 2, 1, output, 1, 1}},
        {"Pick, Shaved", "The same settings with a fast attack. Flip between the two and hear the snap go.",
         {vca, -22, 3, .3f, 150, 6, 60, 2, 1, output, 1, 1}},
        {"Drum Bus Glue", "2 to 4 dB at most. Raise Low cut until the kick stops ducking the cymbals.",
         {vca, -14, 4, 30, 100, 3, 90, 1, 1, output, 1, 1}},
        {"Room Smash", "Crushed hard, then mixed in under the dry drums. Move Mix and listen to the room grow.",
         {fet, -30, 20, .1f, 60, 0, 60, 6, .35f, output, 1, 1}},
        {"Warm Blanket", "Slow and wide for a whole mix. The harder it is pushed, the firmer it holds.",
         {variMu, -12, 2.5f, 40, 600, 18, 60, 1, 1, output, 1, 1}},
        {"Bass, Level", "Evens out a bass line note to note without flattening the pluck.",
         {opto, -22, 5, 15, 250, 9, 20, 3, 1, output, 1, 1}},
        {"Strum Tamer", "Catches the loud down-strokes of a strummed acoustic and leaves the rest alone.",
         {variMu, -16, 3, 12, 220, 12, 90, 2, 1, output, 1, 1}},
        {"Whisper Up", "Heavy levelling with make-up, to bring the quiet words forward.",
         {opto, -34, 3, 12, 500, 15, 80, 8, 1, output, 1, 1}},
        {"Breathing Wrong", "On purpose: release too fast, threshold too low. This is pumping. Now fix it.",
         {vca, -30, 10, 1, 40, 0, 20, 6, 1, output, 1, 1}}
    }};

    // What the chosen type really does with the current knobs. The panel prints these,
    // so a learner sees that an opto cell asked for 1 ms answers in about ten.
    struct Character {
        float attackMs = 0;    // time for the gain to cover about two thirds of a sudden 10 dB overshoot
        float releaseMs = 0;   // time to give back about two thirds of it
        float tailMs = 0;      // the slow second stage of release, or 0 when there is none
        float kneeDb = 0;      // effective knee width, including the cell's own
        float ratio = 1;       // effective ratio 10 dB above the threshold
        bool feedback = false; // detector listens after the gain cell
        bool rms = false;      // detector averages power, as opposed to following peaks
    };
    static Character character(const Settings&) noexcept;
    // Steady-state output level for a steady input level, in dBFS, before Make-up and Mix.
    static float curve(const Settings&, float inputDb) noexcept;

    struct View {
        // Waveform lanes hold the lowest and highest sample of the mono sum in each column.
        // `out` is the compressed signal after Make-up or Match and Mix, whatever Listen is set to.
        // `shaved` is the Delta signal. `detector` is the level the gain computer acts on, in dBFS.
        // `reduction` is gain reduction in dB, zero or negative.
        enum Lane : size_t { inLow, inHigh, outLow, outHigh, shavedLow, shavedHigh, detector, reduction, lanes };
        dawn::glass::Trace<lanes> trace;
        std::atomic<float> reductionNow {0};   // gain reduction right now, dB, zero or negative
        std::atomic<float> matched {0};        // gain Match is applying, dB
        std::atomic<float> loudnessIn {-70};   // short-term loudness of the input, LUFS
        std::atomic<float> loudnessOut {-70};  // short-term loudness of what is heard, LUFS
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept {}
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept {}

private:
    struct Filter {
        double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<double, 2> s1 {}, s2 {};
        double tick(double x, size_t i) noexcept;
    };
    struct Weight {
        Filter shelf, cut;
        double power(dawn::Frame) noexcept;
    };
    // Three seconds of ten-millisecond energy sums. Output has its own meter
    // because gain may have changed considerably within those three seconds.
    using Energy = std::array<double, 3>;
    std::array<Weight, 3> meters {};
    std::array<Energy, 300> history {};
    Energy bucket {}, total {};
    size_t cursor = 0, filled = 0;
    int interval = 0, elapsed = 0, active = 0;
    double matching = 0, wanted = 0, matchStep = 0, slew = 0;
    float automatic = 0;
    bool audible = false;
    void measure(dawn::Frame, dawn::Frame, dawn::Frame) noexcept;

    struct Average {
        double first = 0, second = 0;
        double tick(double, double) noexcept;
    };
    struct Peak {
        float value = 0;
        int remaining = 0;
        float tick(float, int, float) noexcept;
    };
    struct Cell {
        float rise = 0, fall = 0, slope = 0, width = 0, ratio = 1;
        float front = 0, warmth = 0, edge = 0;
    } cell;
    dawn::Smoother<count> params;
    Settings last {};
    Topology family = vca;
    std::array<Average, 2> power {};
    Peak crest;
    std::array<double, 2> bass {};
    double pivot = 0;
    Filter highpass;
    double reduction = 0, slow = 0, memory = 0;
    float rate = 48000, averageStep = 0, memoryStep = 0, peakDecay = 0;
    float sensed = -90, gain = 1, applied = 0;
    float startDb = 0, startEven = 0, startOdd = 0, even = 0, odd = 0;
    int hold = 0, fade = 0, changing = 0;
    std::array<float, 3> monitor {};
    int selecting = 0;
    int hop = 0, column = 0;
    dawn::glass::Trace<View::lanes>::Column lanes {};

    void tune(const Settings&) noexcept;
    float control(dawn::Frame, const Settings&) noexcept;
    void draw(dawn::Frame, dawn::Frame, dawn::Frame) noexcept;
};

} // namespace pressglass
