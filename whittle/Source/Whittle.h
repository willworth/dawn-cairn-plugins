#pragma once

#include "Params.h"
#include "Sound.h"
#include <memory>

namespace whittle {

// One independent instrument. Construct/prepare off the render thread. All other
// calls belong to its single render owner. Send effective(p, stage) to update.
// Only base resonance above .90 can cross into sustained self-oscillation.
class Engine final {
public:
    Engine();
    ~Engine();
    void prepare(double rate);
    void reset(uint32_t seed = 1) noexcept;
    void update(const Patch& effectivePatch, double bpm = 120) noexcept;
    void event(dawn::Event) noexcept;   // channel MIDI, before the addressed sample
    dawn::Frame process() noexcept;     // stereo, includes output trim and safety knee
    float pre() const noexcept;         // mono, before voice filters
    float post() const noexcept;        // mono, after voice filters, before FX
    float frequency() const noexcept;   // Hz, latest sounding key (Osc 1)
    float filterHz() const noexcept;    // Hz, latest effective cutoff
    int voices() const noexcept;
    bool busy() const noexcept;         // includes releases and audible tails
    int latencySamples() const noexcept; // query after prepare (16 at <= 50 kHz, else 0)

    // Offline diagnostics, before the safety knee. A numerical recovery must
    // fail a stress test even when the safety output is finite.
    float rawPeak() const noexcept;
    uint64_t recoveries() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace whittle
