#pragma once

#include "Plate.h"
#include "Halation.h"

namespace tintype {

class Tintype {
public:
    static constexpr auto name = "Tintype";
    static constexpr bool instrument = true;
    static constexpr double tail = 8;
    enum Parameter : size_t { subject, develop, position, focus, brightness, grain, width, attack, release,
                              output, usePrint, fixed, latch, fade, halo, count };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"subject", "Stock", "Choose a stock plate, or drop your own sound on the print.", Unit::choice, 0, 7, 1,
         "Porcelain|Ember|Mouth|Paper|Motor|Harbour|Pollen|Wire"},
        {"develop", "Develop", "Time to travel from the attack to the chosen frame. Fix holds one frame instead.", Unit::ms, 24, 4200, .41f},
        {"position", "Frame", "Where the note settles in the print. Drag the picture to scrub through it."},
        {"focus", "Focus", "Pull stray overtones towards the nearest whole harmonic to bring a noisy object into tune."},
        {"brightness", "Light", "Darken the upper partials or bring back their edge."},
        {"grain", "Grain", "Bring up the air, scrape or rustle measured between the peaks."},
        {"width", "Width", "Spread individual overtones across the stereo field. The fundamental stays central."},
        {"attack", "Attack", "Time for a key to open.", Unit::ms, 2, 1700, .38f},
        {"release", "Release", "Time for the sound to lose 40 dB after key-up.", Unit::ms, 28, 3300, .48f},
        {"output", "Output", "Level after the shutter.", Unit::db, -30, 6},
        {"usePrint", "My print", "Switch between the imported fingerprint and the factory plate.", Unit::toggle, 0, 1, 1, "", false},
        {"fixed", "Fix", "Start each note on the chosen frame and stay there. Frame moves the scan and the wheel rewinds it." , Unit::toggle},
        {"latch", "Latch", "Touch a note to hold it. Touch it again or turn Latch off to release.", Unit::toggle, 0, 1, 1, "", false},
        {"fade", "Fade", "Let the first flash fall away as the print develops. Zero holds the note at full strength."},
        {"halo", "Halo", "A short, diffuse reflection around the instrument."}
    }};
    static constexpr std::array<Patch, 12> presets {{
        {"Porcelain Keys", "A spoon on a cup. Hold a key and slide across the print.",
         {0, 535, .85f, .22f, .53f, .46f, .52f, 4, 831, -2, 0, 0, 0, .68f, .37f}},
        {"Worn Hammers", "A soft knock, then a warm wooden note.",
         {1, 365, .74f, .67f, .5f, .57f, .41f, 9, 530, -2, 0, 0, 0, .73f, .23f}},
        {"Vowel Study", "A small voice opening into a larger one. Move the wheel.",
         {2, 1210, .93f, 1, .52f, .62f, .49f, 192, 691, -3, 0, 0, 0, .19f, .48f}},
        {"Folded Map", "A dry breath with a hollow centre.",
         {3, 430, .76f, .91f, .59f, .82f, .29f, 68, 242, -3, 0, 0, 0, .32f, .21f}},
        {"Night Bus", "A restless, narrow bass with a slow-moving edge.",
         {4, 1070, .91f, .86f, .36f, .29f, .12f, 13, 184, -2, 0, 0, 0, .18f, .07f}},
        {"Harbour Fog", "Slow-moving overtones. Latch a key to keep a hand free.",
         {5, 2450, .84f, .21f, .47f, .69f, .88f, 472, 1540, -3, 0, 0, 0, .13f, .69f}},
        {"Little Comets", "A streak of colour rises through the note.",
         {6, 1320, .97f, .47f, .77f, .21f, .83f, 27, 1010, -4, 0, 0, 0, .36f, .61f}},
        {"Bicycle Light", "Short, bright, a little out of true.",
         {7, 342, .79f, .12f, .69f, .53f, .58f, 3, 389, -4, 0, 0, 0, .91f, .22f}},
        {"Long Exposure", "Wide and slow. Drop a rough sound and leave it to develop.",
         {6, 3850, 1, .86f, .43f, .74f, .98f, 760, 2350, -2, 0, 0, 0, .20f, .89f}},
        {"Stolen Second", "One still frame. Scrub or turn the wheel while you play.",
         {2, 701, .46f, .91f, .56f, .37f, .47f, 39, 536, -3, 0, 1, 0, .21f, .37f}},
        {"Pocket Celesta", "Take the edge off a metal object and play it quietly.",
         {0, 270, .88f, .8f, .45f, .15f, .34f, 19, 1100, -2, 0, 0, 0, .81f, .49f}},
        {"All the Dust", "Open the shutter on the rough parts of the sound.",
         {3, 1040, .87f, .29f, .68f, 1, .84f, 109, 520, -3, 0, 0, 0, .43f, .31f}}
    }};

    enum Gesture { hush = 0x100, keyDown, keyUp, releaseManual };
    struct View {
        std::atomic<float> frame {}, wheel {};
        std::atomic<int> voices {};
        std::array<std::atomic<float>, 128> keys {};
    } view;
    Album album;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept;
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept;

private:
    struct Part {
        float phase = 0, frequency = 0, change = 0, level = 0, delta = 0;
    };
    struct Voice {
        int note = -1, channel = 0;
        bool down = false, pedalled = false, latched = false;
        uint64_t age = 0;
        float velocity = 0, envelope = 0, time = 0, bend = 0, touch = 0, pos = 0, contour = 1;
        float noisy = 0, hp = 0, lp = 0, pan = 0, lastL = 0, lastR = 0;
        std::array<Part, Plate::partials> partials {};
        bool held() const noexcept { return down || pedalled || latched; }
    };
    struct Controls { bool pedal = false; float bend = 0, wheel = 0, pressure = 0, expression = 1; };
    static constexpr size_t tableSize = 4096;
    static constexpr int stride = 16;
    std::array<float, tableSize + 1> sine {};
    std::array<float, Plate::partials> stereo {}, tuning {}, tilt {};
    std::array<Controls, 17> controllers {}; // extra channel for the mouse keyboard
    std::array<Voice, 16> voices {};
    dawn::Random noise;
    dawn::Smoother<count> params;
    Plate custom {};
    const Plate* plate = nullptr;
    uint64_t clock = 0, revision = 0;
    float rate = 48000, dt = 1.f / 48000, gain = 1, opening = 0, closing = 0;
    float high = 0, low = 0, bendSpeed = 0, transient = 0, fadeStep = 0;
    float wheel = 0, pressure = 0, expr = 1, exprTarget = 1, exprStep = 0;
    bool latchOn = false, loaded = false;
    dawn::Frame bleed {};
    Halation room;
    float read(float phase) const noexcept;
    void start(int channel, int note, int velocity) noexcept;
    void stop(Voice&) noexcept;
    void preparePartials(Voice&, const Settings&) noexcept;
    void retire(Voice&) noexcept;
    void changeController(int channel, int id, int value) noexcept;
};
} // namespace tintype
