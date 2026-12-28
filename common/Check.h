#pragma once

// Offline checks and small, deterministic, device-free listening examples.
#include "Sound.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <vector>

namespace check {
using namespace dawn;
using Samples = std::vector<Frame>;
inline constexpr int sr = 48000;
inline int passed = 0, failed = 0;
inline std::filesystem::path destination;

inline void test(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << '\n';
    if (ok) ++passed;
    else ++failed;
}
inline bool options(int argc, char** argv) {
    if (argc == 1) return true;
    if (argc == 3 && std::string_view(argv[1]) == "--out") {
        destination = argv[2];
        std::filesystem::create_directories(destination);
        return true;
    }
    std::cerr << "usage: " << argv[0] << " [--out demo-folder]\n";
    return false;
}
inline int result() {
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
inline double rms(std::span<const Frame> x) {
    double sum = 0;
    for (const auto& y : x) sum += double(y.l) * y.l + double(y.r) * y.r;
    return std::sqrt(sum / (2 * x.size()));
}
inline float peak(std::span<const Frame> x) {
    float maximum = 0;
    for (auto y : x) {
        if (!std::isfinite(y.l) || !std::isfinite(y.r)) return std::numeric_limits<float>::infinity();
        maximum = std::max(maximum, y.peak());
    }
    return maximum;
}
inline double at(std::span<const Frame> x, float frequency, int rate = sr) {
    double re = 0, im = 0;
    const auto angle = 2 * std::numbers::pi * frequency / rate;
    for (size_t i = 0; i < x.size(); ++i) {
        const double w = .5 - .5 * std::cos(2 * std::numbers::pi * i / x.size());
        const double mono = double(x[i].l + x[i].r) * .5 * w;
        re += mono * std::cos(i * angle);
        im -= mono * std::sin(i * angle);
    }
    return 4.0 * std::hypot(re, im) / x.size();
}
inline std::span<const Frame> region(const Samples& x, double begin, double end, int rate = sr) {
    const auto from = static_cast<size_t>(std::llround(begin * rate));
    const auto to = static_cast<size_t>(std::llround(end * rate));
    if (to > x.size() || from >= to) throw std::out_of_range("Bad analysis region");
    return std::span<const Frame>(x).subspan(from, to - from);
}
inline float difference(std::span<const Frame> a, std::span<const Frame> b) {
    if (a.size() != b.size()) return std::numeric_limits<float>::infinity();
    float delta = 0;
    for (size_t i = 0; i < a.size(); ++i)
        delta = std::max({delta, std::abs(a[i].l - b[i].l), std::abs(a[i].r - b[i].r)});
    return delta;
}

// A simple decaying test note. Never uses files or host audio.
inline float pluck(float t, float freq, float decay = 3.f) {
    if (t < 0.f) return 0.f;
    float y = 0;
    for (int h = 1; h <= 9; ++h) {
        const float k = static_cast<float>(h);
        y += std::sin(tau * (freq * k * (1.f + .00004f * k * k)) * t) *
             std::exp(-decay * t * (1.f + .24f * k)) / k;
    }
    return .29f * y * smooth(t * 820.f);
}
inline Frame both(float v) noexcept { return {v, v}; }

inline void wav(const std::string& filename, const Samples& audio, float target = .065f) {
    if (destination.empty()) return;
    if (audio.empty() || !(peak(audio) > .0001f && peak(audio) < 1.f && rms(audio) > .000001)) {
        test(false, "Demo levels " + filename);
        return;
    }
    const float gain = std::min(.84f / peak(audio), target / static_cast<float>(rms(audio)));
    std::ofstream f(destination / filename, std::ios::binary);
    auto bytes = [&](uint32_t x, int n) { for (int i = 0; i < n; ++i) f.put(static_cast<char>((x >> (8 * i)) & 255)); };
    const auto size = static_cast<uint32_t>(audio.size() * 6);
    f.write("RIFF", 4); bytes(size + 36, 4); f.write("WAVEfmt ", 8);
    bytes(16, 4); bytes(1, 2); bytes(2, 2); bytes(sr, 4); bytes(sr * 6, 4); bytes(6, 2); bytes(24, 2);
    f.write("data", 4); bytes(size, 4);
    for (const auto y : audio)
        for (const float v : {y.l, y.r}) bytes(static_cast<uint32_t>(std::lround(8388607.f * v * gain)), 3);
    f.close();
    test(f.good() && std::filesystem::file_size(destination / filename) == size + 44, filename + " 48 kHz, stereo, 24-bit");
}

template<class E> void torture() {
    auto engine = std::make_unique<E>();
    for (const int rate : {8000, 32000, 44100, 48000, 88200, 96000, 192000}) {
        engine->prepare(static_cast<float>(rate));
        Random rng;
        float maximum = 0;
        bool sane = true;
        for (int i = 0; i < 25000; ++i) {
            if (i % 173 == 0) {
                typename E::Settings p;
                for (auto& f : p) f = rng.bipolar() * 1.e6f;
                if (i % 2 == 0) p[static_cast<size_t>(i) % E::count] = std::numeric_limits<float>::quiet_NaN();
                engine->update(p, {140.});
                engine->event({0x90 | ((i / 173) & 15), i % 128, 127});
                engine->event({0xe0, i % 127, 127});
                if (i % 5 == 0) engine->event({0xb0, 64, 127});
            }
            const auto v = engine->process({i % 29 == 0 ? std::numeric_limits<float>::infinity() : rng.bipolar() * 6,
                                            i % 17 == 0 ? std::numeric_limits<float>::quiet_NaN() : rng.bipolar()});
            sane = sane && std::isfinite(v.l) && std::isfinite(v.r);
            maximum = std::max(maximum, v.peak());
        }
        engine->reset();
        engine->update(E::presets[0].values);
        bool silent = true;
        for (int i = 0; i < 1024; ++i) silent = silent && engine->process({}).peak() == 0;
        test(sane && maximum <= 1.f && silent, "Stress, finite output and reset at " + std::to_string(rate) + " Hz");
    }
}
} // namespace check
