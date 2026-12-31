#pragma once

#include "Plugin.h"
#include "UIKit.h"

// Everything a hand can hold. Dials, bars and faders are JUCE sliders in plain units, choices are
// JUCE buttons and menus, so screen readers, tests and MIDI learn all see ordinary controls.
// Component IDs are the parameter IDs. One position of a choice is "id:position".

namespace whittle::ui {

// What every control shares.
struct Rig {
    Plugin& plugin;
    Fittings& fittings;
    const Materials& materials;
    std::function<void(int control, juce::Component& from)> menu; // right click
    bool typing = false;                                          // the app only. A host keeps its keyboard
};

inline void quiet(juce::Component& c) {
    c.setWantsKeyboardFocus(false);
    c.setMouseClickGrabsKeyboardFocus(false);
}
inline void describe(juce::Component& c, const String& id, const String& title, const String& help) {
    c.setComponentID(id);
    c.setTitle(title);
    c.setDescription(help);
    c.getProperties().set(property::help, help);
    quiet(c);
}

// Why a control makes no difference yet. Empty when it does.
inline String idleReason(size_t i, const Patch& p) {
    if (audible(p, i)) return {};
    const auto unless = [&](bool missing, const char* why) { return missing ? String(why) : String(); };
    switch (i) {
        case filterA: case filterD: case filterS: case filterR:
            return unless(std::abs(p[envAmount]) < .001f, "Waiting for Amount to leave zero");
        case ampD: return "Waiting for Sustain to come below 100%";
        case width1: return unless(juce::roundToInt(p[wave1]) != pulse, "Waiting for Osc 1's pulse wave");
        case width2: return juce::roundToInt(p[wave2]) != pulse ? "Waiting for Osc 2's pulse wave" : "Waiting for some Osc 2 in the mix";
        case lfo1Width: return unless(juce::roundToInt(p[wave1]) != pulse, "Waiting for Osc 1's pulse wave");
        case wave2: case coarse2: case fine2: case sync2: return "Waiting for some Osc 2 in the mix";
        case subWave: case subOct: return "Waiting for some sub in the mix";
        case noiseColour: return "Waiting for some noise in the mix";
        case lfo1Wave: case lfo1Reset: case lfo1Fade: case lfo1Div: return "Waiting for LFO 1 to move something";
        case lfo2Wave: case lfo2Reset: case lfo2Fade: case lfo2Div: return "Waiting for LFO 2 to move something";
        case lfo1Rate: return p[lfo1Div] > 0.f ? "Following the song's tempo" : "Waiting for LFO 1 to move something";
        case lfo2Rate: return p[lfo2Div] > 0.f ? "Following the song's tempo" : "Waiting for LFO 2 to move something";
        case detune: case spread: return "Waiting for more than one unison voice";
        case chorusRate: case chorusDepth: return "Waiting for some chorus in the mix";
        case delayTime: return p[delayDiv] > 0.f ? "Following the song's tempo" : "Waiting for some delay in the mix";
        case delayFeedback: case delayDiv: case pingPong: case tone: return "Waiting for some delay in the mix";
        case response: return "Band-pass and high-pass need the SVF model";
        default: return {};
    }
}

inline float originOf(size_t i) { return isSigned(i) ? toDial(i, 0.f) : i == width1 || i == width2 ? .5f : 0.f; }

// ---------------------------------------------------------------------------
// Grip: the gesture every sliding control shares
// ---------------------------------------------------------------------------
class Grip : public juce::Slider {
public:
    Grip(Rig& r, size_t parameter) : rig(r), index(parameter) {
        const auto& s = specs[index];
        setSliderStyle(RotaryHorizontalVerticalDrag);
        setTextBoxStyle(NoTextBox, true, 0, 0);
        setNormalisableRange({ s.lo, s.hi,
                               [i = index](double, double, double t) { return static_cast<double>(toPlain(i, static_cast<float>(t))); },
                               [i = index](double, double, double v) { return static_cast<double>(toDial(i, static_cast<float>(v))); },
                               [i = index](double, double, double v) { return static_cast<double>(snap(i, static_cast<float>(v))); } });
        textFromValueFunction = [i = index](double v) { return String(juce::CharPointer_UTF8(display(i, static_cast<float>(v)).c_str())); };
        valueFromTextFunction = [i = index](const String& t) {
            auto v = specs[i].initial;
            parse(i, t.replaceCharacter(0x2212, '-').toStdString(), v);
            return static_cast<double>(v);
        };
        describe(*this, s.id, s.name, s.tip);
        setMouseCursor(juce::MouseCursor::UpDownLeftRightResizeCursor);
        refresh();
    }

    // Called whenever the sound on screen may have changed.
    void refresh() {
        const auto now = rig.plugin.value(index);
        const auto patch = rig.plugin.yours();
        const auto heard = audible(patch, index) || index == bendRange || index == output;
        const auto mark = rig.plugin.shownTarget(index);
        const auto stop = highest(index, rig.plugin.stage());
        const auto teaching = rig.plugin.midiLearning() == static_cast<int>(index);
        if (juce::exactlyEqual(now, seen) && heard == awake && mark == ghost && juce::exactlyEqual(stop, limit) && teaching == arming && drawn) return;
        seen = now; awake = heard; ghost = mark; limit = stop; arming = teaching; drawn = true;
        getProperties().set(property::help, String(specs[index].tip) + (heard ? String() : ". " + idleReason(index, patch)));
        const juce::ScopedValueSetter<bool> guard(syncing, true);
        setValue(now, juce::dontSendNotification);
        repaint();
    }

    size_t parameter() const noexcept { return index; }

    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { if (rig.menu) rig.menu(static_cast<int>(index), *this); return; }
        if (rig.plugin.midiLearning() == static_cast<int>(index)) { rig.plugin.cancelMidiLearn(); return; }
        gesture = true;
        last = e.position;
        rig.plugin.begin(index);
        travel = toDial(index, rig.plugin.value(index));
        refresh();
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!gesture) return;
        const auto d = e.position - last;
        last = e.position;
        const auto moved = (sideways ? d.x : 0.f) - (upwards ? d.y : 0.f);
        travel = juce::jlimit(0.f, toDial(index, limit), travel + moved / throwOf() * (e.mods.isShiftDown() || e.mods.isCommandDown() ? .1f : 1.f));
        rig.plugin.set(index, snap(index, toPlain(index, travel)));
        refresh();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (!std::exchange(gesture, false)) return;
        rig.plugin.end(index);
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        if (rig.typing && readoutArea().contains(e.position)) { type(); return; }
        rig.plugin.edit(index, specs[index].initial);
        refresh();
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (gesture || e.mods.isAnyMouseButtonDown()) return;
        const auto raw = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
        wound += (wheel.isReversed ? -raw : raw) * (e.mods.isShiftDown() ? .04f : .22f);
        const auto& s = specs[index];
        const auto here = toDial(index, rig.plugin.value(index));
        const auto smallest = s.curve == Curve::linear ? s.step / (s.hi - s.lo) : s.step;
        if (std::abs(wound) < smallest) return;
        rig.plugin.edit(index, snap(index, toPlain(index, juce::jlimit(0.f, toDial(index, limit), here + wound))));
        wound = 0;
        refresh();
    }

    // Typed entry, in the app only.
    void type() {
        if (!rig.typing) return;
        editor = std::make_unique<juce::TextEditor>();
        editor->setComponentID(String(specs[index].id) + ":type");
        editor->setTitle(String(specs[index].name) + ", type a value");
        editor->setFont(readoutFont(13.5f));
        editor->setJustification(Justification::centred);
        editor->setBorder({ 0, 0, 0, 0 });
        editor->setIndents(2, 1);
        editor->setText(getTextFromValue(getValue()), false);
        editor->setBounds(readoutArea().getSmallestIntegerContainer().withSizeKeepingCentre(std::max(64, juce::roundToInt(readoutArea().getWidth())), 21));
        addAndMakeVisible(*editor);
        editor->grabKeyboardFocus();
        editor->selectAll();
        const auto close = [safe = SafePointer<Grip>(this)](bool keep) {
            juce::MessageManager::callAsync([safe, keep] {
                if (safe == nullptr || safe->editor == nullptr) return;
                const auto typed = safe->editor->getText().replaceCharacter(0x2212, '-').toStdString();
                safe->editor.reset();
                auto v = safe->rig.plugin.value(safe->index);
                if (keep && parse(safe->index, typed, v)) safe->rig.plugin.edit(safe->index, std::min(v, safe->limit));
                safe->refresh();
                safe->repaint();
            });
        };
        editor->onReturnKey = [close] { close(true); };
        editor->onEscapeKey = [close] { close(false); };
        editor->onFocusLost = [close] { close(true); };
    }

protected:
    virtual float throwOf() const { return 210.f; }
    virtual Box readoutArea() const { return getLocalBounds().toFloat().removeFromBottom(20.f); }
    float dial() const { return toDial(index, seen); }
    bool active() const { return gesture || isMouseOverOrDragging(); }
    std::optional<float> ghostDial() const { return ghost ? std::optional(toDial(index, *ghost)) : std::nullopt; }
    String readout() { return getTextFromValue(static_cast<double>(seen)).replaceCharacter('-', static_cast<juce::juce_wchar>(0x2212)); }

    // Accessibility and tests set a slider directly. That has to reach the sound like a drag would.
    void valueChanged() override {
        if (syncing) return;
        const auto v = std::min(static_cast<float>(getValue()), limit);
        if (gesture) rig.plugin.set(index, v); else rig.plugin.edit(index, v);
        refresh();
    }

    Rig& rig;
    const size_t index;
    float seen = 0, limit = 0;
    bool awake = true, arming = false, sideways = true, upwards = true;
    std::optional<float> ghost;
    std::unique_ptr<juce::TextEditor> editor;

private:
    bool syncing = false, gesture = false, drawn = false;
    float travel = 0, wound = 0;
    Point last;
};

inline void armingRing(Graphics& g, Box area) {
    g.setColour(face::teal);
    g.drawRoundedRectangle(area.reduced(1.f), 6.f, 1.6f);
}

// --- The knob, with its name above and value below ---------------------------------------------
class Dial final : public Grip {
public:
    Dial(Rig& r, size_t i, Colour accentColour = face::coral, const char* name = nullptr)
        : Grip(r, i), accent(accentColour), caption(String(name ? name : specs[i].label).toUpperCase()) {}

    void setLarge() { large = true; repaint(); }
    // Where the sound has it this instant, once an envelope or an LFO has moved it. Zero when nothing has.
    void setMoving(float hz) {
        const auto t = hz > 0.f ? toDial(index, hz) : -1.f;
        const auto shown = t >= 0.f && std::abs(t - dial()) > .006f ? t : -1.f;
        if (std::abs(shown - moving) > .001f) { moving = shown; repaint(); }
    }

    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        const auto body = bodyOf(area);
        const auto radius = std::min(body.getWidth(), body.getHeight()) * .5f - (large ? 24.f : 2.f);
        const auto c = body.getCentre();
        if (large) scale(g, c, radius);
        else letter(g, area.withHeight(15.f), caption, labelFont(11.f), awake || active() ? face::label : face::label.withAlpha(.78f));

        KnobLook look;
        look.value = dial();
        look.origin = originOf(index);
        look.accent = awake ? accent : face::ruleDeep;
        look.hot = active();
        look.ghost = ghostDial().value_or(-1.f);
        look.modulation = moving;
        knob(g, c, radius, look);
        if (limit < specs[index].hi) { // a stop, not a missing value: the last tenth is pinned off
            Path p;
            const auto r = radius - 2.7f;
            p.addCentredArc(c.x, c.y, r, r, 0, knobAngle(toDial(index, limit)) + .07f, knobEnd, true);
            stroke(g, p, face::ruleDeep, 4.2f);
        }
        if (editor == nullptr)
            letter(g, readoutArea(), readout(), readoutFont(large ? 20.f : 13.5f), awake || active() ? face::ink : face::label);
        if (arming) armingRing(g, area);
    }

protected:
    float throwOf() const override { return large ? 320.f : 210.f; }
    Box readoutArea() const override {
        auto area = getLocalBounds().toFloat();
        return area.removeFromBottom(large ? 26.f : 19.f);
    }

private:
    Box bodyOf(Box area) const {
        return large ? area.withTrimmedBottom(16.f) : area.withTrimmedTop(16.f).withTrimmedBottom(19.f);
    }
    // Only the cutoff dial is large, so its printed scale is in hertz.
    void scale(Graphics& g, Point c, float radius) const {
        for (int decade : { 10, 100, 1000, 10000 })
            for (int i = 1; i < 10; ++i) {
                const auto hz = static_cast<float>(decade * i);
                if (hz < 20.f || hz > 20000.f) continue;
                const auto a = knobAngle(toDial(cutoff, hz));
                const auto major = i == 1 || (decade == 10 && i == 2) || (decade == 10000 && i == 2);
                line(g, c.getPointOnCircumference(radius + 4.f, a), c.getPointOnCircumference(radius + (major ? 10.5f : 7.5f), a),
                     major ? face::label : face::ruleDeep, major ? 1.4f : .9f);
            }
        for (auto [hz, s] : { std::pair(20.f, "20"), { 100.f, "100" }, { 1000.f, "1k" }, { 10000.f, "10k" }, { 20000.f, "20k" } }) {
            const auto a = knobAngle(toDial(cutoff, hz));
            const auto at = c.getPointOnCircumference(radius + 19.f, a).translated(std::sin(a) * 7.f, 0);
            letter(g, Box(34.f, 15.f).withCentre(at), s, labelFont(11.f, .02f), face::label);
        }
    }

    const Colour accent;
    const String caption;
    bool large = false;
    float moving = -1.f;
};

// --- A short horizontal bar for the narrow rows ---------------------------------------------------
class Bar final : public Grip {
public:
    Bar(Rig& r, size_t i, Colour accentColour = face::coral) : Grip(r, i), accent(accentColour) {
        upwards = true;
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        const auto rail = railOf(area);
        const auto y = rail.getCentreY();
        const auto xOf = [&](float t) { return rail.getX() + rail.getWidth() * t; };
        const auto colour = awake ? (active() ? accent.brighter(.1f) : accent) : face::ruleDeep;
        g.setColour(face::ruleDeep.withAlpha(.75f));
        g.fillRoundedRectangle(rail.withSizeKeepingCentre(rail.getWidth() + 1.f, 5.f), 2.5f);
        g.setColour(face::putty);
        g.fillRoundedRectangle(rail.withSizeKeepingCentre(rail.getWidth(), 3.8f), 1.9f);
        const auto from = xOf(originOf(index)), to = xOf(dial());
        if (std::abs(from - to) > .5f) { g.setColour(colour); g.fillRoundedRectangle(Box(std::min(from, to), y - 1.7f, std::abs(from - to), 3.4f), 1.7f); }
        if (originOf(index) > .01f) line(g, { from, y - 6.f }, { from, y + 6.f }, face::ruleDeep, 1.f);
        if (const auto t = ghostDial()) {
            Path p;
            p.addTriangle(xOf(*t) - 4.5f, y - 13.f, xOf(*t) + 4.5f, y - 13.f, xOf(*t), y - 6.f);
            g.setColour(face::teal);
            g.fillPath(p);
        }
        const auto cap = Box(8.f, 17.f).withCentre({ to, y });
        g.setColour(face::shade.withAlpha(.35f));
        g.fillRoundedRectangle(cap.translated(0, 1.5f), 2.f);
        g.setGradientFill({ face::slate.brighter(.22f), 0, cap.getY(), face::slate.darker(.1f), 0, cap.getBottom(), false });
        g.fillRoundedRectangle(cap, 2.f);
        g.setColour(face::ivory);
        g.fillRect(cap.withSizeKeepingCentre(1.4f, 10.f));
        if (editor == nullptr) letter(g, readoutArea(), readout(), readoutFont(13.f), awake || active() ? face::ink : face::label, Justification::centredRight);
        if (arming) armingRing(g, area);
    }
protected:
    float throwOf() const override { return railOf(getLocalBounds().toFloat()).getWidth(); }
    Box readoutArea() const override { return getLocalBounds().toFloat().removeFromRight(56.f); }
private:
    static Box railOf(Box area) { return area.withTrimmedRight(58.f).reduced(5.f, 0); }
    const Colour accent;
};

// --- Mixer fader ---------------------------------------------------------------------------------------
class Fader final : public Grip {
public:
    Fader(Rig& r, size_t i, Colour accentColour = face::coral) : Grip(r, i), accent(accentColour), caption(String(specs[i].label).toUpperCase()) {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        sideways = false;
    }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        const auto rail = railOf(area);
        const auto x = rail.getCentreX();
        const auto yOf = [&](float t) { return rail.getBottom() - rail.getHeight() * t; };
        letter(g, area.withHeight(15.f), caption, labelFont(11.f), face::label);
        for (int i = 0; i <= 10; ++i) {
            const auto y = yOf(static_cast<float>(i) * .1f);
            const auto w = i % 5 == 0 ? 9.f : 5.f;
            for (auto side : { -1.f, 1.f }) line(g, { x + side * 13.f, y }, { x + side * (13.f + w), y }, i % 5 == 0 ? face::ruleDeep : face::rule, 1.f);
        }
        g.setColour(face::ruleDeep);
        g.fillRoundedRectangle(rail.expanded(.7f), 3.6f);
        g.setColour(face::slate.withAlpha(.82f));
        g.fillRoundedRectangle(rail, 3.f);
        if (seen > .001f) { g.setColour(active() ? accent.brighter(.1f) : accent); g.fillRoundedRectangle(rail.withTop(yOf(dial())), 3.f); }
        if (const auto t = ghostDial()) {
            Path p;
            p.addTriangle(x + 29.f, yOf(*t) - 5.f, x + 29.f, yOf(*t) + 5.f, x + 21.f, yOf(*t));
            g.setColour(face::teal);
            g.fillPath(p);
        }
        const auto cap = Box(34.f, 18.f).withCentre({ x, yOf(dial()) });
        g.setColour(face::shade.withAlpha(.3f));
        g.fillRoundedRectangle(cap.translated(0, 3.f), 3.f);
        g.setGradientFill({ face::slate.brighter(.32f), 0, cap.getY(), face::slate.darker(.15f), 0, cap.getBottom(), false });
        g.fillRoundedRectangle(cap, 3.f);
        for (auto dy : { -5.f, 5.f }) line(g, { cap.getX() + 4.f, cap.getCentreY() + dy }, { cap.getRight() - 4.f, cap.getCentreY() + dy }, face::ivory.withAlpha(.15f), 1.f);
        g.setColour(face::ivory);
        g.fillRect(cap.withSizeKeepingCentre(26.f, 1.8f));
        if (editor == nullptr) letter(g, readoutArea(), readout(), readoutFont(13.5f), face::ink);
        if (arming) armingRing(g, area);
    }
protected:
    float throwOf() const override { return railOf(getLocalBounds().toFloat()).getHeight(); }
private:
    static Box railOf(Box area) { return area.withTrimmedTop(28.f).withTrimmedBottom(34.f).withSizeKeepingCentre(6.f, area.getHeight() - 62.f); }
    const Colour accent;
    const String caption;
};

// ---------------------------------------------------------------------------
// Choices
// ---------------------------------------------------------------------------
struct Option { float value; String label; String title; int shape = -1; };

inline std::vector<Option> optionsOf(size_t i, const juce::StringArray& shortLabels = {}) {
    std::vector<Option> all;
    if (isChoice(i))
        for (int k = 0; k < choiceCount(i); ++k)
            all.push_back({ static_cast<float>(k), k < shortLabels.size() ? shortLabels[k] : String(choice(i, k)), String(choice(i, k)) });
    else
        for (auto v = specs[i].lo; v <= specs[i].hi + .1f; v += 1.f) {
            const auto n = static_cast<int>(v);
            all.push_back({ v, (n > 0 && isSigned(i) ? "+" : n < 0 ? String::charToString(0x2212) : String()) + String(std::abs(n)), String(display(i, v)) });
        }
    return all;
}
inline std::vector<Option> waveOptions(size_t i) {
    auto all = optionsOf(i);
    const auto slow = i == lfo1Wave || i == lfo2Wave;
    constexpr Shape sound[] { Shape::saw, Shape::square, Shape::triangle, Shape::sine };
    constexpr Shape motion[] { Shape::sine, Shape::triangle, Shape::saw, Shape::square, Shape::random };
    for (size_t k = 0; k < all.size(); ++k) all[k].shape = static_cast<int>(slow ? motion[k] : sound[k]);
    return all;
}

// A row of positions, one of them down.
class Selector final : public juce::Component {
public:
    Selector(Rig& r, size_t i, std::vector<Option> choices, bool captions = false)
        : rig(r), index(i), options(std::move(choices)), captioned(captions) {
        const auto& s = specs[index];
        describe(*this, s.id, s.name, s.tip);
        setAccessible(true);
        for (size_t k = 0; k < options.size(); ++k) {
            auto key = std::make_unique<Key>(*this, k);
            describe(*key, String(s.id) + ":" + String(static_cast<int>(k)), String(s.name) + ", " + options[k].title, s.tip);
            key->onClick = [this, k] { rig.plugin.edit(index, options[k].value); refresh(); };
            addAndMakeVisible(*key);
            keys.push_back(std::move(key));
        }
        refresh();
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }
    void setRows(int n) { rows = std::max(1, n); resized(); repaint(); }
    void refresh() {
        const auto now = rig.plugin.value(index);
        const auto patch = rig.plugin.yours();
        const auto heard = audible(patch, index);
        const auto mark = rig.plugin.shownTarget(index);
        const auto teaching = rig.plugin.midiLearning() == static_cast<int>(index);
        if (juce::exactlyEqual(now, seen) && heard == awake && mark == ghost && teaching == arming && drawn) return;
        seen = now; awake = heard; ghost = mark; arming = teaching; drawn = true;
        const auto help = String(specs[index].tip) + (heard ? String() : ". " + idleReason(index, patch));
        getProperties().set(property::help, help);
        for (size_t k = 0; k < keys.size(); ++k) {
            keys[k]->getProperties().set(property::help, help);
            keys[k]->setToggleState(juce::roundToInt(options[k].value) == juce::roundToInt(now), juce::dontSendNotification);
        }
        repaint();
    }
    void resized() override {
        const auto area = getLocalBounds().reduced(3);
        const auto n = perRow(), tall = area.getHeight() / rows;
        for (size_t k = 0; k < keys.size(); ++k) {
            const auto i = static_cast<int>(k) % n;
            keys[k]->setBounds(area.getX() + area.getWidth() * i / n, area.getY() + tall * (static_cast<int>(k) / n), area.getWidth() * (i + 1) / n - area.getWidth() * i / n, tall);
        }
    }
    void paint(Graphics& g) override {
        recess(g, getLocalBounds().toFloat().reduced(1.f), 6.f, face::putty);
    }
    void paintOverChildren(Graphics& g) override { if (arming) armingRing(g, getLocalBounds().toFloat()); }

private:
    class Key final : public juce::Button {
    public:
        Key(Selector& o, size_t k) : juce::Button({}), owner(o), position(k) {}
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.mods.isPopupMenu()) { if (owner.rig.menu) owner.rig.menu(static_cast<int>(owner.index), owner); return; }
            juce::Button::mouseDown(e);
        }
        void paintButton(Graphics& g, bool over, bool down) override {
            const auto& o = owner.options[position];
            const auto area = getLocalBounds().toFloat().reduced(1.f);
            const bool on = getToggleState();
            if (on) {
                g.setColour(face::shade.withAlpha(.3f));
                g.fillRoundedRectangle(area.translated(0, 1.2f), 4.f);
                const auto c = owner.awake ? face::slate : face::slate.withAlpha(.74f);
                g.setGradientFill({ c.brighter(.18f), 0, area.getY(), c, 0, area.getBottom(), false });
                g.fillRoundedRectangle(area, 4.f);
                g.setColour(face::ivory.withAlpha(.13f));
                g.drawRoundedRectangle(area.reduced(1.f), 3.4f, .8f);
            } else if (over || down) {
                g.setColour(face::paper.withAlpha(down ? .75f : .5f));
                g.fillRoundedRectangle(area, 4.f);
            } else if (static_cast<int>(position) % owner.perRow() > 0 && !owner.keys[position - 1]->getToggleState())
                line(g, { 0, area.getY() + area.getHeight() * .26f }, { 0, area.getBottom() - area.getHeight() * .26f }, face::ruleDeep.withAlpha(.55f));
            const auto colour = on ? face::ivory : face::ink.withAlpha(.82f);
            if (o.shape >= 0) {
                const auto big = owner.captioned;
                const auto grow = owner.rows > 1 ? 1.5f : 1.f;
                const auto glyph = area.withTrimmedBottom(big ? 17.f : 0.f).withSizeKeepingCentre(std::min(area.getWidth() - 14.f, big ? 40.f * grow : 26.f), big ? 19.f * grow : 13.f);
                stroke(g, wavePath(static_cast<Shape>(o.shape), big ? glyph.translated(0, 1.5f) : glyph), on ? glass::coral.brighter(.12f) : colour, big ? 2.1f * std::sqrt(grow) : 1.7f);
                if (big) letter(g, area.withTrimmedTop(area.getHeight() - 20.f), o.label.toUpperCase(), labelFont(10.8f, .06f), colour);
            } else letter(g, area.reduced(3.f, 0), o.label, readoutFont(12.5f), colour);
            if (owner.ghost && juce::roundToInt(*owner.ghost) == juce::roundToInt(o.value)) {
                Path p;
                const auto x = area.getCentreX(), y = area.getY();
                p.addTriangle(x - 6.f, y - 1.f, x + 6.f, y - 1.f, x, y + 6.5f);
                g.setColour(on ? glass::mint : face::teal);
                g.fillPath(p);
            }
        }
    private:
        Selector& owner;
        const size_t position;
    };

    int perRow() const { return (static_cast<int>(keys.size()) + rows - 1) / rows; }

    Rig& rig;
    const size_t index;
    const std::vector<Option> options;
    const bool captioned;
    int rows = 1;
    std::vector<std::unique_ptr<Key>> keys;
    float seen = 0;
    bool awake = true, drawn = false, arming = false;
    std::optional<float> ghost;
};

// A menu, for lists too long to lay out.
class Picker final : public juce::ComboBox {
public:
    Picker(Rig& r, size_t i) : rig(r), index(i) {
        const auto& s = specs[index];
        for (int k = 0; k < choiceCount(index); ++k) addItem(String(choice(index, k)), k + 1);
        describe(*this, s.id, s.name, s.tip);
        for (auto* c : getChildren()) quiet(*c);
        setScrollWheelEnabled(false);
        onChange = [this] { if (getSelectedId() > 0) { rig.plugin.edit(index, static_cast<float>(getSelectedId() - 1)); refresh(); } };
        refresh();
    }
    void refresh() {
        const auto now = juce::roundToInt(rig.plugin.value(index)) + 1;
        const auto mark = rig.plugin.shownTarget(index);
        if (now != getSelectedId()) setSelectedId(now, juce::dontSendNotification);
        if (mark == ghost) return;
        ghost = mark;
        repaint();
    }
    void paintOverChildren(Graphics& g) override {
        if (!ghost) return;
        const auto name = String(choice(index, juce::roundToInt(*ghost)));
        const auto same = juce::roundToInt(*ghost) + 1 == getSelectedId();
        g.setColour(face::teal);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.f, 2.f), 4.5f, 1.5f);
        if (!same) {
            const auto font = labelFont(10.f, .02f);
            const auto tag = Box(std::min(static_cast<float>(getWidth()) - 6.f, widthOf(font, name) + 10.f), 13.f).withPosition(5.f, -1.f);
            g.fillRoundedRectangle(tag, 3.f);
            letter(g, tag, name, font, face::paper);
        }
    }
private:
    Rig& rig;
    const size_t index;
    std::optional<float> ghost;
};

// ---------------------------------------------------------------------------
// Small dark windows that show what a group of dials is doing
// ---------------------------------------------------------------------------
inline void smallGlass(Graphics& g, Box area) {
    g.setColour(face::paper.withAlpha(.9f));
    g.drawRoundedRectangle(area.translated(0, 1.2f), 6.f, 1.f);
    g.setGradientFill({ glass::floor, area.getX(), area.getY(), glass::lit, area.getX(), area.getBottom(), false });
    g.fillRoundedRectangle(area, 6.f);
    g.setGradientFill({ juce::Colours::black.withAlpha(.4f), 0, area.getY(), juce::Colours::transparentBlack, 0, area.getY() + 7.f, false });
    g.fillRoundedRectangle(area.withHeight(12.f), 6.f);
    g.setColour(juce::Colours::black.withAlpha(.6f));
    g.drawRoundedRectangle(area.reduced(.5f), 6.f, 1.f);
}

class Window : public juce::Component {
public:
    Window(Rig& r, const String& id, const String& title, const String& help) : rig(r) { describe(*this, id, title, help); }
    void refresh() {
        const auto patch = shown();
        const auto bpm = rig.plugin.tempo();
        if (patch == seen && ghostly == rig.plugin.revealed() && juce::exactlyEqual(bpm, shownTempo)) return;
        shownTempo = bpm;
        seen = patch;
        ghostly = rig.plugin.revealed();
        repaint();
    }
protected:
    Patch shown() const { Patch p; for (size_t i = 0; i < paramCount; ++i) p[i] = rig.plugin.value(i); return p; }
    Patch revealedPatch() const { auto p = seen; for (size_t i = 0; i < paramCount; ++i) if (const auto v = rig.plugin.shownTarget(i)) p[i] = *v; return p; }
    Rig& rig;
    Patch seen {};
    float shownTempo = 120.f;
    bool ghostly = false;
};

// Four times and a level as one shape, with a handle on each corner. For the filter it is drawn in
// octaves around the cutoff, so it shows how far the sound opens and where it settles.
class EnvelopeWindow final : public Window {
public:
    EnvelopeWindow(Rig& r, bool filter)
        : Window(r, filter ? "filterEnvelope" : "ampEnvelope", filter ? "Filter envelope" : "Amp envelope",
                 filter ? "Drag the corners. The first sets attack and how far it opens, the second decay and where it settles, the last release"
                        : "Drag the corners. The first sets attack, the second decay and sustain, the last release"),
          isFilter(filter), a(filter ? filterA : ampA), d(filter ? filterD : ampD), s(filter ? filterS : ampS), rel(filter ? filterR : ampR) {
        setMouseCursor(juce::MouseCursor::UpDownLeftRightResizeCursor);
    }

    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f);
        smallGlass(g, area);
        const auto plot = plotOf();
        const auto accent = isFilter ? glass::brass : glass::coral;
        const auto shape = shapeOf(seen);
        const auto zero = levelY(0.f);
        for (const auto x : { shape.peak.x, shape.settle.x, shape.release.x }) line(g, { x, plot.getY() }, { x, plot.getBottom() }, glass::etch.withAlpha(.07f));
        line(g, { plot.getX(), zero }, { plot.getRight(), zero }, glass::etch.withAlpha(isFilter ? .34f : .22f));
        if (isFilter) {
            for (int oct : { 2, 4 }) line(g, { plot.getX(), levelY(static_cast<float>(oct)) }, { plot.getRight(), levelY(static_cast<float>(oct)) }, glass::etch.withAlpha(.05f));
            letter(g, Box(plot.getRight() - 60.f, zero - 16.f, 58.f, 14.f), "cutoff", noteFont(12.f), glass::etch.withAlpha(.62f), Justification::centredRight);
        }
        Path fill(shape.line);
        fill.lineTo(shape.end.x, zero);
        fill.lineTo(plot.getX(), zero);
        fill.closeSubPath();
        g.setGradientFill({ accent.withAlpha(.24f), 0, plot.getY(), accent.withAlpha(.05f), 0, plot.getBottom(), false });
        g.fillPath(fill);
        if (ghostly) {
            Path dashes;
            constexpr float pattern[] { 6.f, 4.f };
            juce::PathStrokeType(1.8f).createDashedStroke(dashes, shapeOf(revealedPatch()).line, pattern, 2);
            g.setColour(glass::mint);
            g.fillPath(dashes);
        }
        const auto idle = isFilter && std::abs(seen[envAmount]) < .001f;
        stroke(g, shape.line, accent.withAlpha(.16f), 6.f);
        stroke(g, shape.line, idle ? accent.withAlpha(.6f) : accent, 2.f);
        const Point nodes[] { shape.peak, shape.settle, shape.release };
        for (int i = 0; i < 3; ++i) {
            const auto hot = node == i || (node < 0 && hover == i);
            if (hot) glow(g, nodes[i], 17.f, accent.withAlpha(.4f));
            disc(g, nodes[i], hot ? 6.2f : 5.2f, accent);
            disc(g, nodes[i], hot ? 3.4f : 3.f, glass::floor);
        }
        if (idle) letter(g, plot.withHeight(22.f), "Lift the first corner to open the filter", noteFont(13.5f), glass::etch.withAlpha(.75f));
    }

    void mouseMove(const juce::MouseEvent& e) override { setHover(nearest(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { setHover(-1); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        node = nearest(e.position);
        last = e.position;
        for (const auto i : held()) rig.plugin.begin(i);
        const auto p = shown();
        time = toDial(timeOf(), p[timeOf()]);
        level = node == 0 ? p[envAmount] : p[s];
        refresh();
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (node < 0) return;
        const auto fine = e.mods.isShiftDown() || e.mods.isCommandDown() ? .1f : 1.f;
        const auto move = (e.position - last) * fine;
        last = e.position;
        time = juce::jlimit(0.f, 1.f, time + move.x / segment(node));
        rig.plugin.set(timeOf(), snap(timeOf(), toPlain(timeOf(), time)));
        if (node == 0 && isFilter) {
            level = juce::jlimit(-5.f, 5.f, level - move.y / octaveHeight(level - move.y * .001f));
            rig.plugin.set(envAmount, snap(envAmount, level));
        } else if (node == 1) {
            const auto amount = isFilter ? rig.plugin.value(envAmount) : 1.f;
            const auto tall = isFilter ? octaveHeight(amount) * amount : plotOf().getHeight();
            if (std::abs(tall) > 4.f) level = juce::jlimit(0.f, 1.f, level - move.y / tall);
            rig.plugin.set(s, snap(s, level));
        }
        refresh();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (node < 0) return;
        const auto all = held();
        node = -1;
        for (const auto i : all) rig.plugin.end(i);
        repaint();
    }

private:
    struct Shape3 { Path line; Point peak, settle, release, end; };
    Box plotOf() const { return getLocalBounds().toFloat().reduced(14.f, 13.f); }
    float segment(int i) const { return plotOf().getWidth() * (i == 0 ? .30f : i == 1 ? .30f : .27f); }
    float octaveHeight(float v) const { return plotOf().getHeight() * (v >= 0.f ? .66f : .34f) / 5.f; }
    float levelY(float v) const { // octaves for the filter, 0..1 for the amp
        const auto plot = plotOf();
        return isFilter ? plot.getY() + plot.getHeight() * .66f - v * octaveHeight(v) : plot.getBottom() - v * plot.getHeight();
    }
    size_t timeOf() const { return node == 0 ? a : node == 1 ? d : rel; }
    std::vector<size_t> held() const {
        if (node == 0) return isFilter ? std::vector<size_t> { a, envAmount } : std::vector<size_t> { a };
        if (node == 1) return { d, s };
        return { rel };
    }
    Shape3 shapeOf(const Patch& p) const {
        const auto plot = plotOf();
        const auto top = isFilter ? p[envAmount] : 1.f, rest = top * p[s];
        const auto wide = [&](int i, size_t which) { return 5.f + (segment(i) - 5.f) * toDial(which, p[which]); };
        Shape3 out;
        const Point start(plot.getX(), levelY(0.f));
        out.peak = { start.x + wide(0, a), levelY(top) };
        out.settle = { out.peak.x + wide(1, d), levelY(rest) };
        const auto hold = out.settle.x + plot.getWidth() * .11f;
        out.end = { hold + wide(2, rel), levelY(0.f) };
        out.release = { out.end.x, out.end.y };
        out.line.startNewSubPath(start);
        out.line.lineTo(out.peak);
        const auto curve = [&](Point from, Point to) { // the engine falls as (1 - t) cubed
            for (int i = 1; i <= 20; ++i) {
                const auto t = static_cast<float>(i) / 20.f, u = 1.f - t;
                out.line.lineTo(from.x + (to.x - from.x) * t, to.y + (from.y - to.y) * u * u * u);
            }
        };
        curve(out.peak, out.settle);
        out.line.lineTo(hold, out.settle.y);
        curve({ hold, out.settle.y }, out.end);
        return out;
    }
    int nearest(Point at) const {
        const auto shape = shapeOf(seen);
        const Point nodes[] { shape.peak, shape.settle, shape.release };
        int best = 0;
        for (int i = 1; i < 3; ++i) if (nodes[i].getDistanceFrom(at) < nodes[best].getDistanceFrom(at)) best = i;
        return best;
    }
    void setHover(int i) { if (hover != i) { hover = i; repaint(); } }

    const bool isFilter;
    const size_t a, d, s, rel;
    int node = -1, hover = -1;
    float time = 0, level = 0;
    Point last;
};

// Osc 1's pulse, exactly as wide as the dial says. Drag the falling edge.
class PulseWindow final : public Window {
public:
    explicit PulseWindow(Rig& r) : Window(r, "pulseWindow", "Pulse shape", "Drag the edge to change Osc 1's pulse width") {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f);
        smallGlass(g, area);
        const auto plot = area.reduced(16.f, 24.f);
        line(g, { plot.getX(), plot.getCentreY() }, { plot.getRight(), plot.getCentreY() }, glass::etch.withAlpha(.15f));
        const auto on = juce::roundToInt(seen[wave1]) == pulse;
        const auto draw = [&](float width, Colour c, float w) {
            Path p;
            const auto cycle = plot.getWidth() * .5f;
            p.startNewSubPath(plot.getX(), plot.getBottom());
            for (int k = 0; k < 2; ++k) {
                const auto x = plot.getX() + cycle * static_cast<float>(k);
                p.lineTo(x, plot.getY()); p.lineTo(x + cycle * width, plot.getY());
                p.lineTo(x + cycle * width, plot.getBottom()); p.lineTo(x + cycle, plot.getBottom());
            }
            stroke(g, p, c, w);
        };
        if (ghostly && on) draw(revealedPatch()[width1], glass::mint.withAlpha(.8f), 1.5f);
        if (on) draw(seen[width1], glass::coral.withAlpha(.16f), 7.f);
        draw(seen[width1], on ? glass::coral : glass::etch.withAlpha(.32f), 2.1f);
        letter(g, area.withTrimmedTop(area.getHeight() - 22.f).withHeight(18.f), on ? (std::abs(seen[width1] - .5f) < .004f ? "square, no even harmonics" : "lopsided, the even ones return") : "Osc 1 isn't on the pulse wave",
             noteFont(13.f), glass::etch.withAlpha(.75f));
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        dragging = true; last = e.position.x;
        rig.plugin.begin(width1);
        at = rig.plugin.value(width1);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging) return;
        at = juce::jlimit(.05f, .95f, at + (e.position.x - last) / ((static_cast<float>(getWidth()) - 34.f) * .5f) * (e.mods.isShiftDown() ? .1f : 1.f));
        last = e.position.x;
        rig.plugin.set(width1, snap(width1, at));
        refresh();
    }
    void mouseUp(const juce::MouseEvent&) override { if (std::exchange(dragging, false)) rig.plugin.end(width1); }
private:
    bool dragging = false;
    float last = 0, at = .5f;
};

// The unison copies: left to right is where they sit, up and down is how they're tuned.
class FanWindow final : public Window {
public:
    explicit FanWindow(Rig& r) : Window(r, "unisonWindow", "Unison voices", "Across is left to right. Up and down is tuning") { setInterceptsMouseClicks(false, false); }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f);
        smallGlass(g, area);
        const auto plot = area.reduced(20.f, 18.f);
        line(g, { plot.getCentreX(), plot.getY() }, { plot.getCentreX(), plot.getBottom() }, glass::etch.withAlpha(.14f));
        line(g, { plot.getX(), plot.getCentreY() }, { plot.getRight(), plot.getCentreY() }, glass::etch.withAlpha(.14f));
        letter(g, Box(area.getX() + 5.f, area.getBottom() - 17.f, 16.f, 14.f), "L", labelFont(10.5f, 0), glass::etch.withAlpha(.65f));
        letter(g, Box(area.getRight() - 21.f, area.getBottom() - 17.f, 16.f, 14.f), "R", labelFont(10.5f, 0), glass::etch.withAlpha(.65f));
        const auto draw = [&](const Patch& p, Colour c, bool ring) {
            const auto n = juce::roundToInt(p[unison]);
            for (int i = 0; i < n; ++i) {
                const auto t = n == 1 ? 0.f : 2.f * static_cast<float>(i) / static_cast<float>(n - 1) - 1.f;
                const Point at(plot.getCentreX() + t * p[spread] * plot.getWidth() * .5f, plot.getCentreY() - t * (p[detune] / 50.f) * plot.getHeight() * .5f);
                line(g, plot.getCentre(), at, c.withAlpha(.35f), 1.3f);
                if (ring) { g.setColour(c); g.drawEllipse(squareAt(at, 13.f), 1.6f); }
                else { glow(g, at, 15.f, c.withAlpha(.28f)); disc(g, at, 4.6f, c); }
            }
        };
        if (ghostly) draw(revealedPatch(), glass::mint, true);
        draw(seen, glass::coral, false);
    }
};

// Echoes as they leave each side: time runs right, left channel up, right channel down.
class EchoWindow final : public Window {
public:
    explicit EchoWindow(Rig& r) : Window(r, "echoWindow", "Echoes", "Time runs to the right. The left side is above the line, the right side below") { setInterceptsMouseClicks(false, false); }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f);
        smallGlass(g, area);
        const auto plot = area.reduced(14.f, 11.f);
        const auto mid = plot.getCentreY();
        line(g, { plot.getX(), mid }, { plot.getRight(), mid }, glass::etch.withAlpha(.22f));
        const auto beat = juce::roundToInt(seen[delayDiv]);
        const auto gap = beat > 0 ? std::min(8000.f, divisionBeats[static_cast<size_t>(beat)] * 60000.f / shownTempo) : seen[delayTime];
        const auto span = juce::jlimit(400.f, 18000.f, gap * 6.5f);
        const auto post = [&](float ms, float up, float down, Colour c, float w) {
            const auto x = plot.getX() + 5.f + (plot.getWidth() - 10.f) * ms / span;
            line(g, { x, mid - up * plot.getHeight() * .46f }, { x, mid + down * plot.getHeight() * .46f }, c, w);
            disc(g, { x, mid - up * plot.getHeight() * .46f }, w * .9f, c);
            disc(g, { x, mid + down * plot.getHeight() * .46f }, w * .9f, c);
        };
        post(0, 1, 1, glass::etch.withAlpha(.85f), 2.6f);
        const auto wet = seen[delayMix];
        const auto bounce = seen[pingPong] > .5f;
        auto size = wet > 0.f ? .25f + .75f * wet : .3f;
        for (int n = 1; n < 40; ++n) {
            const auto t = gap * static_cast<float>(n);
            if (t > span || size < .03f) break;
            const auto c = (wet > 0.f ? glass::coral : glass::etch).withAlpha(wet > 0.f ? juce::jlimit(.3f, 1.f, .35f + size) : .22f);
            post(t, bounce && n % 2 == 0 ? .06f : size, bounce && n % 2 == 1 ? .06f : size, c, 2.2f);
            size *= seen[delayFeedback];
        }
        if (wet <= 0.f) letter(g, area.withTrimmedTop(area.getHeight() - 21.f), "Raise Mix to hear it", noteFont(13.f), glass::etch.withAlpha(.75f));
    }
};

class ChorusWindow final : public Window {
public:
    explicit ChorusWindow(Rig& r) : Window(r, "chorusWindow", "Chorus", "How the two sides drift against each other") { setInterceptsMouseClicks(false, false); }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f);
        smallGlass(g, area);
        const auto plot = area.reduced(14.f, 13.f);
        const auto wet = seen[chorusMix];
        line(g, { plot.getX(), plot.getCentreY() }, { plot.getRight(), plot.getCentreY() }, glass::etch.withAlpha(.16f));
        const auto turns = .8f + 4.2f * toDial(chorusRate, seen[chorusRate]);
        for (int side = 0; side < 2; ++side) {
            Path p;
            for (int i = 0; i <= 90; ++i) {
                const auto t = static_cast<float>(i) / 90.f;
                const auto y = plot.getCentreY() - (.06f + .94f * seen[chorusDepth]) * plot.getHeight() * .46f * std::sin(dawn::tau * (turns * t + (side ? .25f : 0.f)));
                i == 0 ? p.startNewSubPath(plot.getX(), y) : p.lineTo(plot.getX() + t * plot.getWidth(), y);
            }
            const auto c = side ? glass::brass : glass::coral;
            stroke(g, p, wet > 0.f ? c.withAlpha(.4f + .6f * wet) : glass::etch.withAlpha(.26f), 1.9f);
        }
        if (wet <= 0.f) letter(g, area.withTrimmedTop(area.getHeight() - 21.f), "Raise Mix to hear it", noteFont(13.f), glass::etch.withAlpha(.75f));
    }
};

// ---------------------------------------------------------------------------
// The paddle: a broad rocker, down on the side you're hearing
// ---------------------------------------------------------------------------
class Paddle final : public juce::Button {
public:
    explicit Paddle(Rig& r) : juce::Button({}), rig(r) {
        describe(*this, "paddle", "Hearing yours", "Flips between the target and your sound without striking the note again. Click anywhere on it");
        onClick = [this] { rig.plugin.setListening(!rig.plugin.listening()); refresh(); };
        setTriggeredOnMouseDown(true); // the flip belongs to the press, not the release
    }
    void refresh() {
        const auto target = rig.plugin.listening();
        const auto teaching = rig.plugin.midiLearning() == paddleControl;
        if (target == onTarget && teaching == arming && drawn) return;
        const auto turned = target != onTarget;
        onTarget = target; arming = teaching; drawn = true;
        setToggleState(target, juce::dontSendNotification);
        setTitle(target ? "Target, listening" : "Hearing yours");
        if (turned) if (auto* h = getAccessibilityHandler()) h->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
        repaint();
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { if (rig.menu) rig.menu(paddleControl, *this); return; }
        juce::Button::mouseDown(e);
    }
    void paintButton(Graphics& g, bool over, bool) override {
        const auto area = getLocalBounds().toFloat().reduced(1.5f);
        g.setColour(face::paper.withAlpha(.9f));
        g.drawRoundedRectangle(area.translated(0, 1.2f), 9.f, 1.2f);
        g.setColour(Colour(0xff15110d));
        g.fillRoundedRectangle(area, 9.f);
        const auto rocker = area.reduced(5.f);
        const auto half = rocker.getWidth() * .5f;
        for (int side = 0; side < 2; ++side) {
            const auto down = (side == 0) == onTarget;
            const auto plate = side == 0 ? rocker.withWidth(half) : rocker.withTrimmedLeft(half);
            const auto accent = side == 0 ? glass::mint : glass::coral;
            Path shape;
            shape.addRoundedRectangle(plate.getX(), plate.getY() + (down ? 3.f : 0.f), plate.getWidth(), plate.getHeight() - (down ? 3.f : 0.f), 6.f, 6.f, side == 0, side == 1, side == 0, side == 1);
            {
                // The raised half leans into the light and the pressed half falls away from it.
                const auto outer = side == 0 ? plate.getX() : plate.getRight(), pivot = side == 0 ? plate.getRight() : plate.getX();
                const auto high = Colour(0xff57514a).brighter(over ? .08f : 0.f), low = Colour(0xff211e1b);
                juce::ColourGradient tilt(down ? low : high, outer, 0, Colour(0xff37332e), pivot, 0, false);
                g.setGradientFill(tilt);
                g.fillPath(shape);
                Graphics::ScopedSaveState saved(g);
                g.reduceClipRegion(shape);
                if (down) {
                    g.setGradientFill({ juce::Colours::black.withAlpha(.55f), 0, plate.getY(), juce::Colours::transparentBlack, 0, plate.getY() + 14.f, false });
                    g.fillRect(plate.withHeight(14.f));
                    glow(g, { plate.getCentreX(), plate.getBottom() + 4.f }, plate.getWidth() * .62f, accent.withAlpha(.26f));
                } else {
                    g.setColour(face::ivory.withAlpha(.24f));
                    g.fillRect(plate.withHeight(1.6f));
                    g.setGradientFill({ juce::Colours::transparentBlack, 0, plate.getBottom() - 12.f, juce::Colours::black.withAlpha(.35f), 0, plate.getBottom(), false });
                    g.fillRect(plate.withTrimmedTop(plate.getHeight() - 12.f));
                }
                for (int i = 0; i < 5; ++i) { // ridges for a fingertip
                    const auto x = outer + (side == 0 ? 1.f : -1.f) * (12.f + 5.f * static_cast<float>(i));
                    line(g, { x, plate.getCentreY() - 15.f }, { x, plate.getCentreY() + 15.f }, juce::Colours::black.withAlpha(.45f), 1.6f);
                    line(g, { x + 1.4f, plate.getCentreY() - 15.f }, { x + 1.4f, plate.getCentreY() + 15.f }, face::ivory.withAlpha(.10f), 1.f);
                }
            }
            const auto inner = side == 0 ? plate.withTrimmedLeft(40.f) : plate.withTrimmedRight(40.f);
            const auto y = plate.getCentreY() + (down ? 1.5f : 0.f);
            const auto word = side == 0 ? "TARGET" : "YOURS";
            letter(g, Box(inner.getX(), y - 21.f, inner.getWidth(), 24.f), word, strongFont(17.f, .12f), down ? accent.brighter(.25f) : face::ivory.withAlpha(.74f));
            const Point at(inner.getCentreX(), y + 15.f);
            lamp(g, at, accent, down ? 1.f : 0.f, 3.6f);
        }
        line(g, { rocker.getCentreX(), rocker.getY() + 4.f }, { rocker.getCentreX(), rocker.getBottom() - 2.f }, juce::Colours::black.withAlpha(.6f), 1.6f);
        line(g, { rocker.getCentreX() + 1.5f, rocker.getY() + 4.f }, { rocker.getCentreX() + 1.5f, rocker.getBottom() - 2.f }, face::ivory.withAlpha(.12f), 1.f);
        if (arming) { g.setColour(glass::mint); g.drawRoundedRectangle(area.reduced(1.5f), 8.f, 2.f); }
    }
private:
    Rig& rig;
    bool onTarget = false, drawn = false, arming = false;
};

// ---------------------------------------------------------------------------
// Cover plates and the row of section tabs
// ---------------------------------------------------------------------------
class Cover final : public juce::Button {
public:
    Cover(Rig& r, const String& id, int stageBehind, String nameIn, String contentsIn)
        : juce::Button({}), rig(r), stage(stageBehind), name(std::move(nameIn)), contents(std::move(contentsIn)) {
        describe(*this, id, "Plate " + String(stage) + ", " + name + ". Press to lift it", "Lifts this plate and opens stage " + String(stage) + ". " + contents);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        onClick = [this] { rig.plugin.setStage(stage); };
    }

    // On while the controls behind should be covered. Leaving, it slides up out of its rebate.
    void setCovering(bool shouldCover) {
        if (shouldCover == covering) return;
        covering = shouldCover;
        lift = covering ? 0.f : isShowing() ? .01f : 1.f;
        setInterceptsMouseClicks(covering, false);
        place();
    }
    void advance() { if (!covering && lift < 1.f) { lift = std::min(1.f, lift + .14f); place(); } }
    void remove() { // off at once, with nothing sliding away. Learn has no plates
        if (!covering && lift >= 1.f) return;
        covering = false;
        lift = 1.f;
        setInterceptsMouseClicks(false, false);
        place();
    }

    void paintButton(Graphics& g, bool over, bool down) override {
        const auto area = getLocalBounds().toFloat().reduced(3.f, 2.f).withTrimmedBottom(2.f).translated(0, down ? 1.f : 0.f);
        coverPlate(g, area, rig.materials, stage * 7 + getWidth(), over, 6.f);
        const auto large = area.getWidth() > 500.f;
        auto angle = static_cast<float>(stage) * .9f + .4f;
        for (auto x : { area.getX() + 15.f, area.getRight() - 15.f })
            for (auto y : { area.getY() + 15.f, area.getBottom() - 15.f }) { screw(g, { x, y }, large ? 5.4f : 4.6f, angle, false); angle += 1.27f; }

        const auto number = wordmarkFont(large ? 86.f : 52.f);
        const auto title = strongFont(large ? 19.f : 14.f, .24f);
        const auto c = area.getCentre();
        if (large) {
            const auto width = 92.f + std::max(widthOf(title, name.toUpperCase()), widthOf(noteFont(17.f), contents));
            const auto x = c.x - width * .5f;
            stamped(g, { x, c.y - 58.f, 76.f, 108.f }, String(stage), number, Justification::centred);
            stamped(g, { x + 92.f, c.y - 34.f, area.getRight() - x - 100.f, 26.f }, name.toUpperCase(), title, Justification::centredLeft);
            stamped(g, { x + 92.f, c.y - 4.f, area.getRight() - x - 110.f, 24.f }, contents, noteFont(17.f), Justification::centredLeft);
        } else {
            stamped(g, { area.getX(), c.y - 78.f, area.getWidth(), 58.f }, String(stage), number, Justification::centred);
            stamped(g, { area.getX(), c.y - 18.f, area.getWidth(), 20.f }, name.toUpperCase(), title, Justification::centred);
            juce::AttributedString a;
            a.append(contents, noteFont(14.f), pewter::stamp);
            a.setJustification(Justification::centredTop);
            a.setLineSpacing(2.f);
            a.draw(g, { area.getX() + 14.f, c.y + 7.f, area.getWidth() - 28.f, area.getBottom() - c.y - 40.f });
        }
        const auto cue = over ? face::coral : pewter::stamp;
        const auto foot = Box(area.getX(), area.getBottom() - 29.f, area.getWidth(), 18.f);
        const auto font = strongFont(10.8f, .14f);
        const auto word = String(area.getWidth() < 150.f ? "LIFT" : "LIFT THIS PLATE");
        letter(g, foot.translated(9.f, 0), word, font, cue);
        chevron(g, { foot.getCentreX() - widthOf(font, word) * .5f - 1.f, foot.getCentreY() + 1.f }, -juce::MathConstants<float>::halfPi, 3.4f, cue, 1.7f);
    }

private:
    void place() {
        setVisible(covering || lift < 1.f);
        setAlpha(covering ? 1.f : 1.f - dawn::smooth(lift));
        setTransform(covering || lift >= 1.f ? juce::AffineTransform() : juce::AffineTransform::translation(0, -46.f * dawn::smooth(lift)));
    }
    Rig& rig;
    const int stage;
    const String name, contents;
    bool covering = true;
    float lift = 0;
};

class Tab final : public juce::Button {
public:
    Tab(Rig& r, const String& id, int stageBehind, String nameIn) : juce::Button({}), rig(r), stage(stageBehind), name(std::move(nameIn)) {
        describe(*this, id, name, "Shows " + name);
        setClickingTogglesState(false);
    }
    void refresh(bool chosen) {
        const auto& p = rig.plugin;
        const auto isOpen = p.stage() >= stage;
        const auto hint = p.revealed() ? marked : false;
        const auto isNew = p.learning() && p.stage() == stage; // Studio opens everything, so nothing there is new
        setVisible(isOpen || !p.learning());                    // a section Learn hasn't reached isn't on the panel yet
        if (isOpen == open && chosen == getToggleState() && hint == flagged && isNew == fresh && drawn) return;
        open = isOpen; flagged = hint; fresh = isNew; drawn = true;
        setToggleState(chosen, juce::dontSendNotification);
        setTitle(name + (open ? fresh ? ", new in this stage" : "" : ", behind plate " + String(stage)));
        getProperties().set(property::help, open ? "Shows " + name : name + " is behind plate " + String(stage) + ". Look at the plate before you lift it");
        repaint();
    }
    bool marked = false; // a revealed target differs from yours in here

    void paintButton(Graphics& g, bool over, bool down) override {
        auto area = getLocalBounds().toFloat().reduced(2.f, 2.f);
        const auto on = getToggleState();
        const auto font = strongFont(11.3f, .12f);
        if (!open) {
            const auto closed = strongFont(11.f, .09f);
            area = area.withTrimmedBottom(4.f).translated(0, down ? .8f : 0.f);
            coverPlate(g, area, rig.materials, stage * 13 + 3, over, 4.5f);
            screw(g, { area.getX() + 9.f, area.getCentreY() }, 3.2f, static_cast<float>(stage) * 1.1f, false);
            screw(g, { area.getRight() - 9.f, area.getCentreY() }, 3.2f, static_cast<float>(stage) * 2.3f + 1.f, false);
            stamped(g, area.reduced(16.f, 0), name.toUpperCase(), closed, Justification::centred);
            if (on) { g.setColour(face::coral); g.fillRoundedRectangle(area.withTrimmedTop(area.getHeight() - 2.4f).reduced(24.f, 0), 1.2f); }
            return;
        }
        if (on) {
            Path tab;
            tab.addRoundedRectangle(area.getX(), area.getY(), area.getWidth(), area.getHeight() + 4.f, 6.f, 6.f, true, true, false, false);
            g.setColour(face::bay);
            g.fillPath(tab);
            g.setColour(face::rule);
            g.strokePath(tab, juce::PathStrokeType(1.f));
            g.setColour(face::coral);
            g.fillRoundedRectangle(area.withHeight(3.f).reduced(5.f, 0), 1.5f);
        } else if (over || down) {
            g.setColour(face::paper.withAlpha(.7f));
            g.fillRoundedRectangle(area.withTrimmedBottom(4.f), 5.f);
        }
        letter(g, area.reduced(6.f, 0).withTrimmedBottom(on ? 0.f : 3.f), name.toUpperCase(), font, on ? face::ink : over ? face::ink : face::label);
        if (flagged) disc(g, { area.getRight() - 12.f, area.getCentreY() - 1.f }, 3.f, face::teal);
        if (fresh) { // a word, not only a colour
            const auto tag = Box(30.f, 13.f).withPosition(area.getRight() - 35.f, area.getY() - 1.f);
            g.setColour(face::coral);
            g.fillRoundedRectangle(tag, 3.f);
            letter(g, tag, "NEW", strongFont(9.f, .08f), face::paper);
        }
    }
private:
    Rig& rig;
    const int stage;
    const String name;
    bool open = false, flagged = false, fresh = false, drawn = false;
};

// ---------------------------------------------------------------------------
// Playing without a keyboard to hand
// ---------------------------------------------------------------------------
class HoldKey final : public juce::Button {
public:
    explicit HoldKey(Rig& r) : juce::Button({}), rig(r) {
        const auto app = rig.plugin.isStandalone();
        describe(*this, "hold", "Hold a note", app ? "Sounds the last note while you press. The space bar does the same. Double-click to keep it going"
                                                   : "Sounds the last note while you press. Double-click to keep it going");
    }
    ~HoldKey() override { release(); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        if (std::exchange(latched, false)) { release(); ignoreUp = true; return; }
        ignoreUp = false;
        press();
    }
    void mouseUp(const juce::MouseEvent&) override { if (!ignoreUp && !latched) release(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || ignoreUp) return;
        latched = true;
        press();
    }
    // A screen reader or a test can only press and let go, so for them it latches.
    void clicked() override { latched = !down; latched ? press() : release(); }
    void setFromSpace(bool isDown) { if (isDown != spaceDown) { spaceDown = isDown; repaint(); } }
    void release() { latched = false; if (std::exchange(down, false)) { rig.plugin.hold(false); repaint(); } }
    void visibilityChanged() override { if (!isVisible()) release(); }

    void paintButton(Graphics& g, bool over, bool) override {
        const auto lit = down || spaceDown;
        const auto area = getLocalBounds().toFloat().reduced(2.f).translated(0, lit ? 1.f : 0.f);
        if (!lit) { g.setColour(face::shade.withAlpha(.22f)); g.fillRoundedRectangle(area.translated(0, 1.6f), 4.5f); }
        g.setColour(lit ? face::coral : over ? face::linen.brighter(.04f) : face::paper);
        g.fillRoundedRectangle(area, 4.5f);
        g.setColour(lit ? face::coral.darker(.3f) : over ? face::ruleDeep : face::rule);
        g.drawRoundedRectangle(area.reduced(.5f), 4.5f, 1.f);
        const auto word = String(latched ? "HOLDING" : "HOLD");
        const auto font = strongFont(11.f, latched ? .06f : .12f);
        letter(g, area.translated(8.f, 0), word, font, lit ? face::paper : face::ink);
        const Point c(area.getCentreX() - widthOf(font, word) * .5f - 5.f, area.getCentreY());
        disc(g, c, 3.3f, lit ? face::paper : face::putty);
        g.setColour(lit ? face::paper : face::ruleDeep);
        g.drawEllipse(squareAt(c, 6.6f), 1.f);
    }
private:
    void press() { if (!std::exchange(down, true)) rig.plugin.hold(true); repaint(); }
    Rig& rig;
    bool down = false, latched = false, ignoreUp = false, spaceDown = false;
};

class Keys final : public juce::Component {
public:
    explicit Keys(Rig& r) : rig(r) {
        describe(*this, "keys", "Keyboard", "Play with the mouse. Lower down a key is louder");
        setRange(36, 84);
    }
    ~Keys() override { let(); }
    void setRange(int from, int to) { // from a C to a C
        let();
        lowest = from; highest = to; whites = 0;
        for (int n = lowest; n <= highest; ++n) whites += isWhite(n);
        repaint();
    }
    void refresh() {
        std::array<bool, 128> now {};
        for (int n = lowest; n <= highest; ++n) now[static_cast<size_t>(n)] = rig.plugin.keyDown(n) || n == playing;
        if (now != lit) { lit = now; repaint(); }
    }
    void mouseDown(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu()) strike(e.position); }
    void mouseDrag(const juce::MouseEvent& e) override { if (playing >= 0) strike(e.position); }
    void mouseUp(const juce::MouseEvent&) override { let(); }
    void visibilityChanged() override { if (!isVisible()) let(); }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        g.setColour(face::paper.withAlpha(.9f));
        g.drawRoundedRectangle(area.reduced(1.f).translated(0, 1.f), 7.f, 1.f);
        g.setColour(Colour(0xff1b1511));
        g.fillRoundedRectangle(area.reduced(1.f), 7.f);
        for (int pass = 0; pass < 2; ++pass)
            for (int n = lowest; n <= highest; ++n) {
                if (isWhite(n) != (pass == 0)) continue;
                const auto on = lit[static_cast<size_t>(n)];
                auto key = keyArea(n);
                if (pass == 0) {
                    key = key.reduced(.9f, 0);
                    Path p;
                    p.addRoundedRectangle(key.getX(), key.getY(), key.getWidth(), key.getHeight(), 3.5f, 3.5f, false, false, true, true);
                    const auto c = on ? glass::coral.interpolatedWith(face::ivory, .18f) : Colour(0xfff0e8d8);
                    g.setGradientFill({ c.darker(.13f), 0, key.getY(), c, 0, key.getY() + key.getHeight() * .3f, false });
                    g.fillPath(p);
                    g.setColour(face::shade.withAlpha(on ? .1f : .18f));
                    g.fillRect(key.withTrimmedTop(key.getHeight() - 3.f).reduced(3.f, 0));
                    if (n % 12 == 0) letter(g, key.withTrimmedTop(key.getHeight() - 22.f).withHeight(16.f), juce::MidiMessage::getMidiNoteName(n, true, true, 3), labelFont(11.f, 0), on ? face::paper : face::label);
                } else {
                    g.setColour(juce::Colours::black.withAlpha(.35f));
                    g.fillRoundedRectangle(key.translated(1.6f, 2.f), 2.5f);
                    const auto c = on ? face::coral : face::slate;
                    g.setGradientFill({ c.darker(.35f), 0, key.getY(), c.brighter(.14f), 0, key.getBottom(), false });
                    g.fillRoundedRectangle(key, 2.5f);
                    g.setColour(face::ivory.withAlpha(.16f));
                    g.fillRoundedRectangle(key.reduced(3.f, 0).withTrimmedTop(key.getHeight() - 9.f).withHeight(5.f), 2.f);
                }
            }
        g.setGradientFill({ juce::Colours::black.withAlpha(.45f), 0, area.getY() + 5.f, juce::Colours::transparentBlack, 0, area.getY() + 14.f, false });
        g.fillRect(area.reduced(5.f).withHeight(9.f));
    }
private:
    static bool isWhite(int n) { constexpr int black = 0b010101001010; return (black >> (n % 12) & 1) == 0; }
    Box keyArea(int n) const {
        const auto area = getLocalBounds().toFloat().reduced(5.f);
        const auto w = area.getWidth() / static_cast<float>(whites);
        int before = 0;
        for (int i = lowest; i < n; ++i) before += isWhite(i);
        const auto x = area.getX() + w * static_cast<float>(before);
        return isWhite(n) ? Box(x, area.getY(), w, area.getHeight()) : Box(x - w * .31f, area.getY(), w * .62f, area.getHeight() * .6f);
    }
    void strike(Point at) {
        int hit = -1;
        for (int pass = 0; pass < 2 && hit < 0; ++pass)
            for (int n = lowest; n <= highest; ++n)
                if (isWhite(n) == (pass == 1) && keyArea(n).contains(at)) { hit = n; break; }
        if (hit < 0 || hit == playing) return;
        let();
        const auto key = keyArea(hit);
        playing = hit;
        rig.plugin.key(hit, juce::jlimit(.25f, 1.f, .3f + .7f * (at.y - key.getY()) / key.getHeight()), true);
        refresh();
    }
    void let() {
        const auto n = std::exchange(playing, -1);
        if (n < 0) return;
        rig.plugin.key(n, 0.f, false);
        refresh();
    }
    Rig& rig;
    int lowest = 36, highest = 84, whites = 0, playing = -1;
    std::array<bool, 128> lit {};
};

// ---------------------------------------------------------------------------
// Output: a level and its fader in one
// ---------------------------------------------------------------------------
class OutputFader final : public Grip {
public:
    explicit OutputFader(Rig& r) : Grip(r, output) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); }
    void show(float left, float right) {
        const auto was = shown;
        const float in[] { left, right };
        for (size_t i = 0; i < 2; ++i) {
            const auto db = juce::Decibels::gainToDecibels(in[i], -60.f);
            shown[i] = std::max(db, shown[i] - 1.6f);
            if (shown[i] < -59.f) shown[i] = -60.f;
        }
        if (was != shown) repaint();
    }
    void clear() { if (std::exchange(shown, { -60.f, -60.f }) != std::array { -60.f, -60.f }) repaint(); }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        letter(g, area.withHeight(15.f), "OUTPUT", labelFont(11.f), face::label, Justification::centredLeft);
        letter(g, area.withHeight(15.f), readout(), readoutFont(12.5f), face::ink, Justification::centredRight);
        const auto rail = railOf(area);
        for (int i = 0; i < 2; ++i) {
            const auto row = Box(rail.getX(), rail.getY() + 5.5f * static_cast<float>(i), rail.getWidth(), 3.6f);
            g.setColour(face::putty);
            g.fillRoundedRectangle(row, 1.6f);
            const auto t = juce::jlimit(0.f, 1.f, (shown[static_cast<size_t>(i)] + 60.f) / 60.f);
            if (t > 0.f) { g.setColour(shown[static_cast<size_t>(i)] > -1.f ? face::coral : face::slate); g.fillRoundedRectangle(row.withWidth(row.getWidth() * t), 1.6f); }
        }
        const auto x = rail.getX() + rail.getWidth() * dial();
        const auto cap = Box(8.f, 19.f).withCentre({ x, rail.getCentreY() });
        g.setColour(face::shade.withAlpha(.3f));
        g.fillRoundedRectangle(cap.translated(0, 1.5f), 2.f);
        g.setColour(active() ? face::coral.brighter(.1f) : face::coral);
        g.fillRoundedRectangle(cap, 2.f);
        g.setColour(face::paper);
        g.fillRect(cap.withSizeKeepingCentre(1.4f, 11.f));
        if (arming) armingRing(g, area);
    }
protected:
    float throwOf() const override { return railOf(getLocalBounds().toFloat()).getWidth(); }
    Box readoutArea() const override { return getLocalBounds().toFloat().withHeight(15.f); }
private:
    static Box railOf(Box area) { return Box(area.getX() + 4.f, area.getY() + 22.f, area.getWidth() - 8.f, 9.1f); }
    std::array<float, 2> shown { -60.f, -60.f };
};

} // namespace whittle::ui
