#pragma once

#include "PluginProcessor.h"
#include "SkeinLookAndFeel.h"
#include "SympatheticViewport.h"
#include <array>
#include <memory>

// Playable strip from D3 to A4. Reversed colours, like a harpsichord: dark naturals, ivory accidentals.
// A verdigris stud marks every key whose exact pitch is currently strung on the harp.
class KeyStrip final : public juce::Component {
public:
    explicit KeyStrip(SkeinAudioProcessor&);
    ~KeyStrip() override;

    void tick();

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void visibilityChanged() override;

private:
    static constexpr int firstNote = 50; // D3
    static constexpr int lastNote = 69;  // A4
    static constexpr int numKeys = lastNote - firstNote + 1;

    struct Key {
        juce::Rectangle<float> bounds;
        float glow = 0.0f;
        bool isAccidental = false;
        bool isStrung = false;
    };

    int keyAt(juce::Point<float>) const noexcept;
    float velocityAt(int key, juce::Point<float>) const noexcept;
    void holdKey(int key, float velocity);
    void setHovered(int key);
    void paintNatural(juce::Graphics&, int index) const;
    void paintAccidental(juce::Graphics&, int index) const;

    SkeinAudioProcessor& processor;
    std::array<Key, static_cast<size_t>(numKeys)> keys {};
    int heldKey = -1;
    int hoveredKey = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyStrip)
};

class SkeinAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        private juce::Timer {
public:
    explicit SkeinAudioProcessorEditor(SkeinAudioProcessor&);
    ~SkeinAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void stepAnimationFrame() { timerCallback(); }

private:
    void timerCallback() override;

    void configureHeader();

    SkeinAudioProcessor& skeinProcessor;
    SkeinLookAndFeel lookAndFeel; // declared before the components that use it

    PresetBar presetBar;
    juce::TextButton auditionButton { "AUDITION" };
    juce::TextButton droneButton { "DRONE" };
    PeakMeter meter;

    SympatheticViewport viewport;

    ParameterKnob bow, strike, pluck, position, attack;
    ParameterKnob material, brightness, decay, body;
    ParameterKnob sympathy, age, space, output;
    HarpSelectors harpSelectors;
    KeyStrip keyStrip;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> droneAttachment;
    juce::TooltipWindow tooltips { this };

    int frameCount = 0;

    juce::Rectangle<int> wordmarkArea, exciterBay, materialBay, sympathyBay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkeinAudioProcessorEditor)
};
