#include "Plugin.h"
#include "Panel.h"

namespace spyglass {
using namespace dawn::ui;
namespace {
const Theme look {Colour(0xff2f6f8f), Colour(0xff17222b), Colour(0xff24343f), Colour(0xffcfd9de), Colour(0xffe8b96a),
                  "a finished record to hold your mix against",
                  "Load a record you admire. Switch Listen between Mix and Reference."};

// Placeholder face: a few controls present, no X-ray yet.
class PlainFace final : public Face {
public:
    explicit PlainFace(Plugin& owner) : Face(owner, look) {
        selector(Spyglass::listen, {42, 397, 150, 40});
        toggle(Spyglass::match, {210, 396, 100, 42});
        toggle(Spyglass::learn, {320, 396, 100, 42});
        knobs(18, 351, "Level", {Spyglass::trim});
    }
    void refresh() override {}
    void draw(Graphics&) override {}
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<PlainFace>(*this));
}
} // namespace spyglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new spyglass::Plugin(); }
#endif
