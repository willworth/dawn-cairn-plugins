#pragma once

// Parts shared by the see-through teaching effects: a switch that shows all its
// choices, a scrolling record of what the engine did, and the Guided Ears notebook.
#include "Glass.h"
#include "Panel.h"
#include <numeric>

namespace dawn::ui::glass {

inline String words(const char* s) { return String::fromUTF8(s); }

// One line of help for both the tooltip and the help line under the knobs.
inline void explain(juce::Component& c, const String& tip) {
    c.getProperties().set("help", tip);
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&c)) client->setTooltip(tip);
}

// Wrapped text. Returns the height it takes, and draws it if given somewhere to draw.
inline float paragraph(Graphics* g, Box area, const String& s, const juce::Font& font, Colour colour) {
    juce::AttributedString copy;
    copy.append(s, font, colour);
    copy.setWordWrap(juce::AttributedString::byWord);
    copy.setJustification(Justification::topLeft);
    juce::TextLayout layout;
    layout.createLayout(copy, area.getWidth());
    if (g != nullptr) layout.draw(*g, area.withHeight(layout.getHeight() + 2.f));
    return layout.getHeight();
}

// Decibels to pixels and back, the same scale everywhere in one picture.
struct Axis {
    float top = 0, bottom = 1, high = 0, low = -60;
    float pixelsPerDb() const noexcept { return (bottom - top) / (high - low); }
    float y(float level) const noexcept { return top + (high - std::clamp(level, low, high)) * pixelsPerDb(); }
    float level(float y0) const noexcept { return std::clamp(high - (y0 - top) / pixelsPerDb(), low, high); }
};

// A real button whose owner draws it. It never takes the keyboard from the host.
class Press final : public juce::Button {
public:
    using Look = std::function<void(Graphics&, Box, bool over, bool down)>;
    Press(const String& title, const String& id, Look draw) : Button(title), look(std::move(draw)) {
        setTitle(title);
        setComponentID(id);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
    }
    void paintButton(Graphics& g, bool over, bool down) override { look(g, getLocalBounds().toFloat(), over, down); }
private:
    Look look;
};

// Every option of a choice parameter side by side, so comparing them is one click.
class Switch final : public juce::Component {
public:
    Switch(ProcessorBase& unit, size_t parameter, Theme colours, const juce::StringArray& tips)
        : theme(colours),
          link(unit.parameter(parameter), [this](float v) { select(juce::roundToInt(v)); }) {
        const auto& spec = unit.specs[parameter];
        setTitle(spec.name);
        setComponentID(spec.id);
        explain(*this, spec.tip);
        const auto labels = juce::StringArray::fromTokens(spec.labels, "|", "");
        for (int i = 0; i < labels.size(); ++i) {
            auto key = std::make_unique<Press>(String(spec.name) + ": " + labels[i], labels[i],
                [this, i, label = labels[i]](Graphics& g, Box area, bool over, bool down) { drawKey(g, area, label, i, over, down); });
            key->onClick = [this, i] { link.setValueAsCompleteGesture(static_cast<float>(i)); };
            key->setRadioGroupId(1);
            explain(*key, i < tips.size() ? tips[i] : String(spec.tip));
            addAndMakeVisible(*key);
            keys.push_back(std::move(key));
        }
        link.sendInitialUpdate();
    }
    int selected() const noexcept { return current; }
    // When each choice stands for something that has its own colour on the stage, its key wears that colour.
    void tint(std::vector<Colour> perKey) { tints = std::move(perKey); repaint(); }
    // A choice that has nothing to offer just now stays pressable but is written faintly.
    void fade(int key, bool on) {
        if (std::exchange(faded, on ? key : -1) != faded) repaint();
    }
    void resized() override {
        // Long names get more room, so the padding round every name is the same.
        std::vector<float> widths;
        for (const auto& key : keys)
            widths.push_back(juce::GlyphArrangement::getStringWidth(type(10.7f, .126f, true), key->getComponentID().toUpperCase()));
        const auto sum = std::accumulate(widths.begin(), widths.end(), 0.f);
        const auto pad = (static_cast<float>(getWidth()) - 4.f - sum) / static_cast<float>(keys.size());
        float x = 2.f;
        for (size_t i = 0; i < keys.size(); ++i) {
            const auto next = x + widths[i] + pad;
            keys[i]->setBounds(Rect::leftTopRightBottom(juce::roundToInt(x), 2, juce::roundToInt(next), getHeight() - 2));
            x = next;
        }
    }
    void paint(Graphics& g) override {
        const auto a = getLocalBounds().toFloat().reduced(.5f);
        g.setColour(theme.recess.darker(.45f));
        g.fillRoundedRectangle(a, 6.f);
        g.setColour(theme.light.withAlpha(.24f));
        g.drawRoundedRectangle(a, 6.f, 1.f);
    }
private:
    void select(int i) {
        current = i;
        for (size_t k = 0; k < keys.size(); ++k)
            keys[k]->setToggleState(static_cast<int>(k) == i, juce::dontSendNotification);
        repaint();
    }
    void drawKey(Graphics& g, Box area, const String& label, int i, bool over, bool down) const {
        const auto a = area.reduced(1.f);
        const bool lit = i == current;
        if (lit || over) {
            g.setColour(lit ? tone(i, theme.signal) : theme.light.withAlpha(down ? .2f : .1f));
            g.fillRoundedRectangle(a, 4.5f);
        }
        small(g, area, label, lit ? theme.recess : tone(i, ivory).withAlpha(i == faded ? .34f : over ? 1.f : .8f),
              Justification::centred, 10.7f);
    }
    Colour tone(int i, Colour plain) const {
        return juce::isPositiveAndBelow(i, static_cast<int>(tints.size())) ? tints[static_cast<size_t>(i)] : plain;
    }
    const Theme theme;
    std::vector<std::unique_ptr<Press>> keys;
    std::vector<Colour> tints;
    int current = -1, faded = -1;
    juce::ParameterAttachment link;
};

// The panel's own copy of the newest columns, so a frozen picture outlives the
// engine's ring. Hosts deliver sound in lumps; the picture eases towards the newest
// column instead of jumping with every block.
template <size_t Lanes, size_t Width = 1000>
class History {
public:
    using Source = dawn::glass::Trace<Lanes>;
    using Column = typename Source::Column;
    static_assert(Width < Source::capacity / 2);

    // True when the picture moved.
    bool follow(const Source& source) noexcept {
        if (held) return false;
        const auto newest = source.written();
        const auto gap = static_cast<double>(newest) - shown;
        shown = gap < 1. || gap > static_cast<double>(Width) ? static_cast<double>(newest) : shown + .35 * gap;
        const auto to = static_cast<uint64_t>(shown);
        if (to == end) return false;
        for (auto i = to > Width ? std::max(end, to - Width) : end; i < to; ++i) ring[i % Width] = source.read(i);
        end = to;
        return true;
    }
    int size() const noexcept { return static_cast<int>(std::min<uint64_t>(end, Width)); }
    // Age zero is the newest column. Only ages below size() exist.
    const Column& back(int age) const noexcept { return ring[(end - 1 - static_cast<uint64_t>(age)) % Width]; }
    bool frozen() const noexcept { return held; }
    void freeze(bool on) noexcept { held = on; }
private:
    std::array<Column, Width> ring {};
    uint64_t end = 0;
    double shown = 0;
    bool held = false;
};

struct Lesson {
    const char* title;
    const char* play;
    std::array<const char*, 4> steps;
    const char* hear;
};

// A page of a field notebook lying on the stage. Closed, only its spine shows.
class Drawer final : public juce::Component {
public:
    static constexpr int closedWidth = 28, openWidth = 290;
    std::function<void(int lesson)> onSetUp;
    std::function<void()> onMove; // opened, closed or turned a page

    Drawer(std::span<const Lesson> content, Theme colours) : lessons(content), theme(colours),
        spine("Guided Ears", "spine", [this](Graphics& g, Box a, bool over, bool) { drawSpine(g, a, over); }),
        contents("All lessons", "contents", [this](Graphics& g, Box a, bool over, bool) { drawLink(g, a, "All lessons", 0, over); }),
        back("Back", "back", [this](Graphics& g, Box a, bool over, bool) { drawLink(g, a, "Back", -1, over); }),
        forward("Next", "forward", [this](Graphics& g, Box a, bool over, bool) { drawLink(g, a, "Next", 1, over); }) {
        setTitle("Guided Ears");
        setComponentID("drawer");
        explain(spine, "Open or close Guided Ears: " + number() + " short listening exercises.");
        explain(contents, "Back to the list of lessons.");
        explain(back, "The lesson before this one.");
        explain(forward, "The lesson after this one.");
        explain(setUp, "Move the knobs to this lesson's starting point.");
        spine.onClick = [this] { turn(!opened, current); };
        contents.onClick = [this] { turn(true, -1); };
        back.onClick = [this] { turn(true, current - 1); };
        forward.onClick = [this] { turn(true, current + 1 < count() ? current + 1 : -1); };
        setUp.setComponentID("setUp");
        setUp.setTitle("Set it up");
        setUp.setWantsKeyboardFocus(false);
        setUp.setMouseClickGrabsKeyboardFocus(false);
        setUp.getProperties().set("dawnStyle", int(Style::beacon));
        setUp.onClick = [this] { if (onSetUp && current >= 0) onSetUp(current); };
        for (auto* c : std::initializer_list<juce::Component*> {&spine, &contents, &back, &forward, &setUp}) addChildComponent(c);
        spine.setVisible(true);
        for (int i = 0; i < count(); ++i) {
            const auto title = words(lessons[static_cast<size_t>(i)].title);
            auto row = std::make_unique<Press>(String(i + 1) + ". " + title, "lesson" + String(i + 1),
                [this, i, title](Graphics& g, Box a, bool over, bool) { drawRow(g, a, i, title, over); });
            explain(*row, words(lessons[static_cast<size_t>(i)].play));
            row->onClick = [this, i] { turn(true, i); };
            addChildComponent(*row);
            rows.push_back(std::move(row));
        }
    }
    bool isOpen() const noexcept { return opened; }
    int page() const noexcept { return current; }
    // Follow a restored session without reporting it back.
    void show(bool open, int page) {
        opened = open;
        current = juce::jlimit(-1, count() - 1, page);
        // The page is drawn, so a screen reader gets its words here.
        setDescription(current < 0 ? String() : spoken());
        resized();
        repaint();
    }
    // Whether the words of the current page end above its footer.
    bool fits() const { return current < 0 || compose(nullptr) <= static_cast<float>(getHeight()) - footer; }

    void resized() override {
        const int h = getHeight();
        spine.setBounds(0, 0, opened ? spineWidth : getWidth(), h);
        const auto area = body().toNearestInt();
        const bool list = opened && current < 0, reading = opened && current >= 0;
        const int step = (h - 78) / std::max(1, count());
        for (int i = 0; i < count(); ++i) {
            auto& row = *rows[static_cast<size_t>(i)];
            row.setBounds(area.getX() - 6, 68 + i * step, area.getWidth() + 12, step);
            row.setVisible(list);
        }
        contents.setBounds(area.getX(), 9, 96, 20);
        back.setBounds(area.getX(), h - 28, 60, 22);
        forward.setBounds(area.getRight() - 60, h - 28, 60, 22);
        contents.setVisible(reading);
        back.setVisible(reading && current > 0);
        forward.setVisible(reading && current + 1 < count());
        setUp.setVisible(reading);
        if (reading) compose(nullptr, &setUp);
    }
    void paint(Graphics& g) override {
        const auto a = getLocalBounds().toFloat().reduced(1.f, 2.f);
        g.setColour(juce::Colours::black.withAlpha(.3f));
        g.fillRoundedRectangle(a.translated(0, 2), 5.f);
        g.setColour(opened ? paper : shelf);
        g.fillRoundedRectangle(a, 5.f);
        if (!opened) return;
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(0, 0, spineWidth, getHeight());
            g.setColour(shelf);
            g.fillRoundedRectangle(a, 5.f);
        }
        line(g, {float(spineWidth), a.getY()}, {float(spineWidth), a.getBottom()}, rule);
        const auto area = body();
        if (current < 0) {
            text(g, {area.getX(), 12, area.getWidth(), 26}, "Guided Ears", italic(20.f), ink, Justification::centredLeft);
            text(g, {area.getX(), 38, area.getWidth(), 20}, number().substring(0, 1).toUpperCase() + number().substring(1) + " things to do with a loop and your ears", type(11.6f), pencil,
                 Justification::centredLeft);
            return;
        }
        small(g, {area.getRight() - 70, 9, 70, 20}, String(current + 1) + " of " + String(count()), pencil,
              Justification::centredRight, 9.6f);
        compose(&g);
        line(g, {area.getX(), float(getHeight()) - footer}, {area.getRight(), float(getHeight()) - footer}, rule.withAlpha(.6f));
    }

private:
    static constexpr int spineWidth = 20;
    static constexpr float footer = 32.f;
    int count() const noexcept { return static_cast<int>(lessons.size()); }
    String number() const {
        constexpr std::array<const char*, 5> names {"eight", "nine", "ten", "eleven", "twelve"};
        return count() >= 8 && count() <= 12 ? String(names[static_cast<size_t>(count() - 8)]) : String(count());
    }
    Box body() const { return getLocalBounds().toFloat().withTrimmedLeft(float(spineWidth) + 13.f).withTrimmedRight(14.f); }
    void turn(bool open, int page) {
        show(open, page);
        if (onMove) onMove();
    }
    String spoken() const {
        const auto& lesson = lessons[static_cast<size_t>(current)];
        auto s = words(lesson.title) + ". " + words(lesson.play);
        for (const auto* step : lesson.steps) s << " " << words(step);
        return s + " You should hear: " + words(lesson.hear);
    }
    // One pass lays the page out, for drawing, for placing the button and for checking that it fits.
    float compose(Graphics* g, juce::Component* key = nullptr) const {
        const auto& lesson = lessons[static_cast<size_t>(current)];
        const auto area = body();
        const auto at = [&](float y, float indent = 0.f) { return Box(area.getX() + indent, y, area.getWidth() - indent, 10.f); };
        float y = 33.f;
        y += paragraph(g, at(y), words(lesson.title), type(16.2f, 0, true), ink) + 2.f;
        y += paragraph(g, at(y), words(lesson.play), italic(13.f), pencil) + 7.f;
        if (key != nullptr) key->setBounds(juce::roundToInt(area.getX()), juce::roundToInt(y), 106, 29);
        y += 37.f;
        const auto font = type(12.1f);
        int n = 0;
        for (const auto* step : lesson.steps) {
            if (g != nullptr) text(*g, at(y).withSize(14.f, 16.f), String(++n), type(12.1f, 0, true), theme.accent, Justification::topLeft);
            y += paragraph(g, at(y, 16.f), words(step), font, ink) + 4.f;
        }
        y += 4.f;
        if (g != nullptr) small(*g, at(y).withHeight(13.f), "You should hear", theme.accent, Justification::centredLeft, 9.4f);
        y += 15.f;
        return y + paragraph(g, at(y), words(lesson.hear), italic(13.2f), ink);
    }
    void drawSpine(Graphics& g, Box a, bool over) const {
        const auto mid = a.getCentre();
        const auto colour = over ? theme.accent : pencil;
        drawCaret(g, {mid.x, a.getY() + 20.f}, opened, colour);
        for (int i = 0; i < 3; ++i) disc(g, {mid.x, a.getBottom() - 16.f - 7.f * static_cast<float>(i)}, 1.3f, rule.darker(.1f));
        Graphics::ScopedSaveState save(g);
        g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, mid.x, mid.y));
        small(g, Box(0, 0, 220, 20).withCentre(mid), "Guided Ears", over ? theme.accent : ink, Justification::centred, 10.6f);
    }
    void drawLink(Graphics& g, Box a, const String& label, int way, bool over) const {
        const auto colour = over ? theme.accent : pencil;
        if (way != 0) drawCaret(g, {way < 0 ? a.getX() + 4.f : a.getRight() - 4.f, a.getCentreY()}, way > 0, colour);
        const auto place = way > 0 ? a.withTrimmedRight(13.f) : way < 0 ? a.withTrimmedLeft(13.f) : a;
        small(g, place, label, colour, way > 0 ? Justification::centredRight : Justification::centredLeft, 9.6f);
    }
    void drawRow(Graphics& g, Box a, int i, const String& title, bool over) const {
        if (over) { g.setColour(shelf.withAlpha(.7f)); g.fillRoundedRectangle(a.reduced(0, 1), 4.f); }
        const auto in = a.reduced(6.f, 0);
        line(g, in.getTopLeft(), in.getTopRight(), rule.withAlpha(.45f), .8f);
        text(g, in.withWidth(20.f), String(i + 1), type(12.6f, 0, true), theme.accent, Justification::centredLeft);
        text(g, in.withTrimmedLeft(23.f), title, type(13.2f), over ? theme.accent : ink, Justification::centredLeft);
    }

    const std::span<const Lesson> lessons;
    const Theme theme;
    Press spine, contents, back, forward;
    juce::TextButton setUp {"Set it up"};
    std::vector<std::unique_ptr<Press>> rows;
    bool opened = false;
    int current = -1;
};
} // namespace dawn::ui::glass
