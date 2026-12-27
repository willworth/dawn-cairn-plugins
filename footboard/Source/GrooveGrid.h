#pragma once

#include "FootboardLookAndFeel.h"
#include "PluginProcessor.h"
#include <algorithm>
#include <array>
#include <cmath>

// The six-row groove editor. It redraws itself around the chosen meter, so the difference between
// three beats of four and two beats of six is visible before anything plays.
//
//   click        off > normal > accent > ghost > off
//   shift-click  ghost on or off
//   right-click  clear
//   drag         carries the first cell's new value across the row or down the column
class GrooveGrid final : public juce::Component,
                         public juce::TooltipClient {
public:
    explicit GrooveGrid(FootboardAudioProcessor& processorToUse)
        : footboardProcessor(processorToUse),
          meterValue(processorToUse.getAPVTS().getRawParameterValue(footboard::ParamID::meter)),
          densityValue(processorToUse.getAPVTS().getRawParameterValue(footboard::ParamID::density)) {
        setTitle("Groove grid");
        readState();
    }

    void tick() {
        const auto previousMeter = meter;
        const auto previousDensity = density;
        const auto previousPattern = pattern;
        readState();

        if (meter != previousMeter)
            layoutColumns();
        if (meter != previousMeter || pattern != previousPattern || std::abs(density - previousDensity) > 0.002f)
            repaint();

        const auto& telemetry = footboardProcessor.getTelemetry();
        const auto step = telemetry.currentStep.load(std::memory_order_relaxed);
        for (int i = 0; i < footboard::kMaxSteps; ++i) {
            auto& glow = columnGlow[static_cast<size_t>(i)];
            const auto next = i == step ? 1.0f : (glow < 0.01f ? 0.0f : glow * 0.80f);
            if (std::abs(next - glow) > 0.001f) {
                glow = next;
                if (i < spec.stepsPerBar)
                    repaint(columnArea(i));
            }
        }

        for (size_t voice = 0; voice < rowGlow.size(); ++voice) {
            const auto target = footboard::ui::energyToGlow(telemetry.voiceEnergy[voice].load(std::memory_order_relaxed));
            auto& glow = rowGlow[voice];
            const auto difference = target - glow;
            if (std::abs(difference) > 0.004f) {
                glow += difference * (difference > 0.0f ? 0.6f : 0.16f);
                repaint(labelArea(static_cast<int>(voice)).getSmallestIntegerContainer());
            }
        }
    }

    void resized() override { layoutColumns(); }

    void paint(juce::Graphics& g) override {
        using namespace footboard::ui;

        paintRecess(g, getLocalBounds().toFloat().reduced(1.0f), 5.0f, palette::bed);

        paintPlayhead(g);
        paintBeatHeader(g);
        paintDividers(g);

        for (int voice = 0; voice < footboard::kNumVoices; ++voice) {
            paintRowLabel(g, voice);
            for (int step = 0; step < spec.stepsPerBar; ++step)
                paintCell(g, voice, step);
        }
    }

    // --- Editing -----------------------------------------------------------
    void mouseMove(const juce::MouseEvent& e) override { setHovered(cellAt(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { setHovered({}); }

    void mouseDown(const juce::MouseEvent& e) override {
        if (const auto voice = labelAt(e.position); voice >= 0) {
            footboardProcessor.pushUiTriggerVoice(voice, 0.82f);
            return;
        }

        const auto cell = cellAt(e.position);
        if (! cell.isValid())
            return;

        const auto current = footboardProcessor.getPattern().get(cell.voice, cell.step);
        if (e.mods.isPopupMenu())
            brush = 0;
        else if (e.mods.isShiftDown())
            brush = current == 1 ? 0 : 1;
        else
            brush = nextStrength(current);

        isPainting = true;
        hasEdited = false;
        lastPainted = cell;
        apply(cell);
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (! isPainting)
            return;
        const auto cell = cellAt(e.position);
        setHovered(cell);
        if (cell.isValid() && ! (cell == lastPainted)) {
            lastPainted = cell;
            apply(cell);
        }
    }

    void mouseUp(const juce::MouseEvent&) override {
        // The pattern isn't a parameter, so the host has to be told that the session has changed.
        if (isPainting && hasEdited)
            footboardProcessor.updateHostDisplay(
                juce::AudioProcessor::ChangeDetails {}.withNonParameterStateChanged(true));
        isPainting = false;
    }

    // Help stays on the margins, so it never covers the cell being edited.
    juce::String getTooltip() override {
        const auto position = getMouseXYRelative().toFloat();
        if (const auto voice = labelAt(position); voice >= 0)
            return "Click to hear the " + footboard::getVoiceNames()[voice].toLowerCase();
        if (position.y < rowsTop)
            return "Click a step to change its strength. Shift-click for a ghost note, right-click to clear.";
        return {};
    }

private:
    struct Cell {
        int voice = -1, step = -1;
        bool isValid() const noexcept { return voice >= 0 && step >= 0; }
        bool operator==(const Cell&) const = default;
    };

    static constexpr float labelWidth = 66.0f;
    static constexpr float headerHeight = 17.0f;
    static constexpr float padding = 8.0f;

    static constexpr uint8_t nextStrength(uint8_t current) noexcept {
        switch (current) {
            case 0:  return 2;
            case 2:  return 3;
            case 3:  return 1;
            default: return 0;
        }
    }

    // --- State ---------------------------------------------------------------
    void readState() {
        meter = juce::jlimit(0, footboard::getMeterNames().size() - 1, juce::roundToInt(meterValue->load()));
        spec = footboard::getMeterSpec(static_cast<footboard::MeterId>(meter));
        density = juce::jlimit(0.0f, 1.0f, densityValue->load());
        pattern = footboardProcessor.getPattern().snapshot();
    }

    int stepsPerPulse() const noexcept { return spec.stepsPerBar / spec.pulsesPerBar; }

    // Within a 6/8 beat the counted eighths fall on every other step. Elsewhere a beat has no inner grouping.
    int stepsPerCount() const noexcept { return stepsPerPulse() == 6 ? 2 : stepsPerPulse(); }

    // In 5/4 the bar turns after the third beat.
    bool isTurn(int pulse) const noexcept { return spec.pulsesPerBar == 5 && pulse == 3; }

    // --- Geometry ------------------------------------------------------------
    void layoutColumns() {
        constexpr float beatGap = 9.0f, countGap = 3.0f, turnGap = 9.0f;

        const auto gapBefore = [this](int step) {
            if (step == 0)
                return 0.0f;
            if (step % stepsPerPulse() == 0)
                return beatGap + (isTurn(step / stepsPerPulse()) ? turnGap : 0.0f);
            return step % stepsPerCount() == 0 ? countGap : 0.0f;
        };

        auto gaps = 0.0f;
        for (int step = 0; step < spec.stepsPerBar; ++step)
            gaps += gapBefore(step);

        const auto left = padding + labelWidth;
        const auto usable = static_cast<float>(getWidth()) - left - padding;
        columnWidth = juce::jmax(1.0f, (usable - gaps) / static_cast<float>(spec.stepsPerBar));
        rowsTop = padding + headerHeight;
        rowHeight = juce::jmax(1.0f, (static_cast<float>(getHeight()) - rowsTop - padding)
                                         / static_cast<float>(footboard::kNumVoices));

        auto x = left;
        for (int step = 0; step < spec.stepsPerBar; ++step) {
            const auto gap = gapBefore(step);
            dividerX[static_cast<size_t>(step)] = x + gap * 0.5f;
            x += gap;
            columnX[static_cast<size_t>(step)] = x;
            x += columnWidth;
        }
    }

    juce::Rectangle<float> cellArea(int voice, int step) const {
        return juce::Rectangle<float>(columnX[static_cast<size_t>(step)],
                                      rowsTop + static_cast<float>(voice) * rowHeight, columnWidth, rowHeight)
            .reduced(1.5f);
    }

    juce::Rectangle<float> labelArea(int voice) const {
        return { padding, rowsTop + static_cast<float>(voice) * rowHeight, labelWidth - 6.0f, rowHeight };
    }

    // Includes room for the glow around a sounding tile.
    juce::Rectangle<int> columnArea(int step) const {
        return juce::Rectangle<float>(columnX[static_cast<size_t>(step)], 0.0f, columnWidth, static_cast<float>(getHeight()))
            .expanded(4.0f, 0.0f).getSmallestIntegerContainer();
    }

    int rowAt(float y) const noexcept {
        const auto row = static_cast<int>(std::floor((y - rowsTop) / rowHeight));
        return juce::isPositiveAndBelow(row, footboard::kNumVoices) ? row : -1;
    }

    int labelAt(juce::Point<float> point) const noexcept {
        return point.x >= padding && point.x < padding + labelWidth - 6.0f ? rowAt(point.y) : -1;
    }

    Cell cellAt(juce::Point<float> point) const noexcept {
        for (int step = 0; step < spec.stepsPerBar; ++step)
            if (const auto x = columnX[static_cast<size_t>(step)]; point.x >= x && point.x < x + columnWidth)
                return rowAt(point.y) >= 0 ? Cell { rowAt(point.y), step } : Cell {};
        return {};
    }

    void setHovered(Cell cell) {
        if (cell == hovered)
            return;
        for (const auto& changed : { hovered, cell })
            if (changed.isValid() && changed.step < spec.stepsPerBar)
                repaint(cellArea(changed.voice, changed.step).expanded(4.0f).getSmallestIntegerContainer());
        hovered = cell;
        setMouseCursor(cell.isValid() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void apply(Cell cell) {
        auto& shared = footboardProcessor.getPattern();
        if (shared.get(cell.voice, cell.step) == brush)
            return;
        shared.set(cell.voice, cell.step, brush);
        pattern[static_cast<size_t>(cell.voice)][static_cast<size_t>(cell.step)] = brush;
        hasEdited = true;
        repaint();

        // While the groove is stopped, a new hit is heard as it's placed.
        if (brush > 0 && ! footboardProcessor.getTelemetry().isRunning.load(std::memory_order_relaxed))
            footboardProcessor.pushUiTriggerVoice(cell.voice, brush == 1 ? 0.34f : brush == 2 ? 0.70f : 0.96f);
    }

    // --- Painting --------------------------------------------------------------
    void paintPlayhead(juce::Graphics& g) const {
        using namespace footboard::ui;
        for (int step = 0; step < spec.stepsPerBar; ++step) {
            const auto glow = columnGlow[static_cast<size_t>(step)];
            if (glow <= 0.0f)
                continue;
            const auto column = juce::Rectangle<float>(columnX[static_cast<size_t>(step)], padding * 0.5f, columnWidth,
                                                       static_cast<float>(getHeight()) - padding);
            g.setGradientFill({ palette::ochre.withAlpha(0.46f * glow), 0.0f, column.getY(),
                                palette::ochre.withAlpha(0.24f * glow), 0.0f, column.getBottom(), false });
            g.fillRoundedRectangle(column, 3.0f);
            g.setColour(palette::terracotta.withAlpha(glow));
            g.fillRect(column.withHeight(3.0f));
        }
    }

    void paintBeatHeader(juce::Graphics& g) const {
        using namespace footboard::ui;
        g.setFont(strongFont(11.0f, 0.0f));

        for (int step = 0; step < spec.stepsPerBar; ++step) {
            const auto area = juce::Rectangle<float>(columnX[static_cast<size_t>(step)], padding - 1.0f,
                                                     columnWidth, headerHeight - 2.0f);
            const auto glow = columnGlow[static_cast<size_t>(step)];

            if (step % stepsPerPulse() == 0) {
                g.setColour((step == 0 ? palette::terracotta : palette::ink).interpolatedWith(palette::ink, glow));
                g.drawText(juce::String(step / stepsPerPulse() + 1), area, juce::Justification::centred, false);
            } else {
                const bool isCounted = stepsPerCount() < stepsPerPulse() && step % stepsPerCount() == 0;
                g.setColour((isCounted ? palette::label : palette::ruleDeep).interpolatedWith(palette::ink, glow));
                g.fillEllipse(squareAt(area.getCentre(), isCounted ? 3.4f : 2.4f));
            }
        }
    }

    void paintDividers(juce::Graphics& g) const {
        using namespace footboard::ui;
        const auto bottom = static_cast<float>(getHeight()) - padding;

        for (int step = 1; step < spec.stepsPerBar; ++step) {
            const auto x = dividerX[static_cast<size_t>(step)];
            if (step % stepsPerPulse() == 0) {
                const bool turn = isTurn(step / stepsPerPulse());
                g.setColour(turn ? palette::terracotta.withAlpha(0.75f) : palette::ruleDeep);
                g.fillRect(x - 0.5f, padding, turn ? 1.5f : 1.0f, bottom - padding);
            } else if (step % stepsPerCount() == 0) {
                g.setColour(palette::ruleDeep.withAlpha(0.55f));
                g.fillRect(x - 0.5f, rowsTop - 4.0f, 1.0f, bottom - rowsTop + 4.0f);
            }
        }
    }

    void paintRowLabel(juce::Graphics& g, int voice) const {
        using namespace footboard::ui;
        const auto glow = rowGlow[static_cast<size_t>(voice)];
        const auto area = labelArea(voice);

        g.setColour(palette::ruleDeep.interpolatedWith(palette::terracotta, glow));
        g.fillEllipse(squareAt({ area.getX() + 4.0f, area.getCentreY() }, 3.6f + 1.4f * glow));

        g.setFont(labelFont(9.5f));
        g.setColour(palette::label.interpolatedWith(palette::ink, glow));
        g.drawFittedText(footboard::getVoiceNames()[voice].toUpperCase(),
                         area.withTrimmedLeft(12.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.80f);
    }

    void paintCell(juce::Graphics& g, int voice, int step) const {
        using namespace footboard::ui;
        const auto cell = cellArea(voice, step);
        if (! g.clipRegionIntersects(cell.expanded(4.0f).getSmallestIntegerContainer()))
            return;

        const auto strength = pattern[static_cast<size_t>(voice)][static_cast<size_t>(step)];
        const auto glow = columnGlow[static_cast<size_t>(step)];
        const auto corner = juce::jmin(3.5f, cell.getHeight() * 0.25f);

        if (strength >= 2)
            paintBlock(g, cell, corner, strength == 3, glow);
        else
            paintWell(g, cell, corner, step % stepsPerPulse() == 0, glow);

        if (strength == 1) {
            // Density decides how much of a ghost note is heard, so it decides how much is seen.
            const auto presence = juce::jmap(density, 0.42f, 1.0f);
            const auto ring = squareAt(cell.getCentre(), juce::jmin(cell.getWidth(), cell.getHeight()) * 0.54f);
            const auto colour = palette::teal.interpolatedWith(palette::ink, glow * 0.35f);
            g.setColour(colour.withAlpha(0.14f * presence));
            g.fillEllipse(ring);
            g.setColour(colour.withAlpha(presence));
            g.drawEllipse(ring, 1.7f);
        }

        if (hovered == Cell { voice, step }) {
            g.setColour(strength >= 2 ? palette::paper.withAlpha(0.75f) : palette::ink.withAlpha(0.55f));
            g.drawRoundedRectangle(cell.reduced(0.5f), corner, 1.0f);
        }
    }

    // An empty step: a shallow dish of putty, a shade deeper on the beat
    static void paintWell(juce::Graphics& g, juce::Rectangle<float> cell, float corner, bool isOnBeat, float glow) {
        using namespace footboard::ui;
        g.setColour((isOnBeat ? palette::cellOnBeat : palette::cell).interpolatedWith(palette::ochre, 0.38f * glow));
        g.fillRoundedRectangle(cell, corner);
        g.setColour(palette::shade.withAlpha(0.10f));
        g.fillRect(cell.reduced(corner, 0.0f).removeFromTop(1.0f));
        g.setColour(palette::ruleDeep.withAlpha(isOnBeat ? 0.60f : 0.42f));
        g.drawRoundedRectangle(cell.reduced(0.4f), corner, 0.8f);
    }

    // A hit: an inked tile, or a terracotta one for an accent
    static void paintBlock(juce::Graphics& g, juce::Rectangle<float> cell, float corner, bool isAccent, float glow) {
        using namespace footboard::ui;

        g.setColour(palette::shade.withAlpha(0.22f));
        g.fillRoundedRectangle(cell.translated(0.0f, 1.0f), corner);
        if (glow > 0.02f) {
            g.setColour(palette::terracotta.withAlpha(0.30f * glow));
            g.fillRoundedRectangle(cell.expanded(2.0f), corner + 2.0f);
        }

        // As the playhead crosses, ink warms towards terracotta and terracotta towards ochre.
        const auto tile = isAccent ? palette::terracotta.interpolatedWith(palette::ochre, 0.45f * glow)
                                   : palette::espresso.interpolatedWith(palette::terracotta, 0.38f * glow);
        g.setColour(tile);
        g.fillRoundedRectangle(cell, corner);

        g.setColour(isAccent ? juce::Colour(0xffffd9bd).withAlpha(0.80f) : palette::ivory.withAlpha(0.16f));
        g.fillRect(cell.reduced(corner, 0.0f).removeFromTop(isAccent ? 1.4f : 1.0f));
    }

    // --- Members -----------------------------------------------------------------
    FootboardAudioProcessor& footboardProcessor;
    std::atomic<float>* meterValue;
    std::atomic<float>* densityValue;

    int meter = 0;
    footboard::MeterSpec spec;
    float density = 0.0f;
    footboard::PatternMatrix pattern {};

    std::array<float, footboard::kMaxSteps> columnX {}, dividerX {}, columnGlow {};
    std::array<float, footboard::kNumVoices> rowGlow {};
    float columnWidth = 1.0f, rowsTop = 0.0f, rowHeight = 1.0f;

    Cell hovered, lastPainted;
    uint8_t brush = 0;
    bool isPainting = false, hasEdited = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrooveGrid)
};
