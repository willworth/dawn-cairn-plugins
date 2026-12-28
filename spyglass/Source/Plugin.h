#pragma once

#include "Records.h"
#include <optional>

namespace spyglass {
class Plugin final : public dawn::Processor<Spyglass> {
public:
    using Processor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;

    // Where the reader left the Guided Ears notebook. It belongs to the session, not the sound.
    static constexpr int lessonCount = 10;
    std::atomic<bool> drawerOpen {false};
    std::atomic<int> lesson {-1}; // -1 is the list of lessons

    // The controls as they were before a lesson moved them. Only the panel touches this.
    // A restored session makes them stale, and may do so from another thread.
    std::optional<Spyglass::Settings> kept;
    std::atomic<bool> stale {false};

    // The three switches that decide whether the mix is heard untouched. All at zero, it is.
    static constexpr std::array<size_t, 3> bending {Spyglass::listen, Spyglass::window, Spyglass::image};
    void plainMix() { for (const auto i : bending) set(i, 0, true); }

    Records records {*this, engine};
    std::function<void(size_t slot)> asked; // set by the lab, which has no use for a file window

    void prepareToPlay(double rate, int size) override {
        const Records::Call call(records);
        Processor::prepareToPlay(rate, size);
        records.sampleRate(static_cast<double>(static_cast<float>(rate)));
    }
    void reset() override {
        const Records::Call call(records);
        Processor::reset();
        records.gesturesLost();
    }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        const Records::Call call(records);
        Processor::processBlock(audio, midi);
    }

    // This sits on the master, so a session always opens on the untouched mix, whatever was being
    // listened to when it was saved. The edges of the window are kept, one click away.
    void getStateInformation(juce::MemoryBlock& block) override {
        const auto root = snapshot();
        untouched(*root);
        records.write(*root->createNewChildElement("References"));
        copyXmlToBinary(*root, block);
    }
    void setStateInformation(const void* bytes, int size) override {
        if (bytes == nullptr || size <= 0 || size >= 4 * 1024 * 1024) return;
        if (const auto root = getXmlFromBinary(bytes, size)) {
            untouched(*root);
            restore(*root, false);
        }
    }

protected:
    // Also written into personal presets. Those keep Window and Image, because a way of listening
    // is what they are for, but never start by playing the reference, and never name a record.
    void writeExtra(juce::XmlElement& root) const override {
        auto* page = root.createNewChildElement("GuidedEars");
        page->setAttribute("open", drawerOpen.load() ? 1 : 0);
        page->setAttribute("lesson", lesson.load());
        root.getChildByName("Controls")->setAttribute(specs[Spyglass::listen].id, 0.);
    }
    bool readExtra(const juce::XmlElement& root) override {
        if (const auto* page = root.getChildByName("GuidedEars")) {
            drawerOpen.store(page->getIntAttribute("open") != 0);
            lesson.store(std::clamp(page->getIntAttribute("lesson", -1), -1, lessonCount - 1));
        }
        if (const auto* shelf = root.getChildByName("References")) records.read(*shelf);
        stale.store(true);
        return true;
    }

private:
    void untouched(juce::XmlElement& root) const {
        if (auto* controls = root.getChildByName("Controls"))
            for (const auto i : bending) if (controls->hasAttribute(specs[i].id)) controls->setAttribute(specs[i].id, 0.);
    }
};
}
