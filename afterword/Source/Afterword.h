#pragma once

#include "Sound.h"
#include <vector>

namespace afterword {

class Afterword {
public:
    static constexpr auto name = "Afterword";
    static constexpr bool instrument = false;
    static constexpr double tail = 9;
    enum Parameter : size_t { floorDb, pause, reach, length, pitch, swell, scatter, shade, send, output, wetOnly, manual, count };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"floor", "Floor", "Set just above the room noise. A phrase starts when the input crosses this level.", Unit::db, -72, -10},
        {"pause", "Pause", "How long to wait for a real gap. Raise it if little breaths trigger a reply.", Unit::ms, 35, 800, .65f},
        {"reach", "Reach", "Maximum amount to take from the end of the phrase.", Unit::ms, 80, 2400, .64f},
        {"length", "Stretch", "Length of the answer, independent of pitch. At 1x and no Scatter you get a straight reversal.", Unit::factor, .5f, 3, .7f},
        {"pitch", "Register", "Keep the original pitch or move the answer one octave.", Unit::choice, 0, 2, 1, "Low|Unison|High"},
        {"swell", "Swell", "How far into the gap the answer takes to reach full voice."},
        {"scatter", "Scatter", "Separate the grains across time and stereo, blurring words into a breath."},
        {"shade", "Shade", "Roll the top away and leave the consonants behind."},
        {"send", "Answer", "How much of the backwards sound to add. The direct signal stays at unity."},
        {"output", "Output", "Level of the complete signal.", Unit::db, -30, 6},
        {"wetOnly", "Wet only", "Use on a send to hear just the replies.", Unit::toggle, 0, 1, 1, "", false},
        {"manual", "Hand", "Only answer when you press Reply or step on a sustain pedal.", Unit::toggle, 0, 1, 1, "", false}
    }};
    static constexpr std::array<Patch, 10> presets {{
        {"The Last Vowel", "Sing a short line. Leave a breath at the end.",
         {-44, 165, 670, 1.65f, 1, .49f, .43f, .53f, .62f, 0, 0, 0}},
        {"Carbon Copy", "One clean reversal. The next attack closes it.",
         {-47, 86, 820, 1, 1, .15f, 0, .04f, .67f, 0, 0, 0}},
        {"Smoke Under Glass", "A shadow an octave down. Try a bowed note.",
         {-48, 137, 1220, 2.45f, 0, .64f, .68f, .42f, .82f, -1, 0, 0}},
        {"Stopped Strings", "Keep the strings short and the gaps wide.",
         {-38, 67, 340, 1.27f, 1, .34f, .17f, .39f, .79f, 0, 0, 0}},
        {"Sparrows", "Tiny high replies to a muted guitar or a hand drum.",
         {-40, 51, 230, .83f, 2, .17f, .52f, .42f, .8f, -1, 0, 0}},
        {"Unwritten Choir", "A long, scattered lift with the words rubbed away.",
         {-49, 230, 1540, 2.81f, 1, .65f, .95f, .68f, .91f, -1, 0, 0}},
        {"Silver Breath", "Let a high answer curl out of a low voice.",
         {-46, 191, 880, 1.84f, 2, .69f, .58f, .66f, .68f, 0, 0, 0}},
        {"Wet Pavement", "Short brass-coloured echoes for harmonica or electric guitar.",
         {-43, 110, 510, 1.15f, 1, .23f, .29f, .22f, .6f, 0, 0, 0}},
        {"Longhand", "A whole ending, backwards. Play the next note to interrupt.",
         {-48, 340, 2280, 1, 1, .22f, 0, .26f, .66f, 0, 0, 0}},
        {"Felt Shadow", "Just enough low air to join two close-miked phrases.",
         {-43, 150, 720, 1.58f, 0, .39f, .39f, .81f, .49f, 0, 0, 0}}
    }};

    enum Gesture { reply = 0x100, cut, testNote };
    enum Phase { listening, playing, waiting, answering, interrupted };
    struct View {
        static constexpr size_t width = 256;
        std::atomic<int> state {listening}, head {}, replies {};
        std::atomic<float> input {}, progress {}, captured {};
        std::array<std::atomic<float>, width> direct {}, backwards {};
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept;
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept;

private:
    // The recorder never contains returned sound. Every reader is bounded to one
    // ending and expires before the ring could overwrite its oldest sample.
    struct Grain {
        int age = 0;
        float offset = 0, drift = 0, pan = 0;
    };
    struct Answer {
        int64_t end = 0;
        int span = 0, duration = 0, pos = 0, grainSize = 0;
        float speed = 1, spread = 0, rise = 0, fade = 1;
        dawn::Frame filtered {};
        bool dying = false;
        std::array<Grain, 4> grains {};
        bool active() const noexcept { return pos < duration; }
    };
    std::vector<dawn::Frame> tape;
    std::array<Answer, 2> answers {};
    dawn::Smoother<count> params;
    dawn::Random noise;
    std::array<dawn::Mode, 10> testString {};
    int testTime = -1, history = 0;
    int64_t clock = 0, start = 0, lastSound = 0, latestTrigger = -1;
    int peakClock = 0, column = 0, replies = 0, current = 0, voiced = 0, step = 0;
    float rate = 48000, threshold = 0, level = 0, release = 0, filter = 0, kill = 0;
    float dryPeak = 0, wetPeak = 0, phrasePeak = 0, decay = 0, direct = 1, dryStep = 0;
    float outGain = 1, lastSpan = 0;
    bool heard = false, autoPending = false, pedal = false, pendingReply = false;

    void interrupt() noexcept;
    void trigger(bool byHand) noexcept;
    void scatterGrain(Grain&, const Answer&) noexcept;
    void alignGrain(Grain&, const Answer&, float axis, float slope) const noexcept;
    dawn::Frame read(const Answer&, float back) const noexcept;
    dawn::Frame render(Answer&) noexcept;
};

} // namespace afterword
