#include "Pressglass.h"

// Placeholder: passes sound straight through until the real gain cells land.
namespace pressglass {
using namespace dawn;

Pressglass::Character Pressglass::character(const Settings& p) noexcept {
    return {p[attack], p[release], 0, p[knee], p[ratio], false, false};
}
float Pressglass::curve(const Settings& p, float in) noexcept {
    return in <= p[threshold] ? in : p[threshold] + (in - p[threshold]) / std::max(1.f, p[ratio]);
}
void Pressglass::prepare(float sampleRate) { rate = sampleRate; params.prepare(rate); reset(); }
void Pressglass::reset() noexcept {}
void Pressglass::update(const Settings& p, Transport) noexcept { params.set(p, controls, presets[0].values); }
Frame Pressglass::process(Frame x) noexcept { params.tick(); return x.checked(); }
} // namespace pressglass
