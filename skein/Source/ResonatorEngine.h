#pragma once

#include "ResonatorParams.h"
#include "SkeinTelemetry.h"
#include <memory>

namespace skein {

// In-place processing shared by the plug-in and the offline renderer.
// Only construction and prepare() may allocate.
class ResonatorEngine final {
public:
    struct Meters {
        float inPeakL = 0.0f, inPeakR = 0.0f;
        int trackedMidiNote = 50;
        float trackedConfidence = 0.0f;
    };

    ResonatorEngine();
    ~ResonatorEngine();

    void prepare(double sampleRate);
    void reset() noexcept;
    void enqueue(LockFreeCommandQueue<64>& commands, const UiAudioCommand& command) noexcept;

    // inputChannels is explicit because a mono source may have a second,
    // uninitialised output channel supplied by the host.
    Meters processBlock(juce::AudioBuffer<float>& audio, int inputChannels,
                        const juce::MidiBuffer& midi, const ResonatorParamSnapshot& controls,
                        LockFreeCommandQueue<64>& commands, SkeinTelemetry& telemetry) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace skein
