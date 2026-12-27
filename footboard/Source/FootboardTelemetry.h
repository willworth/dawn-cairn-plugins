#pragma once

#include "FootboardParams.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace footboard {

// Lock-free telemetry published by the audio thread and read by the 60fps UI.
struct FootboardTelemetry {
    std::array<std::atomic<float>, kNumVoices> voiceEnergy {};
    std::atomic<int>   currentStep   { -1 };   // Active step index (0..stepsPerBar-1), -1 when stopped
    std::atomic<int>   currentPulse  { 0 };    // Current main pulse index (0..pulsesPerBar-1)
    std::atomic<float> barPhase      { 0.0f }; // 0..1 across current bar
    std::atomic<float> pendulumAngle { 0.0f }; // -1..+1 smooth sinusoidal pendulum swing synced to main pulse!
    std::atomic<float> effectiveBpm  { 92.0f };
    std::atomic<bool>  isRunning     { false };
    std::atomic<bool>  usingHostClock{ false };
    std::atomic<float> outPeakL      { 0.0f };
    std::atomic<float> outPeakR      { 0.0f };

    static constexpr int kScopeSize = 128;
    std::array<std::atomic<float>, kScopeSize> scope {};
    std::atomic<uint32_t> scopeWritePos { 0 };

    void reset() {
        for (auto& e : voiceEnergy) e.store(0.0f, std::memory_order_relaxed);
        currentStep.store(-1, std::memory_order_relaxed);
        currentPulse.store(0, std::memory_order_relaxed);
        barPhase.store(0.0f, std::memory_order_relaxed);
        pendulumAngle.store(0.0f, std::memory_order_relaxed);
        effectiveBpm.store(92.0f, std::memory_order_relaxed);
        isRunning.store(false, std::memory_order_relaxed);
        usingHostClock.store(false, std::memory_order_relaxed);
        outPeakL.store(0.0f, std::memory_order_relaxed);
        outPeakR.store(0.0f, std::memory_order_relaxed);
        for (auto& s : scope) s.store(0.0f, std::memory_order_relaxed);
        scopeWritePos.store(0, std::memory_order_relaxed);
    }
};

// Lock-free shared pattern storage (6 voices x 16 steps of 0..3 hit strength)
// Safe to read on audio thread and edit from UI/preset loader with zero locks!
struct AtomicPattern {
    std::array<std::array<std::atomic<uint8_t>, kMaxSteps>, kNumVoices> cells {};

    void loadFrom(const PatternMatrix& m) noexcept {
        for (size_t v = 0; v < kNumVoices; ++v)
            for (size_t s = 0; s < kMaxSteps; ++s)
                cells[v][s].store(m[v][s], std::memory_order_relaxed);
    }

    PatternMatrix snapshot() const noexcept {
        PatternMatrix m {};
        for (size_t v = 0; v < kNumVoices; ++v)
            for (size_t s = 0; s < kMaxSteps; ++s)
                m[v][s] = cells[v][s].load(std::memory_order_relaxed);
        return m;
    }

    uint8_t get(int voice, int step) const noexcept {
        if (voice < 0 || voice >= kNumVoices || step < 0 || step >= kMaxSteps) return 0;
        return cells[static_cast<size_t>(voice)][static_cast<size_t>(step)].load(std::memory_order_relaxed);
    }

    void set(int voice, int step, uint8_t value) noexcept {
        if (voice < 0 || voice >= kNumVoices || step < 0 || step >= kMaxSteps) return;
        cells[static_cast<size_t>(voice)][static_cast<size_t>(step)].store(
            static_cast<uint8_t>(value > 3 ? 0 : value), std::memory_order_relaxed);
    }
};

struct UiAudioCommand {
    enum class Type : uint8_t {
        TriggerVoice = 0, // Directly strike one of the 6 physical voices (index 0..5)
        ResetBar     = 1, // Restart groove from step 0 on next block
        AllSoundOff  = 2
    };
    Type  type = Type::TriggerVoice;
    int   voiceIndex = 0;
    float velocity = 0.80f;
};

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

} // namespace footboard
