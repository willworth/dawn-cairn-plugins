#include "Plugin.h"
#include "GlassKit.h"

namespace pressglass {
using namespace dawn::ui;
namespace {
using View = Pressglass::View;
using Settings = Pressglass::Settings;
using glass::words;
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;

const Theme slate {Colour(0xffc4532f), Colour(0xff1c2a30), Colour(0xff2b3d44), Colour(0xffc9d6d2), Colour(0xffedb760),
                   "a compressor you can see through",
                   "Pull Threshold down until the curtain moves. Switch Listen to Delta to hear only what was shaved."};

constexpr std::array<glass::Lesson, Plugin::lessonCount> lessons {{
    {"Hear what is shaved", "Loop a sung line or a strummed acoustic.",
     {"Watch the curtain drop each time the gold line climbs past Threshold.",
      "Set Listen to Delta. This is only what was taken away.",
      "Raise Threshold until Delta falls silent, then bring it slowly down.",
      "Go back to Output and find those same moments by ear."},
     "In Delta, just the loud notes. If you can follow every word, it is working too hard."},
    {"Louder is not better", "Loop a voice or guitar you know well.",
     {"Leave Match on for a few seconds, until the two loudness figures agree.",
      "Switch Match off. The sound jumps up. Notice which one you prefer.",
      "Close your eyes and click it on and off until you lose count.",
      "Leave it on, set Listen to Dry, and compare again at equal loudness."},
     "Off feels closer and fuller. Most of that is volume, and it goes when Match is on."},
    {"Keep the pick", "Loop a picked or strummed acoustic.",
     {"Attack is very fast here. Hear how flat the front of each note is.",
      "Turn Attack up to about 30 ms. The curtain now drops after the pick.",
      "Set Listen to Delta and move Attack. Hear the click come and go.",
      "On Output, stop where the pick is clear and the body still holds."},
     "The click of the pick standing just in front of an even, steady note."},
    {"Pin a voice, no pumping", "Loop a sung line with loud and quiet words.",
     {"Listen between the words. Breath and room rush up: that is pumping.",
      "Turn Release up to about 200 ms, so the level comes back gently.",
      "Bring Ratio down to about 4, so loud words are held less stiffly.",
      "Raise Threshold until only the loud words move the curtain."},
     "Every word at the same distance, and breaths that stay where they were sung."},
    {"How much is enough", "Loop a lead vocal or one guitar part.",
     {"Threshold starts high. The curtain hardly moves.",
      "Drag the line down until loud notes pull the curtain down 3 to 6 dB.",
      "Keep going to 12 dB. Listen for the life going out of it.",
      "Come back up. Stop when Dry sounds uneven and Output does not."},
     "Around 3 to 6 dB the part sits still. By 12, loud notes no longer feel loud."},
    {"Make it breathe, then fix it", "Loop drums, or a guitar part with gaps.",
     {"Listen to the gaps. The sound swells up after every hit.",
      "Watch the curtain snap back up. That is the swell you hear.",
      "Turn Release up until the curtain only just clears before the next hit.",
      "Go on past 1 second. Now it never lets go between hits."},
     "Too short gasps. Too long sits on everything. In between, it moves with the part."},
    {"Four machines, one voice", "Loop a sung line.",
     {"Leave the knobs alone. Click through the four Types, a phrase on each.",
      "Compare asked with gives. Opto cannot move as fast as you asked.",
      "Set Listen to Delta and go through all four again.",
      "Return to Output and pick the one that suits this singer."},
     "FET catches the consonants. Opto lets them past and leans on the vowels."},
    {"Stop the kick ducking it all", "Loop a drum bus with a deep kick.",
     {"Follow the cymbals. They dip each time the kick lands.",
      "Turn Low cut up to about 150 Hz. The detector now ignores deep bass.",
      "Watch the gold line. The kick no longer throws it so far up.",
      "Set Listen to Delta: less of the cymbals goes with each kick."},
     "The kick as deep as before, and cymbals that hold steady across it."},
    {"Corner or curve", "Loop a voice or bass that wanders in level.",
     {"Knee is at 0, a corner. A note is either left alone or held.",
      "Listen for the moment a rising note gets caught.",
      "Turn Knee up to about 18 dB and watch the corner become a curve.",
      "Go back and forth between the two on the same phrase."},
     "With a corner, a small grab. With a curve, no clear moment when it starts."},
    {"Smash and tuck", "Loop a drum bus or a strummed acoustic.",
     {"Listen to it crushed. The ring and the room come right up.",
      "Turn Mix to 0%. Now you hear only the untouched sound.",
      "Bring Mix up slowly until the quiet parts fill in, near 30%.",
      "Switch between Dry and Output. The hits should still land."},
     "The front of the dry sound, with a thicker tail filling in behind it."}
}};

// Type, Threshold, Ratio, Attack, Release, Knee, Low cut, Make-up, Mix, Listen, Match.
constexpr size_t lessonControls = Pressglass::learn;
using P = Pressglass;
constexpr std::array<std::array<float, lessonControls>, Plugin::lessonCount> starts {{
    {P::vca, -26, 4, 5, 120, 6, 20, 0, 1, P::output, 1},
    {P::vca, -24, 4, 10, 150, 6, 20, 10, 1, P::output, 1},
    {P::vca, -28, 5, .3f, 150, 3, 60, 0, 1, P::output, 1},
    {P::fet, -30, 12, .5f, 35, 0, 100, 0, 1, P::output, 1},
    {P::vca, -6, 4, 8, 200, 6, 60, 0, 1, P::output, 1},
    {P::vca, -36, 12, 1, 30, 0, 20, 0, 1, P::output, 1},
    {P::opto, -26, 5, 1, 100, 6, 80, 0, 1, P::output, 1},
    {P::vca, -30, 6, 3, 180, 3, 20, 0, 1, P::output, 1},
    {P::vca, -22, 8, 3, 150, 0, 20, 0, 1, P::output, 1},
    {P::fet, -38, 20, .1f, 60, 0, 60, 0, 1, P::output, 1}
}};

String number(float x, int places = 1) { return words(x < -.049f ? "−" : "") + String(std::abs(x), places); }
String signedDb(float x) { return (x > .049f ? "+" : "") + number(x) + " dB"; }
float level(float low, float high) { return db(std::max(std::abs(low), std::abs(high))); }

const Colour sent = mint, removed = coral;
Colour glassColour() { return slate.recess.darker(.42f); }

// The X-ray. Everything here shares one decibel scale: a bite of 6 dB is a curtain
// 6 dB deep, and the detector crosses the threshold line exactly where the law says so.
class Scope final : public juce::Component {
public:
    Scope(Plugin& p, std::function<void(float)> dragThreshold, std::function<void(bool)> hold)
        : fx(p), onDrag(std::move(dragThreshold)), onHold(std::move(hold)) {
        setTitle("X-ray");
        setComponentID("scope");
        setDescription("Scrolling picture of level in, level out and gain reduction. Press to freeze it.");
        getProperties().set("help", "Click to freeze the picture and study one hit. Drag the pale line to set Threshold.");
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
    }
    ~Scope() override { if (dragging && onHold) onHold(false); }

    // Between the thirty full repaints a second, only the moving part is drawn again.
    void animate() {
        if (!history.follow(fx.engine.view.trace)) return;
        moved = true;
        repaint(solid().reduced(1) - getPosition());
    }
    void refresh(const Settings& next) {
        if (std::exchange(moved, false)) repaint();
        if (next == now) return;
        now = next;
        character = Pressglass::character(now);
        repaint();
    }
    // Always painted solid, clear of the rounded corners.
    Rect solid() const { return getBounds().withTrimmedTop(juce::roundToInt(headingHeight)).reduced(6, 1); }
    bool frozen() const noexcept { return history.frozen(); }
    void freeze(bool on) { history.freeze(on); cursor = -1; repaint(); }
    float thresholdY() const { return axis().y(now[Pressglass::threshold]); }
    // The level the law's dot stands on: the hit under the cursor when frozen, otherwise the last 60 ms.
    float inputLevel() const {
        const int from = frozen() ? std::max(0, cursor) : 0, to = std::min(history.size(), from + (frozen() ? 2 : 12));
        float most = -72.f;
        for (int i = from; i < to; ++i) most = std::max(most, inAt(i));
        return most;
    }

    void mouseMove(const juce::MouseEvent& e) override {
        setMouseCursor(onLine(e) ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        if (!frozen()) return;
        const auto area = plot();
        const int age = juce::roundToInt(area.getRight() - e.position.x);
        cursor = area.contains(e.position) && age < history.size() ? std::max(0, age) : -1;
        repaint();
    }
    void mouseExit(const juce::MouseEvent&) override { if (cursor >= 0) { cursor = -1; repaint(); } }
    void mouseDown(const juce::MouseEvent& e) override {
        dragging = onLine(e);
        if (dragging) onHold(true);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) onDrag(axis().level(e.position.y)); }
    void mouseUp(const juce::MouseEvent& e) override {
        if (dragging) onHold(false);
        else if (!e.mouseWasDraggedSinceMouseDown()) freeze(!frozen());
        dragging = false;
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (onLine(e)) fx.set(Pressglass::threshold, Pressglass::presets[0].values[Pressglass::threshold], true);
    }

    void paint(Graphics& g) override {
        const bool learning = now[Pressglass::learn] > .5f;
        const auto listen = static_cast<Pressglass::Listen>(juce::roundToInt(now[Pressglass::listen]));
        const auto area = plot(), pane = screen();
        const auto scale = axis();
        // Whatever reaches the speakers is the thing that is lit.
        const float inLight = listen == Pressglass::dry ? .78f : .3f;
        const float outLight = listen == Pressglass::output ? .8f : .17f;
        const float curtainLight = listen == Pressglass::output ? 1.f : .5f;
        if (g.clipRegionIntersects({0, 0, getWidth(), juce::roundToInt(headingHeight)})) heading(g, listen, learning);

        g.setColour(glassColour());
        g.fillRoundedRectangle(pane, 5.f);
        for (int mark = -12; mark > -60; mark -= 12)
            line(g, {area.getX(), scale.y(float(mark))}, {area.getRight(), scale.y(float(mark))}, slate.light.withAlpha(.08f));
        const float at = thresholdY();
        const int columns = std::min(history.size(), static_cast<int>(area.getWidth() - margin));
        if (learning && character.kneeDb > .5f) {
            const auto top = scale.y(now[Pressglass::threshold] + character.kneeDb * .5f);
            const auto bottom = scale.y(now[Pressglass::threshold] - character.kneeDb * .5f);
            for (const auto edge : {top, bottom}) {
                g.setGradientFill({ivory.withAlpha(.13f), 0, at, ivory.withAlpha(0.f), 0, edge, false});
                g.fillRect(Box::leftTopRightBottom(area.getX() + margin, std::min(at, edge), area.getRight(), std::max(at, edge)));
            }
        }
        if (columns > 1) {
            const auto in = [&](int i) { return scale.y(inAt(i)); };
            const auto out = [&](int i) { return scale.y(outAt(i)); };
            g.setColour(slate.light.withAlpha(inLight));
            fill(g, columns, scale.bottom, in);
            g.setColour(sent.withAlpha(outLight));
            fill(g, columns, scale.bottom, out);
            // Both are brightest where the level is and sink into the glass towards the floor.
            // One veil over the pair costs less than a gradient inside each shape.
            g.setGradientFill({glassColour().withAlpha(0.f), 0, scale.y(-9.f), glassColour().withAlpha(.76f), 0, scale.bottom, false});
            g.fillRect(area.withTrimmedLeft(margin).withTop(scale.y(-9.f)));
            edge(g, columns, ivory.withAlpha(listen == Pressglass::dry ? .95f : .5f), 1.f, in);
            curtain(g, columns, scale, curtainLight);
            if (learning)
                edge(g, columns, gold.withAlpha(listen == Pressglass::output ? 1.f : .6f), 1.6f,
                     [&](int i) { return scale.y(history.back(i)[View::detector]); });
        }
        if (laneShown()) shavings(g, columns, listen == Pressglass::delta);
        // The oldest sound fades out under the scale.
        g.setGradientFill({glassColour(), area.getX() + margin, 0,
                           glassColour().withAlpha(0.f), area.getX() + 62.f, 0, false});
        g.fillRect(area.withWidth(62.f).withTrimmedLeft(margin - 1.f));
        for (int mark = -12; mark > -60; mark -= 12)
            if (std::abs(scale.y(float(mark)) - at) > 9.f)
                text(g, {area.getX() + 7, scale.y(float(mark)) - 8, 34, 16}, number(float(mark), 0), type(10.f), slate.light.withAlpha(.7f), left);
        ruler(g, scale);
        thresholdLine(g, at, area);
        if (columns < 2) text(g, area.withSizeKeepingCentre(320, 24), "Play something through it", italic(16.f), slate.light.withAlpha(.7f));
        if (frozen()) study(g, area);
        g.setColour(slate.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f), 5.f, 1.f);
    }

private:
    // Nothing moving reaches the rounded corners, which spares every frame a clip to them.
    static constexpr float margin = 14.f;
    static constexpr float headingHeight = 23.f, gutter = 27.f, laneHeight = 42.f, laneGap = 17.f;
    Box screen() const { return getLocalBounds().toFloat().withTrimmedTop(headingHeight); }
    // A plain working compressor only shows the shavings while they are what you hear.
    bool laneShown() const {
        return now[Pressglass::learn] > .5f || juce::roundToInt(now[Pressglass::listen]) == Pressglass::delta;
    }
    Box plot() const {
        return screen().withTrimmedRight(gutter).withTrimmedBottom(laneShown() ? laneHeight + laneGap : 0.f);
    }
    glass::Axis axis() const { const auto area = plot(); return {area.getY(), area.getBottom(), 0.f, -60.f}; }
    bool onLine(const juce::MouseEvent& e) const {
        return e.position.y > headingHeight - 4.f && std::abs(e.position.y - thresholdY()) < 7.f;
    }
    // Two columns make ten milliseconds, enough to hold a whole half-cycle of a low note.
    float pairAt(int age, size_t low, size_t high) const {
        const auto& a = history.back(age);
        const auto& b = history.back(std::min(age + 1, history.size() - 1));
        return std::max(level(a[low], a[high]), level(b[low], b[high]));
    }
    float inAt(int age) const { return pairAt(age, View::inLow, View::inHigh); }
    // The body is the level straight after the gain cell, before Make-up or Match, so the gap
    // between it and the input is exactly as deep as the curtain and both sit on the threshold's scale.
    float outAt(int age) const { return inAt(age) + std::min(0.f, history.back(age)[View::reduction]); }
    float x(int age) const { return plot().getRight() - static_cast<float>(age); }

    template <class Y> void trace(Path& path, int columns, Y y) const {
        const auto from = plot().getRight();
        path.preallocateSpace(columns * 3 + 12);
        for (int i = 0; i < columns; ++i) {
            const Point p {from - static_cast<float>(i), y(i)};
            if (i == 0) path.startNewSubPath(p);
            else path.lineTo(p);
        }
    }
    // A line one column at a time: each covers the climb from its neighbour. A true stroke of
    // seven hundred jagged points costs several times as much and looks no different.
    template <class Y> void edge(Graphics& g, int columns, Colour colour, float weight, Y y) const {
        Path shape;
        const auto near = [&](int i) { return y(std::max(0, i - 1)); };
        trace(shape, columns, [&](int i) { return std::min(y(i), near(i)) - weight * .5f; });
        for (int i = columns; --i >= 0;) shape.lineTo(x(i), std::max(y(i), near(i)) + weight * .5f);
        shape.closeSubPath();
        g.setColour(colour);
        g.fillPath(shape);
    }
    template <class Y> void fill(Graphics& g, int columns, float base, Y y) const {
        Path shape;
        trace(shape, columns, y);
        shape.lineTo(x(columns - 1), base);
        shape.lineTo(x(0), base);
        shape.closeSubPath();
        g.fillPath(shape);
    }
    void curtain(Graphics& g, int columns, const glass::Axis& scale, float light) const {
        const auto depth = [&](int i) { return scale.y(history.back(i)[View::reduction]); };
        g.setColour(slate.accent.withAlpha(.72f * light));
        fill(g, columns, scale.top, depth);
        edge(g, columns, removed.withAlpha(light), 1.5f, depth);
    }
    void ruler(Graphics& g, const glass::Axis& scale) const {
        const float from = plot().getRight() + 1.f;
        g.setColour(glassColour());
        g.fillRect(Box(from, scale.top + 5.f, gutter - 1.f, scale.bottom - scale.top - 10.f));
        for (const int bite : {3, 6, 12, 20}) {
            const auto y = scale.y(static_cast<float>(-bite));
            if (std::abs(y - thresholdY()) < 8.f) continue;
            line(g, {from, y}, {from + 5.f, y}, removed);
            text(g, {from + 8.f, y - 7.f, 18.f, 14.f}, String(bite), type(9.6f, 0, true), removed, left);
        }
    }
    void thresholdLine(Graphics& g, float y, Box area) const {
        line(g, {area.getX(), y}, {area.getRight() + 4.f, y}, ivory.withAlpha(.9f), dragging ? 2.f : 1.3f);
        Path grip;
        grip.addTriangle(area.getRight() + 3.f, y, area.getRight() + 13.f, y - 5.5f, area.getRight() + 13.f, y + 5.5f);
        g.setColour(ivory);
        g.fillPath(grip);
        const bool under = y < area.getY() + 24.f;
        const Box label {area.getX() + 46.f, under ? y + 3.f : y - 18.f, 142.f, 15.f};
        g.setColour(glassColour().withAlpha(.72f));
        g.fillRoundedRectangle(label, 3.f);
        small(g, label.withTrimmedLeft(6.f), "Threshold", ivory, left, 9.2f);
        text(g, label.withTrimmedRight(6.f), signedDb(now[Pressglass::threshold]), type(10.8f, 0, true), ivory, right);
    }
    void shavings(Graphics& g, int columns, bool heard) const {
        const auto pane = screen();
        const Box lane {pane.getX(), pane.getBottom() - laneHeight, pane.getWidth() - gutter, laneHeight};
        const Box strip {pane.getX(), lane.getY() - laneGap, pane.getWidth(), laneGap};
        g.setColour(slate.recess.interpolatedWith(slate.accent, heard ? .24f : .04f));
        Path floor;
        floor.addRoundedRectangle(pane.getX(), strip.getY(), pane.getWidth(), pane.getBottom() - strip.getY(), 5.f, 5.f,
                                  false, false, true, true);
        g.fillPath(floor);
        line(g, strip.getTopLeft(), strip.getTopRight(), heard ? removed : slate.light.withAlpha(.18f));
        const float mid = lane.getCentreY(), reach = laneHeight * .5f - 3.f;
        // A square-root height, so shavings 30 dB down are still something to look at.
        const auto height = [&](float v) { return mid - reach * std::copysign(std::sqrt(std::min(1.f, 2.5f * std::abs(v))), v); };
        line(g, {lane.getX(), mid}, {lane.getRight(), mid}, removed.withAlpha(.35f));
        if (columns > 1) {
            Path wave;
            trace(wave, columns, [&](int i) { return height(history.back(i)[View::shavedHigh]) - .4f; });
            for (int i = columns; --i >= 0;) wave.lineTo(x(i), height(history.back(i)[View::shavedLow]) + .4f);
            wave.closeSubPath();
            g.setColour(heard ? removed.brighter(.25f) : slate.accent.withAlpha(.85f));
            g.fillPath(wave);
        }
        small(g, strip.withTrimmedLeft(8), heard ? "Shaved: this is what you hear" : "Shaved", heard ? ivory : slate.light, left, 9.2f);
    }
    void heading(Graphics& g, Pressglass::Listen listen, bool learning) const {
        float at = 1.f;
        const auto key = [&](const String& name, Colour colour, bool thin) {
            const Box chip = Box(at, 0, 9, thin ? 2.f : 9.f).withCentre({at + 4.5f, 9.f});
            g.setColour(colour);
            g.fillRoundedRectangle(chip, 1.5f);
            const auto wide = juce::GlyphArrangement::getStringWidth(type(9.6f, .126f, true), name.toUpperCase()) + 4.f;
            small(g, {at + 14.f, 0, wide, 18}, name, slate.light, left, 9.6f);
            at += wide + 26.f;
        };
        key("In", slate.light.withAlpha(.55f), false);
        key("After", sent, false);
        if (learning) key("Detector", gold, true);
        key("Turned down", slate.accent, false);
        // The deepest bite of the last half second: a number that can be read while it moves.
        float deepest = 0.f;
        for (int i = 0; i < std::min(history.size(), 100); ++i) deepest = std::min(deepest, history.back(i)[View::reduction]);
        text(g, {at - 11.f, 0, 60, 18}, String(std::abs(deepest), 1) + " dB", type(12.f, 0, true), removed.brighter(.2f), left);

        constexpr std::array<const char*, 3> heard {"Hearing output", "Hearing dry", "Hearing delta"};
        const std::array<Colour, 3> lamps {sent, slate.light, removed};
        const auto which = static_cast<size_t>(listen);
        const auto edge = static_cast<float>(getWidth());
        small(g, {edge - 184.f, 0, 162.f, 18}, heard[which], listen == Pressglass::output ? slate.light : ivory, right, 9.6f);
        glow(g, {edge - 10.f, 9.f}, 9.f, lamps[which].withAlpha(.5f));
        disc(g, {edge - 10.f, 9.f}, 3.6f, lamps[which]);
    }
    void study(Graphics& g, Box area) const {
        const auto plate = [&](Box box) {
            g.setColour(slate.recess.darker(.6f).withAlpha(.92f));
            g.fillRoundedRectangle(box, 4.f);
            g.setColour(gold.withAlpha(.55f));
            g.drawRoundedRectangle(box, 4.f, .8f);
        };
        const Box tag {area.getRight() - 164.f, area.getBottom() - 27.f, 156.f, 19.f};
        plate(tag);
        small(g, tag, "Frozen: click to run", gold, Justification::centred, 9.2f);
        if (cursor < 0 || cursor >= history.size()) return;
        const auto at = x(cursor);
        line(g, {at, area.getY()}, {at, screen().getBottom()}, ivory.withAlpha(.7f));
        const Box card {at > area.getCentreX() ? at - 116.f : at + 8.f, area.getCentreY() - 28.f, 108.f, 57.f};
        plate(card);
        const std::array<std::pair<const char*, String>, 3> facts {{
            {"In", number(inAt(cursor)) + " dB"}, {"After", number(outAt(cursor)) + " dB"},
            {"Down", String(std::abs(history.back(cursor)[View::reduction]), 1) + " dB"}}};
        const std::array<Colour, 3> inks {slate.light, sent, removed.brighter(.2f)};
        for (size_t i = 0; i < facts.size(); ++i) {
            const auto row = card.reduced(8, 3).withHeight(17).translated(0, 17.f * static_cast<float>(i));
            small(g, row, facts[i].first, inks[i], left, 9.2f);
            text(g, row, facts[i].second, type(11.5f, 0, true), ivory, right);
        }
    }

    Plugin& fx;
    std::function<void(float)> onDrag;
    std::function<void(bool)> onHold;
    glass::History<View::lanes> history;
    Settings now {};
    Pressglass::Character character;
    int cursor = -1;
    bool dragging = false, moved = false;
};

// The rule the gain cell follows, and how closely this type obeys the knobs.
class Law final : public juce::Component {
public:
    Law() {
        setTitle("The law");
        setComponentID("law");
        getProperties().set("help", "Level in runs across, level out runs up. Asked is the knob; gives is what this type really does.");
        setInterceptsMouseClicks(true, false);
    }
    void refresh(const Settings& next, float input) {
        const bool same = next == now;
        if (same && std::abs(input - dot) < .15f) return;
        if (!same) {
            now = next;
            character = Pressglass::character(now);
            for (size_t i = 0; i < curve.size(); ++i)
                curve[i] = Pressglass::curve(now, lowest + static_cast<float>(i) * -lowest / static_cast<float>(curve.size() - 1));
        }
        // Up at once, down slowly, so the dot can be followed by eye.
        dot = std::max(input, dot - 1.5f);
        repaint();
    }
    void paint(Graphics& g) override {
        const bool narrow = getWidth() < 140;
        const auto wide = static_cast<float>(getWidth());
        small(g, {0, 0, wide, 18}, "The law", slate.light, left, 9.6f);
        const Box square = Box(0, 23, wide, wide).reduced(.5f);
        graph(g, square, narrow);
        const auto below = getLocalBounds().toFloat().withTrimmedTop(square.getBottom() + (narrow ? 5.f : 9.f));
        if (narrow) column(g, below);
        else table(g, below);
    }

private:
    static constexpr float lowest = -60.f;
    struct Fact { String name, asked, gives; bool differs; };
    std::vector<Fact> facts() const {
        const auto ms = [](float v) { return dawn::display(Pressglass::controls[Pressglass::attack], v); };
        const auto far = [](float a, float b) { return std::abs(a - b) > .12f * std::max(std::abs(a), .5f); };
        const auto ratio = [](float r) { return String(r, r < 9.95f ? 1 : 0) + ":1"; };
        const auto& c = character;
        std::vector<Fact> all {
            {"Attack", ms(now[Pressglass::attack]), ms(c.attackMs), far(now[Pressglass::attack], c.attackMs)},
            {"Release", ms(now[Pressglass::release]), ms(c.releaseMs), far(now[Pressglass::release], c.releaseMs)}};
        if (c.tailMs > 0) all.push_back({"then slowly", {}, ms(c.tailMs), true});
        all.push_back({"Ratio", ratio(now[Pressglass::ratio]), ratio(c.ratio), far(now[Pressglass::ratio], c.ratio)});
        all.push_back({"Knee", String(juce::roundToInt(now[Pressglass::knee])) + " dB", String(juce::roundToInt(c.kneeDb)) + " dB",
                       std::abs(now[Pressglass::knee] - c.kneeDb) > .5f});
        return all;
    }
    void graph(Graphics& g, Box a, bool narrow) const {
        g.setColour(glassColour());
        g.fillRoundedRectangle(a, 4.f);
        const auto place = [&](float in, float out) {
            return Point {a.getX() + a.getWidth() * dawn::unit(1.f - in / lowest), a.getBottom() - a.getHeight() * dawn::unit(1.f - out / lowest)};
        };
        {
            Graphics::ScopedSaveState save(g);
            Path window;
            window.addRoundedRectangle(a, 4.f);
            g.reduceClipRegion(window);
            const float at = now[Pressglass::threshold], half = character.kneeDb * .5f;
            g.setColour(ivory.withAlpha(.08f));
            g.fillRect(Box::leftTopRightBottom(place(at - half, 0).x, a.getY(), place(at + half, 0).x, a.getBottom()));
            line(g, place(at, 0), place(at, lowest), ivory.withAlpha(.55f));
            Path law, bite;
            for (size_t i = 0; i < curve.size(); ++i) {
                const auto in = lowest + static_cast<float>(i) * -lowest / static_cast<float>(curve.size() - 1);
                const auto p = place(in, curve[i]);
                if (i == 0) law.startNewSubPath(p);
                else law.lineTo(p);
            }
            // The wedge between "untouched" and the curve is what gets removed.
            bite = law;
            bite.lineTo(place(0, 0));
            bite.closeSubPath();
            g.setColour(slate.accent.withAlpha(.5f));
            g.fillPath(bite);
            line(g, place(lowest, lowest), place(0, 0), slate.light.withAlpha(.35f));
            stroke(g, law, sent, 2.f);
            if (dot > lowest) {
                const auto index = dawn::unit(1.f - dot / lowest) * static_cast<float>(curve.size() - 1);
                const auto i = std::min(static_cast<size_t>(index), curve.size() - 2);
                const auto p = place(std::min(dot, 0.f), dawn::lerp(curve[i], curve[i + 1], index - static_cast<float>(i)));
                line(g, p, {p.x, a.getBottom() - (narrow ? 0.f : 22.f)}, gold.withAlpha(.4f));
                glow(g, p, 11, gold.withAlpha(.5f));
                disc(g, p, 4.f, gold);
            }
        }
        g.setColour(slate.light.withAlpha(.18f));
        g.drawRoundedRectangle(a, 4.f, 1.f);
        if (narrow) return;
        text(g, {a.getRight() - 72, a.getBottom() - 20, 66, 17}, "level in", italic(12.f), slate.light.withAlpha(.8f), right);
        text(g, {a.getX() + 7, a.getY() + 4, 66, 17}, "level out", italic(12.f), slate.light.withAlpha(.8f), left);
    }
    void table(Graphics& g, Box a) const {
        const float wide = a.getWidth();
        small(g, {0, a.getY(), wide * .68f, 13}, "Asked", slate.light.withAlpha(.75f), right, 8.8f);
        small(g, {0, a.getY(), wide, 13}, "Gives", slate.light.withAlpha(.75f), right, 8.8f);
        float y = a.getY() + 15.f;
        for (const auto& fact : facts()) {
            const Box row {0, y, wide, 17};
            line(g, row.getTopLeft(), row.getTopRight(), slate.light.withAlpha(.12f));
            text(g, row, fact.name, fact.asked.isEmpty() ? italic(12.2f) : type(11.6f), slate.light, left);
            text(g, row.withWidth(wide * .68f), fact.asked, type(11.6f), slate.light, right);
            text(g, row, fact.gives, type(11.6f, 0, true), fact.differs ? gold : ivory, right);
            y += 17.f;
        }
        text(g, {0, y + 2.f, wide, 17}, manner(), italic(12.6f), ivory, left);
    }
    void column(Graphics& g, Box a) const {
        float y = a.getY();
        for (const auto& fact : facts()) {
            const Box row {0, y, a.getWidth(), 13};
            const bool slow = fact.asked.isEmpty();
            if (slow) text(g, row, fact.name, italic(11.2f), slate.light, left);
            else small(g, row, fact.name, slate.light.withAlpha(.8f), left, 8.8f);
            if (slow) {
                text(g, row, fact.gives, type(11.f, 0, true), gold, right);
                y += 17.f;
                continue;
            }
            const auto low = row.translated(0, 13).withHeight(15);
            // The unit is said once when both numbers share it.
            const auto unit = fact.asked.fromLastOccurrenceOf(" ", true, false);
            const bool shared = fact.asked.containsChar(' ') && fact.gives.endsWith(unit);
            text(g, low, shared ? fact.asked.dropLastCharacters(unit.length()) : fact.asked, type(11.f), slate.light, left);
            text(g, low, fact.gives, type(11.f, 0, true), fact.differs ? gold : ivory, right);
            drawCaret(g, {low.getCentreX() - 4.f, low.getCentreY()}, true, slate.light.withAlpha(.35f));
            y += 31.f;
        }
        glass::paragraph(&g, {0, y + 1.f, a.getWidth(), 30}, manner(), italic(11.6f), ivory);
    }
    String manner() const {
        return String(character.feedback ? "Feedback" : "Feed-forward") + (character.rms ? ", average" : ", peaks");
    }
    std::array<float, 121> curve {};
    Settings now {};
    Pressglass::Character character;
    float dot = -72.f;
};

// Says who is in charge of the level while Match is on.
class Note final : public juce::Component {
public:
    Note() { setInterceptsMouseClicks(false, false); }
    void paint(Graphics& g) override { text(g, getLocalBounds().toFloat(), "Match sets this", italic(13.4f), slate.accent); }
};

class PressFace final : public Face {
public:
    explicit PressFace(Plugin& owner) : Face(owner, slate), fx(owner),
        scope(owner, [this](float v) { move(Pressglass::threshold, v); },
              [this](bool on) { if (on) begin(Pressglass::threshold); else end(Pressglass::threshold); }),
        family(owner, Pressglass::topology, slate,
               {"Opto: a lamp and a light-sensitive cell. Slow and kind to voices. The family the LA-2A belongs to.",
                "FET: a transistor that can grab in a fraction of a millisecond. The family the 1176 belongs to.",
                "VCA: a chip that follows the knobs closely. The family behind most bus compressors.",
                "Vari-Mu: a valve that holds more firmly the harder it is pushed. The family the Fairchild belongs to."}),
        monitor(owner, Pressglass::listen, slate,
                {"Output: the finished sound.", "Dry: the untouched input, to compare.",
                 "Delta: only what the compressor took away."}),
        ears(lessons, slate) {
        knobs(18, 351, "Squeeze", {Pressglass::threshold, Pressglass::ratio, Pressglass::knee});
        knobs(379, 351, "Timing", {Pressglass::attack, Pressglass::release, Pressglass::sidechain}, true);
        knobs(740, 242, "Level", {Pressglass::makeup, Pressglass::mix});
        makeup = dynamic_cast<Slider*>(findChildWithID("makeup"));
        makeup->textFromValueFunction = [this](double v) {
            return matching() ? String() : dawn::display(Pressglass::controls[Pressglass::makeup], static_cast<float>(v));
        };
        note.setBounds(makeup->getX(), makeup->getBottom() - 20, makeup->getWidth(), 20);

        // Not a plain toggle: a click here also moves Match, while a host or a session
        // changing Learn must leave Match alone.
        const auto& spec = Pressglass::controls[Pressglass::learn];
        study = &button(spec.id, spec.name, {28, 409, 64, 35}, Style::key, spec.tip, [this] {
            const float on = unit.value(Pressglass::learn) > .5f ? 0.f : 1.f;
            if (on < .5f && matching()) keepLevel();
            unit.set(Pressglass::learn, on, true);
            unit.set(Pressglass::match, on, true);
            refresh();
        });
        family.setBounds(106, 409, 212, 35);
        monitor.setBounds(332, 409, 170, 35);
        // Not a plain toggle either: only a hand on this key hands the level to Make-up, never a host or a session.
        const auto& equal = Pressglass::controls[Pressglass::match];
        matcher = &button(equal.id, equal.name, {516, 409, 66, 35}, Style::key, equal.tip, [this] {
            const bool on = !matching();
            if (!on) keepLevel();
            unit.set(Pressglass::match, on ? 1.f : 0.f, true);
            refresh();
        });
        ears.onMove = [this] {
            fx.drawerOpen.store(ears.isOpen());
            fx.lesson.store(ears.page());
            arrange();
        };
        ears.onSetUp = [this](int which) { setUp(static_cast<size_t>(which)); };
        for (auto* c : std::initializer_list<juce::Component*> {&scope, &law, &family, &monitor, &ears}) addAndMakeVisible(c);
        addChildComponent(note);
        refresh();
    }

    int framesPerSecond() const override { return 60; }
    void animate() override { scope.animate(); }
    Rect covered() const override { return scope.solid(); }

    void refresh() override {
        const auto settings = fx.settings();
        const bool learning = settings[Pressglass::learn] > .5f;
        study->setToggleState(learning, juce::dontSendNotification);
        matcher->setToggleState(matching(), juce::dontSendNotification);
        if (fx.drawerOpen.load() != ears.isOpen() || fx.lesson.load() != ears.page() || !arranged) {
            ears.show(fx.drawerOpen.load(), fx.lesson.load());
            arrange();
        }
        if (learning != law.isVisible()) arrange();
        scope.refresh(settings);
        if (learning) law.refresh(settings, scope.inputLevel());
        if (matching() != note.isVisible()) {
            note.setVisible(matching());
            makeup->setEnabled(!matching());
            makeup->setAlpha(matching() ? .4f : 1.f);
            makeup->updateText();
        }
        const auto& view = fx.engine.view;
        depth = std::min(view.reductionNow.load(), depth + .7f);
        const std::array<float, 4> next {std::round(view.matched.load() * 10.f), std::round(view.loudnessIn.load() * 10.f),
                                         std::round(view.loudnessOut.load() * 10.f), learning ? 0.f : std::round(depth * 10.f)};
        if (next != shown || matching() != shownMatch) {
            shown = next;
            shownMatch = matching();
            repaint(strip);
        }
    }

    void draw(Graphics& g) override {
        if (!g.clipRegionIntersects(strip)) return;
        const auto quiet = slate.light.withAlpha(.8f);
        small(g, {108, 391, 200, 15}, "Type", quiet, left, 9.4f);
        small(g, {334, 391, 160, 15}, "Listen", quiet, left, 9.4f);
        const auto loudness = [](float tenths) { return tenths <= -690.f ? words("–") : number(tenths * .1f); };
        text(g, {518, 390, 162, 17}, "in " + loudness(shown[1]) + "  out " + loudness(shown[2]) + " LUFS", italic(12.f), slate.light, left);
        if (matching()) text(g, {592, 409, 88, 35}, signedDb(shown[0] * .1f), type(15.f, 0, true), gold, left);
        else text(g, {592, 409, 88, 35}, "by hand", italic(14.f), slate.light, left);
        if (unit.value(Pressglass::learn) < .5f) reductionMeter(g);
    }

private:
    bool matching() const noexcept { return unit.value(Pressglass::match) > .5f; }
    // Switching Match off by hand must not change the level: Make-up takes over the gain Match
    // had found. Nothing has been measured before any sound, and then Make-up is left alone.
    void keepLevel() {
        if (shown[1] <= -690.f) return;
        const auto& spec = Pressglass::controls[Pressglass::makeup];
        const float found = std::clamp(shown[0] * .1f, spec.low, spec.high);
        unit.set(Pressglass::makeup, found, true);
        status("Make-up now holds the level Match found, " + signedDb(found) + ".", 200);
    }

    // Learn off gives the whole stage to the X-ray. The controls under it never move.
    void arrange() {
        arranged = true;
        const bool learning = unit.value(Pressglass::learn) > .5f, open = learning && ears.isOpen();
        const int edge = 974, drawer = ears.isOpen() ? glass::Drawer::openWidth : glass::Drawer::closedWidth;
        ears.setBounds(edge - drawer, 91, drawer, 360);
        ears.setVisible(learning);
        law.setVisible(learning);
        if (open) {
            scope.setBounds(28, 91, 546, 294);
            law.setBounds(584, 91, 90, 294);
        } else {
            scope.setBounds(28, 91, learning ? 698 : 944, 294);
            law.setBounds(742, 91, 188, 354);
        }
        repaint(stage);
    }
    void setUp(size_t which) {
        for (size_t i = 0; i < lessonControls; ++i)
            unit.set(i, unit.specs[i].clamp(starts[which][i], Pressglass::presets[0].values[i]), true);
        status("Knobs set for this lesson. Start your loop.", 120);
        refresh();
    }
    void reductionMeter(Graphics& g) const {
        const Box bar {716, 413, 256, 11};
        small(g, {716, 391, 160, 15}, "Turned down", slate.light.withAlpha(.8f), left, 9.4f);
        text(g, {860, 388, 112, 20}, String(std::max(0.f, -shown[3] * .1f), 1) + " dB", type(15.f, 0, true), removed.brighter(.2f), right);
        constexpr int cells = 40;
        const float each = bar.getWidth() / cells;
        for (int i = 0; i < cells; ++i) {
            g.setColour(static_cast<float>(i) * .5f < -shown[3] * .1f - .05f ? removed : slate.light.withAlpha(.13f));
            g.fillRoundedRectangle(bar.getX() + each * static_cast<float>(i), bar.getY(), each - 1.6f, bar.getHeight(), .8f);
        }
        for (const int mark : {0, 3, 6, 10, 15, 20}) {
            const float at = bar.getX() + bar.getWidth() * static_cast<float>(mark) / 20.f;
            const auto where = mark == 0 ? left : mark == 20 ? right : Justification::centred;
            text(g, Box(at - 15, 428, 30, 14).translated(mark == 0 ? 15.f : mark == 20 ? -15.f : 0.f, 0), String(mark), type(10.f),
                 slate.light.withAlpha(.8f), where);
        }
    }

    static inline const Rect strip {18, 387, 964, 71};
    Plugin& fx;
    Scope scope;
    Law law;
    glass::Switch family, monitor;
    glass::Drawer ears;
    Note note;
    Slider* makeup = nullptr;
    Button *study = nullptr, *matcher = nullptr;
    std::array<float, 4> shown {};
    float depth = 0;
    bool shownMatch = false, arranged = false;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<PressFace>(*this));
}
} // namespace pressglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new pressglass::Plugin(); }
#endif
