#include "SpoolParams.h"

namespace spool {
namespace {
using Four = std::array<float, kNumLoops>;
constexpr Four open { -0.46f, 0.53f, -0.21f, 0.17f };
constexpr Four wide { -0.74f, 0.68f, 0.31f, -0.39f };
constexpr Four near { 0.09f, -0.23f, 0.35f, -0.42f };

SpoolParamSnapshot tape(Four lengths, Four levels, Four pans,
                        float feedback, float wear, float flutter, float dropouts, float bleed,
                        float room, float mix, float trim, float lever = 0) {
    SpoolParamSnapshot p;
    for (size_t i = 0; i < p.loops.size(); ++i)
        p.loops[i] = { lengths[i], levels[i], pans[i] };
    p.feedback = feedback;
    p.wear = wear;
    p.flutter = flutter;
    p.dropouts = dropouts;
    p.bleed = bleed;
    p.room = room;
    p.mix = mix;
    p.outputDb = trim;
    p.varispeed = lever;
    return p;
}
} // namespace

const std::vector<SpoolPreset>& getFactoryPresets() {
    // All gestures start with whatever is on the transport already.
    static const std::vector<SpoolPreset> bank {
        { "Four-Track Guitar Pad", "Frippertronics", "Pick a few open strings, let them gather, then hold.",
          tape({ 3.73f, 5.89f, 8.41f, 12.97f }, { .46f, .40f, .34f, .29f }, open,
               .84f, .31f, .17f, .09f, .12f, .53f, .43f, -1.6f) },
        { "Two Bare Wires", "Frippertronics", "Trade short, muted answers with the first two reels.",
          tape({ 1.53f, 2.67f, 4.93f, 7.31f }, { .60f, .53f, .16f, .12f }, near,
               .63f, .17f, .08f, .03f, .05f, .18f, .44f, -1.4f) },
        { "Long Division", "Frippertronics", "Leave a bar of space between each volume swell.",
          tape({ 6.71f, 9.53f, 13.27f, 18.59f }, { .44f, .38f, .34f, .26f }, wide,
               .92f, .27f, .14f, .06f, .18f, .69f, .40f, -1.9f) },
        { "Glass Harmonics", "Frippertronics", "Play harmonics, then lift the lever an octave.",
          tape({ 2.93f, 4.57f, 7.13f, 9.89f }, { .38f, .35f, .32f, .28f }, open,
               .79f, .13f, .11f, .02f, .09f, .58f, .46f, -1.8f) },

        { "Oxide Garden", "Disintegration", "Play one slow arpeggio and let the holes spread.",
          tape({ 3.41f, 4.87f, 6.29f, 8.03f }, { .53f, .45f, .40f, .37f }, open,
               .97f, .86f, .25f, .79f, .08f, .65f, .46f, -1.7f) },
        { "The Last Print", "Disintegration", "Let a single chord darken until only its outline stays.",
          tape({ 2.51f, 3.83f, 5.17f, 7.39f }, { .49f, .42f, .38f, .33f }, near,
               .91f, 1.f, .14f, .34f, .23f, .43f, .45f, -1.6f) },
        { "Empty Cinema", "Disintegration", "Record a whole verse, then sit back for the returns.",
          tape({ 12.23f, 15.71f, 19.37f, 23.89f }, { .48f, .44f, .36f, .31f }, wide,
               .86f, .64f, .32f, .52f, .24f, .89f, .44f, -1.6f) },
        { "Paper Splice", "Disintegration", "Tap the guitar body and listen for the missing beats.",
          tape({ 1.27f, 1.81f, 2.53f, 3.73f }, { .51f, .45f, .39f, .34f }, wide,
               .78f, .65f, .29f, .96f, .12f, .31f, .43f, -1.6f) },

        { "Half-Speed Viola Cloud", "Strings & Voice", "Bow a phrase, then drop the lever to −12 and play over it.",
          tape({ 3.17f, 5.23f, 7.57f, 9.41f }, { .42f, .39f, .35f, .31f }, open,
               .82f, .28f, .13f, .08f, .19f, .71f, .43f, -1.7f) },
        { "Reverse Tape Choir", "Strings & Voice", "Sing a long vowel, hit reverse, then add a harmony.",
          tape({ 3.67f, 5.39f, 7.43f, 10.79f }, { .43f, .38f, .32f, .30f }, wide,
               .81f, .33f, .22f, .07f, .21f, .84f, .44f, -1.7f) },
        { "Rosin & Wood", "Strings & Voice", "Alternate a short pizzicato with a long bow.",
          tape({ 1.69f, 2.47f, 3.71f, 5.83f }, { .50f, .41f, .36f, .30f }, near,
               .72f, .27f, .12f, .11f, .06f, .37f, .43f, -1.5f) },
        { "Breath Marks", "Strings & Voice", "Leave the breaths in. Each reel takes a different one.",
          tape({ 4.19f, 6.13f, 8.77f, 13.51f }, { .46f, .41f, .37f, .29f }, open,
               .76f, .41f, .19f, .38f, .34f, .63f, .45f, -1.6f) },

        { "Low Winter Sun", "Drift & Pads", "Feed in one soft synth chord, then ride the lever.",
          tape({ 7.13f, 9.97f, 14.51f, 21.43f }, { .37f, .33f, .30f, .28f }, wide,
               .94f, .39f, .33f, .12f, .31f, .77f, .41f, -1.9f) },
        { "Borrowed Light", "Drift & Pads", "Arm just reel two and let the sound leak across.",
          tape({ 3.19f, 4.63f, 6.71f, 8.93f }, { .41f, .47f, .40f, .29f }, wide,
               .95f, .21f, .23f, .11f, .92f, .68f, .42f, -1.7f) },
        { "Slow Orbit", "Drift & Pads", "Play at −7, then bring the lever back to zero.",
          tape({ 4.37f, 6.79f, 9.59f, 13.73f }, { .41f, .37f, .34f, .30f }, open,
               .86f, .37f, .29f, .17f, .24f, .83f, .42f, -1.7f, -7.f) },

        { "Micro-Splice Flutter", "Broken Machines", "Play staccato. Let the short reels trip over each other.",
          tape({ 1.21f, 1.57f, 2.09f, 2.87f }, { .48f, .46f, .38f, .29f }, wide,
               .69f, .53f, .73f, .46f, .13f, .23f, .43f, -1.7f) },
        { "Bent Capstan", "Broken Machines", "Hold one straight note against the wandering pitch.",
          tape({ 2.33f, 3.71f, 5.57f, 8.11f }, { .43f, .37f, .35f, .28f }, near,
               .77f, .47f, .92f, .32f, .27f, .42f, .40f, -1.6f) },
        { "Flat Batteries", "Broken Machines", "Build a chord, cut the motor, then spin it back up.",
          tape({ 1.87f, 2.83f, 4.39f, 6.17f }, { .49f, .41f, .36f, .31f }, open,
               .83f, .76f, .58f, .68f, .38f, .49f, .43f, -1.6f) }
    };
    return bank;
}
} // namespace spool
