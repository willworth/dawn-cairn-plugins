#include "Plugin.h"
#include "Tutor.h"
#include "UIControls.h"
#include "UIGlass.h"
#include "UIKit.h"
#include "UILesson.h"
#include "UISections.h"

// Whittle's window. One fixed 1240 x 800 drawing, scaled as a whole, so that every control keeps its
// proportions at any size. The plug-in owns the sound, the lesson and the comparison. This only shows
// them and passes on what a hand does.
//
// Play is the whole synth with plates over what you've put away. Learn has the lesson in a pane on the
// left and the synth on the right, showing only what the stage has reached. The controls are the same
// ones in both. Face::arrange() is the only place that moves them.

namespace whittle {
namespace ui {
namespace {

// Two positions, the whole of Whittle's modes: the song's sound, or an exercise beside it.
class ModeSwitch final : public juce::Component {
public:
    explicit ModeSwitch(Rig& r) : rig(r) {
        quiet(*this);
        setTitle("Play or Learn");
        const auto set = [&](juce::TextButton& b, const char* id, const char* name, const char* help, bool toLearn) {
            b.setButtonText(name);
            describe(b, id, name, help);
            b.onClick = [this, toLearn] { rig.plugin.setLearning(toLearn); };
            addAndMakeVisible(b);
        };
        set(play, "play", "Play", "Play your own sounds. This is what the song keeps", false);
        set(learn, "learn", "Learn", "Match a sound by ear. Your song's sound waits untouched until you come back", true);
        for (auto* b : { &play, &learn }) b->setLookAndFeel(&look);
        refresh();
    }
    ~ModeSwitch() override { for (auto* b : { &play, &learn }) b->setLookAndFeel(nullptr); }
    void refresh() {
        const auto on = rig.plugin.learning();
        play.setToggleState(!on, juce::dontSendNotification);
        learn.setToggleState(on, juce::dontSendNotification);
    }
    void resized() override {
        auto area = getLocalBounds().reduced(3);
        play.setBounds(area.removeFromLeft(area.getWidth() / 2));
        learn.setBounds(area);
    }
    void paint(Graphics& g) override { recess(g, getLocalBounds().toFloat().reduced(1.f), 7.f, face::putty); }

private:
    struct Look final : juce::LookAndFeel_V4 {
        void drawButtonBackground(Graphics& g, juce::Button& b, const Colour&, bool over, bool) override {
            const auto area = b.getLocalBounds().toFloat().reduced(1.f);
            if (b.getToggleState()) {
                g.setColour(face::shade.withAlpha(.3f));
                g.fillRoundedRectangle(area.translated(0, 1.3f), 4.5f);
                g.setGradientFill({ face::coral.brighter(.05f), 0, area.getY(), face::coral.darker(.05f), 0, area.getBottom(), false });
                g.fillRoundedRectangle(area, 4.5f);
            } else if (over) { g.setColour(face::paper.withAlpha(.55f)); g.fillRoundedRectangle(area, 4.5f); }
        }
        void drawButtonText(Graphics& g, juce::TextButton& b, bool, bool) override {
            letter(g, b.getLocalBounds().toFloat(), b.getButtonText().toUpperCase(), strongFont(11.5f, .13f), b.getToggleState() ? face::paper : face::ink);
        }
    };
    Rig& rig;
    Look look;
    juce::TextButton play, learn;
};

// The sound or lesson menu. It rebuilds as it opens, so a preset saved elsewhere is already there.
class Browser final : public juce::ComboBox {
public:
    std::function<void()> prepare;
    void showPopup() override { if (prepare) prepare(); juce::ComboBox::showPopup(); }
    void settle() { for (auto* c : getChildren()) quiet(*c); }
    void showName(const char* role, const String& label) {
        // A placeholder, so that choosing the same sound again reloads it.
        // JUCE's accessibility value omits placeholders, so announce the name here.
        setSelectedId(0, juce::dontSendNotification);
        if (label == getTextWhenNothingSelected()) return;
        setTextWhenNothingSelected(label);
        setTitle(String(role) + ", " + label);
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }
};

// ---------------------------------------------------------------------------
class Face final : public juce::Component {
public:
    static constexpr int width = 1240, height = 800;

    explicit Face(Plugin& p) : plugin(p), rig { p, fittings, *materials, {}, p.isStandalone() } {
        setSize(width, height);
        setLookAndFeel(&fittings);
        setComponentID("face");
        quiet(*this);
        setOpaque(true);
        rig.menu = [this](int control, juce::Component& from) { controlMenu(control, from); };

        const auto button = [this](juce::TextButton& b, const char* id, const String& name, const String& help, std::function<void()> action) {
            b.setButtonText(name);
            describe(b, id, name, help);
            b.onClick = std::move(action);
            addAndMakeVisible(b);
        };

        // --- Header
        button(previous, "previous", "Previous", "The one before", [this] { step(-1); });
        button(next, "next", "Next", "The next one", [this] { step(1); });
        button(files, "files", "More", {}, [this] { filesMenu(); });
        previous.getProperties().set(property::glyph, 1);
        next.getProperties().set(property::glyph, 2);
        files.getProperties().set(property::glyph, 3);
        describe(sounds_, "sound", "Sound", "Choose a sound");
        describe(lessons_, "lessonMenu", "Exercise", "Choose an exercise from any stage");
        for (auto* b : { &sounds_, &lessons_ }) {
            b->setScrollWheelEnabled(false);
            addChildComponent(*b);
            b->settle();
        }
        sounds_.prepare = [this] { fillSounds(); };
        lessons_.prepare = [this] { fillLessons(); };
        sounds_.onChange = [this] { chooseSound(sounds_.getSelectedId()); };
        lessons_.onChange = [this] {
            const auto id = lessons_.getSelectedId();
            if (id <= 0) return;
            if (id - 1 != plugin.lessonIndex() || plugin.tutored()) plugin.openLesson(id - 1);
            else lessons_.showName("Exercise", plugin.lessonTitle()); // already here, so the attempt stays
        };

        for (auto* c : std::initializer_list<juce::Component*> { &holdKey, &modeSwitch, &outputFader }) addAndMakeVisible(*c);
        for (int n = 1; n <= stageCount; ++n) {
            auto disc = std::make_unique<StageDisc>(rig, n);
            addAndMakeVisible(*disc);
            discs.push_back(std::move(disc));
        }
        for (int i = 0; i < 6; ++i) {
            auto row = std::make_unique<ExerciseRow>(rig, i);
            addChildComponent(*row);
            rows.push_back(std::move(row));
        }

        // --- Glass
        spectrum.getProperties().set(property::help, "Faint bars go into the filter, bright ones survive it. Drag the brass line sideways for cutoff, upwards for resonance");
        addAndMakeVisible(scope);
        addAndMakeVisible(spectrum);
        spectrum.onGrab = [this] { plugin.begin(cutoff); if (plugin.stage() >= 2) plugin.begin(resonance); pull = { toDial(cutoff, plugin.value(cutoff)), toDial(resonance, plugin.value(resonance)) }; };
        spectrum.onMove = [this](float dx, float dy) {
            pull.x = juce::jlimit(0.f, 1.f, pull.x + dx);
            plugin.set(cutoff, snap(cutoff, toPlain(cutoff, pull.x)));
            if (plugin.stage() < 2) return;
            pull.y = juce::jlimit(0.f, highest(resonance, plugin.stage()), pull.y + dy);
            plugin.set(resonance, snap(resonance, pull.y));
        };
        spectrum.onRelease = [this] { plugin.end(cutoff); if (plugin.stage() >= 2) plugin.end(resonance); };
        spectrum.onReset = [this] { plugin.edit(cutoff, specs[cutoff].initial); if (plugin.stage() >= 2) plugin.edit(resonance, specs[resonance].initial); };

        // --- The lesson, and the keys
        for (auto* c : std::initializer_list<juce::Component*> { &paddle, &card, &onward, &revisit }) addChildComponent(*c);
        addAndMakeVisible(keys);
        onward.onClick = [this] { follow(Ways(plugin).onward); };
        revisit.onClick = [this] { follow(Ways(plugin).revisit); };
        button(check, "check", "Check", "Compares the two sounds and gives you one thing to listen for", [this] { plugin.check(); });
        button(peek, "peek", "Peek", "Lays the target's trace over yours. No settings", [this] { plugin.setPeeking(!plugin.peeking()); });
        button(reveal, "reveal", "Reveal", "Marks the target's settings on every control. This one then counts as shown", [this] { plugin.reveal(); });
        button(keep, "keep", "Keep yours", "Takes your version into the song and goes back to Play", [this] { plugin.keepYours(); say("Kept. It's your song's sound now. The three dots will take you back"); });
        check.getProperties().set(property::strong, true);
        peek.getProperties().set(property::lampOn, true);
        reveal.getProperties().set(property::lampOn, true);

        // --- The bench
        cutoffDial.setLarge();
        addAndMakeVisible(waveKeys);
        addAndMakeVisible(cutoffDial);
        const auto section = [this](auto made, const char* name) {
            const auto stage = made->stage;
            auto tab = std::make_unique<Tab>(rig, "tab" + String(name), stage, name);
            const auto i = static_cast<int>(tabs.size());
            tab->onClick = [this, i] { focus = i; refresh(true); };
            addAndMakeVisible(*tab);
            tabs.push_back(std::move(tab));
            addChildComponent(*made);
            sections.push_back(std::move(made));
        };
        section(std::make_unique<BrightnessSection>(rig), "Brightness");
        section(std::make_unique<ShapeSection>(rig), "Shape");
        section(std::make_unique<LayersSection>(rig), "Layers");
        section(std::make_unique<MotionSection>(rig), "Motion");
        section(std::make_unique<TouchSection>(rig), "Touch");
        section(std::make_unique<RoutesSection>(rig), "Routes");
        section(std::make_unique<SpaceSection>(rig), "Space");

        // --- Foot
        button(tutorButton, "tutor", "Tutor", "Pairs this window with your T3 tutor, on this Mac only. Off whenever you open Whittle", [this] {
            tutor.setEnabled(!tutor.isEnabled());
            say(tutor.isEnabled() ? "Paired. The tutor can set a sealed target and hear both sides, and can't touch your sound" : "The tutor is off");
            refresh(true);
        });
        tutorButton.getProperties().set(property::lampOn, true);
        button(cancelLearn, "midiCancel", "Cancel", "Stops waiting for a knob or pad", [this] { plugin.cancelMidiLearn(); });

        notices = plugin.noticeCount();
        knownStage = plugin.stage();
        focus = tabFor(knownStage);
        arrange(wantedLayout());
        refresh(true);
        advance();
    }

    ~Face() override {
        tutor.setEnabled(false);
        holdKey.release();
        setLookAndFeel(nullptr);
    }

    // Everything that moves by itself, thirty times a second.
    void advance() {
        if (tutor.isEnabled() && !plugin.learning()) tutor.setEnabled(false);
        tutor.tick(plugin);
        if (plugin.edition() != edition || tutor.isEnabled() != pairedSeen || plugin.midiLearning() != armedSeen || plugin.checking() != busySeen) refresh(false);
        const float tempo = plugin.tempo();
        if (std::abs(tempo - drawnTempo) >= .01f) {
            drawnTempo = tempo;
            sections[static_cast<size_t>(focus)]->refresh();
        }
        for (auto& s : sections) s->advance();

        View mine, other;
        const auto visible = plugin.look(Side::yours, mine);
        const auto both = plugin.learning() && (plugin.peeking() || plugin.revealed()) && plugin.look(Side::target, other);
        const auto dark = plugin.blind();
        scope.setBlind(dark);
        spectrum.setBlind(dark);
        if (visible && !dark) {
            scope.show(mine, both ? &other : nullptr, plugin.isStandalone() ? "Hold the space bar for a note" : "Play a note");
            spectrum.show(mine, both ? &other : nullptr, plugin.yours(), plugin.stage());
        }
        cutoffDial.setMoving(visible && !dark && mine.live ? mine.cutoff : 0.f);
        const auto left = plugin.meter(0), right = plugin.meter(1);
        if (dark) outputFader.clear(); else outputFader.show(left, right); // empty at once, so nothing moves while blind
        if (keys.isVisible()) keys.refresh();

        if (plugin.noticeCount() != notices) { notices = plugin.noticeCount(); say(plugin.notice()); }
        if (messageFrames > 0) --messageFrames;
        int pointed = 0;
        if (layout != Layout::play) for (int n = 1; n < stageCount; ++n) if (discs[static_cast<size_t>(n - 1)]->isOver()) pointed = n;
        if (std::exchange(pointedStage, pointed) != pointed) repaint(16, 66, 298, 66);
        const auto line = footLine();
        if (line != foot) { foot = line; repaint(0, 772, 1036, 28); }
    }

    void say(const String& s) { message = s; messageFrames = 210; }
    HoldKey& holdButton() { return holdKey; }
    juce::LookAndFeel& look() { return fittings; }

    void paint(Graphics& g) override {
        const auto clip = g.getClipBounds();
        const auto board = layout == Layout::play ? Area(12, 88, 1216, 238) : layout == Layout::first ? Area(632, 62, 596, 580) : Area(632, 62, 596, 296);
        if (!board.contains(clip)) materials->fillLinen(g, clip);
        if (clip.intersects(board)) boardStill.draw(g, board, static_cast<int>(layout), [&](Graphics& q) { materials->fillLinen(q, board); paintBoard(q); });
        if (clip.getY() < 90) paintHeader(g);
        if (layout != Layout::play && clip.intersects(paneArea.expanded(4))) paintPane(g);
        if (clip.intersects(sourceArea().toNearestInt().expanded(3))) paintSource(g);
        if (layout != Layout::first && clip.getBottom() > 440 && clip.getRight() > 320) recess(g, Box(327.f, 486.f, 896.f, 285.f), 6.f, face::bay);
        if (clip.getBottom() > 770) {
            const auto active = messageFrames > 0 || plugin.midiLearning() >= 0;
            const auto x = layout == Layout::play ? 24.f : 334.f;
            disc(g, { x, 786.f }, 3.f, face::coral);
            letter(g, { x + 11.f, 774.f, 1025.f - x - 11.f, 23.f }, foot, bodyFont(13.f), active ? face::ink : face::label, Justification::centredLeft, .9f);
        }
    }

private:
    // --- Drawing -------------------------------------------------------------
    void paintHeader(Graphics& g) {
        const auto font = wordmarkFont(43.f);
        const String word("whittle");
        const auto w = widthOf(font, word);
        const auto area = Box(20.f, 4.f, w + 8.f, 52.f);
        letter(g, area, word, font, face::ink, Justification::centredLeft);
        const auto baseline = area.getCentreY() + (font.getAscent() - font.getDescent()) * .5f;
        disc(g, { 20.f + w + 9.f, baseline - 4.4f }, 4.4f, face::coral);
        const String motto("start with more, cut away");
        if (layout != Layout::play) { // beside the name, so that the lesson can start higher up
            const auto small = noteFont(15.f);
            letter(g, Box(20.f + w + 28.f, 0, 230.f, 24.f).withCentre({ 20.f + w + 143.f, baseline - (small.getAscent() - small.getDescent()) * .5f }), motto, small, face::label, Justification::centredLeft);
            return;
        }
        letter(g, { 21.f, 57.f, 230.f, 24.f }, motto, noteFont(15.f), face::label, Justification::centredLeft);

        const auto stage = plugin.stage();
        letter(g, { 772.f, 59.f, 224.f, 24.f }, utf("Stage ") + String(stage) + utf(" · ") + stageName(stage), noteFont(15.f), face::ink, Justification::centredRight);
        letter(g, { 298.f, 58.f, 470.f, 25.f }, hint, noteFont(15.f), face::label, Justification::centredLeft, .88f);
    }

    // The lesson's own sheet of paper. The part you compare with is let into its foot.
    static constexpr int lessonFoot = 578;
    inline static const Area paneArea { 16, 66, 298, 705 };
    void paintPane(Graphics& g) const {
        const auto area = paneArea.toFloat().reduced(1.f);
        g.setColour(face::shade.withAlpha(.16f));
        g.fillRoundedRectangle(area.translated(0, 1.8f), 7.f);
        g.setColour(face::paper);
        g.fillRoundedRectangle(area, 7.f);
        Path base;
        base.addRoundedRectangle(area.getX(), static_cast<float>(lessonFoot), area.getWidth(), area.getBottom() - static_cast<float>(lessonFoot), 7.f, 7.f, false, false, true, true);
        g.setColour(face::bay);
        g.fillPath(base);
        g.setColour(face::rule);
        g.drawRoundedRectangle(area, 7.f, 1.f);

        const auto left = area.getX() + 14.f, wide = area.getWidth() - 28.f;
        for (const auto y : { 172.f, 329.f }) line(g, { left, y }, { left + wide, y }, face::rule);
        line(g, { area.getX(), static_cast<float>(lessonFoot) }, { area.getRight(), static_cast<float>(lessonFoot) }, face::rule);

        const auto stage = plugin.lesson().stage, count = lessonCount(stage), done = solvedIn(plugin, stage);
        letter(g, { left, 77.f, 130.f, 16.f }, "STAGE " + String(stage) + " OF " + String(stageCount - 1), strongFont(10.8f, .15f), face::coral, Justification::centredLeft);
        if (pointedStage > 0 && pointedStage != stage) // where a number would take you, by name
            letter(g, { left + 100.f, 76.f, wide - 100.f, 17.f }, stageName(pointedStage) + ", " + String(solvedIn(plugin, pointedStage)) + " of " + String(lessonCount(pointedStage)), noteFont(14.f), face::coral, Justification::centredRight);
        else letter(g, { left + 100.f, 76.f, wide - 100.f, 17.f }, done == count ? "all " + String(count) + " matched" : String(done) + " of " + String(count) + " matched", noteFont(14.f), done == count ? face::teal : face::label, Justification::centredRight);
        letter(g, { left - 1.f, 93.f, wide, 36.f }, stageName(stage), romanFont(28.f), face::ink, Justification::centredLeft);
        line(g, { discX(1), 151.f }, { discX(stageCount - 1), 151.f }, face::rule, 2.f); // one course, joined up
        heading(g, { left, 585.f, wide, 16.f }, "Compare  hold a note, then flip");
    }
    static float discX(int n) { return 42.f + 41.f * static_cast<float>(n - 1); }

    // Oscillator 1 and the cutoff. The whole synth at Stage 1, so there it has the room to say what it's for.
    Box sourceArea() const { return layout == Layout::play ? Box(17.f, 447.f, 298.f, 324.f) : layout == Layout::first ? Box(327.f, 67.f, 296.f, 571.f) : Box(327.f, 67.f, 296.f, 371.f); }
    void paintSource(Graphics& g) const {
        const auto area = sourceArea();
        recess(g, area, 6.f, face::bay);
        const auto x = area.getX() + 13.f, y = area.getY();
        const auto first = layout == Layout::first;
        heading(g, { x, y + 9.f, 272.f, 16.f }, first ? "Osc 1  the raw wave" : "Osc 1");
        if (first) heading(g, { x, y + 213.f, 272.f, 16.f }, "Cutoff  what's above it is cut away");
        else letter(g, { x, y + (layout == Layout::play ? 99.f : 105.f), 100.f, 16.f }, "CUTOFF", strongFont(10.8f, .17f), face::ink, Justification::centredLeft);
    }

    void paintBoard(Graphics& g) {
        const auto play = layout == Layout::play;
        const auto board = play ? Box(16.5f, 90.f, 1207.f, 232.f) : Box(636.5f, 66.f, 587.f, layout == Layout::first ? 572.f : 288.f);
        g.setColour(face::paper.withAlpha(.9f));
        g.drawRoundedRectangle(board.translated(0, 1.4f), 9.f, 1.2f);
        Path shape;
        shape.addRoundedRectangle(board, 9.f);
        {
            Graphics::ScopedSaveState inside(g);
            g.reduceClipRegion(shape);
            if (play) g.drawImage(materials->walnut(1207, 232), board);
            else { // both of Learn's boards are cut from one length
                const auto& length = materials->walnut(587, 572);
                const auto piece = length.getClippedImage({ length.getWidth(), std::min(length.getHeight(), juce::roundToInt(board.getHeight() * 2.f)) });
                g.drawImage(piece, board);
            }
            g.setGradientFill({ juce::Colours::black.withAlpha(.42f), 0, board.getY(), juce::Colours::transparentBlack, 0, board.getY() + 9.f, false });
            g.fillRect(board.withHeight(9.f));
            g.setGradientFill({ Colour(0xffffd9a6).withAlpha(.10f), board.getX() + 260.f, board.getY(), juce::Colours::transparentBlack, board.getX() + 260.f, board.getBottom(), false });
            g.fillRect(board);
        }
        g.setColour(Colour(0xff1d110a).withAlpha(.85f));
        g.drawRoundedRectangle(board, 9.f, 1.1f);
        auto a = .5f;
        if (play) { for (auto x : { 25.f, 461.f, 1215.5f }) for (auto y : { 100.5f, 312.f }) { screw(g, { x, y }, 3.5f, a, true); a += 1.7f; } }
        else for (auto x : { board.getX() + 9.f, board.getRight() - 9.f }) for (auto y : { board.getY() + 10.f, board.getBottom() - 10.f }) { screw(g, { x, y }, 3.5f, a, true); a += 1.7f; }
    }

    // --- Keeping up with the plug-in --------------------------------------------
    static int tabFor(int stage) { return stage >= stageCount ? 0 : juce::jlimit(0, 6, stage - 2); }

    // Play, Learn's first stage, and Learn from the second stage on.
    enum class Layout { play, first, full };
    Layout wantedLayout() const { return !plugin.learning() ? Layout::play : plugin.stage() == 1 ? Layout::first : Layout::full; }
    void arrange(Layout wanted) {
        layout = wanted;
        const auto play = layout == Layout::play, first = layout == Layout::first;

        previous.setBounds(play ? Area(258, 15, 36, 38) : Area(24, 336, 34, 36));
        next.setBounds(play ? Area(634, 15, 36, 38) : Area(234, 336, 34, 36));
        files.setBounds(play ? Area(674, 15, 40, 38) : Area(270, 336, 36, 36));
        sounds_.setBounds(296, 14, 336, 40);
        lessons_.setBounds(59, 335, 174, 38);
        holdKey.setBounds(738, 15, 88, 38);
        modeSwitch.setBounds(840, 13, 186, 42);
        outputFader.setBounds(1046, 13, 174, 42);
        for (int n = 1; n <= stageCount; ++n)
            discs[static_cast<size_t>(n - 1)]->setBounds(play ? Area(1220 - 27 * (stageCount - n + 1), 57, 27, 28)
                                                         : n < stageCount ? Area(36, 32).withCentre({ juce::roundToInt(discX(n)), 151 }) : Area(540, 15, 190, 38));

        scope.setBounds(play ? Area(33, 104, 421, 204) : first ? Area(654, 80, 552, 226) : Area(654, 78, 552, 112));
        spectrum.setBounds(play ? Area(468, 104, 739, 204) : first ? Area(654, 318, 552, 306) : Area(654, 198, 552, 144));
        keys.setBounds(play ? Area(16, 334, 1208, 100) : first ? Area(326, 650, 898, 121) : Area(636, 364, 588, 76));
        keys.setRange(36, layout == Layout::full ? 72 : 84);

        card.setBounds(30, 380, 270, 148);
        paddle.setBounds(24, 604, 282, 76);
        check.setBounds(24, 682, 282, 42);
        peek.setBounds(24, 725, 74, 38);
        reveal.setBounds(98, 725, 107, 38);
        keep.setBounds(205, 725, 101, 38);

        waveKeys.setBounds(play ? Area(28, 476, 276, 62) : first ? Area(338, 98, 274, 166) : Area(338, 98, 274, 68));
        waveKeys.setRows(first ? 2 : 1);
        cutoffDial.setBounds(play ? Area(36, 544, 260, 226) : first ? Area(328, 328, 294, 276) : Area(340, 180, 270, 252));
        for (int i = 0; i < static_cast<int>(tabs.size()); ++i) {
            tabs[static_cast<size_t>(i)]->setBounds(326 + 898 * i / 7, 446, 898 * (i + 1) / 7 - 898 * i / 7, 42);
            sections[static_cast<size_t>(i)]->setTopLeftPosition(326, 486);
        }
        tutorButton.setBounds(1118, 773, 92, 25);
        cancelLearn.setBounds(1036, 773, 80, 25);

        // A screen reader goes down the lesson first, then across the synth.
        int order = 0;
        const auto queue = [&](juce::Component& c) { c.setExplicitFocusOrder(play ? 0 : ++order); };
        for (int i = 0; i < stageCount - 1; ++i) queue(*discs[static_cast<size_t>(i)]);
        for (auto& r : rows) queue(*r);
        for (auto* c : std::initializer_list<juce::Component*> { &previous, &lessons_, &next, &files, &card, &revisit, &onward, &paddle, &check, &peek, &reveal, &keep }) queue(*c);
        repaint();
    }
    void follow(const std::optional<Ways::Way>& way) {
        if (!way) return;
        if (way->lesson >= 0) { plugin.openLesson(way->lesson); return; }
        plugin.setLearning(false);
        say("All forty matched by ear. The course is here whenever you want another go");
    }

    void refresh(bool all) {
        edition = plugin.edition();
        armedSeen = plugin.midiLearning();
        busySeen = plugin.checking();
        const auto learning = plugin.learning();
        const auto stage = plugin.stage();
        const auto exercise = learning ? plugin.lessonIndex() : -1;
        const auto paired = tutor.isEnabled();
        const auto moved = stage != knownStage || exercise != knownLesson || learning != wasLearning;
        if (moved) {
            const auto of = learning ? plugin.lesson().stage : 0;
            const auto closed = sections[static_cast<size_t>(focus)]->stage > stage;
            if (learning) {
                // A new stage opens on what it adds. Within a stage, stay where the player was.
                if (of != knownCourse || closed) focus = tabFor(of);
            } else if (stage < stageCount && (stage > knownStage || exercise != knownLesson)) focus = tabFor(stage); // the plate that has just come off
            else if (closed) focus = tabFor(stage); // going back, don't stay behind one
            if (learning && exercise != knownLesson) messageFrames = 0; // the last remark was about something else
            knownStage = stage; knownLesson = exercise; wasLearning = learning; knownCourse = of;
            all = true;
        }
        if (const auto wanted = wantedLayout(); wanted != layout) arrange(wanted);

        for (auto* c : std::initializer_list<juce::Component*> { &paddle, &card, &check, &peek, &reveal, &keep }) c->setVisible(learning);
        if (!learning) for (auto* b : { &onward, &revisit }) b->setVisible(false); // in Learn, show() below decides
        sounds_.setVisible(!learning); lessons_.setVisible(learning);
        previous.setTitle(learning ? "Previous exercise" : "Previous sound");
        next.setTitle(learning ? "Next exercise" : "Next sound");
        describe(files, "files", learning ? "Exercise options" : "Presets", learning ? "Start again, save your version, or clear your progress" : "Save and open your own sounds");

        modeSwitch.refresh();
        for (auto& d : discs) d->refresh();
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const auto count = std::max(1, lessonCount(plugin.lesson().stage)), top = 177 + 148 * i / count;
            rows[static_cast<size_t>(i)]->setBounds(22, top, 286, 177 + 148 * (i + 1) / count - top);
            rows[static_cast<size_t>(i)]->refresh();
        }
        waveKeys.refresh();
        cutoffDial.refresh();
        outputFader.refresh();
        for (size_t i = 0; i < sections.size(); ++i) {
            const auto shown = static_cast<int>(i) == focus && layout != Layout::first;
            sections[i]->setVisible(shown);
            if (shown || all) sections[i]->refresh();
            tabs[i]->marked = differs(*sections[i]);
            tabs[i]->refresh(static_cast<int>(i) == focus);
        }
        if (learning) {
            paddle.refresh();
            card.refresh();
            const auto busy = plugin.checking();
            check.setButtonText(busy ? "Listening" : "Check");
            check.setEnabled(!busy);
            const Ways ways(plugin); // one filled button at a time. Once it matches, that's the way on
            check.getProperties().set(property::strong, !ways.fresh);
            check.repaint();
            onward.setBounds(ways.revisit ? Area(163, 533, 143, 42) : Area(24, 533, 282, 42));
            revisit.setBounds(ways.onward ? Area(24, 533, 139, 42) : Area(24, 533, 282, 42));
            onward.show(ways.onward, ways.fresh, ways.finished ? String("Every exercise is matched. Goes back to your own sounds") : plugin.tutored() ? String("Leaves the sealed sound") : ways.onward ? "Opens " + titleOf(ways.onward->lesson) : String());
            revisit.show(ways.revisit, false, plugin.solved(plugin.lessonIndex()) ? String("One you haven't matched in this stage") : String("Hides the answer and starts again. Match it by ear for the tick"));
            const auto tally = plugin.solvedCount() * 100 + plugin.lesson().stage;
            if (tally != drawnTally || all) { drawnTally = tally; repaint(16, 66, 298, 66); }
            peek.setToggleState(plugin.peeking(), juce::dontSendNotification);
            reveal.setToggleState(plugin.revealed(), juce::dontSendNotification);
            reveal.setButtonText(plugin.revealed() ? "Revealed" : "Reveal");
        }
        const auto canPair = learning && stage < stageCount;
        tutorButton.setVisible(canPair);
        tutorButton.setToggleState(paired, juce::dontSendNotification);
        tutorButton.setTitle(paired ? "Tutor, paired" : "Tutor, off");
        cancelLearn.setVisible(plugin.midiLearning() >= 0);
        pairedSeen = paired;

        String words;
        if (learning) lessons_.showName("Exercise", plugin.lessonTitle());
        else {
            const auto i = plugin.soundIndex();
            const auto bank = sounds();
            words = i >= 0 && i < static_cast<int>(bank.size()) ? utf(bank[static_cast<size_t>(i)].hint) : String("Your own sound");
            sounds_.showName("Sound", plugin.soundName());
        }
        if (words != hint || all) { hint = words; repaint(0, 56, width, 32); }
        if (all) repaint(0, 772, width, 28);
    }

    bool differs(const Section& s) const {
        if (!plugin.revealed()) return false;
        for (size_t i = 0; i < paramCount; ++i)
            if (s.holds(i))
                if (const auto t = plugin.shownTarget(i); t && std::abs(toDial(i, *t) - toDial(i, plugin.value(i))) > .004f) return true;
        return false;
    }

    String footLine() {
        if (const auto arming = plugin.midiLearning(); arming >= 0)
            return arming == paddleControl ? String("Press a pad on your controller to flip the paddle") : "Turn a knob on your controller for " + String(specs[static_cast<size_t>(arming)].name);
        if (messageFrames > 0) return message;
        auto* c = isMouseOver(true) ? getComponentAt(getMouseXYRelative()) : nullptr;
        for (; c != nullptr && c != this; c = c->getParentComponent())
            if (const auto help = c->getProperties()[property::help].toString(); help.isNotEmpty()) return help;
        if (plugin.learning() && plugin.listening()) return plugin.blind() ? "Listening blind. The controls still show your sound" : "Listening to the target";
        if (tutor.isEnabled()) return tutor.status();
        if (plugin.learning()) return plugin.isStandalone() ? "Space holds a note, Return flips. Change yours until you can't hear the flip" : "Hold a note and flip. Change yours until you can't hear the flip";
        return "Right-click a control to teach it a MIDI knob. Shift-drag for fine moves, double-click to reset";
    }

    // --- Sounds and exercises -------------------------------------------------------
    enum { savedFrom = 1000 };

    void step(int by) {
        if (plugin.learning()) { by > 0 ? plugin.nextLesson() : plugin.previousLesson(); return; }
        const auto n = static_cast<int>(sounds().size());
        if (n == 0) return;
        const auto at = plugin.soundIndex();
        plugin.loadSound(at < 0 ? (by > 0 ? 0 : n - 1) : (at + n + by) % n);
    }

    void fillSounds() {
        sounds_.clear(juce::dontSendNotification);
        juce::StringArray groups;
        const auto bank = sounds();
        for (const auto& s : bank) groups.addIfNotAlreadyThere(s.group);
        for (int k = 0; k < groups.size(); ++k) {
            if (k > 0 && k % 2 == 0) sounds_.getRootMenu()->addColumnBreak();
            sounds_.addSectionHeading(groups[k]);
            for (size_t i = 0; i < bank.size(); ++i)
                if (groups[k] == bank[i].group) sounds_.getRootMenu()->addItem(static_cast<int>(i) + 1, utf(bank[i].name), true, plugin.soundIndex() == static_cast<int>(i));
        }
        saved = plugin.presetFolder().findChildFiles(juce::File::findFiles, false, String("*") + Plugin::presetExtension);
        saved.sort();
        if (!saved.isEmpty()) {
            sounds_.getRootMenu()->addColumnBreak();
            sounds_.addSectionHeading("Yours");
            for (int i = 0; i < saved.size(); ++i)
                sounds_.getRootMenu()->addItem(savedFrom + i, saved[i].getFileNameWithoutExtension(), true, plugin.soundIndex() < 0 && saved[i].getFileNameWithoutExtension() == plugin.soundName());
        }
        sounds_.setSelectedId(0, juce::dontSendNotification);
    }

    void chooseSound(int id) {
        if (id >= savedFrom) { if (juce::isPositiveAndBelow(id - savedFrom, saved.size())) open(saved[id - savedFrom]); }
        else if (id > 0) plugin.loadSound(id - 1);
    }

    void fillLessons() {
        lessons_.clear(juce::dontSendNotification);
        for (int stage = 1; stage < stageCount; ++stage) {
            if (stage == 3 || stage == 5 || stage == 7) lessons_.getRootMenu()->addColumnBreak();
            lessons_.addSectionHeading(String(stage) + "  " + stageName(stage));
            for (int i = firstLesson(stage); i < firstLesson(stage) + lessonCount(stage); ++i)
                lessons_.getRootMenu()->addItem(i + 1, utf(lessons()[static_cast<size_t>(i)].title) + (plugin.solved(i) ? utf("  ✓") : String()), true, i == plugin.lessonIndex());
        }
        lessons_.setSelectedId(0, juce::dontSendNotification);
    }

    void filesMenu() {
        juce::PopupMenu m;
        m.setLookAndFeel(&fittings);
        const auto learning = plugin.learning();
        if (learning) {
            m.addItem(5, "Start this one again");
            m.addSeparator();
            m.addItem(1, utf("Save yours as a preset…"));
            juce::PopupMenu sure;
            sure.addItem(6, "Yes, clear all " + String(plugin.solvedCount()));
            m.addSubMenu("Clear lesson progress", sure, plugin.solvedCount() > 0);
        } else {
            m.addItem(1, utf("Save preset…"));
            m.addItem(2, utf("Open preset…"));
            m.addItem(3, "Show presets in Finder", plugin.presetFolder().isDirectory());
            m.addSeparator();
            m.addItem(4, "Back to the last sound", plugin.canGoBack());
        }
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(files), [safe = SafePointer<Face>(this)](int id) {
            if (safe == nullptr) return;
            switch (id) {
                case 1: safe->choose(true); break;
                case 2: safe->choose(false); break;
                case 3: safe->plugin.presetFolder().revealToUser(); break;
                case 4: safe->plugin.goBack(); break;
                case 5: safe->plugin.startAgain(); safe->say("Back to where this one starts"); break;
                case 6: safe->plugin.clearProgress(); safe->refresh(true); break;
                default: break;
            }
        });
    }

    void choose(bool saving) {
        const auto folder = plugin.presetFolder();
        if (saving && folder.createDirectory().failed()) { say("Couldn't make the preset folder"); return; }
        const auto start = saving ? folder.getChildFile(juce::File::createLegalFileName(plugin.learning() ? plugin.lessonTitle() : plugin.soundName()) + Plugin::presetExtension) : folder;
        chooser = std::make_unique<juce::FileChooser>(saving ? "Save preset" : "Open preset", start, String("*") + Plugin::presetExtension);
        const int flags = juce::FileBrowserComponent::canSelectFiles
                        | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting : juce::FileBrowserComponent::openMode);
        chooser->launchAsync(flags, [safe = SafePointer<Face>(this), saving](const juce::FileChooser& c) {
            auto file = c.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (!saving) { safe->open(file); return; }
            if (!file.hasFileExtension(Plugin::presetExtension)) { // the dialog only warned about the name as typed
                file = file.withFileExtension(Plugin::presetExtension);
                if (file.exists()) { safe->say("There's already a preset called " + file.getFileNameWithoutExtension() + ". Nothing was replaced"); return; }
            }
            const auto result = safe->plugin.savePreset(file);
            safe->say(result.wasOk() ? "Saved " + file.getFileNameWithoutExtension() : result.getErrorMessage());
            safe->refresh(true);
        });
    }
    void open(const juce::File& file) {
        const auto result = plugin.openPreset(file);
        say(result.wasOk() ? "Opened " + file.getFileNameWithoutExtension() : result.getErrorMessage());
        refresh(true);
    }

    // --- Right click ------------------------------------------------------------------
    void controlMenu(int control, juce::Component& from) {
        const auto paddleOne = control == paddleControl;
        const auto i = static_cast<size_t>(control);
        juce::PopupMenu m;
        m.setLookAndFeel(&fittings);
        m.addSectionHeader(paddleOne ? String("Target and Yours") : String(specs[i].name));
        if (!paddleOne) {
            m.addItem(1, "Reset to " + utf(display(i, specs[i].initial).c_str()));
            if (plugin.isStandalone() && !isChoice(i) && dynamic_cast<Grip*>(&from) != nullptr) m.addItem(2, utf("Type a value…"));
            m.addSeparator();
        }
        const auto source = plugin.midiSource(control);
        if (plugin.midiLearning() == control) m.addItem(4, "Stop waiting for MIDI");
        else m.addItem(3, paddleOne ? "Learn a MIDI pad" : source.isEmpty() ? "Learn a MIDI knob" : "Learn a different knob");
        if (source.isNotEmpty()) m.addItem(5, "Forget " + source);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(from).withMinimumWidth(190),
                        [safe = SafePointer<Face>(this), control, i, at = SafePointer<juce::Component>(&from)](int id) {
            if (safe == nullptr) return;
            switch (id) {
                case 1: safe->plugin.edit(i, specs[i].initial); break;
                case 2: if (auto* grip = dynamic_cast<Grip*>(at.getComponent())) grip->type(); break;
                case 3: safe->plugin.midiLearn(control); break;
                case 4: safe->plugin.cancelMidiLearn(); break;
                case 5: safe->plugin.midiForget(control); break;
                default: return;
            }
            safe->refresh(true);
        });
    }

    Plugin& plugin;
    juce::SharedResourcePointer<Materials> materials;
    Still boardStill;
    Fittings fittings;
    Rig rig;
    Tutor tutor;

    juce::TextButton previous, next, files;
    Browser sounds_, lessons_;
    HoldKey holdKey { rig };
    ModeSwitch modeSwitch { rig };
    OutputFader outputFader { rig };
    std::vector<std::unique_ptr<StageDisc>> discs;
    std::vector<std::unique_ptr<ExerciseRow>> rows;
    Scope scope;
    Spectrum spectrum;
    Paddle paddle { rig };
    LessonCard card { rig };
    WayButton onward { "onward", true }, revisit { "revisit", false };
    Keys keys { rig };
    juce::TextButton check, peek, reveal, keep, tutorButton, cancelLearn;
    Selector waveKeys { rig, wave1, waveOptions(wave1), true };
    Dial cutoffDial { rig, cutoff };
    std::vector<std::unique_ptr<Tab>> tabs;
    std::vector<std::unique_ptr<Section>> sections;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Array<juce::File> saved;

    Point pull;
    String hint, foot, message;
    Layout layout = Layout::play;
    int focus = 0, messageFrames = 0, notices = 0, knownStage = 0, knownLesson = -2, knownCourse = 0, pointedStage = 0, armedSeen = -1, drawnTally = -1;
    uint32_t edition = 0;
    float drawnTempo = 120.f;
    bool wasLearning = false, pairedSeen = false, busySeen = false;
};

// ---------------------------------------------------------------------------
class Editor final : public juce::AudioProcessorEditor, public juce::Timer {
public:
    explicit Editor(Plugin& p) : AudioProcessorEditor(p), plugin(p), face(p) {
        setOpaque(true);
        // In the app, clicking the panel brings the keyboard back here for the space bar. In a host the
        // editor never takes it, so Live and LUNA keep their own keys.
        setWantsKeyboardFocus(p.isStandalone());
        setMouseClickGrabsKeyboardFocus(p.isStandalone());
        setLookAndFeel(&face.look());
        addAndMakeVisible(face);
        setResizable(true, true);
        setResizeLimits(930, 600, 2480, 1600);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio(static_cast<double>(Face::width) / Face::height);
        const int opening = p.lastEditorWidth() > 0 ? juce::jlimit(930, 2480, p.lastEditorWidth()) : Face::width;
        setSize(opening, juce::roundToInt(static_cast<double>(opening) * Face::height / Face::width));
        startTimerHz(30);
    }
    ~Editor() override {
        stopTimer();
        plugin.rememberEditorWidth(getWidth());
        letGo();
        setLookAndFeel(nullptr);
    }

    void paint(Graphics& g) override { g.fillAll(ui::face::linen); }
    void resized() override {
        const auto scale = std::min(static_cast<float>(getWidth()) / Face::width, static_cast<float>(getHeight()) / Face::height);
        face.setTransform(juce::AffineTransform::scale(scale).translated((static_cast<float>(getWidth()) - Face::width * scale) * .5f,
                                                                         (static_cast<float>(getHeight()) - Face::height * scale) * .5f));
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (!plugin.isStandalone() || key.getModifiers().isAnyModifierKeyDown()) return false;
        if (key.isKeyCode(juce::KeyPress::spaceKey)) { // held down, the key repeats
            if (!std::exchange(spaceHeld, true)) {
                face.holdButton().release();
                plugin.hold(true);
                face.holdButton().setFromSpace(true);
            }
            return true;
        }
        if (key.isKeyCode(juce::KeyPress::returnKey) && plugin.learning()) { plugin.setListening(!plugin.listening()); return true; }
        return false;
    }
    bool keyStateChanged(bool) override {
        if (spaceHeld && !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey)) { letGo(); return true; }
        return false;
    }
    void focusLost(FocusChangeType) override { letGo(); }

    // One frame. A test without a message loop can call this through juce::Timer.
    void timerCallback() override {
        // The app's window keeps the keyboard when it opens and after a dialog, so ask for it back.
        if (plugin.isStandalone() && isShowing() && !hasKeyboardFocus(true) && !isCurrentlyBlockedByAnotherModalComponent())
            if (const auto* peer = getPeer(); peer != nullptr && peer->isFocused()) grabKeyboardFocus();
        if (spaceHeld && (!juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey) || !hasKeyboardFocus(true))) letGo();
        face.advance();
    }

private:
    void letGo() {
        if (!std::exchange(spaceHeld, false)) return;
        plugin.hold(false);
        face.holdButton().setFromSpace(false);
    }

    Plugin& plugin;
    Face face;
    bool spaceHeld = false;
};

} // namespace
} // namespace ui

juce::AudioProcessorEditor* makeEditor(Plugin& p) { return new ui::Editor(p); }
} // namespace whittle
