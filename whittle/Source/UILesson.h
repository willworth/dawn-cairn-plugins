#pragma once

#include "UIControls.h"

// The lesson pane: where you are in the course, this stage's exercises by name, what to do, what Check
// heard, and the way on. Everything to do with the lesson is in here. Everything outside is the synth.

namespace whittle::ui {

inline constexpr const char* stageNames[] { "Source", "Brightness", "Shape", "Layers", "Motion", "Touch", "Routes and space", "Studio" };
inline String stageName(int stage) { return stageNames[juce::jlimit(1, stageCount, stage) - 1]; }
inline String utf(const char* s) { return String(juce::CharPointer_UTF8(s)); }
inline String titleOf(int lesson) { return utf(lessons()[static_cast<size_t>(lesson)].title); }
inline int solvedIn(const Plugin& p, int stage) {
    int n = 0;
    for (int i = 0; i < lessonCount(stage); ++i) n += p.solved(firstLesson(stage) + i);
    return n;
}

inline void tickMark(Graphics& g, Point c, float r, Colour disk, Colour mark) {
    disc(g, c, r, disk);
    Path tick;
    tick.startNewSubPath(c.x - r * .44f, c.y + r * .04f);
    tick.lineTo(c.x - r * .11f, c.y + r * .37f);
    tick.lineTo(c.x + r * .46f, c.y - r * .35f);
    stroke(g, tick, mark, r * .23f);
}

// ---------------------------------------------------------------------------
// Where a lesson leads. Worked out from the marks alone, so it says nothing about the target.
// ---------------------------------------------------------------------------
struct Ways {
    struct Way { String kicker, name; int lesson = -1; };
    std::optional<Way> onward, revisit;
    bool finished = false; // every exercise matched, so onward leaves the course
    bool fresh = false;    // just matched. The way on is now the thing to press

    explicit Ways(const Plugin& p) {
        if (!p.learning()) return;
        const auto here = p.lessonIndex(), stage = p.lesson().stage;
        const auto score = p.result();
        fresh = score && score->valid && score->match;
        if (p.tutored()) { onward = Way { "Back to the lesson", titleOf(here), here }; return; }
        if (!(p.solved(here) || p.revealed() || fresh)) return; // still working on it. The arrows and the list are always there
        const auto open = [&](int from, int to) { while (from < to && p.solved(from)) ++from; return from < to ? from : -1; };
        const auto total = static_cast<int>(lessons().size());
        const auto ahead = open(here + 1, total), behind = open(0, here);
        if (ahead >= 0) {
            const auto next = lessons()[static_cast<size_t>(ahead)].stage;
            onward = next == stage ? Way { "Next exercise", titleOf(ahead), ahead } : Way { "Next stage", stageName(next), ahead };
        } else if (behind >= 0) onward = Way { String(total - p.solvedCount()) + " still to match", titleOf(behind), behind };
        else if (p.solved(here)) { finished = true; onward = Way { "Finish", "Play your own sounds", -1 }; }
        if (!p.solved(here)) revisit = Way { "Again, by ear", titleOf(here), here };
        else if (ahead >= 0 && lessons()[static_cast<size_t>(ahead)].stage != stage)
            if (const auto gap = open(firstLesson(stage), here); gap >= 0) revisit = Way { "Still to match", titleOf(gap), gap };
    }
};

// A button that says where it goes, by name.
class WayButton final : public juce::Button {
public:
    WayButton(const char* id, bool forwards) : juce::Button({}), ahead(forwards) { describe(*this, id, ahead ? "Onward" : "Revisit", {}); }
    void show(const std::optional<Ways::Way>& way, bool isStrong, const String& help) {
        setVisible(way.has_value());
        if (!way || (way->kicker == kicker && way->name == name && isStrong == strong)) return;
        kicker = way->kicker; name = way->name; strong = isStrong;
        describe(*this, getComponentID(), kicker + ", " + name, help);
        repaint();
    }
    void paintButton(Graphics& g, bool over, bool down) override {
        const auto area = getLocalBounds().toFloat().reduced(2.f).translated(0, down ? .8f : 0.f);
        g.setColour(face::shade.withAlpha(.22f));
        if (!down) g.fillRoundedRectangle(area.translated(0, 1.4f), 4.5f);
        const auto base = strong ? face::coral.brighter(over ? .08f : 0.f) : over ? juce::Colours::white : face::linen;
        g.setGradientFill({ base.brighter(.03f), 0, area.getY(), base.darker(.03f), 0, area.getBottom(), false });
        g.fillRoundedRectangle(area, 4.5f);
        g.setColour(strong ? face::coral.darker(.32f) : over ? face::ruleDeep : face::rule);
        g.drawRoundedRectangle(area.reduced(.5f), 4.5f, 1.f);
        auto text = area.reduced(11.f, 3.f);
        const auto ink = strong ? face::paper : face::ink;
        if (ahead) chevron(g, text.removeFromRight(12.f).getCentre(), 0.f, 4.2f, strong ? ink : over ? face::coral : face::label, 1.7f);
        letter(g, text.removeFromTop(text.getHeight() * .42f).translated(0, 1.f), kicker.toUpperCase(), strongFont(9.8f, .12f), strong ? face::paper : face::label, Justification::centredLeft, .74f);
        letter(g, text.translated(0, -1.f), name, makeFont("Iowan Old Style", "Bold", 15.5f, 0.f), ink, Justification::centredLeft, .74f);
    }
private:
    const bool ahead;
    bool strong = false;
    String kicker, name;
};

// ---------------------------------------------------------------------------
// One exercise of this stage. A ring is open, a tick was matched by ear, a half has had its answer shown.
// ---------------------------------------------------------------------------
class ExerciseRow final : public juce::Button {
public:
    ExerciseRow(Rig& r, int place) : juce::Button({}), rig(r), position(place) {
        describe(*this, "pip" + String(place), "Exercise " + String(place + 1), {});
        onClick = [this] { // pressing the one you're on keeps your attempt. The menu and "Again, by ear" start over
            if (index >= 0 && (index != rig.plugin.lessonIndex() || rig.plugin.tutored())) rig.plugin.openLesson(index);
        };
    }
    void refresh() {
        const auto& p = rig.plugin;
        const auto stage = p.lesson().stage;
        const auto shown = p.learning() && position < lessonCount(stage);
        setVisible(shown);
        if (!shown) return;
        const auto at = firstLesson(stage) + position;
        const auto now = (p.solved(at) ? 1 : 0) | (p.wasRevealed(at) ? 2 : 0) | (p.lessonIndex() == at && !p.tutored() ? 4 : 0);
        if (at == index && now == state) return;
        index = at; state = now;
        name = titleOf(at);
        setToggleState((state & 4) != 0, juce::dontSendNotification);
        setTitle("Exercise " + String(position + 1) + ", " + name + (state & 1 ? ", matched" : state & 2 ? ", answer seen" : "") + (state & 4 ? ", current" : ""));
        getProperties().set(property::help, state & 4 ? name + " is the one you're on. To start it again, use the three dots"
                                          : state & 1 ? name + utf(" · matched by ear. Open it again")
                                          : state & 2 ? name + utf(" · you've seen the answer. Match it by ear for the tick") : "Open " + name);
        repaint();
    }
    void paintButton(Graphics& g, bool over, bool) override {
        const auto area = getLocalBounds().toFloat();
        const auto here = (state & 4) != 0;
        if (here || over) {
            g.setColour(face::bay.withAlpha(here ? 1.f : .6f));
            g.fillRoundedRectangle(area.reduced(0, 1.f), 4.f);
        }
        if (here) { g.setColour(face::coral); g.fillRoundedRectangle(area.reduced(0, 1.f).withWidth(4.f), 2.f); }
        const Point c(area.getX() + 21.f, area.getCentreY());
        if (state & 1) tickMark(g, c, 7.2f, face::teal, face::paper);
        else {
            const auto colour = here || over ? face::coral : face::ruleDeep.darker(.1f);
            if (state & 2) {
                Path half;
                half.addPieSegment(squareAt(c, 12.4f), 0, juce::MathConstants<float>::pi, 0);
                g.setColour(colour);
                g.fillPath(half);
            }
            g.setColour(colour);
            g.drawEllipse(squareAt(c, 12.4f), 1.5f);
        }
        auto text = area.withTrimmedLeft(38.f).withTrimmedRight(10.f);
        if (const auto word = String(state & 1 ? "matched" : state & 2 ? "answer seen" : ""); word.isNotEmpty())
            letter(g, text.removeFromRight(widthOf(noteFont(13.5f), word) + 4.f), word, noteFont(13.5f), state & 1 ? face::teal : face::label, Justification::centredRight);
        letter(g, text, name, here ? makeFont("Iowan Old Style", "Bold", 16.f, 0.f) : romanFont(16.f), face::ink, Justification::centredLeft);
    }
private:
    Rig& rig;
    const int position;
    int index = -1, state = -1;
    String name;
};

// ---------------------------------------------------------------------------
// The words: what to do, then the one thing Check heard.
// ---------------------------------------------------------------------------
class LessonCard final : public juce::Component {
public:
    explicit LessonCard(Rig& r) : rig(r) {
        describe(*this, "lesson", "Lesson", "What to play and what to listen for");
        setInterceptsMouseClicks(false, false);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }
    void refresh() {
        auto& p = rig.plugin;
        const auto score = p.result();
        const auto hidden = p.blind();
        const auto stage = p.lesson().stage, at = p.lessonIndex();
        Words now { prompting, "Exercise " + String(at - firstLesson(stage) + 1) + " of " + String(lessonCount(stage)), {}, p.lessonPrompt() };
        if (p.tutored()) now.kicker = "Set by the tutor";
        if (p.checking()) { now.mood = busy; now.kicker = "Listening to both"; }
        else if (score && hidden) { now.mood = busy; now.kicker = "Checked"; now.lead = "Come back to yours for the answer"; }
        else if (score && !score->valid) { now.mood = missed; now.kicker = "Nothing to compare yet"; now.lead = score->cue.empty() ? "Not enough sound. Open something up and check again" : utf(score->cue.c_str()); }
        else if (score && score->match) {
            now.mood = matched;
            const auto all = p.solvedCount() == static_cast<int>(lessons().size());
            now.kicker = "Matched";
            if (p.tutored()) {}
            else if (!p.solved(at)) now.kicker = "Matched, with the answer showing";
            else if (all) now.kicker = utf("Matched · course complete");
            else if (solvedIn(p, stage) == lessonCount(stage)) now.kicker = utf("Matched · stage complete");
            now.lead = all && !p.tutored() ? "That's all forty, matched by ear" : p.recipeMatch() ? "That's it. Same sound, same recipe" : "Same sound, by a different recipe";
            if (p.afterword().isNotEmpty()) now.body = p.afterword();
        }
        else if (score) { now.mood = missed; now.kicker = "Not yet"; now.lead = utf(score->cue.c_str()); }
        else if (p.revealed() && !hidden) {
            now.mood = revealed;
            now.kicker = "Answer showing";
            now.body = p.afterword().isNotEmpty() ? p.afterword() : now.body;
            now.lead = "Teal marks on the controls show its settings";
        }
        if (now == words) return;
        const auto fresh = now.mood != words.mood || now.lead != words.lead;
        words = now;
        const auto spoken = words.kicker + ". " + (words.lead.isEmpty() ? String() : words.lead + ". ");
        setDescription(spoken + words.body);
        if (fresh && isShowing() && words.mood != prompting && words.mood != busy)
            juce::AccessibilityHandler::postAnnouncement(words.mood == revealed ? spoken + words.body : spoken, juce::AccessibilityHandler::AnnouncementPriority::medium);
        repaint();
    }
    void paint(Graphics& g) override {
        auto area = getLocalBounds().toFloat();
        const auto accent = words.mood == matched || words.mood == revealed ? face::teal : words.mood == missed ? face::coral : face::label;
        auto top = area.removeFromTop(20.f);
        if (words.mood == matched) { tickMark(g, { top.getX() + 9.f, top.getCentreY() }, 8.6f, accent, face::paper); top.removeFromLeft(24.f); }
        else if (words.mood == missed || words.mood == busy) { // the same ear that stands behind the dark glass
            const Point c(top.getX() + 3.f, top.getCentreY());
            disc(g, c, 2.2f, accent);
            Path waves;
            for (int i = 1; i <= 2; ++i) { const auto r = 1.6f + 4.2f * static_cast<float>(i); waves.addCentredArc(c.x, c.y, r, r, 0, .75f, 2.39f, true); }
            stroke(g, waves, accent.withAlpha(words.mood == busy ? .6f : 1.f), 1.7f);
            top.removeFromLeft(20.f);
        }
        letter(g, top, words.kicker.toUpperCase(), strongFont(10.8f, .13f), accent, Justification::centredLeft, .76f);
        area.removeFromTop(5.f);

        // What was heard comes first and large, what was asked stays underneath. All of it always fits.
        struct Block { String text; juce::Font font; Colour colour; bool barred; };
        std::vector<Block> blocks;
        const auto quiet = words.mood == missed || words.mood == busy;
        if (words.mood == prompting) blocks.push_back({ words.body, romanFont(17.f), face::ink, false });
        else if (words.mood == revealed) {
            blocks.push_back({ words.body, romanFont(15.f), face::ink, false });
            blocks.push_back({ words.lead, noteFont(14.f), face::teal, false });
        } else {
            if (words.lead.isNotEmpty()) blocks.push_back({ words.lead, noteFont(17.f), face::ink, words.mood == missed });
            blocks.push_back({ words.body, quiet && words.lead.isNotEmpty() ? bodyFont(13.f) : quiet ? romanFont(17.f) : romanFont(15.f), quiet && words.lead.isNotEmpty() ? face::label : face::ink, false });
        }
        constexpr float gap = 9.f, inset = 12.f;
        auto shrink = 1.f;
        const auto styled = [&](const Block& b) {
            juce::AttributedString a;
            a.append(b.text, b.font.withPointHeight(b.font.getHeightInPoints() * shrink), b.colour);
            a.setLineSpacing(1.5f);
            return a;
        };
        const auto heightOf = [&](const Block& b) { juce::TextLayout l; l.createLayout(styled(b), area.getWidth() - (b.barred ? inset : 0.f)); return l.getHeight(); };
        for (int i = 0; i < 10; ++i) {
            auto total = gap * static_cast<float>(blocks.size() - 1);
            for (const auto& b : blocks) total += heightOf(b);
            if (total <= area.getHeight()) break;
            shrink *= .97f;
        }
        for (const auto& b : blocks) {
            auto row = area.removeFromTop(heightOf(b) + 1.f);
            if (b.barred) { g.setColour(face::coral); g.fillRoundedRectangle(row.withWidth(3.f).reduced(0, 1.f), 1.5f); row.removeFromLeft(inset); }
            styled(b).draw(g, row);
            area.removeFromTop(gap);
        }
    }
private:
    enum Mood { prompting, missed, matched, revealed, busy };
    struct Words {
        Mood mood = prompting;
        String kicker, lead, body;
        bool operator==(const Words&) const = default;
    };
    Rig& rig;
    Words words;
};

// ---------------------------------------------------------------------------
// The stages. In Play they are plates on the song. In Learn 1 to 7 are the course, all of it open, and 8 is
// a switch on the synth that opens every control for the exercise you're on.
// ---------------------------------------------------------------------------
class StageDisc final : public juce::Button {
public:
    StageDisc(Rig& r, int n) : juce::Button({}), rig(r), number(n) {
        describe(*this, "stage" + String(n), {}, {});
        onClick = [this] {
            auto& p = rig.plugin;
            p.setStage(isSwitch() && p.stage() == number ? p.lesson().stage : number);
        };
    }
    void refresh() {
        const auto& p = rig.plugin;
        State now { p.learning(), p.stage(), p.learning() ? p.lesson().stage : 0, 0 };
        if (now.learning && number < stageCount) now.solved = solvedIn(p, number);
        if (now == state && drawn) return;
        state = now; drawn = true;
        const auto name = stageName(number);
        String title = "Stage " + String(number) + ", " + name, help;
        if (!state.learning) help = "Stage " + String(number) + utf(" · ") + name + ". Higher lifts plates, lower puts them back. Nothing you've set is lost";
        else if (isSwitch()) {
            title = "Studio, all controls";
            help = state.stage == number ? "Studio is open. Press to go back to the controls this stage uses" : String("Opens every control for the exercise you're on. The exercise stays the same");
        } else {
            help = "Stage " + String(number) + utf(" · ") + name + ". " + (finished() ? "All " + String(state.solved) + " matched" : String(state.solved) + " of " + String(lessonCount(number)) + " matched");
            if (finished()) title += ", all matched";
        }
        describe(*this, getComponentID(), title, help);
        setToggleState(here(), juce::dontSendNotification);
        repaint();
    }
    void paintButton(Graphics& g, bool over, bool down) override {
        if (isSwitch()) { paintSwitch(g, over, down); return; }
        const auto c = getLocalBounds().toFloat().getCentre().translated(0, down ? .8f : 0.f);
        constexpr float r = 11.f;
        const auto current = here(), open = state.learning || number < state.stage;
        disc(g, c.translated(0, 1.4f), r, face::shade.withAlpha(.25f));
        if (current) { glow(g, c, 18.f, face::coral.withAlpha(.25f)); disc(g, c, r, face::coral); }
        else if (state.learning) disc(g, c, r, over ? juce::Colours::white : face::linen); // nothing is locked
        else if (open) disc(g, c, r, over ? face::slate.brighter(.2f) : face::slate);
        else {
            g.setGradientFill({ pewter::light.brighter(over ? .1f : 0.f), c.x, c.y - r, pewter::base, c.x, c.y + r, false });
            g.fillEllipse(squareAt(c, r * 2.f));
        }
        g.setColour(current ? face::coral.darker(.35f) : state.learning ? (over ? face::coral : face::ruleDeep) : open ? face::ink : pewter::dark.darker(.3f));
        g.drawEllipse(squareAt(c, r * 2.f - .8f), state.learning ? 1.2f : .9f);
        letter(g, squareAt(c, r * 2.f), String(number), strongFont(11.8f, 0), current ? face::paper : state.learning ? face::ink : open ? face::paper : pewter::stamp);
        if (state.learning && finished()) { disc(g, c.translated(9.5f, -9.f), 7.2f, face::paper); tickMark(g, c.translated(9.5f, -9.f), 6.f, face::teal, face::paper); }
    }
private:
    struct State { bool learning = false; int stage = 0, lesson = 0, solved = 0; bool operator==(const State&) const = default; };
    bool isSwitch() const { return rig.plugin.learning() && number == stageCount; }
    bool here() const { return state.learning && number < stageCount ? number == state.lesson : number == state.stage; }
    bool finished() const { return number < stageCount && state.solved == lessonCount(number); }
    void paintSwitch(Graphics& g, bool over, bool down) {
        const auto on = getToggleState();
        const auto area = getLocalBounds().toFloat().reduced(2.f);
        if (!down && !on) { g.setColour(face::shade.withAlpha(.22f)); g.fillRoundedRectangle(area.translated(0, 1.4f), 4.5f); }
        const auto base = on ? face::bay : over ? face::linen.brighter(.04f) : face::paper;
        g.setColour(down ? base.darker(.1f) : base);
        g.fillRoundedRectangle(area, 4.5f);
        g.setColour(on ? face::teal : over ? face::ruleDeep : face::rule);
        g.drawRoundedRectangle(area.reduced(.5f), 4.5f, on ? 1.5f : 1.f);
        const auto big = strongFont(11.f, .12f), small = noteFont(14.f);
        const String word("STUDIO"), rest("all controls");
        const auto w = 14.f + widthOf(big, word) + 7.f + widthOf(small, rest);
        auto x = area.getCentreX() - w * .5f;
        disc(g, { x + 3.4f, area.getCentreY() }, 3.4f, on ? face::teal : face::putty);
        g.setColour(on ? face::teal.darker(.4f) : face::ruleDeep);
        g.drawEllipse(squareAt({ x + 3.4f, area.getCentreY() }, 6.8f), .9f);
        x += 14.f;
        letter(g, area.withX(x).withWidth(90.f), word, big, face::ink, Justification::centredLeft);
        letter(g, area.withX(x + widthOf(big, word) + 7.f).withWidth(110.f).translated(0, -.5f), rest, small, face::label, Justification::centredLeft);
    }
    Rig& rig;
    const int number;
    State state;
    bool drawn = false;
};

} // namespace whittle::ui
