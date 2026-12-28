#pragma once

#include "SpoolTelemetry.h"
#include <memory>

namespace spool {

class SpoolEngine final {
public:
    SpoolEngine();
    ~SpoolEngine();

    void prepare(double sampleRate); // the only call that allocates
    void reset() noexcept;           // blank tape, transport at rest

    // In place. inputChannels is 1 or 2; the buffer may have more output channels than that.
    void processBlock(juce::AudioBuffer<float>& audio, int inputChannels, const juce::MidiBuffer& midi,
                      const SpoolParamSnapshot& controls, SpoolTelemetry& telemetry,
                      LockFreeCommandQueue<64>& commands) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace spool
