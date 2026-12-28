#pragma once

#include "Sound.h"

namespace patter {

// Fractions of the original performance, never quantised in storage. Keep the
// time in microseconds so a session can change sample rate without retiming it.
struct Hit {
    uint32_t us = 0;
    int lane = 0, velocity = 1;
    bool operator==(const Hit&) const = default;
};
struct Pattern {
    static constexpr int limit = 192;
    static constexpr uint32_t longest = 32000000;
    uint32_t duration = 0;
    int size = 0;
    std::array<Hit, limit> hits {};
    bool valid() const noexcept {
        if (size == 0) return duration == 0;
        // A take starts on its first attack. The player may then move or remove
        // that hit, leaving an intentional rest at the front of the bar.
        if (size < 0 || size > limit || duration < 120000 || duration > longest)
            return false;
        uint32_t last = 0;
        for (int i = 0; i < size; ++i) {
            const auto& h = hits[static_cast<size_t>(i)];
            if (h.us < last || h.us >= duration || h.lane < 0 || h.lane > 2 || h.velocity < 1 || h.velocity > 127)
                return false;
            last = h.us;
        }
        return true;
    }
};

// One writer per mailbox. All payload fields are themselves atomic. A racing
// reader discards an incomplete copy instead of making the audio thread wait.
class PatternMailbox {
public:
    uint64_t revision() const noexcept { return generation.load(); }
    void publish(const Pattern& p) noexcept {
        ++generation;
        info.store((uint64_t(p.duration) << 16) | static_cast<uint64_t>(p.size));
        for (int i = 0; i < p.size; ++i) {
            const auto& h = p.hits[static_cast<size_t>(i)];
            entries[static_cast<size_t>(i)].store((uint64_t(h.us) << 16) | (uint64_t(h.lane) << 8) | uint64_t(h.velocity));
        }
        ++generation;
    }
    bool copy(Pattern& p, uint64_t& version) const noexcept {
        version = generation.load();
        if (version & 1u) return false;
        const auto header = info.load();
        p.duration = static_cast<uint32_t>(header >> 16);
        p.size = static_cast<int>(header & 65535u);
        for (int i = 0; i < p.size; ++i) {
            const auto item = entries[static_cast<size_t>(i)].load();
            p.hits[static_cast<size_t>(i)] = {static_cast<uint32_t>(item >> 16),
                static_cast<int>((item >> 8) & 255u), static_cast<int>(item & 255u)};
        }
        return version == generation.load();
    }
    Pattern read() const noexcept {
        Pattern p;
        uint64_t version;
        while (!copy(p, version)) {} // only the editor and session writer call read()
        return p;
    }
private:
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::atomic<uint64_t> generation {}, info {};
    std::array<std::atomic<uint64_t>, Pattern::limit> entries {};
};

struct Measure {
    int numerator, denominator, group;
    bool operator==(const Measure&) const = default;
};
inline constexpr std::array<Measure, 5> measures {{{4, 4, 1}, {3, 4, 1}, {6, 8, 3}, {5, 4, 1}, {12, 8, 3}}};
inline constexpr std::array<int, 3> noteNumbers {{36, 38, 42}};

struct Grid {
    Measure measure {};
    int bars = 1;
    float tighten = 0;
    double hostBpm = 0;
    bool operator==(const Grid& g) const noexcept {
        return measure == g.measure && bars == g.bars && std::abs(tighten - g.tighten) < .0001f &&
               std::abs(hostBpm - g.hostBpm) < .01;
    }

    int subdivisions() const noexcept { return 16 * bars * measure.numerator / measure.denominator; }
    double quarters() const noexcept { return .25 * subdivisions(); }
    double bpm(const Pattern& p) const noexcept {
        if (hostBpm > 0) return hostBpm;
        return p.duration > 0 ? 60000000.0 * quarters() / p.duration : 0.;
    }
    double seconds(const Pattern& p) const noexcept {
        return hostBpm > 0 ? quarters() * 60.0 / hostBpm : .000001 * p.duration;
    }
    double position(const Pattern& p, int i) const noexcept {
        if (p.duration == 0) return 0;
        const auto raw = static_cast<double>(p.hits[static_cast<size_t>(i)].us) / p.duration;
        const auto n = static_cast<double>(subdivisions());
        // Keep a deliberate upbeat at the very end inside this bar. Never wrap it to beat one.
        const auto snap = std::min(n - 1., std::round(raw * n)) / n;
        return tighten == 1.f ? snap : raw + (snap - raw) * tighten;
    }
};
} // namespace patter
