#pragma once

#include "SkeinTelemetry.h"
#include <memory>

namespace skein {

// The host and offline renderer share event timing, smoothing and metering.
// Construction and prepare() are the only allocating operations.
class SkeinEngine final {
public:
    SkeinEngine();
    ~SkeinEngine();

    void prepare(double sampleRate);
    void reset() noexcept;
    // Called by the UI producer. Preserve releases even if a drag fills the FIFO.
    void enqueue(LockFreeCommandQueue<64>& commands, const UiAudioCommand& command) noexcept;
    void processBlock(juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi,
                      const SkeinParamSnapshot& controls, LockFreeCommandQueue<64>& commands,
                      SkeinTelemetry& telemetry) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace skein
