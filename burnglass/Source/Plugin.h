#pragma once

#include "Burnglass.h"
#include "Processor.h"
#include <optional>

namespace burnglass {
class Plugin final : public dawn::Processor<Burnglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
    static constexpr int lessonCount = 10;
    std::atomic<bool> drawerOpen {false};
    std::atomic<int> lesson {-1};

    // The panel alone touches the return point. Restoring a session,
    // possibly on another thread, invalidates the old one.
    std::optional<Burnglass::Settings> kept;
    std::atomic<bool> stale {false};

protected:
    void writeExtra(juce::XmlElement& root) const override {
        auto* page = root.createNewChildElement("GuidedEars");
        page->setAttribute("open", drawerOpen.load() ? 1 : 0);
        page->setAttribute("lesson", lesson.load());
        root.getChildByName("Controls")->setAttribute("source", 0.);
    }
    bool readExtra(const juce::XmlElement& root) override {
        // Even a hand-edited preset must never start the oscillator.
        if (root.getChildByName("Controls")->getDoubleAttribute("source") >= .5) return false;
        if (const auto* page = root.getChildByName("GuidedEars")) {
            drawerOpen.store(page->getIntAttribute("open") != 0);
            lesson.store(std::clamp(page->getIntAttribute("lesson", -1), -1, lessonCount - 1));
        }
        stale.store(true);
        return true;
    }
};
} // namespace burnglass
