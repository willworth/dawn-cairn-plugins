#pragma once

#include "Glass.h"
#include "Spectrum.h"

namespace sandglass {

// One linked decision, two ways to act on it. The detector never listens to the
// result. Changing what you hear cannot change what the next syllable does.
class Sandglass {
public:
    static constexpr auto name = "Sandglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr double tail = 0;
    enum Parameter : size_t { frequency, width, threshold, range, speed, mode, listen, learn, count };
    enum Speed { fast, medium, slow };
    enum Mode { split, wide };
    enum Listen { output, dry, delta, detector };
    enum Gesture { clear = 0x100 };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"frequency", "Frequency", "Centre of the band. Choose Detector and sweep until the troublesome sound stands out.",
         Unit::freq, 2000, 12000, .68f},
        {"width", "Width", "How much either side of the centre to include. Wider catches more hiss and more of the word."},
        {"threshold", "Threshold", "How close the band must come to the whole voice. At -9 dB it acts when the band is less than 9 dB below the voice.",
         Unit::db, -24, 0},
        {"range", "Range", "The most it can turn down, in dB. Start with 4 or 5. At zero nothing changes.", Unit::db, 0, 18},
        {"speed", "Speed", "Fast catches the start of a T. Slow lets the first few milliseconds through and takes longer to let go.",
         Unit::choice, 0, 2, 1, "Fast|Medium|Slow"},
        {"mode", "Mode", "Split turns down just the band. Wide turns the whole sound down for the same moment.",
         Unit::choice, 0, 1, 1, "Split|Wide"},
        {"listen", "Listen", "Compare Output with Dry, hear what came out in Delta, or find the hiss with Detector.",
         Unit::choice, 0, 3, 1, "Output|Dry|Delta|Detector", false},
        {"learn", "Learn", "Show the listening guides and the Guided Ears notebook.", Unit::toggle, 0, 1, 1, "", false}
    }};
    // Centre Hz, Width, Threshold dB, Range dB, Speed, Mode and two session switches.
    static constexpr std::array<Patch, 9> presets {{
        {"Start Here", "Loop a line with an S. Try Detector to find it, then Delta to check what goes.",
         {6600, .45f, -9, 5, medium, split, output, 1}},
        {"Just the Edge", "A small cut on the brightest sounds. No more than 3 dB.",
         {7800, .32f, -6, 3, medium, split, output, 1}},
        {"Lower Sh", "A softer, lower rush of air. Listen for the start of a word like shoe.",
         {4000, .46f, -8, 6, medium, split, output, 1}},
        {"Short T", "Catch the little tick at the end of a word, then let go quickly.",
         {8400, .54f, -10, 5, fast, split, output, 1}},
        {"Whole Voice", "Duck the whole word for a moment. Check for a dip in the note underneath.",
         {6600, .45f, -9, 4, medium, wide, output, 1}},
        {"Keep the Front", "Leave the first edge alone and soften a long S behind it.",
         {6500, .5f, -9, 6, slow, split, output, 1}},
        {"Cymbal Wash", "Let the stick through. Tuck the bright wash back into the kit.",
         {8800, .68f, -10, 5, slow, split, output, 1}},
        {"Wound Strings", "A narrow band for the squeak between chords. Follow the slide with Detector.",
         {3500, .22f, -12, 7, fast, split, output, 1}},
        {"Too Much", "A lisp on purpose. Bring Range back until the S sounds like an S again.",
         {6400, 1, -20, 18, fast, split, output, 1}}
    }};
    struct Timing { float attackMs, releaseMs; };
    static constexpr std::array<Timing, 3> times {{{.16f, 8}, {.65f, 14}, {4, 25}}};

    struct Curve { float detectorDb, reductionDb; };
    // Gain of the audition path and the deepest possible cut, both in dB.
    static Curve response(const Settings&, float hz, float sampleRate = 48000) noexcept;
    static float centre(float requested, float sampleRate) noexcept;

    struct View {
        // Five millisecond stereo RMS levels, strongest relative level and
        // deepest cut. Margin holds the strongest excess over the threshold
        // that was actually in force, even during automation. All in dB.
        enum Lane : size_t { input, band, verdict, reduction, after, removed, margin, lanes };
        dawn::glass::Trace<lanes> trace;
        std::atomic<float> reductionNow {0}, rate {48000};
        std::atomic<uint32_t> caught {0};
        std::atomic<float> deepest {0}, typical {0}; // mean of event peaks
        std::atomic<float> foundHz {0}, spread {0}, confidence {0}; // standard deviation in octaves
        static constexpr size_t points = 120;
        static float frequency(size_t i) noexcept { return 20.f * std::exp2(static_cast<float>(i) / 12.f); }
        std::array<std::atomic<float>, points> in {}, out {};
        std::atomic<uint32_t> frames {0};
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept;
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept {}

private:
    struct Band {
        double g = 0, k = 0, scale = 0;
        struct State { double first = 0, second = 0; };
        State left, right;
        float tick(float x, State&) const noexcept;
        void tune(float centreHz, float amount, float rateHz) noexcept;
    } filter;
    struct Power {
        float first = 0, second = 0;
        float tick(float power, float step) noexcept;
    } whole, selected;
    dawn::Smoother<count> params;
    Settings previous {};
    struct Rates { float attack, release; };
    std::array<Rates, 3> steps {};
    float rate = 48000, average = 0, attack = 0, release = 0, loss = 0;
    float blend = 0;
    int fade = 0, selecting = 0;
    std::array<float, 4> weights {};
    int column = 0;
    double clock = 0;
    std::array<double, 4> energy {};
    float verdict = -120, margin = -120, peakLoss = 0;
    int quiet = 0;
    bool skipPartial = false;
    uint32_t events = 0;
    float eventPeak = 0, maximum = 0;
    double completed = 0;
    Spectrum spectrum;
    struct Estimate {
        double mass = 0, first = 0, second = 0;
        int age = 0;
    } estimate;
    void find() noexcept;
    void tally(float cut, float relative) noexcept;
    void draw(dawn::Frame, dawn::Frame, dawn::Frame, dawn::Frame, float) noexcept;
};
} // namespace sandglass
