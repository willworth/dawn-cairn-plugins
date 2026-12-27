#pragma once

#include "FootboardLookAndFeel.h"
#include "GrooveGrid.h"
#include "PendulumStage.h"
#include "PluginProcessor.h"
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace footboard::ui {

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
// MeterSelector: a captioned menu for the time signature
// ---------------------------------------------------------------------------
class MeterSelector final : public juce::Component {
public:
    explicit MeterSelector(juce::AudioProcessorValueTreeState&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    juce::ComboBox menu;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MeterSelector)
};

// ---------------------------------------------------------------------------
// TempoReadout: drag up and down, scroll, or double-click and type. Follows the host when it keeps the clock.
// ---------------------------------------------------------------------------
class TempoReadout final : public juce::Component,
                           public juce::SettableTooltipClient {
public:
    explicit TempoReadout(juce::AudioProcessorValueTreeState&);

    void tick(bool isHostClock, float hostBpm);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    float shownTempo() const noexcept { return followsHost ? hostTempo : tempo; }
    float limited(float bpm) const;

    juce::RangedAudioParameter& parameter;
    juce::Label editor; // draws nothing until it is being typed into
    float tempo = 92.0f, hostTempo = 92.0f, dragStart = 92.0f, wheelTravel = 0.0f;
    bool followsHost = false, isDragging = false;
    juce::ParameterAttachment attachment; // last, because it calls back into the members above

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TempoReadout)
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
// Presets: the sound and the groove together. The transport isn't part of either.
// ---------------------------------------------------------------------------
struct PresetValue {
    juce::String parameterID;
    float value = 0.0f; // in the parameter's own units
};

struct PresetEntry {
    juce::String name, category, note;
    std::vector<PresetValue> values;
    PatternMatrix pattern {};
};

// The player's own presets: one small XML file each, in ~/Library/Audio/Presets/Will Worth/Footboard.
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
    PresetBar(FootboardAudioProcessor&, juce::LookAndFeel&);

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

    FootboardAudioProcessor& footboardProcessor;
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

} // namespace footboard::ui

// ---------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------
class FootboardAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer {
public:
    explicit FootboardAudioProcessorEditor(FootboardAudioProcessor&);
    ~FootboardAudioProcessorEditor() override;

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
    void togglePlaying();

    FootboardAudioProcessor& footboardProcessor;
    const bool isStandalone; // only our own app may answer to the space bar; in a host it belongs to the host
    FootboardLookAndFeel lookAndFeel; // declared before the components that use it

    footboard::ui::PresetBar presetBar;
    juce::TextButton playButton { "PLAY" }, tapButton { "TAP" }, syncButton { "SYNC" };
    footboard::ui::TempoReadout tempoReadout;
    footboard::ui::PeakMeter peakMeter;

    PendulumStage stage;
    GrooveGrid grid;

    footboard::ui::MeterSelector meterSelector;
    footboard::ui::ParameterKnob swing, pocket, humanize, density;
    footboard::ui::ParameterKnob tone, room, wear, output;

    std::unique_ptr<ButtonAttachment> playAttachment, syncAttachment;
    juce::TooltipWindow tooltips { this };

    float tapFlash = 0.0f;
    int frameCount = 0;
    bool isSpaceHeld = false;

    juce::Rectangle<int> wordmarkArea, taglineArea, feelBay, roomBay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FootboardAudioProcessorEditor)
};
