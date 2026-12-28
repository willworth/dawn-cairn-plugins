#include "Plugin.h"
#include "Panel.h"

namespace roomglass {
using namespace dawn::ui;
namespace {
const Theme blueprint {Colour(0xff3f7f86), Colour(0xff1b2733), Colour(0xff2a3a4a), Colour(0xffc8d7dc), Colour(0xff8ac8be),
                       "a reverb you can see through",
                       "Drag the source, the microphones and the walls. Listen to Direct, Early and Late one at a time."};

// Placeholder face: the main controls present, no floorplan yet.
class RoomFace final : public Face {
public:
    explicit RoomFace(Plugin& owner) : Face(owner, blueprint) {
        selector(Roomglass::kind, {42, 397, 150, 40});
        selector(Roomglass::listen, {210, 397, 150, 40});
        toggle(Roomglass::learn, {380, 396, 100, 42});
        knobs(18, 320, "Space", {Roomglass::decay, Roomglass::predelay, Roomglass::spread});
        knobs(346, 220, "Send filter", {Roomglass::lowCut, Roomglass::highCut}, true);
        knobs(574, 408, "Layers", {Roomglass::direct, Roomglass::early, Roomglass::late, Roomglass::output});
    }
    void refresh() override {}
    void draw(Graphics&) override {}
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<RoomFace>(*this));
}
} // namespace roomglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new roomglass::Plugin(); }
#endif
