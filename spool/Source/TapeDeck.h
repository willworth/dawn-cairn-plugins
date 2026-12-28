#pragma once

#include "PluginProcessor.h"
#include "SpoolLookAndFeel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace spool::ui {

// ---------------------------------------------------------------------------
// SlateFader: a caption, a slim fader and a readout that can be typed into, all on one line
// ---------------------------------------------------------------------------
class SlateFader final : public juce::Component {
public:
    SlateFader(juce::AudioProcessorValueTreeState& state, const char* parameterID, const juce::String& captionText,
               const juce::String& title, ValueFormat format, juce::Colour accent, const juce::String& tooltip)
        : caption(captionText.toUpperCase()) {
        slider.getProperties().set(property::slate, true);
        slider.getProperties().set(property::bipolar, format == ValueFormat::pan);
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setColour(juce::Slider::trackColourId, accent);
        slider.setColour(juce::Slider::textBoxTextColourId, inlay::ivory);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 43, 17);
        slider.setSliderSnapsToMousePosition(false); // a click on so short a fader shouldn't throw the balance
        slider.setRepaintsOnMouseActivity(true);
        slider.setWantsKeyboardFocus(false);
        slider.setTitle(title);
        slider.setTooltip(tooltip);
        addAndMakeVisible(slider);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(state, parameterID, slider);
        if (const auto* parameter = state.getParameter(parameterID))
            slider.setDoubleClickReturnValue(true, static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue())));

        slider.textFromValueFunction = [format](double value) { return formatValue(format, value); };
        slider.valueFromTextFunction = [format](const juce::String& text) { return parseValue(format, text); };
        slider.updateText();
    }

    void paint(juce::Graphics& g) override {
        g.setFont(labelFont(8.5f, 0.08f));
        g.setColour(inlay::etch.withAlpha(0.72f));
        g.drawFittedText(caption, getLocalBounds().withWidth(captionWidth), juce::Justification::centredLeft, 1, 0.80f);
    }

    void resized() override { slider.setBounds(getLocalBounds().withTrimmedLeft(captionWidth)); }

private:
    static constexpr int captionWidth = 40;
    juce::String caption;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlateFader)
};

inline void configureSlateKey(juce::TextButton& button, bool isLatch, juce::Colour accent,
                              const juce::String& title, const juce::String& tooltip) {
    button.getProperties().set(property::slate, true);
    button.getProperties().set(property::latch, isLatch);
    button.setClickingTogglesState(isLatch);
    button.setColour(juce::TextButton::buttonOnColourId, accent);
    button.setTitle(title);
    button.setTooltip(tooltip);
    // Leave the computer keyboard to the host, for musical typing and transport.
    button.setWantsKeyboardFocus(false);
    button.setMouseClickGrabsKeyboardFocus(false);
}

// ---------------------------------------------------------------------------
// LoopStrip: everything one loop can be told to do
// ---------------------------------------------------------------------------
class LoopStrip final : public juce::Component {
public:
    LoopStrip(SpoolAudioProcessor& processor, int loopIndex)
        : name("Loop " + juce::String(loopIndex + 1)),
          length(processor.getAPVTS(), ParamID::length[static_cast<size_t>(loopIndex)], "Length", name + " length",
                 ValueFormat::seconds, inlay::brass, "How much tape is in this loop. Type seconds, or inches as \"60 in\""),
          level(processor.getAPVTS(), ParamID::level[static_cast<size_t>(loopIndex)], "Level", name + " level",
                ValueFormat::percent, inlay::vermilion, "How loud this loop plays"),
          pan(processor.getAPVTS(), ParamID::pan[static_cast<size_t>(loopIndex)], "Pan", name + " pan",
              ValueFormat::pan, inlay::river, "Where this loop sits, left to right") {
        for (auto* fader : { &length, &level, &pan })
            addAndMakeVisible(fader);

        configureSlateKey(arm, true, inlay::vermilion, name + " record", "Let new playing onto this loop");
        configureSlateKey(mute, true, inlay::brass, name + " mute", "Silence this loop. Its tape keeps turning, and ageing");
        configureSlateKey(clear, false, inlay::vermilion, name + " clear", "Fade this loop out and leave its tape blank");
        clear.onClick = [this, &processor, loopIndex] {
            processor.pushUiClearLoop(loopIndex);
            clearFlash = 1.0f;
        };
        for (auto* button : { &arm, &mute, &clear })
            addAndMakeVisible(button);

        auto& state = processor.getAPVTS();
        armAttachment = std::make_unique<ButtonAttachment>(state, ParamID::arm[static_cast<size_t>(loopIndex)], arm);
        muteAttachment = std::make_unique<ButtonAttachment>(state, ParamID::mute[static_cast<size_t>(loopIndex)], mute);
    }

    // Taller windows give the faders room to breathe.
    static int heightFor(int deckHeight) { return juce::jlimit(84, 118, juce::roundToInt(static_cast<float>(deckHeight) * 0.22f)); }

    void flashClear() { clearFlash = 1.0f; }
    bool isMuted() const { return mute.getToggleState(); }

    void tick() {
        if (clearFlash <= 0.0f)
            return;
        clearFlash = clearFlash < 0.02f ? 0.0f : clearFlash * 0.88f;
        clear.getProperties().set(property::flash, clearFlash);
        clear.repaint();
    }

    void resized() override {
        auto area = getLocalBounds();
        auto keys = area.removeFromBottom(25);
        area.removeFromBottom(4);
        const auto row = area.getHeight() / 3;
        for (auto* fader : { &length, &level, &pan })
            fader->setBounds(area.removeFromTop(row));

        // The two latches carry a lamp, so they get a little more room than CLEAR.
        const auto third = keys.getWidth() / 3;
        arm.setBounds(keys.removeFromLeft(third));
        clear.setBounds(keys.removeFromRight(third - 1));
        mute.setBounds(keys);
    }

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    juce::String name;
    SlateFader length, level, pan;
    juce::TextButton arm { "REC" }, mute { "MUTE" }, clear { "CLEAR" };
    std::unique_ptr<ButtonAttachment> armAttachment, muteAttachment;
    float clearFlash = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LoopStrip)
};

// ---------------------------------------------------------------------------
// VarispeedLever: a weighted handle in a slot, with clicks at the octaves and at zero. The handle is what
// was asked for; the small pointer on the other side of the slot is what the motor has reached.
// ---------------------------------------------------------------------------
class VarispeedLever final : public juce::Slider {
public:
    explicit VarispeedLever(juce::AudioProcessorValueTreeState& state) {
        getProperties().set(property::slate, true);
        setSliderStyle(juce::Slider::LinearVertical);
        setColour(juce::Slider::textBoxTextColourId, inlay::ivory);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
        setSliderSnapsToMousePosition(false);
        setRepaintsOnMouseActivity(true);
        setWantsKeyboardFocus(false);
        setTitle("Varispeed");
        setTooltip("Pitch and speed of the tape together. It clicks at the octaves and at zero; hold Shift to glide past");

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(state, ParamID::varispeed, *this);
        setDoubleClickReturnValue(true, 0.0);
        textFromValueFunction = [](double value) { return formatValue(ValueFormat::semitones, value); };
        valueFromTextFunction = [](const juce::String& text) { return parseValue(ValueFormat::semitones, text); };
        updateText();
        handle = getValue();
    }

    // The detents pull the handle in when it comes near.
    double snapValue(double attempted, DragMode mode) override {
        if (mode == notDragging || juce::ModifierKeys::currentModifiers.isShiftDown())
            return attempted;
        for (const auto detent : detents)
            if (std::abs(attempted - detent) < 0.55)
                return detent;
        return attempted;
    }

    void tick(float motorSpeed) {
        // The handle has weight: it lags a little behind the hand, and swings to a click when sent there.
        const auto distance = getValue() - handle;
        momentum = isMouseButtonDown() ? distance * 0.42 : momentum * 0.70 + distance * 0.11;
        const auto previousHandle = handle;
        handle += momentum;
        if (std::abs(getValue() - handle) < 0.004 && std::abs(momentum) < 0.004) {
            handle = getValue();
            momentum = 0.0;
        }

        const auto speed = std::abs(finiteOr(motorSpeed, 0.0f));
        const auto reached = speed > 0.001f ? 12.0 * std::log2(static_cast<double>(speed)) : -48.0;
        const auto fade = juce::jlimit(0.0f, 1.0f, speed * 4.0f);
        if (std::abs(handle - previousHandle) > 0.002 || std::abs(reached - motor) > 0.02 || std::abs(fade - motorFade) > 0.01f) {
            motor = reached;
            motorFade = fade;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override {
        const auto top = yFor(kVarispeedRange), bottom = yFor(-kVarispeedRange), middle = yFor(0.0);
        const auto x = slotX();

        // Scale: a tick for each semitone, longer at the clicks
        for (int semitone = -12; semitone <= 12; ++semitone) {
            const bool isDetent = semitone % 12 == 0;
            const bool isFifth = std::abs(semitone) == 7 || std::abs(semitone) == 5;
            const auto y = yFor(semitone);
            const auto reach = isDetent ? 11.0f : isFifth ? 7.0f : 4.0f;
            g.setColour(isDetent ? inlay::brass : inlay::etch.withAlpha(isFifth ? 0.55f : 0.34f));
            g.fillRect(x - 14.0f - reach, y - (isDetent ? 0.75f : 0.5f), reach, isDetent ? 1.5f : 1.0f);
        }

        // Names of the clicks, which can be pressed
        for (size_t i = 0; i < detents.size(); ++i) {
            const auto area = detentArea(i);
            const bool isHere = std::abs(getValue() - detents[i]) < 0.005;
            const bool isHovered = isMouseOver() && area.contains(getMouseXYRelative().toFloat());
            g.setFont(strongFont(10.0f, 0.02f));
            g.setColour(isHere ? inlay::brass : inlay::ivory.withAlpha(isHovered ? 1.0f : 0.72f));
            g.drawText(formatValue(ValueFormat::semitones, detents[i]).upToFirstOccurrenceOf(" ", false, false),
                       area, juce::Justification::centredRight, false);
        }

        // The slot, and how far from zero the lever stands
        const auto slot = juce::Rectangle<float>::leftTopRightBottom(x - 3.5f, top - 7.0f, x + 3.5f, bottom + 7.0f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(slot, 3.5f);
        g.setColour(inlay::etch.withAlpha(0.20f));
        g.drawRoundedRectangle(slot, 3.5f, 0.8f);

        const auto handleY = yFor(handle);
        g.setColour(inlay::vermilion);
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(x - 1.3f, juce::jmin(middle, handleY), x + 1.3f, juce::jmax(middle, handleY)));

        // Where the motor has got to
        if (motorFade > 0.01f) {
            const auto y = yFor(juce::jlimit(-12.6, 12.6, motor));
            juce::Path pointer;
            pointer.addTriangle(x + 21.0f, y, x + 28.0f, y - 4.0f, x + 28.0f, y + 4.0f);
            g.setColour(inlay::river.withAlpha(motorFade));
            g.fillPath(pointer);
        }

        paintHandle(g, { x, handleY });
    }

    void mouseMove(const juce::MouseEvent& e) override {
        juce::Slider::mouseMove(e);
        setMouseCursor(detentAt(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::UpDownResizeCursor);
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const auto detent = detentAt(e.position);
        pressedDetent = detent >= 0;
        if (! pressedDetent) {
            juce::Slider::mouseDown(e);
            return;
        }
        const ScopedDragNotification gesture(*this);
        setValue(detents[static_cast<size_t>(detent)], juce::sendNotificationSync);
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (! pressedDetent)
            juce::Slider::mouseDrag(e);
    }

    void mouseUp(const juce::MouseEvent& e) override {
        if (! std::exchange(pressedDetent, false))
            juce::Slider::mouseUp(e);
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (detentAt(e.position) < 0)
            juce::Slider::mouseDoubleClick(e);
    }

private:
    static constexpr std::array<double, 3> detents { 12.0, 0.0, -12.0 };

    float yFor(double semitones) const {
        const auto high = getPositionOfValue(kVarispeedRange), low = getPositionOfValue(-kVarispeedRange);
        return juce::jmap(static_cast<float>(semitones), -kVarispeedRange, kVarispeedRange, low, high);
    }

    float slotX() const { return static_cast<float>(getWidth()) * 0.53f; }

    juce::Rectangle<float> detentArea(size_t index) const {
        return { 0.0f, yFor(detents[index]) - 9.0f, slotX() - 29.0f, 18.0f };
    }

    int detentAt(juce::Point<float> position) const {
        for (size_t i = 0; i < detents.size(); ++i)
            if (detentArea(i).expanded(0.0f, 3.0f).withRight(slotX() - 16.0f).contains(position))
                return static_cast<int>(i);
        return -1;
    }

    // A charcoal bar on a brass stem, gripped across the slot
    void paintHandle(juce::Graphics& g, juce::Point<float> centre) const {
        const bool isActive = isMouseOverOrDragging();
        const auto bar = juce::Rectangle<float>(36.0f, 17.0f).withCentre(centre);

        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(bar.translated(0.0f, 3.0f).expanded(1.0f, 0.0f), 4.0f);
        g.setGradientFill({ palette::knob.brighter(0.32f), 0.0f, bar.getY(), palette::knob.darker(0.2f), 0.0f, bar.getBottom(), false });
        g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(palette::ivory.withAlpha(isActive ? 0.55f : 0.32f));
        g.drawRoundedRectangle(bar.reduced(0.5f), 3.6f, 0.9f);

        g.setColour(juce::Colours::black.withAlpha(0.45f));
        for (const auto offset : { -5.0f, 5.0f })
            g.fillRect(bar.withSizeKeepingCentre(bar.getWidth() - 8.0f, 1.0f).translated(0.0f, offset));
        g.setColour(isActive ? inlay::vermilion.brighter(0.2f) : inlay::vermilion);
        g.fillRoundedRectangle(bar.withSizeKeepingCentre(bar.getWidth() - 6.0f, 2.4f), 1.2f);
    }

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    double handle = 0.0, momentum = 0.0, motor = 0.0;
    float motorFade = 0.0f;
    bool pressedDetent = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VarispeedLever)
};

} // namespace spool::ui

// ---------------------------------------------------------------------------
// TapeDeck: four loops of tape, each drawn as one turn of a reel, and the lever that drives them
// ---------------------------------------------------------------------------
class TapeDeck final : public juce::Component {
public:
    explicit TapeDeck(SpoolAudioProcessor& processorToUse)
        : spoolProcessor(processorToUse), lever(processorToUse.getAPVTS()) {
        namespace ui = spool::ui;
        for (size_t i = 0; i < strips.size(); ++i) {
            strips[i] = std::make_unique<ui::LoopStrip>(processorToUse, static_cast<int>(i));
            addAndMakeVisible(*strips[i]);
        }
        addAndMakeVisible(lever);

        ui::configureSlateKey(reverse, true, ui::inlay::vermilion, "Reverse", "Brake the tape, then run it backwards");
        ui::configureSlateKey(motor, true, ui::inlay::river, "Motor", "Let the tape run down to a stop, and start it again");
        for (auto* button : { &reverse, &motor })
            addAndMakeVisible(button);
        auto& state = processorToUse.getAPVTS();
        reverseAttachment = std::make_unique<ButtonAttachment>(state, spool::ParamID::reverse, reverse);
        motorAttachment = std::make_unique<ButtonAttachment>(state, spool::ParamID::motor, motor);

        setTitle("Tape deck");
        window = makeReelWindows();
        setOpaque(true); // or the whole window behind would be drawn again for every frame
    }

    void flashClear() {
        for (auto& strip : strips)
            strip->flashClear();
    }

    void tick() {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto elapsed = static_cast<float>(juce::jlimit(0.004, 0.066, lastTick > 0.0 ? (now - lastTick) * 0.001 : 0.016));
        lastTick = now;

        const auto& telemetry = spoolProcessor.getTelemetry();
        frozen = telemetry.frozen.load(std::memory_order_relaxed);
        transportSpeed = spool::ui::finiteOr(telemetry.speed.load(std::memory_order_relaxed), 0.0f);

        for (size_t i = 0; i < reels.size(); ++i) {
            advance(reels[i], telemetry.loops[i], elapsed);
            reels[i].presence += ((strips[i]->isMuted() ? 0.34f : 1.0f) - reels[i].presence) * 0.14f;
            strips[i]->tick();
        }
        lever.tick(transportSpeed);

        repaint(reelArea);
        if (std::abs(transportSpeed - shownSpeed) > 0.0006f) {
            shownSpeed = transportSpeed;
            repaint(tachArea);
        }
    }

    // The part that is redrawn every frame
    juce::Rectangle<int> getMovingArea() const noexcept { return reelArea; }

    void resized() override {
        forgetStills();
        auto area = getLocalBounds().reduced(2);

        // --- The lever's own panel on the right
        panelArea = area.removeFromRight(juce::jlimit(116, 148, juce::roundToInt(static_cast<float>(getWidth()) * 0.155f)));
        auto panel = panelArea.reduced(10, 9);
        tachArea = panel.removeFromTop(38);
        auto keys = panel.removeFromBottom(54);
        reverse.setBounds(keys.removeFromTop(26));
        motor.setBounds(keys.removeFromBottom(26));
        panel.removeFromBottom(5);
        lever.setBounds(panel);

        // --- Four loops
        area.reduce(4, 0);
        const auto width = area.getWidth() / spool::kNumLoops;
        reelArea = area.withTrimmedBottom(spool::ui::LoopStrip::heightFor(getHeight()) + 14).expanded(4, 0);
        for (size_t i = 0; i < reels.size(); ++i) {
            auto column = area.withX(area.getX() + static_cast<int>(i) * width).withWidth(width);
            strips[i]->setBounds(column.withTrimmedTop(reelArea.getHeight()).withTrimmedBottom(12).reduced(width < 165 ? 9 : 12, 0));

            // The reel, its head and its caption are centred together in the space above the faders.
            constexpr float headRoom = 21.0f, captionRoom = 20.0f;
            const auto view = column.withHeight(reelArea.getHeight()).toFloat().reduced(8.0f, 8.0f);
            auto& reel = reels[i];
            reel.column = column.toFloat();
            reel.radius = juce::jmax(20.0f, juce::jmin(view.getWidth() * 0.5f - 2.0f,
                                                       (view.getHeight() - headRoom - captionRoom) * 0.5f));
            const auto slack = view.getHeight() - reel.radius * 2.0f - headRoom - captionRoom;
            // Whole pixels, so that the kept pictures land exactly and needn't be resampled
            reel.radius = std::floor(reel.radius);
            reel.centre = { std::round(view.getCentreX()), std::round(view.getY() + slack * 0.46f + reel.radius) };
            reel.cueArea = juce::Rectangle<float>(view.getX(), reel.centre.y + reel.radius + headRoom + juce::jmin(4.0f, slack * 0.1f),
                                                  view.getWidth(), 16.0f).toNearestInt();
        }
    }

    void paint(juce::Graphics& g) override {
        // Most of this picture never moves. It is drawn once at the screen's own resolution and kept.
        const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        if (std::abs(scale - stillScale) > 0.001f) {
            stillScale = scale;
            forgetStills();
        }
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        if (backdrop.isNull())
            backdrop = makeStill(getLocalBounds().toFloat(), [this](juce::Graphics& still) { paintBox(still); });
        if (! reelArea.contains(g.getClipBounds())) {
            g.setOpacity(1.0f);
            g.drawImage(backdrop, getLocalBounds().toFloat());
        }

        if (g.getClipBounds().intersects(reelArea)) {
            composeScene();
            g.setOpacity(1.0f);
            g.drawImage(scene, reelArea.toFloat());
            for (auto& reel : reels)
                paintReel(g, reel);
        }
        if (g.getClipBounds().intersects(tachArea))
            paintTachometer(g);
    }

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    static constexpr float pi = juce::MathConstants<float>::pi;
    static constexpr float twoPi = juce::MathConstants<float>::twoPi;
    static constexpr int numBins = spool::kTapeBins;
    static constexpr float bandProportion = 0.755f; // the ring of tape runs from here out to the edge of the reel

    // Lettering is laid out only when it changes.
    struct Lettering {
        juce::String text;
        juce::Rectangle<float> area;
        juce::GlyphArrangement glyphs;

        void draw(juce::Graphics& g, const juce::Font& font, const juce::String& newText, juce::Rectangle<float> newArea) {
            if (text != newText || area != newArea) {
                text = newText;
                area = newArea;
                glyphs.clear();
                glyphs.addFittedText(font, text, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                     juce::Justification::centred, 1, 0.75f);
            }
            glyphs.draw(g);
        }
    };

    // One pixel of the ring of tape. Where it lies never changes, only which stretch of tape is passing through it.
    struct TapePixel {
        int16_t x, y;  // from the middle of the reel
        float turn;    // 0..1 clockwise from the top
        float across;  // pixels from the middle of the tape, outwards
        float stretch; // how many pixels wide one bin is at this radius
        float cover;   // softens the two edges of the ring
    };

    struct Flake {
        juce::Point<float> position, velocity;
        float life = 0.0f, size = 1.0f;
    };

    struct Reel {
        // Geometry
        juce::Rectangle<float> column;
        juce::Rectangle<int> cueArea;
        juce::Point<float> centre;
        float radius = 1.0f;

        // What the engine says
        float position = 0.0f, speed = 0.0f, length = 0.0f, energy = 0.0f, bleed = 0.0f, dropout = 0.0f, recording = 0.0f;
        std::array<float, numBins> level {}, age {};

        // What only the picture needs
        float hub = 0.0f, presence = 1.0f, fullness = 0.0f, tapeAge = 0.0f;
        std::array<Flake, 18> flakes {};
        size_t nextFlake = 0;

        // The parts that don't turn, for this length of tape
        float stillLength = -1.0f;
        Lettering cue, number;    };

    // --- Reading the engine --------------------------------------------------------
    void advance(Reel& reel, const spool::LoopTelemetry& loop, float elapsed) {
        const auto read = [](const std::atomic<float>& value, float low, float high) {
            return juce::jlimit(low, high, spool::ui::finiteOr(value.load(std::memory_order_relaxed), 0.0f));
        };
        const auto follow = [](float& shown, float target, float rise, float fall) {
            shown += (target - shown) * (target > shown ? rise : fall);
        };

        reel.position = read(loop.position, 0.0f, 1.0f);
        reel.speed = read(loop.speed, -4.0f, 4.0f);
        reel.length = read(loop.length, 0.0f, spool::kMaxLoopSeconds);
        follow(reel.energy, read(loop.energy, 0.0f, 1.0f), 0.55f, 0.13f);
        follow(reel.bleed, read(loop.bleedIn, 0.0f, 1.0f), 0.30f, 0.07f);
        follow(reel.dropout, read(loop.dropout, 0.0f, 1.0f), 0.80f, 0.22f);
        follow(reel.recording, read(loop.recordGain, 0.0f, 1.0f), 0.35f, 0.20f);

        float loudest = 0.0f, weight = 0.0f, weightedAge = 0.0f;
        for (size_t bin = 0; bin < reel.level.size(); ++bin) {
            // Squared, so that a loud recording still shows its phrases instead of filling the ring.
            reel.level[bin] = juce::square(read(loop.level[bin], 0.0f, 1.0f));
            reel.age[bin] = read(loop.age[bin], 0.0f, 1.0f);
            loudest = juce::jmax(loudest, reel.level[bin]);
            weight += reel.level[bin];
            weightedAge += reel.level[bin] * reel.age[bin];
        }
        reel.fullness = loudest;
        reel.tapeAge = weight > 0.001f ? weightedAge / weight : 0.0f;

        // The tape goes round once per pass. The hub turns as a real one would: slower when it holds more tape.
        reel.hub = std::fmod(reel.hub + reel.speed * spool::kInchesPerSecond / packInches(reel) * elapsed * 0.62f, twoPi);

        for (auto& flake : reel.flakes)
            if (flake.life > 0.0f) {
                flake.life -= elapsed * 1.15f;
                flake.velocity.y += 26.0f * elapsed;
                flake.position += flake.velocity * elapsed;
            }
        // Oxide falls from the head while a dropout passes it
        const auto shedding = juce::jmin(1.0f, std::abs(reel.speed)) * juce::jmax(0.0f, reel.dropout - 0.10f);
        if (random.nextFloat() < shedding * 0.85f) {
            auto& flake = reel.flakes[std::exchange(reel.nextFlake, (reel.nextFlake + 1) % reel.flakes.size())];
            flake.position = headPoint(reel).translated(random.nextFloat() * 12.0f - 6.0f, -reel.radius * 0.10f);
            flake.velocity = { (random.nextFloat() - 0.5f) * 14.0f - 9.0f * reel.speed, 4.0f + 8.0f * random.nextFloat() };
            flake.life = 0.65f + 0.35f * random.nextFloat();
            flake.size = 0.9f + 1.3f * random.nextFloat();
        }
    }

    static float packProportion(const Reel& reel) noexcept {
        return std::sqrt(juce::jlimit(0.0f, 1.0f, reel.length / spool::kMaxLoopSeconds));
    }
    static float packInches(const Reel& reel) noexcept { return 1.1f + 2.2f * packProportion(reel); }

    // --- Geometry --------------------------------------------------------------------
    // The head sits at the foot of the reel. Forwards is clockwise, so tape still to come is on the right.
    static juce::Point<float> headPoint(const Reel& reel) noexcept { return reel.centre.translated(0.0f, reel.radius); }

    static void addBar(juce::Path& path, const Reel& reel, float angle, float halfWidth, float inner, float outer) {
        path.startNewSubPath(reel.centre.getPointOnCircumference(inner, angle - halfWidth));
        path.lineTo(reel.centre.getPointOnCircumference(outer, angle - halfWidth));
        path.lineTo(reel.centre.getPointOnCircumference(outer, angle + halfWidth));
        path.lineTo(reel.centre.getPointOnCircumference(inner, angle + halfWidth));
        path.closeSubPath();
    }

    // Three openings in a reel of radius 1
    static juce::Path makeReelWindows() {
        juce::Path windows;
        for (int i = 0; i < 3; ++i) {
            const auto middle = twoPi * static_cast<float>(i) / 3.0f;
            juce::Path opening;
            opening.addCentredArc(0.0f, 0.0f, 0.86f, 0.86f, 0.0f, middle - 0.80f, middle + 0.80f, true);
            opening.addCentredArc(0.0f, 0.0f, 0.36f, 0.36f, 0.0f, middle + 0.62f, middle - 0.62f, false);
            opening.closeSubPath();
            windows.addPath(opening.createPathWithRoundedCorners(0.08f));
        }
        return windows;
    }

    // Fresh tape is red, then it yellows, then it fogs over.
    static juce::Colour colourForAge(float age) {
        using namespace spool::ui;
        const auto fogged = inlay::river.interpolatedWith(inlay::etch, 0.35f);
        return age < 0.4f ? inlay::vermilion.brighter(0.10f).interpolatedWith(inlay::brass, age / 0.4f)
                          : inlay::brass.interpolatedWith(fogged, (age - 0.4f) / 0.6f);
    }

    // --- Things drawn once and kept ------------------------------------------------------
    template <typename Painter>
    juce::Image makeStill(juce::Rectangle<float> area, Painter&& painter) const {
        juce::Image still(juce::Image::ARGB, juce::jmax(1, juce::roundToInt(area.getWidth() * stillScale)),
                          juce::jmax(1, juce::roundToInt(area.getHeight() * stillScale)), true);
        juce::Graphics g(still);
        g.addTransform(juce::AffineTransform::translation(-area.getX(), -area.getY()).scaled(stillScale));
        painter(g);
        return still;
    }

    void forgetStills() {
        backdrop = scene = sceneBase = {};
        reelLight = bleedLight = {};
        tapePixels.clear();
    }

    // How strongly a patch of light falls on each pixel. Every value is stored four times, once for each colour
    // channel, so that the loop which adds the light is as simple as it can be.
    struct LightMask {
        int width = 0, height = 0;
        std::vector<uint8_t> amounts;
    };

    // An ellipse of light, with none of it falling where a reel stands in front.
    template <typename IsHidden>
    LightMask makeLight(float width, float height, IsHidden&& isHidden) const {
        LightMask mask;
        mask.width = juce::roundToInt(width * stillScale);
        mask.height = juce::roundToInt(height * stillScale);
        mask.amounts.reserve(static_cast<size_t>(mask.width) * static_cast<size_t>(mask.height) * 4);
        for (int y = 0; y < mask.height; ++y)
            for (int x = 0; x < mask.width; ++x) {
                const auto dx = (static_cast<float>(x) + 0.5f) / stillScale - width * 0.5f;
                const auto dy = (static_cast<float>(y) + 0.5f) / stillScale - height * 0.5f;
                const auto distance = std::sqrt(juce::square(dx / (width * 0.5f)) + juce::square(dy / (height * 0.5f)));
                const auto falloff = juce::square(juce::jmax(0.0f, 1.0f - distance * distance));
                const auto amount = isHidden(dx, dy) ? 0.0f : falloff;
                mask.amounts.insert(mask.amounts.end(), 4, static_cast<uint8_t>(juce::roundToInt(amount * 255.0f)));
            }
        return mask;
    }

    void addLight(const juce::Image::BitmapData& pixels, const LightMask& mask, juce::Point<float> centre,
                  juce::Colour colour, float strength) const {
        const juce::PixelARGB light = colour.withAlpha(1.0f).getPixelARGB();
        std::array<int, 4> target {};
        for (size_t channel = 0; channel < 4; ++channel)
            target[channel] = reinterpret_cast<const uint8_t*>(&light)[channel];

        const auto place = ((centre - reelArea.getPosition().toFloat()) * stillScale).roundToInt();
        const auto left = place.x - mask.width / 2, top = place.y - mask.height / 2;
        const auto firstX = juce::jmax(0, -left), lastX = juce::jmin(mask.width, pixels.width - left);
        const auto firstY = juce::jmax(0, -top), lastY = juce::jmin(mask.height, pixels.height - top);
        const auto power = juce::roundToInt(juce::jlimit(0.0f, 1.0f, strength) * 256.0f);

        for (int y = firstY; y < lastY; ++y) {
            const auto* amount = mask.amounts.data() + (static_cast<size_t>(y) * static_cast<size_t>(mask.width) + static_cast<size_t>(firstX)) * 4;
            auto* pixel = pixels.getPixelPointer(left + firstX, top + y);
            for (int i = 0; i < juce::jmax(0, lastX - firstX) * 4; ++i) {
                const auto blend = amount[i] * power;
                pixel[i] = static_cast<uint8_t>(pixel[i] + (((target[static_cast<size_t>(i & 3)] - pixel[i]) * blend) >> 16));
            }
        }
    }

    // The still picture, then the light on it, then the tape: put together here and drawn in one go.
    void composeScene() {
        const auto lengthsChanged = std::any_of(reels.begin(), reels.end(), [](const Reel& reel) {
            return std::abs(reel.stillLength - reel.length) > 0.02f;
        });
        if (sceneBase.isNull() || lengthsChanged) {
            for (auto& reel : reels)
                reel.stillLength = reel.length;
            sceneBase = makeStill(reelArea.toFloat(), [this](juce::Graphics& still) {
                paintBox(still);
                for (const auto& reel : reels)
                    paintStill(still, reel, reel.radius * bandProportion);
            });
        }
        const auto radius = reels[0].radius;
        if (scene.isNull()) {
            scene = sceneBase.createCopy();
            const auto spacing = reels[1].centre.x - reels[0].centre.x;
            const auto edge = juce::square(radius - 0.5f);
            reelLight = makeLight(radius * 2.52f, radius * 2.7f, [edge](float x, float y) { return x * x + y * y < edge; });
            bleedLight = makeLight(radius * 1.18f, radius * 2.0f, [edge, spacing](float x, float y) {
                return juce::square(std::abs(x) - spacing * 0.5f) + y * y < edge;
            });
            mapTapePixels();
        }

        const juce::Image::BitmapData base(sceneBase, juce::Image::BitmapData::readOnly);
        const juce::Image::BitmapData pixels(scene, juce::Image::BitmapData::writeOnly);
        const auto rowBytes = static_cast<size_t>(juce::jmin(base.lineStride, pixels.lineStride));
        for (int y = 0; y < juce::jmin(base.height, pixels.height); ++y)
            std::copy_n(base.getLinePointer(y), rowBytes, pixels.getLinePointer(y));

        // Tape printing through onto its neighbour: light that gathers between two reels
        for (size_t i = 0; i + 1 < reels.size(); ++i) {
            const auto& left = reels[i];
            const auto& right = reels[i + 1];
            const auto amount = std::sqrt(juce::jlimit(0.0f, 1.0f, (left.bleed + right.bleed) * 0.5f));
            if (amount > 0.02f)
                addLight(pixels, bleedLight, (left.centre + right.centre) * 0.5f,
                         colourForAge((left.tapeAge + right.tapeAge) * 0.5f), 0.75f * amount);
        }
        // and light from whatever is sounding
        for (const auto& reel : reels)
            if (const auto playing = loudness(reel); playing > 0.01f)
                addLight(pixels, reelLight, reel.centre, colourForAge(ageAtHead(reel)), 0.95f * playing);
        for (const auto& reel : reels)
            composeTape(pixels, reel);
    }

    // --- Painting ----------------------------------------------------------------------
    void paintBox(juce::Graphics& g) const {
        using namespace spool::ui;
        const auto surround = getLocalBounds().toFloat().reduced(0.5f);
        const auto frame = surround.reduced(1.5f);
        constexpr float corner = 6.0f;
        g.fillAll(palette::linen);

        // The slate sits in a routed slot: linen in shade above it, a lit lip below
        g.setGradientFill({ palette::ruleDeep, 0.0f, surround.getY(), palette::paper, 0.0f, surround.getBottom(), false });
        g.fillRoundedRectangle(surround, corner + 1.5f);
        g.setGradientFill({ inlay::slate.darker(0.16f), 0.0f, frame.getY(),
                            inlay::slate.brighter(0.035f), 0.0f, frame.getBottom(), false });
        g.fillRoundedRectangle(frame, corner);
        g.setGradientFill({ juce::Colours::black.withAlpha(0.50f), 0.0f, frame.getY(),
                            juce::Colours::transparentBlack, 0.0f, frame.getY() + 14.0f, false });
        g.fillRoundedRectangle(frame.withHeight(14.0f), corner);

        // The lever stands on a plate of its own
        const auto plate = panelArea.toFloat().reduced(5.0f, 6.0f);
        g.setColour(inlay::slateDeep.withAlpha(0.55f));
        g.fillRoundedRectangle(plate, 5.0f);
        g.setColour(inlay::etch.withAlpha(0.13f));
        g.drawRoundedRectangle(plate, 5.0f, 1.0f);

        for (size_t i = 1; i < reels.size(); ++i) {
            const auto x = reels[i].column.getX();
            g.setGradientFill({ inlay::etch.withAlpha(0.0f), 0.0f, frame.getCentreY(),
                                inlay::etch.withAlpha(0.15f), 0.0f, frame.getBottom() - 20.0f, false });
            g.fillRect(x, frame.getCentreY(), 1.0f, frame.getHeight() * 0.5f - 12.0f);
        }

        g.setColour(inlay::slateDeep);
        g.drawRoundedRectangle(frame, corner, 1.0f);
    }

    static float loudness(const Reel& reel) noexcept {
        return reel.energy * reel.presence * juce::jmin(1.0f, std::abs(reel.speed) * 2.0f);
    }
    static float ageAtHead(const Reel& reel) noexcept {
        return reel.age[static_cast<size_t>(juce::jlimit(0, numBins - 1, static_cast<int>(reel.position * numBins)))];
    }

    void paintReel(juce::Graphics& g, Reel& reel) const {
        using namespace spool::ui;
        const auto bandInner = reel.radius * bandProportion;
        paintHub(g, reel, bandInner - 2.5f);
        paintHead(g, reel, bandInner, loudness(reel));

        for (const auto& flake : reel.flakes)
            if (flake.life > 0.0f) {
                g.setColour(inlay::brass.interpolatedWith(inlay::oxide.brighter(0.6f), 0.45f).withAlpha(juce::jmin(1.0f, flake.life * 1.6f)));
                g.fillEllipse(squareAt(flake.position, flake.size));
            }

        g.setColour(inlay::etch.withAlpha(0.45f + 0.35f * reel.presence));
        reel.cue.draw(g, noteFont(12.0f), describe(reel), reel.cueArea.toFloat());
    }

    juce::String describe(const Reel& reel) const {
        const auto inches = juce::String(juce::roundToInt(reel.length * spool::kInchesPerSecond)) + " in";
        const auto* doing = reel.fullness < 0.0004f && reel.recording < 0.5f ? "blank"
                          : frozen                                           ? "held"
                          : std::abs(transportSpeed) < 0.02f                 ? "stopped"
                          : reel.recording > 0.5f                            ? "recording"
                          : reel.presence < 0.6f                             ? "muted"
                                                                             : "playing";
        return inches + juce::String::fromUTF8(" \xc2\xb7 ") + doing;
    }

    // The shadow, the bare tape round the outside and the pack wound on the hub
    static void paintStill(juce::Graphics& g, const Reel& reel, float bandInner) {
        using namespace spool::ui;
        const auto centre = reel.centre;
        g.setColour(juce::Colours::black.withAlpha(0.42f));
        g.fillEllipse(squareAt(centre.translated(0.0f, 3.5f), reel.radius * 2.0f + 1.0f));

        const auto outer = reel.radius, inner = bandInner - 2.5f;
        juce::Path band;
        band.setUsingNonZeroWinding(false);
        band.addEllipse(squareAt(centre, outer * 2.0f));
        band.addEllipse(squareAt(centre, bandInner * 2.0f));
        g.setGradientFill({ inlay::oxide.withMultipliedBrightness(1.05f), centre.x - outer, centre.y - outer,
                            inlay::oxideDeep, centre.x + outer, centre.y + outer, false });
        g.fillPath(band);
        g.setColour(inlay::etch.withAlpha(0.22f));
        g.drawEllipse(squareAt(centre, outer * 2.0f - 1.0f), 0.9f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawEllipse(squareAt(centre, bandInner * 2.0f), 1.2f);

        // The pack of tape inside, larger for a longer loop
        g.setColour(inlay::slateDeep);
        g.fillEllipse(squareAt(centre, inner * 2.0f));
        const auto pack = inner * juce::jmap(packProportion(reel), 0.46f, 0.90f);
        g.setColour(inlay::oxide.withMultipliedBrightness(0.92f));
        g.fillEllipse(squareAt(centre, pack * 2.0f));
        g.setColour(juce::Colours::black.withAlpha(0.20f));
        for (auto ring = inner * 0.40f; ring < pack - 1.0f; ring += 3.0f)
            g.drawEllipse(squareAt(centre, ring * 2.0f), 0.8f);
        g.setColour(inlay::etch.withAlpha(0.20f));
        g.drawEllipse(squareAt(centre, pack * 2.0f), 0.8f);
    }

    void mapTapePixels() {
        const auto outer = (reels[0].radius - 1.0f) * stillScale, inner = (reels[0].radius * bandProportion + 1.0f) * stillScale;
        const auto reach = static_cast<int>(std::ceil(outer)) + 1;
        tapePixels.clear();
        for (int y = -reach; y < reach; ++y)
            for (int x = -reach; x < reach; ++x) {
                const auto dx = static_cast<float>(x) + 0.5f, dy = static_cast<float>(y) + 0.5f;
                const auto distance = std::sqrt(dx * dx + dy * dy);
                const auto cover = juce::jlimit(0.0f, 1.0f, outer - distance + 0.5f) * juce::jlimit(0.0f, 1.0f, distance - inner + 0.5f);
                if (cover > 0.0f)
                    tapePixels.push_back({ static_cast<int16_t>(x), static_cast<int16_t>(y),
                                           std::atan2(dx, -dy) / twoPi + (dx < 0.0f ? 1.0f : 0.0f),
                                           distance - (outer + inner) * 0.5f, twoPi * distance / static_cast<float>(numBins), cover });
            }
    }

    // One turn of the ring is the whole loop, with its recording printed along it. Hundreds of little bars sixty
    // times a second are slow to draw as shapes, so each pixel of the ring looks up the tape passing through it.
    void composeTape(const juce::Image::BitmapData& pixels, const Reel& reel) const {
        using namespace spool::ui;
        const auto scale = stillScale;
        const auto place = ((reel.centre - reelArea.getPosition().toFloat()) * scale).roundToInt();

        struct Bar { float r = 0, g = 0, b = 0, alpha = 0, halfWidth = 0, halfHeight = 0; };
        std::array<Bar, numBins> bars;
        const auto reach = (reel.radius * (1.0f - bandProportion) * 0.5f - 2.0f) * scale;
        const auto here = static_cast<int>(reel.position * static_cast<float>(numBins));
        for (int bin = 0; bin < numBins; ++bin) {
            const auto level = reel.level[static_cast<size_t>(bin)];
            if (level < 0.0002f)
                continue;
            const auto age = reel.age[static_cast<size_t>(bin)];
            // What has just gone under the head is still warm
            const auto passed = (((reel.speed < 0.0f ? bin - here : here - bin) % numBins) + numBins) % numBins;
            const auto warmth = passed < 16 ? juce::jmin(0.85f, 1.3f * std::exp(-static_cast<float>(passed) * 0.20f) * reel.energy) : 0.0f;
            const auto colour = colourForAge(age).interpolatedWith(inlay::ivory, warmth);
            // Older tape is printed wider and fainter, until the bars run together like fog.
            bars[static_cast<size_t>(bin)] = { colour.getFloatRed() * 255.0f, colour.getFloatGreen() * 255.0f, colour.getFloatBlue() * 255.0f,
                                               juce::jmax(warmth, juce::jmap(age, 0.96f, 0.58f)) * reel.presence,
                                               juce::jmap(age, 0.31f, 0.50f), juce::jmax(0.5f * scale, reach * level) };
        }

        const auto bare = inlay::oxide.interpolatedWith(inlay::oxideDeep, 0.45f);
        const auto bareR = bare.getFloatRed() * 255.0f, bareG = bare.getFloatGreen() * 255.0f, bareB = bare.getFloatBlue() * 255.0f;
        const auto spliceR = inlay::ivory.getFloatRed() * 255.0f, spliceG = inlay::ivory.getFloatGreen() * 255.0f, spliceB = inlay::ivory.getFloatBlue() * 255.0f;
        const auto spliceAlpha = 0.55f + 0.40f * reel.presence;

        for (const auto& pixel : tapePixels) {
            const auto x = place.x + pixel.x, y = place.y + pixel.y;
            if (x < 0 || y < 0 || x >= pixels.width || y >= pixels.height)
                continue;

            // The head is half a turn from the top, and tape still to come lies anticlockwise of it.
            auto along = reel.position + 0.5f - pixel.turn;
            along -= std::floor(along);
            const auto position = along * static_cast<float>(numBins);
            const auto bin = juce::jmin(numBins - 1, static_cast<int>(position));
            const auto& bar = bars[static_cast<size_t>(bin)];

            auto r = bareR, green = bareG, b = bareB;
            const auto blend = [&](float toR, float toG, float toB, float amount) {
                r += (toR - r) * amount;
                green += (toG - green) * amount;
                b += (toB - b) * amount;
            };
            if (bar.alpha > 0.0f) {
                const auto beside = std::abs(position - static_cast<float>(bin) - 0.5f);
                const auto wide = juce::jlimit(0.0f, 1.0f, (bar.halfWidth - beside) * pixel.stretch + 0.5f);
                const auto tall = juce::jlimit(0.0f, 1.0f, bar.halfHeight - std::abs(pixel.across) + 0.5f);
                blend(bar.r, bar.g, bar.b, wide * tall * bar.alpha);
            }

            // The splice: a strip of white tape at the start of the loop, cut on the diagonal
            const auto fromSplice = (along > 0.5f ? along - 1.0f : along) * static_cast<float>(numBins) * pixel.stretch;
            if (std::abs(fromSplice) < 12.0f * scale) {
                const auto cut = std::abs(fromSplice + pixel.across * 0.42f);
                blend(spliceR, spliceG, spliceB, spliceAlpha * juce::jlimit(0.0f, 1.0f, 1.8f * scale - cut + 0.5f));
            }

            auto* under = reinterpret_cast<juce::PixelARGB*>(pixels.getPixelPointer(x, y));
            const auto mix = [cover = pixel.cover](uint8_t below, float above) {
                return static_cast<uint8_t>(static_cast<float>(below) + (above - static_cast<float>(below)) * cover);
            };
            under->setARGB(255, mix(under->getRed(), r), mix(under->getGreen(), green), mix(under->getBlue(), b));
        }
    }

    void paintHub(juce::Graphics& g, Reel& reel, float radius) const {
        using namespace spool::ui;
        const auto centre = reel.centre;

        // An aluminium reel, its openings turning while the light on it stays put
        juce::Path flange;
        flange.setUsingNonZeroWinding(false);
        flange.addEllipse(squareAt(centre, radius * 2.0f));
        flange.addPath(window, juce::AffineTransform::scale(radius).rotated(reel.hub).translated(centre));

        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillPath(flange, juce::AffineTransform::translation(0.0f, 1.6f));
        juce::ColourGradient metal(juce::Colour(0xffd9d1c0), centre.x - radius * 0.75f, centre.y - radius * 0.75f,
                                   juce::Colour(0xff857d6d), centre.x + radius * 0.75f, centre.y + radius * 0.75f, false);
        metal.addColour(0.42, juce::Colour(0xffaea594));
        metal.addColour(0.58, juce::Colour(0xffc4bba9));
        g.setGradientFill(metal);
        g.fillPath(flange);
        g.setColour(inlay::slateDeep.withAlpha(0.55f));
        g.strokePath(flange, juce::PathStrokeType(0.9f));
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.drawEllipse(squareAt(centre, radius * 1.86f), 0.7f);

        // Three screws, so that the turning can be read even at a glance
        for (int i = 0; i < 3; ++i) {
            const auto screw = centre.getPointOnCircumference(radius * 0.62f, reel.hub + pi / 3.0f + twoPi * static_cast<float>(i) / 3.0f);
            g.setColour(inlay::slateDeep.withAlpha(0.60f));
            g.fillEllipse(squareAt(screw, radius * 0.075f));
        }

        // The spindle carries the loop's number, and lights while it records
        const auto spindle = squareAt(centre, radius * 0.46f);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillEllipse(spindle.translated(0.0f, 1.5f));
        g.setGradientFill({ palette::knob.brighter(0.22f), centre.x, spindle.getY(), palette::knob.darker(0.15f), centre.x, spindle.getBottom(), false });
        g.fillEllipse(spindle);
        if (reel.recording > 0.02f) {
            g.setColour(inlay::vermilion.withAlpha(reel.recording));
            g.fillEllipse(spindle.reduced(radius * 0.045f));
        }
        g.setColour(inlay::ivory.withAlpha(0.45f));
        g.drawEllipse(spindle.reduced(0.5f), 0.9f);
        g.setColour(inlay::ivory);
        reel.number.draw(g, strongFont(juce::jlimit(10.0f, 15.0f, radius * 0.20f), 0.0f),
                         juce::String(static_cast<int>(&reel - reels.data()) + 1), spindle);
    }

    void paintHead(juce::Graphics& g, const Reel& reel, float bandInner, float playing) const {
        using namespace spool::ui;
        const auto x = reel.centre.x;
        const auto edge = reel.centre.y + reel.radius;
        const auto recording = reel.recording;

        // A dropout darkens the tape right where it is being read
        if (reel.dropout > 0.03f) {
            juce::Path gap;
            addBar(gap, reel, pi, 0.09f, bandInner + 1.0f, reel.radius - 1.0f);
            g.setColour(inlay::slateDeep.withAlpha(0.80f * juce::jmin(1.0f, reel.dropout * 1.4f)));
            g.fillPath(gap);
        }

        // The gap in the head, across the full width of the tape
        const auto line = juce::Rectangle<float>::leftTopRightBottom(x - 0.8f, reel.centre.y + bandInner - 1.0f, x + 0.8f, edge + 3.0f);
        const auto light = inlay::ivory.interpolatedWith(inlay::vermilion, 0.6f * recording);
        g.setColour(light.withAlpha(0.35f * playing));
        g.fillRoundedRectangle(line.expanded(2.6f, 0.0f), 2.6f);
        g.setColour(light.withAlpha(0.92f));
        g.fillRect(line);

        // Its brass housing, with a record lamp
        const auto housing = juce::Rectangle<float>(34.0f, 14.0f).withCentre({ x, edge + 10.0f });
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(housing.translated(0.0f, 2.0f), 3.0f);
        g.setGradientFill({ inlay::brass.brighter(0.15f), 0.0f, housing.getY(), inlay::brassDark, 0.0f, housing.getBottom(), false });
        g.fillRoundedRectangle(housing, 3.0f);
        g.setColour(inlay::slateDeep.withAlpha(0.55f));
        g.drawRoundedRectangle(housing, 3.0f, 0.8f);
        for (const auto offset : { -11.5f, 11.5f }) {
            g.setColour(inlay::slateDeep.withAlpha(0.55f));
            g.fillEllipse(squareAt(housing.getCentre().translated(offset, 0.0f), 3.2f));
        }
        if (recording > 0.02f) {
            g.setColour(inlay::vermilion.withAlpha(0.35f * recording));
            g.fillEllipse(squareAt(housing.getCentre(), 13.0f));
        }
        g.setColour(inlay::slateDeep.interpolatedWith(inlay::vermilion, recording));
        g.fillEllipse(squareAt(housing.getCentre(), 6.0f));
    }

    // How fast the tape is really going, and which way
    void paintTachometer(juce::Graphics& g) const {
        using namespace spool::ui;
        auto area = tachArea.toFloat();
        const auto speed = std::abs(transportSpeed);
        const bool isMoving = speed > 0.004f;

        g.setFont(strongFont(9.0f, 0.18f));
        g.setColour(inlay::etch.withAlpha(0.72f));
        g.drawText("VARISPEED", area.removeFromTop(14.0f), juce::Justification::centred, false);

        const juce::String number(speed * spool::kInchesPerSecond, 2);
        const auto numberFont = readoutFont(16.0f);
        const auto unitFont = labelFont(8.5f, 0.08f);
        const auto numberWidth = juce::GlyphArrangement::getStringWidth(numberFont, number) + 2.0f;
        const auto unitWidth = juce::GlyphArrangement::getStringWidth(unitFont, "IPS") + 1.0f;
        constexpr float arrowWidth = 13.0f;
        auto line = area.withSizeKeepingCentre(arrowWidth + numberWidth + 4.0f + unitWidth, area.getHeight());

        const auto arrowArea = line.removeFromLeft(arrowWidth);
        juce::Path arrow;
        arrow.addTriangle(-3.5f, -4.0f, -3.5f, 4.0f, 3.5f, 0.0f);
        g.setColour(! isMoving ? inlay::etch.withAlpha(0.30f) : transportSpeed < 0.0f ? inlay::vermilion : inlay::river);
        g.fillPath(arrow, juce::AffineTransform::rotation(transportSpeed < 0.0f ? pi : 0.0f)
                              .translated(arrowArea.getX() + 4.0f, arrowArea.getCentreY()));

        g.setFont(numberFont);
        g.setColour(inlay::ivory);
        g.drawText(number, line.removeFromLeft(numberWidth), juce::Justification::centredLeft, false);
        line.removeFromLeft(4.0f);
        g.setFont(unitFont);
        g.setColour(inlay::etch.withAlpha(0.72f));
        g.drawText("IPS", line.translated(0.0f, 2.0f), juce::Justification::centredLeft, false);
    }

    // --- Members --------------------------------------------------------------------------
    SpoolAudioProcessor& spoolProcessor;
    std::array<std::unique_ptr<spool::ui::LoopStrip>, spool::kNumLoops> strips;
    spool::ui::VarispeedLever lever;
    juce::TextButton reverse { "REVERSE" }, motor { "MOTOR" };
    std::unique_ptr<ButtonAttachment> reverseAttachment, motorAttachment;

    std::array<Reel, spool::kNumLoops> reels;
    juce::Path window;
    juce::Image backdrop;
    juce::Image scene, sceneBase;
    LightMask reelLight, bleedLight;
    std::vector<TapePixel> tapePixels;
    float stillScale = 0.0f;
    juce::Random random;
    double lastTick = 0.0;
    float transportSpeed = 0.0f, shownSpeed = 0.0f;
    bool frozen = false;

    juce::Rectangle<int> panelArea, tachArea, reelArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TapeDeck)
};
