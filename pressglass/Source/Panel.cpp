#include "Plugin.h"
#include "Panel.h"

namespace pressglass {
using namespace dawn::ui;
namespace {
const Theme slate {Colour(0xffc4532f), Colour(0xff1c2a30), Colour(0xff2b3d44), Colour(0xffc9d6d2), Colour(0xffedb760),
                   "a compressor you can see through",
                   "Pull Threshold down until the curtain moves. Switch Listen to Delta to hear only what was shaved."};

// Placeholder face: every control present, no X-ray yet.
class PressFace final : public Face {
public:
    explicit PressFace(Plugin& owner) : Face(owner, slate) {
        selector(Pressglass::topology, {42, 397, 150, 40});
        selector(Pressglass::listen, {210, 397, 150, 40});
        toggle(Pressglass::match, {380, 396, 100, 42});
        toggle(Pressglass::learn, {490, 396, 100, 42});
        knobs(18, 351, "Squeeze", {Pressglass::threshold, Pressglass::ratio, Pressglass::knee});
        knobs(379, 351, "Timing", {Pressglass::attack, Pressglass::release, Pressglass::sidechain}, true);
        knobs(740, 242, "Level", {Pressglass::makeup, Pressglass::mix});
    }
    void refresh() override {}
    void draw(Graphics&) override {}
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<PressFace>(*this));
}
} // namespace pressglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new pressglass::Plugin(); }
#endif
