#pragma once

#include "Bandglass.h"
#include "Processor.h"
#include <optional>

namespace bandglass {
class Plugin final : public dawn::Processor<Bandglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;

    // Where the reader left the Guided Ears notebook. It belongs to the session, not the sound.
    static constexpr int lessonCount = 11;
    std::atomic<bool> drawerOpen {false};
    std::atomic<int> lesson {-1}; // -1 is the list of lessons
    std::atomic<int> selected {Bandglass::bellMid};

    // The score of the blind round, at the level it is on. A level is passed by three right in a row.
    static constexpr int levels = 4;
    std::atomic<int> level {0}, right {0}, asked {0}, streak {0};
    std::atomic<uint32_t> seed {0}; // zero takes the clock; anything else repeats the same questions

    // The knobs as they were before a lesson moved them. Only the panel touches this.
    // A restored session makes them stale, and may do so from another thread.
    std::optional<Bandglass::Settings> kept;
    std::atomic<bool> stale {false};

    // A blind round takes over these four switches. They go back when it ends, and a session
    // saved in the middle of a round holds what they were, never the round's own settings.
    static constexpr std::array<size_t, 4> lent {Bandglass::listen, Bandglass::solo, Bandglass::match, Bandglass::source};
    void lend() {
        for (size_t i = 0; i < lent.size(); ++i) loan[i].store(value(lent[i]));
        onLoan.store(true);
    }
    void giveBack() {
        if (!onLoan.exchange(false)) return;
        for (size_t i = 0; i < lent.size(); ++i) set(lent[i], loan[i].load(), true);
    }

    // A preset opens with the band it is about already in hand.
    void recall(int index, bool gesture) override {
        Processor::recall(index, gesture);
        const auto now = settings();
        int band = Bandglass::bellMid;
        float most = .005f; // a host may round 0 dB to a hair away from it
        for (int i = 0; i < static_cast<int>(Bandglass::bands); ++i) {
            const auto shape = Bandglass::shape(now, static_cast<Bandglass::Band>(i));
            const bool cut = i == Bandglass::cutLow || i == Bandglass::cutHigh;
            const float weight = !shape.active ? 0.f : cut ? .01f : std::abs(shape.gainDb);
            if (weight > most) { most = weight; band = i; }
        }
        selected.store(band);
    }

protected:
    void writeExtra(juce::XmlElement& root) const override {
        auto* page = root.createNewChildElement("GuidedEars");
        page->setAttribute("open", drawerOpen.load() ? 1 : 0);
        page->setAttribute("lesson", lesson.load());
        auto* desk = root.createNewChildElement("Desk");
        desk->setAttribute("band", selected.load());
        desk->setAttribute("level", level.load());
        desk->setAttribute("right", right.load());
        desk->setAttribute("asked", asked.load());
        desk->setAttribute("streak", streak.load());
        auto* controls = root.getChildByName("Controls");
        if (onLoan.load())
            for (size_t i = 0; i < lent.size(); ++i)
                controls->setAttribute(specs[lent[i]].id, static_cast<double>(loan[i].load()));
        // A session opens with its windows closed. Neither of these may then be on with nothing to show it.
        for (const auto i : {Bandglass::solo, Bandglass::source}) controls->setAttribute(specs[i].id, 0.);
    }
    bool readExtra(const juce::XmlElement& root) override {
        // States without a bookmark are valid and leave the notebook as it is.
        if (const auto* page = root.getChildByName("GuidedEars")) {
            drawerOpen.store(page->getIntAttribute("open") != 0);
            lesson.store(std::clamp(page->getIntAttribute("lesson", -1), -1, lessonCount - 1));
        }
        if (const auto* desk = root.getChildByName("Desk")) {
            selected.store(std::clamp(desk->getIntAttribute("band", Bandglass::bellMid), 0, static_cast<int>(Bandglass::bands) - 1));
            level.store(std::clamp(desk->getIntAttribute("level"), 0, levels - 1));
            asked.store(std::clamp(desk->getIntAttribute("asked"), 0, 9999));
            right.store(std::clamp(desk->getIntAttribute("right"), 0, asked.load()));
            streak.store(std::clamp(desk->getIntAttribute("streak"), 0, right.load()));
        }
        onLoan.store(false); // the restored switches are the ones to keep
        stale.store(true);
        return true;
    }

private:
    std::array<std::atomic<float>, lent.size()> loan {};
    std::atomic<bool> onLoan {false};
};
}
