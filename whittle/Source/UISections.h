#pragma once

#include "UIControls.h"

// The seven sections. Each one owns its controls and hides whatever its stage hasn't reached. In Play it
// lays a plate over the space, and Stage 8's additions live beside the controls they extend, under a
// smaller plate of their own. In Learn there are no plates. A section draws its controls together and
// puts a note beside them that says what each one is for.

namespace whittle::ui {

// What an LFO does in two seconds, so that its rate can be seen as well as set.
class LfoWindow final : public Window {
public:
    LfoWindow(Rig& r, bool first)
        : Window(r, first ? "lfo1Window" : "lfo2Window", first ? "LFO 1" : "LFO 2", "Two seconds of this movement"),
          wave(first ? lfo1Wave : lfo2Wave), rateOf(first ? lfo1Rate : lfo2Rate), division(first ? lfo1Div : lfo2Div), accent(first ? glass::coral : glass::brass) {
        setInterceptsMouseClicks(false, false);
    }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f);
        smallGlass(g, area);
        const auto plot = area.reduced(10.f, 11.f);
        const auto awake = audible(rig.plugin.yours(), wave);
        for (int i = 0; i <= 4; ++i) {
            const auto x = plot.getX() + plot.getWidth() * static_cast<float>(i) / 4.f;
            line(g, { x, plot.getY() }, { x, plot.getBottom() }, glass::etch.withAlpha(i % 2 ? .06f : .14f));
        }
        constexpr Shape shapes[] { Shape::sine, Shape::triangle, Shape::saw, Shape::square, Shape::random };
        const auto shape = shapes[static_cast<size_t>(juce::jlimit(0, 4, juce::roundToInt(seen[wave])))];
        const auto beats = divisionBeats[static_cast<size_t>(juce::jlimit(0, 8, juce::roundToInt(seen[division])))];
        const auto turns = 2.f * (beats > 0.f ? shownTempo / (60.f * beats) : seen[rateOf]);
        const auto steps = juce::jlimit(120, 1400, juce::roundToInt(turns * 26.f));
        Path p;
        for (int i = 0; i <= steps; ++i) {
            const auto t = static_cast<float>(i) / static_cast<float>(steps);
            auto phase = turns * t;
            auto v = waveAt(shape, phase);
            if (shape == Shape::random) { // a fresh value each cycle, repeatable so that it doesn't flicker
                const auto k = static_cast<uint32_t>(phase) * 2654435761u + 77777u;
                v = static_cast<float>((k ^ (k >> 15)) & 0xffffu) / 32767.5f - 1.f;
            }
            const Point at(plot.getX() + t * plot.getWidth(), plot.getCentreY() - v * plot.getHeight() * .46f);
            i == 0 ? p.startNewSubPath(at) : p.lineTo(at);
        }
        if (awake) stroke(g, p, accent.withAlpha(.16f), 5.f);
        stroke(g, p, awake ? accent : glass::etch.withAlpha(.34f), 1.7f);
    }
private:
    const size_t wave, rateOf, division;
    const Colour accent;
};

// The number at the front of a matrix row. Lit once the row does something.
class RouteLamp final : public juce::Component {
public:
    RouteLamp(Rig& r, int n) : rig(r), row(static_cast<size_t>(n)) { setInterceptsMouseClicks(false, false); setAccessible(false); }
    void refresh() {
        const auto now = routeLive(rig.plugin.yours(), routes[row]);
        if (now != on || !drawn) { on = now; drawn = true; repaint(); }
    }
    void paint(Graphics& g) override {
        const auto c = getLocalBounds().toFloat().getCentre();
        disc(g, c, 10.5f, on ? face::coral : face::putty);
        g.setColour(on ? face::coral.darker(.3f) : face::ruleDeep);
        g.drawEllipse(squareAt(c, 20.4f), .9f);
        letter(g, squareAt(c, 21.f), String(static_cast<int>(row) + 1), strongFont(11.5f, 0), on ? face::paper : face::label);
    }
private:
    Rig& rig;
    const size_t row;
    bool on = false, drawn = false;
};

// What these controls are for, in the space their Studio neighbours will take. Definitions only, the same
// for every exercise, so nothing here can hint at a target.
class SectionNote final : public juce::Component {
public:
    struct Entry { const char *name, *text; };
    SectionNote(Rig& r, int fromStage, const String& name) : rig(r), stage(fromStage) {
        describe(*this, "note" + name, {}, {});
        setInterceptsMouseClicks(false, false);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }
    void say(std::vector<Entry> lines) { entries = std::move(lines); }
    void refresh() {
        const auto now = rig.plugin.stage() == stage;
        if (now == fresh && drawn) return;
        fresh = now; drawn = true;
        setTitle((fresh ? "New in stage " : "From stage ") + String(stage));
        String words;
        for (const auto& e : entries) words << e.name << ", " << e.text << ". ";
        setDescription(words.trimEnd());
        repaint();
    }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.f, 2.f);
        g.setColour(face::shade.withAlpha(.12f));
        g.fillRoundedRectangle(area.translated(0, 1.4f), 5.f);
        g.setColour(face::paper);
        g.fillRoundedRectangle(area, 5.f);
        g.setColour(face::rule);
        g.drawRoundedRectangle(area.reduced(.5f), 5.f, 1.f);
        auto inner = area.reduced(14.f, 11.f);
        letter(g, inner.removeFromTop(14.f), getTitle().toUpperCase(), strongFont(10.8f, .13f), fresh ? face::coral : face::label, Justification::centredLeft);
        inner.removeFromTop(7.f);
        for (auto size = 13.5f; size > 10.f; size -= .25f) {
            std::vector<juce::TextLayout> blocks;
            auto tall = 0.f;
            for (const auto& e : entries) {
                juce::AttributedString a;
                a.append(e.name, makeFont("Avenir Next", "Demi Bold", size, .01f), face::ink);
                a.append("  " + String(e.text).replace("Osc ", "Osc" + String::charToString(0xa0)), bodyFont(size), face::label); // a number stays with its name
                a.setLineSpacing(1.f);
                blocks.emplace_back().createLayout(a, inner.getWidth());
                tall += blocks.back().getHeight();
            }
            const auto gap = juce::jmin(11.f, (inner.getHeight() - tall) / static_cast<float>(std::max<size_t>(1, entries.size() - 1)));
            if (gap < 5.f) continue;
            for (const auto& b : blocks) { b.draw(g, inner.removeFromTop(b.getHeight())); inner.removeFromTop(gap); }
            return;
        }
    }
private:
    Rig& rig;
    const int stage;
    std::vector<Entry> entries;
    bool fresh = false, drawn = false;
};

class Section : public juce::Component {
public:
    static constexpr int width = 898, height = 286;
    Section(Rig& r, int stageBehind, const String& name, const String& contents)
        : stage(stageBehind), rig(r), note(r, stageBehind, name), cover(r, "plate" + String(stageBehind) + (stageBehind == 7 ? name.substring(0, 1) : String()), stageBehind, name, contents) {
        setSize(width, height);
        setComponentID("section" + name.removeCharacters(" "));
        setTitle(name);
        quiet(*this);
        setInterceptsMouseClicks(false, true);
    }

    void refresh() {
        const auto open = rig.plugin.stage();
        const auto learning = rig.plugin.learning();
        for (auto& c : controls) {
            c.component->setVisible(c.stage <= open);
            if (c.stage <= open) c.refresh();
        }
        if (const auto wanted = learning && open < stageCount; wanted != together) { together = wanted; arrange(together); repaint(); }
        note.setVisible(together && open >= stage);
        if (note.isVisible()) note.refresh();
        if (learning) {
            cover.remove();
            if (studio) studio->remove();
        } else {
            cover.setCovering(open < stage);
            if (studio) {
                studio->setVisible(open >= stage && (open < stageCount || studio->isVisible()));
                if (open >= stage) studio->setCovering(open < stageCount);
            }
        }
        if (open != seenStage) { seenStage = open; repaint(); }
    }
    void advance() { cover.advance(); if (studio) studio->advance(); }
    bool holds(size_t i) const { return std::find(owned.begin(), owned.end(), i) != owned.end(); }

    void paint(Graphics& g) override {
        const auto open = rig.plugin.stage();
        if (open < stage) return;
        for (const auto& h : headings) if (h.stage <= open) heading(g, h.area.toFloat(), h.name);
        for (const auto& l : labels) if (l.stage <= open) letter(g, l.area.toFloat().withTrimmedRight(9.f), l.name.toUpperCase(), labelFont(11.f), face::label, Justification::centredLeft, .85f);
        for (const auto& a : arrows) if (a.stage <= open) {
            const auto c = a.area.toFloat().getCentre();
            line(g, c.translated(-5.f, 0), c.translated(4.f, 0), face::ruleDeep, 1.4f);
            chevron(g, c.translated(3.f, 0), 0.f, 3.2f, face::ruleDeep, 1.4f);
        }
    }

    const int stage;

protected:
    // Learn's arrangement, with the stage's own controls side by side and the note after them.
    virtual void arrange(bool /*isTogether*/) {}
    void put(const char* id, Area area) { auto* c = findChildWithID(id); jassert(c != nullptr); if (c != nullptr) c->setBounds(area); }

    void group(const String& name, int x, int w, int needs = 0, int y = 12) { headings.push_back({ name, { x, y, w, 16 }, std::max(stage, needs) }); }

    template <class T, class... Args> T& add(int needs, Area area, Args&&... args) {
        auto made = std::make_unique<T>(rig, std::forward<Args>(args)...);
        auto& ref = *made;
        ref.setBounds(area);
        addAndMakeVisible(ref);
        controls.push_back({ std::move(made), needs, [&ref] { ref.refresh(); } });
        return ref;
    }
    Dial& dial(size_t i, Area area, Colour accent = face::coral, const char* name = nullptr) { owned.push_back(i); return add<Dial>(specs[i].stage, area, i, accent, name); }
    Selector& pick(size_t i, Area area, std::vector<Option> options, bool captions = false) { owned.push_back(i); return add<Selector>(specs[i].stage, area, i, std::move(options), captions); }
    void label(size_t i, Area area) { labels.push_back({ specs[i].label, area, specs[i].stage }); }

    // One line of a studio column: its name on the left, the control on the right.
    static constexpr int nameWidth = 84, rowHeight = 32;
    Area rowOf(size_t i, int x, int y, int w) { label(i, { x, y, nameWidth, rowHeight }); return { x + nameWidth, y, w - nameWidth, rowHeight }; }
    void pickRow(size_t i, int x, int y, int w, const juce::StringArray& names = {}) { const auto a = rowOf(i, x, y, w); pick(i, a, optionsOf(i, names)); }
    void menuRow(size_t i, int x, int y, int w) { const auto a = rowOf(i, x, y, w); owned.push_back(i); add<Picker>(specs[i].stage, a, i); }
    void barRow(size_t i, int x, int y, int w, Colour accent = face::coral) { const auto a = rowOf(i, x, y, w); owned.push_back(i); add<Bar>(specs[i].stage, a, i, accent); }

    void explain(std::vector<SectionNote::Entry> lines, Area area = { 660, 12, 224, 264 }) {
        note.say(std::move(lines));
        note.setBounds(area);
        addChildComponent(note);
    }
    void finish(Area studioArea = {}, const String& studioContents = {}) {
        if (!studioArea.isEmpty()) {
            studio = std::make_unique<Cover>(rig, getComponentID().replace("section", "studio"), stageCount, "Studio", studioContents);
            studio->setBounds(studioArea);
            addAndMakeVisible(*studio);
        }
        cover.setBounds(getLocalBounds().reduced(5));
        addAndMakeVisible(cover);
        refresh();
    }

    struct Label { String name; Area area; int stage; };
    std::vector<Label> headings, labels, arrows;
    std::vector<size_t> owned; // every parameter in here
    Rig& rig;

private:
    struct Held { std::unique_ptr<juce::Component> component; int stage; std::function<void()> refresh; };
    std::vector<Held> controls;
    std::unique_ptr<Cover> studio;
    SectionNote note;
    Cover cover;
    int seenStage = -1;
    bool together = false;
};

// --- 2 -------------------------------------------------------------------------------------------------
class BrightnessSection final : public Section {
public:
    explicit BrightnessSection(Rig& r) : Section(r, 2, "Brightness", "Resonance, and an envelope that opens and closes the filter") {
        group("Filter", 18, 118);
        dial(resonance, { 18, 36, 118, 112 });
        dial(envAmount, { 18, 156, 118, 112 }, face::ochre.darker(.18f), "Env amount");
        group("Filter envelope", 160, 480);
        add<EnvelopeWindow>(2, { 160, 38, 480, 118 }, true);
        int x = 160;
        for (const auto i : { filterA, filterD, filterS, filterR }) { dial(i, { x, 162, 120, 112 }, face::ochre.darker(.18f)); x += 120; }
        group("Studio", 668, 210, 8);
        pickRow(filterModel, 668, 44, 210);
        pickRow(slope, 668, 98, 210, { "12 dB", "24 dB" });
        pickRow(response, 668, 152, 210, { "Low", "Band", "High" });
        barRow(keyTrack, 668, 206, 210);
        explain({ { "Resonance", "rings the harmonics nearest the cutoff" },
                  { "Env amount", "how far each key throws the filter open, or shut below zero" },
                  { "Attack, Decay, Release", "how long the filter takes to move" },
                  { "Sustain", "where it settles while you hold the key" } });
        finish({ 654, 6, 238, 274 }, "Another filter, its slope and response, and key tracking");
    }
};

// --- 3 -------------------------------------------------------------------------------------------------
class ShapeSection final : public Section {
public:
    explicit ShapeSection(Rig& r) : Section(r, 3, "Shape", "How loudness rises and falls, and the width of a pulse") {
        group("Amp envelope", 18, 560);
        add<EnvelopeWindow>(3, { 18, 38, 560, 118 }, false);
        int x = 18;
        for (const auto i : { ampA, ampD, ampS, ampR }) { dial(i, { x, 162, 140, 112 }); x += 140; }
        group("Osc 1 pulse", 608, 270);
        add<PulseWindow>(3, { 608, 38, 270, 118 });
        dial(width1, { 683, 162, 120, 112 }, face::teal);
        explain({ { "Attack", "how long the note takes to arrive" },
                  { "Decay", "how long it takes to fall to the sustain level" },
                  { "Sustain", "how loud it stays while you hold the key" },
                  { "Release", "how long it rings after you let go" },
                  { "Width", "square in the middle, thin and nasal towards either end. Pulse wave only" } });
        finish();
    }
protected:
    void arrange(bool together) override {
        const auto w = together ? 420 : 560, step = w / 4;
        put("ampEnvelope", { 18, 38, w, 118 });
        int x = 18;
        for (auto* id : { "ampA", "ampD", "ampS", "ampR" }) { put(id, { x, 162, step, 112 }); x += step; }
        headings[0].area.setWidth(w);
        headings[1].area = together ? Area(466, 12, 172, 16) : Area(608, 12, 270, 16);
        put("pulseWindow", together ? Area(466, 38, 172, 118) : Area(608, 38, 270, 118));
        put("width1", together ? Area(492, 162, 120, 112) : Area(683, 162, 120, 112));
    }
};

// --- 4 -------------------------------------------------------------------------------------------------
class LayersSection final : public Section {
public:
    explicit LayersSection(Rig& r) : Section(r, 4, "Layers", "A second oscillator, a sub, noise and the mixer") {
        group("Osc 2", 18, 298);
        pick(wave2, { 16, 38, 302, 62 }, waveOptions(wave2), true);
        dial(coarse2, { 18, 128, 99, 124 }, face::teal);
        dial(fine2, { 117, 128, 99, 124 }, face::teal);
        dial(width2, { 216, 128, 99, 124 }, face::teal);
        group("Mix", 346, 292);
        int x = 346;
        for (const auto i : { level1, level2, subLevel, noiseLevel }) { owned.push_back(i); add<Fader>(4, { x, 38, 73, 236 }, i, i == level2 ? face::teal : face::coral); x += 73; }
        group("Studio", 668, 210, 8);
        pickRow(octave1, 668, 38, 210);
        pickRow(sync2, 668, 77, 210);
        barRow(ringLevel, 668, 116, 210);
        pickRow(subWave, 668, 155, 210);
        pickRow(subOct, 668, 194, 210);
        pickRow(noiseColour, 668, 233, 210);
        explain({ { "Osc 2", "a second wave beside the first. You hear it once its fader is up" },
                  { "Tune, Fine", "Osc 2 against Osc 1, in semitones and then in cents" },
                  { "Mix", "how much of each goes into the filter" },
                  { "Sub", "weight from below Osc 1" },
                  { "Noise", "air, breath and grit" } });
        finish({ 654, 6, 238, 274 }, "Hard sync, ring modulation, octaves, sub and noise colours");
    }
};

// --- 5 -------------------------------------------------------------------------------------------------
class MotionSection final : public Section {
public:
    explicit MotionSection(Rig& r) : Section(r, 5, "Motion", "Two slow oscillators, and what a harder key changes") {
        const auto lfo = [&](int y, bool first, size_t wave, size_t rateOf, size_t one, size_t two, size_t division, size_t restart, size_t fade) {
            const auto accent = first ? face::coral : face::ochre.darker(.18f);
            group(first ? "LFO 1  pitch and width" : "LFO 2  cutoff and loudness", 18, 498, 0, y);
            pick(wave, { 16, y + 24, 236, 40 }, waveOptions(wave));
            add<LfoWindow>(5, { 18, y + 70, 232, 50 }, first);
            dial(rateOf, { 264, y + 18, 84, 106 }, accent);
            dial(one, { 348, y + 18, 84, 106 }, accent);
            dial(two, { 432, y + 18, 84, 106 }, accent);
            group("Studio", 536, 204, 8, y);
            menuRow(division, 536, y + 22, 204);
            pickRow(restart, 536, y + 57, 204, { "Free", "1st", "Each" });
            barRow(fade, 536, y + 92, 204, accent);
        };
        lfo(12, true, lfo1Wave, lfo1Rate, lfo1Pitch, lfo1Width, lfo1Div, lfo1Reset, lfo1Fade);
        lfo(148, false, lfo2Wave, lfo2Rate, lfo2Cut, lfo2Amp, lfo2Div, lfo2Reset, lfo2Fade);
        group("Velocity", 764, 116);
        dial(velAmp, { 764, 36, 116, 112 }, face::teal);
        dial(velCut, { 764, 156, 116, 112 }, face::teal);
        explain({ { "LFO 1", "a slow wave that moves the pitch, or the width of a pulse" },
                  { "LFO 2", "another, for the cutoff and the loudness" },
                  { "Rate", "how fast each one goes round" },
                  { "Velocity", "what playing harder changes. One dial for loudness, one for brightness" } });
        finish({ 524, 6, 228, 274 }, "Song tempo, restarts and fade-ins for both");
    }
protected:
    void arrange(bool together) override {
        const auto x = together ? 532 : 764;
        for (auto& h : headings) if (h.name == "Velocity") h.area.setX(x);
        put("velAmp", { x, 36, 116, 112 });
        put("velCut", { x, 156, 116, 112 });
    }
};

// --- 6 -------------------------------------------------------------------------------------------------
class TouchSection final : public Section {
public:
    explicit TouchSection(Rig& r) : Section(r, 6, "Touch", "Unison, mono and legato, glide and drive") {
        group("Unison", 18, 386);
        pick(unison, { 16, 38, 390, 40 }, optionsOf(unison));
        dial(detune, { 18, 110, 108, 134 }, face::teal);
        dial(spread, { 126, 110, 108, 134 }, face::teal);
        add<FanWindow>(6, { 246, 98, 158, 160 });
        group("Playing", 434, 206);
        pick(mode, { 432, 38, 210, 40 }, optionsOf(mode));
        dial(glide, { 477, 110, 120, 134 });
        group("Drive", 668, 96);
        dial(drive, { 656, 110, 120, 134 }, face::coral, "Into the filter");
        group("Bend", 794, 84, 8);
        dial(bendRange, { 784, 110, 104, 134 }, face::coral, "Range");
        explain({ { "Unison", "copies of both oscillators on every key" },
                  { "Detune, Spread", "how far apart the copies sit, in tune and from left to right" },
                  { "Mono", "strikes every key afresh" },
                  { "Legato", "slides without a new strike while keys overlap" },
                  { "Glide", "how long the slide takes" },
                  { "Drive", "pushes the sound into the filter until it growls" } });
        finish({ 780, 6, 112, 274 }, "Bend range");
    }
protected:
    void arrange(bool together) override {
        headings[0].area.setWidth(together ? 318 : 386);
        headings[1].area = together ? Area(356, 12, 176, 16) : Area(434, 12, 206, 16);
        headings[2].area = together ? Area(552, 12, 90, 16) : Area(668, 12, 96, 16);
        put("unison", { 16, 38, together ? 322 : 390, 40 });
        put("detune", together ? Area(14, 110, 94, 134) : Area(18, 110, 108, 134));
        put("spread", together ? Area(108, 110, 94, 134) : Area(126, 110, 108, 134));
        put("unisonWindow", together ? Area(206, 98, 130, 160) : Area(246, 98, 158, 160));
        put("mode", together ? Area(354, 38, 180, 40) : Area(432, 38, 210, 40));
        put("glide", together ? Area(384, 110, 120, 134) : Area(477, 110, 120, 134));
        put("drive", together ? Area(537, 110, 120, 134) : Area(656, 110, 120, 134));
    }
};

// --- 7 -------------------------------------------------------------------------------------------------
class RoutesSection final : public Section {
public:
    explicit RoutesSection(Rig& r) : Section(r, 7, "Routes", "Send anything that moves to anything that can be moved") {
        group("Matrix", 18, 416);
        group("Studio  four more", 464, 416, 8);
        for (int n = 0; n < 8; ++n) {
            const auto& route = routes[static_cast<size_t>(n)];
            const auto x = n < 4 ? 18 : 464, y = 46 + 58 * (n % 4), needs = n < 4 ? 7 : 8;
            add<RouteLamp>(needs, { x, y, 24, 34 }, n);
            add<Picker>(needs, { x + 30, y, 108, 34 }, route.source);
            arrows.push_back({ {}, { x + 140, y, 18, 34 }, needs });
            add<Picker>(needs, { x + 160, y, 114, 34 }, route.destination);
            add<Bar>(needs, { x + 280, y, 138, 34 }, route.amount);
            for (const auto i : { route.source, route.destination, route.amount }) owned.push_back(i);
        }
        explain({ { "A route", "lets one thing move another. Each row is one route, and does nothing until its amount leaves zero" },
                  { "First box", "what does the moving. An envelope, an LFO, how hard you play, or a wheel" },
                  { "Second box", "what gets moved" },
                  { "Amount", "how far, and which way. Below zero turns the movement upside down" } }, { 470, 12, 414, 264 });
        finish({ 450, 6, 442, 274 }, "Four more routes");
    }
};

class SpaceSection final : public Section {
public:
    explicit SpaceSection(Rig& r) : Section(r, 7, "Space", "Chorus, and an echo that carries on after you let go") {
        group("Chorus", 18, 290);
        dial(chorusRate, { 18, 34, 97, 114 }, face::teal);
        dial(chorusDepth, { 115, 34, 97, 114 }, face::teal);
        dial(chorusMix, { 212, 34, 97, 114 }, face::teal);
        add<ChorusWindow>(7, { 18, 160, 290, 110 });
        group("Delay", 338, 300);
        dial(delayTime, { 338, 34, 100, 114 });
        dial(delayFeedback, { 438, 34, 100, 114 });
        dial(delayMix, { 538, 34, 100, 114 });
        add<EchoWindow>(7, { 338, 160, 300, 110 });
        group("Studio", 668, 210, 8);
        menuRow(delayDiv, 668, 44, 210);
        pickRow(pingPong, 668, 98, 210);
        barRow(tone, 668, 152, 210);
        explain({ { "Chorus", "a copy that drifts in and out of tune with the sound" },
                  { "Rate, Depth", "how fast it drifts, and how far" },
                  { "Delay", "an echo that carries on after you let go" },
                  { "Time, Repeats", "the gap before the echo, and how many times it comes back" },
                  { "Mix", "how much of each you hear" } });
        finish({ 654, 6, 238, 274 }, "Song tempo, ping-pong and a tone for the echoes");
    }
};

} // namespace whittle::ui
