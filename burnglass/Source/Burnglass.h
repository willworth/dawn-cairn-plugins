#pragma once

#include "Glass.h"
#include "Spectrum.h"

namespace burnglass {

// A saturator in parallel with a wire. Only the difference made by the
// non-linear stage goes through the oversampling filters and back.
class Burnglass {
public:
    static constexpr auto name = "Burnglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr double tail = 0;
    enum Parameter : size_t { type, drive, focus, bias, mix, output, listen, match, source, learn, count };
    enum Type { tube, tape, transformer, clip };
    enum Listen { hearOutput, hearDry, hearDelta };
    enum Source { input, testTone };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"type", "Type", "Four ways to bend a peak. Compare them with the same Drive and Match on.",
         Unit::choice, 0, 3, 1, "Tube|Tape|Transformer|Clip"},
        {"drive", "Drive", "Turn up to reach the bend sooner. At zero the stage is out of circuit.", Unit::db, 0, 30},
        {"focus", "Focus", "Left pushes bass harder, right pushes treble harder. The opposite tilt follows the bend.", Unit::db, -9, 9},
        {"bias", "Bias", "Tube only. Make the two halves less alike to bring out the octave above the note.", Unit::percent},
        {"mix", "Mix", "Blend the saturated sound with the original. At zero you hear the clean track.", Unit::percent},
        {"output", "Output", "Level after the blend. Match takes this over while it is on.", Unit::db, -24, 24},
        {"listen", "Listen", "Compare the result with the original or hear only what changed.",
         Unit::choice, 0, 2, 1, "Output|Dry|Delta", false},
        {"match", "Match", "Bring Output back to the loudness of Dry. Give it a few seconds of music.",
         Unit::toggle, 0, 1, 1, "", false},
        {"source", "Source", "Replace the track with one pure note to hear the extra notes the bend makes.",
         Unit::choice, 0, 1, 1, "Input|Test tone", false},
        {"learn", "Learn", "Show Guided Ears. Switch off by hand to put away the lessons and keep the level.",
         Unit::toggle, 0, 1, 1, "", false}
    }};
    static constexpr std::array<const char*,4> names {"Tube","Tape","Transformer","Clip"};
    static constexpr std::array<const char*,4> description {{
        "Uneven halves bring out the second harmonic, an octave up.",
        "A soft third harmonic, a little more bass and a softer top.",
        "The low notes grow odd harmonics. The top stays clear.",
        "Flatten the peaks. The third, fifth and higher odd harmonics give it bite."
    }};
    // Type, Drive and Focus in dB, Bias, Mix, Output in dB, then four session switches.
    static constexpr std::array<Patch,8> presets {{
        {"Start Here", "Drag the bend up, then hear what changed in Delta.",
         {tube, 16, 0, .8f, 1, 0, hearOutput, 1, input, 1}},
        {"Voice, A Step Closer", "A little of the octave above a sung note, mixed back in.",
         {tube, 15, 2, .88f, .55f, 0, hearOutput, 1, input, 1}},
        {"Worn Strings", "A softer pick and a little weight under the chord.",
         {tape, 16, 1, .8f, .8f, 0, hearOutput, 1, input, 1}},
        {"Small Speaker", "Give a low bass line some higher notes to carry the tune.",
         {transformer, 21, -2, .8f, .9f, 0, hearOutput, 1, input, 1}},
        {"Drum Tops", "Trim the tallest hits. Listen for the knock that remains.",
         {clip, 16, 0, .8f, .62f, 0, hearOutput, 1, input, 1}},
        {"Parallel Grit", "A rough edge tucked under the clean guitar.",
         {clip, 24, 3, .8f, .25f, 0, hearOutput, 1, input, 1}},
        {"Too Far", "Flat tops and a rasp. Back Drive off until the notes separate.",
         {clip, 28, 0, .8f, 1, 0, hearOutput, 1, input, 1}},
        {"Clean", "Drive at zero. Turn it up from here.",
         {tube, 0, 0, .8f, 1, 0, hearOutput, 1, input, 1}}
    }};

    // Signed amplitudes at the stage itself, between the two Focus shelves.
    // The transformer feeds it only the bottom of the signal. Tape tone and
    // removal of the valve's DC offset follow it. No Mix or output trim here.
    static float curve(const Settings&, float x) noexcept;
    static constexpr double toneHz = 110, amplitude = .25;
    struct View {
        static constexpr size_t points = 120, samples = 240;
        static float frequency(size_t point) noexcept { return 20.f * std::exp2(static_cast<float>(point)/12.f); }
        std::array<std::atomic<float>,points> in {}, out {}, delta {}; // before level compensation, dBFS
        std::atomic<uint32_t> frames {0};
        std::array<std::atomic<float>,7> harmonics {}; // H2 to H8, dB relative to H1
        std::atomic<float> thd {0}; // percent, including orders above H8
        dawn::glass::Trace<2*samples, 4> wave; // dry, wet pairs at a rising crossing
        std::atomic<float> stageIn {0}, stageOut {0}; // one actual pair at 8x
        std::atomic<float> reach {0}, typical {0}; // stage peak and RMS
        std::atomic<float> peakIn {0}, peakOut {0}; // sample peaks before Match
        std::atomic<float> loudnessIn {-90}, loudnessWet {-90}, loudnessOut {-90}, matched {0};
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept {}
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
    struct Ramp {
        double value = 0, goal = 0, step = 0;
        int left = 0;
        void set(double, int) noexcept;
        double tick() noexcept;
        double db() noexcept;
        double cached = 1;
    };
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

    // Polyphase half bands. The two branches are cascades of first-order
    // allpasses at the lower rate. Take the later decimation phase so no
    // extra input sample has to be held back.
    template<size_t N> struct Half {
        std::array<Stereo,N> up {}, down {};
        static Stereo leg(Stereo v, size_t start, const std::array<double,N>& taps, std::array<Stereo,N>& memory) noexcept {
            for (size_t j = start; j < N; j += 2) {
                const auto y = memory[j]+v*taps[j];
                memory[j] = v-y*taps[j];
                v = y;
            }
            return v;
        }
        void expand(Stereo x, const std::array<double,N>& taps, Stereo* pair) noexcept {
            pair[0] = leg(x,0,taps,up);
            pair[1] = leg(x,1,taps,up);
        }
        Stereo reduce(const Stereo* pair, const std::array<double,N>& taps) noexcept {
            return (leg(pair[0],1,taps,down)+leg(pair[1],0,taps,down))*.5;
        }
        void clearTiny() noexcept;
    };
    Half<11> first;
    Half<5> second;
    Half<4> third;

    struct Pole {
        Stereo z {};
        Stereo low(Stereo, double) noexcept;
        Stereo tilt(Stereo, double, double) noexcept;
    } pre, post, core, head, treble, dc;
    double rate = 48000, pivot = 0, low = 0, bass = 0, high = 0, blockDC = 0, envelope = 0;
    double phase = 0;
    Stereo heat {};
    double average = 0;
    Stereo fast {}, slow {}, envelopePower {};
    bool initial = true;
    int fade = 0;
    std::array<Ramp,4> families {};
    std::array<Ramp,3> monitor {};
    Ramp push, colour, balance, blend, trim, automatic, engaged, oscillator;
    Stereo stage(Stereo) noexcept;
    void observe(dawn::Frame, dawn::Frame) noexcept;
    void analyse(double) noexcept;
    double power = 0, reach = 0;
    float peakDry = 0, peakWet = 0;
    std::array<std::array<float,2>,100> peaks {};
    // 100 ms contains eleven complete cycles at every standard session rate.
    std::array<double,8> re {}, im {};
    double energy = 0, offset = 0;
    int period = 0, index = 0;
    decltype(view.wave)::Column wave {};
    double waveAt = 0, waveStep = 0;
    int waveCount = -1, wait = 0, lane = 0;
    float last = 0;
};
} // namespace burnglass
