#pragma once

#include "Glass.h"

#include <memory>
#include <span>
#include <vector>

namespace spyglass {

// A finished record to hold a mix against. It goes on the master, plays a reference
// recording beside the mix at the same loudness, and lets the ear and the eye compare
// the two a region at a time. It never changes the mix: with Listen on Mix and nothing
// narrowing what is heard, what leaves is what came in, bit for bit.
class Spyglass {
public:
    static constexpr auto name = "Spyglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr bool usesTransport = true; // wants to know when the host plays and when it renders offline
    static constexpr double tail = 0;
    static constexpr size_t slots = 4;
    enum Parameter : size_t { listen, slot, match, trim, window, windowLow, windowHigh, image, run, learn, count };
    enum Listen { mix, reference };
    enum Image { stereo, mono, side };
    enum Run { withHost, always };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"listen", "Listen", "Your mix, or the reference record at the same loudness.", Unit::choice, 0, 1, 1,
         "Mix|Reference", false},
        {"slot", "Reference", "Which of the four loaded records to compare with.", Unit::choice, 0, 3, 1, "1|2|3|4", false},
        {"match", "Match", "Plays the reference as loud as your mix, so you compare the sound and not the volume.",
         Unit::toggle, 0, 1, 1, "", false},
        {"trim", "Reference level", "Nudges the reference up or down after Match. With Match off, this is its whole level.",
         Unit::db, -12, 12, 1, "", false},
        {"window", "Window", "Hear only one region of the spectrum, in the mix and the reference alike.", Unit::toggle},
        {"windowLow", "From", "The bottom edge of the window.", Unit::freq, 20, 20000, .3f},
        {"windowHigh", "To", "The top edge of the window.", Unit::freq, 20, 20000, .3f},
        {"image", "Image", "Stereo as it is, both speakers folded to mono, or only what differs between left and right.",
         Unit::choice, 0, 2, 1, "Stereo|Mono|Side"},
        {"run", "Run", "The reference moves with the host's transport, or keeps playing when the host is stopped.",
         Unit::choice, 0, 1, 1, "With host|Always", false},
        {"learn", "Learn", "Show the Guided Ears exercises and the words on the picture. Turn off for a plain working tool.",
         Unit::toggle, 0, 1, 1, "", false}
    }};
    // The factory settings are ways of listening: Window, From Hz, To Hz and Image.
    // They leave Listen, the chosen reference, Match, its level, Run and Learn alone.
    static constexpr std::array<Patch, 10> presets {{
        {"Whole Mix", "Everything, in stereo. Switch Listen between Mix and Reference.",
         {mix, 0, 1, 0, 0, 20, 20000, stereo, withHost, 1}},
        {"Bottom Octave", "Below 80 Hz: how much weight is there, and how long does it ring?",
         {mix, 0, 1, 0, 1, 20, 80, stereo, withHost, 1}},
        {"Bass", "60 to 250 Hz: the kick and the bass, and whether one hides the other.",
         {mix, 0, 1, 0, 1, 60, 250, stereo, withHost, 1}},
        {"Low Mids", "200 to 500 Hz: warmth on a good day, mud on a bad one.",
         {mix, 0, 1, 0, 1, 200, 500, stereo, withHost, 1}},
        {"Middle", "500 Hz to 2 kHz: where the voice and the guitars have to share.",
         {mix, 0, 1, 0, 1, 500, 2000, stereo, withHost, 1}},
        {"Presence", "2 to 6 kHz: how far forward the voice stands.",
         {mix, 0, 1, 0, 1, 2000, 6000, stereo, withHost, 1}},
        {"Air", "Above 6 kHz: breath, cymbals and how bright the record really is.",
         {mix, 0, 1, 0, 1, 6000, 20000, stereo, withHost, 1}},
        {"Mono Check", "Both speakers as one. What goes missing?",
         {mix, 0, 1, 0, 0, 20, 20000, mono, withHost, 1}},
        {"Sides Only", "Only what differs between left and right. Width lives here.",
         {mix, 0, 1, 0, 0, 20, 20000, side, withHost, 1}},
        {"Small Speaker", "150 Hz to 6 kHz in mono: a phone, a radio, a laptop.",
         {mix, 0, 1, 0, 1, 150, 6000, mono, withHost, 1}}
    }};

    // Twelve points to the octave from 20 Hz, as in Bandglass. Each holds the power in its own
    // twelfth of an octave in dBFS, so pink noise reads level. -120 when silent.
    static constexpr size_t points = 120;
    static float frequency(size_t point) noexcept { return 20.f * std::exp2(static_cast<float>(point) / 12.f); }

    // What can be said about a stretch of sound in numbers.
    struct Analysis {
        float loudness = -70;    // integrated loudness, LUFS (BS.1770, gated)
        float peak = -120;       // highest sample, dBFS
        float crest = 0;         // peak above loudness, dB: small means squashed, large means open
        float width = -60;       // level of the sides against the middle, dB. -60 is mono
        float lowWidth = -60;    // the same below 150 Hz
        float correlation = 1;   // +1 is mono, 0 is unrelated speakers, below 0 cancels in mono
        std::array<float, points> spectrum {}; // long-term average, dBFS per point
        bool valid = false;
    };

    // One reference recording, already at the session's sample rate. Immutable once made.
    struct Clip {
        static constexpr double longest = 600; // seconds kept from the start of a file
        std::vector<float> left, right;        // the same length
        float rate = 0;                        // the rate it was resampled to
        Analysis whole;                        // of the whole clip
        std::vector<double> energy;            // cumulative stereo K-weighted energy at 10 ms boundaries, for loop matching
        size_t size() const noexcept { return left.size(); }
    };
    // Resamples a decoded file to the session rate and measures it. Mono files give `right`
    // empty or equal to `left`. Slow, and allocates: never call it on the audio thread.
    // Null when there is nothing to keep.
    static std::shared_ptr<const Clip> make(std::span<const float> left, std::span<const float> right,
                                            double fileRate, float sessionRate);
    // Measures part of a clip, for the loop the user chose. Slow: not for the audio thread.
    static Analysis analyse(const Clip&, size_t from, size_t to);

    // The plugin owns every clip and the engine only borrows it. `offer` may be called from
    // any thread; null empties the slot. The audio thread takes the offer up at its next
    // update(), prepare() or reset() and shows what it is using in `view.held`. The owner
    // keeps a clip alive until two things are true: `held` for that slot shows a different
    // one, and every host call that was running when the replacement was offered has
    // returned. The second matters because such a call may have taken the old offer up
    // and not have shown it yet. Records.cpp does exactly this.
    // A clip made for another sample rate is treated as an empty slot.
    void offer(size_t slot, const Clip*) noexcept;

    // Panel gestures, as {kind, slot, sample}. A loop with `to` at or before `from` is the
    // whole clip. Loops belong to the slot, are kept when its clip changes, and are clamped
    // to the clip in use. `forget` (slot and sample ignored) starts the long averages again.
    enum Gesture { loopFrom = 0x100, loopTo, seek, forget };

    struct View {
        // Spectra a moment at a time, as heard at matched level but before Window and Image,
        // so the two curves lie on one scale: the mix, and the chosen reference.
        std::array<std::atomic<float>, points> mix {}, reference {};
        // The same, averaged in power since the last `forget` while both were moving.
        std::array<std::atomic<float>, points> mixAverage {}, referenceAverage {};
        std::atomic<uint32_t> frames {0};  // counts spectrum updates, at least forty a second
        std::atomic<float> averaged {0};   // seconds of sound in the long averages
        std::atomic<float> matched {0};    // gain on the reference now, dB: Match plus Reference level
        struct Meter {
            std::atomic<float> loudness {-70};   // short-term, LUFS
            std::atomic<float> integrated {-70}; // gated, over what has been averaged, LUFS
            std::atomic<float> peak {-120};      // highest sample since `forget`, dBFS
            std::atomic<float> width {-60};      // sides against middle, dB
            std::atomic<float> lowWidth {-60};   // the same below 150 Hz
            std::atomic<float> correlation {1};
        };
        // The reference's meter reads the record as it is, before Match and Reference level.
        Meter mixMeter, referenceMeter;
        std::array<std::atomic<const Clip*>, slots> held {};
        std::array<std::atomic<int>, slots> position {}; // playhead in each slot's clip, in samples
        std::atomic<bool> moving {false};   // the reference is playing, heard or not
        std::atomic<bool> guarded {false};  // the host is rendering offline: the mix passes untouched
        std::atomic<bool> altered {false};  // what leaves the plugin is not the untouched mix
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept;
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept {}

private:
    struct State;
    struct Destroy { void operator()(State*) const noexcept; };
    static State* create();
    std::unique_ptr<State, Destroy> state {create()};
    std::array<std::atomic<const Clip*>, slots> offered {};
    void takeOffers() noexcept;
};

} // namespace spyglass
