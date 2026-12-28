#pragma once

#include "Pattern.h"

namespace patter {

class Patter {
public:
    static constexpr auto name = "Patter";
    static constexpr bool instrument = false;
    static constexpr bool usesTempo = true;
    static constexpr double tail = 2.0;
    enum Parameter : size_t { floorDb, gap, sort, colour, decay, accent, direct, kit, output,
                              metre, bars, pull, guide, sync, count };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"floor", "Floor", "Only attacks above this level can trigger the kit. Lower for a quiet input.", Unit::db, -66, -8},
        {"gap", "Gap", "Shortest gap between audio hits. Raise it if one strum triggers twice.", Unit::ms, 24, 275, .65f},
        {"sort", "Listen for", "Auto sorts by brightness. Pick a single surface to turn every attack into that sound.", Unit::choice, 0, 3, 1, "Auto|Felt|Nib|Paper"},
        {"colour", "Colour", "Move the kit from a big, dark desk to a little bright one."},
        {"decay", "Tail", "The ring of the nib, the rustle of paper, the weight of the felt."},
        {"accent", "Touch", "How strongly your dynamics change the sound. MIDI always keeps the original hit velocity."},
        {"direct", "Dry", "Level of the original input. Turn down for drum replacement."},
        {"kit", "Kit", "Level of live hits and the loop. The guide stays separate."},
        {"output", "Output", "Final level of dry, kit and guide.", Unit::db, -30, 6},
        {"metre", "Metre", "Switch on Guide to hear the accents. 3/4 groups six eighths in pairs and 6/8 in threes.", Unit::choice, 0, 4, 1, "4/4|3/4|6/8|5/4|12/8", false},
        {"bars", "Bars", "How many bars you tapped. Sets the grid and the tempo of the MIDI file.", Unit::choice, 0, 3, 1, "1 bar|2 bars|4 bars|8 bars", false},
        {"pull", "Pull", "Slide towards the nearest sixteenth note. Zero leaves every hit where you played it.", Unit::percent, 0, 1, 1, "", false},
        {"guide", "Guide", "Add soft beat accents during preview only. These never go in the MIDI file.", Unit::toggle, 0, 1, 1, "", false},
        {"sync", "Host", "Preview and export at the host tempo when available. Off keeps your original length.", Unit::toggle, 0, 1, 1, "", false}
    }};
    static constexpr std::array<Patch, 9> presets {{
        {"Writing Desk", "Press Record, tap a rhythm, then press Finish on the next one.",
         {-37, 84, 0, .45f, .43f, .7f, .61f, .85f, -1, 0, 0, 0, 0, 0}},
        {"Muted Strings", "Play dead strums. Each one flicks a sheet of paper.",
         {-43, 95, 3, .61f, .36f, .65f, .72f, .81f, -1, 0, 0, 0, 0, 0}},
        {"Shoe on the Mat", "A soft low attack under your foot taps.",
         {-39, 133, 1, .24f, .55f, .53f, .4f, .78f, -2, 0, 0, 0, 0, 0}},
        {"Tin Nib", "One sharp point for every clean attack.",
         {-34, 64, 2, .79f, .65f, .61f, .51f, .7f, -2, 0, 0, 0, 0, 0}},
        {"Little Typewriter", "Close, light and fast enough for a fingertip roll.",
         {-47, 42, 0, .87f, .2f, .92f, .25f, .9f, -1, 0, 0, 0, 0, 0}},
        {"Carbon Paper", "Just the kit. Drag the resulting notes onto your own drums.",
         {-39, 78, 0, .38f, .56f, .71f, 0, 1, 0, 0, 0, 0, 0, 0}},
        {"Cut and Paste", "A short, even low pulse under chopped guitar.",
         {-32, 127, 1, .58f, .23f, .21f, .73f, .62f, -2, 0, 0, 0, 0, 0}},
        {"Slow Rustle", "Broad sweeps off a pick or a bowed attack.",
         {-45, 202, 3, .28f, .93f, .8f, .85f, .8f, -2, 0, 0, 0, 0, 0}},
        {"Desk in the Hall", "Dark, ringing strokes for deliberate accents.",
         {-30, 156, 0, .21f, .91f, .51f, .55f, .74f, -3, 0, 0, 0, 0, 0}}
    }};

    enum Gesture { record = 0x100, preview, clear, undo, pad, eraseHit, moveHit, addHit, setVelocity };
    enum Mode { live, armed, recording, looping };
    struct View {
        std::atomic<int> state {}, staged {}, latest {-1}, revision {};
        std::atomic<bool> canUndo {}, full {};
        std::atomic<float> input {}, progress {}, elapsed {};
        std::atomic<double> host {};
        std::array<dawn::Meter, 3> flash {};
        PatternMailbox take;
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept;
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept;
    Pattern pattern() const noexcept; // editor or session writer
    bool restore(const Pattern&) noexcept;
    static Grid grid(const Settings&, double bpm) noexcept;
private:
    struct Stroke {
        std::array<dawn::Mode, 4> body {};
        int lane = -1;
        float gain = 0, attack = 0, envelope = 0, loss = 0, previous = 0;
        float sand = 0, filter = 0, pan = 0, time = 0;
        void fire(int, float, float, float, float, float) noexcept;
        dawn::Frame tick(float noise, float dt) noexcept;
    };
    struct Detector {
        float slow = 0, energy = 0, diff = 0, peak = 0, inLevel = 0;
        float lastL = 0, lastR = 0, decaySlow = 0, decayMeter = 0;
        std::array<float, 4096> history {};
        size_t cursor = 0, lag = 0;
        int remaining = 0, window = 0, refractory = 0;
        int64_t onset = 0;
    } detector;
    std::array<Stroke, 16> strokes {};
    dawn::Mode click;
    dawn::Smoother<count> params;
    dawn::Random noise;
    Pattern kept, prior, take;
    PatternMailbox saved, incoming;
    std::atomic<uint64_t> applied {};
    Grid timing;
    float rate = 48000, threshold = 0, outGain = 1;
    double hostTempo = 0, position = 0;
    int64_t clock = 0, first = 0;
    int mode = live, next = 0, tick = 0, voice = 0, lane = -1, revision = 0;
    bool pedal = false, havePrior = false, full = false, dirty = false;

    void detect(dawn::Frame) noexcept;
    void classify() noexcept;
    void play(int index, int velocity) noexcept;
    void hit(int index, int velocity, int64_t onset) noexcept;
    void finish() noexcept;
    void store() noexcept;
    void edit(dawn::Event) noexcept;
    void loop() noexcept;
    uint32_t since(int64_t at) const noexcept;
};

} // namespace patter
