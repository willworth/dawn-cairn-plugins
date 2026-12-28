#include "Plugin.h"
#include "GlassKit.h"

namespace bandglass {
using namespace dawn::ui;
namespace {
using B = Bandglass;
using View = B::View;
using Settings = B::Settings;
using glass::words;
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
constexpr auto middle = Justification::centred;

const Theme moss {Colour(0xff50702f), Colour(0xff1d2b20), Colour(0xff2f4232), Colour(0xffd0dcc6), Colour(0xffc3d98a),
                  "an equaliser you can see through",
                  "Drag a dot to shape the sound. Switch Listen to Delta to hear only what the equaliser changed."};
const Colour sent = mint, changed = coral;
Colour glassColour() { return moss.recess.darker(.45f); }

// One job per band, and one colour per job, on the glass and round its knobs.
struct Job {
    const char* name;
    size_t hz, gain, q, on; // B::count where the band has no such control
    Colour light, print;    // on glass, on linen
    bool bell() const { return q != B::count; }
    bool cut() const { return gain == B::count; }
};
const std::array<Job, B::bands> jobs {{
    {"Low cut", B::lowCut, B::count, B::count, B::count, Colour(0xffd3a0a4), Colour(0xff9c5f66)},
    {"Low shelf", B::lowShelf, B::lowShelfGain, B::count, B::lowShelfOn, Colour(0xffe39a6c), Colour(0xffb5663a)},
    {"Low", B::lowFreq, B::lowGain, B::lowQ, B::lowOn, Colour(0xffeac066), Colour(0xffb98a24)},
    {"Mid", B::midFreq, B::midGain, B::midQ, B::midOn, Colour(0xffbcd77c), Colour(0xff6d8f35)},
    {"High", B::highFreq, B::highGain, B::highQ, B::highOn, Colour(0xff7fd0b4), Colour(0xff3a8b74)},
    {"High shelf", B::highShelf, B::highShelfGain, B::count, B::highShelfOn, Colour(0xff8fbfe6), Colour(0xff4379a4)},
    {"High cut", B::highCut, B::count, B::count, B::count, Colour(0xffbfaee2), Colour(0xff7a64a8)}
}};
constexpr int bandCount = static_cast<int>(B::bands);
const Job& job(int band) { return jobs[static_cast<size_t>(band)]; }
// A host rounds 0 dB to within a millionth of a decibel of it, which is still nothing to see or hear.
bool acts(const Settings& s, int band) {
    const auto shape = B::shape(s, static_cast<B::Band>(band));
    return shape.active && (job(band).cut() || std::abs(shape.gainDb) > .04f);
}
constexpr std::array<const char*, 3> families {"Clean", "Console", "Passive"};

// Everyday words for places in the spectrum. Rough guides: they shift with the instrument.
struct Zone { float upTo, at; const char* word; const char* sense; };
constexpr std::array<Zone, 9> zones {{
    {60, 37, "rumble", "rumble, felt more than heard"},
    {140, 95, "boom", "boom, the weight of a kick or a low guitar string"},
    {280, 200, "mud", "mud, warmth that piles up when several parts share it"},
    {600, 420, "boxy", "boxy, cardboard, a small room"},
    {1600, 870, "honk", "honk, a voice through cupped hands"},
    {3900, 2350, "presence", "presence, consonants and pick, what brings a part closer"},
    {5900, 4650, "harsh", "harsh, edge and bite, tiring when there is a lot of it"},
    {9500, 7600, "sibilance", "sibilance, S sounds and fret squeak"},
    {20001, 13600, "air", "air, breath and shimmer"}
}};
const Zone& zone(float hz) {
    for (const auto& z : zones) if (hz < z.upTo) return z;
    return zones.back();
}

constexpr std::array<glass::Lesson, Plugin::lessonCount> lessons {{
    {"Hear what a band does", "Loop a strummed guitar or a whole mix.",
     {"Dot 4 is up 9 dB at 1 kHz. Drag it slowly left and right.",
      "Set Listen to Delta. This is only what the dot has changed.",
      "Keep dragging. One slice of the sound moves through the music.",
      "Back on Output, drag the dot below the line. Now that slice is reduced."},
     "In Delta, one part of the same music: thick to the left, thin and bright to the right."},
    {"Brighter is not better", "Loop a voice or guitar you know well.",
     {"The top is up 9 dB and Match is off. Compare Output with Dry.",
      "Notice which you prefer. Output is louder as well as brighter.",
      "Switch Match on, wait a few seconds, and compare again.",
      "Bring Gain down until Output still beats Dry at equal loudness."},
     "With Match off, more is exciting. With it on, 9 dB is thin and hissy, and 2 may be plenty."},
    {"Find it, then cut it", "Loop a part with something boxy in it.",
     {"Turn Frequency slowly from about 150 to 800 Hz.",
      "Stop where one tone jumps out. Can you hear it on Dry too?",
      "Press Flip. The boost becomes a cut in the same place.",
      "Turn Q down to about 2, then bring Gain back to about −4 dB."},
     "The ringing goes and the rest stays. Boosted this far, anything sounds bad."},
    {"How far before it thins", "Loop a sung line or a picked acoustic.",
     {"Low cut starts at 40 Hz. Turn it up, a little at a time.",
      "Set Listen to Delta now and then to hear what is being removed.",
      "Stop when Output loses its chest or its body. That is too far.",
      "Come back down until you no longer miss anything."},
     "At first nothing, then less rumble, then quite suddenly a smaller voice."},
    {"Mud and box", "Loop a strummed acoustic or a busy mix.",
     {"Dot 3 takes 4 dB out at 300 Hz. Compare Output with Dry.",
      "Drag it between 200 and 500 Hz. Mud is lower, box is higher.",
      "Pull it down to −10 dB. Clear, but the warmth has gone too.",
      "Come back to about −3 and stop where it still sounds like wood."},
     "A little clears the strings from each other. A lot leaves a guitar with no body."},
    {"Presence and air", "Loop a lead vocal.",
     {"Dot 5 lifts 3.4 kHz by 4 dB. On Dry, the words step back.",
      "Press On to take it out. Then choose band 6 and press On.",
      "Now everything from about 10 kHz up is lifted. That is air.",
      "Hear each one alone in Delta, then decide which this voice needs."},
     "Presence is closeness: consonants, the front of a word. Air is shine: breath and hiss."},
    {"Wide or narrow", "Loop something with chords.",
     {"Dot 4 is up 6 dB with a Q of 0.5. Set Listen to Delta.",
      "Notice how much of the chord comes through.",
      "Turn Q up to 6. Now only the notes close to 1 kHz are left.",
      "On Output, try both again as cuts: press Flip."},
     "Wide sounds like a change of tone. Narrow whistles when boosted and hides when cut."},
    {"Shelf or bell", "Loop a full mix or a bright guitar.",
     {"Band 5 is a bell at 5 kHz. Above it, the curve comes back down.",
      "Press On to take it out. Choose band 6 and press On.",
      "The same 5 kHz and 6 dB, but the shelf stays up to the top.",
      "Set Listen to Delta, swap them again, and follow the very top."},
     "The bell lifts one region. The shelf takes everything above it too, hiss included."},
    {"Three types, one setting", "Loop a voice or a guitar part.",
     {"Leave the knobs alone. Click through the three Types.",
      "Under the picture, compare the Q asked for with the Q given.",
      "On Console, turn Gain up to 12 dB. The band narrows as it rises.",
      "On Passive, turn Q right up. The curve stays broad."},
     "Console is gentle in small moves and pointed in big ones. Passive only ever leans."},
    {"Cut to make room", "Put this on a guitar, with the voice playing too.",
     {"Dot 4 takes 4 dB out of the guitar at 2.5 kHz.",
      "Listen to the voice while you press On, in and out.",
      "Drag between 1 and 4 kHz until the words are easiest to follow.",
      "Ease Gain back towards −2. Stop before the words sink again."},
     "The voice comes forward, untouched. Alone, the guitar may sound a little dull."},
    {"Name that frequency", "Loop anything steady and full, or press Noise.",
     {"Press Set it up. One hidden band is boosted and the curve is covered.",
      "Go between Output and Dry. Give Match a few seconds to settle.",
      "Click the picture where you think it is.",
      "Look at the answer, listen once more, then press Next."},
     "Low boosts swell, middle ones honk, high ones hiss. A few rounds a day is enough."}
}};
constexpr int blindLesson = Plugin::lessonCount - 1;

// A lesson starts from a flat equaliser with only these changed, so that what you hear is the lesson.
struct Change { size_t parameter = B::count; float value = 0; };
struct Start { int band; std::array<Change, 6> changes; };
constexpr std::array<Start, blindLesson> starts {{
    {B::bellMid, {{{B::midFreq, 1000}, {B::midGain, 9}, {B::midQ, 1}}}},
    {B::shelfHigh, {{{B::highShelf, 6000}, {B::highShelfGain, 9}, {B::match, 0}}}},
    {B::bellLow, {{{B::lowFreq, 150}, {B::lowGain, 10}, {B::lowQ, 8}}}},
    {B::cutLow, {{{B::lowCut, 40}}}},
    {B::bellLow, {{{B::lowFreq, 300}, {B::lowGain, -4}, {B::lowQ, 1}}}},
    {B::bellHigh, {{{B::highFreq, 3400}, {B::highGain, 4}, {B::highShelf, 10000}, {B::highShelfGain, 4}, {B::highShelfOn, 0}}}},
    {B::bellMid, {{{B::midFreq, 1000}, {B::midGain, 6}, {B::midQ, .5f}}}},
    {B::bellHigh, {{{B::highFreq, 5000}, {B::highGain, 6}, {B::highShelf, 5000}, {B::highShelfGain, 6}, {B::highShelfOn, 0}}}},
    {B::bellMid, {{{B::midFreq, 1000}, {B::midGain, 4}, {B::midQ, 2}}}},
    {B::bellMid, {{{B::midFreq, 2500}, {B::midGain, -4}, {B::midQ, 1}}}}
}};

String signedDb(float x) { return (x > .049f ? "+" : x < -.049f ? words("−") : String()) + String(std::abs(x), 1) + " dB"; }
String hertz(float hz) { return dawn::display(B::controls[B::midFreq], hz); }
// In a sentence a round number is written as one says it: 2 kHz, not 2.00 kHz.
String spoken(float hz) {
    if (hz < 1000.f) return hertz(hz);
    auto s = String(hz * .001f, 2);
    while (s.endsWithChar('0')) s = s.dropLastCharacters(1);
    return s.trimCharactersAtEnd(".") + " kHz";
}
String width(float q) { return String(q, q < .995f ? 2 : 1); }
String whole(int x) { return words(x < 0 ? "−" : "") + String(std::abs(x)); }
float wide(const juce::Font& font, const String& s) { return juce::GlyphArrangement::getStringWidth(font, s); }

// ---- The blind round

struct Level {
    int boost, cut;  // dB; no cuts where it is zero
    float within;    // octaves
    const char* rule;
};
constexpr std::array<Level, Plugin::levels> ladder {{
    {12, 0, .5f, "12 dB up, at one of the four marked places."},
    {9, 0, .5f, "9 dB up, on an octave between 125 Hz and 8 kHz. Half an octave out still counts."},
    {6, 0, 1.f / 3.f, "6 dB up, anywhere from 100 Hz to 10 kHz. A third of an octave out still counts."},
    {6, 9, 1.f / 3.f, "6 dB up or 9 dB down, from 100 Hz to 10 kHz. A third of an octave out still counts."}
}};
constexpr std::array<float, 4> offered {125, 500, 2000, 8000};
constexpr int toRise = 3;

struct Round {
    enum Stage { off, asking, shown };
    Stage stage = off;
    int level = 0, hz = 0, tenths = 0;
    float guess = 0;
    bool right = false, rising = false;
    bool running() const { return stage != off; }
    float gain() const { return static_cast<float>(tenths) * .1f; }
    float error() const { return std::log2(guess / static_cast<float>(hz)); } // octaves, negative when low
};

String octaves(float distance) {
    const float d = std::abs(distance);
    if (d < .06f) return "spot on";
    constexpr std::array<const char*, 7> many {"", "", "two", "three", "four", "five", "six"};
    const auto far = d < .25f ? String("a sixth of an octave") : d < .42f ? String("a third of an octave")
        : d < .58f ? String("half an octave") : d < .83f ? String("two thirds of an octave")
        : d < 1.25f ? String("an octave") : d < 1.75f ? String("an octave and a half")
        : String(many[static_cast<size_t>(std::min(6, juce::roundToInt(d)))]) + " octaves";
    return far + (distance < 0 ? " low" : " high");
}

// ---- The glass

class Scope final : public juce::Component {
public:
    struct Hands {
        std::function<void(int)> select;
        std::function<void(float)> guess;
        std::function<void()> putBack;
    };
    Scope(Plugin& p, const Round& game, Hands callbacks) : fx(p), round(game), hands(std::move(callbacks)) {
        setTitle("X-ray");
        setComponentID("scope");
        setDescription("Spectrum before and after the equaliser, its curve, and one dot for each band.");
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        before.fill(floor);
        after.fill(floor);
        putBack.setComponentID("putBack");
        putBack.setTitle("My settings back");
        putBack.getProperties().set("dawnDark", true);
        putBack.setWantsKeyboardFocus(false);
        putBack.setMouseClickGrabsKeyboardFocus(false);
        glass::explain(putBack, "Return every knob to where it was before the first lesson moved it.");
        putBack.onClick = [this] { hands.putBack(); };
        addChildComponent(putBack);
        point(-1);
    }
    ~Scope() override { release(); }

    // Runs on every frame. The spectrum rises quickly and settles slowly, so it can be read while it moves.
    void animate() {
        const auto& view = fx.engine.view;
        const auto count = view.frames.load();
        idle = count == std::exchange(frames, count) ? idle + 1 : 0;
        // A host that stops running the plug-in leaves its last spectrum behind. Let it sink.
        const bool stopped = idle > 14;
        bool moved = false;
        const auto ease = [&](float& level, float target) {
            const float next = level + (target > level ? .3f : .075f) * (target - level);
            moved = moved || (std::abs(next - level) > .02f && std::max(next, level) > bottomLevel - 1.f);
            level = std::abs(target - next) < .02f ? target : next;
        };
        for (size_t i = 0; i < View::points; ++i) {
            ease(before[i], stopped ? floor : view.in[i].load(std::memory_order_relaxed));
            ease(after[i], stopped ? floor : view.out[i].load(std::memory_order_relaxed));
        }
        if (moved) repaint(solid().reduced(1) - getPosition());
    }
    void refresh(const Settings& next, int band) {
        const bool fresh = next != now;
        if (!fresh && band == selected && round.stage == stage) return;
        now = next;
        selected = band;
        stage = round.stage;
        if (round.running()) release();
        if (fresh) trace();
        repaint();
    }
    void offerReturn(bool on) { putBack.setVisible(on); }
    bool silent() const { return *std::max_element(before.begin(), before.end()) < bottomLevel; }
    // Always painted solid, clear of the rounded corners.
    Rect solid() const { return getBounds().withTrimmedTop(juce::roundToInt(headingHeight)).reduced(6, 1); }

    void resized() override {
        putBack.setBounds(getWidth() - 336, 0, 140, 20);
        trace();
    }
    void mouseMove(const juce::MouseEvent& e) override {
        cursor = round.stage == Round::asking && inPlot(e.position) ? frequency(e.position.x) : 0.f;
        if (cursor > 0.f || round.running()) {
            setMouseCursor(cursor > 0.f ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
        point(round.running() ? -1 : find(e.position));
    }
    void mouseExit(const juce::MouseEvent&) override {
        if (std::exchange(cursor, 0.f) > 0.f) repaint();
        point(-1);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || round.running()) return;
        const int band = find(e.position);
        if (band < 0) return;
        point(band);
        hands.select(band);
        if (e.mods.isCommandDown()) {
            if (!job(band).cut()) fx.set(job(band).on, fx.value(job(band).on) > .5f ? 0.f : 1.f, true);
            return;
        }
        held = band;
        last = e.position;
        at = node(band);
        if (job(band).bell()) q = fx.value(job(band).q);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        // A click that wobbles by a pixel is still a click, and writes nothing to the host.
        if (held < 0 || (!dragging && e.position.getDistanceFrom(last) < 2.f)) return;
        dragging = true;
        const auto by = (e.position - last) * (e.mods.isShiftDown() ? .2f : 1.f);
        last = e.position;
        const auto& mine = job(held);
        if (e.mods.isAltDown() && mine.bell()) {
            q *= std::exp2(by.y / -45.f);
            hold(mine.q, q);
        } else {
            at += by;
            hold(mine.hz, frequency(at.x));
            if (!mine.cut()) hold(mine.gain, axis().level(at.y));
        }
        repaint();
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (round.stage == Round::asking && !e.mods.isPopupMenu() && inPlot(e.position)) {
            cursor = 0;
            hands.guess(frequency(e.position.x));
            return;
        }
        release();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const int band = round.running() || e.mods.isCommandDown() ? -1 : find(e.position);
        if (band < 0) return;
        release();
        const auto& mine = job(band);
        if (mine.cut()) fx.set(mine.hz, band == B::cutLow ? 20.f : 20000.f, true);
        else fx.set(mine.gain, 0.f, true);
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        const int band = round.running() || held >= 0 ? -1 : find(e.position);
        if (band < 0 || !job(band).bell()) { Component::mouseWheelMove(e, wheel); return; }
        hands.select(band);
        const auto& spec = B::controls[job(band).q];
        const float turn = (wheel.isReversed ? -1.f : 1.f) * std::clamp(wheel.deltaY, -.5f, .5f);
        fx.set(job(band).q, std::clamp(fx.value(job(band).q) * std::exp2(turn * 1.6f), spec.low, spec.high), true);
    }

    void paint(Graphics& g) override {
        const auto listen = juce::roundToInt(now[B::listen]), solo = juce::roundToInt(now[B::solo]);
        const bool delta = !solo && listen == B::hearDelta, dry = !solo && listen == B::hearDry;
        const auto pane = screen(), area = plot();
        if (g.clipRegionIntersects({0, 0, getWidth(), juce::roundToInt(headingHeight)})) heading(g, listen, solo);
        g.setColour(glassColour());
        g.fillRoundedRectangle(pane, 5.f);
        grid(g, area);
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(area.withTop(pane.getY() + 1.f).expanded(1.f, 0).toNearestInt());
            const bool covered = round.stage == Round::asking;
            spectrum(g, before, moss.light, dry || covered ? .34f : solo ? .1f : .17f, dry || covered ? .8f : .32f, area);
            if (solo) {
                spectrum(g, before, job(solo).light, .34f, .85f, area);
                veil(g, area, [&](size_t i) { return reach(solo, curve.hz[i]); });
            } else if (!covered) {
                spectrum(g, after, sent, dry ? .05f : delta ? .12f : .34f, dry ? .16f : delta ? .4f : .95f, area);
                if (delta) {
                    veil(g, area, [&](size_t i) { return dawn::unit(std::abs(curve.sum[i]) / 3.f); });
                    between(g, area);
                }
            }
            if (!round.running()) curves(g, delta, dry, solo > 0);
        }
        scales(g, area);
        if (round.running()) blind(g, area);
        else nodes(g, dry ? .5f : 1.f);
        chips(g, area, listen, solo);
        footer(g);
        g.setColour(moss.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f), 5.f, 1.f);
    }

private:
    static constexpr float headingHeight = 23.f, floor = -120.f, topLevel = -12.f, bottomLevel = -84.f;
    static constexpr float reachOfHand = 17.f;
    bool learning() const { return now[B::learn] > .5f; }
    Box screen() const { return getLocalBounds().toFloat().withTrimmedTop(headingHeight); }
    float footerHeight() const { return learning() ? 41.f : 25.f; }
    Box plot() const {
        return screen().withTrimmedLeft(36.f).withTrimmedRight(44.f).withTrimmedTop(12.f)
                       .withTrimmedBottom(footerHeight() + (learning() ? 33.f : 18.f));
    }
    glass::Axis axis() const { const auto area = plot(); return {area.getY(), area.getBottom(), 18.f, -18.f}; }
    float x(float hz) const { return plot().getX() + plot().getWidth() * std::log(std::clamp(hz, 20.f, 20000.f) / 20.f) / std::log(1000.f); }
    float frequency(float px) const {
        return std::clamp(20.f * std::exp((px - plot().getX()) / plot().getWidth() * std::log(1000.f)), 20.f, 20000.f);
    }
    bool inPlot(Point p) const { return screen().withTrimmedBottom(footerHeight()).contains(p); }

    Point node(int band) const {
        const auto& mine = job(band);
        return {x(fx.value(mine.hz)), axis().y(mine.cut() ? 0.f : fx.value(mine.gain))};
    }
    int find(Point p) const {
        int best = -1;
        float nearest = reachOfHand;
        for (int i = 0; i < bandCount; ++i) {
            // Where two dots coincide, the chosen one is on top.
            const float far = p.getDistanceFrom(node(i)) - (i == selected ? .5f : 0.f);
            if (far < nearest) { nearest = far; best = i; }
        }
        return best;
    }
    void point(int band) {
        if (band == hover && told == round.running() && getProperties().contains("help")) return;
        told = round.running();
        hover = band;
        setMouseCursor(band >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        String tip = round.running() ? "Click where you hear the hidden band. Listen compares it with the sound without it." : "Drag a dot to move its band. Double-click one to put it back to zero.";
        if (band >= 0) {
            const auto& mine = job(band);
            tip = String(mine.name) + (mine.cut() ? ": drag it sideways. Hold Shift for fine moves. Double-click to take it out."
                : mine.bell() ? ": drag to move, wheel or Option-drag for Q, Shift for fine moves, double-click for 0 dB, Cmd-click for in and out."
                              : ": drag to move, Shift for fine moves, double-click for 0 dB, Cmd-click for in and out.");
        }
        getProperties().set("help", tip);
        repaint();
    }
    // Opens a host gesture the first time a drag touches a control, and keeps it until the hand lets go.
    void hold(size_t parameter, float value) {
        if (std::find(open.begin(), open.end(), parameter) == open.end()) {
            open.push_back(parameter);
            fx.parameter(parameter).beginChangeGesture();
        }
        const auto& spec = B::controls[parameter];
        fx.set(parameter, std::clamp(value, spec.low, spec.high), false);
    }
    void release() {
        for (const auto parameter : open) fx.parameter(parameter).endChangeGesture();
        open.clear();
        held = -1;
        dragging = false;
    }

    // The engine's own curves, sampled closely and once more at each centre so a narrow peak keeps its height.
    void trace() {
        curve.hz.clear();
        for (int i = 0; i <= 320; ++i) curve.hz.push_back(20.f * std::pow(1000.f, static_cast<float>(i) / 320.f));
        for (int i = 0; i < bandCount; ++i) {
            active[static_cast<size_t>(i)] = acts(now, i);
            if (acts(now, i)) curve.hz.push_back(now[job(i).hz]);
        }
        std::sort(curve.hz.begin(), curve.hz.end());
        curve.sum.clear();
        for (const float hz : curve.hz) curve.sum.push_back(B::response(now, hz));
        const auto scale = axis();
        const auto place = [&](float hz, float db) { return Point {x(hz), scale.top + (18.f - std::clamp(db, -19.f, 21.f)) * scale.pixelsPerDb()}; };
        for (size_t band = 0; band < jobs.size(); ++band) {
            auto& path = curve.each[band];
            path.clear();
            if (!active[band]) continue;
            path.startNewSubPath(place(20.f, 0.f));
            for (const float hz : curve.hz) path.lineTo(place(hz, B::band(now, static_cast<B::Band>(band), hz)));
            path.lineTo(place(20000.f, 0.f));
            path.closeSubPath();
        }
        Path sum;
        for (size_t i = 0; i < curve.hz.size(); ++i) {
            const auto p = place(curve.hz[i], curve.sum[i]);
            if (i == 0) sum.startNewSubPath(p);
            else sum.lineTo(p);
        }
        // The outline is made once per change of the knobs, not once per frame.
        curve.line.clear();
        juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(curve.line, sum);
        curve.area = sum;
        curve.area.lineTo(place(20000.f, 0.f));
        curve.area.lineTo(place(20.f, 0.f));
        curve.area.closeSubPath();
    }
    // How much of a frequency gets through the audition filter of one band, 0 to 1.
    float reach(int band, float hz) const {
        const auto shape = B::shape(now, static_cast<B::Band>(band));
        const float r = hz / shape.hz;
        if (band == B::shelfLow) return 1.f / std::sqrt(1.f + r * r * r * r);
        if (band == B::shelfHigh) return 1.f / std::sqrt(1.f + 1.f / (r * r * r * r));
        const float d = shape.q * (r - 1.f / r);
        return 1.f / std::sqrt(1.f + d * d);
    }

    using Levels = std::array<float, View::points>;
    // Through the midpoints, so the picture has no corners the ear would not hear.
    void follow(Path& path, const Levels& levels, Box area, bool backwards) const {
        const auto p = [&](size_t i) {
            const auto k = backwards ? View::points - 1 - i : i;
            return Point {x(View::frequency(k)), area.getBottom() + 2.f - (levels[k] - bottomLevel) / (topLevel - bottomLevel) * area.getHeight()};
        };
        const auto floorY = area.getBottom() + 3.f;
        const auto low = [&](Point q0) { return Point {q0.x, std::min(q0.y, floorY)}; };
        const Point first {backwards ? area.getRight() + 2.f : area.getX() - 2.f, low(p(0)).y};
        if (path.isEmpty()) path.startNewSubPath(first);
        else path.lineTo(first);
        path.lineTo(low(p(0)));
        for (size_t i = 0; i + 1 < View::points; ++i) {
            const auto a = low(p(i)), b = low(p(i + 1));
            path.quadraticTo(a, (a + b) * .5f);
        }
        const auto end = low(p(View::points - 1));
        path.lineTo(end);
        path.lineTo(backwards ? area.getX() - 2.f : area.getRight() + 2.f, end.y);
    }
    void spectrum(Graphics& g, const Levels& levels, Colour colour, float body, float edge, Box area) const {
        Path line;
        follow(line, levels, area, false);
        auto shape = line;
        shape.lineTo(area.getRight() + 2.f, area.getBottom() + 4.f);
        shape.lineTo(area.getX() - 2.f, area.getBottom() + 4.f);
        shape.closeSubPath();
        g.setGradientFill({colour.withAlpha(body), 0, area.getY(), colour.withAlpha(body * .45f), 0, area.getBottom(), false});
        g.fillPath(shape);
        g.setColour(colour.withAlpha(edge));
        g.strokePath(line, juce::PathStrokeType(1.2f));
    }
    void between(Graphics& g, Box area) const {
        Path shape;
        follow(shape, before, area, false);
        follow(shape, after, area, true);
        shape.closeSubPath();
        g.setColour(changed.withAlpha(.75f));
        g.fillPath(shape);
    }
    // Darkens whatever is not being heard. `heard` answers for each sample of the curve.
    template <class Heard> void veil(Graphics& g, Box area, Heard heard) const {
        constexpr int slots = 120;
        std::array<float, slots + 1> most {};
        for (size_t i = 0; i < curve.hz.size(); ++i) {
            const auto slot = static_cast<size_t>(juce::roundToInt((x(curve.hz[i]) - area.getX()) / area.getWidth() * slots));
            most[slot] = std::max(most[slot], heard(i));
        }
        juce::ColourGradient shade(glassColour().withAlpha(.88f * (1.f - most[0])), area.getX(), 0,
                                   glassColour().withAlpha(.88f * (1.f - most[slots])), area.getRight(), 0, false);
        for (size_t i = 1; i < slots; ++i) shade.addColour(static_cast<double>(i) / slots, glassColour().withAlpha(.88f * (1.f - most[i])));
        g.setGradientFill(shade);
        g.fillRect(area.expanded(2.f, 13.f));
    }
    void curves(Graphics& g, bool delta, bool dry, bool solo) const {
        const float light = dry ? .22f : solo ? .4f : 1.f;
        if (delta) {
            g.setColour(changed.withAlpha(.24f));
            g.fillPath(curve.area);
        } else for (int i = 0; i < bandCount; ++i) {
            if (!active[static_cast<size_t>(i)]) continue;
            g.setColour(job(i).light.withAlpha((i == selected ? .36f : .17f) * light));
            g.fillPath(curve.each[static_cast<size_t>(i)]);
        }
        g.setColour((delta ? changed.brighter(.35f) : ivory).withAlpha(dry ? .3f : solo ? .5f : 1.f));
        g.fillPath(curve.line);
    }
    void nodes(Graphics& g, float light) const {
        for (int i = 0; i < bandCount; ++i) if (i != selected) bead(g, i, light);
        bead(g, selected, light);
        if (!dragging || held < 0) return;
        // The figures travel with the hand, clear of the dot and inside the glass.
        const auto& mine = job(held);
        auto s = hertz(fx.value(mine.hz));
        if (!mine.cut()) s << "  " << signedDb(fx.value(mine.gain));
        if (mine.bell()) s << "  Q " << width(fx.value(mine.q));
        const auto font = type(11.5f, 0, true);
        const auto p = node(held);
        const float w = wide(font, s) + 16.f;
        const Box box {std::clamp(p.x - w * .5f, plot().getX(), plot().getRight() - w), p.y > plot().getY() + 40.f ? p.y - 36.f : p.y + 16.f, w, 19.f};
        g.setColour(moss.recess.darker(.7f).withAlpha(.94f));
        g.fillRoundedRectangle(box, 4.f);
        text(g, box, s, font, job(held).light, middle);
    }
    void bead(Graphics& g, int band, float light) const {
        const auto& mine = job(band);
        const auto p = node(band);
        const bool chosen = band == selected, near = band == hover || band == held;
        const bool in = mine.cut() || now[mine.on] > .5f;
        const float r = chosen ? 9.5f : 8.f;
        const auto colour = mine.light.withMultipliedAlpha(light);
        const auto shape = [&](float by) {
            const auto box = Box(2.f * by, 2.f * by).withCentre(p);
            if (mine.cut()) g.fillRoundedRectangle(box, 3.f + (by - r) * .6f);
            else g.fillEllipse(box);
        };
        if (near) glow(g, p, 23.f, mine.light.withAlpha(.55f));
        if (chosen) { g.setColour(ivory.withAlpha(.95f * light)); shape(r + 2.6f); }
        g.setColour(glassColour());
        shape(r + 1.3f);
        g.setColour(colour);
        shape(r);
        if (!in) { g.setColour(glassColour()); shape(r - 1.6f); }
        text(g, Box(20.f, 16.f).withCentre(p.translated(0, .3f)), String(band + 1), type(11.2f, 0, true), in ? glassColour() : colour, middle);
    }

    void grid(Graphics& g, Box area) const {
        const auto scale = axis();
        for (int db = -18; db <= 18; db += 6)
            line(g, {area.getX(), scale.y(float(db))}, {area.getRight(), scale.y(float(db))}, moss.light.withAlpha(db == 0 ? .34f : .09f));
        for (const float hz : {50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f}) {
            const bool decade = hz > 99.f && (hz < 101.f || (hz > 999.f && hz < 1001.f) || hz > 9999.f);
            line(g, {x(hz), area.getY()}, {x(hz), area.getBottom()}, moss.light.withAlpha(decade ? .15f : .07f));
        }
    }
    void scales(Graphics& g, Box area) const {
        const auto scale = axis();
        const auto pane = screen();
        for (int db = -18; db <= 18; db += 6)
            text(g, {pane.getX() + 2.f, scale.y(float(db)) - 7.f, 25.f, 14.f}, (db > 0 ? "+" : "") + whole(db), type(10.f), moss.light.withAlpha(.85f), right);
        // The spectrum has a scale of its own: two decibels for each one of the curve.
        for (int db = -12; db <= 12; db += 12)
            text(g, {area.getRight() + 14.f, scale.y(float(db)) - 7.f, 28.f, 14.f}, whole(2 * db - 48), italic(11.4f), sent.withAlpha(.8f), left);
        text(g, {area.getRight() + 14.f, scale.y(-18.f) - 9.f, 30.f, 14.f}, "level", italic(11.4f), sent.withAlpha(.8f), left);
        const float under = area.getBottom() + (learning() ? 17.f : 2.f);
        for (const auto& [hz, name] : std::array<std::pair<float, const char*>, 10> {{{20.f, "20"}, {50.f, "50"}, {100.f, "100 Hz"},
                 {200.f, "200"}, {500.f, "500"}, {1000.f, "1 kHz"}, {2000.f, "2"}, {5000.f, "5"}, {10000.f, "10 kHz"}, {20000.f, "20"}}})
            text(g, Box(46.f, 14.f).withCentre({x(hz), under + 7.f}), name, type(10.f), moss.light.withAlpha(.85f), middle);
        if (!learning()) return;
        for (const auto& z : zones)
            text(g, Box(64.f, 15.f).withCentre({x(z.at), area.getBottom() + 9.5f}), z.word, italic(12.4f), moss.signal.withAlpha(.92f), middle);
    }
    void heading(Graphics& g, int listen, int solo) const {
        float along = 1.f;
        const auto key = [&](const String& name, Colour colour, bool thin) {
            g.setColour(colour);
            g.fillRoundedRectangle(Box(9.f, thin ? 2.2f : 9.f).withCentre({along + 4.5f, 9.f}), 1.5f);
            const auto length = wide(type(9.6f, .126f, true), name.toUpperCase()) + 4.f;
            small(g, {along + 14.f, 0, length, 18}, name, moss.light, left, 9.6f);
            along += length + 26.f;
        };
        key("In", moss.light.withAlpha(.5f), false);
        key("After", sent, false);
        key("Curve", ivory, true);
        const auto lamp = solo ? job(solo).light : listen == B::hearDelta ? changed : listen == B::hearDry ? moss.light : sent;
        const auto says = solo ? "Solo: " + String(job(solo).name)
            : round.running() ? String(listen == B::hearDry ? "Hearing dry" : listen == B::hearDelta ? "Hearing delta" : "Hearing the hidden band")
            : String(listen == B::hearDelta ? "Hearing delta" : listen == B::hearDry ? "Hearing dry" : "Hearing output");
        const auto edge = static_cast<float>(getWidth());
        small(g, {edge - 212.f, 0, 190.f, 18}, says, solo || listen != B::hearOutput ? ivory : moss.light, right, 9.6f);
        glow(g, {edge - 10.f, 9.f}, 9.f, lamp.withAlpha(.5f));
        disc(g, {edge - 10.f, 9.f}, 3.6f, lamp);
    }
    // Anything unusual about what is being heard is written across the top of the glass.
    void chips(Graphics& g, Box area, int listen, int solo) const {
        float along = area.getX() + 4.f;
        const auto chip = [&](const String& s, Colour colour) {
            const auto font = type(11.6f, 0, true);
            const float w = wide(font, s) + 20.f;
            const Box box {along, screen().getY() + 5.f, w, 20.f};
            g.setColour(colour);
            g.fillRoundedRectangle(box, 4.f);
            text(g, box, s, font, glassColour(), middle);
            along += w + 7.f;
        };
        if (now[B::source] > .5f) chip("Pink noise is playing", gold);
        if (solo) chip("Solo: only what " + String(job(solo).name) + " reaches", job(solo).light);
        else if (listen == B::hearDry) chip(round.running() ? "Dry: without the hidden band" : "Dry: equaliser bypassed", moss.light);
        else if (listen == B::hearDelta && round.running()) chip("Delta: the hidden band alone. A strong hint", changed.brighter(.2f));
        else if (listen == B::hearDelta)
            chip(std::any_of(active.begin(), active.end(), [](bool on) { return on; })
                 ? "Delta: only what the equaliser changed" : "Delta is silent: nothing is being changed", changed.brighter(.2f));
    }

    // What was asked for, and what this Type makes of it.
    String asked() const {
        const auto dot = words(" · ");
        const auto& mine = job(selected);
        const auto shape = B::shape(now, static_cast<B::Band>(selected));
        const String family = families[static_cast<size_t>(juce::roundToInt(now[B::type]))];
        String s = hertz(shape.hz);
        if (mine.cut()) return s + dot + (shape.active ? String(juce::roundToInt(shape.q)) + " dB an octave" : String("out of circuit"));
        s << dot << signedDb(now[mine.gain]) << dot;
        if (mine.bell()) {
            const auto want = width(now[mine.q]), gives = width(shape.q);
            s << (want == gives ? "Q " + want + ", as asked" : "asked Q " + want + ", " + family + " gives " + gives);
        } else s << family << " shelf, Q " << String(shape.q, 2);
        return now[mine.on] > .5f ? s : s + dot + "switched off";
    }
    String sense() const {
        const auto hz = now[job(selected).hz];
        const String about = zone(hz).sense;
        switch (static_cast<B::Band>(selected)) {
            case B::cutLow: return hz < 20.5f ? String("Turn it up to remove rumble from the bottom.") : "Takes away everything below " + spoken(hz) + ": " + about + ".";
            case B::cutHigh: return hz > 19990.f ? String("Turn it down to remove hiss from the top.") : "Takes away everything above " + spoken(hz) + ": " + about + ".";
            case B::shelfLow: return "Everything below " + spoken(hz) + ", moved together: " + about + ".";
            case B::shelfHigh: return "Everything above " + spoken(hz) + ", moved together: " + about + ".";
            case B::bellLow: case B::bellMid: case B::bellHigh: case B::bands: break;
        }
        return "Around " + spoken(hz) + ": " + about + ".";
    }
    void footer(Graphics& g) const {
        const auto pane = screen();
        const auto lane = pane.withTop(pane.getBottom() - footerHeight());
        const auto& mine = job(selected);
        Path shape;
        shape.addRoundedRectangle(lane.getX(), lane.getY(), lane.getWidth(), lane.getHeight(), 5.f, 5.f, false, false, true, true);
        g.setColour(moss.recess.interpolatedWith(moss.accent, .1f));
        g.fillPath(shape);
        line(g, lane.getTopLeft(), lane.getTopRight(), moss.light.withAlpha(.18f));
        const auto first = lane.withHeight(20.f).translated(0, learning() ? 2.f : 2.5f).withTrimmedLeft(10.f).withTrimmedRight(8.f);
        const auto second = first.translated(0, 17.f);
        if (round.running()) {
            const bool answer = round.stage == Round::shown;
            const auto truth = spoken(static_cast<float>(round.hz)) + ", " + signedDb(round.gain()) + ".";
            const String ask = round.level == 0 ? "One of the four marked places is boosted. Which one?"
                             : round.level == 3 ? "One band is boosted or cut. Where is it?" : "One band is boosted. Where is it?";
            text(g, first, answer ? "It is " + truth + " You said " + spoken(round.guess) + ": " + octaves(round.error()) + "." : ask,
                 type(12.6f, 0, true), answer && round.right ? moss.signal : ivory, left);
            text(g, second, answer ? "Around " + spoken(static_cast<float>(round.hz)) + ": " + zone(static_cast<float>(round.hz)).sense + "."
                                   : String("Compare Output with Dry, then click the picture where you hear it."), italic(13.4f), moss.light, left);
            return;
        }
        const auto name = type(12.6f, 0, true);
        text(g, first, mine.name, name, mine.light, left);
        text(g, first.withTrimmedLeft(wide(name, mine.name) + 9.f), asked(), type(12.6f), ivory, left);
        if (learning()) text(g, second, sense(), italic(13.4f), moss.light, left);
    }

    void blind(Graphics& g, Box area) const {
        const auto scale = axis();
        const auto post = [&](float hz, const String& s, Colour colour, float top, bool dashed) {
            const float px = x(hz);
            if (dashed) {
                const std::array<float, 2> dashes {4.f, 4.f};
                g.setColour(colour);
                g.drawDashedLine({{px, top}, {px, area.getBottom()}}, dashes.data(), 2, 1.4f);
            } else line(g, {px, top}, {px, area.getBottom()}, colour, 1.6f);
            const auto font = type(11.6f, 0, true);
            const float w = wide(font, s) + 16.f;
            const Box box {std::clamp(px - w * .5f, area.getX() - 10.f, area.getRight() + 10.f - w), top - 10.f, w, 20.f};
            g.setColour(colour);
            g.fillRoundedRectangle(box, 4.f);
            text(g, box, s, font, glassColour(), middle);
        };
        if (round.stage == Round::asking) {
            const auto over = cursor > 0.f && round.level == 0 ? nearest(cursor) : cursor;
            if (round.level == 0)
                for (const float hz : offered) post(hz, spoken(hz), std::abs(hz - over) < 1.f ? ivory : moss.signal, area.getCentreY(), false);
            else if (cursor > 0.f) post(over, spoken(over), ivory, area.getY() + 32.f, false);
            return;
        }
        const auto centre = static_cast<float>(round.hz);
        Path bell;
        bell.startNewSubPath(area.getX(), scale.y(0));
        for (int i = 0; i <= 240; ++i) {
            const float hz = 20.f * std::pow(1000.f, static_cast<float>(i) / 240.f);
            bell.lineTo(x(hz), scale.y(B::hidden(centre, round.gain(), hz)));
        }
        g.setColour(gold.withAlpha(.3f));
        g.fillPath(bell);
        stroke(g, bell, gold, 2.2f);
        const bool same = std::abs(round.error()) < .06f;
        post(centre, same ? spoken(centre) + ", as you said" : spoken(centre), gold, area.getY() + 32.f, false);
        if (!same) post(round.guess, "You: " + spoken(round.guess), ivory, area.getY() + 62.f, true);
    }

public:
    static float nearest(float hz) {
        return *std::min_element(offered.begin(), offered.end(), [&](float a, float b) {
            return std::abs(std::log(a / hz)) < std::abs(std::log(b / hz));
        });
    }

private:
    Plugin& fx;
    const Round& round;
    const Hands hands;
    juce::TextButton putBack {"My settings back"};
    struct Curve {
        std::vector<float> hz, sum;
        std::array<Path, B::bands> each;
        Path line, area;
    } curve;
    std::array<bool, B::bands> active {};
    Levels before {}, after {};
    Settings now {};
    std::vector<size_t> open; // controls with a host gesture in progress
    uint32_t frames = 0;
    int idle = 0, selected = 0, hover = -1, held = -1;
    Round::Stage stage = Round::off;
    float cursor = 0, q = 1; // cursor is the frequency under the pointer in a blind round
    Point last, at;
    bool dragging = false, told = false;
};

// Something drawn on a knob row that takes no clicks.
class Print final : public juce::Component {
public:
    explicit Print(std::function<void(Graphics&, Box)> draw) : look(std::move(draw)) { setInterceptsMouseClicks(false, false); }
    void paint(Graphics& g) override { look(g, getLocalBounds().toFloat()); }
private:
    std::function<void(Graphics&, Box)> look;
};

class BandFace final : public Face {
public:
    explicit BandFace(Plugin& owner) : Face(owner, moss), fx(owner),
        scope(owner, round, {[this](int band) { select(band); }, [this](float hz) { answer(hz); }, [this] { putBack(); }}),
        family(owner, B::type, moss,
               {"Clean: you get exactly the curve you ask for.",
                "Console: a band is wide in small moves and narrows as you turn it up. The manner of many mixing desks.",
                "Passive: only broad curves, however narrow you ask. The manner of old passive equalisers."}),
        monitor(owner, B::listen, moss,
                {"Output: the finished sound.", "Dry: the untouched input, to compare.", "Delta: only what the equaliser changed."}),
        slope(owner, B::slope, moss, {"12 dB an octave: gentle.", "24 dB an octave: steep."}),
        ears(lessons, moss),
        note([](Graphics& g, Box a) { text(g, a, "Match sets this", italic(13.4f), moss.accent); }),
        slopeName([](Graphics& g, Box a) { small(g, a, "Slope", pencil, middle, 10.5f); }),
        card([this](Graphics& g, Box a) { if (round.running()) scoreCard(g, a); else cutCard(g, a); }) {
        for (size_t i = 0; i < jobs.size(); ++i) {
            const auto& mine = jobs[i];
            const auto caption = String(mine.name) + (mine.bell() ? " band" : "");
            if (mine.cut()) rows[i] = knobs(18, 460, caption, {});
            else if (mine.bell()) rows[i] = knobs(18, 460, caption, {mine.hz, mine.gain, mine.q}, false, 124);
            else rows[i] = knobs(18, 460, caption, {mine.hz, mine.gain}, false, 124);
            for (const auto& [parameter, name] : std::array<std::pair<size_t, const char*>, 3> {{{mine.hz, "Frequency"}, {mine.gain, "Gain"}, {mine.q, "Q"}}}) {
                if (mine.cut() || parameter == B::count) continue;
                relabel(parameter, name);
                dress(parameter, mine.print);
            }
            if (!mine.cut()) {
                auto& on = toggle(mine.on, keyAt(0));
                on.setButtonText("On");
                on.getProperties().set("dawnDark", false);
                ons[i] = &on;
            }
            auto chip = std::make_unique<glass::Press>(mine.name, "band" + String(i + 1),
                [this, i](Graphics& g, Box a, bool over, bool) { drawChip(g, a, static_cast<int>(i), over); });
            chip->setBounds(302 + 24 * static_cast<int>(i), 474, 23, 18);
            glass::explain(*chip, "Take hold of " + String(mine.name) + ".");
            chip->onClick = [this, i] { select(static_cast<int>(i)); };
            addAndMakeVisible(*chip);
            chosen[i] = std::move(chip);
        }
        blindRow = knobs(18, 460, "Name that frequency", {});
        knobs(488, 312, "Cuts", {B::lowCut, B::highCut}, true, 112);
        knobs(810, 172, "Level", {B::output});
        slope.setBounds(684, 541, 106, 32);
        slopeName.setBounds(684, 495, 106, 18);
        card.setBounds(32, 494, 318, 112);

        soloKey = &button("solo", "Solo", keyAt(1), Style::paperKey, "Hear only the part of the sound this band reaches. Press again to stop.", [this] {
            const float on = unit.value(B::solo) > .5f ? 0.f : static_cast<float>(selected());
            unit.set(B::solo, on, true);
            refresh();
        });
        flip = &button("flip", "Flip", keyAt(2), Style::paperKey, "Turn a boost into the same cut, or a cut into the same boost.", [this] {
            const auto gain = job(selected()).gain;
            unit.set(gain, -unit.value(gain), true);
            refresh();
        });
        next = &button("next round", "Next", keyAt(0), Style::paperKey, "Another hidden band.", [this] {
            if (round.stage == Round::shown) ask();
            else unit.set(B::source, B::pinkNoise, true);
            refresh();
        });
        harder = &button("level", "Level 1", keyAt(1), Style::paperKey, "Choose another level. The score starts again.", [this] {
            climb((fx.level.load() + 1) % Plugin::levels);
            ask();
        });
        halt = &button("stop", "Stop", keyAt(2), Style::paperKey, "End the round and bring your equaliser back.", [this] { stop(); });

        outputDial = dynamic_cast<Slider*>(findChildWithID("output"));
        outputDial->textFromValueFunction = [this](double v) {
            return matching() ? String() : dawn::display(B::controls[B::output], static_cast<float>(v));
        };
        note.setBounds(outputDial->getX(), outputDial->getBottom() - 20, outputDial->getWidth(), 20);

        // Not a plain toggle: a click here also moves Match, while a host or a session
        // changing Learn must leave Match alone.
        const auto& spec = B::controls[B::learn];
        study = &button(spec.id, spec.name, {28, 409, 62, 35}, Style::key, spec.tip, [this] {
            const float on = unit.value(B::learn) > .5f ? 0.f : 1.f;
            // In a blind round Match is measuring the hidden band, so keep what it held before.
            const float gain = round.running() ? foundBefore : fx.engine.view.matched.load();
            stop();
            if (on < .5f && matching()) keepLevel(gain);
            unit.set(B::learn, on, true);
            unit.set(B::match, on, true);
            refresh();
        });
        family.setBounds(99, 409, 203, 35);
        monitor.setBounds(311, 409, 156, 35);
        monitor.addMouseListener(&escape, true);
        // Not a plain toggle either: only a hand on this key hands the level over to Output, never a host or a lesson.
        const auto& equal = B::controls[B::match];
        matcher = &button(equal.id, equal.name, {476, 409, 60, 35}, Style::key, equal.tip, [this] {
            const bool on = !matching();
            if (!on) keepLevel(fx.engine.view.matched.load());
            unit.set(B::match, on ? 1.f : 0.f, true);
            refresh();
        });
        noise = &button("noise", "Noise", {616, 409, 58, 35}, Style::key, B::controls[B::source].tip, [this] {
            unit.set(B::source, unit.value(B::source) > .5f ? 0.f : 1.f, true);
            refresh();
        });
        play = &button("play", "Name that frequency", {744, 409, 186, 35}, Style::key,
                       "A listening game. One hidden band is boosted, and you say where.", [this] { begin(); });
        ears.onMove = [this] {
            fx.drawerOpen.store(ears.isOpen());
            fx.lesson.store(ears.page());
            arrange();
        };
        ears.onSetUp = [this](int which) { setUp(which); };
        for (auto* c : std::initializer_list<juce::Component*> {&scope, &family, &monitor, &slope, &slopeName, &ears}) addAndMakeVisible(c);
        addChildComponent(note);
        addChildComponent(card);
        known = unit.recallCount.load();
        refresh();
    }
    // Nothing that alters the sound may outlive the window that explains it.
    ~BandFace() override {
        stop();
        if (unit.value(B::solo) > .5f) unit.set(B::solo, 0, true);
    }

    int framesPerSecond() const override { return 60; }
    void animate() override { scope.animate(); }
    Rect covered() const override { return scope.solid(); }

    void refresh() override {
        if (known != unit.recallCount.load()) {
            known = unit.recallCount.load();
            stop();
        }
        if (fx.stale.exchange(false)) fx.kept.reset();
        const auto settings = fx.settings();
        const bool learning = settings[B::learn] > .5f;
        if (!learning && round.running()) { stop(); return refresh(); }
        study->setToggleState(learning, juce::dontSendNotification);
        matcher->setToggleState(matching() && !round.running(), juce::dontSendNotification);
        noise->setToggleState(settings[B::source] > .5f, juce::dontSendNotification);
        const int solo = juce::roundToInt(settings[B::solo]);
        soloKey->setToggleState(solo > 0, juce::dontSendNotification);
        if (fx.drawerOpen.load() != ears.isOpen() || fx.lesson.load() != ears.page() || !arranged) {
            ears.show(fx.drawerOpen.load(), fx.lesson.load());
            arrange();
        }
        if (learning != ears.isVisible()) arrange();
        scope.offerReturn(learning && fx.kept.has_value() && !round.running());
        keepAlive();
        hands();
        scope.refresh(settings, selected());
        dim(monitor, solo == 0);
        const auto& view = fx.engine.view;
        const std::array<float, 5> figures {std::round(view.matched.load() * 10.f), std::round(view.loudnessIn.load() * 10.f),
                                            std::round(view.loudnessOut.load() * 10.f), static_cast<float>(solo), matching() ? 1.f : 0.f};
        if (figures != shown) {
            shown = figures;
            repaint(strip);
        }
        if (const std::array<float, 2> cut {settings[job(selected()).hz], settings[B::slope]}; card.isVisible() && cut != carded) {
            carded = cut;
            card.repaint();
        }
    }

    void draw(Graphics& g) override {
        if (!g.clipRegionIntersects(strip)) return;
        const auto quiet = moss.light.withAlpha(.85f);
        small(g, {101, 391, 180, 15}, "Type", quiet, left, 9.4f);
        if (shown[3] > .5f) small(g, {313, 391, 160, 15}, "Solo is on", moss.signal, left, 9.4f);
        else small(g, {313, 391, 160, 15}, "Listen", quiet, left, 9.4f);
        small(g, {618, 391, 62, 15}, "Source", quiet, left, 9.4f);
        const bool learning = unit.value(B::learn) > .5f;
        const auto figure = [](float tenths) { return tenths <= -690.f ? words("–") : words("−") + String(std::abs(tenths * .1f), 1); };
        // The level Match finds would give a blind round away.
        if (round.running() || !learning) small(g, {478, 391, 120, 15}, "Match", quiet, left, 9.4f);
        else text(g, {477, 390, 138, 17}, "in " + figure(shown[1]) + "  out " + figure(shown[2]) + " LUFS", italic(12.f), moss.light, left);
        const Box beside {542, 409, 72, 35};
        if (round.running()) text(g, beside, "held on", italic(14.f), moss.light, left);
        else if (matching()) text(g, beside, signedDb(shown[0] * .1f), type(13.6f, 0, true), moss.signal, left);
        else text(g, beside, "by hand", italic(14.f), moss.light, left);
        if (learning) return;
        small(g, {700, 391, 160, 15}, "Loudness", quiet, left, 9.4f);
        for (size_t i = 0; i < 2; ++i) {
            const Box row {700, 410.f + 17.f * static_cast<float>(i), 272, 17};
            small(g, row, i == 0 ? "In" : "Out", moss.light, left, 9.4f);
            drawMeter(g, row.withTrimmedLeft(34).withTrimmedRight(72).reduced(0, 5), shown[i + 1] * .1f, moss.light.withAlpha(.14f), i == 0 ? moss.light.withAlpha(.6f) : sent);
            text(g, row, figure(shown[i + 1]) + " LUFS", type(11.2f, 0, true), i == 0 ? moss.light : sent, right);
        }
    }

private:
    static Rect keyAt(int i) { return {360, 497 + 36 * i, 106, 33}; }
    int selected() const { return fx.selected.load(); }
    bool matching() const noexcept { return unit.value(B::match) > .5f; }
    static void dim(juce::Component& c, bool lit) {
        if (const float alpha = lit ? 1.f : .4f; std::abs(c.getAlpha() - alpha) > .01f) c.setAlpha(alpha);
    }
    void dress(size_t parameter, Colour colour) {
        // A new colour makes the slider build a new readout, its only child. Dress it like its neighbours.
        auto& dial = dynamic_cast<Slider&>(*findChildWithID(B::controls[parameter].id));
        const auto readout = [&dial]() -> juce::Label& { return dynamic_cast<juce::Label&>(*dial.getChildComponent(0)); };
        const auto font = readout().getFont();
        dial.setColour(Slider::rotarySliderFillColourId, colour);
        readout().setFont(font);
    }

    // Solo goes along with the hand. A cut has nothing to solo, so there it stops.
    void select(int band) {
        fx.selected.store(band);
        if (unit.value(B::solo) > .5f) unit.set(B::solo, job(band).cut() ? 0.f : static_cast<float>(band), true);
        refresh();
    }
    // Switching Match off by hand must not change the level: Output takes over the gain Match
    // had found. Nothing has been measured before any sound, and then Output is left alone.
    void keepLevel(float gain) {
        if (fx.engine.view.loudnessIn.load() <= -69.f) return;
        const auto& spec = B::controls[B::output];
        const float found = std::clamp(gain, spec.low, spec.high);
        unit.set(B::output, found, true);
        status("Output now holds the level Match found, " + signedDb(found) + ".", 200);
    }

    // Which of the things that share the left-hand row are there, and which controls answer just now.
    void hands() {
        const int band = selected();
        const bool blind = round.running(), cut = job(band).cut();
        if (band != dressed || round.stage != dressedStage) {
            dressed = band;
            dressedStage = round.stage;
            for (size_t i = 0; i < rows.size(); ++i) showRow(rows[i], !blind && static_cast<int>(i) == band);
            showRow(blindRow, blind);
            for (size_t i = 0; i < jobs.size(); ++i) {
                if (ons[i] != nullptr) ons[i]->setVisible(!blind && static_cast<int>(i) == band);
                chosen[i]->setVisible(!blind);
                chosen[i]->repaint();
            }
            for (auto* key : {soloKey, flip}) key->setVisible(!blind && !cut);
            for (auto* key : {next, harder, halt}) key->setVisible(blind);
            card.setBounds(32, 494, blind ? 318 : 434, 112);
            card.setVisible(blind || cut);
            card.repaint();
            for (const auto* id : {"lowCut", "highCut"}) {
                auto& knob = *findChildWithID(id);
                knob.setEnabled(!blind);
                dim(knob, !blind);
            }
            for (auto* part : std::initializer_list<juce::Component*> {&slope, &family}) {
                part->setEnabled(!blind);
                dim(*part, !blind);
            }
            matcher->setEnabled(!blind);
            play->setEnabled(!blind);
            monitor.fade(B::hearDelta, blind); // still there, but it is a hint
            repaint(strip);
        }
        const bool held = matching() || blind;
        if (held != note.isVisible() || outputDial->isEnabled() == held) {
            note.setVisible(held);
            outputDial->setEnabled(!held);
            dim(*outputDial, !held);
            outputDial->updateText();
        }
        if (!blind) return;
        const bool answered = round.stage == Round::shown;
        const bool quiet = !answered && scope.silent() && unit.value(B::source) < .5f;
        next->setButtonText(quiet ? "Use noise" : "Next");
        next->setEnabled(answered || quiet);
        if (quiet != std::exchange(lonely, quiet)) card.repaint();
        harder->setButtonText("Level " + String(fx.level.load() + 1));
    }

    // Learn off gives the whole stage to the picture. The controls under it never move.
    void arrange() {
        arranged = true;
        const bool learning = unit.value(B::learn) > .5f, open = learning && ears.isOpen();
        const int edge = 974, drawer = ears.isOpen() ? glass::Drawer::openWidth : glass::Drawer::closedWidth;
        ears.setBounds(edge - drawer, 91, drawer, 360);
        ears.setVisible(learning);
        play->setVisible(learning && !open);
        scope.setBounds(28, 91, open ? 646 : learning ? 902 : 944, 294);
        repaint(stage);
    }
    void setUp(int which) {
        stop();
        if (which == blindLesson) { begin(); return; }
        if (!fx.kept) fx.kept = fx.settings();
        const auto& start = starts[static_cast<size_t>(which)];
        auto values = B::presets.back().values; // Flat
        values[B::match] = 1;
        for (const auto& change : start.changes) if (change.parameter != B::count) values[change.parameter] = change.value;
        for (size_t i = 0; i < B::count; ++i) if (i != B::learn && i != B::source) unit.set(i, values[i], true);
        select(start.band);
        status("Set for this lesson. Start your loop. My settings back, above the picture, undoes it.", 200);
    }
    void putBack() {
        stop();
        if (!fx.kept) return;
        const auto values = *std::exchange(fx.kept, std::nullopt);
        for (size_t i = 0; i < B::count; ++i) if (i != B::learn && i != B::solo) unit.set(i, values[i], true);
        unit.set(B::solo, 0, true);
        status("Your own settings are back.");
        refresh();
    }

    // ---- The blind round

    void begin() {
        if (round.running()) return;
        const auto seed = fx.seed.load();
        dice.seed = seed != 0 ? seed : juce::Time::getMillisecondCounter() * 2654435761u | 1u;
        foundBefore = fx.engine.view.matched.load();
        fx.lend();
        unit.set(B::listen, B::hearOutput, true);
        unit.set(B::solo, 0, true);
        unit.set(B::match, 1, true);
        status("Your equaliser is set aside for the round. Stop brings it back.", 200);
        ask();
    }
    int roll(int sides) { return std::min(sides - 1, static_cast<int>((dice.bipolar() + 1.f) * .5f * static_cast<float>(sides))); }
    void climb(int level) {
        fx.level.store(level);
        fx.right.store(0);
        fx.asked.store(0);
        fx.streak.store(0);
        round.rising = false;
    }
    void ask() {
        if (round.rising) climb(fx.level.load() + 1);
        round.level = fx.level.load();
        const auto& rung = ladder[static_cast<size_t>(round.level)];
        const int previous = round.hz;
        do {
            const float hz = round.level == 0 ? offered[static_cast<size_t>(roll(4))]
                           : round.level == 1 ? 125.f * std::exp2(static_cast<float>(roll(7)))
                                              : 1000.f * std::exp2(static_cast<float>(roll(21) - 10) / 3.f);
            round.hz = juce::roundToInt(hz);
        } while (round.hz == previous);
        round.tenths = 10 * (rung.cut > 0 && roll(2) == 1 ? -rung.cut : rung.boost);
        round.stage = Round::asking;
        send();
        refresh();
    }
    void answer(float hz) {
        const auto& rung = ladder[static_cast<size_t>(round.level)];
        round.guess = round.level == 0 ? Scope::nearest(hz) : hz;
        round.right = std::abs(round.error()) <= rung.within + .01f;
        ++fx.asked;
        if (round.right) { ++fx.right; ++fx.streak; }
        else fx.streak.store(0);
        round.rising = fx.streak.load() >= toRise && round.level + 1 < Plugin::levels;
        round.stage = Round::shown;
        refresh();
    }
    void stop() {
        if (!round.running()) return;
        round.stage = Round::off;
        if (round.rising) climb(fx.level.load() + 1);
        round.tenths = 0;
        send();
        fx.giveBack();
        refresh();
    }
    void send() { fx.post({B::quiz, round.hz, round.tenths}); }
    // A host may reset the engine in the middle of a round. Asking again for the same band changes
    // nothing if it is still there. Only while sound is running, so that messages never pile up.
    void keepAlive() {
        if (!round.running() || ++beat % 15 != 0) return;
        if (const auto now = fx.engine.view.frames.load(); std::exchange(heard, now) != now) send();
    }

    // ---- What is printed on the left-hand row

    void drawChip(Graphics& g, Box a, int band, bool over) const {
        const bool on = band == selected(), in = job(band).cut() || unit.value(job(band).on) > .5f;
        const auto colour = job(band).print;
        g.setColour(shelf);
        g.fillRect(a);
        const auto pill = a.reduced(1.f);
        g.setColour(on ? colour : over ? colour.withAlpha(.22f) : paper);
        g.fillRoundedRectangle(pill, 4.f);
        g.setColour(on ? colour.darker(.2f) : in ? colour.withAlpha(.8f) : rule);
        g.drawRoundedRectangle(pill.reduced(.5f), 4.f, 1.f);
        text(g, a, String(band + 1), type(11.f, 0, true), on ? paper : in ? ink : pencil, middle);
    }
    void cutCard(Graphics& g, Box a) const {
        const int band = selected();
        const float hz = unit.value(job(band).hz);
        const bool low = band == B::cutLow, in = low ? hz > 20.f : hz < 20000.f;
        text(g, a.withHeight(36), in ? hertz(hz) : String("Out of circuit"), type(23.f, 0, true), job(band).print, left);
        const String fall = unit.value(B::slope) > .5f ? "24" : "12";
        const auto way = low ? String("below") : String("above");
        glass::paragraph(&g, a.withTrimmedTop(40), in
            ? "Everything " + way + " this falls away, " + fall + " dB quieter for each octave. Right at " + hertz(hz) + " it is already 3 dB down."
            : "Drag dot " + String(band + 1) + " in from the edge of the picture, or turn its knob, to remove what is " + way + " it.", italic(14.4f), ink);
        text(g, a.withTop(a.getBottom() - 20), "Its knob and Slope are in the next box.", type(11.8f), pencil, left);
    }
    void scoreCard(Graphics& g, Box a) const {
        const bool answered = round.stage == Round::shown;
        const auto title = answered ? String(round.right ? std::abs(round.error()) < .06f ? "Right" : "Close enough" : "Not this one")
                         : lonely ? String("Nothing is playing") : String("Where is it?");
        text(g, a.withHeight(27), title, type(18.f, 0, true), answered && !round.right ? pencil : moss.accent, left);
        const auto rule = answered && round.rising ? "Three in a row. Next goes on to level " + String(round.level + 2) + "."
                        : lonely ? String("Start your track, or press Use noise. It goes back when you stop.")
                                 : words(ladder[static_cast<size_t>(round.level)].rule);
        glass::paragraph(&g, a.withTrimmedTop(30), rule, italic(14.f), ink);
        const auto score = a.withTop(a.getBottom() - 25).withHeight(20);
        const auto tally = String(fx.right.load()) + " of " + String(fx.asked.load()) + " right";
        const auto font = type(12.6f, 0, true);
        text(g, score, tally, font, ink, left);
        const float along = score.getX() + wide(font, tally) + 18.f;
        const auto streak = fx.streak.load();
        text(g, score.withLeft(along), "in a row", type(12.f), pencil, left);
        const float dots = along + wide(type(12.f), "in a row") + 12.f;
        if (streak > toRise) text(g, score.withLeft(dots - 4.f), String(streak), font, ink, left);
        else for (int i = 0; i < toRise; ++i)
            disc(g, {dots + 13.f * static_cast<float>(i), score.getCentreY()}, 4.f, i < streak ? moss.accent : dawn::ui::rule);
    }

    // Reaching for Listen is how anyone would leave Solo, so it does.
    struct Escape final : juce::MouseListener {
        explicit Escape(Plugin& p) : fx(p) {}
        void mouseDown(const juce::MouseEvent&) override { if (fx.value(B::solo) > .5f) fx.set(B::solo, 0, true); }
        Plugin& fx;
    };

    static inline const Rect strip {18, 387, 964, 71};
    Plugin& fx;
    Escape escape {fx};
    Round round;
    dawn::Random dice;
    Scope scope;
    glass::Switch family, monitor, slope;
    glass::Drawer ears;
    Print note, slopeName, card;
    std::array<size_t, B::bands> rows {};
    std::array<Button*, B::bands> ons {};
    std::array<std::unique_ptr<glass::Press>, B::bands> chosen;
    size_t blindRow = 0;
    Slider* outputDial = nullptr;
    Button *study = nullptr, *matcher = nullptr, *noise = nullptr, *play = nullptr, *soloKey = nullptr, *flip = nullptr;
    Button *next = nullptr, *harder = nullptr, *halt = nullptr;
    std::array<float, 5> shown {};
    std::array<float, 2> carded {};
    Round::Stage dressedStage = Round::off;
    int dressed = -1, known = 0, beat = 0;
    uint32_t heard = 0;
    float foundBefore = 0;
    bool arranged = false, lonely = false;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<BandFace>(*this));
}
} // namespace bandglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new bandglass::Plugin(); }
#endif
