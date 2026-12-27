#pragma once

#include "FootboardLookAndFeel.h"
#include "PluginProcessor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace footboard::ui {

// ---------------------------------------------------------------------------
// Found-object drawings, in a 100 x 100 box
// ---------------------------------------------------------------------------
struct ObjectIcon {
    juce::Path body;   // filled, then outlined
    juce::Path detail; // outlined only
    juce::Path solid;  // filled in the line colour
};

inline ObjectIcon makeObjectIcon(VoiceId voice) {
    ObjectIcon icon;
    auto& body = icon.body;
    auto& detail = icon.detail;

    const auto line = [&detail](float x1, float y1, float x2, float y2) {
        detail.startNewSubPath(x1, y1);
        detail.lineTo(x2, y2);
    };

    switch (voice) {
        case VoiceId::Stomp: // a boot above a floorboard
            body.startNewSubPath(32.0f, 8.0f);
            body.lineTo(58.0f, 8.0f);
            body.lineTo(58.0f, 38.0f);
            body.cubicTo(60.0f, 50.0f, 88.0f, 46.0f, 90.0f, 66.0f);
            body.lineTo(90.0f, 71.0f);
            body.lineTo(52.0f, 71.0f);
            body.lineTo(52.0f, 78.0f);
            body.lineTo(32.0f, 78.0f);
            body.closeSubPath();
            line(32.0f, 20.0f, 58.0f, 20.0f);
            line(32.0f, 66.0f, 88.0f, 66.0f);
            detail.addRoundedRectangle(4.0f, 86.0f, 92.0f, 9.0f, 1.5f);
            line(62.0f, 86.0f, 62.0f, 95.0f);
            break;

        case VoiceId::Brush: // two wire brushes, crossed
            for (const bool isMirrored : { false, true }) {
                const auto x = [isMirrored](float value) { return isMirrored ? 100.0f - value : value; };
                juce::Path handle;
                handle.startNewSubPath(x(14.0f), 92.0f);
                handle.lineTo(x(43.0f), 57.0f);
                juce::Path thick;
                roundStroke(6.0f).createStrokedPath(thick, handle);
                body.addPath(thick);
                for (int i = 0; i < 5; ++i) {
                    const auto angle = 0.70f + (static_cast<float>(i) - 2.0f) * 0.15f;
                    line(x(47.0f), 52.0f, x(47.0f + std::sin(angle) * 54.0f), 52.0f - std::cos(angle) * 54.0f);
                }
            }
            break;

        case VoiceId::Box: // a suitcase with worn corners
            body.addRoundedRectangle(8.0f, 30.0f, 84.0f, 54.0f, 6.0f);
            detail.startNewSubPath(36.0f, 30.0f);
            detail.lineTo(36.0f, 23.0f);
            detail.quadraticTo(36.0f, 16.0f, 43.0f, 16.0f);
            detail.lineTo(57.0f, 16.0f);
            detail.quadraticTo(64.0f, 16.0f, 64.0f, 23.0f);
            detail.lineTo(64.0f, 30.0f);
            for (const float x : { 8.0f, 92.0f }) {
                const auto inner = x < 50.0f ? 25.0f : 75.0f;
                for (const float y : { 30.0f, 84.0f }) {
                    const auto along = y < 50.0f ? 46.0f : 68.0f;
                    detail.startNewSubPath(x, along);
                    detail.quadraticTo(inner, along, inner, y);
                }
            }
            line(32.0f, 57.0f, 43.0f, 57.0f);
            line(57.0f, 57.0f, 68.0f, 57.0f);
            detail.addRoundedRectangle(43.0f, 51.0f, 14.0f, 12.0f, 2.0f);
            break;

        case VoiceId::Block: // a slit oak block
            body.startNewSubPath(6.0f, 44.0f);
            body.lineTo(25.0f, 25.0f);
            body.lineTo(94.0f, 25.0f);
            body.lineTo(94.0f, 61.0f);
            body.lineTo(75.0f, 81.0f);
            body.lineTo(6.0f, 81.0f);
            body.closeSubPath();
            detail.startNewSubPath(6.0f, 44.0f);
            detail.lineTo(75.0f, 44.0f);
            detail.lineTo(94.0f, 25.0f);
            line(75.0f, 44.0f, 75.0f, 81.0f);
            detail.addRoundedRectangle(15.0f, 58.0f, 50.0f, 8.0f, 4.0f);
            break;

        case VoiceId::Jingle: // a tambourine ring and its brass
            detail.addEllipse(12.0f, 12.0f, 76.0f, 76.0f);
            detail.addEllipse(25.0f, 25.0f, 50.0f, 50.0f);
            for (int i = 0; i < 6; ++i) {
                const auto angle = juce::MathConstants<float>::twoPi * static_cast<float>(i) / 6.0f;
                juce::Path disc;
                disc.addEllipse(-9.0f, -3.4f, 18.0f, 6.8f);
                icon.solid.addPath(disc, juce::AffineTransform::translation(0.0f, -31.5f)
                                             .rotated(angle).translated(50.0f, 50.0f));
            }
            break;

        case VoiceId::Shaker: { // a tin of rice, mid-shake
            body.startNewSubPath(28.0f, 24.0f);
            body.lineTo(28.0f, 78.0f);
            body.cubicTo(28.0f, 90.0f, 72.0f, 90.0f, 72.0f, 78.0f);
            body.lineTo(72.0f, 24.0f);
            body.cubicTo(72.0f, 12.0f, 28.0f, 12.0f, 28.0f, 24.0f);
            body.closeSubPath();
            detail.startNewSubPath(28.0f, 24.0f);
            detail.cubicTo(28.0f, 36.0f, 72.0f, 36.0f, 72.0f, 24.0f);
            for (const auto& [x, y] : { std::pair { 40.0f, 58.0f }, { 51.0f, 52.0f }, { 60.0f, 61.0f },
                                        { 46.0f, 70.0f }, { 57.0f, 74.0f } })
                icon.solid.addEllipse(x - 2.4f, y - 2.4f, 4.8f, 4.8f);
            const auto tilt = juce::AffineTransform::rotation(0.28f, 50.0f, 50.0f);
            body.applyTransform(tilt);
            detail.applyTransform(tilt);
            icon.solid.applyTransform(tilt);
            detail.startNewSubPath(10.0f, 34.0f);
            detail.quadraticTo(4.0f, 48.0f, 8.0f, 62.0f);
            detail.startNewSubPath(92.0f, 38.0f);
            detail.quadraticTo(97.0f, 52.0f, 92.0f, 66.0f);
            break;
        }
    }
    return icon;
}

// ---------------------------------------------------------------------------
// ObjectPad: one thing to hit, and how loud it sits in the groove
// ---------------------------------------------------------------------------
class ObjectPad final : public juce::Component {
public:
    ObjectPad(FootboardAudioProcessor& processorToUse, int voiceIndex, const char* levelID)
        : footboardProcessor(processorToUse),
          voice(voiceIndex),
          name(getVoiceNames()[voiceIndex].toUpperCase()),
          noteName(juce::MidiMessage::getMidiNoteName(kVoicePrimaryMidi[static_cast<size_t>(voiceIndex)], true, true, 3)),
          icon(makeObjectIcon(static_cast<VoiceId>(voiceIndex))) {
        setTitle(getVoiceNames()[voiceIndex]);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);

        level.setSliderStyle(juce::Slider::LinearHorizontal);
        level.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        level.setSliderSnapsToMousePosition(false); // a click on so short a fader shouldn't throw the balance
        level.setRepaintsOnMouseActivity(true);
        level.setWantsKeyboardFocus(false);
        level.setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        level.setTitle(getVoiceNames()[voiceIndex] + " level");
        addAndMakeVisible(level);

        auto& state = processorToUse.getAPVTS();
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(state, levelID, level);
        if (const auto* parameter = state.getParameter(levelID))
            level.setDoubleClickReturnValue(true, static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue())));
        level.onValueChange = [this] { repaint(); };
    }

    void tick() {
        const auto energy = footboardProcessor.getTelemetry().voiceEnergy[static_cast<size_t>(voice)].load(std::memory_order_relaxed);
        press = press < 0.01f ? 0.0f : press * 0.84f;
        const auto target = juce::jmax(energyToGlow(energy), press);
        const auto difference = target - glow;
        const bool isAdjusting = level.isMouseOverOrDragging();
        if (std::abs(difference) > 0.003f) {
            glow += difference * (difference > 0.0f ? 0.65f : 0.18f);
            repaint();
        }
        if (isAdjusting != wasAdjusting) {
            wasAdjusting = isAdjusting;
            repaint();
        }
    }

    void resized() override {
        auto area = getLocalBounds().reduced(8, 6);
        level.setBounds(area.removeFromBottom(13).expanded(3, 0));
        area.removeFromBottom(3);
        const auto side = juce::jmin(area.getHeight(), area.getWidth() / 2, 66);
        iconArea = area.removeFromLeft(side).withSizeKeepingCentre(side, side).toFloat();
        area.removeFromLeft(8);
        textArea = area.withSizeKeepingCentre(area.getWidth(), 28);
    }

    void paint(juce::Graphics& g) override {
        const auto card = getLocalBounds().toFloat().reduced(1.0f);
        constexpr float corner = 5.0f;
        const auto hover = isMouseOver() ? 0.05f : 0.0f;

        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(card.translated(0.0f, 1.0f), corner);
        g.setGradientFill({ inlay::slateLit.brighter(hover), 0.0f, card.getY(),
                            inlay::slate.brighter(0.04f + hover), 0.0f, card.getBottom(), false });
        g.fillRoundedRectangle(card, corner);

        if (glow > 0.004f) {
            const auto centre = iconArea.getCentre();
            const auto reach = card.getWidth() * 0.62f;
            juce::ColourGradient halo(inlay::vermilion.withAlpha(0.50f * glow), centre.x, centre.y,
                                      inlay::vermilion.withAlpha(0.0f), centre.x + reach, centre.y, true);
            g.setGradientFill(halo);
            g.fillRoundedRectangle(card, corner);
        }

        g.setColour(inlay::etch.withAlpha(0.09f + 0.20f * glow));
        g.fillRect(card.reduced(corner, 0.0f).removeFromTop(1.0f));
        g.setColour(inlay::etch.withAlpha(isMouseOver() ? 0.32f : 0.17f).interpolatedWith(inlay::vermilion, glow));
        g.drawRoundedRectangle(card.reduced(0.5f), corner, 1.0f);

        paintIcon(g);

        auto text = textArea;
        g.setFont(strongFont(10.5f, 0.10f));
        g.setColour(inlay::ivory);
        g.drawFittedText(name, text.removeFromTop(14), juce::Justification::centredLeft, 1, 0.80f);

        // The note that plays it, or its level while the fader is in hand
        g.setFont(readoutFont(10.5f));
        g.setColour(wasAdjusting ? inlay::brass : inlay::etch.withAlpha(0.66f));
        g.drawFittedText(wasAdjusting ? formatValue(ValueFormat::percent, level.getValue()) : noteName,
                         text, juce::Justification::centredLeft, 1, 0.80f);
    }

    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

    // Lower on the card is a harder hit.
    void mouseDown(const juce::MouseEvent& e) override {
        const auto depth = juce::jlimit(0.0f, 1.0f, e.position.y / static_cast<float>(juce::jmax(1, getHeight())));
        const auto velocity = juce::jmap(depth, 0.50f, 0.98f);
        footboardProcessor.pushUiTriggerVoice(voice, velocity);
        press = velocity;
    }

private:
    void paintIcon(juce::Graphics& g) const {
        const auto scale = iconArea.getWidth() / 100.0f * (1.0f + 0.05f * glow);
        const auto placed = juce::AffineTransform::translation(-50.0f, -50.0f)
                                .scaled(scale)
                                .translated(iconArea.getCentreX(), iconArea.getCentreY() + 2.0f * glow);
        const auto lineColour = inlay::ivory.withAlpha(0.90f + 0.10f * glow);
        const auto weight = juce::jlimit(1.1f, 1.8f, iconArea.getWidth() * 0.028f);

        // Paths are scaled first, so that line weight stays the same whatever the size of the card.
        const auto shape = [&placed](const juce::Path& source) {
            auto path = source;
            path.applyTransform(placed);
            return path;
        };
        const auto body = shape(icon.body);

        g.setColour(inlay::etch.withAlpha(0.11f).interpolatedWith(inlay::vermilion.withAlpha(0.88f), glow));
        g.fillPath(body);
        g.setColour(lineColour);
        g.strokePath(body, roundStroke(weight));
        g.strokePath(shape(icon.detail), roundStroke(weight * 0.85f));
        g.setColour(inlay::brass.interpolatedWith(inlay::ivory, 0.55f * glow));
        g.fillPath(shape(icon.solid));
    }

    FootboardAudioProcessor& footboardProcessor;
    int voice;
    juce::String name, noteName;
    ObjectIcon icon;
    juce::Slider level;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    juce::Rectangle<float> iconArea;
    juce::Rectangle<int> textArea;
    float glow = 0.0f, press = 0.0f;
    bool wasAdjusting = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ObjectPad)
};

} // namespace footboard::ui

// ---------------------------------------------------------------------------
// PendulumStage: the metronome on the left, the things it keeps time for on the right
// ---------------------------------------------------------------------------
class PendulumStage final : public juce::Component {
public:
    explicit PendulumStage(FootboardAudioProcessor& processorToUse)
        : footboardProcessor(processorToUse),
          meterValue(processorToUse.getAPVTS().getRawParameterValue(footboard::ParamID::meter)) {
        namespace id = footboard::ParamID;
        constexpr std::array<const char*, footboard::kNumVoices> levelIDs {
            id::stompLevel, id::brushLevel, id::boxLevel, id::blockLevel, id::jingleLevel, id::shakerLevel
        };
        for (size_t i = 0; i < pads.size(); ++i) {
            pads[i] = std::make_unique<footboard::ui::ObjectPad>(footboardProcessor, static_cast<int>(i), levelIDs[i]);
            addAndMakeVisible(*pads[i]);
        }
        setTitle("Pendulum and percussion pads");
        readMeter();
    }

    void tick() {
        for (auto& pad : pads)
            pad->tick();

        readMeter();
        const auto& telemetry = footboardProcessor.getTelemetry();
        isRunning = telemetry.isRunning.load(std::memory_order_relaxed);
        step = telemetry.currentStep.load(std::memory_order_relaxed);
        pulse = juce::jlimit(0, spec.pulsesPerBar - 1, telemetry.currentPulse.load(std::memory_order_relaxed));

        // In motion the arm is exactly where the engine says. At rest it settles rather than snapping upright.
        const auto target = juce::jlimit(-1.0f, 1.0f, finite(telemetry.pendulumAngle.load(std::memory_order_relaxed), 0.0f));
        std::rotate(trail.rbegin(), trail.rbegin() + 1, trail.rend());
        trail[0] = swing;
        swing = isRunning ? target : swing + (target - swing) * 0.12f;

        const auto bpm = juce::jlimit(45.0f, 180.0f, finite(telemetry.effectiveBpm.load(std::memory_order_relaxed), 92.0f));
        shownBpm += (bpm - shownBpm) * 0.15f;

        for (int i = 0; i < static_cast<int>(pulseGlow.size()); ++i) {
            auto& glow = pulseGlow[static_cast<size_t>(i)];
            if (isRunning && i == pulse)
                glow = pulse != previousPulse || ! wasRunning ? 1.0f : juce::jmax(0.55f, glow * 0.955f);
            else
                glow = glow < 0.01f ? 0.0f : glow * 0.82f;
        }
        previousPulse = pulse;
        wasRunning = isRunning;

        const auto start = telemetry.scopeWritePos.load(std::memory_order_relaxed);
        for (size_t i = 0; i < scope.size(); ++i) {
            const auto index = (static_cast<size_t>(start) + i) % scope.size();
            scope[i] = juce::jlimit(-1.0f, 1.0f, finite(telemetry.scope[index].load(std::memory_order_relaxed), 0.0f));
        }

        repaint(timeArea);
    }

    void resized() override {
        auto area = getLocalBounds();
        timeArea = area.removeFromLeft(juce::roundToInt(static_cast<float>(area.getWidth()) * 0.44f));

        // --- Pads, three by two
        auto grid = area.reduced(10, 10);
        constexpr int gap = 8;
        const auto padWidth = (grid.getWidth() - gap * 2) / 3;
        const auto padHeight = (grid.getHeight() - gap) / 2;
        for (int i = 0; i < footboard::kNumVoices; ++i)
            pads[static_cast<size_t>(i)]->setBounds(grid.getX() + (i % 3) * (padWidth + gap),
                                                    grid.getY() + (i / 3) * (padHeight + gap), padWidth, padHeight);

        // --- Pendulum, with its beats and their meaning written beneath
        auto time = timeArea.reduced(12, 9);
        cueArea = time.removeFromBottom(17);
        time.removeFromBottom(4);
        beatArea = time.removeFromBottom(22).toFloat();
        time.removeFromBottom(8);
        swingArea = time.toFloat();
        pivot = { swingArea.getCentreX(), swingArea.getBottom() - 7.0f };
        armLength = juce::jmax(20.0f, pivot.y - swingArea.getY() - 12.0f);
        const auto room = juce::jlimit(0.1f, 0.74f, (swingArea.getWidth() * 0.5f - 18.0f) / armLength);
        maxAngle = std::asin(room);
    }

    void paint(juce::Graphics& g) override {
        paintBox(g);

        juce::Graphics::ScopedSaveState saved(g);
        if (! g.reduceClipRegion(timeArea))
            return;
        paintRibbon(g);
        paintArc(g);
        paintPendulum(g);
        paintBeats(g);

        g.setFont(footboard::ui::noteFont(13.5f));
        g.setColour(footboard::ui::inlay::etch.withAlpha(0.80f));
        g.drawFittedText(meterCue(), cueArea, juce::Justification::centred, 1, 0.75f);
    }

private:
    static float finite(float value, float fallback) noexcept { return footboard::ui::finiteOr(value, fallback); }

    void readMeter() {
        meter = static_cast<footboard::MeterId>(
            juce::jlimit(0, footboard::getMeterNames().size() - 1, juce::roundToInt(meterValue->load())));
        spec = footboard::getMeterSpec(meter);
    }

    // How to count the bar out loud. This line is what tells 3/4 and 6/8 apart.
    juce::String meterCue() const {
        switch (meter) {
            case footboard::MeterId::FourFour:    return juce::String::fromUTF8("4 beats \xc2\xb7 ONE-two-three-four");
            case footboard::MeterId::Shuffle:     return juce::String::fromUTF8("4 swung beats \xc2\xb7 ONE-a two-a three-a four-a");
            case footboard::MeterId::ThreeFour:   return juce::String::fromUTF8("3 beats \xc2\xb7 ONE-two-three");
            case footboard::MeterId::SixEight:    return juce::String::fromUTF8("2 big beats \xc2\xb7 ONE-two-three FOUR-five-six");
            case footboard::MeterId::TwelveEight: return juce::String::fromUTF8("4 slow beats, three to each \xc2\xb7 ONE-and-a TWO-and-a");
            case footboard::MeterId::FiveFour:    return juce::String::fromUTF8("3 + 2 asymmetric \xc2\xb7 ONE-two-three FOUR-five");
        }
        return {};
    }

    bool isCompound() const noexcept {
        return meter == footboard::MeterId::SixEight || meter == footboard::MeterId::TwelveEight;
    }

    // --- Painting ----------------------------------------------------------------
    void paintBox(juce::Graphics& g) const {
        using namespace footboard::ui;
        const auto surround = getLocalBounds().toFloat().reduced(0.5f);
        const auto frame = surround.reduced(1.5f);
        constexpr float corner = 6.0f;

        // The slate sits in a routed slot: linen in shade above it, a lit lip below
        g.setGradientFill({ palette::ruleDeep, 0.0f, surround.getY(),
                            palette::paper, 0.0f, surround.getBottom(), false });
        g.fillRoundedRectangle(surround, corner + 1.5f);
        g.setGradientFill({ inlay::slate.darker(0.16f), 0.0f, frame.getY(),
                            inlay::slate.brighter(0.035f), 0.0f, frame.getBottom(), false });
        g.fillRoundedRectangle(frame, corner);

        {
            juce::Graphics::ScopedSaveState saved(g);
            juce::Path inside;
            inside.addRoundedRectangle(frame, corner);
            g.reduceClipRegion(inside);

            // Boards across the back of the box, with a little grain in each
            constexpr int numBoards = 5;
            const auto boardHeight = frame.getHeight() / static_cast<float>(numBoards);
            for (int board = 0; board < numBoards; ++board) {
                const auto y = frame.getY() + static_cast<float>(board) * boardHeight;
                if (board > 0) {
                    g.setColour(juce::Colours::black.withAlpha(0.34f));
                    g.fillRect(frame.getX(), y, frame.getWidth(), 1.0f);
                    g.setColour(inlay::etch.withAlpha(0.035f));
                    g.fillRect(frame.getX(), y + 1.0f, frame.getWidth(), 1.0f);
                }
                g.setColour(inlay::etch.withAlpha(0.032f));
                for (int grain = 1; grain <= 3; ++grain) {
                    const auto grainY = y + boardHeight * (0.22f * static_cast<float>(grain) + 0.05f * static_cast<float>((board * 7 + grain) % 3));
                    const auto bow = 3.0f * static_cast<float>((board + grain) % 3 - 1);
                    juce::Path stroke;
                    stroke.startNewSubPath(frame.getX(), grainY);
                    stroke.quadraticTo(frame.getCentreX(), grainY + bow, frame.getRight(), grainY);
                    g.strokePath(stroke, juce::PathStrokeType(0.8f));
                }
            }

            // Lamplight on the metronome, and the shadow of the box's top edge
            const auto lamp = timeArea.toFloat().getCentre();
            g.setGradientFill(juce::ColourGradient(inlay::brass.withAlpha(0.060f), lamp.x, lamp.y,
                                                   inlay::brass.withAlpha(0.0f), lamp.x + static_cast<float>(timeArea.getWidth()) * 0.55f, lamp.y, true));
            g.fillRect(timeArea);
            g.setGradientFill({ juce::Colours::black.withAlpha(0.50f), 0.0f, frame.getY(),
                                juce::Colours::transparentBlack, 0.0f, frame.getY() + 14.0f, false });
            g.fillRect(frame.withHeight(14.0f));
        }

        const auto seam = static_cast<float>(timeArea.getRight());
        g.setColour(inlay::etch.withAlpha(0.16f));
        g.fillRect(seam, frame.getY() + 10.0f, 1.0f, frame.getHeight() - 20.0f);
        g.setColour(inlay::slateDeep);
        g.drawRoundedRectangle(frame, corner, 1.0f);
    }

    void paintRibbon(juce::Graphics& g) const {
        using namespace footboard::ui;
        const auto lane = swingArea.expanded(9.0f, 0.0f); // stops short of the slot's edge
        const auto centreY = lane.getY() + lane.getHeight() * 0.52f;
        const auto reach = lane.getHeight() * 0.30f;

        juce::Path wave;
        for (size_t i = 0; i < scope.size(); ++i) {
            const auto along = static_cast<float>(i) / static_cast<float>(scope.size() - 1);
            const auto taper = std::sin(along * juce::MathConstants<float>::pi); // fades out towards the walls
            const auto y = centreY - std::tanh(scope[i] * 1.8f) * reach * taper;
            if (i == 0)
                wave.startNewSubPath(lane.getX(), y);
            else
                wave.lineTo(lane.getX() + lane.getWidth() * along, y);
        }

        g.setColour(inlay::river.withAlpha(0.07f));
        g.strokePath(wave, roundStroke(6.0f));
        g.setColour(inlay::river.withAlpha(0.42f));
        g.strokePath(wave, roundStroke(1.1f));
    }

    // One long tick per beat, with the beat's own steps marked between them.
    void paintArc(juce::Graphics& g) const {
        using namespace footboard::ui;
        const auto radius = armLength + 3.0f;

        juce::Path arc;
        arc.addCentredArc(pivot.x, pivot.y, radius, radius, 0.0f, -maxAngle - 0.05f, maxAngle + 0.05f, true);
        g.setColour(inlay::etch.withAlpha(0.42f));
        g.strokePath(arc, roundStroke(1.2f));

        const auto spaces = spec.pulsesPerBar - 1;
        const auto divisions = spaces * (spec.stepsPerBar / spec.pulsesPerBar);
        for (int i = 0; i <= divisions; ++i) {
            const auto angle = juce::jmap(static_cast<float>(i) / static_cast<float>(divisions), -maxAngle, maxAngle);
            const auto perBeat = divisions / spaces;
            const bool isBeat = i % perBeat == 0;
            const auto glow = isBeat ? pulseGlow[static_cast<size_t>(i / perBeat)] : 0.0f;
            const juce::Line<float> tick(pivot.getPointOnCircumference(radius - (isBeat ? 5.0f : 2.0f), angle),
                                         pivot.getPointOnCircumference(radius + (isBeat ? 5.0f : 2.0f), angle));
            if (glow > 0.02f) {
                g.setColour(inlay::vermilion.withAlpha(0.45f * glow));
                g.drawLine(tick, 6.0f);
            }
            g.setColour(isBeat ? inlay::brass.interpolatedWith(inlay::ivory, glow) : inlay::etch.withAlpha(0.50f));
            g.drawLine(tick, isBeat ? 1.8f : 1.0f);
        }
    }

    juce::Path armShape(float angle) const {
        const auto tip = pivot.getPointOnCircumference(armLength, angle);
        const auto side = juce::Point<float>(std::cos(angle), std::sin(angle));
        juce::Path arm;
        arm.startNewSubPath(pivot + side * 2.6f);
        arm.lineTo(tip + side * 1.0f);
        arm.lineTo(tip - side * 1.0f);
        arm.lineTo(pivot - side * 2.6f);
        arm.closeSubPath();
        return arm;
    }

    void paintPendulum(juce::Graphics& g) const {
        using namespace footboard::ui;
        const auto angle = swing * maxAngle;
        const auto beat = *std::max_element(pulseGlow.begin(), pulseGlow.end());

        // Where the arm has just been
        if (isRunning)
            for (size_t i = 0; i < trail.size(); ++i) {
                g.setColour(inlay::vermilion.withAlpha(0.10f * (1.0f - static_cast<float>(i) / static_cast<float>(trail.size()))));
                g.fillPath(armShape(trail[i] * maxAngle));
            }

        const auto arm = armShape(angle);
        g.setColour(juce::Colours::black.withAlpha(0.40f));
        g.fillPath(arm, juce::AffineTransform::translation(2.0f, 2.5f));
        const auto side = juce::Point<float>(std::cos(angle), std::sin(angle)) * 2.6f;
        g.setGradientFill({ inlay::ivory, pivot - side, inlay::brass, pivot + side, false });
        g.fillPath(arm);

        // The weight slides as on a real metronome: higher on the arm for a slower beat
        const auto height = juce::jmap(shownBpm, 45.0f, 180.0f, 0.82f, 0.46f);
        const auto bob = pivot.getPointOnCircumference(armLength * height, angle);
        const auto size = juce::jlimit(17.0f, 30.0f, armLength * 0.17f);
        const auto halo = size * 1.7f;
        g.setGradientFill(juce::ColourGradient(inlay::vermilion.withAlpha(0.26f + 0.34f * beat), bob.x, bob.y,
                                               inlay::vermilion.withAlpha(0.0f), bob.x + halo, bob.y, true));
        g.fillEllipse(squareAt(bob, halo * 2.0f));

        // A disc of vermilion enamel in a brass rim
        g.setColour(juce::Colours::black.withAlpha(0.40f));
        g.fillEllipse(squareAt(bob.translated(1.5f, 2.5f), size));
        g.setGradientFill({ inlay::brass.brighter(0.35f), bob.x, bob.y - size * 0.5f,
                            inlay::brass.darker(0.25f), bob.x, bob.y + size * 0.5f, false });
        g.fillEllipse(squareAt(bob, size));
        const auto enamel = size - juce::jmax(3.6f, size * 0.20f);
        g.setColour(inlay::vermilion.brighter(0.22f * beat));
        g.fillEllipse(squareAt(bob, enamel));
        g.setColour(inlay::ivory.withAlpha(0.85f));
        g.fillEllipse(squareAt(bob, size * 0.16f));

        // Pivot boss with a slotted screw
        const auto boss = squareAt(pivot, 14.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(boss.translated(0.0f, 1.5f));
        g.setGradientFill({ inlay::ivory, boss.getTopLeft(), inlay::brassDark, boss.getBottomRight(), false });
        g.fillEllipse(boss);
        g.setGradientFill({ inlay::brassDark, boss.getTopLeft(), inlay::brass, boss.getBottomRight(), false });
        g.fillEllipse(boss.reduced(2.5f));
        g.setColour(inlay::slateDeep.withAlpha(0.8f));
        g.drawLine({ pivot.getPointOnCircumference(3.2f, angle + 0.8f), pivot.getPointOnCircumference(-3.2f, angle + 0.8f) }, 1.2f);
    }

    // The main beats as numbered dots. Compound beats carry their other two counts as smaller ones.
    void paintBeats(juce::Graphics& g) const {
        using namespace footboard::ui;
        constexpr float dotSize = 19.0f, turnGap = 18.0f;
        const auto pulses = spec.pulsesPerBar;
        const bool hasTurn = pulses == 5;

        const auto spacing = isCompound() ? juce::jmin(62.0f, beatArea.getWidth() / static_cast<float>(pulses)) : 34.0f;
        const auto total = spacing * static_cast<float>(pulses - 1) + (hasTurn ? turnGap : 0.0f)
                         + (isCompound() ? spacing * 2.0f / 3.0f : 0.0f);
        const auto left = beatArea.getCentreX() - total * 0.5f;
        const auto y = beatArea.getCentreY();

        g.setFont(strongFont(11.0f, 0.0f));
        for (int i = 0; i < pulses; ++i) {
            const auto x = left + spacing * static_cast<float>(i) + (hasTurn && i >= 3 ? turnGap : 0.0f);
            const auto glow = pulseGlow[static_cast<size_t>(i)];
            const auto dot = squareAt({ x, y }, dotSize);

            if (hasTurn && i == 3) {
                g.setColour(inlay::brass.withAlpha(0.7f));
                g.fillRect(x - (spacing + turnGap) * 0.5f - 0.5f, y - 8.0f, 1.0f, 16.0f);
            }

            if (glow > 0.02f) {
                g.setColour(inlay::vermilion.withAlpha(0.30f * glow));
                g.fillEllipse(dot.expanded(4.0f));
            }
            g.setColour(inlay::slateDeep.interpolatedWith(inlay::vermilion, juce::jmax(glow, i == 0 ? 0.22f : 0.0f)));
            g.fillEllipse(dot);
            g.setColour(i == 0 ? inlay::vermilion : inlay::etch.withAlpha(0.45f).interpolatedWith(inlay::vermilion, glow));
            g.drawEllipse(dot, i == 0 ? 1.5f : 1.0f);

            g.setColour(inlay::ivory);
            g.drawText(juce::String(i + 1), dot, juce::Justification::centred, false);

            if (isCompound())
                for (int count = 1; count <= 2; ++count) {
                    const auto stepsPerCount = spec.stepsPerBar / pulses / 3;
                    const bool isNow = isRunning && step >= 0 && step / stepsPerCount == i * 3 + count;
                    g.setColour(isNow ? inlay::brass : inlay::etch.withAlpha(0.42f));
                    g.fillEllipse(squareAt({ x + spacing * static_cast<float>(count) / 3.0f, y }, isNow ? 6.0f : 4.5f));
                }
        }
    }

    // --- Members --------------------------------------------------------------------
    FootboardAudioProcessor& footboardProcessor;
    std::atomic<float>* meterValue;
    std::array<std::unique_ptr<footboard::ui::ObjectPad>, footboard::kNumVoices> pads;

    footboard::MeterId meter = footboard::MeterId::FourFour;
    footboard::MeterSpec spec;

    bool isRunning = false, wasRunning = false;
    int step = -1, pulse = 0, previousPulse = -1;
    float swing = 0.0f, shownBpm = 92.0f;
    std::array<float, 6> trail {};
    std::array<float, 5> pulseGlow {};
    std::array<float, footboard::FootboardTelemetry::kScopeSize> scope {};

    juce::Rectangle<int> timeArea, cueArea;
    juce::Rectangle<float> swingArea, beatArea;
    juce::Point<float> pivot;
    float armLength = 1.0f, maxAngle = 0.5f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PendulumStage)
};
