#pragma once

#include "Sandglass.h"
#include "Processor.h"
#include <optional>

namespace sandglass {
class Plugin final : public dawn::Processor<Sandglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
    static constexpr int lessonCount = 9;
    std::atomic<bool> drawerOpen {false};
    std::atomic<int> lesson {-1};
    // Only the editor handles the saved knobs. Reading a session elsewhere
    // invalidates them without touching the editor's copy on that thread.
    std::optional<Sandglass::Settings> kept;
    std::atomic<bool> stale {false};

protected:
    void writeExtra(juce::XmlElement& root) const override {
        auto* page = root.createNewChildElement("GuidedEars");
        page->setAttribute("open", drawerOpen.load() ? 1 : 0);
        page->setAttribute("lesson", lesson.load());
        // A session must not open playing only the detector or discarded sound.
        root.getChildByName("Controls")->setAttribute("listen", 0.);
    }
    bool readExtra(const juce::XmlElement& root) override {
        if (const auto* page = root.getChildByName("GuidedEars")) {
            drawerOpen.store(page->getIntAttribute("open") != 0);
            lesson.store(std::clamp(page->getIntAttribute("lesson", -1), -1, lessonCount - 1));
        }
        stale.store(true);
        return true;
    }
};
} // namespace sandglass
