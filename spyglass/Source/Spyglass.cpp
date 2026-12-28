#include "Spyglass.h"

// Placeholder: passes the mix straight through until the real engine lands.
namespace spyglass {
using namespace dawn;

std::shared_ptr<const Spyglass::Clip> Spyglass::make(std::span<const float>, std::span<const float>, double, float) { return {}; }
Spyglass::Analysis Spyglass::analyse(const Clip&, size_t, size_t) { return {}; }
void Spyglass::offer(size_t, const Clip*) noexcept {}
void Spyglass::prepare(float sampleRate) { rate = sampleRate; reset(); }
void Spyglass::reset() noexcept {}
void Spyglass::update(const Settings&, Transport) noexcept {}
void Spyglass::event(Event) noexcept {}
Frame Spyglass::process(Frame x) noexcept { return x; }
} // namespace spyglass
