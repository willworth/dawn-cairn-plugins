#pragma once

#include "FootboardTelemetry.h"
#include <memory>
#include <optional>

namespace footboard {

// The processor owns this little history. Keeping the estimator independent of
// the editor lets the offline verifier exercise exactly the same tap sequence.
std::optional<float> tapTempoMs(double nowMs, double& lastMs,
                                std::array<double, 4>& intervals, int& count) noexcept;

class FootboardEngine final {
public:
    FootboardEngine();
    ~FootboardEngine();

    void prepare(double sampleRate);
    void reset() noexcept;

    // Position, if present, refers to the first sample in this block.
    void processBlock(juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi,
                      const FootboardParamSnapshot& controls, const AtomicPattern& pattern,
                      FootboardTelemetry& telemetry, LockFreeCommandQueue<64>& commands,
                      const juce::AudioPlayHead::PositionInfo& position = {}) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace footboard
