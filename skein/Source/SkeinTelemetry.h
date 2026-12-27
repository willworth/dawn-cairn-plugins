#pragma once

#include "SkeinParams.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace skein {

// Lock-free telemetry published by the audio thread and read by the 60fps editor.
struct SkeinTelemetry {
    std::array<std::atomic<float>, kNumSympatheticStrings> harpEnergy {};
    std::array<std::atomic<int>,   kNumSympatheticStrings> harpMidi {};

    std::array<std::atomic<float>, kMaxVoices> voiceEnergy {};
    std::array<std::atomic<float>, kMaxVoices> voiceMidi {};

    std::atomic<float> bowActivity { 0.0f };
    std::atomic<float> modWheel    { 0.0f };
    std::atomic<float> outPeakL    { 0.0f };
    std::atomic<float> outPeakR    { 0.0f };
    std::atomic<int>   activeVoices{ 0 };
    std::atomic<bool>  droneActive { false };

    static constexpr int kScopeSize = 128;
    std::array<std::atomic<float>, kScopeSize> scope {};
    std::atomic<uint32_t> scopeWritePos { 0 };

    void reset() {
        for (auto& e : harpEnergy) e.store(0.0f, std::memory_order_relaxed);
        auto notes = getHarpMidiNotes(HarpTuning::OpenChord, 2, 0, 50);
        for (int i = 0; i < kNumSympatheticStrings; ++i)
            harpMidi[static_cast<size_t>(i)].store(notes[static_cast<size_t>(i)], std::memory_order_relaxed);
        for (auto& e : voiceEnergy) e.store(0.0f, std::memory_order_relaxed);
        for (auto& m : voiceMidi)   m.store(60.0f, std::memory_order_relaxed);
        bowActivity.store(0.0f, std::memory_order_relaxed);
        modWheel.store(0.0f, std::memory_order_relaxed);
        outPeakL.store(0.0f, std::memory_order_relaxed);
        outPeakR.store(0.0f, std::memory_order_relaxed);
        activeVoices.store(0, std::memory_order_relaxed);
        droneActive.store(false, std::memory_order_relaxed);
        for (auto& s : scope) s.store(0.0f, std::memory_order_relaxed);
        scopeWritePos.store(0, std::memory_order_relaxed);
    }
};

// Lock-free single-producer/single-consumer command queue (UI -> Audio thread)
// for interactive string strumming, on-screen keyboard, and audition chord.
struct UiAudioCommand {
    enum class Type : uint8_t {
        NoteOn = 0,
        NoteOff = 1,
        StrumHarpString = 2,
        TriggerAudition = 3,
        AllNotesOff = 4,
        CatchFreeze = 5
    };
    Type type = Type::NoteOn;
    int noteOrIndex = 60;
    float velocity = 0.75f;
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

} // namespace skein
