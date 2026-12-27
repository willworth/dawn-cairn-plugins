#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace footboard::ui {

namespace {

// Starting, stopping and following the host are the player's business, so no preset stores them.
bool isTransport(const juce::String& parameterID) {
    return parameterID == ParamID::playing || parameterID == ParamID::hostSync;
}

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
        entries.push_back({ juce::String::fromUTF8(preset.name.c_str()),
                            juce::String::fromUTF8(preset.category.c_str()),
                            juce::String::fromUTF8(preset.note.c_str()),
                            {
                                { ParamID::tempo, p.tempo },
                                { ParamID::meter, static_cast<float>(p.meter) },
                                { ParamID::swing, p.swing },
                                { ParamID::pocket, p.pocket },
                                { ParamID::humanize, p.humanize },
                                { ParamID::density, p.density },
                                { ParamID::stompLevel, p.levels[0] },
                                { ParamID::brushLevel, p.levels[1] },
                                { ParamID::boxLevel, p.levels[2] },
                                { ParamID::blockLevel, p.levels[3] },
                                { ParamID::jingleLevel, p.levels[4] },
                                { ParamID::shakerLevel, p.levels[5] },
                                { ParamID::tone, p.tone },
                                { ParamID::room, p.room },
                                { ParamID::wear, p.wear },
                                { ParamID::outputDb, p.outputDb }
                            },
                            preset.pattern });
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
    slider.getProperties().set(property::bipolar, format == ValueFormat::pocket);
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
// MeterSelector
// ---------------------------------------------------------------------------
MeterSelector::MeterSelector(juce::AudioProcessorValueTreeState& state) {
    menu.addItemList(getMeterNames(), 1); // before the attachment, which selects one of them
    menu.setTitle("Meter");
    menu.setWantsKeyboardFocus(false);
    addAndMakeVisible(menu);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(state, ParamID::meter, menu);
}

void MeterSelector::paint(juce::Graphics& g) {
    g.setFont(labelFont(9.5f));
    g.setColour(palette::label);
    g.drawFittedText("METER", getLocalBounds().removeFromTop(13).withTrimmedLeft(2),
                     juce::Justification::centredLeft, 1, 0.80f);
}

// Sits level with the knobs beside it, not with their readouts.
void MeterSelector::resized() {
    menu.setBounds(getLocalBounds().withTrimmedTop(14).withTrimmedBottom(16).withSizeKeepingCentre(getWidth(), 26));
}

// ---------------------------------------------------------------------------
// TempoReadout
// ---------------------------------------------------------------------------
TempoReadout::TempoReadout(juce::AudioProcessorValueTreeState& state)
    : parameter(*state.getParameter(ParamID::tempo)),
      attachment(parameter, [this](float bpm) { tempo = bpm; repaint(); }) {
    setTitle("Tempo");

    editor.setFont(readoutFont(14.0f));
    editor.setJustificationType(juce::Justification::centred);
    editor.setBorderSize(juce::BorderSize<int>(0));
    editor.setColour(juce::Label::textColourId, juce::Colours::transparentBlack);
    editor.setInterceptsMouseClicks(false, true);
    editor.onEditorShow = [this] { repaint(); };
    editor.onEditorHide = [this] { repaint(); };
    editor.onTextChange = [this] {
        const auto typed = static_cast<float>(parseValue(ValueFormat::tempo, editor.getText()));
        if (typed > 0.0f && ! followsHost)
            attachment.setValueAsCompleteGesture(limited(typed));
    };
    addAndMakeVisible(editor);

    attachment.sendInitialUpdate();
    tick(false, tempo);
    setTooltip("Drag up or down, or double-click to type a tempo");
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
}

float TempoReadout::limited(float bpm) const {
    const auto& range = parameter.getNormalisableRange().getRange();
    return juce::jlimit(range.getStart(), range.getEnd(), bpm);
}

void TempoReadout::tick(bool isHostClock, float hostBpm) {
    const auto next = std::isfinite(hostBpm) && hostBpm > 0.0f ? hostBpm : tempo;
    const bool clockChanged = isHostClock != followsHost;

    if (clockChanged || (isHostClock && std::abs(next - hostTempo) > 0.04f)) {
        followsHost = isHostClock;
        hostTempo = next;
        repaint();
    }
    if (clockChanged) {
        setTooltip(followsHost ? "Following the host's tempo. Turn off Sync to set your own."
                               : "Drag up or down, or double-click to type a tempo");
        setMouseCursor(followsHost ? juce::MouseCursor::NormalCursor : juce::MouseCursor::UpDownResizeCursor);
    }
}

void TempoReadout::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(2.0f);
    const bool isActive = ! followsHost && (isDragging || isMouseOver(true));

    g.setColour(palette::paper);
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(isActive ? palette::ruleDeep : palette::rule);
    g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);

    if (editor.isBeingEdited())
        return;

    // Number and unit are set as one centred line, the unit smaller and quieter.
    const auto number = formatValue(ValueFormat::tempo, static_cast<double>(shownTempo())).upToFirstOccurrenceOf(" ", false, false);
    const juce::String unit(followsHost ? "HOST" : "BPM");
    const auto numberFont = readoutFont(14.0f);
    const auto unitFont = labelFont(8.0f, 0.08f);
    const auto numberWidth = juce::GlyphArrangement::getStringWidth(numberFont, number) + 1.0f;
    const auto unitWidth = juce::GlyphArrangement::getStringWidth(unitFont, unit) + 1.0f;

    auto line = area.withSizeKeepingCentre(juce::jmin(area.getWidth() - 4.0f, numberWidth + 4.0f + unitWidth), area.getHeight());
    g.setFont(numberFont);
    g.setColour(followsHost ? palette::teal : palette::ink);
    g.drawText(number, line.removeFromLeft(numberWidth), juce::Justification::centredLeft, false);
    line.removeFromLeft(4.0f);
    g.setFont(unitFont);
    g.setColour(palette::label);
    g.drawText(unit, line.translated(0.0f, 1.5f), juce::Justification::centredLeft, false);
}

void TempoReadout::resized() { editor.setBounds(getLocalBounds().reduced(4)); }

void TempoReadout::mouseEnter(const juce::MouseEvent&) { repaint(); }
void TempoReadout::mouseExit(const juce::MouseEvent&) { repaint(); }

void TempoReadout::mouseDown(const juce::MouseEvent&) { dragStart = tempo; }

void TempoReadout::mouseDrag(const juce::MouseEvent& e) {
    if (followsHost && ! isDragging)
        return;
    if (! isDragging) {
        if (! e.mouseWasDraggedSinceMouseDown())
            return;
        isDragging = true;
        attachment.beginGesture();
    }
    // Whole beats by default; hold Shift for tenths.
    const auto distance = -e.getOffsetFromDragStart().toFloat().y;
    const auto next = e.mods.isShiftDown() ? dragStart + distance * 0.05f : std::round(dragStart + distance * 0.4f);
    attachment.setValueAsPartOfGesture(limited(next));
}

void TempoReadout::mouseUp(const juce::MouseEvent&) {
    if (std::exchange(isDragging, false)) {
        attachment.endGesture();
        repaint();
    }
}

void TempoReadout::mouseDoubleClick(const juce::MouseEvent&) {
    if (followsHost)
        return;
    editor.setText(formatValue(ValueFormat::tempo, static_cast<double>(tempo)).upToFirstOccurrenceOf(" ", false, false),
                   juce::dontSendNotification);
    editor.showEditor();
}

void TempoReadout::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) {
    if (followsHost || isDragging || wheel.isInertial)
        return;
    // A trackpad sends a stream of tiny movements where a wheel sends one click, so they are saved up into whole beats.
    constexpr float distancePerBeat = 0.05f;
    const auto distance = wheel.isReversed ? -wheel.deltaY : wheel.deltaY;
    wheelTravel = wheel.isSmooth ? wheelTravel + distance : std::copysign(distancePerBeat, distance);
    if (std::abs(distance) < 0.0001f || std::abs(wheelTravel) < distancePerBeat)
        return;
    const auto beat = std::copysign(1.0f, wheelTravel);
    wheelTravel = 0.0f;
    attachment.setValueAsCompleteGesture(limited(std::round(tempo) + beat));
}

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
constexpr const char* presetExtension = ".footboardpreset";
constexpr const char* presetTag = "FOOTBOARDPRESET";
constexpr int presetVersion = 1;
} // namespace

UserPresetFolder::UserPresetFolder()
    : folder(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                 .getChildFile("Audio/Presets/Will Worth/Footboard")) {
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

    // One row per voice, one digit per step, so a groove can be read and mended by hand.
    auto* groove = xml.createNewChildElement("PATTERN");
    for (int voice = 0; voice < kNumVoices; ++voice) {
        juce::String steps;
        for (const auto strength : entry.pattern[static_cast<size_t>(voice)])
            steps << static_cast<int>(strength);
        auto* element = groove->createNewChildElement("ROW");
        element->setAttribute("voice", getVoiceNames()[voice]);
        element->setAttribute("steps", steps);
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
    const auto* groove = xml->getChildByName("PATTERN");
    if (groove == nullptr)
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

    for (const auto* element : groove->getChildWithTagNameIterator("ROW")) {
        const auto voice = getVoiceNames().indexOf(element->getStringAttribute("voice"), true);
        if (voice < 0)
            continue;
        const auto steps = element->getStringAttribute("steps");
        for (int step = 0; step < juce::jmin(kMaxSteps, steps.length()); ++step)
            if (const auto digit = steps[step]; digit >= '1' && digit <= '3')
                entry.pattern[static_cast<size_t>(voice)][static_cast<size_t>(step)] = static_cast<uint8_t>(digit - '0');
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

PresetBar::PresetBar(FootboardAudioProcessor& processorToUse, juce::LookAndFeel& lookAndFeelForDialogs)
    : footboardProcessor(processorToUse), dialogLookAndFeel(lookAndFeelForDialogs), factory(describeFactoryPresets()) {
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
    if (footboardProcessor.getPattern().snapshot() != preset.pattern)
        return false;

    return std::all_of(preset.values.begin(), preset.values.end(), [this](const PresetValue& expected) {
        // Playing a groove faster doesn't make it a different one.
        if (expected.parameterID == ParamID::tempo || isTransport(expected.parameterID))
            return true;
        const auto* parameter = footboardProcessor.getAPVTS().getParameter(expected.parameterID);
        return parameter == nullptr
            || std::abs(parameter->getValue() - parameter->convertTo0to1(expected.value)) < 0.004f;
    });
}

PresetBar::Current PresetBar::findCurrent() const {
    const auto factoryIndex = footboardProcessor.getCurrentPresetIndex();
    const auto* loaded = juce::isPositiveAndBelow(factoryIndex, static_cast<int>(factory.size()))
                             ? &factory[static_cast<size_t>(factoryIndex)] : nullptr;
    const bool isFactory = loaded != nullptr && matches(*loaded);

    const auto& state = footboardProcessor.getAPVTS().state;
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
    auto& state = footboardProcessor.getAPVTS().state;
    if (name.isEmpty()) {
        state.removeProperty(userPresetKey, nullptr);
        state.removeProperty(userPresetBaseKey, nullptr);
    } else {
        state.setProperty(userPresetKey, name, nullptr);
        state.setProperty(userPresetBaseKey, footboardProcessor.getCurrentPresetIndex(), nullptr);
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
        footboardProcessor.applyPreset(id - firstFactoryId);
    }
    show();
}

void PresetBar::loadUserPreset(const PresetEntry& preset) {
    forEachPresetParameter(footboardProcessor, [&preset](juce::RangedAudioParameter& parameter) {
        // Anything the file doesn't mention falls back to its default, so a preset always sounds the same.
        const auto found = std::find_if(preset.values.begin(), preset.values.end(), [&parameter](const PresetValue& candidate) {
            return candidate.parameterID == parameter.getParameterID();
        });
        const auto value = found != preset.values.end() ? parameter.convertTo0to1(found->value) : parameter.getDefaultValue();
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost(value);
        parameter.endChangeGesture();
    });
    footboardProcessor.getPattern().loadFrom(preset.pattern);
    rememberUserPreset(preset.name);
}

// --- Saving and deleting --------------------------------------------------------
void PresetBar::askForName() {
    const auto current = findCurrent();
    const auto suggestion = current.preset == nullptr ? juce::String()
                          : current.isUser            ? current.preset->name
                                                      : current.preset->name + " variation";

    openDialog("Save user preset", "Give this groove a name.", "Save", &suggestion, [this](const juce::String& typed) {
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
    entry.pattern = footboardProcessor.getPattern().snapshot();
    forEachPresetParameter(footboardProcessor, [&entry](juce::RangedAudioParameter& parameter) {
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
    openDialog("Delete " + name + "?", "The file goes to the Trash. The groove stays loaded.", "Delete", nullptr,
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

} // namespace footboard::ui

// ---------------------------------------------------------------------------
// FootboardAudioProcessorEditor
// ---------------------------------------------------------------------------
using namespace footboard::ui;
namespace ParamID = footboard::ParamID;

FootboardAudioProcessorEditor::FootboardAudioProcessorEditor(FootboardAudioProcessor& processorToUse)
    : AudioProcessorEditor(processorToUse),
      footboardProcessor(processorToUse),
      isStandalone(juce::JUCEApplicationBase::isStandaloneApp()
                   || processorToUse.wrapperType == juce::AudioProcessor::wrapperType_Standalone),
      presetBar(processorToUse, lookAndFeel),
      tempoReadout(processorToUse.getAPVTS()),
      stage(processorToUse),
      grid(processorToUse),
      meterSelector(processorToUse.getAPVTS()),
      swing(processorToUse.getAPVTS(), ParamID::swing, "Swing", ValueFormat::percent, palette::terracotta,
            "How far the offbeats lean"),
      pocket(processorToUse.getAPVTS(), ParamID::pocket, "Pocket", ValueFormat::pocket, palette::teal,
             "Left sits behind the beat, right pushes ahead of it"),
      humanize(processorToUse.getAPVTS(), ParamID::humanize, "Humanize", ValueFormat::percent, palette::terracotta,
               "Small drifts in timing, strength and tone"),
      density(processorToUse.getAPVTS(), ParamID::density, "Density", ValueFormat::percent, palette::terracotta,
              "How much of the ghost notes comes through: low for a verse, high for a chorus"),
      tone(processorToUse.getAPVTS(), ParamID::tone, "Tone", ValueFormat::percent, palette::terracotta,
           "Dark cellar to crisp close mic"),
      room(processorToUse.getAPVTS(), ParamID::room, "Room", ValueFormat::percent, palette::teal,
           "Dry to a wooden stage"),
      wear(processorToUse.getAPVTS(), ParamID::wear, "Wear", ValueFormat::percent, palette::terracotta,
           "Clean wood to warm tape grit"),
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

    addAndMakeVisible(stage);
    addAndMakeVisible(grid);
    addAndMakeVisible(meterSelector);
    for (auto* knob : { &swing, &pocket, &humanize, &density, &tone, &room, &wear, &output })
        addAndMakeVisible(knob);

    setResizable(true, true);
    setResizeLimits(760, 520, 1260, 840);
    setSize(920, 620);
    timerCallback();
    startTimerHz(60);
}

FootboardAudioProcessorEditor::~FootboardAudioProcessorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void FootboardAudioProcessorEditor::configureTransport() {
    playButton.setTitle("Play");
    playButton.setTooltip(isStandalone ? "Start or stop the groove (space bar)" : "Start or stop the groove");
    playButton.setColour(juce::TextButton::buttonOnColourId, palette::terracotta);
    syncButton.setColour(juce::TextButton::buttonOnColourId, palette::teal);
    syncButton.setTitle("Host sync");
    syncButton.setTooltip("Follow the host's tempo and transport");
    for (auto* button : { &playButton, &syncButton }) {
        button->setClickingTogglesState(true);
        button->getProperties().set(property::latch, true);
    }

    tapButton.setTitle("Tap tempo");
    tapButton.setTooltip("Tap along to set the tempo");
    tapButton.setTriggeredOnMouseDown(true); // a tap is timed from the press, not the release
    tapButton.onClick = [this] {
        footboardProcessor.registerTapTempoMs(juce::Time::getMillisecondCounterHiRes());
        tapFlash = 1.0f;
    };

    // No button keeps the keyboard: a focused one would answer the space bar by pressing itself again.
    for (auto* button : { &playButton, &tapButton, &syncButton }) {
        button->setWantsKeyboardFocus(false);
        button->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(button);
    }

    auto& state = footboardProcessor.getAPVTS();
    playAttachment = std::make_unique<ButtonAttachment>(state, ParamID::playing, playButton);
    syncAttachment = std::make_unique<ButtonAttachment>(state, ParamID::hostSync, syncButton);

    addAndMakeVisible(tempoReadout);
    addAndMakeVisible(peakMeter);
}

// The app's window takes the keyboard for itself when it opens and whenever a dialog closes, and keys sent
// to the window never reach us. So this is also checked regularly. A text box being typed into is left alone.
void FootboardAudioProcessorEditor::claimKeyboardFocus() {
    if (! isStandalone || ! isShowing() || hasKeyboardFocus(true) || isCurrentlyBlockedByAnotherModalComponent())
        return;
    if (const auto* peer = getPeer(); peer != nullptr && peer->isFocused())
        grabKeyboardFocus();
}

void FootboardAudioProcessorEditor::togglePlaying() {
    if (auto* parameter = footboardProcessor.getAPVTS().getParameter(ParamID::playing)) {
        const bool isPlaying = parameter->getValue() >= 0.5f;
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(isPlaying ? 0.0f : 1.0f);
        parameter->endChangeGesture();
    }
}

// Only reached when no text box or dialog wanted the key.
bool FootboardAudioProcessorEditor::keyPressed(const juce::KeyPress& key) {
    if (! isStandalone || ! key.isKeyCode(juce::KeyPress::spaceKey) || key.getModifiers().isAnyModifierKeyDown())
        return false;
    // Holding the bar down repeats the key, which shouldn't stutter the groove.
    if (! std::exchange(isSpaceHeld, true))
        togglePlaying();
    return true;
}

void FootboardAudioProcessorEditor::timerCallback() {
    if (isSpaceHeld && ! juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey))
        isSpaceHeld = false;

    stage.tick();
    grid.tick();

    const auto& telemetry = footboardProcessor.getTelemetry();
    peakMeter.tick(telemetry.outPeakL.load(std::memory_order_relaxed), telemetry.outPeakR.load(std::memory_order_relaxed));
    tempoReadout.tick(telemetry.usingHostClock.load(std::memory_order_relaxed),
                      telemetry.effectiveBpm.load(std::memory_order_relaxed));

    // The host can start the groove without PLAY being pressed, and the lamp should say so.
    const bool isRunning = telemetry.isRunning.load(std::memory_order_relaxed);
    if (static_cast<bool>(playButton.getProperties()[property::pilot]) != isRunning) {
        playButton.getProperties().set(property::pilot, isRunning);
        playButton.repaint();
    }

    if (tapFlash > 0.0f) {
        tapButton.getProperties().set(property::flash, tapFlash);
        tapButton.repaint();
        tapFlash = tapFlash < 0.02f ? 0.0f : tapFlash * 0.86f;
        if (tapFlash <= 0.0f)
            tapButton.getProperties().set(property::flash, 0.0f);
    }

    // Hosts can change programs and automate parameters behind our back; ten checks a second is plenty.
    if (++frameCount >= 6) {
        frameCount = 0;
        presetBar.refresh();
        claimKeyboardFocus();
    }
}

void FootboardAudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(palette::linen);

    // The wordmark is set as large as its column allows, and ends in a printed dot.
    const juce::String wordmark("footboard");
    constexpr float largest = 29.0f, dotSize = 6.0f, dotGap = 4.0f;
    const auto available = static_cast<float>(wordmarkArea.getWidth()) - dotSize - dotGap;
    const auto natural = juce::GlyphArrangement::getStringWidth(wordmarkFont(largest), wordmark);
    const auto font = wordmarkFont(largest * juce::jmin(1.0f, available / juce::jmax(1.0f, natural)));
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
    g.drawFittedText("physical percussion & groove", taglineArea, juce::Justification::centredLeft, 1, 0.75f);

    paintBay(g, feelBay, "FEEL & POCKET");
    paintBay(g, roomBay, "ROOM & CHARACTER");
}

void FootboardAudioProcessorEditor::resized() {
    constexpr int gap = 10;
    auto area = getLocalBounds().reduced(14, 12);
    const bool isWide = getWidth() >= 880;

    // --- Header: wordmark, then presets, then transport. The preset's note has the row beneath to itself.
    auto header = area.removeFromTop(48);
    area.removeFromTop(gap);

    auto title = header.removeFromLeft(isWide ? 186 : 148);
    wordmarkArea = title.removeFromTop(28);
    title.removeFromTop(2);
    taglineArea = title;
    header.removeFromLeft(isWide ? 24 : 14);
    presetBar.setBounds(header);

    auto transport = header.removeFromTop(28);
    peakMeter.setBounds(transport.removeFromRight(isWide ? 76 : 48));
    transport.removeFromRight(10);
    tempoReadout.setBounds(transport.removeFromRight(76));
    transport.removeFromRight(3);
    syncButton.setBounds(transport.removeFromRight(66));
    transport.removeFromRight(3);
    tapButton.setBounds(transport.removeFromRight(48));
    transport.removeFromRight(3);
    playButton.setBounds(transport.removeFromRight(66));
    transport.removeFromRight(14);
    presetBar.setSelectorWidth(juce::jmin(300, transport.getWidth()));

    // --- From the bottom up; the stage takes whatever is left
    auto bays = area.removeFromBottom(juce::jlimit(104, 150, juce::roundToInt(getHeight() * 0.20)));
    area.removeFromBottom(gap);
    grid.setBounds(area.removeFromBottom(juce::jlimit(138, 226, juce::roundToInt(getHeight() * 0.268))));
    area.removeFromBottom(gap);
    stage.setBounds(area);

    // Feel is the wider of the two: it holds the meter menu as well as four knobs.
    feelBay = bays.removeFromLeft(juce::roundToInt((bays.getWidth() - gap) * 0.595));
    bays.removeFromLeft(gap);
    roomBay = bays;

    const auto contentOf = [](juce::Rectangle<int> bay) {
        return bay.reduced(10, 0).withTrimmedTop(27).withTrimmedBottom(5);
    };

    auto feel = contentOf(feelBay);
    meterSelector.setBounds(feel.removeFromLeft(isWide ? 136 : 124));
    feel.removeFromLeft(8);
    // Pocket spells its value out in words, so it gets half as much room again.
    const auto cell = feel.getWidth() * 2 / 9;
    swing.setBounds(feel.removeFromLeft(cell));
    density.setBounds(feel.removeFromRight(cell));
    humanize.setBounds(feel.removeFromRight(cell));
    pocket.setBounds(feel);

    auto character = contentOf(roomBay);
    const auto quarter = character.getWidth() / 4;
    for (auto* knob : { &tone, &room, &wear })
        knob->setBounds(character.removeFromLeft(quarter));
    output.setBounds(character);
}
