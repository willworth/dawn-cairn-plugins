#include "ResonatorEditor.h"

#include <initializer_list>
#include <vector>

using namespace skein::ui;
namespace ID = skein::ResonatorParamID;

namespace {

std::vector<PresetEntry> describeResonatorPresets() {
    std::vector<PresetEntry> entries;
    for (const auto& preset : skein::getResonatorFactoryPresets()) {
        const auto& p = preset.params;
        entries.push_back({ juce::String::fromUTF8(preset.name.c_str()),
                            juce::String::fromUTF8(preset.category.c_str()),
                            juce::String::fromUTF8(preset.note.c_str()),
                            {
                                { ID::sensitivity, p.sensitivity },
                                { ID::material, p.material },
                                { ID::brightness, p.brightness },
                                { ID::decay, p.decay },
                                { ID::body, p.body },
                                { ID::sympathy, p.sympathy },
                                { ID::harpKey, static_cast<float>(p.harpKey) },
                                { ID::harpTuning, static_cast<float>(p.harpTuning) },
                                { ID::harpOctave, static_cast<float>(p.harpOctave + 1) }, // a choice: 0 is "-1"
                                { ID::age, p.age },
                                { ID::space, p.space },
                                { ID::mix, p.mix },
                                { ID::freeze, p.freeze ? 1.0f : 0.0f },
                                { ID::outputDb, p.outputDb }
                            } });
    }
    return entries;
}

} // namespace

// ---------------------------------------------------------------------------
// CatchButton
// ---------------------------------------------------------------------------
CatchButton::CatchButton() : juce::TextButton("CATCH") {
    setTitle("Catch a new frozen halo");
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setEnabled(false);
    setTooltip("Freeze a halo first, then catch a new one");
}

void CatchButton::setReady(bool isReady) {
    if (isReady == isEnabled())
        return;
    setEnabled(isReady);
    setTooltip(isReady ? "Crossfade the frozen halo into what you are playing now"
                       : "Freeze a halo first, then catch a new one");
    repaint();
}

void CatchButton::flash() {
    glow = 1.0f;
    repaint();
}

void CatchButton::tick() {
    if (glow <= 0.0f)
        return;
    glow = juce::jmax(0.0f, glow - 0.045f); // gone in about a third of a second
    repaint();
}

void CatchButton::paintButton(juce::Graphics& g, bool isHighlighted, bool isDown) {
    constexpr float corner = 4.0f;
    const bool isReady = isEnabled();
    const bool isLifted = isReady && isHighlighted;
    const auto area = getLocalBounds().toFloat().reduced(2.0f);

    if (glow > 0.0f) {
        g.setColour(palette::amber.withAlpha(0.22f * glow));
        g.fillRoundedRectangle(area.expanded(2.0f), corner + 2.0f);
    }

    // Quieter than a lit FREEZE, so the pair reads as a state and an invitation rather than two states.
    const auto tint = isReady ? (isLifted ? 0.16f : 0.08f) : 0.0f;
    const auto base = isReady && isDown ? palette::well : palette::panel;
    g.setColour(base.interpolatedWith(palette::amber, juce::jmax(tint, 0.62f * glow)));
    g.fillRoundedRectangle(area, corner);

    const auto border = isReady ? palette::amber.withAlpha(isLifted ? 0.70f : 0.45f) : palette::hairline;
    g.setColour(border.interpolatedWith(palette::amber, glow));
    g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);

    const auto text = isReady ? palette::cream : palette::stone.withAlpha(0.45f);
    g.setFont(labelFont(10.5f, 0.14f));
    g.setColour(text.interpolatedWith(palette::ink, glow));
    g.drawText(getButtonText(), getLocalBounds().toFloat().translated(0.0f, isReady && isDown ? 0.75f : 0.0f),
               juce::Justification::centred, false);
}

// ---------------------------------------------------------------------------
// SkeinResonatorEditor
// ---------------------------------------------------------------------------
SkeinResonatorEditor::SkeinResonatorEditor(SkeinResonatorProcessor& processorToUse)
    : AudioProcessorEditor(processorToUse),
      resonatorProcessor(processorToUse),
      presetBar({ processorToUse.getAPVTS(), "Skein Resonator", describeResonatorPresets(),
                  [&processorToUse] { return processorToUse.getCurrentPresetIndex(); },
                  [&processorToUse](int index) { processorToUse.applyPreset(index); } },
                lookAndFeel),
      viewport(processorToUse.getAPVTS(), processorToUse.getTelemetry(),
               [&processorToUse](int index, float velocity) { processorToUse.pushUiStrumHarpString(index, velocity); },
               ID::material, ID::sympathy, ID::age, true),
      sensitivity(processorToUse.getAPVTS(), ID::sensitivity, "Sensitivity", ValueFormat::percent, palette::amber),
      body(processorToUse.getAPVTS(), ID::body, "Body", ValueFormat::percent, palette::amber),
      brightness(processorToUse.getAPVTS(), ID::brightness, "Brightness", ValueFormat::percent, palette::amber),
      decay(processorToUse.getAPVTS(), ID::decay, "Decay", ValueFormat::seconds, palette::amber),
      material(processorToUse.getAPVTS(), ID::material, "Material", ValueFormat::material, palette::amber),
      sympathy(processorToUse.getAPVTS(), ID::sympathy, "Sympathy", ValueFormat::percent, palette::verdigris),
      age(processorToUse.getAPVTS(), ID::age, "Age", ValueFormat::percent, palette::amber),
      space(processorToUse.getAPVTS(), ID::space, "Space", ValueFormat::percent, palette::amber),
      mix(processorToUse.getAPVTS(), ID::mix, "Mix", ValueFormat::percent, palette::verdigris),
      output(processorToUse.getAPVTS(), ID::outputDb, "Output", ValueFormat::decibels, palette::amber),
      harpSelectors(processorToUse.getAPVTS(), ID::harpKey, ID::harpTuning, ID::harpOctave) {
    applyTooltipColours(lookAndFeel);
    setLookAndFeel(&lookAndFeel);
    setOpaque(true);

    addAndMakeVisible(presetBar);

    freezeButton.setTitle("Freeze the ringing halo");
    freezeButton.setClickingTogglesState(true);
    freezeButton.getProperties().set(property::latch, true);
    freezeButton.setWantsKeyboardFocus(false);
    freezeButton.setMouseClickGrabsKeyboardFocus(false);
    addAndMakeVisible(freezeButton);
    freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        resonatorProcessor.getAPVTS(), ID::freeze, freezeButton);

    catchButton.onClick = [this] {
        resonatorProcessor.pushUiCatchFreeze();
        catchButton.flash();
    };
    addAndMakeVisible(catchButton);

    addAndMakeVisible(inputMeter);
    addAndMakeVisible(outputMeter);
    addAndMakeVisible(viewport);

    for (auto* knob : { &sensitivity, &body, &brightness, &decay, &material, &sympathy, &age, &space, &mix, &output })
        addAndMakeVisible(knob);

    addAndMakeVisible(harpSelectors);

    setResizable(true, true);
    setResizeLimits(720, 450, 1180, 720);
    setSize(860, 520);
    timerCallback();
    startTimerHz(60);
}

SkeinResonatorEditor::~SkeinResonatorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void SkeinResonatorEditor::timerCallback() {
    const auto& telemetry = resonatorProcessor.getTelemetry();

    harpSelectors.tick();
    viewport.setTrackedPitch(harpSelectors.isShadow(), resonatorProcessor.getTrackedMidiNote(),
                             resonatorProcessor.getTrackedConfidence());
    viewport.tick();

    // The sustain pedal can hold the halo without touching the button.
    catchButton.setReady(freezeButton.getToggleState() || telemetry.droneActive.load(std::memory_order_relaxed));
    catchButton.tick();

    inputMeter.tick(resonatorProcessor.getInputPeakL(), resonatorProcessor.getInputPeakR());
    outputMeter.tick(telemetry.outPeakL.load(std::memory_order_relaxed), telemetry.outPeakR.load(std::memory_order_relaxed));

    if (++frameCount >= 6) {
        frameCount = 0;
        presetBar.refresh();
    }
}

void SkeinResonatorEditor::paint(juce::Graphics& g) {
    g.fillAll(palette::chassis);

    g.setFont(wordmarkFont(24.0f));
    g.setColour(palette::ink);
    g.drawText("SKEIN", wordmarkArea, juce::Justification::centredLeft, false);
    g.setFont(labelFont(9.5f, 0.30f));
    g.setColour(palette::verdigris);
    g.drawText("RESONATOR", subtitleArea, juce::Justification::centredLeft, false);

    g.setFont(labelFont(9.0f, 0.14f));
    g.setColour(palette::stone);
    g.drawText("IN", inputCaptionArea, juce::Justification::centredLeft, false);
    g.drawText("OUT", outputCaptionArea, juce::Justification::centredLeft, false);

    paintBay(g, inputBay, "INPUT & BODY");
    paintBay(g, materialBay, "MATERIAL");
    paintBay(g, sympathyBay, "SYMPATHY & MIX");
}

void SkeinResonatorEditor::resized() {
    constexpr int gap = 10;
    auto area = getLocalBounds().reduced(14, 12);

    // --- Header
    auto header = area.removeFromTop(48);
    area.removeFromTop(gap);

    auto title = header.removeFromLeft(136);
    subtitleArea = title.removeFromBottom(15).translated(1, 0);
    wordmarkArea = title;

    auto controls = header.removeFromRight(266);
    auto meters = controls.removeFromRight(98).withSizeKeepingCentre(98, 40);
    const auto placeMeter = [](juce::Rectangle<int> row, juce::Rectangle<int>& caption, PeakMeter& meter) {
        caption = row.removeFromLeft(28);
        meter.setBounds(row);
    };
    placeMeter(meters.removeFromTop(20), inputCaptionArea, inputMeter);
    placeMeter(meters, outputCaptionArea, outputMeter);
    controls.removeFromRight(14);
    controls = controls.withSizeKeepingCentre(controls.getWidth(), 30);
    catchButton.setBounds(controls.removeFromRight(64));
    controls.removeFromRight(4);
    freezeButton.setBounds(controls);
    header.removeFromRight(16);
    presetBar.setBounds(header);

    // --- Lower half, from the bottom up; the harp takes whatever is left
    auto bays = area.removeFromBottom(juce::jlimit(166, 250, juce::roundToInt(getHeight() * 0.345)));
    area.removeFromBottom(gap);
    viewport.setBounds(area);

    const auto baysWidth = bays.getWidth() - gap * 2;
    inputBay = bays.removeFromLeft(juce::roundToInt(baysWidth * 0.26));
    bays.removeFromLeft(gap);
    sympathyBay = bays.removeFromRight(juce::roundToInt(baysWidth * 0.49));
    bays.removeFromRight(gap);
    materialBay = bays;

    const auto contentOf = [](juce::Rectangle<int> bay) { return bay.reduced(10, 0).withTrimmedTop(28).withTrimmedBottom(6); };
    const auto placeRow = [](juce::Rectangle<int> row, int cellWidth, std::initializer_list<ParameterKnob*> knobs) {
        for (auto* knob : knobs)
            knob->setBounds(row.removeFromLeft(cellWidth));
    };

    // Input: how hard the playing drives the harp and its box, then how the strings answer
    auto content = contentOf(inputBay);
    auto cell = content.getWidth() / 2;
    placeRow(content.removeFromTop(content.getHeight() / 2), cell, { &sensitivity, &body });
    placeRow(content, cell, { &brightness, &decay });

    material.setBounds(contentOf(materialBay));

    // Sympathy: the menus sit directly beneath the knob that brings them to life, with Output under Mix
    content = contentOf(sympathyBay);
    cell = content.getWidth() / 4;
    placeRow(content.removeFromTop(content.getHeight() / 2), cell, { &sympathy, &age, &space, &mix });
    output.setBounds(content.withTrimmedLeft(cell * 3).withWidth(cell));
    content = content.withWidth(cell * 3 - 8);
    harpSelectors.setBounds(content.withSizeKeepingCentre(content.getWidth(), HarpSelectors::preferredHeight));
}
