#pragma once

#include "SpoolParams.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace spool {

// Each loop of tape is drawn as this many short stretches, starting at its splice.
inline constexpr int kTapeBins = 160;

struct LoopTelemetry {
    std::atomic<float> position    { 0.0f }; // 0..1, where the head is along the loop. The splice is at 0
    std::atomic<float> speed       { 0.0f }; // Signed tape speed as a ratio of 7.5 ips, with inertia, wow and flutter in it
    std::atomic<float> length      { 0.0f }; // Seconds at nominal speed, as the engine is actually running it
    std::atomic<float> energy      { 0.0f }; // 0..1 envelope of what the head is reading, before level and mute
    std::atomic<float> bleedIn     { 0.0f }; // 0..1 envelope of what is arriving from the neighbours
    std::atomic<float> dropout     { 0.0f }; // 0 clean tape, 1 a deep dropout, right now
    std::atomic<float> recordGain  { 0.0f }; // 0..1 smoothed: is new input actually reaching this tape?

    // What is on the tape, by position. Written as the head passes, so a cleared loop empties.
    std::array<std::atomic<float>, kTapeBins> level {}; // 0..1 peak of the stored signal
    std::array<std::atomic<float>, kTapeBins> age {};   // 0 just recorded, towards 1 after many passes

    void reset() noexcept {
        for (auto* value : { &position, &speed, &length, &energy, &bleedIn, &dropout, &recordGain })
            value->store(0.0f, std::memory_order_relaxed);
        for (auto& bin : level) bin.store(0.0f, std::memory_order_relaxed);
        for (auto& bin : age) bin.store(0.0f, std::memory_order_relaxed);
    }
};

// Lock-free telemetry published by the audio thread and read by the 60fps UI.
struct SpoolTelemetry {
    std::array<LoopTelemetry, kNumLoops> loops {};
    std::atomic<float> speed   { 0.0f };    // Signed transport speed ratio with motor inertia, without wow or flutter
    std::atomic<bool>  frozen  { false };   // Hold button or sustain pedal
    std::atomic<bool>  pedal   { false };   // Sustain pedal alone
    std::atomic<float> inPeak  { 0.0f };
    std::atomic<float> outPeakL { 0.0f };
    std::atomic<float> outPeakR { 0.0f };

    void reset() noexcept {
        for (auto& loop : loops) loop.reset();
        speed.store(0.0f, std::memory_order_relaxed);
        frozen.store(false, std::memory_order_relaxed);
        pedal.store(false, std::memory_order_relaxed);
        inPeak.store(0.0f, std::memory_order_relaxed);
        outPeakL.store(0.0f, std::memory_order_relaxed);
        outPeakR.store(0.0f, std::memory_order_relaxed);
    }
};

struct UiAudioCommand {
    enum class Type : uint8_t {
        ClearLoop = 0, // Fade one loop out and leave its tape blank
        ClearAll  = 1
    };
    Type type = Type::ClearAll;
    int  loop = 0;
};

// Single producer (the message thread), single consumer (the audio thread).
template <size_t Capacity = 64>
class LockFreeCommandQueue {
public:
    bool push(const UiAudioCommand& cmd) noexcept {
        const auto w = writeIdx.load(std::memory_order_relaxed);
        const auto next = (w + 1) % Capacity;
        if (next == readIdx.load(std::memory_order_acquire))
            return false;
        buffer[w] = cmd;
        writeIdx.store(next, std::memory_order_release);
        return true;
    }

    bool pop(UiAudioCommand& out) noexcept {
        const auto r = readIdx.load(std::memory_order_relaxed);
        if (r == writeIdx.load(std::memory_order_acquire))
            return false;
        out = buffer[r];
        readIdx.store((r + 1) % Capacity, std::memory_order_release);
        return true;
    }

private:
    std::array<UiAudioCommand, Capacity> buffer {};
    std::atomic<size_t> readIdx { 0 };
    std::atomic<size_t> writeIdx { 0 };
};

} // namespace spool
