#pragma once

#include "Glass.h"

namespace sandglass {

// Placeholder contract. The real engine replaces everything here.
class Sandglass {
public:
    static constexpr auto name = "Sandglass";
    static constexpr bool instrument = false;
    static constexpr bool audioOnly = true;
    static constexpr double tail = 0;
    enum Parameter : size_t { amount, listen, match, learn, count };
    using Settings = dawn::Values<count>;
    using Patch = dawn::Preset<count>;
    using Unit = dawn::Unit;
    static constexpr std::array<dawn::Control, count> controls {{
        {"amount", "Amount", "How much.", Unit::percent},
        {"listen", "Listen", "Output, the untouched input, or only what changed.", Unit::choice, 0, 2, 1, "Output|Dry|Delta", false},
        {"match", "Match", "Keeps the output as loud as the input.", Unit::toggle, 0, 1, 1, "", false},
        {"learn", "Learn", "Show the Guided Ears exercises.", Unit::toggle, 0, 1, 1, "", false}
    }};
    static constexpr std::array<Patch, 5> presets {{
        {"Start Here", "Placeholder.", {0, 0, 1, 1}},
        {"Two", "Placeholder.", {.25f, 0, 1, 1}},
        {"Three", "Placeholder.", {.5f, 0, 1, 1}},
        {"Four", "Placeholder.", {.75f, 0, 1, 1}},
        {"Five", "Placeholder.", {1, 0, 1, 1}}
    }};
    struct View {} view;

    void prepare(float) {}
    void reset() noexcept {}
    void update(const Settings&, dawn::Transport = {}) noexcept {}
    void event(dawn::Event) noexcept {}
    dawn::Frame process(dawn::Frame x) noexcept { return x.checked(); }
    void publish() noexcept {}
};

} // namespace sandglass
