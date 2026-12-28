#pragma once

#include "SpoolLookAndFeel.h"
#include "PluginProcessor.h"
#include "TapeDeck.h"
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace spool::ui {

// ---------------------------------------------------------------------------
// ParameterKnob: a captioned rotary control with an editable readout, bound to one parameter
// ---------------------------------------------------------------------------
class ParameterKnob final : public juce::Component {
public:
    ParameterKnob(juce::AudioProcessorValueTreeState&, const char* parameterID, const juce::String& captionText,
                  ValueFormat, juce::Colour accent, const juce::String& tooltip);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    juce::String caption;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterKnob)
};

// ---------------------------------------------------------------------------
// PeakMeter: a stereo level with a slow fall and a brief peak hold
// ---------------------------------------------------------------------------
class PeakMeter final : public juce::Component {
public:
    PeakMeter();

    void tick(float left, float right);
    void paint(juce::Graphics&) override;

private:
    struct Channel {
        float level = 0.0f, held = 0.0f;
        int holdFrames = 0;
    };

    static float proportionFor(float gain) noexcept;
    static bool advance(Channel&, float input) noexcept;

    std::array<Channel, 2> channels {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PeakMeter)
};

// ---------------------------------------------------------------------------
// Presets: the tape, its condition and the four lengths. The transport isn't part of them.
// ---------------------------------------------------------------------------
struct PresetValue {
    juce::String parameterID;
    float value = 0.0f; // in the parameter's own units
};

struct PresetEntry {
    juce::String name, category, note;
    std::vector<PresetValue> values;
};

// The player's own presets: one small XML file each, in ~/Library/Audio/Presets/Will Worth/Spool.
class UserPresetFolder {
public:
    struct Preset {
        PresetEntry entry;
        juce::File file;
    };

    UserPresetFolder();

    const std::vector<Preset>& getPresets() const noexcept { return presets; }
    const juce::File& getFolder() const noexcept { return folder; }

    int indexOf(const juce::String& name) const;
    juce::File fileFor(const juce::String& name) const;
    bool save(const PresetEntry&);
    bool remove(const juce::String& name); // recoverable: the file goes to the Trash

    // Letters that a file name can't hold are dropped, and a leading dot would hide the file.
    static juce::String cleanName(const juce::String& typed);

private:
    void rescan();
    static Preset read(const juce::File&);

    juce::File folder;
    std::vector<Preset> presets;
};

// Arrows, menu and note, with user presets kept inside the same menu.
class PresetBar final : public juce::Component {
public:
    PresetBar(SpoolAudioProcessor&, juce::LookAndFeel&);

    // Hosts can change programs and automate parameters behind our back, so the editor calls this regularly.
    void refresh();

    // The arrows and menu stop here; the note beneath them may run the full width of the bar.
    void setSelectorWidth(int width);

    void resized() override;

private:
    struct Current {
        int id = 0;
        const PresetEntry* preset = nullptr;
        bool isUser = false;
        bool isEdited = false;
    };

    bool matches(const PresetEntry&) const;
    Current findCurrent() const;
    void rememberUserPreset(const juce::String& name);

    void rebuildMenu();
    void show();
    juce::String editedName(const juce::String& name) const;
    void menuChanged();
    void step(int direction);
    void load(int id);
    void loadUserPreset(const PresetEntry&);

    void askForName();
    void save(const juce::String& name);
    void askToDelete();
    void openDialog(const juce::String& title, const juce::String& message, const juce::String& confirmText,
                    const juce::String* initialText, std::function<void(const juce::String&)> action);

    SpoolAudioProcessor& spoolProcessor;
    juce::LookAndFeel& dialogLookAndFeel;
    std::vector<PresetEntry> factory;
    UserPresetFolder userPresets;

    juce::TextButton previousButton, nextButton;
    juce::ComboBox menu;
    juce::Label note;
    std::vector<int> order; // item ids, grouped as the menu shows them
    int shownId = 0;
    int selectorWidth = 300;
    std::unique_ptr<juce::AlertWindow> dialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBar)
};

} // namespace spool::ui

// ---------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------
class SpoolAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer {
public:
    explicit SpoolAudioProcessorEditor(SpoolAudioProcessor&);
    ~SpoolAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { claimKeyboardFocus(); }
    void parentHierarchyChanged() override { claimKeyboardFocus(); }
    bool keyPressed(const juce::KeyPress&) override;
    void stepAnimationFrame() { timerCallback(); }

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void configureTransport();
    void claimKeyboardFocus();
    void toggleRecord();

    SpoolAudioProcessor& spoolProcessor;
    const bool isStandalone; // only our own app may answer to the space bar; in a host it belongs to the host
    SpoolLookAndFeel lookAndFeel; // declared before the components that use it

    spool::ui::PresetBar presetBar;
    juce::TextButton recordButton { "RECORD" }, holdButton { "HOLD" }, clearButton { "CLEAR" };
    spool::ui::PeakMeter peakMeter;

    TapeDeck deck;

    spool::ui::ParameterKnob feedback, wear, flutter, dropouts, bleed;
    spool::ui::ParameterKnob room, mix, output;

    std::unique_ptr<ButtonAttachment> recordAttachment, holdAttachment;
    juce::TooltipWindow tooltips { this };

    float clearFlash = 0.0f;
    int frameCount = 0;
    bool isSpaceHeld = false;

    juce::Rectangle<int> wordmarkArea, taglineArea, tapeBay, outBay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpoolAudioProcessorEditor)
};
