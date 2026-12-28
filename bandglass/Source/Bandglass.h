#pragma once

#include "Glass.h"
#include "Spectrum.h"

namespace bandglass {

// An equaliser you can see through. Seven bands with fixed jobs, three families of
// curve behind one set of controls, an exact "what the EQ changed" signal, a loudness
// match so that brighter never passes for better, and a hidden band for ear training.
class Bandglass {
public:
    static constexpr auto name = "Bandglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr double tail = 0;
    enum Parameter : size_t { type, lowCut, slope,
                              lowShelf, lowShelfGain,
                              lowFreq, lowGain, lowQ,
                              midFreq, midGain, midQ,
                              highFreq, highGain, highQ,
                              highShelf, highShelfGain, highCut,
                              lowShelfOn, lowOn, midOn, highOn, highShelfOn,
                              output, listen, solo, match, source, learn, count };
    enum Type { clean, console, passive };
    enum Listen { hearOutput, hearDry, hearDelta };
    enum Source { input, pinkNoise };
    // The seven bands, low to high. Solo counts the five with a gain from 1, with 0 as off.
    enum Band : size_t { cutLow, shelfLow, bellLow, bellMid, bellHigh, shelfHigh, cutHigh, bands };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"type", "Type", "The family of curve. Each one answers the same settings in its own way.", Unit::choice, 0, 2, 1,
         "Clean|Console|Passive"},
        {"lowCut", "Low cut", "Removes everything below this. At 20 Hz it is out of circuit.", Unit::freq, 20, 1000, .5f},
        {"slope", "Slope", "How steeply the two cuts fall away for each octave.", Unit::choice, 0, 1, 1, "12 dB|24 dB"},
        {"lowShelf", "Low shelf", "Where the low shelf turns. Everything below is raised or lowered together.", Unit::freq, 30, 600, .5f},
        {"lowShelfGain", "Low shelf gain", "Raise or lower the bottom as a whole.", Unit::db, -18, 18},
        {"lowFreq", "Low", "Centre of the low band. Mud and boxiness live around here.", Unit::freq, 20, 1200, .5f},
        {"lowGain", "Low gain", "Boost or cut around the low band's centre.", Unit::db, -18, 18},
        {"lowQ", "Low Q", "How narrow the low band is. Small is wide and gentle, large is narrow and surgical.", Unit::number, .3f, 12, .45f},
        {"midFreq", "Mid", "Centre of the middle band. Honk, bite and the body of most instruments.", Unit::freq, 200, 6000, .5f},
        {"midGain", "Mid gain", "Boost or cut around the middle band's centre.", Unit::db, -18, 18},
        {"midQ", "Mid Q", "How narrow the middle band is. Small is wide and gentle, large is narrow and surgical.", Unit::number, .3f, 12, .45f},
        {"highFreq", "High", "Centre of the high band. Presence, edge and harshness.", Unit::freq, 1000, 16000, .5f},
        {"highGain", "High gain", "Boost or cut around the high band's centre.", Unit::db, -18, 18},
        {"highQ", "High Q", "How narrow the high band is. Small is wide and gentle, large is narrow and surgical.", Unit::number, .3f, 12, .45f},
        {"highShelf", "High shelf", "Where the high shelf turns. Everything above is raised or lowered together.", Unit::freq, 1500, 16000, .5f},
        {"highShelfGain", "High shelf gain", "Raise or lower the top as a whole. This is where air is.", Unit::db, -18, 18},
        {"highCut", "High cut", "Removes everything above this. At 20 kHz it is out of circuit.", Unit::freq, 1000, 20000, .5f},
        {"lowShelfOn", "Low shelf on", "Take the low shelf in and out to hear if it is helping.", Unit::toggle},
        {"lowOn", "Low on", "Take the low band in and out to hear if it is helping.", Unit::toggle},
        {"midOn", "Mid on", "Take the middle band in and out to hear if it is helping.", Unit::toggle},
        {"highOn", "High on", "Take the high band in and out to hear if it is helping.", Unit::toggle},
        {"highShelfOn", "High shelf on", "Take the high shelf in and out to hear if it is helping.", Unit::toggle},
        {"output", "Output", "Level after the equaliser. Match takes this over while it is on.", Unit::db, -18, 18},
        {"listen", "Listen", "Output, the untouched input, or only what the equaliser changed.", Unit::choice, 0, 2, 1,
         "Output|Dry|Delta", false},
        {"solo", "Solo", "Hear only the part of the sound one band reaches, whatever its gain.", Unit::choice, 0, 5, 1,
         "Off|Low shelf|Low|Mid|High|High shelf", false},
        {"match", "Match", "Keeps the output as loud as the input, so you judge the tone and not the volume.",
         Unit::toggle, 0, 1, 1, "", false},
        {"source", "Source", "Play the track, or steady pink noise for practising with no music to hand.", Unit::choice, 0, 1, 1,
         "Input|Pink noise", false},
        {"learn", "Learn", "Show the full X-ray and the Guided Ears exercises. Turn off for a plain working equaliser.",
         Unit::toggle, 0, 1, 1, "", false}
    }};
    // Type, Low cut Hz, Slope, Low shelf Hz and dB, then Hz, dB and Q for Low, Mid and High,
    // High shelf Hz and dB, High cut Hz, the five band switches, Output dB, then the session switches.
    static constexpr std::array<Patch, 12> presets {{
        {"Start Here", "Drag the middle dot around, then switch Listen to Delta.",
         {clean, 20, 0, 100, 0, 250, 0, 1, 1000, 6, 1, 4000, 0, 1, 8000, 0, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Voice, Cleared", "A sung line: the rumble out, a little mud out, a little air in.",
         {clean, 90, 0, 100, 0, 260, -3, 1.2f, 1000, 0, 1, 4000, 1.5f, .8f, 10000, 2.5f, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Acoustic, Unboxed", "A strummed guitar close to the microphone, with the boom taken out.",
         {clean, 80, 0, 110, -2, 220, -4, 1.4f, 1000, 0, 1, 4000, 0, 1, 9000, 1.5f, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Find the Box", "Sweep this narrow boost until one note howls. That is the place to cut.",
         {clean, 20, 0, 100, 0, 400, 10, 8, 1000, 0, 1, 4000, 0, 1, 8000, 0, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Room for the Voice", "For the guitars, not the singer: a dip where the words live.",
         {clean, 20, 0, 100, 0, 250, 0, 1, 2500, -3, 1, 4000, 0, 1, 8000, 0, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Air", "A lift at the very top. Listen for breath and string noise, not for hiss.",
         {clean, 20, 0, 100, 0, 250, 0, 1, 1000, 0, 1, 4000, 0, 1, 11000, 4, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Too Bright", "On purpose. With Match on it stops sounding better. Now halve it.",
         {clean, 20, 0, 100, 0, 250, 0, 1, 1000, 0, 1, 4000, 0, 1, 6000, 9, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Kick and Bass", "Weight at the bottom and a notch where the two would fight.",
         {clean, 30, 0, 70, 3, 250, -4, 1.6f, 1000, 0, 1, 3500, 2, 1, 8000, 0, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Telephone", "Only the middle. Hear how much of a voice lives there.",
         {clean, 400, 1, 100, 0, 250, 0, 1, 1000, 0, 1, 4000, 0, 1, 8000, 0, 3200, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Console Push", "A desk-style lift in the upper middle that tightens as you turn it up.",
         {console, 60, 0, 100, 2, 250, 0, 1, 1000, 0, 1, 3000, 4, 1, 10000, 2, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Passive Lift", "Broad and gentle at both ends. Hard to make ugly.",
         {passive, 20, 0, 60, 4, 250, 0, 1, 1000, 0, 1, 4000, 0, 1, 10000, 3, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}},
        {"Flat", "Nothing in circuit. A clean start.",
         {clean, 20, 0, 100, 0, 250, 0, 1, 1000, 0, 1, 4000, 0, 1, 8000, 0, 20000, 1, 1, 1, 1, 1, 0, hearOutput, 0, 1, input, 1}}
    }};

    // What a band really is in the chosen Type. The panel prints these beside what was
    // asked for, so a learner sees that a console band narrows as it is turned up.
    struct Shape {
        float hz = 0;        // centre or corner
        float gainDb = 0;    // gain at the centre, or of the shelf's plateau
        float q = 0;         // effective Q. For the cuts, 12 or 24: the slope in dB per octave
        bool active = false; // false when the band is switched off, at 0 dB, or a cut at its end stop
    };
    static Shape shape(const Settings&, Band) noexcept;
    // Gain of one band alone at a frequency, in dB. This is the ideal curve the filter realises.
    static float band(const Settings&, Band, float hz) noexcept;
    // Gain of the whole equaliser at a frequency, in dB, before Output and Match.
    static float response(const Settings&, float hz) noexcept;

    // Ear training. The panel sends {quiz, hz, tenths of a dB}: while the gain is not zero the
    // seven bands step aside and one hidden bell of fixed width takes their place, so the answer
    // never shows in the host. Zero gain ends the round. `hidden` is that bell's curve.
    enum Gesture { quiz = 0x100 };
    static constexpr float quizQ = 1.4f;
    static float hidden(float centreHz, float gainDb, float hz) noexcept;

    struct View {
        // Spectrum of the input and of the equalised sound before Output and Match, so the two
        // differ by exactly the curve. Twelve points to the octave from 20 Hz. Each holds the
        // power in its own twelfth of an octave in dBFS, so a sine at -20 dBFS reads -20 at its
        // point and pink noise reads level across the picture. -120 when silent.
        static constexpr size_t points = 120;
        static float frequency(size_t point) noexcept { return 20.f * std::exp2(static_cast<float>(point) / 12.f); }
        std::array<std::atomic<float>, points> in {}, out {};
        std::atomic<uint32_t> frames {0};      // counts spectrum updates, at least forty a second
        std::atomic<float> matched {0};        // gain Match is applying, dB
        std::atomic<float> loudnessIn {-70};   // short-term loudness of the input, LUFS
        std::atomic<float> loudnessOut {-70};  // short-term loudness of what is heard, LUFS
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept;
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept {}

private:
    struct Stereo {
        double l = 0, r = 0;
        Stereo operator+(Stereo b) const noexcept { return {l+b.l,r+b.r}; }
        Stereo operator-(Stereo b) const noexcept { return {l-b.l,r-b.r}; }
        Stereo operator*(double k) const noexcept { return {l*k,r*k}; }
        dawn::Frame frame() const noexcept { return {static_cast<float>(l),static_cast<float>(r)}; }
    };
    struct Section {
        // State transition and output row of a trapezoidal state variable filter.
        struct Matrix { double r, t, u, direct, bandpass, lowpass; };
        Matrix m {}, step {};
        Stereo band {}, low {};
        Stereo tick(Stereo) noexcept;
        void advance() noexcept;
        void flush() noexcept;
    };
    struct Path {
        using Factors = std::array<std::array<double,2>,3>;
        std::array<Factors,2> priorPoles {}, priorZeros {};
        std::array<Section, 6> filters {};
        std::array<Section::Matrix, 6> end {};
        Shape goal {}, current {};
        double mix = 0, increment = 0;
        int fading = 0, moving = 0;
        size_t length = 0;
        bool dirty = false;
        void request(Shape, bool, int) noexcept;
        void tune(Band, bool, double, int, double) noexcept;
        Stereo run(Stereo) noexcept;
    };
    std::array<Path, bands> eq {};
    std::array<Path, 5> audition {};
    Path question;
    Settings settings {};
    bool initial = true;
    int selecting = 0;
    double rate = 48000, glide = 0;
    int fade = 0, stride = 0, untilTune = 0;
    struct Ramp {
        double value = 0, goal = 0, step = 0;
        int left = 0;
        void set(double, int) noexcept;
        double tick() noexcept;
    };
    std::array<Ramp, 8> monitor {};
    Ramp noise, trim, automatic, engaged;
    void checkFlat(int) noexcept;
    dawn::Random random;
    std::array<double, 10> noisePole {}, noiseZero {}, memory {};
    double noiseGain = 0;
    double pink() noexcept;

    struct Weight {
        struct Biquad {
            double b0, b1, b2, a1, a2;
            Stereo z1 {}, z2 {};
            Stereo tick(Stereo) noexcept;
        } shelf, cut;
        double power(Stereo) noexcept;
    };
    std::array<Weight, 3> meter {};
    using Energy = std::array<double, 3>;
    std::array<Energy, 300> history {};
    Energy bucket {}, total {}, moment {};
    std::array<Energy, 30> blocks {};
    size_t block = 0, available = 0;
    size_t cursor = 0, filled = 0;
    int interval = 0, elapsed = 0, active = 0;
    double matching = 0, wanted = 0, matchStep = 0, slew = 0;
    bool audible = false;
    void measure(Stereo, Stereo, Stereo) noexcept;
    Spectrum spectrum;
};

} // namespace bandglass
