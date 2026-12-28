#include "Plugin.h"
#include "Panel.h"

namespace burnglass {
using namespace dawn::ui;
namespace {
const Theme look {Colour(0xffb5532a), Colour(0xff2a1c18), Colour(0xff3d2a24), Colour(0xffe0d2c8), Colour(0xfff0a352),
                  "saturation you can see through",
                  "Turn Drive up. Switch Listen to Delta to hear only what was added."};

// Placeholder face: a few controls present, no X-ray yet.
class PlainFace final : public Face {
public:
    explicit PlainFace(Plugin& owner) : Face(owner, look) {
        selector(Burnglass::listen, {42, 397, 150, 40});
        toggle(Burnglass::match, {210, 396, 100, 42});
        toggle(Burnglass::learn, {320, 396, 100, 42});
        knobs(18, 351, "Level", {Burnglass::amount});
    }
    void refresh() override {}
    void draw(Graphics&) override {}
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<PlainFace>(*this));
}
} // namespace burnglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new burnglass::Plugin(); }
#endif
