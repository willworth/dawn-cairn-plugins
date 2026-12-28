#pragma once

#include "Sound.h"
#include <bit>
#include <span>
#include <type_traits>

namespace tintype {

// A plate describes the movement of spectral peaks through time. It contains
// neither the samples, their phases, nor the name or path of the original file.
struct Plate {
    static constexpr size_t partials = 24, frames = 12;
    using Spectrum = std::array<float, partials>;
    Spectrum ratio {};
    std::array<Spectrum, frames> amplitude {};
    std::array<float, frames> noise {};
    float root = 0, seconds = 0;
    bool valid() const noexcept;
    void balance() noexcept;
    bool operator==(const Plate&) const = default;
};

enum class Subject { porcelain, ember, choir, paper, motor, harbour, pollen, wire, total };
inline constexpr size_t subjectCount = static_cast<size_t>(Subject::total);
inline constexpr std::array<const char*, subjectCount> names {{
    "Porcelain", "Ember", "Mouth", "Paper", "Motor", "Harbour", "Pollen", "Wire"
}};
const std::array<Plate, subjectCount>& stock();

// Offline only. Analyse the first four seconds of sound, skipping leading quiet.
// Invalid, silent and very short inputs leave the destination untouched.
bool expose(std::span<const float> mono, double sampleRate, Plate& destination);

// The editor/session thread publishes an immutable print. The render thread
// never waits and tries again next block if a print changed during a read.
class Album {
    static_assert(std::is_trivially_copyable_v<Plate>);
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    using Words = std::array<uint32_t, sizeof(Plate) / sizeof(uint32_t)>;
public:
    uint64_t revision() const noexcept { return generation.load(); }
    void publish(const Plate& plate) noexcept {
        const auto src = std::bit_cast<Words>(plate);
        auto v = generation.load();
        while ((v & 1u) || !generation.compare_exchange_weak(v, v + 1)) v = generation.load();
        for (size_t i = 0; i < src.size(); ++i) values[i].store(src[i]);
        generation.store(v + 2);
    }
    bool copy(Plate& plate, uint64_t& revisionRead) const noexcept {
        revisionRead = generation.load();
        if (revisionRead & 1u) return false;
        Words dst {};
        for (size_t i = 0; i < dst.size(); ++i) dst[i] = values[i].load();
        if (revisionRead != generation.load()) return false;
        plate = std::bit_cast<Plate>(dst);
        return true;
    }
    Plate read() const noexcept {
        Plate plate;
        uint64_t v;
        while (!copy(plate, v)) {} // editor and host state only
        return plate;
    }
private:
    std::atomic<uint64_t> generation {};
    std::array<std::atomic<uint32_t>, std::tuple_size_v<Words>> values {};
};
} // namespace tintype
