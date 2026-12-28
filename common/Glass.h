#pragma once

// Shared by the see-through teaching effects. The render thread draws a strip chart
// of what it is doing and the panel reads it back, so the picture is the sound.
#include "Sound.h"

namespace dawn::glass {

// One writer (render), one reader (panel), no locks and no allocation.
// Columns are published at a fixed rate whatever the sample rate, so a picture
// scrolls at the same speed in every session. `written()` only ever grows:
// column `i` stays readable until `Capacity` newer columns have replaced it.
template <size_t Lanes, size_t Capacity = 4096>
class Trace {
public:
    static constexpr float columnsPerSecond = 200.f;
    static constexpr size_t capacity = Capacity;
    using Column = std::array<float, Lanes>;

    static int hop(float sampleRate) noexcept {
        return std::max(1, static_cast<int>(std::lround(sampleRate / columnsPerSecond)));
    }
    void push(const Column& column) noexcept {
        const auto at = head.load(std::memory_order_relaxed);
        auto& slot = data[at % Capacity];
        for (size_t i = 0; i < Lanes; ++i) slot[i].store(column[i], std::memory_order_relaxed);
        head.store(at + 1, std::memory_order_release);
    }
    uint64_t written() const noexcept { return head.load(std::memory_order_acquire); }
    Column read(uint64_t index) const noexcept {
        Column column;
        const auto& slot = data[index % Capacity];
        for (size_t i = 0; i < Lanes; ++i) column[i] = slot[i].load(std::memory_order_relaxed);
        return column;
    }

private:
    std::array<std::array<std::atomic<float>, Lanes>, Capacity> data {};
    std::atomic<uint64_t> head {0};
};

// The lowest and highest sample seen since the last column, for drawing a waveform.
struct Extent {
    float low = 0, high = 0;
    void add(float x) noexcept { low = std::min(low, x); high = std::max(high, x); }
    void clear() noexcept { low = high = 0; }
};

} // namespace dawn::glass
