#include "Plugin.h"
#include "Panel.h"

namespace bandglass {
using namespace dawn::ui;
namespace {
const Theme moss {Colour(0xff8a6d1f), Colour(0xff1f2a24), Colour(0xff2e3d34), Colour(0xffd0d8cc), Colour(0xffedb760),
                  "an equaliser you can see through",
                  "Drag a dot to shape the sound. Switch Listen to Delta to hear only what the equaliser changed."};

// Placeholder face: a few controls present, no X-ray yet.
class BandFace final : public Face {
public:
    explicit BandFace(Plugin& owner) : Face(owner, moss) {
        selector(Bandglass::type, {42, 397, 150, 40});
        selector(Bandglass::listen, {210, 397, 150, 40});
        toggle(Bandglass::match, {380, 396, 100, 42});
        toggle(Bandglass::learn, {490, 396, 100, 42});
        knobs(18, 351, "Middle band", {Bandglass::midFreq, Bandglass::midGain, Bandglass::midQ});
        knobs(379, 351, "Cuts", {Bandglass::lowCut, Bandglass::highCut}, true);
        knobs(740, 242, "Level", {Bandglass::output});
    }
    void refresh() override {}
    void draw(Graphics&) override {}
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<BandFace>(*this));
}
} // namespace bandglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new bandglass::Plugin(); }
#endif
