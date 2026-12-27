#include "SkeinParams.h"

namespace skein {

namespace {

constexpr int tuningIndex(HarpTuning tuning) noexcept { return static_cast<int>(tuning); }

// harpKey counts semitones up from C: 0 C, 1 C#, 2 D, 3 Eb, 4 E, 5 F, 6 F#, 7 G, 8 Ab, 9 A, 10 Bb, 11 B.
// Shadow finds its own root, so its key only matters once another tuning is chosen.

// Gain staging: outputDb is trimmed against skein_render's phrase so the set sits near 0.06 to 0.08 RMS.
// Muted Marimba measures lower because it is mostly silence between notes; its peaks match the others.
// Midnight Drone and Singing Bowl are left a shade under, as both are still swelling when the phrase ends.
std::vector<SkeinPreset> buildFactoryPresets() {
    return {
        {
            "Viola Rosin", "Bowed",
            "Warm gut and rosin, a little air around the bow.",
            {
                .bow = 0.82f, .strike = 0.06f, .pluck = 0.04f, .position = 0.18f, .attack = 0.140f,
                .material = 0.24f, .brightness = 0.54f, .decay = 2.40f, .body = 0.68f,
                .sympathy = 0.42f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.20f, .space = 0.30f, .drone = false, .outputDb = -5.0f
            }
        },
        {
            "Felt & Cedar", "Struck",
            "An upright with the practice felt down, long after dark.",
            {
                .bow = 0.00f, .strike = 0.72f, .pluck = 0.08f, .position = 0.38f, .attack = 0.012f,
                .material = 0.12f, .brightness = 0.30f, .decay = 2.60f, .body = 0.70f,
                .sympathy = 0.30f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.22f, .space = 0.22f, .drone = false, .outputDb = 4.5f
            }
        },
        {
            "Ghost Open D", "Plucked",
            "Pluck one note and the other strings remember it.",
            {
                .bow = 0.04f, .strike = 0.08f, .pluck = 0.78f, .position = 0.27f, .attack = 0.004f,
                .material = 0.36f, .brightness = 0.62f, .decay = 4.20f, .body = 0.40f,
                .sympathy = 0.86f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.16f, .space = 0.48f, .drone = false, .outputDb = -0.5f
            }
        },
        {
            "Bowed Wineglass", "Glass & Bowls",
            "A wet finger on the rim, slow to speak, slower to leave.",
            {
                .bow = 0.88f, .strike = 0.00f, .pluck = 0.00f, .position = 0.44f, .attack = 0.850f,
                .material = 0.68f, .brightness = 0.46f, .decay = 6.50f, .body = 0.18f,
                .sympathy = 0.38f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.10f, .space = 0.78f, .drone = false, .outputDb = -5.5f
            }
        },
        {
            "Stone Chapel", "Struck",
            "Slate bars rung in a cold, empty nave.",
            {
                .bow = 0.00f, .strike = 0.86f, .pluck = 0.00f, .position = 0.30f, .attack = 0.003f,
                .material = 0.96f, .brightness = 0.52f, .decay = 6.00f, .body = 0.58f,
                .sympathy = 0.46f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.18f, .space = 0.72f, .drone = false, .outputDb = -1.0f
            }
        },
        {
            "Broken Harmonium", "Drones & Beds",
            "Leaking bellows, tired reeds, still in love with the tune.",
            {
                .bow = 0.74f, .strike = 0.04f, .pluck = 0.00f, .position = 0.12f, .attack = 0.320f,
                .material = 0.15f, .brightness = 0.40f, .decay = 1.80f, .body = 0.76f,
                .sympathy = 0.50f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::NaturalMinor), .harpOctave = 0,
                .age = 0.84f, .space = 0.26f, .drone = false, .outputDb = -3.5f
            }
        },
        {
            "Wire Koto", "Plucked",
            "Taut wire plucked by the bridge; its shadow follows the bass.",
            {
                .bow = 0.00f, .strike = 0.10f, .pluck = 0.92f, .position = 0.09f, .attack = 0.002f,
                .material = 0.34f, .brightness = 0.78f, .decay = 1.90f, .body = 0.46f,
                .sympathy = 0.52f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::Shadow), .harpOctave = 0,
                .age = 0.12f, .space = 0.20f, .drone = false, .outputDb = 2.0f
            }
        },
        {
            "Midnight Drone", "Drones & Beds",
            "A dark D minor bed, already sounding. Sing over it.",
            {
                .bow = 0.66f, .strike = 0.00f, .pluck = 0.05f, .position = 0.34f, .attack = 1.400f,
                .material = 0.22f, .brightness = 0.28f, .decay = 7.50f, .body = 0.72f,
                .sympathy = 0.82f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::NaturalMinor), .harpOctave = 0,
                .age = 0.40f, .space = 0.58f, .drone = true, .outputDb = -4.0f
            }
        },
        {
            "Hardanger Shimmer", "Bowed",
            "Fiddle over a bright bed of understrings, mountain light.",
            {
                .bow = 0.76f, .strike = 0.05f, .pluck = 0.14f, .position = 0.13f, .attack = 0.070f,
                .material = 0.33f, .brightness = 0.76f, .decay = 2.80f, .body = 0.52f,
                .sympathy = 0.90f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.18f, .space = 0.40f, .drone = false, .outputDb = -6.0f
            }
        },
        {
            "Singing Bowl", "Glass & Bowls",
            "One note, turned slowly around the rim until it hums.",
            {
                .bow = 0.70f, .strike = 0.22f, .pluck = 0.00f, .position = 0.50f, .attack = 1.100f,
                .material = 0.84f, .brightness = 0.36f, .decay = 11.00f, .body = 0.30f,
                .sympathy = 0.44f, .harpKey = 7, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.14f, .space = 0.62f, .drone = false, .outputDb = -3.0f
            }
        },
        {
            "Muted Marimba", "Struck",
            "Soft mallets on rosewood, close enough to hear the hands.",
            {
                .bow = 0.00f, .strike = 0.80f, .pluck = 0.06f, .position = 0.46f, .attack = 0.006f,
                .material = 0.03f, .brightness = 0.34f, .decay = 0.55f, .body = 0.62f,
                .sympathy = 0.10f, .harpKey = 7, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.10f, .space = 0.08f, .drone = false, .outputDb = 5.5f
            }
        },
        {
            "Waterphone Tension", "Glass & Bowls",
            "Bowed rods over dark water, never quite settling.",
            {
                .bow = 0.84f, .strike = 0.12f, .pluck = 0.06f, .position = 0.88f, .attack = 0.450f,
                .material = 0.80f, .brightness = 0.70f, .decay = 5.20f, .body = 0.34f,
                .sympathy = 0.58f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::Shadow), .harpOctave = 0,
                .age = 0.88f, .space = 0.66f, .drone = false, .outputDb = -6.0f
            }
        },
        {
            "Cairn Harmonics", "Plucked",
            "Touched harmonics, bright as frost on a high path.",
            {
                .bow = 0.00f, .strike = 0.10f, .pluck = 0.64f, .position = 0.50f, .attack = 0.003f,
                .material = 0.52f, .brightness = 0.66f, .decay = 5.00f, .body = 0.20f,
                .sympathy = 0.56f, .harpKey = 7, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.08f, .space = 0.68f, .drone = false, .outputDb = -1.5f
            }
        },
        {
            "Rust & Horsehair", "Bowed",
            "Too much bow, no reverb, every splinter left in.",
            {
                .bow = 0.96f, .strike = 0.14f, .pluck = 0.00f, .position = 0.07f, .attack = 0.035f,
                .material = 0.18f, .brightness = 0.66f, .decay = 1.10f, .body = 0.88f,
                .sympathy = 0.16f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.72f, .space = 0.06f, .drone = false, .outputDb = -4.5f
            }
        },
        {
            "Subterranean Fifths", "Drones & Beds",
            "Something large and wooden breathing under the floor.",
            {
                .bow = 0.58f, .strike = 0.20f, .pluck = 0.10f, .position = 0.42f, .attack = 0.600f,
                .material = 0.20f, .brightness = 0.16f, .decay = 6.80f, .body = 0.94f,
                .sympathy = 0.64f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.34f, .space = 0.50f, .drone = false, .outputDb = -3.5f
            }
        },
        {
            "Winter Celesta", "Struck",
            "Felt on small glass bells, breath showing in the air.",
            {
                .bow = 0.00f, .strike = 0.76f, .pluck = 0.12f, .position = 0.24f, .attack = 0.003f,
                .material = 0.62f, .brightness = 0.82f, .decay = 3.20f, .body = 0.24f,
                .sympathy = 0.48f, .harpKey = 7, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.06f, .space = 0.46f, .drone = false, .outputDb = 2.0f
            }
        }
    };
}

} // namespace

const std::vector<SkeinPreset>& getFactoryPresets() {
    static const std::vector<SkeinPreset> presets = buildFactoryPresets();
    return presets;
}

} // namespace skein
