#pragma once

#include "Glass.h"
#include "RoomglassTank.h"

namespace roomglass {

// A reverb you can see through. The floorplan is the reverb: where the source, the
// microphones and the walls are decides when the direct sound, the first bounces and
// the tail arrive, and each of the three can be heard alone.
class Roomglass {
public:
    static constexpr auto name = "Roomglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr double tail = 22;
    enum Parameter : size_t { kind, width, depth, sourceX, sourceY, micX, micY, spread,
                              north, east, south, west, decay, predelay, lowCut, highCut,
                              direct, early, late, listen, output, learn, count };
    enum Kind { room, plate, spring, hall };
    enum Listen { all, directOnly, earlyOnly, lateOnly };
    enum Wall { northWall, eastWall, southWall, westWall };
    // Wall materials run from 0 to 1: velvet, cedar, plaster, stone at 0, 1/3, 2/3 and 1.
    static constexpr float velvet = 0, cedar = 1.f / 3, plaster = 2.f / 3, stone = 1;
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"kind", "Type", "What makes the reverb. Room and Hall are built from the floorplan. Plate and Spring are devices with no walls.",
         Unit::choice, 0, 3, 1, "Room|Plate|Spring|Hall"},
        {"width", "Width", "Side to side. Drag a side wall. On a plate or spring this is its size.", Unit::metres, 2, 40, .5f},
        {"depth", "Depth", "Front to back. Drag the far wall.", Unit::metres, 2, 40, .5f},
        {"sourceX", "Source across", "Where the sound is made, left to right. Drag the source."},
        {"sourceY", "Source back", "Where the sound is made, front to back. Drag the source."},
        {"micX", "Mics across", "Where the microphones stand, left to right. Drag the pair."},
        {"micY", "Mics back", "Where the microphones stand, front to back. Further from the source means more room."},
        {"spread", "Spread", "Distance between the two microphones. At zero they are one point and the reverb is mono."},
        {"north", "Far wall", "Material of the far wall. Velvet soaks sound up, stone throws it back."},
        {"east", "Right wall", "Material of the right wall. Velvet soaks sound up, stone throws it back."},
        {"south", "Near wall", "Material of the near wall. Velvet soaks sound up, stone throws it back."},
        {"west", "Left wall", "Material of the left wall. Velvet soaks sound up, stone throws it back."},
        {"decay", "Decay", "Stretches or shortens the tail this space would have by itself. On a plate it is the damper.",
         Unit::factor, .25f, 4, .5f},
        {"predelay", "Pre-delay", "Extra gap before the reflections and tail. Keeps a voice clear of its own reverb.", Unit::ms, 0, 250, .5f},
        {"lowCut", "Low cut", "Takes bass out of what is sent to the reverb. The direct sound is untouched.", Unit::freq, 20, 1000, .5f},
        {"highCut", "High cut", "Takes treble out of what is sent to the reverb. This is what tames sibilance.", Unit::freq, 1000, 20000, .5f},
        {"direct", "Direct", "Level of the sound that reaches the microphones without touching a wall. Fully down is off.", Unit::db, -40, 6},
        {"early", "Early", "Level of the first wall bounces. They tell the ear how big and how close. Fully down is off.", Unit::db, -40, 6},
        {"late", "Late", "Level of the tail, after the bounces have blurred together. Fully down is off.", Unit::db, -40, 6},
        {"listen", "Listen", "Hear everything, or one layer alone.", Unit::choice, 0, 3, 1, "All|Direct|Early|Late", false},
        {"output", "Output", "Level of the complete signal.", Unit::db, -24, 12},
        {"learn", "Learn", "Show the full X-ray and the Guided Ears exercises. Turn off for a plain working reverb.",
         Unit::toggle, 0, 1, 1, "", false}
    }};
    // Type, Width m, Depth m, Source across and back, Mics across and back, Spread, Far, Right, Near and Left walls,
    // Decay, Pre-delay ms, Low cut Hz, High cut Hz, Direct, Early and Late dB, Listen, Output dB, Learn.
    static constexpr std::array<Patch, 12> presets {{
        {"Start Here", "Drag the microphones away from the source and hear the room take over.",
         {room, 6, 8, .41f, .7f, .44f, .61f, .4f, plaster, plaster, plaster, plaster, 1, 0, 20, 20000, 0, 0, 0, all, 0, 1}},
        {"Wooden Booth", "Small and dry. Listen to Early alone: the walls arrive almost with the voice.",
         {room, 3, 3.5f, .5f, .6f, .5f, .35f, .25f, cedar, cedar, cedar, cedar, .62f, 0, 20, 20000, 0, -6, -13, all, 0, 1}},
        {"Stone Stairwell", "Hard walls and a long ring. Press Abbey Road to keep the mud out.",
         {room, 3, 12, .5f, .85f, .5f, .2f, .3f, stone, stone, stone, stone, 1, 0, 20, 20000, 0, -10, -23, all, 0, 1}},
        {"Velvet Parlour", "Soft walls take the top off the tail first. Watch the decay graph.",
         {room, 5, 6, .4f, .7f, .55f, .3f, .4f, velvet, cedar, velvet, cedar, 1, 0, 20, 20000, 0, -6, -10, all, 0, 1}},
        {"One Hard Wall", "Three soft walls and one of stone. Listen to Early and move the microphones.",
         {room, 6, 6, .5f, .6f, .5f, .3f, .4f, stone, velvet, velvet, velvet, 1, 0, 20, 20000, 0, -3, -9, all, 0, 1}},
        {"Behind the Singer", "Hardly any tail, only first bounces, to put a dry take in a place.",
         {room, 5, 7, .5f, .65f, .5f, .4f, .5f, cedar, plaster, cedar, plaster, .6f, 0, 20, 20000, 0, -6, -25, all, 0, 1}},
        {"Vocal Plate", "A plate that only hears the middle of the voice. This is the Abbey Road trick.",
         {plate, 2, 2, .3f, .5f, .7f, .5f, .6f, plaster, plaster, plaster, plaster, 1, 40, 600, 10000, 0, -40, -8, all, 0, 1}},
        {"Bright Plate", "Short and shiny, for a snare or a strummed guitar.",
         {plate, 2, 2, .3f, .5f, .7f, .5f, .8f, plaster, plaster, plaster, plaster, .5f, 0, 200, 20000, 0, -40, -10, all, 0, 1}},
        {"Amp Spring", "The drip of a guitar amplifier's tank. Short notes show it best.",
         {spring, 2, 2, .2f, .5f, .8f, .5f, .2f, plaster, plaster, plaster, plaster, 1, 0, 120, 6000, 0, -40, -8, all, 0, 1}},
        {"Surf Tank", "A long, loose spring, turned up.",
         {spring, 4, 2, .2f, .5f, .8f, .5f, .4f, plaster, plaster, plaster, plaster, 1.6f, 0, 150, 5000, 0, -40, -3, all, 0, 1}},
        {"Chamber Hall", "A big room builds slowly. Listen to Late alone and hear how long it takes to arrive.",
         {hall, 18, 28, .5f, .8f, .5f, .35f, .5f, plaster, plaster, cedar, plaster, 1, 20, 80, 20000, 0, -10, -19, all, 0, 1}},
        {"Cathedral", "Stone, and a long way to the walls. Turn Late down before it buries the song.",
         {hall, 24, 40, .5f, .85f, .5f, .3f, .6f, stone, stone, stone, stone, 1, 30, 100, 20000, 0, -9, -15, all, 0, 1}}
    }};

    // The blueprint. The engine builds its delays and filters from this and the panel
    // draws from the same numbers, so what is on the floorplan is what is heard.
    static constexpr size_t bands = 8;
    static constexpr std::array<float, bands> centres {63, 125, 250, 500, 1000, 2000, 4000, 8000};
    static constexpr size_t maxBounces = 12; // four single bounces, eight doubles
    struct Point { float x = 0, y = 0; };    // metres from the near left corner. y grows towards the far wall.
    struct Bounce {
        int order = 0;               // how many walls this path strikes: 1 or 2
        std::array<int, 2> wall {};  // which walls, in order
        std::array<Point, 2> at {};  // where it strikes them
        float ms = 0;                // arrival after the direct sound at the middle of the pair, before Pre-delay
        float left = 0, right = 0;   // gain at each microphone at 1 kHz, with the direct sound at 1
        float cutoff = 20000;        // where the materials it struck have taken 3 dB off the top, Hz
        float leftMs = 0, rightMs = 0; // excess travel to each capsule, before Pre-delay
    };
    struct Plan {
        bool walls = true;           // false for Plate and Spring: no room, so no early reflections
        float width = 0, depth = 0, height = 0;
        Point source, micLeft, micRight;
        float distance = 0;          // source to the middle of the pair, metres
        float directMs = 0;          // travel time of the direct sound. Drawn, never added as delay.
        float critical = 0;          // beyond this distance the room is louder than the direct sound, metres
        std::array<Bounce, maxBounces> bounces {};
        int count = 0;
        float lateMs = 0;            // when the tail begins after the direct sound, before Pre-delay
        float lateGain = 0;          // level of the tail with the direct sound at 1
        std::array<float, bands> rt60 {}; // seconds for each band to fall 60 dB, with Decay applied
        float pickupMs = 0, skewMs = 0; // device pickup spacing and stereo offset
    };
    static Plan plan(const Settings&) noexcept;

    struct View {
        // Peak level of each layer in each column, linear, after its own level knob and before Listen.
        enum Lane : size_t { directLevel, earlyLevel, lateLevel, lanes };
        dawn::glass::Trace<lanes> trace;
        // Level of the tail in each octave band right now, dBFS. -120 when silent.
        std::array<std::atomic<float>, bands> energy {};
    } view;

    void prepare(float sampleRate);
    void reset() noexcept;
    void update(const Settings&, dawn::Transport = {}) noexcept;
    void event(dawn::Event) noexcept {}
    dawn::Frame process(dawn::Frame) noexcept;
    void publish() noexcept {}

private:
    struct Tap {
        size_t l = 0, r = 0;
        float pole = 0, left = 0, right = 0;
    };
    struct Scene {
        Settings settings {};
        std::array<Tap, maxBounces> taps {};
        detail::Network network {};
        size_t delay = 0;
        detail::Pole hp {}, lp {};
        float highPass = 0, lowPass = 0;
        void build(const Settings&, float rate) noexcept;
    };
    std::array<Scene, 2> scene {};
    std::array<detail::Tank, 2> tanks {};
    size_t current = 0, tank = 0, clock = 0, mask = 0;
    std::vector<dawn::Frame> history;
    std::array<dawn::Frame, maxBounces> reflection {};
    std::array<detail::Filter, 2> hp {}, lp {};
    std::array<detail::Pole, bands> meterPole {};
    std::array<std::array<detail::Filter, 4>, bands> meterFilter {};
    detail::Octaves power {}, envelope {};
    dawn::Values<3> peaks {};
    dawn::Smoother<count> params;
    dawn::Values<7> mix {}, target {};
    float rate = 48000, mixStep = 0;
    int hop = 0, column = 0, change = 0, span = 0;
    bool pending = false, mixing = false;

    void transition() noexcept;
    void measure(dawn::Frame lateSound) noexcept;
    dawn::Frame read(size_t delay) const noexcept;
};

} // namespace roomglass
