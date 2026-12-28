#pragma once

#include "Pressglass.h"
#include "Processor.h"

namespace pressglass {
class Plugin final : public dawn::Processor<Pressglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;

    // Where the reader left the Guided Ears notebook. It belongs to the session, not the sound.
    static constexpr int lessonCount = 10;
    std::atomic<bool> drawerOpen {false};
    std::atomic<int> lesson {-1}; // -1 is the list of lessons

protected:
    void writeExtra(juce::XmlElement& root) const override {
        auto* page = root.createNewChildElement("GuidedEars");
        page->setAttribute("open", drawerOpen.load() ? 1 : 0);
        page->setAttribute("lesson", lesson.load());
    }
    bool readExtra(const juce::XmlElement& root) override {
        // States without a bookmark are valid and leave the notebook as it is.
        if (const auto* page = root.getChildByName("GuidedEars")) {
            drawerOpen.store(page->getIntAttribute("open") != 0);
            lesson.store(std::clamp(page->getIntAttribute("lesson", -1), -1, lessonCount - 1));
        }
        return true;
    }
};
}
