#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace spool::ui {

namespace {

template <typename Callback>
void forEachPresetParameter(const juce::AudioProcessor& processor, Callback&& callback) {
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            if (! isTransport(ranged->getParameterID()))
                callback(*ranged);
}

std::vector<PresetEntry> describeFactoryPresets() {
    std::vector<PresetEntry> entries;
    for (const auto& preset : getFactoryPresets()) {
        const auto& p = preset.params;
        PresetEntry entry { juce::String::fromUTF8(preset.name.c_str()),
                            juce::String::fromUTF8(preset.category.c_str()),
                            juce::String::fromUTF8(preset.note.c_str()),
                            {
                                { ParamID::varispeed, p.varispeed },
                                { ParamID::feedback, p.feedback },
                                { ParamID::wear, p.wear },
                                { ParamID::flutter, p.flutter },
                                { ParamID::dropouts, p.dropouts },
                                { ParamID::bleed, p.bleed },
                                { ParamID::room, p.room },
                                { ParamID::mix, p.mix },
                                { ParamID::outputDb, p.outputDb }
                            } };
        for (size_t i = 0; i < p.loops.size(); ++i) {
            entry.values.push_back({ ParamID::length[i], p.loops[i].lengthSeconds });
            entry.values.push_back({ ParamID::level[i], p.loops[i].level });
            entry.values.push_back({ ParamID::pan[i], p.loops[i].pan });
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

void paintCaption(juce::Graphics& g, const juce::String& caption, juce::Rectangle<int> area) {
    g.setFont(labelFont(9.5f));
    g.setColour(palette::label);
    g.drawFittedText(caption, area.removeFromTop(13), juce::Justification::centred, 1, 0.80f);
}

} // namespace

// ---------------------------------------------------------------------------
// ParameterKnob
// ---------------------------------------------------------------------------
ParameterKnob::ParameterKnob(juce::AudioProcessorValueTreeState& state, const char* parameterID,
                             const juce::String& captionText, ValueFormat format, juce::Colour accent,
                             const juce::String& tooltip)
    : caption(captionText.toUpperCase()) {
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
    // The text box copies these as it is created, so they have to be set before setTextBoxStyle.
    slider.setColour(juce::Slider::textBoxTextColourId, palette::ink);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 96, 16);
    slider.setMouseDragSensitivity(190);
    slider.setRepaintsOnMouseActivity(true);
    slider.setWantsKeyboardFocus(false);
    slider.setTitle(captionText);
    slider.setTooltip(tooltip);
    addAndMakeVisible(slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(state, parameterID, slider);

    if (const auto* parameter = state.getParameter(parameterID))
        slider.setDoubleClickReturnValue(true, static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue())));

    // The attachment installs the host's plain number formatting, so ours has to follow it.
    slider.textFromValueFunction = [format](double value) { return formatValue(format, value); };
    slider.valueFromTextFunction = [format](const juce::String& text) { return parseValue(format, text); };
    slider.updateText();
}

void ParameterKnob::paint(juce::Graphics& g) { paintCaption(g, caption, getLocalBounds()); }

void ParameterKnob::resized() { slider.setBounds(getLocalBounds().withTrimmedTop(14)); }

// ---------------------------------------------------------------------------
// PeakMeter
// ---------------------------------------------------------------------------
PeakMeter::PeakMeter() {
    setInterceptsMouseClicks(false, false);
    setTitle("Output level");
}

void PeakMeter::tick(float left, float right) {
    const auto leftMoved = advance(channels[0], left);
    const auto rightMoved = advance(channels[1], right);
    if (leftMoved || rightMoved)
        repaint();
}

void PeakMeter::paint(juce::Graphics& g) {
    const auto unity = proportionFor(1.0f);
    auto area = getLocalBounds().toFloat().withSizeKeepingCentre(static_cast<float>(getWidth()), 13.0f);

    for (const auto& channel : channels) {
        const auto slot = area.removeFromTop(5.0f);
        area.removeFromTop(3.0f);

        g.setColour(palette::putty);
        g.fillRoundedRectangle(slot, 1.5f);

        if (channel.level > 0.004f) {
            g.setColour(palette::espresso);
            g.fillRoundedRectangle(slot.withWidth(slot.getWidth() * channel.level).reduced(0.0f, 1.0f), 1.0f);
        }

        if (channel.held > 0.02f) {
            // A thin mark while it's safe, a fat one once it has gone over
            const auto markWidth = channel.held > unity ? 4.0f : 1.5f;
            g.setColour(palette::terracotta);
            g.fillRect(slot.getX() + (slot.getWidth() - markWidth) * channel.held, slot.getY(), markWidth, slot.getHeight());
        }
    }

    // A single tick at 0 dBFS; anything past it is over.
    g.setColour(palette::ruleDeep);
    g.fillRect(static_cast<float>(getWidth()) * unity, static_cast<float>(getHeight()) * 0.5f - 9.0f, 1.0f, 18.0f);
}

float PeakMeter::proportionFor(float gain) noexcept {
    constexpr float floorDb = -48.0f, ceilingDb = 3.0f;
    const auto db = juce::Decibels::gainToDecibels(gain, floorDb);
    return juce::jlimit(0.0f, 1.0f, (db - floorDb) / (ceilingDb - floorDb));
}

bool PeakMeter::advance(Channel& channel, float input) noexcept {
    const auto target = proportionFor(std::abs(finiteOr(input, 0.0f)));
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

// ---------------------------------------------------------------------------
// UserPresetFolder
// ---------------------------------------------------------------------------
namespace {
constexpr const char* presetExtension = ".spoolpreset";
constexpr const char* presetTag = "SPOOLPRESET";
constexpr int presetVersion = 1;
} // namespace

UserPresetFolder::UserPresetFolder()
    : folder(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                 .getChildFile("Audio/Presets/Will Worth/Spool")) {
    rescan();
}

void UserPresetFolder::rescan() {
    presets.clear();
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + presetExtension))
        if (auto preset = read(file); ! preset.entry.values.empty())
            presets.push_back(std::move(preset));

    std::sort(presets.begin(), presets.end(), [](const Preset& a, const Preset& b) {
        return a.entry.name.compareNatural(b.entry.name) < 0;
    });
}

int UserPresetFolder::indexOf(const juce::String& name) const {
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].entry.name.equalsIgnoreCase(name))
            return static_cast<int>(i);
    return -1;
}

juce::File UserPresetFolder::fileFor(const juce::String& name) const {
    const auto index = indexOf(name);
    return index >= 0 ? presets[static_cast<size_t>(index)].file : folder.getChildFile(name + presetExtension);
}

bool UserPresetFolder::save(const PresetEntry& entry) {
    juce::XmlElement xml(presetTag);
    xml.setAttribute("name", entry.name);
    xml.setAttribute("version", presetVersion);

    for (const auto& value : entry.values) {
        auto* element = xml.createNewChildElement("PARAM");
        element->setAttribute("id", value.parameterID);
        element->setAttribute("value", static_cast<double>(value.value));
    }

    // XmlElement writes to a temporary file first, so a failed save cannot damage the old preset.
    const bool isSaved = folder.createDirectory().wasOk() && xml.writeTo(fileFor(entry.name));
    rescan();
    return isSaved;
}

bool UserPresetFolder::remove(const juce::String& name) {
    const bool isRemoved = fileFor(name).moveToTrash();
    rescan();
    return isRemoved;
}

juce::String UserPresetFolder::cleanName(const juce::String& typed) {
    return juce::File::createLegalFileName(typed.trim()).trimCharactersAtStart(". ").substring(0, 60).trim();
}

UserPresetFolder::Preset UserPresetFolder::read(const juce::File& file) {
    Preset preset;
    const auto xml = juce::parseXML(file);
    if (xml == nullptr || ! xml->hasTagName(presetTag))
        return preset;

    preset.file = file;
    auto& entry = preset.entry;
    entry.name = xml->getStringAttribute("name");
    if (entry.name.isEmpty())
        entry.name = file.getFileNameWithoutExtension();
    entry.note = "Saved " + file.getLastModificationTime().formatted("%d %B %Y").trimCharactersAtStart("0") + ".";

    for (const auto* element : xml->getChildWithTagNameIterator("PARAM")) {
        const auto value = element->getDoubleAttribute("value", std::numeric_limits<double>::quiet_NaN());
        if (const auto id = element->getStringAttribute("id"); id.isNotEmpty() && std::isfinite(value))
            entry.values.push_back({ id, static_cast<float>(value) });
    }
    return preset;
}

// ---------------------------------------------------------------------------
// PresetBar
// ---------------------------------------------------------------------------
namespace {
constexpr int firstFactoryId = 1;
constexpr int firstUserId = 10001;
constexpr int saveId = 90001;
constexpr int deleteId = 90002;

// Kept in the plugin state, so a session reopens showing the user preset it was saved with. The factory
// index it was loaded over tells us when the host has since moved on to another program.
const juce::Identifier userPresetKey { "userPreset" };
const juce::Identifier userPresetBaseKey { "userPresetBase" };
} // namespace

PresetBar::PresetBar(SpoolAudioProcessor& processorToUse, juce::LookAndFeel& lookAndFeelForDialogs)
    : spoolProcessor(processorToUse), dialogLookAndFeel(lookAndFeelForDialogs), factory(describeFactoryPresets()) {
    // The transport shares this strip of the header, so only the controls themselves take the mouse.
    setInterceptsMouseClicks(false, true);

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
    note.setColour(juce::Label::textColourId, palette::label);
    note.setBorderSize(juce::BorderSize<int>(0));
    note.setJustificationType(juce::Justification::centredLeft);
    note.setMinimumHorizontalScale(0.80f);
    note.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(note);

    rebuildMenu();
}

void PresetBar::refresh() {
    // A pick from the menu reaches us a moment after the box changes. Don't overwrite it before then.
    if (menu.getSelectedId() == shownId)
        show();
}

void PresetBar::setSelectorWidth(int width) {
    selectorWidth = width;
    resized();
}

void PresetBar::resized() {
    auto area = getLocalBounds();
    auto selector = area.removeFromTop(28).withWidth(juce::jmin(selectorWidth, area.getWidth()));
    previousButton.setBounds(selector.removeFromLeft(27));
    nextButton.setBounds(selector.removeFromRight(27));
    menu.setBounds(selector.reduced(3, 0));
    area.removeFromTop(2);
    note.setBounds(area.withTrimmedLeft(3));
}

// --- What is loaded ---------------------------------------------------------
bool PresetBar::matches(const PresetEntry& preset) const {
    return std::all_of(preset.values.begin(), preset.values.end(), [this](const PresetValue& expected) {
        // Pulling the lever is playing, not editing.
        if (expected.parameterID == ParamID::varispeed || isTransport(expected.parameterID))
            return true;
        const auto* parameter = spoolProcessor.getAPVTS().getParameter(expected.parameterID);
        return parameter == nullptr
            || std::abs(parameter->getValue() - parameter->convertTo0to1(expected.value)) < 0.004f;
    });
}

PresetBar::Current PresetBar::findCurrent() const {
    const auto factoryIndex = spoolProcessor.getCurrentPresetIndex();
    const auto* loaded = juce::isPositiveAndBelow(factoryIndex, static_cast<int>(factory.size()))
                             ? &factory[static_cast<size_t>(factoryIndex)] : nullptr;
    const bool isFactory = loaded != nullptr && matches(*loaded);

    const auto& state = spoolProcessor.getAPVTS().state;
    const auto userIndex = userPresets.indexOf(state.getProperty(userPresetKey).toString());
    if (userIndex >= 0 && static_cast<int>(state.getProperty(userPresetBaseKey, -1)) == factoryIndex) {
        const auto& preset = userPresets.getPresets()[static_cast<size_t>(userIndex)].entry;
        const bool isUser = matches(preset);
        if (isUser || ! isFactory)
            return { firstUserId + userIndex, &preset, true, ! isUser };
    }

    if (loaded == nullptr)
        return {};
    return { firstFactoryId + factoryIndex, loaded, false, ! isFactory };
}

void PresetBar::rememberUserPreset(const juce::String& name) {
    auto& state = spoolProcessor.getAPVTS().state;
    if (name.isEmpty()) {
        state.removeProperty(userPresetKey, nullptr);
        state.removeProperty(userPresetBaseKey, nullptr);
    } else {
        state.setProperty(userPresetKey, name, nullptr);
        state.setProperty(userPresetBaseKey, spoolProcessor.getCurrentPresetIndex(), nullptr);
    }
}

// --- Menu ---------------------------------------------------------------------
void PresetBar::rebuildMenu() {
    menu.clear(juce::dontSendNotification);
    order.clear();

    const auto addPreset = [this](const juce::String& name, int id) {
        menu.addItem(name, id);
        order.push_back(id);
    };

    juce::StringArray categories;
    for (const auto& preset : factory)
        categories.addIfNotAlreadyThere(preset.category);

    // Two categories to a column, so the whole list can be read at once without scrolling.
    for (int index = 0; index < categories.size(); ++index) {
        const auto& category = categories[index];
        if (index > 0 && index % 2 == 0)
            menu.getRootMenu()->addColumnBreak();
        menu.addSectionHeading(category);
        for (size_t i = 0; i < factory.size(); ++i)
            if (factory[i].category == category)
                addPreset(factory[i].name, firstFactoryId + static_cast<int>(i));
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

void PresetBar::show() {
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
    menu.setTextWhenNothingSelected(editedName(current.preset->name));
    menu.setSelectedId(id, juce::dontSendNotification);
    note.setText(current.preset->note, juce::dontSendNotification);
    shownId = id;
}

// In the narrowest window a long name leaves no room for the word, so an asterisk stands in for it.
juce::String PresetBar::editedName(const juce::String& name) const {
    const auto spelledOut = name + " (edited)";
    const auto room = static_cast<float>(menu.getWidth() - 36) / 0.75f; // as far as the text may be squeezed
    return juce::GlyphArrangement::getStringWidth(readoutFont(13.0f), spelledOut) <= room ? spelledOut : name + " *";
}

void PresetBar::menuChanged() {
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
void PresetBar::step(int direction) {
    if (order.empty())
        return;
    const auto count = static_cast<int>(order.size());
    const auto found = std::find(order.begin(), order.end(), findCurrent().id);
    const auto current = found == order.end() ? 0 : static_cast<int>(std::distance(order.begin(), found));
    load(order[static_cast<size_t>((current + direction + count) % count)]);
}

void PresetBar::load(int id) {
    const auto userIndex = id - firstUserId;
    const auto& saved = userPresets.getPresets();

    if (juce::isPositiveAndBelow(userIndex, static_cast<int>(saved.size()))) {
        loadUserPreset(saved[static_cast<size_t>(userIndex)].entry);
    } else {
        rememberUserPreset({});
        spoolProcessor.applyPreset(id - firstFactoryId);
    }
    show();
}

void PresetBar::loadUserPreset(const PresetEntry& preset) {
    forEachPresetParameter(spoolProcessor, [&preset](juce::RangedAudioParameter& parameter) {
        // Anything the file doesn't mention falls back to its default, so a preset always sounds the same.
        const auto found = std::find_if(preset.values.begin(), preset.values.end(), [&parameter](const PresetValue& candidate) {
            return candidate.parameterID == parameter.getParameterID();
        });
        const auto value = found != preset.values.end() ? parameter.convertTo0to1(found->value) : parameter.getDefaultValue();
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost(value);
        parameter.endChangeGesture();
    });
    rememberUserPreset(preset.name);
}

// --- Saving and deleting --------------------------------------------------------
void PresetBar::askForName() {
    const auto current = findCurrent();
    const auto suggestion = current.preset == nullptr ? juce::String()
                          : current.isUser            ? current.preset->name
                                                      : current.preset->name + " variation";

    openDialog("Save user preset", "Give this tape a name. It keeps the settings, not the recording.", "Save", &suggestion, [this](const juce::String& typed) {
        const auto name = UserPresetFolder::cleanName(typed);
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

void PresetBar::save(const juce::String& name) {
    PresetEntry entry;
    entry.name = name;
    forEachPresetParameter(spoolProcessor, [&entry](juce::RangedAudioParameter& parameter) {
        entry.values.push_back({ parameter.getParameterID(), parameter.convertFrom0to1(parameter.getValue()) });
    });

    const bool isSaved = userPresets.save(entry);
    if (isSaved)
        rememberUserPreset(name);
    rebuildMenu();
    if (! isSaved)
        openDialog("Not saved", "Could not write to " + userPresets.getFolder().getFullPathName(), "OK", nullptr, nullptr);
}

void PresetBar::askToDelete() {
    const auto current = findCurrent();
    if (! current.isUser)
        return;

    const auto name = current.preset->name;
    openDialog("Delete " + name + "?", "The file goes to the Trash. The settings stay as they are.", "Delete", nullptr,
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
void PresetBar::openDialog(const juce::String& title, const juce::String& message, const juce::String& confirmText,
                           const juce::String* initialText, std::function<void(const juce::String&)> action) {
    if (dialog != nullptr)
        return;

    dialog = std::make_unique<juce::AlertWindow>(title, message, juce::MessageBoxIconType::NoIcon, this);
    dialog->setLookAndFeel(&dialogLookAndFeel);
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

} // namespace spool::ui

// ---------------------------------------------------------------------------
// SpoolAudioProcessorEditor
// ---------------------------------------------------------------------------
using namespace spool::ui;
namespace ParamID = spool::ParamID;

SpoolAudioProcessorEditor::SpoolAudioProcessorEditor(SpoolAudioProcessor& processorToUse)
    : AudioProcessorEditor(processorToUse),
      spoolProcessor(processorToUse),
      isStandalone(juce::JUCEApplicationBase::isStandaloneApp()
                   || processorToUse.wrapperType == juce::AudioProcessor::wrapperType_Standalone),
      presetBar(processorToUse, lookAndFeel),
      deck(processorToUse),
      feedback(processorToUse.getAPVTS(), ParamID::feedback, "Feedback", ValueFormat::percent, palette::terracotta,
               "How much of the tape survives each pass: 0% plays once, 100% goes round for ever"),
      wear(processorToUse.getAPVTS(), ParamID::wear, "Wear", ValueFormat::percent, palette::terracotta,
           "Every pass saturates the tape a little and rubs off its top end"),
      flutter(processorToUse.getAPVTS(), ParamID::flutter, "Flutter", ValueFormat::percent, palette::terracotta,
              "Slow wow and quick flutter, different on each loop"),
      dropouts(processorToUse.getAPVTS(), ParamID::dropouts, "Dropouts", ValueFormat::percent, palette::terracotta,
               "Oxide flaking off the tape, and the breath of the splice"),
      bleed(processorToUse.getAPVTS(), ParamID::bleed, "Bleed", ValueFormat::percent, palette::teal,
            "How much each loop prints onto its neighbours as it passes"),
      room(processorToUse.getAPVTS(), ParamID::room, "Room", ValueFormat::percent, palette::teal,
           "A small warm chamber around the loops"),
      mix(processorToUse.getAPVTS(), ParamID::mix, "Mix", ValueFormat::percent, palette::teal,
          "Your playing on the left, the tape on the right, both in full in the middle"),
      output(processorToUse.getAPVTS(), ParamID::outputDb, "Output", ValueFormat::decibels, palette::terracotta,
             "Final level") {
    setLookAndFeel(&lookAndFeel);
    setOpaque(true);

    // In the app, a click anywhere that isn't a text box brings the keyboard back here. In a host the
    // editor never takes it, so the space bar stays with the host's transport.
    setWantsKeyboardFocus(isStandalone);
    setMouseClickGrabsKeyboardFocus(isStandalone);

    addAndMakeVisible(presetBar);
    configureTransport(); // after the preset bar, whose note runs beneath these controls

    addAndMakeVisible(deck);
    for (auto* knob : { &feedback, &wear, &flutter, &dropouts, &bleed, &room, &mix, &output })
        addAndMakeVisible(knob);

    setResizable(true, true);
    setResizeLimits(780, 520, 1300, 860);
    setSize(960, 620);
    timerCallback();
    startTimerHz(60);
}

SpoolAudioProcessorEditor::~SpoolAudioProcessorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void SpoolAudioProcessorEditor::configureTransport() {
    recordButton.setTitle("Record");
    recordButton.setTooltip(isStandalone ? "Lay what you play onto every loop with REC lit (space bar)"
                                         : "Lay what you play onto every loop with REC lit");
    recordButton.setColour(juce::TextButton::buttonOnColourId, palette::terracotta);
    holdButton.setTitle("Hold");
    holdButton.setTooltip("Seal the loops: nothing new goes on and nothing wears away. A sustain pedal does the same");
    holdButton.setColour(juce::TextButton::buttonOnColourId, palette::teal);
    for (auto* button : { &recordButton, &holdButton }) {
        button->setClickingTogglesState(true);
        button->getProperties().set(property::latch, true);
    }

    clearButton.setTitle("Clear all loops");
    clearButton.setTooltip("Fade all four loops out and start again with blank tape");
    clearButton.onClick = [this] {
        spoolProcessor.pushUiClearAll();
        deck.flashClear();
        clearFlash = 1.0f;
    };

    // No button keeps the keyboard: a focused one would answer the space bar by pressing itself again.
    for (auto* button : { &recordButton, &holdButton, &clearButton }) {
        button->setWantsKeyboardFocus(false);
        button->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(button);
    }

    auto& state = spoolProcessor.getAPVTS();
    recordAttachment = std::make_unique<ButtonAttachment>(state, ParamID::record, recordButton);
    holdAttachment = std::make_unique<ButtonAttachment>(state, ParamID::freeze, holdButton);

    addAndMakeVisible(peakMeter);
}

// The app's window takes the keyboard for itself when it opens and whenever a dialog closes, and keys sent
// to the window never reach us. So this is also checked regularly. A text box being typed into is left alone.
void SpoolAudioProcessorEditor::claimKeyboardFocus() {
    if (! isStandalone || ! isShowing() || hasKeyboardFocus(true) || isCurrentlyBlockedByAnotherModalComponent())
        return;
    if (const auto* peer = getPeer(); peer != nullptr && peer->isFocused())
        grabKeyboardFocus();
}

void SpoolAudioProcessorEditor::toggleRecord() {
    if (auto* parameter = spoolProcessor.getAPVTS().getParameter(ParamID::record)) {
        const bool isRecording = parameter->getValue() >= 0.5f;
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(isRecording ? 0.0f : 1.0f);
        parameter->endChangeGesture();
    }
}

// Only reached when no text box or dialog wanted the key.
bool SpoolAudioProcessorEditor::keyPressed(const juce::KeyPress& key) {
    if (! isStandalone || ! key.isKeyCode(juce::KeyPress::spaceKey) || key.getModifiers().isAnyModifierKeyDown())
        return false;
    // Holding the bar down repeats the key, which shouldn't chatter the record head.
    if (! std::exchange(isSpaceHeld, true))
        toggleRecord();
    return true;
}

void SpoolAudioProcessorEditor::timerCallback() {
    if (isSpaceHeld && ! juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey))
        isSpaceHeld = false;

    deck.tick();

    const auto& telemetry = spoolProcessor.getTelemetry();
    peakMeter.tick(telemetry.outPeakL.load(std::memory_order_relaxed), telemetry.outPeakR.load(std::memory_order_relaxed));

    // The sustain pedal holds the loops without HOLD being pressed, and the lamp should say so.
    const bool isFrozen = telemetry.frozen.load(std::memory_order_relaxed);
    if (static_cast<bool>(holdButton.getProperties()[property::pilot]) != isFrozen) {
        holdButton.getProperties().set(property::pilot, isFrozen);
        holdButton.repaint();
    }

    if (clearFlash > 0.0f) {
        clearFlash = clearFlash < 0.02f ? 0.0f : clearFlash * 0.88f;
        clearButton.getProperties().set(property::flash, clearFlash);
        clearButton.repaint();
    }

    // Hosts can change programs and automate parameters behind our back; ten checks a second is plenty.
    if (++frameCount >= 6) {
        frameCount = 0;
        presetBar.refresh();
        claimKeyboardFocus();
    }
}

void SpoolAudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(palette::linen);

    // The wordmark ends in a printed dot.
    const juce::String wordmark("spool");
    constexpr float dotSize = 6.0f, dotGap = 4.0f;
    const auto font = wordmarkFont(29.0f);
    const auto width = juce::GlyphArrangement::getStringWidth(font, wordmark);
    const auto line = wordmarkArea.toFloat();
    const auto baseline = line.getCentreY() + (font.getAscent() - font.getDescent()) * 0.5f;
    g.setFont(font);
    g.setColour(palette::ink);
    g.drawText(wordmark, line.withWidth(width + 4.0f), juce::Justification::centredLeft, false);
    g.setColour(palette::terracotta);
    g.fillEllipse(line.getX() + width + dotGap, baseline - dotSize, dotSize, dotSize);

    g.setFont(noteFont(12.0f));
    g.setColour(palette::label);
    g.drawFittedText("four loops of failing tape", taglineArea, juce::Justification::centredLeft, 1, 0.75f);

    paintBay(g, tapeBay, "CONDITION OF THE TAPE");
    paintBay(g, outBay, "ROOM & LEVEL");
}

void SpoolAudioProcessorEditor::resized() {
    constexpr int gap = 10;
    auto area = getLocalBounds().reduced(14, 12);
    const bool isWide = getWidth() >= 880;

    // --- Header: wordmark, then presets, then transport. The preset's note has the row beneath to itself.
    auto header = area.removeFromTop(48);
    area.removeFromTop(gap);

    auto title = header.removeFromLeft(isWide ? 170 : 142);
    wordmarkArea = title.removeFromTop(28);
    title.removeFromTop(2);
    taglineArea = title;
    header.removeFromLeft(isWide ? 24 : 12);
    presetBar.setBounds(header);

    auto transport = header.removeFromTop(28);
    peakMeter.setBounds(transport.removeFromRight(isWide ? 90 : 56));
    transport.removeFromRight(12);
    clearButton.setBounds(transport.removeFromRight(62));
    transport.removeFromRight(3);
    holdButton.setBounds(transport.removeFromRight(70));
    transport.removeFromRight(3);
    recordButton.setBounds(transport.removeFromRight(86));
    transport.removeFromRight(14);
    presetBar.setSelectorWidth(juce::jmin(320, transport.getWidth()));

    // --- From the bottom up; the deck takes whatever is left
    auto bays = area.removeFromBottom(juce::jlimit(104, 150, juce::roundToInt(getHeight() * 0.20)));
    area.removeFromBottom(gap);
    deck.setBounds(area);

    // Eight knobs of equal width, five on the tape and three on the way out
    tapeBay = bays.removeFromLeft(juce::roundToInt((bays.getWidth() - gap) * 0.62));
    bays.removeFromLeft(gap);
    outBay = bays;

    const auto spread = [](juce::Rectangle<int> bay, std::initializer_list<ParameterKnob*> knobs) {
        auto content = bay.reduced(10, 0).withTrimmedTop(27).withTrimmedBottom(5);
        auto remaining = static_cast<int>(knobs.size());
        for (auto* knob : knobs)
            knob->setBounds(content.removeFromLeft(content.getWidth() / remaining--));
    };
    spread(tapeBay, { &feedback, &wear, &flutter, &dropouts, &bleed });
    spread(outBay, { &room, &mix, &output });
}
