#include "Bandglass.h"

// Placeholder: passes sound straight through until the real filters land.
namespace bandglass {
using namespace dawn;

Bandglass::Shape Bandglass::shape(const Settings&, Band) noexcept { return {}; }
float Bandglass::band(const Settings&, Band, float) noexcept { return 0; }
float Bandglass::response(const Settings&, float) noexcept { return 0; }
float Bandglass::hidden(float, float, float) noexcept { return 0; }
void Bandglass::prepare(float sampleRate) { rate = sampleRate; params.prepare(rate); reset(); }
void Bandglass::reset() noexcept {}
void Bandglass::update(const Settings& p, Transport) noexcept { params.set(p, controls, presets[0].values); }
Frame Bandglass::process(Frame x) noexcept { params.tick(); return x.checked(); }
} // namespace bandglass
