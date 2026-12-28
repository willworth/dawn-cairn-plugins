#include "Roomglass.h"

// Placeholder: passes sound straight through until the real reverbs land.
namespace roomglass {
using namespace dawn;

Roomglass::Plan Roomglass::plan(const Settings& p) noexcept {
    Plan result;
    result.walls = p[kind] == room || p[kind] == hall;
    result.width = p[width];
    result.depth = p[depth];
    result.height = 3;
    result.source = {p[sourceX] * p[width], p[sourceY] * p[depth]};
    result.micLeft = result.micRight = {p[micX] * p[width], p[micY] * p[depth]};
    result.rt60.fill(1.f);
    return result;
}
void Roomglass::prepare(float sampleRate) { rate = sampleRate; params.prepare(rate); reset(); }
void Roomglass::reset() noexcept {}
void Roomglass::update(const Settings& p, Transport) noexcept { params.set(p, controls, presets[0].values); }
Frame Roomglass::process(Frame x) noexcept { params.tick(); return x.checked(); }
} // namespace roomglass
