#include "FootboardParams.h"

#include <cstddef>
#include <string_view>

namespace footboard {

namespace {

// Grooves are written as drum tab, one row per voice in VoiceId order:
//     .  off      g  ghost      x  normal      X  accent
// Spaces and bar lines only help the eye. A row that doesn't fill its bar exactly won't compile.
consteval std::array<uint8_t, kMaxSteps> row(std::string_view tab, size_t length) {
    std::array<uint8_t, kMaxSteps> steps {};
    size_t count = 0;
    for (const char symbol : tab) {
        if (symbol == ' ' || symbol == '|')
            continue;
        if (count >= length)
            throw "row is longer than the bar";
        switch (symbol) {
            case '.': steps[count] = 0; break;
            case 'g': steps[count] = 1; break;
            case 'x': steps[count] = 2; break;
            case 'X': steps[count] = 3; break;
            default: throw "unknown hit symbol";
        }
        ++count;
    }
    if (count != length)
        throw "row is shorter than the bar";
    return steps;
}

// getMeterSpec() isn't constexpr, so the bar lengths are repeated here for the compile-time check.
consteval size_t stepsPerBar(MeterId meter) {
    switch (meter) {
        case MeterId::FourFour:    return 16;
        case MeterId::Shuffle:
        case MeterId::ThreeFour:
        case MeterId::SixEight:
        case MeterId::TwelveEight: return 12;
        case MeterId::FiveFour:    return 10;
    }
    throw "unknown meter";
}

template <MeterId meter>
consteval PatternMatrix groove(std::string_view stomp, std::string_view brush, std::string_view box,
                               std::string_view block, std::string_view jingle, std::string_view shaker) {
    constexpr auto steps = stepsPerBar(meter);
    return { row(stomp, steps), row(brush, steps), row(box, steps),
             row(block, steps), row(jingle, steps), row(shaker, steps) };
}

constexpr int meterIndex(MeterId meter) noexcept { return static_cast<int>(meter); }

// Saved sessions remember a factory preset by its position, so new ones go at the end and nothing is ever
// reordered. The editor's menu gathers them by category.
//
// The transport belongs to the player, so every preset leaves `playing` and `hostSync` at their defaults.
std::vector<FootboardPreset> buildFactoryPresets() {
    return {
        // --- Folk & Indie: 4/4, four sixteenths to the beat ----------------------------------------
        {
            "Porch Stomp", "Folk & Indie",
            "Boot heel on the boards, suitcase on the backbeat.",
            {
                .playing = false, .hostSync = true, .tempo = 96.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.14f, .pocket = -0.10f, .humanize = 0.34f, .density = 0.66f,
                .levels = {{ 0.86f, 0.58f, 0.68f, 0.40f, 0.32f, 0.40f }},
                .tone = 0.52f, .room = 0.34f, .wear = 0.22f, .outputDb = -1.5f
            },
            groove<MeterId::FourFour>("X... .... X.g. ....",
                                      ".... x... .... x..g",
                                      ".... X... .... X...",
                                      ".... .... .... ..g.",
                                      ".... g... .... g.g.",
                                      "g.g. x.g. g.g. x.g.")
        },
        {
            "Quiet Verse", "Folk & Indie",
            "A heartbeat and a brushed skin, with room left to sing.",
            {
                .playing = false, .hostSync = true, .tempo = 84.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.10f, .pocket = -0.16f, .humanize = 0.40f, .density = 0.46f,
                .levels = {{ 0.70f, 0.62f, 0.40f, 0.36f, 0.24f, 0.28f }},
                .tone = 0.38f, .room = 0.42f, .wear = 0.16f, .outputDb = 0.0f
            },
            groove<MeterId::FourFour>("x..g .... x... ....",
                                      "g... x.g. g... x..g",
                                      ".... .... .... ....",
                                      ".... g... .... x...",
                                      ".... .... .... ....",
                                      ".... ..g. .... ..g.")
        },
        {
            "Street Busker", "Folk & Indie",
            "Cardboard, boot and a tambourine you can hear across the square.",
            {
                .playing = false, .hostSync = true, .tempo = 108.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.18f, .pocket = 0.06f, .humanize = 0.32f, .density = 0.74f,
                .levels = {{ 0.86f, 0.48f, 0.80f, 0.44f, 0.54f, 0.36f }},
                .tone = 0.64f, .room = 0.24f, .wear = 0.28f, .outputDb = -2.5f
            },
            groove<MeterId::FourFour>("X... ..x. x... ....",
                                      ".... x... .... x.g.",
                                      ".... X..g .g.. X...",
                                      ".... .... ...g ..x.",
                                      "x.g. X.g. x.g. X.gg",
                                      "g.g. g.g. g.g. g.g.")
        },
        {
            "Cellar Junkyard", "Folk & Indie",
            "Whatever was down there, hit hard and recorded through the wall.",
            {
                .playing = false, .hostSync = true, .tempo = 88.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.24f, .pocket = -0.22f, .humanize = 0.56f, .density = 0.70f,
                .levels = {{ 0.92f, 0.38f, 0.74f, 0.80f, 0.36f, 0.30f }},
                .tone = 0.30f, .room = 0.62f, .wear = 0.72f, .outputDb = -3.5f
            },
            // The block limps through a three-two clave while the floor answers it.
            groove<MeterId::FourFour>("X..x .... X.x. ....",
                                      ".g.. .... .g.. ..g.",
                                      ".... X... ...g X..x",
                                      "x..x ..x. ..x. x..g",
                                      ".... .... .... x...",
                                      "..g. ..g. ..g. ..g.")
        },

        // --- Waltz & 3/4: three beats, four sixteenths to each -------------------------------------
        {
            "Leonard's Waltz", "Waltz & 3/4",
            "One deep step, then two light ones.",
            {
                .playing = false, .hostSync = true, .tempo = 92.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.12f, .pocket = -0.12f, .humanize = 0.38f, .density = 0.60f,
                .levels = {{ 0.84f, 0.64f, 0.38f, 0.36f, 0.28f, 0.34f }},
                .tone = 0.46f, .room = 0.40f, .wear = 0.20f, .outputDb = -1.0f
            },
            groove<MeterId::ThreeFour>("X... | .... | ..g.",
                                       ".... | x.g. | x...",
                                       ".... | g... | g...",
                                       ".... | .... | ....",
                                       ".... | .... | ..g.",
                                       "g... | x.g. | x.g.")
        },
        {
            "Candlelight 3/4", "Waltz & 3/4",
            "Hushed enough to hear the wick.",
            {
                .playing = false, .hostSync = true, .tempo = 76.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.06f, .pocket = -0.18f, .humanize = 0.42f, .density = 0.42f,
                .levels = {{ 0.62f, 0.56f, 0.30f, 0.46f, 0.20f, 0.24f }},
                .tone = 0.34f, .room = 0.52f, .wear = 0.12f, .outputDb = 1.0f
            },
            groove<MeterId::ThreeFour>("x... | .... | ....",
                                       "g... | x... | g.g.",
                                       ".... | .... | ....",
                                       ".... | g... | x...",
                                       ".... | .... | ....",
                                       "..g. | ..g. | ..g.")
        },
        {
            "Drunken Accordion", "Waltz & 3/4",
            "Last orders, and the floor has begun to tilt.",
            {
                .playing = false, .hostSync = true, .tempo = 104.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.36f, .pocket = -0.30f, .humanize = 0.64f, .density = 0.72f,
                .levels = {{ 0.86f, 0.46f, 0.72f, 0.42f, 0.52f, 0.36f }},
                .tone = 0.50f, .room = 0.44f, .wear = 0.40f, .outputDb = -2.0f
            },
            groove<MeterId::ThreeFour>("X... | .... | ..x.",
                                       ".... | x... | .g..",
                                       ".... | X... | x..g",
                                       "..g. | .... | .g..",
                                       ".... | ..g. | X.g.",
                                       "x..g | x..g | x..g")
        },

        // --- 6/8 & 12/8 Sway -----------------------------------------------------------------------
        // In 6/8 a step is a sixteenth: the six counted eighths fall on every other step, and the
        // second big beat lands on step 6. In 12/8 the steps are the triplet eighths themselves.
        {
            "Lover's 6/8", "6/8 & 12/8 Sway",
            "Two slow swings to the bar. Lean into the second.",
            {
                .playing = false, .hostSync = true, .tempo = 84.0f, .meter = meterIndex(MeterId::SixEight),
                .swing = 0.10f, .pocket = -0.18f, .humanize = 0.38f, .density = 0.68f,
                .levels = {{ 0.84f, 0.70f, 0.50f, 0.36f, 0.34f, 0.44f }},
                .tone = 0.46f, .room = 0.46f, .wear = 0.20f, .outputDb = -1.0f
            },
            groove<MeterId::SixEight>("X..... | ....g.",
                                      "....gg | X...g.",
                                      "...... | x.....",
                                      "...... | ......",
                                      "..g.g. | x.g.g.",
                                      "x.g.g. | x.g.g.")
        },
        {
            "Coastline 6/8", "6/8 & 12/8 Sway",
            "Windows down, the sea on one side, a knock of oak into every bar.",
            {
                .playing = false, .hostSync = true, .tempo = 92.0f, .meter = meterIndex(MeterId::SixEight),
                .swing = 0.08f, .pocket = 0.04f, .humanize = 0.30f, .density = 0.76f,
                .levels = {{ 0.86f, 0.58f, 0.66f, 0.56f, 0.50f, 0.42f }},
                .tone = 0.62f, .room = 0.38f, .wear = 0.18f, .outputDb = -2.0f
            },
            groove<MeterId::SixEight>("X...x. | ......",
                                      "...... | x....g",
                                      "...... | X.....",
                                      "...... | ....xg",
                                      "x.g.x. | X.g.x.",
                                      "x.xgx. | x.xgx.")
        },
        {
            "Midnight 12/8 Blues", "6/8 & 12/8 Sway",
            "As late as the backbeat can get without missing the last bus.",
            {
                .playing = false, .hostSync = true, .tempo = 64.0f, .meter = meterIndex(MeterId::TwelveEight),
                .swing = 0.16f, .pocket = -0.35f, .humanize = 0.42f, .density = 0.62f,
                .levels = {{ 0.86f, 0.76f, 0.44f, 0.38f, 0.26f, 0.40f }},
                .tone = 0.38f, .room = 0.50f, .wear = 0.36f, .outputDb = -1.5f
            },
            groove<MeterId::TwelveEight>("X.. | ..x | x.. | ...",
                                         "... | X.g | ... | X.g",
                                         "... | g.. | ... | x..",
                                         "... | ... | ... | ..g",
                                         "... | g.. | ... | g..",
                                         "xgg | xgg | xgg | xgg")
        },
        {
            "Gospel Stomp 12/8", "6/8 & 12/8 Sway",
            "A church floor with the whole room on it.",
            {
                .playing = false, .hostSync = true, .tempo = 74.0f, .meter = meterIndex(MeterId::TwelveEight),
                .swing = 0.20f, .pocket = -0.14f, .humanize = 0.46f, .density = 0.78f,
                .levels = {{ 0.94f, 0.50f, 0.74f, 0.34f, 0.62f, 0.38f }},
                .tone = 0.54f, .room = 0.66f, .wear = 0.26f, .outputDb = -3.0f
            },
            groove<MeterId::TwelveEight>("X.. | ..x | X.. | ..x",
                                         "... | x.. | ... | x.g",
                                         "... | X.. | ... | X..",
                                         "... | ... | ... | ...",
                                         "..g | X.g | ..g | X.x",
                                         "x.g | x.g | x.g | x.g")
        },

        // --- Shuffle & Train: 4/4 in triplets, so the skip note is the third step of each beat ------
        {
            "Blues Train", "Shuffle & Train",
            "Brushes on the rails, and a boot keeping the engine honest.",
            {
                .playing = false, .hostSync = true, .tempo = 112.0f, .meter = meterIndex(MeterId::Shuffle),
                .swing = 0.26f, .pocket = 0.05f, .humanize = 0.30f, .density = 0.84f,
                .levels = {{ 0.74f, 0.84f, 0.36f, 0.50f, 0.28f, 0.34f }},
                .tone = 0.56f, .room = 0.28f, .wear = 0.30f, .outputDb = -2.0f
            },
            groove<MeterId::Shuffle>("X.. | x.. | X.. | x..",
                                     "x.x | X.g | x.x | Xgx",
                                     "... | g.. | ... | g..",
                                     "... | ..g | ... | ..x",
                                     "... | ... | ... | ...",
                                     "g.x | g.x | g.x | g.x")
        },
        {
            "Front-Porch Shuffle", "Shuffle & Train",
            "Nobody on this porch is in a hurry.",
            {
                .playing = false, .hostSync = true, .tempo = 96.0f, .meter = meterIndex(MeterId::Shuffle),
                .swing = 0.34f, .pocket = -0.28f, .humanize = 0.50f, .density = 0.64f,
                .levels = {{ 0.82f, 0.60f, 0.62f, 0.44f, 0.30f, 0.40f }},
                .tone = 0.46f, .room = 0.36f, .wear = 0.30f, .outputDb = -1.5f
            },
            groove<MeterId::Shuffle>("X.. | ..x | x.. | ...",
                                     "... | x.g | ... | x..",
                                     "... | x.. | ..g | X..",
                                     "... | ... | ... | ..x",
                                     "... | g.. | ... | g..",
                                     "x.g | x.g | x.g | x.g")
        },
        {
            "Dusty Boogie", "Shuffle & Train",
            "Suitcase, shaker and jingle, all pulling the same way.",
            {
                .playing = false, .hostSync = true, .tempo = 120.0f, .meter = meterIndex(MeterId::Shuffle),
                .swing = 0.22f, .pocket = 0.12f, .humanize = 0.28f, .density = 0.80f,
                .levels = {{ 0.84f, 0.42f, 0.80f, 0.36f, 0.48f, 0.54f }},
                .tone = 0.62f, .room = 0.22f, .wear = 0.38f, .outputDb = -3.0f
            },
            groove<MeterId::Shuffle>("X.. | x.. | X.. | x.x",
                                     "... | x.. | ... | x..",
                                     "..g | X.. | ..x | X.g",
                                     "... | ... | ... | ...",
                                     "x.g | X.g | x.g | X.g",
                                     "x.x | x.x | x.x | x.x")
        },

        // --- Odd & Minimal -------------------------------------------------------------------------
        {
            "Five-Step Timber", "Odd & Minimal",
            "Three and then two. The block knocks just before the turn.",
            {
                .playing = false, .hostSync = true, .tempo = 108.0f, .meter = meterIndex(MeterId::FiveFour),
                .swing = 0.12f, .pocket = -0.08f, .humanize = 0.32f, .density = 0.66f,
                .levels = {{ 0.84f, 0.60f, 0.52f, 0.60f, 0.32f, 0.38f }},
                .tone = 0.50f, .room = 0.38f, .wear = 0.20f, .outputDb = -1.5f
            },
            groove<MeterId::FiveFour>("X. .. .. | X. ..",
                                      ".. x. xg | .. X.",
                                      ".. .. .. | .. x.",
                                      ".. .. .x | X. ..",
                                      ".. .. .. | x. .g",
                                      "x. g. g. | x. g.")
        },
        {
            "Pulse Only", "Odd & Minimal",
            "A floorboard and a click, for practising or tracking to.",
            {
                .playing = false, .hostSync = true, .tempo = 90.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.0f, .pocket = 0.0f, .humanize = 0.08f, .density = 0.50f,
                .levels = {{ 0.80f, 0.40f, 0.40f, 0.42f, 0.30f, 0.30f }},
                .tone = 0.54f, .room = 0.12f, .wear = 0.04f, .outputDb = 0.0f
            },
            groove<MeterId::FourFour>("X... .... x... ....",
                                      ".... .... .... ....",
                                      ".... .... .... ....",
                                      "g... x... g... x...",
                                      ".... .... .... ....",
                                      ".... .... .... ....")
        },

        // --- Second set: Folk & Indie ---------------------------------------------------------------------
        {
            "Campfire Four-on-the-Floor", "Folk & Indie",
            "Boot on every beat, tambourine on the lift. The chorus starts here.",
            {
                .playing = false, .hostSync = true, .tempo = 110.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.08f, .pocket = 0.02f, .humanize = 0.30f, .density = 0.74f,
                .levels = {{ 0.80f, 0.40f, 0.42f, 0.40f, 0.58f, 0.58f }},
                .tone = 0.62f, .room = 0.34f, .wear = 0.14f, .outputDb = -2.5f
            },
            groove<MeterId::FourFour>("X... x... X... x...",
                                      ".... g... .... g...",
                                      ".... g... .... g..g",
                                      ".... .... .... ....",
                                      ".... X... .... X.g.",
                                      "x.x. x.x. x.x. x.xg")
        },
        {
            "Driving Acoustic Indie", "Folk & Indie",
            "Leaning forward into the wind, with oak knocking across the beat.",
            {
                .playing = false, .hostSync = true, .tempo = 116.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.06f, .pocket = 0.10f, .humanize = 0.28f, .density = 0.82f,
                .levels = {{ 0.86f, 0.62f, 0.46f, 0.58f, 0.38f, 0.46f }},
                .tone = 0.64f, .room = 0.30f, .wear = 0.20f, .outputDb = -3.0f
            },
            groove<MeterId::FourFour>("X... ..x. ..X. ....",
                                      ".... X..g .g.. X...",
                                      "g... .... x... ..g.",
                                      "...x ..x. ...x ..x.",
                                      ".... x... .... x.g.",
                                      "x.gg x.gg x.gg x.gg")
        },
        {
            "Late-Night Cross-Stick", "Folk & Indie",
            "Rim on two and four, brushes barely moving, the room doing the rest.",
            {
                .playing = false, .hostSync = true, .tempo = 78.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.14f, .pocket = -0.24f, .humanize = 0.40f, .density = 0.56f,
                .levels = {{ 0.66f, 0.50f, 0.40f, 0.70f, 0.40f, 0.34f }},
                .tone = 0.36f, .room = 0.62f, .wear = 0.18f, .outputDb = 0.0f
            },
            groove<MeterId::FourFour>("x... .... ..x. ...g",
                                      "g.g. g.g. g.g. g.gg",
                                      ".... .... .... ....",
                                      ".... X... .... X...",
                                      ".... .... .... ....",
                                      "..g. ..g. ..g. ..g.")
        },

        // --- Second set: Waltz & 3/4 ----------------------------------------------------------------------
        {
            "Brushed Jazz Waltz", "Waltz & 3/4",
            "Wire brushes going round and round, hardly touching the skin.",
            {
                .playing = false, .hostSync = true, .tempo = 112.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.08f, .pocket = -0.06f, .humanize = 0.44f, .density = 0.70f,
                .levels = {{ 0.54f, 0.78f, 0.40f, 0.36f, 0.34f, 0.36f }},
                .tone = 0.56f, .room = 0.40f, .wear = 0.10f, .outputDb = 0.5f
            },
            groove<MeterId::ThreeFour>("x... | .... | ....",
                                       "g..g | X..g | x..g",
                                       ".... | .... | ....",
                                       ".... | ...g | ....",
                                       ".... | .... | ....",
                                       "g... | x... | x...")
        },
        {
            "Irish Parlour 3/4", "Waltz & 3/4",
            "Furniture pushed back, suitcase out, everyone's boots still muddy.",
            {
                .playing = false, .hostSync = true, .tempo = 100.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.18f, .pocket = 0.04f, .humanize = 0.42f, .density = 0.68f,
                .levels = {{ 0.80f, 0.40f, 0.76f, 0.40f, 0.56f, 0.36f }},
                .tone = 0.50f, .room = 0.38f, .wear = 0.26f, .outputDb = -2.0f
            },
            groove<MeterId::ThreeFour>("X... | x... | x...",
                                       ".... | .... | ..g.",
                                       ".... | X... | x.g.",
                                       ".... | .... | ....",
                                       ".... | g... | ..x.",
                                       "x.g. | g.g. | g.g.")
        },
        {
            "Heavy Funeral 3/4", "Waltz & 3/4",
            "Six bearers, one bad floorboard, and a long way still to go.",
            {
                .playing = false, .hostSync = true, .tempo = 66.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.10f, .pocket = -0.32f, .humanize = 0.48f, .density = 0.52f,
                .levels = {{ 0.96f, 0.44f, 0.80f, 0.46f, 0.34f, 0.34f }},
                .tone = 0.18f, .room = 0.80f, .wear = 0.58f, .outputDb = -3.0f
            },
            groove<MeterId::ThreeFour>("X... | .... | ...x",
                                       ".... | x... | ....",
                                       ".... | .... | X...",
                                       ".... | ..g. | ....",
                                       ".... | .... | ..g.",
                                       ".... | .... | ....")
        },

        // --- Second set: 6/8 & 12/8 Sway ------------------------------------------------------------------
        {
            "Celtic Jig 6/8", "6/8 & 12/8 Sway",
            "Two light feet to the bar, and the oak block keeping up.",
            {
                .playing = false, .hostSync = true, .tempo = 114.0f, .meter = meterIndex(MeterId::SixEight),
                .swing = 0.04f, .pocket = 0.10f, .humanize = 0.30f, .density = 0.80f,
                .levels = {{ 0.80f, 0.42f, 0.40f, 0.60f, 0.44f, 0.54f }},
                .tone = 0.66f, .room = 0.30f, .wear = 0.14f, .outputDb = -2.5f
            },
            groove<MeterId::SixEight>("X..... | x.....",
                                      "....g. | x...g.",
                                      "...... | ......",
                                      "x...g. | x.g.x.",
                                      "...... | X.....",
                                      "X.g.x. | X.g.x.")
        },
        {
            "Soul Torch 6/8", "6/8 & 12/8 Sway",
            "The brush swells into four and nobody hurries it.",
            {
                .playing = false, .hostSync = true, .tempo = 76.0f, .meter = meterIndex(MeterId::SixEight),
                .swing = 0.06f, .pocket = -0.26f, .humanize = 0.42f, .density = 0.72f,
                .levels = {{ 0.80f, 0.78f, 0.60f, 0.36f, 0.34f, 0.34f }},
                .tone = 0.36f, .room = 0.54f, .wear = 0.34f, .outputDb = -1.0f
            },
            groove<MeterId::SixEight>("X..... | ....x.",
                                      "...ggx | X.....",
                                      "...... | x...g.",
                                      "...... | ......",
                                      "...... | g.....",
                                      "g.g.g. | g.g.g.")
        },
        {
            "Swamp Blues 12/8", "6/8 & 12/8 Sway",
            "Mud to the ankles. The tambourine has seen better days.",
            {
                .playing = false, .hostSync = true, .tempo = 74.0f, .meter = meterIndex(MeterId::TwelveEight),
                .swing = 0.30f, .pocket = -0.22f, .humanize = 0.54f, .density = 0.76f,
                .levels = {{ 0.94f, 0.40f, 0.46f, 0.78f, 0.56f, 0.34f }},
                .tone = 0.32f, .room = 0.56f, .wear = 0.80f, .outputDb = -4.0f
            },
            groove<MeterId::TwelveEight>("X.x | ... | X.x | ..g",
                                         "... | g.. | ... | g..",
                                         "... | g.. | ... | x..",
                                         "... | X.. | ... | X.x",
                                         "..x | x.g | ..x | xgx",
                                         "x.. | x.. | x.. | x..")
        },

        // --- Second set: Shuffle & Train ------------------------------------------------------------------
        {
            "Chicago Backbeat Shuffle", "Shuffle & Train",
            "A tight snap on two and four, and a boot that walks home by itself.",
            {
                .playing = false, .hostSync = true, .tempo = 102.0f, .meter = meterIndex(MeterId::Shuffle),
                .swing = 0.20f, .pocket = -0.04f, .humanize = 0.28f, .density = 0.74f,
                .levels = {{ 0.82f, 0.80f, 0.40f, 0.36f, 0.52f, 0.38f }},
                .tone = 0.66f, .room = 0.26f, .wear = 0.28f, .outputDb = -2.5f
            },
            groove<MeterId::Shuffle>("X.. | x.x | X.. | x.x",
                                     "... | X.. | ..g | X..",
                                     "... | g.. | ... | g..",
                                     "... | ... | ... | ...",
                                     "x.. | X.x | x.. | X.x",
                                     "g.g | x.g | g.g | x.g")
        },
        {
            "Slow Walking Blues", "Shuffle & Train",
            "So far behind the beat it can see the beat's coat-tails.",
            {
                .playing = false, .hostSync = true, .tempo = 80.0f, .meter = meterIndex(MeterId::Shuffle),
                .swing = 0.44f, .pocket = -0.35f, .humanize = 0.48f, .density = 0.60f,
                .levels = {{ 0.90f, 0.54f, 0.78f, 0.40f, 0.34f, 0.34f }},
                .tone = 0.36f, .room = 0.48f, .wear = 0.42f, .outputDb = -2.0f
            },
            groove<MeterId::Shuffle>("X.. | x.. | X.. | x.g",
                                     "..g | x.g | ..g | x.g",
                                     "... | X.. | ... | X..",
                                     "... | ... | ... | ..g",
                                     "... | ... | ... | ...",
                                     "g.. | g.. | g.. | g..")
        },
        {
            "Railroad Brush Solo", "Shuffle & Train",
            "Only wire and shaker, running light. The guitar can be the engine.",
            {
                .playing = false, .hostSync = true, .tempo = 124.0f, .meter = meterIndex(MeterId::Shuffle),
                .swing = 0.18f, .pocket = 0.08f, .humanize = 0.34f, .density = 0.78f,
                .levels = {{ 0.44f, 0.86f, 0.40f, 0.36f, 0.34f, 0.50f }},
                .tone = 0.68f, .room = 0.30f, .wear = 0.08f, .outputDb = 0.5f
            },
            groove<MeterId::Shuffle>("... | ... | ... | ...",
                                     "xgx | Xgx | xgx | Xgx",
                                     "... | ... | ... | ...",
                                     "... | ... | ... | ..g",
                                     "... | ... | ... | ...",
                                     "g.x | x.x | g.x | x.x")
        },

        // --- Second set: Odd & Minimal --------------------------------------------------------------------
        {
            "Brushed 5/4 Ballad", "Odd & Minimal",
            "Three slow steps and two more, brushed smooth at the join.",
            {
                .playing = false, .hostSync = true, .tempo = 88.0f, .meter = meterIndex(MeterId::FiveFour),
                .swing = 0.10f, .pocket = -0.16f, .humanize = 0.42f, .density = 0.58f,
                .levels = {{ 0.64f, 0.74f, 0.40f, 0.38f, 0.34f, 0.34f }},
                .tone = 0.42f, .room = 0.50f, .wear = 0.14f, .outputDb = 0.5f
            },
            groove<MeterId::FiveFour>("x. .. .. | x. ..",
                                      "g. x. xg | g. X.",
                                      ".. .. .. | .. ..",
                                      ".. .. .. | .. .g",
                                      ".. .. .. | .. ..",
                                      "g. g. g. | g. g.")
        },
        {
            "Suitcase & Tambourine", "Odd & Minimal",
            "Two things you could carry on a bus.",
            {
                .playing = false, .hostSync = true, .tempo = 98.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.20f, .pocket = -0.08f, .humanize = 0.36f, .density = 0.62f,
                .levels = {{ 0.50f, 0.40f, 0.88f, 0.40f, 0.62f, 0.40f }},
                .tone = 0.54f, .room = 0.30f, .wear = 0.20f, .outputDb = -1.0f
            },
            groove<MeterId::FourFour>(".... .... .... ....",
                                      ".... .... .... ....",
                                      "X... ..x. X... ...g",
                                      ".... .... .... ....",
                                      "..g. X.g. ..g. X.g.",
                                      ".... .... .... ....")
        },
        {
            "Shaker & Woodblock", "Odd & Minimal",
            "Just enough to hold a fingerpicked guitar in place.",
            {
                .playing = false, .hostSync = true, .tempo = 94.0f, .meter = meterIndex(MeterId::FourFour),
                .swing = 0.16f, .pocket = 0.00f, .humanize = 0.30f, .density = 0.60f,
                .levels = {{ 0.50f, 0.40f, 0.40f, 0.50f, 0.36f, 0.62f }},
                .tone = 0.66f, .room = 0.28f, .wear = 0.06f, .outputDb = 0.5f
            },
            groove<MeterId::FourFour>(".... .... .... ....",
                                      ".... .... .... ....",
                                      ".... .... .... ....",
                                      "...x .... ..x. ...g",
                                      ".... .... .... ....",
                                      "xgxg Xgxg xgxg Xgxg")
        },
        {
            "Broken Metronome", "Odd & Minimal",
            "It fell off the piano years ago and still insists it is right.",
            {
                .playing = false, .hostSync = true, .tempo = 84.0f, .meter = meterIndex(MeterId::ThreeFour),
                .swing = 0.28f, .pocket = -0.14f, .humanize = 0.86f, .density = 0.66f,
                .levels = {{ 0.60f, 0.36f, 0.76f, 0.82f, 0.34f, 0.34f }},
                .tone = 0.20f, .room = 0.58f, .wear = 0.84f, .outputDb = -3.0f
            },
            groove<MeterId::ThreeFour>("x... | .... | ....",
                                       ".... | .... | ....",
                                       ".... | ..x. | ...x",
                                       "X... | x... | .x..",
                                       ".... | .... | ..g.",
                                       "g... | .g.. | ..g.")
        }
    };
}

} // namespace

const std::vector<FootboardPreset>& getFactoryPresets() {
    static const auto presets = buildFactoryPresets();
    return presets;
}

} // namespace footboard
