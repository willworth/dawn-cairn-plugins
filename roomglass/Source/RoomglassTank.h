#pragma once

#include "Sound.h"
#include <vector>

namespace roomglass::detail {
using dawn::Frame;

// A trapezoidal two-pole filter. The state is independent of tuning, so a
// moving cutoff doesn't suddenly reinterpret samples in the integrators.
struct Pole {
    float a = 0, b = 0, c = 0;
    void tune(float rate, float frequency, float damping = 1.41421356f) noexcept;
};
struct Filter {
    float s = 0, t = 0;
    float band(float x, Pole p) noexcept;
    float split(float x, Pole p, bool high) noexcept;
};

using Octaves = dawn::Values<8>;
using Lines = dawn::Values<32>;
constexpr size_t coilSections = 80;
struct Network {
    int type = 0;
    std::array<size_t, 32> length {};
    Lines gain {};
    std::array<Lines, 7> low {}, band {};
    float scale = 0, mid = 1, side = 0;
    std::array<size_t, 3> pickup {};
    std::array<float, 3> dispersion {};
    void design(float rate, int architecture, float size, float stereo, const Octaves& rt,
                float level, float offset, float skew) noexcept;
};

struct Tank {
    void prepare(float rate);
    void clear() noexcept;
    bool started() const noexcept { return clock > 0; }
    Frame tick(Frame x, const Network& a, const Network& b, float fade) noexcept;

private:
    // Only the writer advances. A new tank sees zero behind the write frontier.
    std::vector<float> memory;
    size_t mask = 0, stride = 0, clock = 0;
    std::array<Pole, 7> poles {};
    std::array<Lines, 7> s {}, t {};
    std::array<Lines, 3> steel {};
    std::array<dawn::Values<3>, coilSections> coils {};
    Pole bass {}, treble {};
    std::array<Filter, 2> hp {}, lp {};
    std::array<size_t, 32> taps {};
    std::array<std::array<size_t, 20>, 3> diffusion {};
    float step = 0, sine = 0, cosine = 1;
    float read(size_t line, size_t delay) const noexcept;
    void write(size_t line, float x) noexcept;
    Frame scatter(Frame x, int type) noexcept;
    template<size_t N, bool moving>
    void damp(Lines& line, const Network& a, const Network& b, float fade) noexcept;
    template<size_t N, bool moving>
    Frame diffuse(Frame x, const Network& a, const Network& b, float fade) noexcept;
    Frame drip(Frame x, const Network& a, const Network& b, float fade) noexcept;
};
} // namespace roomglass::detail
