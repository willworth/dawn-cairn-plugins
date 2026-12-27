#pragma once

#include "ResonatorProcessor.h"
#include "SkeinLookAndFeel.h"
#include "SympatheticViewport.h"
#include <memory>

// Takes a fresh halo while one is frozen. It only wakes when there is something held to replace.
class CatchButton final : public juce::TextButton {
public:
    CatchButton();

    void setReady(bool);
    void flash();
    void tick(); // fades the flash, at 60 Hz

    void paintButton(juce::Graphics&, bool isHighlighted, bool isDown) override;

private:
    float glow = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CatchButton)
};

// Skein's twin for live input: the same harp and bench, fed by whatever the track is playing.
class SkeinResonatorEditor final : public juce::AudioProcessorEditor,
                                   private juce::Timer {
public:
    explicit SkeinResonatorEditor(SkeinResonatorProcessor&);
    ~SkeinResonatorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void stepAnimationFrame() { timerCallback(); }

private:
    void timerCallback() override;

    SkeinResonatorProcessor& resonatorProcessor;
    SkeinLookAndFeel lookAndFeel; // declared before the components that use it

    PresetBar presetBar;
    juce::TextButton freezeButton { "FREEZE" };
    CatchButton catchButton;
    PeakMeter inputMeter { "Input level" }, outputMeter { "Output level" };

    SympatheticViewport viewport;

    ParameterKnob sensitivity, body, brightness, decay;
    ParameterKnob material;
    ParameterKnob sympathy, age, space, mix, output;
    HarpSelectors harpSelectors;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAttachment;
    juce::TooltipWindow tooltips { this };

    int frameCount = 0;

    juce::Rectangle<int> wordmarkArea, subtitleArea, inputCaptionArea, outputCaptionArea;
    juce::Rectangle<int> inputBay, materialBay, sympathyBay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkeinResonatorEditor)
};
