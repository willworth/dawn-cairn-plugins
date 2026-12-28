#pragma once

// Small, allocation-free building blocks shared by the instruments and the offline checks.
// Nothing here depends on a host, a window system or an audio device.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace dawn {
using std::size_t;
constexpr float tau = 2.f * std::numbers::pi_v<float>;

inline float clean(float x, float fallback = 0.f) noexcept { return std::isfinite(x) ? x : fallback; }
inline float unit(float x) noexcept { return std::clamp(x, 0.f, 1.f); }
inline float lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
inline float smooth(float x) noexcept { x = unit(x); return x * x * (3.f - 2.f * x); }
inline float dbGain(float db) noexcept { return std::exp2(db * (1.f / 6.020599913f)); }
inline float hz(int midi) noexcept { return 440.f * std::exp2(static_cast<float>(midi - 69) / 12.f); }
inline float coefficient(float rate, float seconds) noexcept { return -std::expm1(-1.f / (rate * seconds)); }
inline float cutoff(float rate, float frequency) noexcept { return -std::expm1(-tau * frequency / rate); }
inline float follow(float& value, float target, float a) noexcept { return value += a * (target - value); }
inline float glide(float& value, float target, float a) noexcept {
    // At high sample rates a one-pole can stall a few hundred float steps short
    // of unity. Controls with a true dry or mute position must reach it exactly.
    const auto previous = value;
    follow(value, target, a);
    if (std::abs(value - previous) < 1.e-12f || std::abs(value - target) < 1.e-7f) value = target;
    return value;
}
inline float safeInput(float x) noexcept { return std::clamp(clean(x), -8.f, 8.f); }

// Keep the linear region linear. Only the very top of the wet signal needs a knee.
inline float ceiling(float x) noexcept {
    x = clean(x);
    const auto excess = std::abs(x) - .78f;
    if (excess <= 0.f) return x;
    return std::copysign(.78f + excess / (1.f + 5.55f * excess), x);
}

struct Frame {
    float l = 0, r = 0;
    float peak() const noexcept { return std::max(std::abs(l), std::abs(r)); }
    Frame checked() const noexcept { return {safeInput(l), safeInput(r)}; }
};

struct Random {
    uint32_t seed = 0x7d3645bu;
    float bipolar() noexcept {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float>(seed >> 8) * (1.f / 8388608.f) - 1.f;
    }
};

// One damped, rotating mode. strike() displaces the mode. No per-sample trigonometry.
struct Mode {
    float x = 0, y = 0, c = 0, s = 0;
    void tune(float rate, float frequency, float decaySeconds) noexcept {
        const float angle = tau * std::min(.45f, frequency / rate);
        const float decay = std::exp(-1.f / (rate * decaySeconds));
        c = decay * std::cos(angle);
        s = decay * std::sin(angle);
    }
    void strike(float force) noexcept { x += force; }
    float tick(float excitation = 0.f) noexcept {
        const float a = x * c - y * s + excitation;
        y = x * s + y * c;
        x = a;
        return y;
    }
};

// fine: milliseconds that keep their decimals below 10 ms. freq: audio frequencies, shown in Hz or kHz.
// number: a bare figure with no unit, such as the Q of a filter.
enum class Unit { percent, db, ms, seconds, hz, factor, toggle, choice, fine, metres, freq, number };
struct Control {
    const char* id;
    const char* name;
    const char* tip;
    Unit unit = Unit::percent;
    float low = 0, high = 1, skew = 1;
    const char* labels = "";
    bool inPreset = true;

    float clamp(float x, float fallback) const noexcept {
        x = std::clamp(clean(x, fallback), low, high);
        return (unit == Unit::choice || unit == Unit::toggle) ? std::round(x) : x;
    }
};
template <size_t N> using Values = std::array<float, N>;
template <size_t N> struct Preset {
    const char* name;
    const char* hint;
    Values<N> values;
};

// The sound engines receive a plain control frame. Discrete switches change at the
// block edge, while continuous controls glide per sample even on long offline blocks.
template <size_t N> struct Smoother {
    Values<N> v {}, goal {};
    float step = 1;
    bool initial = true;
    void prepare(float rate, float time = .009f) noexcept { initial = true; step = coefficient(rate, time); }
    void set(const Values<N>& next, const std::array<Control, N>& specs, const Values<N>& defaults) noexcept {
        for (size_t i = 0; i != N; ++i) {
            goal[i] = specs[i].clamp(next[i], defaults[i]);
            if (initial || specs[i].unit == Unit::toggle || specs[i].unit == Unit::choice)
                v[i] = goal[i];
        }
        initial = false;
    }
    const Values<N>& tick() noexcept {
        for (size_t i = 0; i != N; ++i)
            if (std::abs(v[i] - goal[i]) > 0.f) glide(v[i], goal[i], step);
        return v;
    }
};

struct Event { int kind = 0, a = 0, b = 0; }; // Channel MIDI status or an engine's own panel gesture.

// One writer (panel), one reader (render). Never let a backlog of clicks block a host.
template <typename Item, size_t capacity> class Queue {
public:
    bool push(const Item& item) noexcept {
        const auto w = write.load(std::memory_order_relaxed), next = (w + 1) % capacity;
        if (next == read.load(std::memory_order_acquire)) return false;
        data[w] = item;
        write.store(next, std::memory_order_release);
        return true;
    }
    bool pop(Item& item) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        item = data[r];
        read.store((r + 1) % capacity, std::memory_order_release);
        return true;
    }
private:
    std::array<Item, capacity> data {};
    std::atomic<size_t> read {0}, write {0};
};

struct Meter {
    std::atomic<float> level {};
    void push(float peak) noexcept {
        auto old = level.load(std::memory_order_relaxed);
        if (peak > old) level.compare_exchange_strong(old, peak, std::memory_order_relaxed);
    }
    float read() noexcept { return level.exchange(0.f, std::memory_order_relaxed); }
};

struct Transport {
    double bpm = 0;        // zero means the host did not supply a tempo
    bool playing = true;   // false only when the host says its transport is stopped
    bool offline = false;  // the host is rendering faster or slower than real time, as in a bounce
};
} // namespace dawn
