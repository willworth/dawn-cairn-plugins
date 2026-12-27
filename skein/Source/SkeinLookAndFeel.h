#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>

namespace skein::ui {

// ---------------------------------------------------------------------------
// Palette: a cedar-and-brass luthier's desk
// ---------------------------------------------------------------------------
namespace palette {
    inline const juce::Colour chassis   { 0xff151311 };
    inline const juce::Colour well      { 0xff0f0d0b };
    inline const juce::Colour panel     { 0xff1d1a17 };
    inline const juce::Colour hairline  { 0xff332d27 };
    inline const juce::Colour bronze    { 0xff4a4036 };
    inline const juce::Colour ink       { 0xffefe7da };
    inline const juce::Colour stone     { 0xff9b9184 };
    inline const juce::Colour amber     { 0xffd89448 };
    inline const juce::Colour verdigris { 0xff6ca593 };
    inline const juce::Colour cream     { 0xffe2cfaf };
}

// Component properties understood by SkeinLookAndFeel.
namespace property {
    inline const juce::Identifier materialDial { "skeinMaterialDial" }; // bool: draw WOOD/WIRE/GLASS/STONE
    inline const juce::Identifier latch        { "skeinLatch" };        // bool: button with a pilot lamp
    inline const juce::Identifier chevron      { "skeinChevron" };      // int: -1 or +1, drawn instead of text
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
inline juce::Font wordmarkFont(float size) { return makeFont("Optima", "Regular", size, 0.34f); }

// ---------------------------------------------------------------------------
// Value readouts, shared by every knob and parseable when typed back in
// ---------------------------------------------------------------------------
enum class ValueFormat { percent, seconds, decibels, material };

inline constexpr std::array<const char*, 4> materialNames { "Wood", "Wire", "Glass", "Stone" };

inline juce::String formatMaterial(double value) {
    const auto scaled = juce::jlimit(0.0, 3.0, value * 3.0);
    const auto nearest = juce::roundToInt(scaled);

    if (std::abs(scaled - nearest) <= 0.25)
        return materialNames[static_cast<size_t>(nearest)];

    const auto lower = static_cast<size_t>(juce::jlimit(0, 2, static_cast<int>(scaled)));
    return juce::String(materialNames[lower]) + " + " + materialNames[lower + 1];
}

inline juce::String formatValue(ValueFormat format, double value) {
    switch (format) {
        case ValueFormat::percent:
            return juce::String(juce::roundToInt(value * 100.0)) + "%";
        case ValueFormat::seconds:
            return value < 0.9995 ? juce::String(juce::roundToInt(value * 1000.0)) + "ms"
                                  : juce::String(value, 1) + "s";
        case ValueFormat::decibels: {
            const auto rounded = juce::roundToInt(value * 10.0) / 10.0;
            return (rounded > 0.0 ? "+" : "") + juce::String(rounded, 1) + " dB";
        }
        case ValueFormat::material:
            return formatMaterial(value);
    }
    return {};
}

inline double parseValue(ValueFormat format, const juce::String& text) {
    const auto trimmed = text.trim().toLowerCase();
    const auto number = trimmed.retainCharacters("-.0123456789").getDoubleValue();

    switch (format) {
        case ValueFormat::percent:
            return number * 0.01;
        case ValueFormat::seconds:
            return trimmed.contains("ms") ? number * 0.001 : number;
        case ValueFormat::decibels:
            return number;
        case ValueFormat::material:
            for (size_t i = 0; i < materialNames.size(); ++i)
                if (trimmed == juce::String(materialNames[i]).toLowerCase())
                    return static_cast<double>(i) / 3.0;
            return number * 0.01;
    }
    return number;
}

} // namespace skein::ui

// ---------------------------------------------------------------------------
// Knobs, buttons and menus
// ---------------------------------------------------------------------------
class SkeinLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    SkeinLookAndFeel() {
        using namespace skein::ui;
        const auto clear = juce::Colours::transparentBlack;

        setColour(juce::ResizableWindow::backgroundColourId, palette::chassis);

        setColour(juce::Slider::rotarySliderFillColourId, palette::amber);
        setColour(juce::Slider::textBoxTextColourId, palette::ink);
        setColour(juce::Slider::textBoxBackgroundColourId, clear);
        setColour(juce::Slider::textBoxOutlineColourId, clear);
        setColour(juce::Slider::textBoxHighlightColourId, palette::amber.withAlpha(0.35f));

        setColour(juce::Label::textColourId, palette::ink);
        setColour(juce::Label::textWhenEditingColourId, palette::ink);
        setColour(juce::Label::outlineWhenEditingColourId, palette::bronze);
        setColour(juce::TextEditor::focusedOutlineColourId, palette::bronze);
        setColour(juce::TextEditor::highlightedTextColourId, palette::ink);
        setColour(juce::CaretComponent::caretColourId, palette::amber);

        setColour(juce::TextButton::textColourOffId, palette::ink);
        setColour(juce::TextButton::textColourOnId, palette::amber);

        setColour(juce::ComboBox::textColourId, palette::ink);
        setColour(juce::ComboBox::backgroundColourId, palette::well);
        setColour(juce::ComboBox::outlineColourId, palette::hairline);
        setColour(juce::ComboBox::arrowColourId, palette::stone);

        setColour(juce::PopupMenu::backgroundColourId, palette::panel);
        setColour(juce::PopupMenu::textColourId, palette::ink);
        setColour(juce::PopupMenu::headerTextColourId, palette::stone);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, palette::hairline);
        setColour(juce::PopupMenu::highlightedTextColourId, palette::ink);
    }

    // --- Knobs -------------------------------------------------------------
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider& slider) override {
        using namespace skein::ui;

        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
        const bool isMaterialDial = slider.getProperties()[property::materialDial];
        const bool isActive = slider.isMouseOverOrDragging();
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

        // The material dial keeps a margin so its four names can sit around the arc.
        const auto outer = isMaterialDial
            ? juce::jmin(bounds.getWidth() * 0.5f - 34.0f, bounds.getHeight() * 0.5f - 4.0f)
            : juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f - 1.0f;
        if (outer < 8.0f)
            return;

        const auto centre = bounds.getCentre();
        const auto trackRadius = outer - 2.5f;
        const auto bodyRadius = trackRadius - (isMaterialDial ? 7.0f : 5.0f);
        const auto angle = startAngle + position * (endAngle - startAngle);

        drawValueArc(g, centre, trackRadius, startAngle, angle, endAngle, accent, isActive);
        if (isMaterialDial)
            drawMaterialNames(g, centre, trackRadius, startAngle, endAngle, position);
        drawKnobBody(g, centre, bodyRadius, isMaterialDial);
        drawPointer(g, centre, bodyRadius, angle, isActive);
    }

    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* label = LookAndFeel_V4::createSliderTextBox(slider);
        label->setFont(skein::ui::readoutFont(11.5f));
        label->setBorderSize(juce::BorderSize<int>(0));
        label->setMinimumHorizontalScale(0.85f);
        return label;
    }

    // --- Buttons -----------------------------------------------------------
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return skein::ui::labelFont(10.5f, 0.14f); }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool isHighlighted, bool isDown) override {
        using namespace skein::ui;

        const auto isLit = button.getToggleState() && static_cast<bool>(button.getProperties()[property::latch]);
        const auto area = button.getLocalBounds().toFloat().reduced(2.0f);
        constexpr float corner = 4.0f;

        if (isLit) {
            g.setColour(palette::amber.withAlpha(0.10f));
            g.fillRoundedRectangle(area.expanded(2.0f), corner + 2.0f);
        }

        auto face = isDown ? palette::well : (isHighlighted ? palette::hairline : palette::panel);
        if (isLit)
            face = face.interpolatedWith(palette::amber, 0.16f);

        g.setColour(face);
        g.fillRoundedRectangle(area, corner);

        if (! isDown) {
            g.setColour(palette::cream.withAlpha(isHighlighted ? 0.10f : 0.05f));
            g.fillRect(area.reduced(corner, 0.0f).removeFromTop(1.0f).translated(0.0f, 1.0f));
        }

        g.setColour(isLit ? palette::amber.withAlpha(0.75f)
                          : (isHighlighted ? palette::bronze : palette::hairline));
        g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool isHighlighted, bool isDown) override {
        using namespace skein::ui;

        const auto nudge = isDown ? 0.75f : 0.0f;
        auto area = button.getLocalBounds().toFloat().translated(0.0f, nudge);
        const auto isOn = button.getToggleState();

        if (const int direction = button.getProperties()[property::chevron]; direction != 0) {
            drawChevron(g, area.getCentre(), direction > 0 ? 0.0f : juce::MathConstants<float>::pi, 3.6f,
                        isHighlighted ? palette::ink : palette::stone);
            return;
        }

        if (button.getProperties()[property::latch]) {
            const auto lamp = juce::Rectangle<float>(5.0f, 5.0f)
                                  .withCentre({ area.getX() + 14.0f, area.getCentreY() });
            if (isOn) {
                g.setColour(palette::amber.withAlpha(0.28f));
                g.fillEllipse(lamp.expanded(3.0f));
            }
            g.setColour(isOn ? palette::amber : palette::bronze);
            g.fillEllipse(lamp);
            area.removeFromLeft(14.0f);
        }

        g.setFont(getTextButtonFont(button, button.getHeight()));
        g.setColour(button.findColour(isOn ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                        .withMultipliedAlpha(isHighlighted || isOn ? 1.0f : 0.86f));
        g.drawText(button.getButtonText(), area, juce::Justification::centred, false);
    }

    // --- Combo boxes and menus ---------------------------------------------
    juce::Font getComboBoxFont(juce::ComboBox&) override { return skein::ui::readoutFont(13.5f); }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int, int, int, int, juce::ComboBox& box) override {
        const auto area = juce::Rectangle<int>(width, height).toFloat();
        const bool isActive = isButtonDown || box.isMouseOver(true) || box.isPopupActive();

        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(area.reduced(0.5f), 4.0f);
        g.setColour(isActive ? skein::ui::palette::bronze : box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);

        drawChevron(g, { area.getRight() - 13.0f, area.getCentreY() }, juce::MathConstants<float>::halfPi, 3.2f,
                    isActive ? skein::ui::palette::ink : box.findColour(juce::ComboBox::arrowColourId));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(6, 1, juce::jmax(0, box.getWidth() - 28), box.getHeight() - 2);
        label.setFont(getComboBoxFont(box));
    }

    void drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label& label) override {
        g.setColour(box.findColour(juce::ComboBox::textColourId));
        g.setFont(getComboBoxFont(box));
        g.drawFittedText(box.getTextWhenNothingSelected(),
                         label.getBorderSize().subtractedFrom(label.getBounds()),
                         label.getJustificationType(), 1, 0.85f);
    }

    juce::Font getPopupMenuFont() override { return skein::ui::readoutFont(14.0f); }

    int getPopupMenuBorderSize() override { return 5; }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override {
        g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
        g.setColour(skein::ui::palette::bronze);
        g.drawRect(0, 0, width, height, 1);
    }

    void drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area,
                                    const juce::String& sectionName) override {
        g.setFont(skein::ui::labelFont(9.5f, 0.16f));
        g.setColour(findColour(juce::PopupMenu::headerTextColourId));
        g.drawText(sectionName.toUpperCase(), area.reduced(12, 0).withTrimmedBottom(3),
                   juce::Justification::bottomLeft, true);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                           bool isHighlighted, bool isTicked, bool, const juce::String& text,
                           const juce::String&, const juce::Drawable*, const juce::Colour*) override {
        using namespace skein::ui;

        if (isSeparator) {
            g.setColour(palette::hairline);
            g.fillRect(area.reduced(10, 0).withSizeKeepingCentre(area.getWidth() - 20, 1));
            return;
        }

        if (isHighlighted && isActive) {
            g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
            g.fillRoundedRectangle(area.toFloat().reduced(4.0f, 1.0f), 3.0f);
        }

        if (isTicked) {
            g.setColour(palette::amber);
            g.fillEllipse(juce::Rectangle<float>(4.5f, 4.5f)
                              .withCentre({ static_cast<float>(area.getX()) + 13.0f,
                                            static_cast<float>(area.getCentreY()) }));
        }

        g.setFont(getPopupMenuFont());
        g.setColour(findColour(juce::PopupMenu::textColourId).withMultipliedAlpha(isActive ? 1.0f : 0.4f));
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
        g.setColour(isMouseOver || isDragging ? skein::ui::palette::stone : skein::ui::palette::bronze);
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
        g.strokePath(chevron, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                     juce::AffineTransform::rotation(rotation).translated(centre));
    }

    static void drawValueArc(juce::Graphics& g, juce::Point<float> centre, float radius, float start, float value,
                             float end, juce::Colour accent, bool isActive) {
        using namespace skein::ui;
        const auto stroke = [](float thickness) {
            return juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        };

        juce::Path track;
        track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, end, true);
        g.setColour(palette::hairline);
        g.strokePath(track, stroke(4.0f));
        g.setColour(palette::well);
        g.strokePath(track, stroke(2.8f));

        if (value - start < 0.01f)
            return;

        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, value, true);
        g.setColour(accent.withAlpha(isActive ? 0.30f : 0.16f));
        g.strokePath(arc, stroke(5.5f));
        g.setColour(isActive ? accent.brighter(0.15f) : accent);
        g.strokePath(arc, stroke(2.0f));
    }

    static void drawKnobBody(juce::Graphics& g, juce::Point<float> centre, float radius, bool isLarge) {
        using namespace skein::ui;
        const auto body = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre);

        // Contact shadow on the panel
        g.setColour(juce::Colours::black.withAlpha(0.22f));
        g.fillEllipse(body.translated(0.0f, 2.5f).expanded(0.5f));
        g.setColour(juce::Colours::black.withAlpha(0.30f));
        g.fillEllipse(body.translated(0.0f, 1.2f));

        // Turned bronze skirt
        g.setGradientFill({ juce::Colour(0xff574b3f), body.getX() + radius * 0.5f, body.getY(),
                            juce::Colour(0xff241f1a), body.getRight() - radius * 0.4f, body.getBottom(), false });
        g.fillEllipse(body);

        g.setGradientFill({ palette::cream.withAlpha(0.34f), centre.x, body.getY(),
                            palette::cream.withAlpha(0.02f), centre.x, centre.y + radius * 0.4f, false });
        g.drawEllipse(body.reduced(0.5f), 1.0f);

        // Inner bevel: the cap is dished, so its light runs the other way
        const auto cap = body.reduced(radius * 0.20f);
        g.setGradientFill({ juce::Colour(0xff28231e), centre.x, cap.getY(),
                            juce::Colour(0xff3b332b), centre.x, cap.getBottom(), false });
        g.fillEllipse(cap);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.drawEllipse(cap, 0.8f);

        if (isLarge) {
            // Faint lathe marks, only where there is room for them to read
            g.setColour(palette::cream.withAlpha(0.045f));
            for (const auto inset : { 0.34f, 0.48f, 0.62f })
                g.drawEllipse(body.reduced(radius * inset), 0.7f);
        }
    }

    static void drawPointer(juce::Graphics& g, juce::Point<float> centre, float radius, float angle, bool isActive) {
        using namespace skein::ui;
        const auto inner = centre.getPointOnCircumference(radius * 0.46f, angle);
        const auto tip = centre.getPointOnCircumference(radius * 0.90f, angle);

        juce::Path pointer;
        pointer.startNewSubPath(inner);
        pointer.lineTo(tip);
        const juce::PathStrokeType shadow(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        const juce::PathStrokeType line(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.strokePath(pointer, shadow);
        g.setColour(isActive ? palette::ink : palette::cream);
        g.strokePath(pointer, line);
    }

    static void drawMaterialNames(juce::Graphics& g, juce::Point<float> centre, float radius, float start, float end,
                                  float position) {
        using namespace skein::ui;
        const auto font = labelFont(8.5f, 0.10f);
        g.setFont(font);

        for (size_t i = 0; i < materialNames.size(); ++i) {
            const auto proportion = static_cast<float>(i) / 3.0f;
            const auto angle = start + proportion * (end - start);
            const auto nearness = juce::jlimit(0.0f, 1.0f, 1.0f - std::abs(position - proportion) * 3.0f);
            const auto colour = palette::stone.interpolatedWith(palette::ink, nearness);

            g.setColour(colour.withMultipliedAlpha(0.7f));
            g.drawLine({ centre.getPointOnCircumference(radius + 3.5f, angle),
                         centre.getPointOnCircumference(radius + 6.0f, angle) }, 1.0f);

            const auto text = juce::String(materialNames[i]).toUpperCase();
            const auto textWidth = juce::GlyphArrangement::getStringWidth(font, text) + 2.0f;
            const auto anchor = centre.getPointOnCircumference(radius + 9.0f, angle);
            const auto isLeft = i < 2;
            g.setColour(colour);
            g.drawText(text, juce::Rectangle<float>(isLeft ? anchor.x - textWidth : anchor.x, anchor.y - 6.0f,
                                                    textWidth, 12.0f),
                       isLeft ? juce::Justification::centredRight : juce::Justification::centredLeft, false);
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkeinLookAndFeel)
};
