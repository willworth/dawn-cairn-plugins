#pragma once

#include "Sound.h"
#include <vector>

namespace tintype {

// A short diffuse tail around the print. Eight different flights through the
// room meet at a lossless Householder junction and a lossy low-pass at each wall.
class Halation {
    struct Path {
        std::vector<float> memory;
        size_t head = 0, filled = 0;
        float filtered = 0, modulation = 0, delta = 0, angle = 0, speed = 0;
    };
    std::array<Path, 8> paths;
    static constexpr int stride = 32;
    int step = 0;
    float damping = 0, depth = 0;
public:
    void prepare(float rate) {
        constexpr std::array<float, 8> ms {17.19f, 20.57f, 23.83f, 27.73f, 32.81f, 36.37f, 41.53f, 46.49f};
        constexpr std::array<float, 8> speeds {.163f, .241f, .31f, .113f, .293f, .197f, .377f, .269f};
        for (size_t i = 0; i < ms.size(); ++i) {
            paths[i].memory.resize(static_cast<size_t>(rate * .001f * ms[i]) | 1u);
            paths[i].speed = dawn::tau * stride * speeds[i] / rate;
        }
        damping = dawn::cutoff(rate, 4800);
        depth = rate * .00068f;
        reset();
    }
    void reset() noexcept {
        step = 0;
        float angle = 0;
        for (auto& p : paths) {
            p.filled = p.head = 0;
            p.filtered = p.modulation = p.delta = 0;
            p.angle = angle;
            angle += .79f;
        }
    }
    dawn::Frame tick(dawn::Frame in, float amount) noexcept {
        float sum = 0;
        for (auto& p : paths) {
            // Slightly different, slow changes of distance in the reflections
            // give long-held prints movement without bending the direct note.
            if (step == 0) {
                p.angle += p.speed;
                if (p.angle > dawn::tau) p.angle -= dawn::tau;
                const float target = depth * (1.f + .97f * amount * std::sin(p.angle));
                p.delta = (target - p.modulation) / stride;
            }
            p.modulation += p.delta;
            const auto offset = static_cast<size_t>(p.modulation);
            size_t index = p.head + offset;
            if (index >= p.memory.size()) index -= p.memory.size();
            const auto next = index + 1 == p.memory.size() ? 0 : index + 1;
            const float delayed = p.filled < p.memory.size() ? 0.f :
                dawn::lerp(p.memory[index], p.memory[next], p.modulation - static_cast<float>(offset));
            sum += dawn::follow(p.filtered, delayed, damping);
        }
        if (++step == stride) step = 0;
        const float k = .54f + .31f * amount;
        for (size_t i = 0; i < paths.size(); ++i) {
            auto& p = paths[i];
            const auto v = (i & 1u) ? in.r : in.l;
            p.memory[p.head] = ((i & 2u) ? -.32f : .32f) * v + k * (p.filtered - .25f * sum);
            if (++p.head == p.memory.size()) p.head = 0;
            if (p.filled < p.memory.size()) ++p.filled;
        }
        const float left = paths[1].filtered - paths[3].filtered + paths[4].filtered - paths[6].filtered;
        const float right = paths[0].filtered - paths[2].filtered - paths[5].filtered + paths[7].filtered;
        const float direct = 1.f - amount * .45f;
        return {direct * in.l + amount * .53f * left, direct * in.r + amount * .53f * right};
    }
};
} // namespace tintype
