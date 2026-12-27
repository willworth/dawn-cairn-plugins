#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SkeinLookAndFeel.h"
#include "SkeinTelemetry.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

class SkeinAudioProcessor;

// Everything the Skein and Skein Resonator windows have in common lives here. Nothing in this file may
// depend on either processor, because each plugin is linked without the other's sources.

namespace skein::ui {

inline juce::String noteName(int midi) { return juce::MidiMessage::getMidiNoteName(midi, true, true, 4); }

// The LookAndFeel leaves tooltips in JUCE's own colours, so each editor asks for the desk's instead.
inline void applyTooltipColours(juce::LookAndFeel& lookAndFeel) {
    lookAndFeel.setColour(juce::TooltipWindow::backgroundColourId, palette::panel);
    lookAndFeel.setColour(juce::TooltipWindow::textColourId, palette::ink);
    lookAndFeel.setColour(juce::TooltipWindow::outlineColourId, palette::bronze);
}

// A titled panel for a group of knobs.
inline void paintBay(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title) {
    const auto frame = area.toFloat().reduced(0.5f);
    g.setColour(palette::panel);
    g.fillRoundedRectangle(frame, 6.0f);
    g.setColour(palette::hairline);
    g.drawRoundedRectangle(frame, 6.0f, 1.0f);

    const auto font = labelFont(10.0f, 0.20f);
    auto heading = area.reduced(14, 0).withTrimmedTop(7).withHeight(16).toFloat();
    g.setFont(font);
    g.setColour(palette::ink.withAlpha(0.88f));
    g.drawText(title, heading, juce::Justification::centredLeft, false);

    heading.removeFromLeft(juce::GlyphArrangement::getStringWidth(font, title) + 10.0f);
    g.setColour(palette::hairline);
    g.fillRect(heading.withSizeKeepingCentre(heading.getWidth(), 1.0f));
}

// ---------------------------------------------------------------------------
// Presets on disk
// ---------------------------------------------------------------------------
struct PresetValue {
    juce::String parameterID;
    float value = 0.0f; // in the parameter's own units
};

struct PresetEntry {
    juce::String name, category, note;
    std::vector<PresetValue> values;
};

// The player's own presets: one small XML file each, in the plugin's folder under ~/Library/Audio/Presets.
class UserPresetFolder {
public:
    struct Preset {
        PresetEntry entry;
        juce::File file;
    };

    explicit UserPresetFolder(const juce::String& pluginName)
        : plugin(pluginName),
          folder(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                     .getChildFile("Audio/Presets/Will Worth")
                     .getChildFile(pluginName)) {
        rescan();
    }

    const std::vector<Preset>& getPresets() const noexcept { return presets; }
    const juce::File& getFolder() const noexcept { return folder; }

    void rescan() {
        presets.clear();
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + extension))
            if (auto preset = read(file); ! preset.entry.values.empty())
                presets.push_back(std::move(preset));

        std::sort(presets.begin(), presets.end(), [](const Preset& a, const Preset& b) {
            return a.entry.name.compareNatural(b.entry.name) < 0;
        });
    }

    int indexOf(const juce::String& name) const {
        for (size_t i = 0; i < presets.size(); ++i)
            if (presets[i].entry.name.equalsIgnoreCase(name))
                return static_cast<int>(i);
        return -1;
    }

    juce::File fileFor(const juce::String& name) const {
        const auto index = indexOf(name);
        return index >= 0 ? presets[static_cast<size_t>(index)].file : folder.getChildFile(name + extension);
    }

    bool save(const juce::String& name, const std::vector<PresetValue>& values) {
        juce::XmlElement xml(rootTag);
        xml.setAttribute("plugin", plugin);
        xml.setAttribute("name", name);
        xml.setAttribute("version", formatVersion);
        for (const auto& value : values) {
            auto* element = xml.createNewChildElement("PARAM");
            element->setAttribute("id", value.parameterID);
            element->setAttribute("value", static_cast<double>(value.value));
        }

        // XmlElement writes to a temporary file first, so a failed save cannot damage the old preset.
        const bool isSaved = folder.createDirectory().wasOk() && xml.writeTo(fileFor(name));
        rescan();
        return isSaved;
    }

    // Kept recoverable: the file goes to the Trash.
    bool remove(const juce::String& name) {
        const bool isRemoved = fileFor(name).moveToTrash();
        rescan();
        return isRemoved;
    }

    // Letters that a file name can't hold are dropped, and a leading dot would hide the file.
    static juce::String cleanName(const juce::String& typed) {
        return juce::File::createLegalFileName(typed.trim()).trimCharactersAtStart(". ").substring(0, 60).trim();
    }

private:
    static constexpr const char* extension = ".skeinpreset";
    static constexpr const char* rootTag = "SKEINPRESET";
    static constexpr int formatVersion = 2; // 2: harp key, tuning and octave became separate settings

    // Version 1 had five tunings with the key built in. Give each its key and its place in the new list.
    static void upgradeHarpTuning(std::vector<PresetValue>& values) {
        struct Strung { skein::HarpTuning tuning; int key; };
        static constexpr std::array<Strung, 5> former {{
            { skein::HarpTuning::OpenChord, 2 },    // Open D
            { skein::HarpTuning::OpenChord, 7 },    // Open G
            { skein::HarpTuning::Fifths, 0 },
            { skein::HarpTuning::NaturalMinor, 2 }, // Dark Minor
            { skein::HarpTuning::Shadow, 2 }
        }};

        const auto found = std::find_if(values.begin(), values.end(), [](const PresetValue& value) {
            return value.parameterID == skein::ParamID::harpTuning;
        });
        if (found == values.end())
            return;

        const auto& strung = former[static_cast<size_t>(juce::jlimit(0, 4, juce::roundToInt(found->value)))];
        found->value = static_cast<float>(strung.tuning);
        values.push_back({ skein::ParamID::harpKey, static_cast<float>(strung.key) });
    }

    Preset read(const juce::File& file) const {
        Preset preset;
        const auto xml = juce::parseXML(file);
        // Skein and the Resonator share some parameter names, so a stray file from the other is ignored.
        if (xml == nullptr || ! xml->hasTagName(rootTag) || xml->getStringAttribute("plugin") != plugin)
            return preset;

        preset.file = file;
        preset.entry.name = xml->getStringAttribute("name", file.getFileNameWithoutExtension());
        if (preset.entry.name.isEmpty())
            preset.entry.name = file.getFileNameWithoutExtension();
        preset.entry.note = "Saved " + file.getLastModificationTime().formatted("%d %B %Y").trimCharactersAtStart("0") + ".";

        for (const auto* element : xml->getChildWithTagNameIterator("PARAM")) {
            const auto value = element->getDoubleAttribute("value", std::numeric_limits<double>::quiet_NaN());
            if (const auto id = element->getStringAttribute("id"); id.isNotEmpty() && std::isfinite(value))
                preset.entry.values.push_back({ id, static_cast<float>(value) });
        }
        if (xml->getIntAttribute("version", 1) < 2)
            upgradeHarpTuning(preset.entry.values);
        return preset;
    }

    juce::String plugin;
    juce::File folder;
    std::vector<Preset> presets;
};

} // namespace skein::ui

// ---------------------------------------------------------------------------
// ParameterKnob: a captioned rotary control with an editable readout, bound to one parameter
// ---------------------------------------------------------------------------
class ParameterKnob final : public juce::Component {
public:
    ParameterKnob(juce::AudioProcessorValueTreeState& state, const char* parameterID, const juce::String& captionText,
                  skein::ui::ValueFormat format, juce::Colour accent)
        : caption(captionText.toUpperCase()) {
        using namespace skein::ui;

        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
        // The text box copies these as it is created, so they have to be set before setTextBoxStyle.
        slider.setColour(juce::Slider::textBoxTextColourId, palette::ink);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 84, 16);
        slider.setMouseDragSensitivity(190);
        slider.setRepaintsOnMouseActivity(true);
        slider.setWantsKeyboardFocus(false);
        slider.setTitle(captionText);
        if (format == ValueFormat::material)
            slider.getProperties().set(property::materialDial, true);
        addAndMakeVisible(slider);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(state, parameterID, slider);

        if (const auto* parameter = state.getParameter(parameterID)) {
            const auto defaultValue = static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue()));
            slider.setDoubleClickReturnValue(true, defaultValue);
        }

        // The attachment installs the host's plain number formatting, so ours has to follow it.
        slider.textFromValueFunction = [format](double value) { return formatValue(format, value); };
        slider.valueFromTextFunction = [format](const juce::String& text) { return parseValue(format, text); };
        slider.updateText();
    }

    juce::Slider& getSlider() noexcept { return slider; }

    void paint(juce::Graphics& g) override {
        g.setFont(skein::ui::labelFont(9.5f));
        g.setColour(skein::ui::palette::stone);
        g.drawFittedText(caption, getLocalBounds().removeFromTop(13), juce::Justification::centred, 1, 0.80f);
    }

    void resized() override { slider.setBounds(getLocalBounds().withTrimmedTop(14)); }

private:
    juce::String caption;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterKnob)
};

// ---------------------------------------------------------------------------
// HarpSelectors: key, tuning and octave in one captioned row, the same in both windows
// ---------------------------------------------------------------------------
class HarpSelectors final : public juce::Component {
public:
    static constexpr int preferredHeight = 42;

    HarpSelectors(juce::AudioProcessorValueTreeState& state, const char* keyId, const char* tuningId,
                  const char* octaveId)
        : tuningValue(state.getRawParameterValue(tuningId)) {
        jassert(tuningValue != nullptr);

        const auto add = [&](CompactBox& box, const juce::StringArray& names, const juce::String& title,
                             const char* parameterID, std::unique_ptr<BoxAttachment>& attachment) {
            box.addItemList(names, 1); // the attachment needs the items in place first
            box.setTitle(title);
            box.setWantsKeyboardFocus(false);
            addAndMakeVisible(box);
            attachment = std::make_unique<BoxAttachment>(state, parameterID, box);
        };
        add(keyBox, skein::getKeyNames(), "Harp key", keyId, keyAttachment);
        add(tuningBox, skein::getHarpTuningNames(), "Harp tuning", tuningId, tuningAttachment);
        add(octaveBox, skein::getOctaveNames(), "Harp octave", octaveId, octaveAttachment);

        tick();
    }

    // Shadow takes its root from the playing, so there is no key to choose.
    bool isShadow() const noexcept {
        return juce::roundToInt(tuningValue->load(std::memory_order_relaxed)) == static_cast<int>(skein::HarpTuning::Shadow);
    }

    // Called by the editor at 60 Hz, so automation and presets dim the key as reliably as the menu does.
    void tick() {
        const bool hasKey = ! isShadow();
        if (hasKey == keyBox.isEnabled())
            return;
        keyBox.setEnabled(hasKey);
        keyBox.setAlpha(hasKey ? 1.0f : 0.6f);
        keyBox.setTooltip(hasKey ? juce::String() : juce::String("Shadow takes its root from the notes you play"));
        repaint();
    }

    void paint(juce::Graphics& g) override {
        using namespace skein::ui;
        g.setFont(labelFont(9.5f));
        const auto caption = [&g, this](const juce::String& text, const juce::Component& box, float alpha) {
            g.setColour(palette::stone.withMultipliedAlpha(alpha));
            g.drawText(text, box.getBounds().withY(0).withHeight(getHeight() - boxHeight - 2).withTrimmedLeft(1),
                       juce::Justification::centredLeft, false);
        };
        caption("KEY", keyBox, keyBox.isEnabled() ? 1.0f : 0.5f);
        caption("TUNING", tuningBox, 1.0f);
        caption("OCT", octaveBox, 1.0f);
    }

    void resized() override {
        const bool isRoomy = getWidth() >= 250;
        const auto gap = isRoomy ? 7 : 5;
        auto row = getLocalBounds().removeFromBottom(boxHeight);
        keyBox.setBounds(row.removeFromLeft(isRoomy ? 56 : 50));
        row.removeFromLeft(gap);
        octaveBox.setBounds(row.removeFromRight(isRoomy ? 52 : 48));
        row.removeFromRight(gap);
        tuningBox.setBounds(row);
    }

private:
    using BoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    static constexpr int boxHeight = 26;

    // The preset menu's generous margins would leave a two-letter key no room, so these sit closer to the edges.
    struct CompactBox final : public juce::ComboBox {
        void resized() override {
            ComboBox::resized();
            for (auto* child : getChildren()) {
                if (auto* text = dynamic_cast<juce::Label*>(child)) {
                    text->setBorderSize(juce::BorderSize<int>(0));
                    text->setBounds(8, 1, juce::jmax(0, getWidth() - 27), juce::jmax(0, getHeight() - 2));
                    text->setFont(skein::ui::readoutFont(12.5f));
                    text->setMinimumHorizontalScale(0.85f);
                }
            }
        }
    };

    std::atomic<float>* tuningValue;
    CompactBox keyBox, tuningBox, octaveBox;
    std::unique_ptr<BoxAttachment> keyAttachment, tuningAttachment, octaveAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HarpSelectors)
};

// ---------------------------------------------------------------------------
// PeakMeter: a stereo level with a slow fall and a brief peak hold
// ---------------------------------------------------------------------------
class PeakMeter final : public juce::Component {
public:
    explicit PeakMeter(const juce::String& title = "Output level") {
        setInterceptsMouseClicks(false, false);
        setTitle(title);
    }

    void tick(float left, float right) {
        const auto leftMoved = advance(channels[0], left);
        const auto rightMoved = advance(channels[1], right);
        if (leftMoved || rightMoved)
            repaint();
    }

    void paint(juce::Graphics& g) override {
        using namespace skein::ui;
        const auto unity = proportionFor(1.0f);
        auto area = getLocalBounds().toFloat().withSizeKeepingCentre(static_cast<float>(getWidth()), 13.0f);

        for (const auto& channel : channels) {
            const auto slot = area.removeFromTop(5.0f);
            area.removeFromTop(3.0f);

            g.setColour(palette::well);
            g.fillRoundedRectangle(slot, 1.5f);

            if (channel.level > 0.004f) {
                g.setGradientFill({ palette::amber.withAlpha(0.55f), slot.getX(), 0.0f,
                                    palette::cream, slot.getX() + slot.getWidth() * unity, 0.0f, false });
                g.fillRoundedRectangle(slot.withWidth(slot.getWidth() * channel.level).reduced(0.0f, 1.0f), 1.0f);
            }

            if (channel.held > 0.02f) {
                g.setColour(channel.held > unity ? palette::ink : palette::amber);
                g.fillRect(slot.getX() + (slot.getWidth() - 1.5f) * channel.held, slot.getY(), 1.5f, slot.getHeight());
            }
        }

        // A single tick at 0 dBFS; anything past it is over.
        g.setColour(palette::bronze);
        g.fillRect(static_cast<float>(getWidth()) * unity, static_cast<float>(getHeight()) * 0.5f - 9.0f, 1.0f, 18.0f);
    }

private:
    struct Channel {
        float level = 0.0f, held = 0.0f;
        int holdFrames = 0;
    };

    static float proportionFor(float gain) noexcept {
        constexpr float floorDb = -48.0f, ceilingDb = 3.0f;
        const auto db = juce::Decibels::gainToDecibels(gain, floorDb);
        return juce::jlimit(0.0f, 1.0f, (db - floorDb) / (ceilingDb - floorDb));
    }

    static bool advance(Channel& channel, float input) noexcept {
        const auto target = proportionFor(std::isfinite(input) ? std::abs(input) : 0.0f);
        const auto previousLevel = channel.level;
        const auto previousHeld = channel.held;

        channel.level = target > channel.level ? target : juce::jmax(target, channel.level - 0.011f);

        if (channel.level >= channel.held) {
            channel.held = channel.level;
            channel.holdFrames = 50;
        } else if (channel.holdFrames > 0) {
            --channel.holdFrames;
        } else {
            channel.held = juce::jmax(channel.level, channel.held - 0.007f);
        }

        return std::abs(channel.level - previousLevel) > 0.0005f || std::abs(channel.held - previousHeld) > 0.0005f;
    }

    std::array<Channel, 2> channels {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PeakMeter)
};

// ---------------------------------------------------------------------------
// PresetBar: arrows, menu and note, with user presets kept inside the same menu
// ---------------------------------------------------------------------------
class PresetBar final : public juce::Component {
public:
    struct Source {
        juce::AudioProcessorValueTreeState& state;
        juce::String pluginName;                    // names the user preset folder
        std::vector<skein::ui::PresetEntry> factory;
        std::function<int()> getFactoryIndex;
        std::function<void(int)> applyFactory;
    };

    PresetBar(Source sourceToUse, juce::LookAndFeel& lookAndFeelToUse)
        : source(std::move(sourceToUse)), lookAndFeel(lookAndFeelToUse), userPresets(source.pluginName) {
        using namespace skein::ui;

        lookAndFeel.setColour(juce::AlertWindow::backgroundColourId, palette::panel);
        lookAndFeel.setColour(juce::AlertWindow::textColourId, palette::ink);
        lookAndFeel.setColour(juce::AlertWindow::outlineColourId, palette::bronze);
        lookAndFeel.setColour(juce::TextEditor::backgroundColourId, palette::well);
        lookAndFeel.setColour(juce::TextEditor::textColourId, palette::ink);
        lookAndFeel.setColour(juce::TextEditor::highlightColourId, palette::amber.withAlpha(0.35f));

        const auto addArrow = [this](juce::TextButton& button, int direction, const juce::String& title) {
            button.getProperties().set(property::chevron, direction);
            button.setTitle(title);
            button.onClick = [this, direction] { step(direction); };
            // Leave the computer keyboard to the host, for musical typing and transport.
            button.setWantsKeyboardFocus(false);
            button.setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(button);
        };
        addArrow(previousButton, -1, "Previous preset");
        addArrow(nextButton, 1, "Next preset");

        menu.setTitle("Preset");
        menu.setWantsKeyboardFocus(false);
        menu.onChange = [this] { menuChanged(); };
        addAndMakeVisible(menu);

        note.setFont(noteFont(13.0f));
        note.setColour(juce::Label::textColourId, palette::stone);
        note.setBorderSize(juce::BorderSize<int>(0));
        note.setJustificationType(juce::Justification::centredLeft);
        note.setMinimumHorizontalScale(0.85f);
        note.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(note);

        rebuildMenu();
    }

    // Hosts can change programs and automate parameters behind our back, so the editor calls this regularly.
    void refresh() {
        // A pick from the menu reaches us a moment after the box changes. Don't overwrite it before then.
        if (menu.getSelectedId() == shownId)
            show();
    }

    void resized() override {
        auto area = getLocalBounds();
        auto selector = area.removeFromTop(27);
        previousButton.setBounds(selector.removeFromLeft(27));
        selector.removeFromLeft(3);
        menu.setBounds(selector.removeFromLeft(juce::jmin(240, selector.getWidth() - 30)));
        selector.removeFromLeft(3);
        nextButton.setBounds(selector.removeFromLeft(27));
        area.removeFromTop(3);
        note.setBounds(area.withTrimmedLeft(3));
    }

private:
    static constexpr int firstFactoryId = 1;
    static constexpr int firstUserId = 10001;
    static constexpr int saveId = 90001;
    static constexpr int deleteId = 90002;

    // Kept in the plugin state, so a session reopens showing the user preset it was saved with. The factory
    // index it was loaded over tells us when the host has since moved on to another program.
    inline static const juce::Identifier userPresetKey { "userPreset" };
    inline static const juce::Identifier userPresetBaseKey { "userPresetBase" };

    struct Current {
        int id = 0;
        const skein::ui::PresetEntry* preset = nullptr;
        bool isUser = false;
        bool isEdited = false;
    };

    // --- What is loaded -------------------------------------------------------
    bool matches(const skein::ui::PresetEntry& preset) const {
        return std::all_of(preset.values.begin(), preset.values.end(), [this](const auto& expected) {
            const auto* parameter = source.state.getParameter(expected.parameterID);
            return parameter == nullptr
                || std::abs(parameter->getValue() - parameter->convertTo0to1(expected.value)) < 0.004f;
        });
    }

    Current findCurrent() const {
        const auto factoryIndex = source.getFactoryIndex();
        const auto* factory = juce::isPositiveAndBelow(factoryIndex, static_cast<int>(source.factory.size()))
                                  ? &source.factory[static_cast<size_t>(factoryIndex)] : nullptr;
        const bool isFactory = factory != nullptr && matches(*factory);

        const auto& state = source.state.state;
        const auto userIndex = userPresets.indexOf(state.getProperty(userPresetKey).toString());
        if (userIndex >= 0 && static_cast<int>(state.getProperty(userPresetBaseKey, -1)) == factoryIndex) {
            const auto& preset = userPresets.getPresets()[static_cast<size_t>(userIndex)].entry;
            const bool isUser = matches(preset);
            if (isUser || ! isFactory)
                return { firstUserId + userIndex, &preset, true, ! isUser };
        }

        if (factory == nullptr)
            return {};
        return { firstFactoryId + factoryIndex, factory, false, ! isFactory };
    }

    void rememberUserPreset(const juce::String& name) {
        auto& state = source.state.state;
        if (name.isEmpty()) {
            state.removeProperty(userPresetKey, nullptr);
            state.removeProperty(userPresetBaseKey, nullptr);
        } else {
            state.setProperty(userPresetKey, name, nullptr);
            state.setProperty(userPresetBaseKey, source.getFactoryIndex(), nullptr);
        }
    }

    // --- Menu -------------------------------------------------------------------
    void rebuildMenu() {
        menu.clear(juce::dontSendNotification);
        order.clear();

        const auto addPreset = [this](const juce::String& name, int id) {
            menu.addItem(name, id);
            order.push_back(id);
        };

        juce::StringArray categories;
        for (const auto& preset : source.factory)
            categories.addIfNotAlreadyThere(preset.category);

        for (const auto& category : categories) {
            menu.addSectionHeading(category);
            for (size_t i = 0; i < source.factory.size(); ++i)
                if (source.factory[i].category == category)
                    addPreset(source.factory[i].name, firstFactoryId + static_cast<int>(i));
        }

        const auto& saved = userPresets.getPresets();
        if (! saved.empty()) {
            menu.addSectionHeading("User");
            for (size_t i = 0; i < saved.size(); ++i)
                addPreset(saved[i].entry.name, firstUserId + static_cast<int>(i));
        }

        menu.addSeparator();
        menu.addItem(juce::String::fromUTF8("Save current as user preset\xe2\x80\xa6"), saveId);
        if (findCurrent().isUser)
            menu.addItem("Delete current user preset", deleteId);

        shownId = 0;
        show();
    }

    void show() {
        const auto current = findCurrent();
        if (current.preset == nullptr)
            return;

        // "Delete" is only offered while a user preset is loaded.
        if (current.isUser != (menu.indexOfItemId(deleteId) >= 0)) {
            rebuildMenu();
            return;
        }

        // An edited preset is shown unselected, which lets choosing it again restore the original.
        const auto id = current.isEdited ? 0 : current.id;
        menu.setTextWhenNothingSelected(current.preset->name + "  (edited)");
        menu.setSelectedId(id, juce::dontSendNotification);
        note.setText(current.preset->note, juce::dontSendNotification);
        shownId = id;
    }

    void menuChanged() {
        const auto id = menu.getSelectedId();
        if (id == saveId || id == deleteId) {
            show(); // the box goes back to naming the preset before any dialog opens
            if (id == saveId)
                askForName();
            else
                askToDelete();
        } else if (id > 0) {
            load(id);
        }
    }

    // The arrows follow the menu's grouping, so the next preset is always the one listed below.
    void step(int direction) {
        if (order.empty())
            return;
        const auto count = static_cast<int>(order.size());
        const auto found = std::find(order.begin(), order.end(), findCurrent().id);
        const auto current = found == order.end() ? 0 : static_cast<int>(std::distance(order.begin(), found));
        load(order[static_cast<size_t>((current + direction + count) % count)]);
    }

    void load(int id) {
        const auto userIndex = id - firstUserId;
        const auto& saved = userPresets.getPresets();

        if (juce::isPositiveAndBelow(userIndex, static_cast<int>(saved.size()))) {
            const auto& preset = saved[static_cast<size_t>(userIndex)].entry;
            forEachParameter([&preset](juce::RangedAudioParameter& parameter) {
                // Anything the file doesn't mention falls back to its default, so a preset always sounds the same.
                const auto found = std::find_if(preset.values.begin(), preset.values.end(), [&parameter](const auto& candidate) {
                    return candidate.parameterID == parameter.getParameterID();
                });
                parameter.setValueNotifyingHost(found != preset.values.end() ? parameter.convertTo0to1(found->value)
                                                                             : parameter.getDefaultValue());
            });
            rememberUserPreset(preset.name);
        } else {
            rememberUserPreset({});
            source.applyFactory(id - firstFactoryId);
        }
        show();
    }

    template <typename Callback>
    void forEachParameter(Callback&& callback) const {
        for (auto* parameter : source.state.processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
                callback(*ranged);
    }

    // --- Saving and deleting ------------------------------------------------------
    void askForName() {
        const auto current = findCurrent();
        const auto suggestion = current.preset == nullptr ? juce::String()
                              : current.isUser            ? current.preset->name
                                                          : current.preset->name + " variation";

        openDialog("Save user preset", "Give this sound a name.", "Save", &suggestion, [this](const juce::String& typed) {
            const auto name = skein::ui::UserPresetFolder::cleanName(typed);
            if (name.isEmpty()) {
                openDialog("Not saved", "A preset needs a name.", "OK", nullptr, nullptr);
                return;
            }

            const auto loaded = findCurrent();
            const bool isSamePreset = loaded.isUser && loaded.preset->name.equalsIgnoreCase(name);
            if (! isSamePreset && userPresets.fileFor(name).exists())
                openDialog("Replace " + name + "?", "You already have a preset with that name.", "Replace", nullptr,
                           [this, name](const juce::String&) { save(name); });
            else
                save(name);
        });
    }

    void save(const juce::String& name) {
        std::vector<skein::ui::PresetValue> values;
        forEachParameter([&values](juce::RangedAudioParameter& parameter) {
            values.push_back({ parameter.getParameterID(), parameter.convertFrom0to1(parameter.getValue()) });
        });

        const bool isSaved = userPresets.save(name, values);
        if (isSaved)
            rememberUserPreset(name);
        rebuildMenu();
        if (! isSaved)
            openDialog("Not saved", "Could not write to " + userPresets.getFolder().getFullPathName(), "OK", nullptr, nullptr);
    }

    void askToDelete() {
        const auto current = findCurrent();
        if (! current.isUser)
            return;

        const auto name = current.preset->name;
        openDialog("Delete " + name + "?", "The file goes to the Trash. The sound stays loaded.", "Delete", nullptr,
                   [this, name](const juce::String&) {
                       const bool isRemoved = userPresets.remove(name);
                       if (isRemoved)
                           rememberUserPreset({});
                       rebuildMenu();
                       if (! isRemoved)
                           openDialog("Not deleted", "Could not move the preset to the Trash.", "OK", nullptr, nullptr);
                   });
    }

    // One dialog at a time, owned here so that it closes with the window. Without an action it only informs.
    void openDialog(const juce::String& title, const juce::String& message, const juce::String& confirmText,
                    const juce::String* initialText, std::function<void(const juce::String&)> action) {
        if (dialog != nullptr)
            return;

        dialog = std::make_unique<juce::AlertWindow>(title, message, juce::MessageBoxIconType::NoIcon, this);
        dialog->setLookAndFeel(&lookAndFeel);
        if (initialText != nullptr)
            dialog->addTextEditor("name", *initialText);
        dialog->addButton(confirmText, 1, juce::KeyPress(juce::KeyPress::returnKey));
        if (action)
            dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

        dialog->enterModalState(true, juce::ModalCallbackFunction::create(
            [safeThis = juce::Component::SafePointer<PresetBar>(this), confirmed = std::move(action)](int result) {
                if (safeThis == nullptr)
                    return;
                const auto text = safeThis->dialog->getTextEditorContents("name");
                safeThis->dialog.reset(); // cleared first, because the action may open another
                if (result == 1 && confirmed)
                    confirmed(text);
            }), false);
    }

    // --- State ----------------------------------------------------------------------
    Source source;
    juce::LookAndFeel& lookAndFeel;
    skein::ui::UserPresetFolder userPresets;

    juce::TextButton previousButton, nextButton;
    juce::ComboBox menu;
    juce::Label note;
    std::vector<int> order; // item ids, grouped as the menu shows them
    int shownId = 0;
    std::unique_ptr<juce::AlertWindow> dialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBar)
};

// ---------------------------------------------------------------------------
// SympatheticViewport
// ---------------------------------------------------------------------------
// The instrument's window: twelve sympathetic strings over a soundboard whose surface follows the
// Material control. Everything that moves here is driven by telemetry, so a still string is a silent one.
class SympatheticViewport final : public juce::Component {
public:
    SympatheticViewport(juce::AudioProcessorValueTreeState& apvts, const skein::SkeinTelemetry& telemetryToUse,
                        std::function<void(int, float)> onStrum, const char* materialId, const char* sympathyId,
                        const char* ageId, bool isEffectMode = false)
        : telemetry(telemetryToUse),
          strumString(std::move(onStrum)),
          materialValue(apvts.getRawParameterValue(materialId)),
          sympathyValue(apvts.getRawParameterValue(sympathyId)),
          ageValue(apvts.getRawParameterValue(ageId)),
          isEffect(isEffectMode) {
        jassert(materialValue != nullptr && sympathyValue != nullptr && ageValue != nullptr);
        setOpaque(true);
        setTitle("Sympathetic harp");
        setDescription("Twelve sympathetic strings. Drag across them to strum.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);

        material = materialValue->load();
        sympathy = sympathyValue->load();
        age = ageValue->load();
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
    }

    // The instrument's own window. Defined in PluginEditor.cpp, so only Skein needs its processor.
    explicit SympatheticViewport(SkeinAudioProcessor&);

    // Effect mode only: the pitch the Shadow harp is following. The other tunings don't follow, and show nothing.
    // A note has to be heard clearly to appear, then may waver a little before it goes, so it never flickers.
    void setTrackedPitch(bool isFollowing, int midi, float confidence) {
        const auto needed = trackedPitch > 0 ? 0.30f : 0.50f;
        const bool isHeard = std::isfinite(confidence) && confidence >= needed && midi > 0 && midi < 128;
        const auto next = ! isFollowing ? pitchHidden : (isHeard ? midi : pitchListening);
        if (next != trackedPitch) {
            trackedPitch = next;
            repaint(strip.getSmallestIntegerContainer());
        }
    }

    // Called by the editor at 60 Hz.
    void tick() {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto dt = static_cast<float>(juce::jlimit(0.0, 0.05, (now - lastTickMs) * 0.001));
        lastTickMs = now;

        bool changed = glide(material, materialValue->load(), 0.16f);
        changed |= glide(sympathy, sympathyValue->load(), 0.16f);
        changed |= glide(age, ageValue->load(), 0.16f);
        changed |= updateStrings(dt);
        changed |= updateScope();
        changed |= updateStatus();

        if (changed)
            repaint();
    }

    void paint(juce::Graphics& g) override {
        using namespace skein::ui;
        g.fillAll(palette::chassis);

        ensureSurfaces(g.getInternalContext().getPhysicalPixelScaleFactor());

        {
            const juce::Graphics::ScopedSaveState state(g);
            juce::Path windowShape;
            windowShape.addRoundedRectangle(window, windowCorner);
            g.reduceClipRegion(windowShape);

            drawSoundboard(g);
            drawScopeRibbon(g);
            drawBridges(g);
            for (int i = 0; i < numStrings; ++i)
                drawString(g, i);
            drawRecess(g);
            drawStatusStrip(g);
        }

        g.setColour(palette::hairline);
        g.drawRoundedRectangle(window, windowCorner, 1.0f);
    }

    void resized() override {
        window = getLocalBounds().toFloat().reduced(0.5f);
        strip = window;
        strip = strip.removeFromBottom(26.0f);
        field = window.withTrimmedBottom(26.0f);

        const auto topPad = juce::jmin(20.0f, field.getHeight() * 0.09f);
        spacing = (field.getHeight() - topPad * 2.0f) / static_cast<float>(numStrings - 1);
        firstStringY = field.getY() + topPad;
        nutX = field.getX() + 58.0f;
        longestX = field.getRight() - 24.0f;
        shortestX = longestX - field.getWidth() * 0.09f;

        surfaceScale = 0.0f; // redraw the surfaces at the new size
    }

    // --- Strumming ----------------------------------------------------------
    void mouseMove(const juce::MouseEvent& e) override { setHovered(stringNear(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }

    void mouseDown(const juce::MouseEvent& e) override {
        struckThisStroke.reset();
        strokeDirection = 0;
        previousY = turningY = e.position.y;
        previousMs = juce::Time::getMillisecondCounterHiRes();
        isStrumming = field.contains(e.position);

        if (isStrumming)
            if (const auto index = stringNear(e.position); index >= 0)
                strike(index, 0.72f);
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (! isStrumming)
            return;

        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto y = e.position.y;
        const auto speed = std::abs(y - previousY) / static_cast<float>(juce::jmax(1.0, now - previousMs));
        const auto velocity = juce::jlimit(0.35f, 1.0f, 0.42f + speed * 0.30f);

        updateStrokeDirection(y);

        // Walk the strings in the order the hand crosses them.
        const bool isDownwards = y >= previousY;
        for (int step = 0; step < numStrings; ++step) {
            const auto index = isDownwards ? step : numStrings - 1 - step;
            const auto stringY = yForString(index);
            const bool isCrossed = isDownwards ? (stringY > previousY && stringY <= y)
                                               : (stringY < previousY && stringY >= y);
            if (isCrossed)
                strike(index, velocity);
        }

        previousY = y;
        previousMs = now;
        setHovered(stringNear(e.position));
    }

    void mouseUp(const juce::MouseEvent& e) override {
        isStrumming = false;
        setHovered(isMouseOver() ? stringNear(e.position) : -1);
    }

private:
    static constexpr int numStrings = skein::kNumSympatheticStrings;
    static constexpr int scopeSize = skein::SkeinTelemetry::kScopeSize;
    static constexpr int scopeSpan = 96;       // samples drawn; the remainder is trigger search room
    static constexpr int numSurfaces = 4;      // wood, wire, glass, stone
    static constexpr float windowCorner = 6.0f;
    static constexpr int pitchHidden = -1;     // tracked pitch: values above zero are the MIDI note
    static constexpr int pitchListening = 0;
    static constexpr float pi = juce::MathConstants<float>::pi;

    struct StringState {
        int midi = 0;
        float glow = 0.0f;   // 0..1 smoothed brightness and amplitude
        float phase = 0.0f;  // seconds, scaled per string
    };

    // --- Telemetry ----------------------------------------------------------
    static float sanitise(float value) noexcept { return std::isfinite(value) ? value : 0.0f; }

    static bool glide(float& shown, float target, float rate) noexcept {
        const auto difference = target - shown;
        if (std::abs(difference) < 0.0005f)
            return false;
        shown += difference * rate;
        return true;
    }

    bool updateStrings(float dt) {
        bool changed = false;
        clock += dt;

        for (int i = 0; i < numStrings; ++i) {
            const auto index = static_cast<size_t>(i);
            auto& string = strings[index];

            if (const auto midi = telemetry.harpMidi[index].load(std::memory_order_relaxed); midi != string.midi) {
                string.midi = midi;
                changed = true;
            }

            const auto energy = juce::jmax(0.0f, sanitise(telemetry.harpEnergy[index].load(std::memory_order_relaxed)));
            const auto target = 1.0f - std::exp(-3.2f * energy);
            string.glow += (target - string.glow) * (target > string.glow ? 0.45f : 0.10f);

            if (string.glow > 0.002f) {
                // Slowed far below pitch so the eye can follow; age makes the motion wander.
                const auto rate = 4.4f + 0.36f * static_cast<float>(i);
                const auto wander = 1.0f + age * 0.10f * std::sin(clock * 0.9f + static_cast<float>(i) * 1.7f);
                string.phase = std::fmod(string.phase + dt * rate * wander, 1000.0f);
                changed = true;
            } else if (string.glow > 0.0f) {
                string.glow = 0.0f;
                changed = true;
            }
        }
        return changed;
    }

    bool updateScope() {
        const auto writePosition = telemetry.scopeWritePos.load(std::memory_order_acquire);
        std::array<float, static_cast<size_t>(scopeSize)> samples {};
        for (int i = 0; i < scopeSize; ++i) {
            const auto source = (writePosition + static_cast<uint32_t>(i)) % static_cast<uint32_t>(scopeSize);
            samples[static_cast<size_t>(i)] = sanitise(telemetry.scope[source].load(std::memory_order_relaxed));
        }

        // Start on a rising zero crossing so the ribbon breathes instead of jittering.
        int start = 0;
        for (int i = 1; i < scopeSize - scopeSpan; ++i) {
            if (samples[static_cast<size_t>(i - 1)] <= 0.0f && samples[static_cast<size_t>(i)] > 0.0f) {
                start = i;
                break;
            }
        }

        float peak = 0.0f;
        for (int i = 0; i < scopeSpan; ++i) {
            auto& shown = ribbon[static_cast<size_t>(i)];
            const auto target = std::tanh(samples[static_cast<size_t>(start + i)] * 1.8f);
            shown += (target - shown) * 0.38f;
            peak = juce::jmax(peak, std::abs(shown));
        }

        const bool wasVisible = ribbonVisible;
        ribbonVisible = peak > 0.002f;
        return ribbonVisible || wasVisible;
    }

    bool updateStatus() {
        const auto voices = telemetry.activeVoices.load(std::memory_order_relaxed);
        const auto drone = telemetry.droneActive.load(std::memory_order_relaxed);
        bool changed = voices != activeVoices || drone != droneActive;
        activeVoices = voices;
        droneActive = drone;

        const auto bowTarget = juce::jlimit(0.0f, 1.0f, sanitise(telemetry.bowActivity.load(std::memory_order_relaxed)));
        const auto modTarget = juce::jlimit(0.0f, 1.0f, sanitise(telemetry.modWheel.load(std::memory_order_relaxed)));
        changed |= glide(bowGlow, bowTarget, bowTarget > bowGlow ? 0.40f : 0.12f);
        changed |= glide(modGlow, modTarget, 0.35f);
        return changed;
    }

    // --- Geometry -----------------------------------------------------------
    float yForString(int index) const noexcept { return firstStringY + spacing * static_cast<float>(index); }

    // The far bridge leans like a zither's: long low strings, short high ones.
    float bridgeXAt(float y) const noexcept {
        const auto proportion = (y - firstStringY) / (spacing * static_cast<float>(numStrings - 1));
        return longestX + (shortestX - longestX) * proportion;
    }

    int stringNear(juce::Point<float> position) const noexcept {
        if (! field.contains(position) || spacing <= 0.0f)
            return -1;
        const auto index = juce::roundToInt((position.y - firstStringY) / spacing);
        return juce::isPositiveAndBelow(index, numStrings) ? index : -1;
    }

    // --- Gestures -----------------------------------------------------------
    void strike(int index, float velocity) {
        const auto bit = static_cast<size_t>(index);
        if (struckThisStroke.test(bit))
            return;
        struckThisStroke.set(bit);
        if (strumString)
            strumString(index, velocity);
        hasStrummed = true;
    }

    // Each string sounds once per stroke. Turning back by most of a string's width starts a new
    // stroke, so up-strums work without a wavering hand retriggering the same string.
    void updateStrokeDirection(float y) {
        const auto travel = y - turningY;

        if (strokeDirection == 0) {
            if (std::abs(travel) > spacing * 0.25f) {
                strokeDirection = travel > 0.0f ? 1 : -1;
                turningY = y;
            }
            return;
        }

        if (travel * static_cast<float>(strokeDirection) >= 0.0f) {
            turningY = y;
        } else if (std::abs(travel) > spacing * 0.6f) {
            strokeDirection = -strokeDirection;
            struckThisStroke.reset();

            // Strings already passed on the way back belong to the new stroke too.
            for (int step = 0; step < numStrings; ++step) {
                const auto index = strokeDirection > 0 ? step : numStrings - 1 - step;
                const auto stringY = yForString(index);
                if (stringY > juce::jmin(turningY, previousY) && stringY < juce::jmax(turningY, previousY))
                    strike(index, 0.5f);
            }
            turningY = y;
        }
    }

    void setHovered(int index) {
        if (hovered != index) {
            hovered = index;
            repaint();
        }
    }

    // --- Soundboard surfaces --------------------------------------------------
    // Each material is painted once per size, then cross-faded every frame, so sweeping Material is smooth.
    void ensureSurfaces(float scale) {
        if (std::abs(scale - surfaceScale) < 0.001f || field.isEmpty())
            return;
        surfaceScale = scale;

        const auto render = [this, scale](auto&& painter) {
            juce::Image image(juce::Image::ARGB, juce::jmax(1, juce::roundToInt(field.getWidth() * scale)),
                              juce::jmax(1, juce::roundToInt(field.getHeight() * scale)), true);
            juce::Graphics g(image);
            g.addTransform(juce::AffineTransform::scale(scale));
            painter(g, field.getWidth(), field.getHeight());
            return image;
        };

        surfaces[0] = render(paintWood);
        surfaces[1] = render(paintWire);
        surfaces[2] = render(paintGlass);
        surfaces[3] = render(paintStone);
        patina = render(paintPatina);
    }

    // Repeatable noise in 0..1, so the grain is the same every time the window opens.
    static float noise(int a, int b = 0) noexcept {
        const auto value = std::sin(static_cast<float>(a) * 12.9898f + static_cast<float>(b) * 78.233f) * 43758.547f;
        return value - std::floor(value);
    }

    static void paintWood(juce::Graphics& g, float w, float h) {
        const juce::Colour grain(0xffb87a45);
        g.setGradientFill({ grain.withAlpha(0.13f), w * 0.36f, h * 0.45f,
                            grain.withAlpha(0.02f), w * 1.05f, h * 1.1f, true });
        g.fillRect(0.0f, 0.0f, w, h);

        struct Knot { float x, y, size; };
        const std::array<Knot, 2> knots {{ { w * 0.70f, h * 0.36f, h * 0.075f }, { w * 0.24f, h * 0.76f, h * 0.045f } }};

        const auto lines = juce::jmax(20, juce::roundToInt(h / 5.0f));
        for (int line = -2; line < lines + 2; ++line) {
            const auto baseY = (static_cast<float>(line) + 0.5f + (noise(line) - 0.5f) * 0.7f) * h
                             / static_cast<float>(lines);
            juce::Path path;
            for (float x = -8.0f; x <= w + 8.0f; x += 7.0f) {
                auto y = baseY + std::sin(x * 0.0042f + static_cast<float>(line) * 0.13f) * 5.0f
                       + std::sin(x * 0.0125f + static_cast<float>(line) * 0.37f) * 1.3f;
                for (const auto& knot : knots) {
                    const auto dx = (x - knot.x) / (knot.size * 4.0f);
                    const auto dy = baseY - knot.y;
                    y += (dy < 0.0f ? -1.0f : 1.0f) * knot.size * 1.25f
                       * std::exp(-dx * dx) * std::exp(-std::abs(dy) / (knot.size * 2.6f));
                }
                if (path.isEmpty())
                    path.startNewSubPath(x, y);
                else
                    path.lineTo(x, y);
            }
            g.setColour(grain.withAlpha(0.07f + 0.13f * noise(line, 3)));
            g.strokePath(path, juce::PathStrokeType(0.6f + 1.1f * noise(line, 7)));
        }

        for (const auto& knot : knots) {
            for (int ring = 1; ring <= 4; ++ring) {
                const auto r = knot.size * static_cast<float>(ring) * 0.24f;
                g.setColour(grain.withAlpha(0.26f - 0.04f * static_cast<float>(ring)));
                g.drawEllipse(juce::Rectangle<float>(r * 3.4f, r * 1.7f).withCentre({ knot.x, knot.y }), 0.9f);
            }
        }
    }

    static void paintWire(juce::Graphics& g, float w, float h) {
        const juce::Colour steel(0xffc9bda6);

        // Two crossing fans, like the overstrung courses in a piano, kept steep so they never read as harp strings.
        const auto fan = [&](int count, float topFrom, float topTo, float bottomFrom, float bottomTo, float alpha) {
            juce::Path courses;
            for (int i = 0; i < count; ++i) {
                const auto t = static_cast<float>(i) / static_cast<float>(count - 1);
                courses.startNewSubPath(w * (topFrom + (topTo - topFrom) * t), -2.0f);
                courses.lineTo(w * (bottomFrom + (bottomTo - bottomFrom) * t), h + 2.0f);
            }
            juce::ColourGradient sheen(steel.withAlpha(alpha * 0.25f), 0.0f, 0.0f,
                                       steel.withAlpha(alpha * 0.35f), 0.0f, h, false);
            sheen.addColour(0.42, steel.withAlpha(alpha));
            g.setGradientFill(sheen);
            g.strokePath(courses, juce::PathStrokeType(0.7f));
        };

        g.setGradientFill({ steel.withAlpha(0.06f), w * 0.5f, h * 0.4f, steel.withAlpha(0.0f), w * 0.5f, h * 1.5f, true });
        g.fillRect(0.0f, 0.0f, w, h);
        fan(46, -0.20f, 1.00f, 0.10f, 1.25f, 0.24f);
        fan(15, 0.42f, 1.18f, -0.12f, 0.70f, 0.17f);
    }

    static void paintGlass(juce::Graphics& g, float w, float h) {
        using namespace skein::ui;
        struct Lens { float x, y, reach; int rings; };
        const std::array<Lens, 2> lenses {{ { w * 0.31f, h * 0.62f, h * 1.05f, 9 }, { w * 0.75f, h * 0.34f, h * 0.80f, 7 } }};

        for (const auto& lens : lenses) {
            g.setGradientFill({ palette::cream.withAlpha(0.11f), lens.x, lens.y,
                                palette::verdigris.withAlpha(0.0f), lens.x + lens.reach, lens.y, true });
            g.fillRect(0.0f, 0.0f, w, h);

            for (int ring = 1; ring <= lens.rings; ++ring) {
                const auto t = static_cast<float>(ring) / static_cast<float>(lens.rings);
                const auto radius = lens.reach * std::pow(t, 1.25f);
                const auto rim = juce::Rectangle<float>(radius * 2.5f, radius * 1.9f)
                                     .withCentre({ lens.x + radius * 0.06f, lens.y });
                const auto alpha = 0.26f * (1.0f - t * 0.75f);

                // Light catches one shoulder of each rim; the refracted edge sits just inside it.
                g.setGradientFill({ palette::cream.withAlpha(alpha), rim.getX(), rim.getY(),
                                    palette::cream.withAlpha(alpha * 0.12f), rim.getRight(), rim.getBottom(), false });
                g.drawEllipse(rim, 1.1f);
                g.setGradientFill({ palette::verdigris.withAlpha(alpha * 0.1f), rim.getX(), rim.getY(),
                                    palette::verdigris.withAlpha(alpha * 0.8f), rim.getRight(), rim.getBottom(), false });
                g.drawEllipse(rim.reduced(2.6f), 0.8f);
            }
        }
    }

    static void paintStone(juce::Graphics& g, float w, float h) {
        using namespace skein::ui;
        g.setGradientFill({ juce::Colour(0xff8c857b).withAlpha(0.13f), w * 0.2f, 0.0f,
                            juce::Colour(0xff8c857b).withAlpha(0.03f), w * 0.8f, h, false });
        g.fillRect(0.0f, 0.0f, w, h);

        // A cleft splits the slab; each half carries its own nested chisel contours.
        const std::array<juce::Point<float>, 5> cleft {{ { w * 0.565f, -4.0f }, { w * 0.525f, h * 0.27f }, { w * 0.572f, h * 0.49f },
                                                         { w * 0.505f, h * 0.76f }, { w * 0.530f, h + 4.0f } }};

        for (int side = 0; side < 2; ++side) {
            const juce::Graphics::ScopedSaveState state(g);
            const auto edge = side == 0 ? -4.0f : w + 4.0f;
            juce::Path half;
            half.startNewSubPath(edge, -4.0f);
            for (const auto& point : cleft)
                half.lineTo(point);
            half.lineTo(edge, h + 4.0f);
            half.closeSubPath();
            g.reduceClipRegion(half);

            constexpr int corners = 9;
            const juce::Point<float> centre(w * (side == 0 ? 0.26f : 0.80f), h * (side == 0 ? 0.56f : 0.42f));
            const auto rings = juce::jmax(6, juce::roundToInt(w / (h * 0.13f) * 0.36f));

            for (int ring = 1; ring <= rings; ++ring) {
                juce::Path facet;
                for (int corner = 0; corner < corners; ++corner) {
                    const auto angle = juce::MathConstants<float>::twoPi
                                     * (static_cast<float>(corner) + 0.5f * noise(corner, side + 11)) / static_cast<float>(corners);
                    const auto radius = h * 0.13f * static_cast<float>(ring)
                                      * (0.74f + 0.42f * noise(corner, side + 1) + 0.10f * noise(corner, ring + 31));
                    const auto point = centre + juce::Point<float>(std::cos(angle) * radius * 1.35f, std::sin(angle) * radius);
                    if (corner == 0)
                        facet.startNewSubPath(point);
                    else
                        facet.lineTo(point);
                }
                facet.closeSubPath();

                g.setColour(juce::Colours::black.withAlpha(0.34f));
                g.strokePath(facet, juce::PathStrokeType(1.3f), juce::AffineTransform::translation(0.0f, 1.3f));
                g.setColour(palette::cream.withAlpha(0.15f));
                g.strokePath(facet, juce::PathStrokeType(0.8f));
            }
        }

        juce::Path cleftLine;
        cleftLine.startNewSubPath(cleft.front());
        for (const auto& point : cleft)
            cleftLine.lineTo(point);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.strokePath(cleftLine, juce::PathStrokeType(2.0f));
        g.setColour(palette::cream.withAlpha(0.16f));
        g.strokePath(cleftLine, juce::PathStrokeType(0.8f), juce::AffineTransform::translation(1.4f, 0.0f));
    }

    // Wear that gathers as Age rises: flecks of verdigris and a few fine scratches.
    static void paintPatina(juce::Graphics& g, float w, float h) {
        using namespace skein::ui;
        for (int i = 0; i < 170; ++i) {
            const auto size = 0.7f + 2.1f * noise(i, 5) * noise(i, 6);
            const auto colour = noise(i, 8) > 0.45f ? palette::verdigris : palette::cream;
            g.setColour(colour.withAlpha(0.10f + 0.22f * noise(i, 9)));
            g.fillEllipse(noise(i, 1) * w, noise(i, 2) * h, size, size);
        }
        for (int i = 0; i < 16; ++i) {
            const juce::Point<float> start(noise(i, 21) * w, noise(i, 22) * h);
            const auto length = 18.0f + 70.0f * noise(i, 23);
            const auto angle = (noise(i, 24) - 0.5f) * 0.9f;
            g.setColour(palette::cream.withAlpha(0.05f + 0.07f * noise(i, 25)));
            g.drawLine({ start, start + juce::Point<float>(std::cos(angle), std::sin(angle)) * length }, 0.6f);
        }
    }

    // --- Drawing --------------------------------------------------------------
    // Share of each material at the current setting: neighbours cross-fade, the rest stay at zero.
    float materialWeight(int surface) const noexcept {
        const auto closeness = juce::jlimit(0.0f, 1.0f, 1.0f - std::abs(material * 3.0f - static_cast<float>(surface)));
        return closeness * closeness * (3.0f - 2.0f * closeness);
    }

    void drawSoundboard(juce::Graphics& g) const {
        using namespace skein::ui;
        g.setGradientFill({ juce::Colour(0xff1b1714), field.getX(), field.getY(),
                            palette::well, field.getX(), field.getBottom(), false });
        g.fillRect(field);

        const auto drawLayer = [&](const juce::Image& image, float opacity) {
            if (opacity > 0.004f && image.isValid()) {
                g.setOpacity(opacity);
                g.drawImage(image, field);
            }
        };

        for (int i = 0; i < numSurfaces; ++i)
            drawLayer(surfaces[static_cast<size_t>(i)], materialWeight(i));
        drawLayer(patina, age * age * 0.9f);
        g.setOpacity(1.0f);
    }

    void drawScopeRibbon(juce::Graphics& g) const {
        if (! ribbonVisible)
            return;
        using namespace skein::ui;

        const auto centreY = field.getCentreY();
        const auto reach = field.getHeight() * 0.30f;
        const auto pointAt = [&](int i, float scale) {
            const auto t = static_cast<float>(i) / static_cast<float>(scopeSpan - 1);
            const auto taper = std::sin(pi * t);
            return juce::Point<float>(field.getX() + field.getWidth() * t,
                                      centreY - ribbon[static_cast<size_t>(i)] * reach * scale * taper);
        };

        // A twist of silk: the leading edge at full height, the trailing edge at half.
        juce::Path edge, body;
        edge.startNewSubPath(pointAt(0, 1.0f));
        for (int i = 1; i < scopeSpan; ++i)
            edge.lineTo(pointAt(i, 1.0f));
        body = edge;
        for (int i = scopeSpan - 1; i >= 0; --i)
            body.lineTo(pointAt(i, 0.45f));
        body.closeSubPath();

        g.setColour(palette::cream.withAlpha(0.07f));
        g.fillPath(body);
        g.setColour(palette::cream.withAlpha(0.20f));
        g.strokePath(edge, juce::PathStrokeType(1.0f, juce::PathStrokeType::curved));
    }

    void drawBridges(juce::Graphics& g) const {
        using namespace skein::ui;
        const auto top = firstStringY - 9.0f;
        const auto bottom = yForString(numStrings - 1) + 9.0f;
        const auto brass = juce::Colour(0xff8d6c3f).interpolatedWith(palette::verdigris.darker(0.7f), age * 0.55f);

        const auto drawBar = [&](juce::Line<float> bar) {
            const juce::PathStrokeType shadow(6.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);
            const juce::PathStrokeType face(4.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);
            juce::Path line;
            line.startNewSubPath(bar.getStart());
            line.lineTo(bar.getEnd());
            g.setColour(juce::Colours::black.withAlpha(0.40f));
            g.strokePath(line, shadow, juce::AffineTransform::translation(0.8f, 1.6f));
            g.setGradientFill({ brass.brighter(0.18f), bar.getStartX(), bar.getStartY(),
                                brass.darker(0.55f), bar.getEndX(), bar.getEndY(), false });
            g.strokePath(line, face);
        };

        drawBar({ nutX, top, nutX, bottom });
        drawBar({ bridgeXAt(top), top, bridgeXAt(bottom), bottom });
    }

    void drawString(juce::Graphics& g, int index) const {
        using namespace skein::ui;
        const auto& string = strings[static_cast<size_t>(index)];
        const auto y = yForString(index);
        const auto rightX = bridgeXAt(y);
        const auto glow = string.glow;
        const bool isHovered = hovered == index;

        // Heavier gauge for lower notes, whatever order the tuning puts them in.
        const auto pitch = juce::jlimit(0.0f, 1.0f, static_cast<float>(string.midi - 36) / 50.0f);
        const auto gauge = 2.1f - 1.3f * pitch;

        const auto resting = juce::Colour(0xffb29a74)
                                 .interpolatedWith(palette::verdigris.darker(0.25f), age * 0.6f)
                                 .withAlpha(0.42f + 0.38f * sympathy);
        const auto warmth = juce::jlimit(0.0f, 1.0f, (glow - 0.30f) / 0.60f);
        const auto lit = palette::verdigris.interpolatedWith(palette::amber, warmth * warmth * (3.0f - 2.0f * warmth));

        if (glow > 0.004f)
            drawVibration(g, string, y, rightX, gauge, resting, lit);
        else
            drawStillString(g, y, rightX, gauge, isHovered ? palette::cream.withAlpha(0.9f) : resting);

        if (isHovered && glow > 0.004f)
            drawStillString(g, y, rightX, gauge * 0.5f, palette::cream.withAlpha(0.45f));

        for (const auto x : { nutX, rightX }) {
            const auto pin = juce::Rectangle<float>(5.6f, 5.6f).withCentre({ x, y });
            if (glow > 0.02f) {
                g.setColour(lit.withAlpha(0.30f * glow));
                g.fillEllipse(pin.expanded(4.0f));
            }
            g.setGradientFill({ palette::cream, pin.getX() + 1.0f, pin.getY(),
                                juce::Colour(0xff6b5030), pin.getRight(), pin.getBottom(), false });
            g.fillEllipse(pin);
        }

        const auto name = string.midi > 0 ? skein::ui::noteName(string.midi) : juce::String("-");
        g.setFont(stringFont);
        g.setColour(isHovered ? palette::ink : palette::stone.interpolatedWith(lit.brighter(0.2f), juce::jmin(1.0f, glow * 1.4f)));
        g.drawText(name, juce::Rectangle<float>(field.getX() + 8.0f, y - 7.0f, nutX - field.getX() - 18.0f, 14.0f),
                   juce::Justification::centredRight, false);
    }

    void drawStillString(juce::Graphics& g, float y, float rightX, float gauge, juce::Colour colour) const {
        g.setColour(juce::Colours::black.withAlpha(0.30f));
        g.fillRect(juce::Rectangle<float>(nutX, y + 1.6f, rightX - nutX, gauge));
        g.setColour(colour);
        g.fillRect(juce::Rectangle<float>(nutX, y - gauge * 0.5f, rightX - nutX, gauge));
    }

    void drawVibration(juce::Graphics& g, const StringState& string, float y, float rightX, float gauge,
                       juce::Colour resting, juce::Colour lit) const {
        // Each material excites its own partials: wire is richest, glass nearly pure, stone inharmonic.
        const auto wire = materialWeight(1);
        const auto stone = materialWeight(3);
        struct Partial { float mode, ratio, level; };
        const std::array<Partial, 3> partials {{ { 1.0f, 1.0f, 1.0f },
                                                 { 2.0f, 2.0f + 0.7f * stone, 0.16f + 0.24f * wire + 0.14f * stone },
                                                 { 3.0f, 3.0f + 0.4f * stone, 0.07f + 0.17f * wire } }};

        const auto total = partials[0].level + partials[1].level + partials[2].level;
        const auto amplitude = juce::jmin(spacing * 0.46f, 11.0f) * string.glow / total;

        constexpr int segments = 72;
        juce::Path wave, upper, blur;
        std::array<float, static_cast<size_t>(segments + 1)> envelope {};

        std::array<float, 3> swing {};
        for (size_t p = 0; p < partials.size(); ++p)
            swing[p] = partials[p].level
                     * std::cos(juce::MathConstants<float>::twoPi * partials[p].ratio * string.phase);

        const auto xAt = [&](int i) { return nutX + (rightX - nutX) * static_cast<float>(i) / static_cast<float>(segments); };

        for (int i = 0; i <= segments; ++i) {
            const auto u = static_cast<float>(i) / static_cast<float>(segments);
            float offset = 0.0f, reach = 0.0f;
            for (size_t p = 0; p < partials.size(); ++p) {
                const auto shape = std::sin(pi * partials[p].mode * u);
                offset += shape * swing[p];
                reach += std::abs(shape) * partials[p].level;
            }
            envelope[static_cast<size_t>(i)] = reach * amplitude;

            const juce::Point<float> point(xAt(i), y + offset * amplitude);
            const juce::Point<float> crest(xAt(i), y - reach * amplitude);
            if (i == 0) {
                wave.startNewSubPath(point);
                blur.startNewSubPath(crest);
            } else {
                wave.lineTo(point);
                blur.lineTo(crest);
            }
        }
        for (int i = segments; i >= 0; --i)
            blur.lineTo(xAt(i), y + envelope[static_cast<size_t>(i)]);
        blur.closeSubPath();

        // The space the string sweeps, as the eye sees it, then the halo, then the string itself.
        g.setColour(lit.withAlpha(0.05f + 0.11f * string.glow));
        g.fillPath(blur);

        const auto stroke = [&](float width, juce::Colour colour) {
            g.setColour(colour);
            g.strokePath(wave, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        stroke(gauge + 9.0f * string.glow, lit.withAlpha(0.07f * string.glow));
        stroke(gauge + 5.0f * string.glow, lit.withAlpha(0.13f * string.glow));
        stroke(gauge + 2.0f * string.glow, lit.withAlpha(0.22f * string.glow));
        stroke(gauge, resting.interpolatedWith(lit.brighter(0.25f), juce::jmin(1.0f, string.glow * 1.8f)));
    }

    void drawRecess(juce::Graphics& g) const {
        const auto shade = [&](juce::Rectangle<float> area, juce::Point<float> from, juce::Point<float> to, float alpha) {
            g.setGradientFill({ juce::Colours::black.withAlpha(alpha), from, juce::Colours::transparentBlack, to, false });
            g.fillRect(area);
        };
        shade(field.withHeight(16.0f), field.getTopLeft(), field.getTopLeft().translated(0.0f, 16.0f), 0.50f);
        shade(field.withWidth(12.0f), field.getTopLeft(), field.getTopLeft().translated(12.0f, 0.0f), 0.28f);
        shade(field.withLeft(field.getRight() - 12.0f), field.getTopRight(), field.getTopRight().translated(-12.0f, 0.0f), 0.28f);
    }

    void drawStatusStrip(juce::Graphics& g) const {
        using namespace skein::ui;
        g.setColour(palette::panel);
        g.fillRect(strip);
        g.setColour(palette::hairline);
        g.fillRect(strip.withHeight(1.0f));

        auto row = strip.reduced(14.0f, 0.0f);
        const auto caption = [&](const juce::String& text, float width, juce::Colour colour) {
            g.setFont(captionFont);
            g.setColour(colour);
            g.drawText(text, row.removeFromLeft(width), juce::Justification::centredLeft, false);
        };
        const auto bar = [&](float level, juce::Colour colour) {
            auto slot = row.removeFromLeft(64.0f);
            slot = slot.withSizeKeepingCentre(slot.getWidth(), 3.0f);
            g.setColour(palette::well);
            g.fillRoundedRectangle(slot, 1.5f);
            if (level > 0.005f) {
                const auto filled = slot.withWidth(juce::jmax(3.0f, slot.getWidth() * level));
                g.setColour(colour.withAlpha(0.22f * level));
                g.fillRoundedRectangle(filled.expanded(2.5f), 4.0f);
                g.setColour(colour);
                g.fillRoundedRectangle(filled, 1.5f);
            }
            row.removeFromLeft(22.0f);
        };

        const auto value = [&](const juce::String& text, float width, juce::Colour colour) {
            g.setFont(countFont);
            g.setColour(colour);
            g.drawText(text, row.removeFromLeft(width), juce::Justification::centredLeft, false);
        };

        if (isEffect) {
            caption("INPUT", 41.0f, palette::stone);
            bar(bowGlow, palette::amber);

            // Ahead of the badge, and a fixed width, so neither a new note nor the pedal shifts it.
            if (trackedPitch != pitchHidden) {
                caption("TRACKING", 64.0f, palette::stone);
                if (trackedPitch == pitchListening) {
                    g.setFont(hintFont);
                    g.setColour(palette::stone);
                    g.drawText("listening", row.withWidth(56.0f), juce::Justification::centredLeft, false);
                } else {
                    g.setFont(pitchFont);
                    g.setColour(palette::verdigris.brighter(0.25f));
                    g.drawText(noteName(trackedPitch), row.withWidth(56.0f), juce::Justification::centredLeft, false);
                }
                row.removeFromLeft(56.0f + 14.0f);
            }

            if (droneActive) {
                const auto slot = row.removeFromLeft(62.0f);
                const auto badge = slot.withSizeKeepingCentre(slot.getWidth(), 15.0f);
                g.setColour(palette::amber.withAlpha(0.16f));
                g.fillRoundedRectangle(badge, 3.0f);
                g.setColour(palette::amber.withAlpha(0.75f));
                g.drawRoundedRectangle(badge.reduced(0.5f), 3.0f, 1.0f);
                g.setFont(captionFont);
                g.setColour(palette::amber);
                g.drawText("FROZEN", badge, juce::Justification::centred, false);
                row.removeFromLeft(20.0f);
            }
        } else {
            caption("VOICES", 48.0f, palette::stone);
            value(juce::String(activeVoices), 34.0f, activeVoices > 0 ? palette::ink : palette::stone);

            caption("BOW", 31.0f, palette::stone);
            bar(bowGlow, palette::amber);
            caption("MOD", 33.0f, palette::stone);
            bar(modGlow, palette::verdigris);

            if (droneActive)
                caption("DRONE HELD", 84.0f, palette::amber);
        }

        g.setFont(hintFont);
        g.setColour(palette::stone.withMultipliedAlpha(hasStrummed ? 0.6f : 1.0f));
        g.drawText("drag across strings to strum", row, juce::Justification::centredRight, false);
    }

    // --- State ------------------------------------------------------------------
    const skein::SkeinTelemetry& telemetry;
    std::function<void(int, float)> strumString;
    std::atomic<float>* materialValue;
    std::atomic<float>* sympathyValue;
    std::atomic<float>* ageValue;
    const bool isEffect;

    const juce::Font stringFont { skein::ui::labelFont(10.5f, 0.05f) };
    const juce::Font captionFont { skein::ui::labelFont(9.0f, 0.14f) };
    const juce::Font countFont { skein::ui::readoutFont(12.0f) };
    const juce::Font pitchFont { skein::ui::readoutFont(14.0f) };
    const juce::Font hintFont { skein::ui::noteFont(12.0f) };

    juce::Rectangle<float> window, field, strip;
    float firstStringY = 0.0f, spacing = 1.0f, nutX = 0.0f, longestX = 0.0f, shortestX = 0.0f;

    std::array<juce::Image, static_cast<size_t>(numSurfaces)> surfaces;
    juce::Image patina;
    float surfaceScale = 0.0f;

    std::array<StringState, static_cast<size_t>(numStrings)> strings {};
    std::array<float, static_cast<size_t>(scopeSpan)> ribbon {};
    bool ribbonVisible = false;

    float material = 0.0f, sympathy = 0.0f, age = 0.0f;
    float bowGlow = 0.0f, modGlow = 0.0f, clock = 0.0f;
    int activeVoices = 0;
    bool droneActive = false;
    int trackedPitch = pitchHidden;
    double lastTickMs = 0.0;

    int hovered = -1;
    bool isStrumming = false, hasStrummed = false;
    std::bitset<static_cast<size_t>(numStrings)> struckThisStroke;
    int strokeDirection = 0;
    float previousY = 0.0f, turningY = 0.0f;
    double previousMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SympatheticViewport)
};
