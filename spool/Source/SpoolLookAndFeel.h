#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

// Spool wears the same hardware as Footboard: a warm linen faceplate, letterpress ink and turned
// charcoal knobs, with the tape deck set into it behind slate.

namespace spool::ui {

// ---------------------------------------------------------------------------
// Palette: linen, ink and two printing colours
// ---------------------------------------------------------------------------
namespace palette {
    // The faceplate and everything recessed into it
    inline const juce::Colour linen      { 0xffefe9dc };
    inline const juce::Colour bay        { 0xffe4dccb };
    inline const juce::Colour bed        { 0xffe3dac8 };
    inline const juce::Colour cell       { 0xffd5ccb8 };
    inline const juce::Colour cellOnBeat { 0xffcbc0a9 };
    inline const juce::Colour putty      { 0xffcfc5b2 };
    inline const juce::Colour rule       { 0xffc8bea8 };
    inline const juce::Colour ruleDeep   { 0xffa79b84 };
    inline const juce::Colour paper      { 0xfff8f4ea }; // buttons, menus and anything being typed into
    inline const juce::Colour shade      { 0xff40331f }; // shadows on linen are warm, never black

    // Ink and hardware
    inline const juce::Colour ink        { 0xff1c1a17 };
    inline const juce::Colour label      { 0xff665e53 };
    inline const juce::Colour espresso   { 0xff2c2a27 };
    inline const juce::Colour knob       { 0xff282725 };
    inline const juce::Colour ivory      { 0xfff3ede0 };

    // Accents
    inline const juce::Colour terracotta { 0xffc84e29 };
    inline const juce::Colour teal       { 0xff2c6b74 };
    inline const juce::Colour ochre      { 0xffd99b38 };
}

// The slate box in the middle of the faceplate has its own light, so it has its own colours.
namespace inlay {
    inline const juce::Colour slate      { 0xff192322 };
    inline const juce::Colour slateDeep  { 0xff101817 };
    inline const juce::Colour slateLit   { 0xff24312f };
    inline const juce::Colour etch       { 0xffd9d0be };
    inline const juce::Colour ivory      { 0xffefe9dc };
    inline const juce::Colour vermilion  { 0xffd45730 };
    inline const juce::Colour brass      { 0xffe0a84b };
    inline const juce::Colour brassDark  { 0xff7d5c28 };
    inline const juce::Colour river      { 0xff74a8a2 };
    inline const juce::Colour oxide      { 0xff4a3325 }; // the brown side of the tape
    inline const juce::Colour oxideDeep  { 0xff2b1e17 };
}

// Component properties understood by SpoolLookAndFeel.
namespace property {
    inline const juce::Identifier bipolar { "spoolBipolar" }; // bool: the value arc grows from the centre
    inline const juce::Identifier latch   { "spoolLatch" };   // bool: button with a pilot lamp, filled while it is on
    inline const juce::Identifier pilot   { "spoolPilot" };   // bool: lamp lit whatever the toggle says
    inline const juce::Identifier flash   { "spoolFlash" };   // 0..1: momentary glow
    inline const juce::Identifier chevron { "spoolChevron" }; // int: -1 or +1, drawn instead of text
    inline const juce::Identifier slate   { "spoolSlate" };   // bool: a small dark key, for use on the slate
}

// ---------------------------------------------------------------------------
// Type
// ---------------------------------------------------------------------------
// Sized by point height: JUCE's default height includes ascent and descent, which would
// shrink Avenir Next by roughly a quarter.
inline juce::Font makeFont(const char* family, const char* style, float size, float tracking) {
    return juce::Font(juce::FontOptions(family, style, size).withPointHeight(size).withKerningFactor(tracking));
}

inline juce::Font labelFont(float size, float tracking = 0.12f) { return makeFont("Avenir Next", "Medium", size, tracking); }
inline juce::Font readoutFont(float size) { return makeFont("Avenir Next", "Regular", size, 0.02f); }
inline juce::Font noteFont(float size) { return makeFont("Iowan Old Style", "Italic", size, 0.0f); }
inline juce::Font strongFont(float size, float tracking = 0.14f) { return makeFont("Avenir Next", "Demi Bold", size, tracking); }
inline juce::Font wordmarkFont(float size) { return makeFont("Futura", "Medium", size, 0.0f); }

inline juce::PathStrokeType roundStroke(float thickness) {
    return juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
}

inline juce::Rectangle<float> squareAt(juce::Point<float> centre, float size) {
    return juce::Rectangle<float>(size, size).withCentre(centre);
}

// ---------------------------------------------------------------------------
// Value readouts, parseable when typed back in
// ---------------------------------------------------------------------------
enum class ValueFormat { percent, decibels, seconds, semitones, pan };

inline juce::String minusSign() { return juce::String::charToString(static_cast<juce::juce_wchar>(0x2212)); }

inline juce::String withSign(double value, int places) {
    const auto scale = std::pow(10.0, places);
    const auto rounded = std::round(value * scale) / scale;
    return (rounded > 0.0 ? juce::String("+") : rounded < 0.0 ? minusSign() : juce::String())
         + juce::String(std::abs(rounded), places);
}

inline juce::String formatValue(ValueFormat format, double value) {
    switch (format) {
        case ValueFormat::percent:
            return juce::String(juce::roundToInt(value * 100.0)) + "%";
        case ValueFormat::decibels:
            return withSign(value, 1) + " dB";
        case ValueFormat::seconds:
            return juce::String(value, value < 9.995 ? 2 : 1) + " s";
        case ValueFormat::semitones: {
            const bool isWhole = std::abs(value - std::round(value)) < 0.005;
            return withSign(value, isWhole ? 0 : 2) + " st";
        }
        case ValueFormat::pan: {
            const auto percent = juce::roundToInt(value * 100.0);
            return percent == 0 ? juce::String("C") : (percent < 0 ? "L" : "R") + juce::String(std::abs(percent));
        }
    }
    return {};
}

inline double parseValue(ValueFormat format, const juce::String& text) {
    const auto typed = text.trim().toLowerCase().replace(minusSign(), "-");
    const auto number = typed.retainCharacters("-.0123456789").getDoubleValue();

    switch (format) {
        case ValueFormat::percent:
            return number * 0.01;
        case ValueFormat::decibels:
        case ValueFormat::semitones:
            return number;
        case ValueFormat::seconds:
            // Tape can be measured either way: "60 in" and "60\"" are eight seconds of it.
            return typed.contains("in") || typed.containsChar('"') ? number / 7.5 : number;
        case ValueFormat::pan:
            // Takes "L30", "30 left", "-30" and "R30" alike.
            return (typed.containsChar('l') ? -std::abs(number) : number) * 0.01;
    }
    return number;
}

// ---------------------------------------------------------------------------
// Shared surfaces
// ---------------------------------------------------------------------------
// Something pressed into the linen: shaded along its top edge, catching the light along its bottom one.
inline void paintRecess(juce::Graphics& g, juce::Rectangle<float> area, float corner, juce::Colour floor) {
    g.setColour(palette::paper.withAlpha(0.85f));
    g.drawRoundedRectangle(area.translated(0.0f, 1.0f), corner, 1.0f);
    g.setColour(floor);
    g.fillRoundedRectangle(area, corner);

    {
        juce::Graphics::ScopedSaveState saved(g);
        juce::Path inside;
        inside.addRoundedRectangle(area, corner);
        g.reduceClipRegion(inside);
        g.setGradientFill({ palette::shade.withAlpha(0.13f), 0.0f, area.getY(),
                            palette::shade.withAlpha(0.0f), 0.0f, area.getY() + 5.0f, false });
        g.fillRect(area.withHeight(5.0f));
    }

    g.setColour(palette::rule);
    g.drawRoundedRectangle(area, corner, 1.0f);
}

// A titled bay for a group of knobs.
inline void paintBay(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title) {
    paintRecess(g, area.toFloat().reduced(1.0f), 5.0f, palette::bay);

    const auto font = strongFont(10.0f, 0.20f);
    auto heading = area.reduced(14, 0).withTrimmedTop(7).withHeight(16).toFloat();
    g.setFont(font);
    g.setColour(palette::ink);
    g.drawText(title, heading, juce::Justification::centredLeft, false);

    heading.removeFromLeft(juce::GlyphArrangement::getStringWidth(font, title) + 10.0f);
    g.setColour(palette::rule);
    g.fillRect(heading.withSizeKeepingCentre(heading.getWidth(), 1.0f));
}

// Telemetry crosses threads as plain floats, so anything odd is dropped before it reaches a path.
inline float finiteOr(float value, float fallback) noexcept { return std::isfinite(value) ? value : fallback; }

// Squeezes an open-ended energy into 0..1, generous to quiet hits.
inline float energyToGlow(float energy) noexcept {
    return 1.0f - std::exp(-4.0f * juce::jmax(0.0f, finiteOr(energy, 0.0f)));
}

} // namespace spool::ui

// ---------------------------------------------------------------------------
// Knobs, faders, buttons and menus
// ---------------------------------------------------------------------------
class SpoolLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    SpoolLookAndFeel() {
        using namespace spool::ui;
        const auto clear = juce::Colours::transparentBlack;

        setColour(juce::ResizableWindow::backgroundColourId, palette::linen);

        setColour(juce::Slider::rotarySliderFillColourId, palette::terracotta);
        setColour(juce::Slider::trackColourId, inlay::vermilion); // the only linear faders are on the slate
        setColour(juce::Slider::textBoxTextColourId, palette::ink);
        setColour(juce::Slider::textBoxBackgroundColourId, clear);
        setColour(juce::Slider::textBoxOutlineColourId, clear);
        setColour(juce::Slider::textBoxHighlightColourId, palette::ochre.withAlpha(0.45f));

        setColour(juce::Label::textColourId, palette::ink);
        setColour(juce::Label::textWhenEditingColourId, palette::ink);
        setColour(juce::Label::backgroundWhenEditingColourId, palette::paper);
        setColour(juce::Label::outlineWhenEditingColourId, palette::terracotta);
        setColour(juce::TextEditor::backgroundColourId, palette::paper);
        setColour(juce::TextEditor::textColourId, palette::ink);
        setColour(juce::TextEditor::highlightColourId, palette::ochre.withAlpha(0.45f));
        setColour(juce::TextEditor::highlightedTextColourId, palette::ink);
        setColour(juce::TextEditor::outlineColourId, palette::rule);
        setColour(juce::TextEditor::focusedOutlineColourId, palette::terracotta);
        setColour(juce::CaretComponent::caretColourId, palette::terracotta);

        setColour(juce::TextButton::buttonColourId, palette::paper);
        setColour(juce::TextButton::buttonOnColourId, palette::terracotta);
        setColour(juce::TextButton::textColourOffId, palette::ink);
        setColour(juce::TextButton::textColourOnId, palette::paper);

        setColour(juce::ComboBox::textColourId, palette::ink);
        setColour(juce::ComboBox::backgroundColourId, palette::paper);
        setColour(juce::ComboBox::outlineColourId, palette::rule);
        setColour(juce::ComboBox::arrowColourId, palette::label);

        setColour(juce::PopupMenu::backgroundColourId, palette::paper);
        setColour(juce::PopupMenu::textColourId, palette::ink);
        setColour(juce::PopupMenu::headerTextColourId, palette::label);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, palette::espresso);
        setColour(juce::PopupMenu::highlightedTextColourId, palette::ivory);

        setColour(juce::AlertWindow::backgroundColourId, palette::linen);
        setColour(juce::AlertWindow::textColourId, palette::ink);
        setColour(juce::AlertWindow::outlineColourId, palette::ruleDeep);

        setColour(juce::TooltipWindow::backgroundColourId, palette::espresso);
        setColour(juce::TooltipWindow::textColourId, palette::ivory);
        setColour(juce::TooltipWindow::outlineColourId, palette::ink);
    }

    // --- Knobs -------------------------------------------------------------
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider& slider) override {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
        const auto outer = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f - 1.0f;
        if (outer < 8.0f)
            return;

        const bool isActive = slider.isMouseOverOrDragging();
        const bool isBipolar = slider.getProperties()[spool::ui::property::bipolar];
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const auto centre = bounds.getCentre();
        const auto trackRadius = outer - 2.5f;
        const auto bodyRadius = trackRadius - 5.5f;
        const auto angle = startAngle + position * (endAngle - startAngle);
        const auto origin = isBipolar ? (startAngle + endAngle) * 0.5f : startAngle;

        drawValueArc(g, centre, trackRadius, startAngle, endAngle, origin, angle, accent, isActive);
        if (isBipolar)
            drawCentreMark(g, centre, trackRadius, origin, accent);
        drawKnobBody(g, centre, bodyRadius);
        drawPointer(g, centre, bodyRadius, angle, isActive);
    }

    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* label = LookAndFeel_V4::createSliderTextBox(slider);
        const bool isOnSlate = slider.getProperties()[spool::ui::property::slate];
        label->setFont(spool::ui::readoutFont(isOnSlate ? 11.0f : 11.5f));
        label->setBorderSize(juce::BorderSize<int>(0));
        label->setMinimumHorizontalScale(0.80f);

        // The stock text box makes its editor's background opaque, and a clear one turns black: dark ink on
        // black. Typing happens on paper instead.
        using namespace spool::ui;
        label->setColour(juce::TextEditor::backgroundColourId, palette::paper);
        label->setColour(juce::TextEditor::textColourId, palette::ink);
        label->setColour(juce::Label::textWhenEditingColourId, palette::ink);
        label->setColour(juce::TextEditor::outlineColourId, palette::terracotta);
        label->setColour(juce::TextEditor::focusedOutlineColourId, palette::terracotta);
        return label;
    }

    // --- Slim level faders ---------------------------------------------------
    int getSliderThumbRadius(juce::Slider& slider) override { return slider.isVertical() ? 13 : 4; }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position, float, float,
                          juce::Slider::SliderStyle, juce::Slider& slider) override {
        using namespace spool::ui;
        const auto centreY = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const auto track = juce::Rectangle<float>(static_cast<float>(x), centreY - 1.5f, static_cast<float>(width), 3.0f);
        const bool isActive = slider.isMouseOverOrDragging();
        const auto accent = slider.findColour(juce::Slider::trackColourId);

        g.setColour(inlay::slateDeep);
        g.fillRoundedRectangle(track.expanded(0.5f), 2.0f);
        g.setColour(inlay::etch.withAlpha(0.16f));
        g.drawRoundedRectangle(track.expanded(0.5f), 2.0f, 0.8f);

        g.setColour(isActive ? inlay::brass : accent);
        if (slider.getProperties()[property::bipolar]) {
            const auto middle = track.getCentreX();
            g.fillRect(juce::Rectangle<float>::leftTopRightBottom(juce::jmin(middle, position), track.getY(),
                                                                  juce::jmax(middle, position), track.getBottom()));
            g.setColour(inlay::etch.withAlpha(0.55f));
            g.fillRect(middle - 0.5f, centreY - 4.5f, 1.0f, 9.0f);
        } else {
            g.fillRoundedRectangle(track.withRight(juce::jmax(track.getX(), position)), 1.5f);
        }

        const auto cap = juce::Rectangle<float>(5.0f, 11.0f).withCentre({ position, centreY });
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(cap.translated(0.0f, 1.2f), 1.2f);
        g.setColour(isActive ? palette::paper : inlay::ivory);
        g.fillRoundedRectangle(cap, 1.2f);
        g.setColour(inlay::slate.withAlpha(0.55f));
        g.fillRect(cap.withSizeKeepingCentre(1.0f, 6.0f));
    }

    // --- Buttons -----------------------------------------------------------
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return spool::ui::strongFont(10.5f); }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool isHighlighted, bool isDown) override {
        using namespace spool::ui;

        const bool isLatch = button.getProperties()[property::latch];
        const auto flash = static_cast<float>(button.getProperties()[property::flash]);
        const auto lit = button.getToggleState() && isLatch ? 1.0f : juce::jlimit(0.0f, 1.0f, flash);
        const auto area = button.getLocalBounds().toFloat().reduced(2.0f);
        const auto accent = button.findColour(juce::TextButton::buttonOnColourId);
        constexpr float corner = 3.5f;

        if (button.getProperties()[property::slate]) {
            // On the slate a key stays dark and only its lamp and rim light up, so the reels keep the attention.
            const auto face = isDown ? inlay::slateDeep : inlay::slateLit.brighter(isHighlighted ? 0.10f : 0.0f);
            g.setColour(juce::Colours::black.withAlpha(0.35f));
            g.fillRoundedRectangle(area.translated(0.0f, 1.0f), corner);
            g.setColour(face.interpolatedWith(accent, isLatch ? 0.16f * lit : 0.75f * lit));
            g.fillRoundedRectangle(area, corner);
            g.setColour(inlay::etch.withAlpha(isHighlighted ? 0.36f : 0.20f).interpolatedWith(accent, 0.85f * lit));
            g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
            return;
        }

        // A flat key standing just proud of the linen; it loses its shadow as it goes down.
        if (! isDown) {
            g.setColour(palette::shade.withAlpha(0.20f));
            g.fillRoundedRectangle(area.translated(0.0f, 1.2f), corner);
        }

        const auto resting = isDown ? palette::putty : (isHighlighted ? palette::linen : palette::paper);
        const auto on = isDown ? accent.darker(0.18f) : (isHighlighted ? accent.brighter(0.08f) : accent);
        g.setColour(resting.interpolatedWith(on, lit));
        g.fillRoundedRectangle(area, corner);

        g.setColour((isHighlighted ? palette::ruleDeep : palette::rule).interpolatedWith(accent.darker(0.30f), lit));
        g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool isHighlighted, bool isDown) override {
        using namespace spool::ui;

        const auto nudge = isDown ? 0.75f : 0.0f;
        auto area = button.getLocalBounds().toFloat().translated(0.0f, nudge);
        const auto isOn = button.getToggleState();

        if (const int direction = button.getProperties()[property::chevron]; direction != 0) {
            drawChevron(g, area.getCentre(), direction > 0 ? 0.0f : juce::MathConstants<float>::pi, 3.6f,
                        isHighlighted ? palette::terracotta : palette::ink);
            return;
        }

        if (button.getProperties()[property::slate]) {
            if (button.getProperties()[property::latch]) {
                const auto accent = button.findColour(juce::TextButton::buttonOnColourId);
                const auto lamp = squareAt({ area.getX() + 9.0f, area.getCentreY() }, 4.6f);
                if (isOn) {
                    g.setColour(accent.withAlpha(0.30f));
                    g.fillEllipse(lamp.expanded(2.4f));
                }
                g.setColour(isOn ? accent.brighter(0.15f) : inlay::slateDeep);
                g.fillEllipse(lamp);
                if (! isOn) {
                    g.setColour(inlay::etch.withAlpha(0.35f));
                    g.drawEllipse(lamp, 0.8f);
                }
                area = area.withTrimmedLeft(14.0f).withTrimmedRight(4.0f);
            }
            g.setFont(strongFont(8.8f, button.getWidth() < 46 ? 0.02f : 0.08f));
            g.setColour(inlay::ivory.withAlpha(isOn || ! button.getProperties()[property::latch] ? 0.95f : 0.62f));
            g.drawFittedText(button.getButtonText(), area.toNearestInt(), juce::Justification::centred, 1, 0.75f);
            return;
        }

        if (button.getProperties()[property::latch]) {
            // On, the lamp is a hole punched in the coloured key. Off, it lights only if the host is running us.
            const bool isPiloted = button.getProperties()[property::pilot];
            const auto lamp = squareAt({ area.getX() + 13.0f, area.getCentreY() }, 5.0f);
            g.setColour(isOn ? palette::paper
                             : isPiloted ? button.findColour(juce::TextButton::buttonOnColourId) : palette::rule);
            g.fillEllipse(lamp);
            if (! isOn) {
                g.setColour(palette::ruleDeep);
                g.drawEllipse(lamp, 0.8f);
            }
            area = area.withTrimmedLeft(17.0f).withTrimmedRight(4.0f);
        }

        g.setFont(getTextButtonFont(button, button.getHeight()));
        const auto flash = juce::jlimit(0.0f, 1.0f, static_cast<float>(button.getProperties()[property::flash]));
        g.setColour(button.findColour(juce::TextButton::textColourOffId)
                        .interpolatedWith(button.findColour(juce::TextButton::textColourOnId), isOn ? 1.0f : flash));
        g.drawFittedText(button.getButtonText(), area.toNearestInt(), juce::Justification::centred, 1, 0.80f);
    }

    // --- Combo boxes and menus ---------------------------------------------
    juce::Font getComboBoxFont(juce::ComboBox&) override { return spool::ui::readoutFont(13.0f); }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int, int, int, int, juce::ComboBox& box) override {
        const auto area = juce::Rectangle<int>(width, height).toFloat();
        const bool isActive = isButtonDown || box.isMouseOver(true) || box.isPopupActive();

        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(area.reduced(0.5f), 4.0f);
        g.setColour(isActive ? spool::ui::palette::ruleDeep : box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);

        drawChevron(g, { area.getRight() - 12.0f, area.getCentreY() }, juce::MathConstants<float>::halfPi, 3.2f,
                    isActive ? spool::ui::palette::terracotta : box.findColour(juce::ComboBox::arrowColourId));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(5, 1, juce::jmax(0, box.getWidth() - 25), box.getHeight() - 2);
        label.setFont(getComboBoxFont(box));
        label.setMinimumHorizontalScale(0.75f);
    }

    void drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label& label) override {
        g.setColour(box.findColour(juce::ComboBox::textColourId));
        g.setFont(getComboBoxFont(box));
        g.drawFittedText(box.getTextWhenNothingSelected(),
                         label.getBorderSize().subtractedFrom(label.getBounds()),
                         label.getJustificationType(), 1, 0.70f);
    }

    juce::Font getPopupMenuFont() override { return spool::ui::readoutFont(14.0f); }

    int getPopupMenuBorderSize() override { return 5; }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override {
        g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
        g.setColour(spool::ui::palette::ruleDeep);
        g.drawRect(0, 0, width, height, 1);
    }

    // A ruled gutter between the columns of a long menu
    int getPopupMenuColumnSeparatorWidthWithOptions(const juce::PopupMenu::Options&) override { return 9; }

    void drawPopupMenuColumnSeparatorWithOptions(juce::Graphics& g, const juce::Rectangle<int>& area,
                                                 const juce::PopupMenu::Options&) override {
        g.setColour(spool::ui::palette::rule);
        g.fillRect(area.withSizeKeepingCentre(1, juce::jmax(0, area.getHeight() - 16)));
    }

    void drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area,
                                    const juce::String& sectionName) override {
        g.setFont(spool::ui::strongFont(9.5f, 0.16f));
        g.setColour(findColour(juce::PopupMenu::headerTextColourId));
        g.drawText(sectionName.toUpperCase(), area.reduced(12, 0).withTrimmedBottom(3),
                   juce::Justification::bottomLeft, true);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                           bool isHighlighted, bool isTicked, bool, const juce::String& text,
                           const juce::String&, const juce::Drawable*, const juce::Colour*) override {
        using namespace spool::ui;

        if (isSeparator) {
            g.setColour(palette::rule);
            g.fillRect(area.withSizeKeepingCentre(area.getWidth() - 20, 1));
            return;
        }

        const bool isChosen = isHighlighted && isActive;
        if (isChosen) {
            g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
            g.fillRoundedRectangle(area.toFloat().reduced(4.0f, 1.0f), 3.0f);
        }

        if (isTicked) {
            g.setColour(palette::terracotta);
            g.fillEllipse(squareAt({ static_cast<float>(area.getX()) + 13.0f, static_cast<float>(area.getCentreY()) }, 4.5f));
        }

        g.setFont(getPopupMenuFont());
        g.setColour(findColour(isChosen ? juce::PopupMenu::highlightedTextColourId : juce::PopupMenu::textColourId)
                        .withMultipliedAlpha(isActive ? 1.0f : 0.4f));
        g.drawFittedText(text, area.withTrimmedLeft(23).withTrimmedRight(10), juce::Justification::centredLeft, 1);
    }

    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int,
                                   int& idealWidth, int& idealHeight) override {
        idealHeight = isSeparator ? 9 : 24;
        idealWidth = isSeparator ? 50
                                 : juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + 44;
    }

    // --- Window corner -----------------------------------------------------
    void drawCornerResizer(juce::Graphics& g, int width, int height, bool isMouseOver, bool isDragging) override {
        g.setColour(isMouseOver || isDragging ? spool::ui::palette::label : spool::ui::palette::ruleDeep);
        const auto right = static_cast<float>(width) - 3.0f;
        const auto bottom = static_cast<float>(height) - 3.0f;
        for (const auto length : { 4.0f, 8.0f })
            g.drawLine(right - length, bottom, right, bottom - length, 1.0f);
    }

private:
    static void drawChevron(juce::Graphics& g, juce::Point<float> centre, float rotation, float size,
                            juce::Colour colour) {
        juce::Path chevron;
        chevron.startNewSubPath(-size * 0.5f, -size);
        chevron.lineTo(size * 0.5f, 0.0f);
        chevron.lineTo(-size * 0.5f, size);

        g.setColour(colour);
        g.strokePath(chevron, spool::ui::roundStroke(1.4f),
                     juce::AffineTransform::rotation(rotation).translated(centre));
    }

    static void drawValueArc(juce::Graphics& g, juce::Point<float> centre, float radius, float start, float end,
                             float origin, float value, juce::Colour accent, bool isActive) {
        using namespace spool::ui;

        // A groove of darker putty, routed into the linen
        juce::Path track;
        track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, end, true);
        g.setColour(palette::ruleDeep.withAlpha(0.75f));
        g.strokePath(track, roundStroke(5.0f));
        g.setColour(palette::putty);
        g.strokePath(track, roundStroke(3.8f));

        if (std::abs(value - origin) < 0.01f)
            return;

        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f,
                          juce::jmin(origin, value), juce::jmax(origin, value), true);
        g.setColour(isActive ? accent.brighter(0.12f) : accent);
        g.strokePath(arc, roundStroke(isActive ? 4.2f : 3.4f));
    }

    static void drawCentreMark(juce::Graphics& g, juce::Point<float> centre, float radius, float angle,
                               juce::Colour accent) {
        g.setColour(accent);
        g.fillEllipse(spool::ui::squareAt(centre.getPointOnCircumference(radius, angle), 4.4f));
    }

    static void drawKnobBody(juce::Graphics& g, juce::Point<float> centre, float radius) {
        using namespace spool::ui;
        const auto body = squareAt(centre, radius * 2.0f);

        // Contact shadow on the linen
        g.setColour(palette::shade.withAlpha(0.16f));
        g.fillEllipse(body.translated(0.0f, 2.6f).expanded(0.8f));
        g.setColour(palette::shade.withAlpha(0.28f));
        g.fillEllipse(body.translated(0.0f, 1.2f));

        // Matte skirt, with a hard machined edge
        g.setColour(palette::knob.darker(0.35f));
        g.fillEllipse(body);
        g.setGradientFill({ palette::ivory.withAlpha(0.42f), centre.x, body.getY(),
                            palette::ivory.withAlpha(0.03f), centre.x, centre.y, false });
        g.drawEllipse(body.reduced(0.6f), 0.9f);

        // Turned cap
        const auto cap = body.reduced(radius * 0.13f);
        g.setGradientFill({ palette::knob.brighter(0.14f), centre.x, cap.getY(),
                            palette::knob, centre.x, cap.getBottom(), false });
        g.fillEllipse(cap);

        // Lathe marks: each ring catches the light on two opposite sides, as brushed metal does
        juce::ColourGradient brushed(palette::ivory.withAlpha(0.15f), cap.getTopLeft(),
                                     palette::ivory.withAlpha(0.10f), cap.getBottomRight(), false);
        brushed.addColour(0.36, palette::ivory.withAlpha(0.015f));
        brushed.addColour(0.64, palette::ivory.withAlpha(0.015f));
        g.setGradientFill(brushed);
        for (const auto proportion : { 0.24f, 0.42f, 0.60f, 0.78f, 0.96f })
            g.drawEllipse(squareAt(centre, cap.getWidth() * proportion), 0.7f);
    }

    static void drawPointer(juce::Graphics& g, juce::Point<float> centre, float radius, float angle, bool isActive) {
        using namespace spool::ui;
        juce::Path pointer;
        pointer.startNewSubPath(centre.getPointOnCircumference(radius * 0.38f, angle));
        pointer.lineTo(centre.getPointOnCircumference(radius * 0.86f, angle));
        g.setColour(isActive ? juce::Colours::white : palette::ivory);
        g.strokePath(pointer, roundStroke(2.0f));
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpoolLookAndFeel)
};
