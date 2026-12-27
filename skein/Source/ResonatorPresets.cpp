#include "ResonatorParams.h"

namespace skein {

namespace {

constexpr int tuningIndex(HarpTuning tuning) noexcept { return static_cast<int>(tuning); }

// harpKey counts semitones up from C: 0 C, 1 C#, 2 D, 3 Eb, 4 E, 5 F, 6 F#, 7 G, 8 Ab, 9 A, 10 Bb, 11 B.
// Shadow finds its own root, so its key only matters once another tuning is chosen.

// These sit behind something being played, so Mix stays below half wherever the dry part should lead.
// Long, sympathetic settings build up under sustained input and are trimmed a little for it.
std::vector<ResonatorPreset> buildResonatorPresets() {
    return {
        // --- Guitar -------------------------------------------------------
        {
            "Guitar Open D Halo", "Guitar",
            "Strum in D and a second set of strings blooms behind you.",
            {
                .sensitivity = 0.62f, .material = 0.33f, .brightness = 0.58f, .decay = 4.20f, .body = 0.38f,
                .sympathy = 0.78f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.14f, .space = 0.32f, .mix = 0.38f, .freeze = false, .outputDb = 0.0f
            }
        },
        {
            "Cedar Body Room", "Guitar",
            "Gives a plugged-in electric the wooden box it never had.",
            {
                .sensitivity = 0.56f, .material = 0.05f, .brightness = 0.42f, .decay = 0.90f, .body = 0.88f,
                .sympathy = 0.16f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.12f, .space = 0.28f, .mix = 0.48f, .freeze = false, .outputDb = 0.0f
            }
        },
        {
            "Koto Pick Ghost", "Guitar",
            "Every pick stroke throws a quick, bright shadow.",
            {
                .sensitivity = 0.80f, .material = 0.36f, .brightness = 0.84f, .decay = 1.50f, .body = 0.30f,
                .sympathy = 0.66f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::Shadow), .harpOctave = 0,
                .age = 0.08f, .space = 0.18f, .mix = 0.36f, .freeze = false, .outputDb = 0.0f
            }
        },

        // --- Viola & strings ------------------------------------------------
        {
            "Viola Understrings", "Viola & Strings",
            "Hardanger wire under the fingerboard, waking to the bow.",
            {
                .sensitivity = 0.58f, .material = 0.34f, .brightness = 0.72f, .decay = 3.60f, .body = 0.48f,
                .sympathy = 0.88f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.16f, .space = 0.36f, .mix = 0.40f, .freeze = false, .outputDb = -1.0f
            }
        },
        {
            "Dark Minor Swell", "Viola & Strings",
            "A slow D minor tide that rises after each phrase.",
            {
                .sensitivity = 0.60f, .material = 0.17f, .brightness = 0.36f, .decay = 7.50f, .body = 0.64f,
                .sympathy = 0.84f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::NaturalMinor), .harpOctave = 0,
                .age = 0.34f, .space = 0.54f, .mix = 0.48f, .freeze = false, .outputDb = -1.5f
            }
        },
        {
            "Frozen Shadow Bed", "Viola & Strings",
            "Your last note, held still. Play over it.",
            {
                .sensitivity = 0.66f, .material = 0.28f, .brightness = 0.44f, .decay = 9.00f, .body = 0.46f,
                .sympathy = 0.86f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::Shadow), .harpOctave = 0,
                .age = 0.24f, .space = 0.60f, .mix = 0.50f, .freeze = true, .outputDb = -1.5f
            }
        },

        // --- Voice & space ----------------------------------------------------
        {
            "Vocal Cathedral Glass", "Voice & Space",
            "A lit cloud of glass above the voice, never on top of it.",
            {
                .sensitivity = 0.56f, .material = 0.67f, .brightness = 0.60f, .decay = 6.50f, .body = 0.16f,
                .sympathy = 0.74f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.08f, .space = 0.80f, .mix = 0.35f, .freeze = false, .outputDb = -0.5f
            }
        },
        {
            "Stone Nave Ring", "Voice & Space",
            "Slate bars answering from the far end of a chapel.",
            {
                .sensitivity = 0.64f, .material = 0.97f, .brightness = 0.50f, .decay = 5.20f, .body = 0.40f,
                .sympathy = 0.62f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.16f, .space = 0.76f, .mix = 0.40f, .freeze = false, .outputDb = -0.5f
            }
        },
        {
            "Warm Choir Box", "Voice & Space",
            "Close, wooden and low, like singing into a cello.",
            {
                .sensitivity = 0.52f, .material = 0.06f, .brightness = 0.26f, .decay = 2.20f, .body = 0.78f,
                .sympathy = 0.40f, .harpKey = 0, .harpTuning = tuningIndex(HarpTuning::Fifths), .harpOctave = 0,
                .age = 0.18f, .space = 0.26f, .mix = 0.34f, .freeze = false, .outputDb = 0.0f
            }
        },

        // --- Weathered & experimental -------------------------------------------
        {
            "Broken Tape Box", "Weathered & Experimental",
            "Damp wood, tired motor, worn heads. Good on drums.",
            {
                .sensitivity = 0.74f, .material = 0.16f, .brightness = 0.38f, .decay = 2.60f, .body = 0.66f,
                .sympathy = 0.58f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::NaturalMinor), .harpOctave = 0,
                .age = 0.90f, .space = 0.22f, .mix = 0.54f, .freeze = false, .outputDb = -1.0f
            }
        },
        {
            "Waterglass Halo", "Weathered & Experimental",
            "Wet rims and cracked slate that won't quite hold a pitch.",
            {
                .sensitivity = 0.66f, .material = 0.83f, .brightness = 0.66f, .decay = 6.80f, .body = 0.22f,
                .sympathy = 0.76f, .harpKey = 7, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.84f, .space = 0.70f, .mix = 0.46f, .freeze = false, .outputDb = -1.0f
            }
        },
        {
            "Full Wet Instrument", "Weathered & Experimental",
            "No dry signal. Tap the desk and it plays the harp.",
            {
                .sensitivity = 0.94f, .material = 0.48f, .brightness = 0.66f, .decay = 4.80f, .body = 0.32f,
                .sympathy = 0.90f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::OpenChord), .harpOctave = 0,
                .age = 0.10f, .space = 0.40f, .mix = 1.00f, .freeze = false, .outputDb = 0.0f
            }
        },

        // --- Added in v0.3 -------------------------------------------------------
        // Kept at the end so saved sessions still point at the right program. The menu groups by category.
        {
            "Cross-Harp Blues (G)", "Jam & Harmonica",
            "Second position in G: sweet third, flat seventh, room to bend.",
            {
                .sensitivity = 0.64f, .material = 0.22f, .brightness = 0.66f, .decay = 3.20f, .body = 0.54f,
                .sympathy = 0.74f, .harpKey = 7, .harpTuning = tuningIndex(HarpTuning::Mixolydian), .harpOctave = 0,
                .age = 0.20f, .space = 0.28f, .mix = 0.38f, .freeze = false, .outputDb = -0.5f
            }
        },
        {
            "Diatonic Harp (D)", "Jam & Harmonica",
            "Every note of D major has a string waiting for it.",
            {
                .sensitivity = 0.62f, .material = 0.33f, .brightness = 0.62f, .decay = 3.60f, .body = 0.36f,
                .sympathy = 0.76f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::DiatonicMajor), .harpOctave = 0,
                .age = 0.12f, .space = 0.30f, .mix = 0.38f, .freeze = false, .outputDb = -0.5f
            }
        },
        {
            "DADGAD Folk Shimmer", "Guitar",
            "Neither major nor minor, just open air around the chord.",
            {
                .sensitivity = 0.60f, .material = 0.20f, .brightness = 0.64f, .decay = 4.60f, .body = 0.50f,
                .sympathy = 0.80f, .harpKey = 2, .harpTuning = tuningIndex(HarpTuning::DadgadSus4), .harpOctave = 0,
                .age = 0.14f, .space = 0.42f, .mix = 0.40f, .freeze = false, .outputDb = -0.5f
            }
        },
        {
            "Sub-Octave Cello Bed", "Viola & Strings",
            "A low E minor floor, held still under whatever you play.",
            {
                .sensitivity = 0.66f, .material = 0.18f, .brightness = 0.34f, .decay = 9.00f, .body = 0.72f,
                .sympathy = 0.84f, .harpKey = 4, .harpTuning = tuningIndex(HarpTuning::NaturalMinor), .harpOctave = -1,
                .age = 0.26f, .space = 0.46f, .mix = 0.48f, .freeze = true, .outputDb = -1.5f
            }
        }
    };
}

} // namespace

const std::vector<ResonatorPreset>& getResonatorFactoryPresets() {
    static const std::vector<ResonatorPreset> presets = buildResonatorPresets();
    return presets;
}

} // namespace skein
