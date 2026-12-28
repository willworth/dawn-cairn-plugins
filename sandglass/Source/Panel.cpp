#include "Plugin.h"
#include "Panel.h"

namespace sandglass {
using namespace dawn::ui;
namespace {
const Theme look {Colour(0xff9a7b3c), Colour(0xff26231c), Colour(0xff38342a), Colour(0xffded8c6), Colour(0xffe9c46a),
                  "a de-esser you can see through",
                  "Lower Threshold until the S sounds soften. Switch Listen to Delta to hear only what was taken."};

// Placeholder face: a few controls present, no X-ray yet.
class PlainFace final : public Face {
public:
    explicit PlainFace(Plugin& owner) : Face(owner, look) {
        selector(Sandglass::listen, {42, 397, 150, 40});
        toggle(Sandglass::match, {210, 396, 100, 42});
        toggle(Sandglass::learn, {320, 396, 100, 42});
        knobs(18, 351, "Level", {Sandglass::amount});
    }
    void refresh() override {}
    void draw(Graphics&) override {}
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<PlainFace>(*this));
}
} // namespace sandglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new sandglass::Plugin(); }
#endif
