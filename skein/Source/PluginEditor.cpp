#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

using namespace skein::ui;
namespace ParamID = skein::ParamID;

namespace {

std::vector<PresetEntry> describeFactoryPresets() {
    std::vector<PresetEntry> entries;
    for (const auto& preset : skein::getFactoryPresets()) {
        const auto& p = preset.params;
        entries.push_back({ juce::String::fromUTF8(preset.name.c_str()),
                            juce::String::fromUTF8(preset.category.c_str()),
                            juce::String::fromUTF8(preset.note.c_str()),
                            {
                                { ParamID::bow, p.bow },
                                { ParamID::strike, p.strike },
                                { ParamID::pluck, p.pluck },
                                { ParamID::position, p.position },
                                { ParamID::attack, p.attack },
                                { ParamID::material, p.material },
                                { ParamID::brightness, p.brightness },
                                { ParamID::decay, p.decay },
                                { ParamID::body, p.body },
                                { ParamID::sympathy, p.sympathy },
                                { ParamID::harpKey, static_cast<float>(p.harpKey) },
                                { ParamID::harpTuning, static_cast<float>(p.harpTuning) },
                                { ParamID::harpOctave, static_cast<float>(p.harpOctave + 1) }, // a choice: 0 is "-1"
                                { ParamID::age, p.age },
                                { ParamID::space, p.space },
                                { ParamID::drone, p.drone ? 1.0f : 0.0f },
                                { ParamID::outputDb, p.outputDb }
                            } });
    }
    return entries;
}

} // namespace

// ---------------------------------------------------------------------------
// SympatheticViewport, wired to the instrument
// ---------------------------------------------------------------------------
SympatheticViewport::SympatheticViewport(SkeinAudioProcessor& processor)
    : SympatheticViewport(processor.getAPVTS(), processor.getTelemetry(),
                          [&processor](int index, float velocity) { processor.pushUiStrumHarpString(index, velocity); },
                          ParamID::material, ParamID::sympathy, ParamID::age) {}

// ---------------------------------------------------------------------------
// KeyStrip
// ---------------------------------------------------------------------------
KeyStrip::KeyStrip(SkeinAudioProcessor& processorToUse) : processor(processorToUse) {
    for (int i = 0; i < numKeys; ++i)
        keys[static_cast<size_t>(i)].isAccidental = juce::MidiMessage::isMidiNoteBlack(firstNote + i);

    setTitle("Keyboard, D3 to A4");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

KeyStrip::~KeyStrip() {
    holdKey(-1, 0.0f); // never leave a note sounding when the window closes mid-press
}

void KeyStrip::visibilityChanged() {
    if (! isVisible())
        holdKey(-1, 0.0f);
}

void KeyStrip::tick() {
    const auto& telemetry = processor.getTelemetry();

    std::array<float, static_cast<size_t>(numKeys)> energies {};
    for (size_t voice = 0; voice < telemetry.voiceEnergy.size(); ++voice) {
        const auto energy = telemetry.voiceEnergy[voice].load(std::memory_order_relaxed);
        const auto midi = telemetry.voiceMidi[voice].load(std::memory_order_relaxed);
        if (! (std::isfinite(energy) && std::isfinite(midi)) || energy <= 0.0f)
            continue;
        const auto key = juce::roundToInt(midi) - firstNote;
        if (juce::isPositiveAndBelow(key, numKeys)) {
            auto& slot = energies[static_cast<size_t>(key)];
            slot = juce::jmax(slot, energy);
        }
    }

    std::array<bool, static_cast<size_t>(numKeys)> strung {};
    for (const auto& midi : telemetry.harpMidi) {
        const auto key = midi.load(std::memory_order_relaxed) - firstNote;
        if (juce::isPositiveAndBelow(key, numKeys))
            strung[static_cast<size_t>(key)] = true;
    }

    bool changed = false;
    for (size_t i = 0; i < keys.size(); ++i) {
        auto& key = keys[i];
        const auto target = 1.0f - std::exp(-4.0f * energies[i]);
        const auto difference = target - key.glow;
        if (std::abs(difference) > 0.002f) {
            key.glow += difference * (difference > 0.0f ? 0.45f : 0.12f);
            changed = true;
        }
        if (key.isStrung != strung[i]) {
            key.isStrung = strung[i];
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void KeyStrip::resized() {
    const auto numNaturals = std::count_if(keys.begin(), keys.end(), [](const Key& key) { return ! key.isAccidental; });
    const auto area = getLocalBounds().toFloat();
    const auto naturalWidth = area.getWidth() / static_cast<float>(numNaturals);
    const auto accidentalWidth = naturalWidth * 0.56f;

    auto x = area.getX();
    for (auto& key : keys) {
        if (key.isAccidental) {
            key.bounds = { x - accidentalWidth * 0.5f, area.getY(), accidentalWidth, area.getHeight() * 0.56f };
        } else {
            key.bounds = { x, area.getY(), naturalWidth, area.getHeight() };
            x += naturalWidth;
        }
    }
}

int KeyStrip::keyAt(juce::Point<float> point) const noexcept {
    for (const bool wantsAccidental : { true, false })
        for (int i = 0; i < numKeys; ++i)
            if (const auto& key = keys[static_cast<size_t>(i)];
                key.isAccidental == wantsAccidental && key.bounds.contains(point))
                return i;
    return -1;
}

// Playing nearer the front edge of a key is louder, as on a real one.
float KeyStrip::velocityAt(int key, juce::Point<float> point) const noexcept {
    if (key < 0)
        return 0.0f;
    const auto& bounds = keys[static_cast<size_t>(key)].bounds;
    return juce::jmap(juce::jlimit(0.0f, 1.0f, (point.y - bounds.getY()) / bounds.getHeight()), 0.42f, 0.95f);
}

void KeyStrip::holdKey(int key, float velocity) {
    if (key == heldKey)
        return;
    if (heldKey >= 0)
        processor.pushUiNoteOff(firstNote + heldKey);
    heldKey = key;
    if (heldKey >= 0)
        processor.pushUiNoteOn(firstNote + heldKey, velocity);
    repaint();
}

void KeyStrip::setHovered(int key) {
    if (hoveredKey != key) {
        hoveredKey = key;
        repaint();
    }
}

void KeyStrip::mouseMove(const juce::MouseEvent& e) { setHovered(keyAt(e.position)); }
void KeyStrip::mouseExit(const juce::MouseEvent&) { setHovered(-1); }

void KeyStrip::mouseDown(const juce::MouseEvent& e) {
    const auto key = keyAt(e.position);
    holdKey(key, velocityAt(key, e.position));
}

void KeyStrip::mouseDrag(const juce::MouseEvent& e) {
    const auto key = keyAt(e.position);
    holdKey(key, velocityAt(key, e.position));
    setHovered(key);
}

void KeyStrip::mouseUp(const juce::MouseEvent&) { holdKey(-1, 0.0f); }

void KeyStrip::paint(juce::Graphics& g) {
    juce::Path strip;
    strip.addRoundedRectangle(getLocalBounds().toFloat(), 5.0f);
    g.reduceClipRegion(strip);
    g.fillAll(palette::well);

    for (int i = 0; i < numKeys; ++i)
        if (! keys[static_cast<size_t>(i)].isAccidental)
            paintNatural(g, i);
    for (int i = 0; i < numKeys; ++i)
        if (keys[static_cast<size_t>(i)].isAccidental)
            paintAccidental(g, i);

    // Shadow cast by the rail above
    g.setGradientFill({ juce::Colours::black.withAlpha(0.45f), 0.0f, 0.0f,
                        juce::Colours::transparentBlack, 0.0f, 7.0f, false });
    g.fillRect(0, 0, getWidth(), 7);
}

void KeyStrip::paintNatural(juce::Graphics& g, int index) const {
    const auto& key = keys[static_cast<size_t>(index)];
    const bool isHeld = index == heldKey;
    const auto face = key.bounds.reduced(0.75f, 0.0f).withTrimmedBottom(isHeld ? 0.0f : 1.5f);

    auto top = juce::Colour(0xff25201b);
    auto bottom = juce::Colour(0xff302a24);
    if (isHeld || index == hoveredKey) {
        top = top.brighter(isHeld ? 0.02f : 0.06f);
        bottom = bottom.brighter(isHeld ? 0.04f : 0.10f);
    }
    g.setGradientFill({ top, 0.0f, face.getY(), bottom, 0.0f, face.getBottom(), false });
    g.fillRoundedRectangle(face, 2.5f);

    if (key.glow > 0.003f) {
        g.setGradientFill({ palette::amber.withAlpha(0.52f * key.glow), 0.0f, face.getBottom(),
                            palette::amber.withAlpha(0.03f * key.glow), 0.0f, face.getY(), false });
        g.fillRoundedRectangle(face, 2.5f);
    }

    g.setColour((isHeld ? palette::amber : palette::cream).withAlpha(isHeld ? 0.65f : 0.10f));
    g.fillRect(face.reduced(2.5f, 0.0f).removeFromBottom(1.0f));

    const auto label = face.withTop(face.getBottom() - 17.0f).withTrimmedBottom(3.0f);
    const auto name = juce::MidiMessage::getMidiNoteName(firstNote + index, true, true, 4);
    g.setFont(labelFont(9.0f, 0.04f));
    g.setColour(palette::stone.interpolatedWith(palette::ink, juce::jmin(1.0f, key.glow * 1.5f)));
    g.drawText(name, label, juce::Justification::centred, false);

    if (key.isStrung) {
        g.setColour(palette::verdigris);
        g.fillEllipse(juce::Rectangle<float>(3.6f, 3.6f).withCentre({ label.getCentreX() + 14.0f, label.getCentreY() }));
    }
}

void KeyStrip::paintAccidental(juce::Graphics& g, int index) const {
    const auto& key = keys[static_cast<size_t>(index)];
    const bool isHeld = index == heldKey;

    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(key.bounds.translated(0.0f, isHeld ? 0.8f : 2.2f), 2.5f);

    const auto face = key.bounds.withTrimmedBottom(isHeld ? 0.0f : 1.5f);
    const auto tint = [&](juce::Colour colour) {
        if (index == hoveredKey && ! isHeld)
            colour = colour.brighter(0.08f);
        return colour.interpolatedWith(palette::amber, key.glow * 0.75f);
    };
    g.setGradientFill({ tint(juce::Colour(0xffa89a82)), 0.0f, face.getY(),
                        tint(juce::Colour(0xffd6cab4)), 0.0f, face.getBottom(), false });
    g.fillRoundedRectangle(face, 2.5f);
    g.setColour(palette::ink.withAlpha(0.45f));
    g.fillRect(face.reduced(3.0f, 0.0f).removeFromBottom(1.0f));

    if (key.isStrung) {
        g.setColour(palette::verdigris.darker(0.55f));
        g.fillEllipse(juce::Rectangle<float>(3.8f, 3.8f).withCentre({ face.getCentreX(), face.getBottom() - 7.0f }));
    }
}

// ---------------------------------------------------------------------------
// SkeinAudioProcessorEditor
// ---------------------------------------------------------------------------
SkeinAudioProcessorEditor::SkeinAudioProcessorEditor(SkeinAudioProcessor& processorToUse)
    : AudioProcessorEditor(processorToUse),
      skeinProcessor(processorToUse),
      presetBar({ processorToUse.getAPVTS(), "Skein", describeFactoryPresets(),
                  [&processorToUse] { return processorToUse.getCurrentPresetIndex(); },
                  [&processorToUse](int index) { processorToUse.applyPreset(index); } },
                lookAndFeel),
      viewport(processorToUse),
      bow(processorToUse.getAPVTS(), ParamID::bow, "Bow", ValueFormat::percent, palette::amber),
      strike(processorToUse.getAPVTS(), ParamID::strike, "Strike", ValueFormat::percent, palette::amber),
      pluck(processorToUse.getAPVTS(), ParamID::pluck, "Pluck", ValueFormat::percent, palette::amber),
      position(processorToUse.getAPVTS(), ParamID::position, "Position", ValueFormat::percent, palette::amber),
      attack(processorToUse.getAPVTS(), ParamID::attack, "Attack", ValueFormat::seconds, palette::amber),
      material(processorToUse.getAPVTS(), ParamID::material, "Material", ValueFormat::material, palette::amber),
      brightness(processorToUse.getAPVTS(), ParamID::brightness, "Brightness", ValueFormat::percent, palette::amber),
      decay(processorToUse.getAPVTS(), ParamID::decay, "Decay", ValueFormat::seconds, palette::amber),
      body(processorToUse.getAPVTS(), ParamID::body, "Body", ValueFormat::percent, palette::amber),
      sympathy(processorToUse.getAPVTS(), ParamID::sympathy, "Sympathy", ValueFormat::percent, palette::verdigris),
      age(processorToUse.getAPVTS(), ParamID::age, "Age", ValueFormat::percent, palette::amber),
      space(processorToUse.getAPVTS(), ParamID::space, "Space", ValueFormat::percent, palette::amber),
      output(processorToUse.getAPVTS(), ParamID::outputDb, "Output", ValueFormat::decibels, palette::amber),
      harpSelectors(processorToUse.getAPVTS(), ParamID::harpKey, ParamID::harpTuning, ParamID::harpOctave),
      keyStrip(processorToUse) {
    applyTooltipColours(lookAndFeel);
    setLookAndFeel(&lookAndFeel);
    setOpaque(true);

    configureHeader();
    addAndMakeVisible(viewport);

    for (auto* knob : { &bow, &strike, &pluck, &position, &attack, &material, &brightness, &decay, &body,
                        &sympathy, &age, &space, &output })
        addAndMakeVisible(knob);

    addAndMakeVisible(harpSelectors);
    addAndMakeVisible(keyStrip);

    setResizable(true, true);
    setResizeLimits(760, 510, 1240, 840);
    setSize(900, 600);
    timerCallback();
    startTimerHz(60);
}

SkeinAudioProcessorEditor::~SkeinAudioProcessorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void SkeinAudioProcessorEditor::configureHeader() {
    auditionButton.setTitle("Audition chord");
    auditionButton.onClick = [this] { skeinProcessor.pushUiAuditionChord(); };

    droneButton.setTitle("Drone latch");
    droneButton.setClickingTogglesState(true);
    droneButton.getProperties().set(property::latch, true);
    droneAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        skeinProcessor.getAPVTS(), ParamID::drone, droneButton);

    // Leave the computer keyboard to the host, for musical typing and transport.
    for (auto* button : { &auditionButton, &droneButton }) {
        button->setWantsKeyboardFocus(false);
        button->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(button);
    }

    addAndMakeVisible(presetBar);
    addAndMakeVisible(meter);
}

void SkeinAudioProcessorEditor::timerCallback() {
    viewport.tick();
    keyStrip.tick();
    harpSelectors.tick();

    const auto& telemetry = skeinProcessor.getTelemetry();
    meter.tick(telemetry.outPeakL.load(std::memory_order_relaxed), telemetry.outPeakR.load(std::memory_order_relaxed));

    // Hosts can change programs and automate parameters behind our back; ten checks a second is plenty.
    if (++frameCount >= 6) {
        frameCount = 0;
        presetBar.refresh();
    }
}

void SkeinAudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(palette::chassis);

    g.setFont(wordmarkFont(24.0f));
    g.setColour(palette::ink);
    g.drawText("SKEIN", wordmarkArea, juce::Justification::centredLeft, false);

    paintBay(g, exciterBay, "EXCITER");
    paintBay(g, materialBay, "MATERIAL & BODY");
    paintBay(g, sympathyBay, "SYMPATHY & SPACE");
}

void SkeinAudioProcessorEditor::resized() {
    constexpr int gap = 10;
    auto area = getLocalBounds().reduced(14, 12);

    // --- Header
    auto header = area.removeFromTop(48);
    area.removeFromTop(gap);
    wordmarkArea = header.removeFromLeft(148);

    auto controls = header.removeFromRight(276);
    controls = controls.withSizeKeepingCentre(controls.getWidth(), 30);
    meter.setBounds(controls.removeFromRight(76));
    controls.removeFromRight(12);
    droneButton.setBounds(controls.removeFromRight(84));
    controls.removeFromRight(6);
    auditionButton.setBounds(controls);
    header.removeFromRight(16);
    presetBar.setBounds(header);

    // --- Lower half, from the bottom up; the harp takes whatever is left
    keyStrip.setBounds(area.removeFromBottom(juce::jlimit(44, 72, juce::roundToInt(getHeight() * 0.088))));
    area.removeFromBottom(gap);
    auto bays = area.removeFromBottom(juce::jlimit(168, 256, juce::roundToInt(getHeight() * 0.315)));
    area.removeFromBottom(gap);
    viewport.setBounds(area);

    // Sympathy is the widest: its lower row holds three menus as well as a knob.
    const auto baysWidth = bays.getWidth() - gap * 2;
    exciterBay = bays.removeFromLeft(juce::roundToInt(baysWidth * 0.238));
    bays.removeFromLeft(gap);
    sympathyBay = bays.removeFromRight(juce::roundToInt(baysWidth * 0.437));
    bays.removeFromRight(gap);
    materialBay = bays;

    const auto contentOf = [](juce::Rectangle<int> bay) { return bay.reduced(10, 0).withTrimmedTop(28).withTrimmedBottom(6); };
    const auto placeRow = [](juce::Rectangle<int> row, int cellWidth, std::initializer_list<ParameterKnob*> knobs) {
        row = row.withSizeKeepingCentre(cellWidth * static_cast<int>(knobs.size()), row.getHeight());
        for (auto* knob : knobs)
            knob->setBounds(row.removeFromLeft(cellWidth));
    };

    // Exciter: the three ways of sounding the string, then where and how fast
    auto content = contentOf(exciterBay);
    auto cell = content.getWidth() / 3;
    auto topRow = content.removeFromTop(content.getHeight() / 2);
    placeRow(topRow, cell, { &bow, &strike, &pluck });
    placeRow(content, juce::jmax(cell, 60), { &position, &attack });

    // Material: one large dial, three that shape it
    content = contentOf(materialBay);
    material.setBounds(content.removeFromLeft(juce::roundToInt(content.getWidth() * 0.60)));
    cell = content.getWidth() / 2;
    topRow = content.removeFromTop(content.getHeight() / 2);
    placeRow(topRow, content.getWidth(), { &brightness });
    placeRow(content, cell, { &decay, &body });

    // Sympathy: the knobs run from edge to edge, so Output lines up beneath Space and the menus get the rest
    content = contentOf(sympathyBay);
    cell = juce::jmax(60, juce::roundToInt(content.getWidth() * 0.20));
    topRow = content.removeFromTop(content.getHeight() / 2);
    sympathy.setBounds(topRow.removeFromLeft(cell));
    space.setBounds(topRow.removeFromRight(cell));
    age.setBounds(topRow.withSizeKeepingCentre(cell, topRow.getHeight()));
    output.setBounds(content.removeFromRight(cell));
    content.removeFromRight(8);
    harpSelectors.setBounds(content.withSizeKeepingCentre(content.getWidth(), HarpSelectors::preferredHeight));
}
