#include "Plugin.h"
#include "GlassKit.h"

namespace spyglass {
using namespace dawn::ui;
namespace {
using S = Spyglass;
using Settings = S::Settings;
using Card = Records::Card;
using Stage = Records::Stage;
using Loop = Records::Loop;
using glass::words;
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
constexpr auto middle = Justification::centred;

const Theme plum {Colour(0xff7a3d6b), Colour(0xff241727), Colour(0xff40293f), Colour(0xffdccbd8), Colour(0xffd9b3d6),
                  "a finished record beside your mix",
                  "Switch between Mix and Reference. Click a region under the picture to hear only that part of both."};
// The mix and the reference have one colour each, on glass and in print, and nothing else wears them.
const Colour mixLight = mint, mixPrint {0xff2c776d}, discLight {0xffe9b552}, discPrint {0xff966310};
Colour glassColour() { return plum.recess.darker(.45f); }

// The regions of the gap list have the same edges as the factory ways of listening.
struct Region { const char* name; float low, high; const char* sense; };
constexpr std::array<Region, 6> regions {{
    {"Bottom octave", 20, 80, "the weight of the kick and the lowest bass notes"},
    {"Bass", 60, 250, "the kick, the bass and the low strings of a guitar"},
    {"Low mids", 200, 500, "warmth, and mud when there is too much of it"},
    {"Middle", 500, 2000, "the body of the voice and the guitars"},
    {"Presence", 2000, 6000, "consonants and pick, how far forward the voice stands"},
    {"Air", 6000, 20000, "breath, cymbals and shimmer"}
}};
// Everyday words for places in the spectrum. Rough guides: they shift with the instrument.
struct Word { float at; const char* word; };
constexpr std::array<Word, 9> axisWords {{{31, "rumble"}, {62, "weight"}, {120, "punch"}, {220, "warmth"}, {370, "mud"},
                                      {900, "voice"}, {2700, "presence"}, {4900, "bite"}, {11000, "air"}}};
constexpr float enough = 5.f; // seconds of both before a difference is worth reading

constexpr std::array<glass::Lesson, Plugin::lessonCount> lessons {{
    {"Choose a reference", "A finished record like the one you are making.",
     {"Pick one you know well, from a good file. Press Load, or drop it on the picture.",
      "On its waveform, drag the two brass ends round the loudest chorus.",
      "Loop the loudest part of your own song in the host.",
      "Switch between Mix and Reference a few times."},
     "Two records, equally loud. What still differs is the sound itself."},
    {"Loud is not better", "Loop your chorus, and theirs.",
     {"Match is off. Switch from Mix to Reference. It is probably louder.",
      "Notice what you like about it: the punch, the width, the shine.",
      "Switch Match on, wait a second, and compare again.",
      "What is left is the real difference. The rest was volume."},
     "With Match on, the gap gets smaller and more particular. That part you can work on."},
    {"The bottom octave", "Use headphones or speakers with real bass.",
     {"You are hearing only what is below 80 Hz.",
      "Switch between Mix and Reference. Which is steadier?",
      "Listen for the space between one kick and the next.",
      "Click Bass, under the picture, and compare again."},
     "On most finished records each low note starts and stops cleanly. A long blur is too much."},
    {"Low mids: warmth or mud", "Loop a full chorus.",
     {"This is 200 to 500 Hz and nothing else.",
      "Switch between Mix and Reference. Which is more crowded?",
      "Under the picture: is yours more, or less?",
      "Double-click the picture to hear it all."},
     "Too thick, and several parts are sharing this space. Too little sounds thin and cold."},
    {"Where the voice stands", "Loop a sung line in both.",
     {"This is 2 to 6 kHz: the consonants and the pick.",
      "Switch. Whose words are easier to follow?",
      "Click Middle, under the picture. That is the body of the voice.",
      "Compare again, then double-click the picture to hear everything."},
     "Close voices are strong in both. A voice with body and no edge seems to stand further back."},
    {"Air", "Loop a chorus with cymbals or a breathy voice.",
     {"You are hearing only what is above 6 kHz.",
      "Switch. Is one brighter, or is one only harsher?",
      "Drag the left edge of the window up to about 10 kHz.",
      "An MP3 can be missing the very top. Trust a better file here."},
     "Good air is soft and steady, like breath. Hiss and spit jump out at you."},
    {"How squashed is it", "Loop the loudest chorus of both.",
     {"In Numbers, Peaks is how far the peaks stand above the loudness.",
      "The smaller it is, the more squashed.",
      "Switch, and listen only to the front of each snare or strum.",
      "Decide whether you want theirs, or prefer your own."},
     "Squashed is dense and close. Open has more snap. Neither is wrong."},
    {"Mono and the small speaker", "Loop a chorus with wide parts.",
     {"Both sides are now one. Switch between Mix and Reference.",
      "Set Image to Stereo and back to Mono. What sinks, or disappears?",
      "Choose Small Speaker from the menu at the top.",
      "Can you still follow the tune and the bass line?"},
     "A finished record loses width in mono, but seldom loses a part."},
    {"Sides only", "Loop doubled guitars or a big reverb.",
     {"This is only what differs between left and right.",
      "Switch. What has each record put out here?",
      "Click Bottom octave. In most records it is nearly empty here.",
      "In Numbers, compare Low width."},
     "Reverb, doubles and room. Bass is steadier in the middle, shared by both speakers."},
    {"Write down three, fix one", "Loop your chorus, and theirs.",
     {"Play half a minute. Read the row under the picture.",
      "Click the biggest gaps and listen. Write down three.",
      "Fix one, on the track that causes it.",
      "Press Start again and compare. Then stop for today."},
     "One gap, smaller than it was. A reference is a direction, not a target to hit exactly."}
}};

// A lesson starts from the whole mix in stereo, with Match on and only these changed.
struct Start { float low, high; S::Image image; bool match; };
constexpr std::array<Start, Plugin::lessonCount> starts {{
    {20, 20000, S::stereo, true}, {20, 20000, S::stereo, false}, {20, 80, S::stereo, true}, {200, 500, S::stereo, true},
    {2000, 6000, S::stereo, true}, {6000, 20000, S::stereo, true}, {20, 20000, S::stereo, true}, {20, 20000, S::mono, true},
    {20, 20000, S::side, true}, {20, 20000, S::stereo, true}
}};

float wide(const juce::Font& font, const String& s) { return juce::GlyphArrangement::getStringWidth(font, s); }
String figure(float x) { return (x < -.049f ? words("−") : String()) + String(std::abs(x), 1); }
String clock(double seconds) {
    const int s = juce::roundToInt(std::floor(seconds + .01));
    return String(s / 60) + ":" + String(s % 60).paddedLeft('0', 2);
}
// In a sentence a round number is written as one says it: 2 kHz, not 2.00 kHz.
String spoken(float hz) {
    if (hz < 999.5f) return String(juce::roundToInt(hz)) + " Hz";
    auto s = String(hz * .001f, 2);
    while (s.endsWithChar('0')) s = s.dropLastCharacters(1);
    return s.trimCharactersAtEnd(".") + " kHz";
}
bool atBottom(float hz) { return hz < 20.05f; }
bool atTop(float hz) { return hz > 19990.f; }
String range(float low, float high) {
    if (atBottom(low) && atTop(high)) return "everything";
    if (atBottom(low)) return "below " + spoken(high);
    if (atTop(high)) return "above " + spoken(low);
    const auto from = spoken(low);
    return (high < 999.5f || low > 999.5f ? from.upToFirstOccurrenceOf(" ", false, false) : from) + " to " + spoken(high);
}
bool on(const Settings& s, size_t i) { return s[i] > .5f; }
int choice(const Settings& s, size_t i) { return juce::roundToInt(s[i]); }

// How much more of a region the mix has, at equal loudness whatever Match and its level are
// doing: the averages, less the difference in loudness over the same stretch of time.
struct Gap {
    float db = 0;
    bool known = false;
    bool same() const { return std::abs(db) < .5f; }
    String amount() const { return std::abs(db) > 39.9f ? String("40 dB or more") : String(std::abs(db), 1) + " dB"; }
    String brief() const { return !known ? words("–") : same() ? String("much the same") : amount() + (db > 0 ? " more" : " less"); }
    String full(const Region& r) const {
        return String(r.name) + ": " + (same() ? String("your mix has about the same") : "your mix has " + amount() + (db > 0 ? " more" : " less"));
    }
};
Gap measure(const Plugin& fx, const Region& r) {
    const auto& view = fx.engine.view;
    const float ours = view.mixMeter.integrated.load(), theirs = view.referenceMeter.integrated.load();
    if (fx.records.covered() < enough || ours < -69.f || theirs < -69.f) return {};
    double mix = 1.e-12, disc = 1.e-12;
    for (size_t i = 0; i < S::points; ++i) {
        if (const float hz = S::frequency(i); hz < r.low * .99f || hz > r.high * .99f) continue;
        mix += std::pow(10., static_cast<double>(view.mixAverage[i].load(std::memory_order_relaxed)) * .1);
        disc += std::pow(10., static_cast<double>(view.referenceAverage[i].load(std::memory_order_relaxed)) * .1);
    }
    const float apart = static_cast<float>(10. * std::log10(mix / disc)) + view.matched.load() - (ours - theirs);
    return {std::clamp(apart, -40.f, 40.f), true};
}

// What is being heard, in one line across the top of the glass.
struct Notice {
    enum Kind { plain, bent, bounce };
    Kind kind = plain;
    String says, aside;
    bool disc = false;
    bool operator==(const Notice&) const = default;
};

// ---- The glass

class Scope final : public juce::Component {
public:
    struct Hands { std::function<void()> plainMix, putBack, load, again; };
    Scope(Plugin& p, const std::array<Card, S::slots>& shelf, Hands callbacks) : fx(p), cards(shelf), hands(std::move(callbacks)) {
        setTitle("X-ray");
        setComponentID("scope");
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        for (auto* curve : {&mix, &disc, &mixCalm, &discCalm}) curve->fill(floor);
        const auto dress = [this](juce::TextButton& key, const char* id, const char* tip, const std::function<void()>& act, Style style) {
            key.setComponentID(id);
            key.setTitle(key.getButtonText());
            key.getProperties().set("dawnDark", style != Style::paperKey);
            key.getProperties().set("dawnStyle", int(style));
            key.setWantsKeyboardFocus(false);
            key.setMouseClickGrabsKeyboardFocus(false);
            glass::explain(key, tip);
            key.onClick = act;
            addChildComponent(key);
        };
        dress(plainMix, "plainMix", "Listen to Mix, Window off, Image to Stereo: your mix exactly as it comes in.", hands.plainMix, Style::paperKey);
        dress(putBack, "putBack", "Return the controls to where they were before the first lesson moved them.", hands.putBack, Style::key);
        dress(invite, "invite", "Choose a finished record from your own files. You can also drop one here.", hands.load, Style::beacon);
        dress(again, "again", "Forget the averages and the numbers, and start measuring again.", hands.again, Style::key);
        again.setVisible(true);
        for (size_t i = 0; i < regions.size(); ++i) {
            auto cell = std::make_unique<glass::Press>(regions[i].name, "region" + String(static_cast<int>(i) + 1),
                [this, i](Graphics& g, Box a, bool over, bool) { drawCell(g, a, i, over); });
            cell->onClick = [this, i] { hear(i); };
            addAndMakeVisible(*cell);
            cells[i] = std::move(cell);
        }
        explainCells();
        point(none);
    }
    ~Scope() override { release(); }

    // Runs on every frame. The lines rise quickly and settle slowly, so they can be read while they move.
    void animate() {
        const auto& view = fx.engine.view;
        const auto count = view.frames.load();
        idle = count == std::exchange(frames, count) ? idle + 1 : 0;
        // A host that stops running the plug-in leaves its last spectrum behind. Let it sink.
        const bool stopped = idle > 14;
        bool moved = false;
        const auto ease = [&](float& level, float target, float up, float down) {
            const float next = level + (target > level ? up : down) * (target - level);
            moved = moved || (std::abs(next - level) > .02f && std::max(next, level) > bottomLevel - 1.f);
            level = std::abs(target - next) < .02f ? target : next;
        };
        for (size_t i = 0; i < S::points; ++i) {
            ease(mix[i], stopped ? floor : view.mix[i].load(std::memory_order_relaxed), .24f, .07f);
            ease(disc[i], stopped ? floor : view.reference[i].load(std::memory_order_relaxed), .24f, .07f);
            ease(mixCalm[i], view.mixAverage[i].load(std::memory_order_relaxed), .12f, .12f);
            ease(discCalm[i], view.referenceAverage[i].load(std::memory_order_relaxed), .12f, .12f);
        }
        if (moved) repaint(solid().reduced(1) - getPosition());
    }
    void refresh(const Settings& next, const Notice& notice, bool lessonOpen) {
        const auto& card = cards[static_cast<size_t>(choice(next, S::slot))];
        std::array<Gap, regions.size()> found;
        for (size_t i = 0; i < regions.size(); ++i) {
            found[i] = measure(fx, regions[i]);
            found[i].db = std::round(found[i].db * 10.f) * .1f;
        }
        const int seconds = static_cast<int>(fx.records.covered());
        const bool asks = card.stage == Stage::empty || card.stage == Stage::missing;
        const auto call = card.stage == Stage::missing ? "Find it" : "Load a reference";
        const auto asking = !asks ? String() : card.stage == Stage::missing ? "Missing: " + card.name
            : lessonOpen ? String("Every lesson needs a reference. Load a finished record you admire, or drop one here.")
                         : String("Load a finished record you admire, or drop one here.");
        const bool fresh = next != now || notice != heard || seconds != covered || asking != invitation
            || !std::equal(found.begin(), found.end(), gaps.begin(), [](const Gap& a, const Gap& b) { return a.known == b.known && std::abs(a.db - b.db) < .01f; });
        if (!fresh) return;
        now = next;
        heard = notice;
        setDescription(notice.says); // the line is drawn, so a screen reader gets its words here
        covered = seconds;
        gaps = found;
        invitation = asking;
        plainMix.setVisible(notice.kind == Notice::bent);
        invite.setVisible(asks);
        invite.setButtonText(call);
        explainCells();
        repaint();
    }
    void offerReturn(bool show) { putBack.setVisible(show); }
    void welcome(bool drop) { if (std::exchange(dropping, drop) != drop) repaint(); }
    const std::array<Gap, regions.size()>& differences() const { return gaps; }
    // Always painted solid, clear of the rounded corners.
    Rect solid() const { return getBounds().withTrimmedTop(juce::roundToInt(headingHeight)).reduced(6, 1); }

    void resized() override {
        const int w = getWidth(), h = getHeight();
        plainMix.setBounds(w - 140, juce::roundToInt(headingHeight) + 2, 134, 22);
        putBack.setBounds(w - 364, 0, 146, 20);
        const auto centre = plot().getCentre().toInt();
        invite.setBounds(Rect(0, 0, 156, 32).withCentre(centre.translated(0, 18)));
        again.setBounds(w - 106, h - 28, 100, 24);
        const int each = (w - 6 - 110) / static_cast<int>(cells.size());
        for (size_t i = 0; i < cells.size(); ++i)
            cells[i]->setBounds(5 + each * static_cast<int>(i), h - juce::roundToInt(rowHeight) + 2, each, juce::roundToInt(rowHeight) - 4);
    }

    enum Part { none, lowEdge, highEdge, body };
    void mouseMove(const juce::MouseEvent& e) override { point(find(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { point(none); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        held = find(e.position);
        point(held);
        last = e.position;
        at = {x(now[S::windowLow]), x(now[S::windowHigh])};
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        // A click that wobbles by a pixel is still a click, and writes nothing to the host.
        if (held == none || (!dragging && e.position.getDistanceFrom(last) < 2.f)) return;
        const float by = (e.position.x - last.x) * (e.mods.isShiftDown() ? .2f : 1.f);
        last = e.position;
        const auto area = plot();
        if (!std::exchange(dragging, true) && !on(now, S::window)) hold(S::window, 1.f);
        if (held == body) {
            const float move = std::clamp(by, area.getX() - at.x, area.getRight() - at.y);
            at += Point(move, move);
            hold(S::windowLow, frequency(at.x));
            hold(S::windowHigh, frequency(at.y));
        } else if (held == lowEdge) {
            at.x += by;
            hold(S::windowLow, std::min(frequency(at.x), fx.value(S::windowHigh) / narrowest));
        } else {
            at.y += by;
            hold(S::windowHigh, std::max(frequency(at.y), fx.value(S::windowLow) * narrowest));
        }
    }
    void mouseUp(const juce::MouseEvent&) override { release(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (!inPlot(e.position)) return;
        release();
        fx.set(S::window, on(fx.settings(), S::window) ? 0.f : 1.f, true);
    }

    void paint(Graphics& g) override {
        const auto pane = screen(), area = plot();
        if (g.clipRegionIntersects({0, 0, getWidth(), juce::roundToInt(headingHeight)})) heading(g);
        g.setColour(glassColour());
        g.fillRoundedRectangle(pane, 5.f);
        grid(g, area);
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(area.withTop(pane.getY() + 1.f).expanded(1.f, 0).toNearestInt());
            const bool theirs = heard.disc;
            shape(g, discCalm, discLight, theirs ? 1.f : .62f, area);
            shape(g, mixCalm, mixLight, theirs ? .62f : 1.f, area);
            const auto live = [&](const Levels& levels, Colour colour, bool front) {
                Path path;
                follow(path, levels, area);
                g.setColour(colour.withAlpha(front ? .95f : .5f));
                g.strokePath(path, juce::PathStrokeType(front ? 1.5f : 1.1f));
            };
            live(theirs ? mix : disc, theirs ? mixLight : discLight, false);
            live(theirs ? disc : mix, theirs ? discLight : mixLight, true);
            window(g, area);
        }
        edges(g, area);
        scales(g, area);
        bar(g);
        row(g);
        if (invitation.isNotEmpty() || dropping) invitationCard(g, area);
        g.setColour(plum.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f), 5.f, 1.f);
    }

    // The picture's own scale, for whatever has to find a place on it.
    float x(float hz) const { return plot().getX() + plot().getWidth() * std::log(std::clamp(hz, 20.f, 20000.f) / 20.f) / std::log(1000.f); }

private:
    using Levels = std::array<float, S::points>;
    static constexpr float headingHeight = 22.f, barHeight = 26.f, rowHeight = 53.f;
    static constexpr float floor = -120.f, topLevel = -14.f, bottomLevel = -80.f, narrowest = 1.12f;
    bool learning() const { return on(now, S::learn); }
    Box screen() const { return getLocalBounds().toFloat().withTrimmedTop(headingHeight); }
    Box plot() const {
        return screen().withTrimmedLeft(35.f).withTrimmedRight(16.f).withTrimmedTop(barHeight + 9.f)
                       .withTrimmedBottom(rowHeight + (fx.value(S::learn) > .5f ? 32.f : 18.f));
    }
    float frequency(float px) const {
        return std::clamp(20.f * std::exp((px - plot().getX()) / plot().getWidth() * std::log(1000.f)), 20.f, 20000.f);
    }
    bool inPlot(Point p) const { return plot().expanded(9.f, 8.f).contains(p); }
    Part find(Point p) const {
        if (!inPlot(p)) return none;
        const float a = std::abs(p.x - x(now[S::windowLow])), b = std::abs(p.x - x(now[S::windowHigh]));
        if (std::min(a, b) < 9.f) return a < b ? lowEdge : highEdge;
        return on(now, S::window) && p.x > x(now[S::windowLow]) && p.x < x(now[S::windowHigh]) ? body : none;
    }
    void point(Part part) {
        if (part == hover && getProperties().contains("help")) return;
        hover = part;
        setMouseCursor(part == lowEdge || part == highEdge ? juce::MouseCursor::LeftRightResizeCursor
                       : part == body ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        getProperties().set("help", part == lowEdge ? "Drag to choose the lowest sound you hear. Shift for fine moves. Double-click the picture for Window on and off."
            : part == highEdge ? "Drag to choose the highest sound you hear. Shift for fine moves. Double-click the picture for Window on and off."
            : part == body ? "Drag to slide the window. Double-click to hear everything again."
                           : "Drag in from either side to hear only part of the sound. Double-click switches Window on and off.");
        repaint();
    }
    // Opens a host gesture the first time a drag touches a control, and keeps it until the hand lets go.
    void hold(size_t parameter, float value) {
        if (std::find(open.begin(), open.end(), parameter) == open.end()) {
            open.push_back(parameter);
            fx.parameter(parameter).beginChangeGesture();
        }
        const auto& spec = S::controls[parameter];
        fx.set(parameter, std::clamp(value, spec.low, spec.high), false);
    }
    void release() {
        for (const auto parameter : open) fx.parameter(parameter).endChangeGesture();
        open.clear();
        held = none;
        dragging = false;
    }
    bool chosen(size_t i) const {
        return on(now, S::window) && std::abs(now[S::windowLow] / regions[i].low - 1.f) < .01f && std::abs(now[S::windowHigh] / regions[i].high - 1.f) < .01f;
    }
    // Seeing a gap and hearing it are one move. A second click on the same region opens up again.
    void hear(size_t i) {
        if (chosen(i)) { fx.set(S::window, 0, true); return; }
        fx.set(S::windowLow, regions[i].low, true);
        fx.set(S::windowHigh, regions[i].high, true);
        fx.set(S::window, 1, true);
    }
    void explainCells() {
        for (size_t i = 0; i < cells.size(); ++i) {
            const auto& r = regions[i];
            glass::explain(*cells[i], gaps[i].known ? gaps[i].full(r) + ". Click to " + (chosen(i) ? "hear everything again." : "hear only this in both.")
                : String(r.name) + ", " + range(r.low, r.high) + ": " + r.sense + ". Click to hear only this.");
        }
    }

    // Through the midpoints, so the picture has no corners the ear would not hear.
    void follow(Path& path, const Levels& levels, Box area) const {
        const auto p = [&](size_t i) {
            const float y = area.getBottom() + 2.f - (levels[i] - bottomLevel) / (topLevel - bottomLevel) * area.getHeight();
            return Point {x(S::frequency(i)), std::min(y, area.getBottom() + 3.f)};
        };
        path.startNewSubPath(area.getX() - 2.f, p(0).y);
        for (size_t i = 0; i + 1 < S::points; ++i) path.quadraticTo(p(i), (p(i) + p(i + 1)) * .5f);
        path.lineTo(p(S::points - 1));
        path.lineTo(area.getRight() + 2.f, p(S::points - 1).y);
    }
    void shape(Graphics& g, const Levels& levels, Colour colour, float strength, Box area) const {
        Path line;
        follow(line, levels, area);
        g.setColour(colour.withAlpha(.42f * strength));
        g.strokePath(line, juce::PathStrokeType(3.2f, juce::PathStrokeType::curved));
        line.lineTo(area.getRight() + 2.f, area.getBottom() + 4.f);
        line.lineTo(area.getX() - 2.f, area.getBottom() + 4.f);
        line.closeSubPath();
        g.setGradientFill({colour.withAlpha(.26f * strength), 0, area.getY(), colour.withAlpha(.08f * strength), 0, area.getBottom(), false});
        g.fillPath(line);
    }
    // Whatever is not being heard is dark.
    void window(Graphics& g, Box area) const {
        if (!on(now, S::window)) return;
        const float a = x(now[S::windowLow]), b = x(now[S::windowHigh]);
        g.setColour(glassColour().withAlpha(.8f));
        g.fillRect(Box::leftTopRightBottom(area.getX() - 2.f, area.getY() - 9.f, a, area.getBottom() + 1.f));
        g.fillRect(Box::leftTopRightBottom(b, area.getY() - 9.f, area.getRight() + 2.f, area.getBottom() + 1.f));
        g.setColour(plum.signal.withAlpha(hover == body ? .13f : .08f));
        g.fillRect(Box::leftTopRightBottom(a, area.getY() - 9.f, b, area.getBottom()));
    }
    void edges(Graphics& g, Box area) const {
        const bool lit = on(now, S::window);
        for (const auto part : {lowEdge, highEdge}) {
            const float px = x(now[part == lowEdge ? S::windowLow : S::windowHigh]);
            const bool near = hover == part || held == part;
            const auto colour = plum.signal.withAlpha(near ? 1.f : lit ? .9f : .38f);
            line(g, {px, area.getY() - 8.f}, {px, area.getBottom()}, colour, near ? 2.f : 1.3f);
            const auto grip = Box(9.f, 22.f).withCentre({px, area.getCentreY()});
            g.setColour(glassColour());
            g.fillRoundedRectangle(grip.expanded(1.5f), 4.f);
            g.setColour(colour);
            g.fillRoundedRectangle(grip, 3.f);
            for (const float dx : {-1.5f, 1.5f}) line(g, {px + dx, grip.getY() + 6.f}, {px + dx, grip.getBottom() - 6.f}, glassColour().withAlpha(.7f));
        }
        if (!lit && held == none) return;
        const auto s = range(now[S::windowLow], now[S::windowHigh]);
        const auto font = type(11.4f, 0, true);
        const float w = wide(font, s) + 14.f, mid = .5f * (x(now[S::windowLow]) + x(now[S::windowHigh]));
        const Box box {std::clamp(mid - w * .5f, area.getX(), area.getRight() - w), area.getY() - 4.f, w, 17.f};
        g.setColour(glassColour().withAlpha(.86f));
        g.fillRoundedRectangle(box, 4.f);
        text(g, box, s, font, plum.signal, middle);
    }
    void grid(Graphics& g, Box area) const {
        const glass::Axis scale {area.getY(), area.getBottom(), topLevel, bottomLevel};
        for (int db = -20; db >= -70; db -= 10)
            line(g, {area.getX(), scale.y(float(db))}, {area.getRight(), scale.y(float(db))}, plum.light.withAlpha(.08f));
        for (const float hz : {50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f}) {
            const bool decade = hz > 99.f && (hz < 101.f || (hz > 999.f && hz < 1001.f) || hz > 9999.f);
            line(g, {x(hz), area.getY()}, {x(hz), area.getBottom()}, plum.light.withAlpha(decade ? .16f : .08f));
        }
    }
    void scales(Graphics& g, Box area) const {
        const glass::Axis scale {area.getY(), area.getBottom(), topLevel, bottomLevel};
        for (const int db : {-20, -40, -60})
            text(g, {2.f, scale.y(float(db)) - 7.f, 27.f, 14.f}, words("−") + String(-db), type(10.f), plum.light.withAlpha(.85f), right);
        text(g, {2.f, area.getBottom() - 10.f, 27.f, 14.f}, "dB", italic(11.4f), plum.light.withAlpha(.85f), right);
        const float under = area.getBottom() + (learning() ? 16.f : 2.f);
        for (const auto& [hz, name] : std::array<std::pair<float, const char*>, 10> {{{20.f, "20"}, {50.f, "50"}, {100.f, "100 Hz"},
                 {200.f, "200"}, {500.f, "500"}, {1000.f, "1 kHz"}, {2000.f, "2"}, {5000.f, "5"}, {10000.f, "10 kHz"}, {20000.f, "20"}}})
            text(g, Box(46.f, 14.f).withCentre({x(hz), under + 7.f}), name, type(10.f), plum.light.withAlpha(.85f), middle);
        if (!learning()) return;
        for (const auto& z : axisWords)
            text(g, Box(64.f, 15.f).withCentre({x(z.at), area.getBottom() + 9.f}), z.word, italic(12.4f), plum.signal, middle);
    }
    void heading(Graphics& g) const {
        float along = 1.f;
        const auto key = [&](const String& name, Colour colour, float thick) {
            g.setColour(colour);
            g.fillRoundedRectangle(Box(11.f, thick).withCentre({along + 5.5f, 9.f}), 1.5f);
            const auto length = wide(type(9.6f, .126f, true), name.toUpperCase()) + 4.f;
            small(g, {along + 16.f, 0, length, 18}, name, plum.light, left, 9.6f);
            along += length + 27.f;
        };
        key("Mix", mixLight, 9.f);
        key("Reference", discLight, 9.f);
        text(g, {along - 3.f, 0, 80, 18}, "wide: average", italic(12.f), plum.light.withAlpha(.85f), left);
        text(g, {float(getWidth()) - 214.f, 0, 212, 18}, "A real-time bounce records what you hear", italic(12.f), plum.light, right);
    }
    void bar(Graphics& g) const {
        const auto lane = screen().withHeight(barHeight);
        const bool bent = heard.kind == Notice::bent, away = heard.kind == Notice::bounce;
        Path form;
        form.addRoundedRectangle(lane.getX(), lane.getY(), lane.getWidth(), lane.getHeight(), 5.f, 5.f, true, true, false, false);
        const auto colour = bent ? (heard.disc ? discLight : plum.signal) : plum.recess.interpolatedWith(plum.accent, away ? .5f : .16f);
        g.setColour(colour);
        g.fillPath(form);
        const auto font = type(12.6f, 0, true);
        disc0(g, {lane.getX() + 14.f, lane.getCentreY()}, bent ? glassColour() : mixLight);
        text(g, lane.withTrimmedLeft(25.f).withTrimmedRight(bent ? 144.f : 8.f), heard.says, font, bent ? glassColour() : ivory, left);
        if (!bent && heard.aside.isNotEmpty()) text(g, lane.withTrimmedRight(10.f), heard.aside, italic(12.6f), discLight, right);
    }
    static void disc0(Graphics& g, Point p, Colour colour) { dawn::ui::disc(g, p, 3.8f, colour); }

    // Under the picture: what the mix has more or less of, region by region.
    void row(Graphics& g) const {
        const auto pane = screen();
        const auto lane = pane.withTop(pane.getBottom() - rowHeight);
        Path form;
        form.addRoundedRectangle(lane.getX(), lane.getY(), lane.getWidth(), lane.getHeight(), 5.f, 5.f, false, false, true, true);
        g.setColour(plum.recess.interpolatedWith(plum.accent, .13f));
        g.fillPath(form);
        line(g, lane.getTopLeft(), lane.getTopRight(), plum.light.withAlpha(.18f));
        const Box note {float(again.getX()) - 4.f, lane.getY() + 5.f, float(again.getWidth()) + 8.f, 17.f};
        text(g, note, covered <= 0 ? String("not yet") : (roomy() ? "over " : "in your mix, ") + (covered < 100 ? String(covered) + " s" : clock(covered)), italic(12.f), plum.light, middle);
        if (gaps[0].known) return;
        const auto across = Box::leftTopRightBottom(float(cells.front()->getX()), lane.getY() + 22.f, float(cells.back()->getRight()), lane.getBottom() - 4.f);
        text(g, across, covered > 0 ? "Measuring. A few more seconds of both." : "Play both for a few seconds to see where your mix has more, and where less.", italic(13.f), plum.light, middle);
    }
    void drawCell(Graphics& g, Box a, size_t i, bool over) const {
        const bool lit = chosen(i);
        const auto& gap = gaps[i];
        if (lit || over) {
            g.setColour(plum.signal.withAlpha(lit ? .2f : .1f));
            g.fillRoundedRectangle(a.reduced(1.5f, 0), 4.f);
        }
        if (lit) { g.setColour(plum.signal.withAlpha(.8f)); g.drawRoundedRectangle(a.reduced(2.f, .5f), 4.f, 1.f); }
        if (i > 0) line(g, {a.getX(), a.getY() + 6.f}, {a.getX(), a.getBottom() - 6.f}, plum.light.withAlpha(.14f));
        text(g, a.withTrimmedTop(3.f).withHeight(14.f), regions[i].name, type(11.6f, 0, true), lit || over ? ivory : plum.light, middle);
        if (!gap.known) return;
        const auto colour = gap.same() ? plum.light : gap.db > 0 ? mixLight : discLight;
        const Box track = Box(std::min(92.f, a.getWidth() - 16.f), 5.f).withCentre({a.getCentreX(), a.getY() + 23.5f});
        g.setColour(glassColour().withAlpha(.8f));
        g.fillRoundedRectangle(track, 2.5f);
        const float reach = std::clamp(gap.db / 12.f, -1.f, 1.f) * track.getWidth() * .5f;
        g.setColour(colour);
        g.fillRect(Box(std::abs(reach), 5.f).withPosition(track.getCentreX() + std::min(0.f, reach), track.getY()));
        line(g, {track.getCentreX(), track.getY() - 2.f}, {track.getCentreX(), track.getBottom() + 2.f}, ivory.withAlpha(.8f), 1.2f);
        const auto font = type(11.8f, 0, true);
        text(g, a.withTop(a.getBottom() - 18.f).withHeight(15.f), roomy() && !gap.same() ? "your mix: " + gap.brief() : gap.brief(), font, colour, middle);
    }
    // With the notebook open the cells only have room for the amount, and whose it is stands at the end of the row.
    bool roomy() const { return cells.front()->getWidth() > 124; }
    void invitationCard(Graphics& g, Box area) const {
        const auto s = dropping ? String("Let go to load it here.") : invitation;
        const auto box = area.withSizeKeepingCentre(std::min(560.f, area.getWidth() - 40.f), 106.f);
        g.setColour(plum.middle);
        g.fillRoundedRectangle(box, 7.f);
        g.setColour(dropping ? discLight : plum.light.withAlpha(.35f));
        g.drawRoundedRectangle(box.reduced(.5f), 7.f, dropping ? 2.f : 1.f);
        text(g, box.withHeight(46.f).translated(0, dropping ? 28.f : 5.f), s, italic(16.f), ivory, middle);
    }

    Plugin& fx;
    const std::array<Card, S::slots>& cards;
    const Hands hands;
    juce::TextButton plainMix {"Back to my mix"}, putBack {"My settings back"}, invite {"Load a reference"}, again {"Start again"};
    std::array<std::unique_ptr<glass::Press>, regions.size()> cells;
    std::array<Gap, regions.size()> gaps {};
    Levels mix {}, disc {}, mixCalm {}, discCalm {};
    Settings now {};
    Notice heard;
    String invitation;
    std::vector<size_t> open; // controls with a host gesture in progress
    uint32_t frames = 0;
    int idle = 0, covered = -1;
    Part hover = none, held = none;
    Point last, at; // `at` holds the two edges of the window, in pixels, while one is dragged
    bool dragging = false, dropping = false;
};

// ---- The one switch that matters most

class Pair final : public juce::Component {
public:
    explicit Pair(Plugin& p) : link(p.parameter(S::listen), [this](float v) { current = juce::roundToInt(v); follow(); }) {
        setTitle("Listen");
        setComponentID("listen");
        glass::explain(*this, S::controls[S::listen].tip);
        for (int i = 0; i < 2; ++i) {
            const String name = i == 0 ? "Mix" : "Reference";
            auto key = std::make_unique<glass::Press>("Listen: " + name, name, [this, i, name](Graphics& g, Box a, bool over, bool down) {
                const bool lit = current == i;
                const auto colour = i == 0 ? mixLight : discLight;
                const auto in = a.reduced(1.5f);
                if (lit) glow(g, in.getCentre(), in.getWidth() * .5f, colour.withAlpha(.2f));
                g.setColour(lit ? colour : colour.withAlpha(down ? .24f : over ? .16f : .07f));
                g.fillRoundedRectangle(in, 6.f);
                small(g, a, name, lit ? glassColour() : colour, middle, 14.f);
            });
            key->onClick = [this, i] { link.setValueAsCompleteGesture(static_cast<float>(i)); };
            glass::explain(*key, i == 0 ? "Hear your own mix." : "Hear the reference record, as loud as your mix while Match is on.");
            addAndMakeVisible(*key);
            keys[static_cast<size_t>(i)] = std::move(key);
        }
        link.sendInitialUpdate();
    }
    int selected() const { return current; }
    void resized() override {
        const int split = getWidth() * 43 / 100;
        keys[0]->setBounds(3, 3, split - 3, getHeight() - 6);
        keys[1]->setBounds(split, 3, getWidth() - split - 3, getHeight() - 6);
    }
    void paint(Graphics& g) override {
        const auto a = getLocalBounds().toFloat().reduced(.5f);
        g.setColour(glassColour());
        g.fillRoundedRectangle(a, 8.f);
        g.setColour(plum.light.withAlpha(.3f));
        g.drawRoundedRectangle(a, 8.f, 1.f);
    }
private:
    void follow() {
        for (size_t i = 0; i < keys.size(); ++i) keys[i]->setToggleState(static_cast<int>(i) == current, juce::dontSendNotification);
        repaint();
    }
    std::array<std::unique_ptr<glass::Press>, 2> keys;
    int current = 0;
    juce::ParameterAttachment link;
};

// ---- The chosen record, end to end

class Reel final : public juce::Component {
public:
    std::function<void()> onAsk; // pressed with nothing to show
    explicit Reel(Plugin& p) : fx(p) {
        setTitle("Waveform and loop");
        setComponentID("reel");
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        point(none);
    }
    void refresh(const Card& next, size_t which, bool fresh) {
        const auto head = fx.engine.view.position[which].load();
        const auto rate = static_cast<double>(fx.getSampleRate() > 0 ? fx.getSampleRate() : 48000.);
        const float now = next.seconds > 0 ? x(static_cast<double>(head) / rate, next.seconds) : 0.f;
        if (fresh || which != slot) {
            if (which != slot) { held = none; dragging = false; }
            card = next;
            slot = which;
            if (held == none) loop = shown(card);
            point(hover, true);
            repaint();
        }
        if (std::abs(now - playhead) > .4f) { playhead = now; repaint(); }
    }
    Loop looping() const { return loop; }
    bool moving() const { return dragging; }

    void mouseMove(const juce::MouseEvent& e) override { point(find(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { point(none); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || card.stage != Stage::ready) return;
        held = find(e.position);
        last = first = e.position;
        at = x(held == start ? loop.from : loop.to, card.seconds);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (held == none || (!dragging && e.position.getDistanceFrom(first) < 3.f)) return;
        dragging = true;
        const float by = (e.position.x - last.x) * (e.mods.isShiftDown() ? .2f : 1.f);
        last = e.position;
        const double least = std::min(.5, card.seconds * .5);
        if (held == wave) {
            // A new loop, drawn from where the hand went down to where it is now.
            const double a = seconds(first.x), b = seconds(e.position.x);
            loop = {std::min(a, b), std::max(a, b)};
            if (loop.to - loop.from < least) return;
        } else {
            at += by;
            if (held == start) loop.from = std::clamp(seconds(at), 0., loop.to - least);
            else loop.to = std::clamp(seconds(at), loop.from + least, card.seconds);
        }
        fx.records.setLoop(slot, asked(), false);
        repaint();
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (card.stage != Stage::ready) {
            if (card.stage != Stage::loading && !e.mods.isPopupMenu() && getLocalBounds().toFloat().contains(e.position) && onAsk) onAsk();
            return;
        }
        if (dragging) {
            if (loop.to - loop.from < std::min(.5, card.seconds * .5)) loop = shown(card);
            finish();
        } else if (held == wave) fx.records.seek(slot, std::clamp(seconds(e.position.x), loop.from, loop.to));
        held = none;
        dragging = false;
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent&) override {
        if (card.stage != Stage::ready) return;
        loop = {0, card.seconds};
        held = none;
        finish();
    }

    void paint(Graphics& g) override {
        const auto a = getLocalBounds().toFloat();
        g.setColour(glassColour());
        g.fillRoundedRectangle(a, 5.f);
        const auto area = lane();
        const auto top = a.withHeight(17.f).reduced(8.f, 0).translated(0, 1.f);
        const bool ready = card.stage == Stage::ready && card.overview != nullptr;
        if (!ready) {
            const auto s = card.stage == Stage::loading ? words("Loading ") + card.name + words("…") : card.stage == Stage::missing ? "Missing: " + card.name
                : String("Click here, or drop a record, to load one");
            text(g, a.reduced(10.f, 0).translated(0, card.note.isEmpty() ? 0.f : -9.f), s, italic(14.f), hover == none ? plum.light : ivory, middle);
            if (card.note.isNotEmpty()) text(g, a.reduced(8.f, 0).translated(0, 12.f), card.note, type(10.8f), coral.brighter(.3f), middle);
            return;
        }
        text(g, top.withTrimmedRight(40.f), card.note.isEmpty() ? card.name : card.note, type(11.2f, 0, true), card.note.isEmpty() ? discLight : coral.brighter(.3f), left);
        text(g, top, clock(card.seconds), type(11.2f), plum.light, right);
        const float from = x(loop.from, card.seconds), to = x(loop.to, card.seconds), mid = area.getCentreY(), half = area.getHeight() * .5f;
        g.setColour(plum.light.withAlpha(.07f));
        g.fillRect(Box::leftTopRightBottom(from, area.getY(), to, area.getBottom()));
        const auto& shape = *card.overview;
        juce::RectangleList<float> tips, bodies;
        std::array<juce::RectangleList<float>, 2> quiet;
        const float step = area.getWidth() / static_cast<float>(Records::Overview::bins);
        for (size_t i = 0; i < Records::Overview::bins; ++i) {
            const float px = area.getX() + step * static_cast<float>(i);
            const bool in = px + step > from && px < to;
            const auto bar = [&](float level) { const float h = std::max(.5f, half * std::min(1.f, level)); return Box(px, mid - h, step + .05f, 2.f * h); };
            (in ? tips : quiet[0]).addWithoutMerging(bar(shape.peak[i]));
            (in ? bodies : quiet[1]).addWithoutMerging(bar(shape.body[i] * 1.5f));
        }
        g.setColour(discLight.withAlpha(.13f)); g.fillRectList(quiet[0]);
        g.setColour(discLight.withAlpha(.2f)); g.fillRectList(quiet[1]);
        g.setColour(discLight.withAlpha(.38f)); g.fillRectList(tips);
        g.setColour(discLight.withAlpha(.95f)); g.fillRectList(bodies);
        for (const auto part : {start, finishEdge}) {
            const float px = part == start ? from : to;
            const bool near = hover == part || held == part;
            line(g, {px, area.getY() - 1.f}, {px, area.getBottom() + 1.f}, near ? ivory : discLight, 1.6f);
            Path flag;
            const float way = part == start ? 7.f : -7.f;
            flag.addTriangle({px, area.getY() - 2.f}, {px + way, area.getY() - 2.f}, {px, area.getY() + 7.f});
            flag.addTriangle({px, area.getBottom() + 2.f}, {px + way, area.getBottom() + 2.f}, {px, area.getBottom() - 7.f});
            g.setColour(near ? ivory : discLight.brighter(.2f));
            g.fillPath(flag);
        }
        line(g, {playhead, area.getY()}, {playhead, area.getBottom()}, ivory, 1.5f);
    }

    float x(double time, double length) const { return lane().getX() + lane().getWidth() * static_cast<float>(std::clamp(time / std::max(.001, length), 0., 1.)); }

private:
    enum Part { none, start, finishEdge, wave };
    Box lane() const { return getLocalBounds().toFloat().reduced(9.f, 0).withTrimmedTop(20.f).withTrimmedBottom(5.f); }
    double seconds(float px) const { return std::clamp(static_cast<double>((px - lane().getX()) / lane().getWidth()), 0., 1.) * card.seconds; }
    static Loop shown(const Card& c) { return c.loop.whole() ? Loop {0, c.seconds} : c.loop; }
    // The full length is stored as no loop at all, so it stays the full length whatever happens to the file.
    Loop asked() const { return loop.from < .02 && loop.to > card.seconds - .02 ? Loop {} : loop; }
    void finish() {
        fx.records.setLoop(slot, asked(), true);
        fx.updateHostDisplay(juce::AudioProcessor::ChangeDetails {}.withNonParameterStateChanged(true));
        repaint();
    }
    Part find(Point p) const {
        if (card.stage != Stage::ready) return wave;
        const float a = std::abs(p.x - x(loop.from, card.seconds)), b = std::abs(p.x - x(loop.to, card.seconds));
        if (std::min(a, b) < 8.f) return a < b ? start : finishEdge;
        return wave;
    }
    void point(Part part, bool force = false) {
        if (part == hover && !force && getProperties().contains("help")) return;
        hover = part;
        const bool ready = card.stage == Stage::ready;
        setMouseCursor(!ready ? juce::MouseCursor::PointingHandCursor
                       : part == start || part == finishEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        glass::explain(*this, card.stage == Stage::missing ? "This file has moved or been renamed. Click to find it: " + card.path
            : !ready ? String("Choose a finished record from your own files. WAV, AIFF, FLAC, MP3 and M4A all work.")
            : part == start || part == finishEdge ? String("Drag to set where the loop starts and ends. Shift for fine moves. Double-click for the whole record.")
                                                  : String("Click to play from here. Drag across to loop a stretch. Double-click for the whole record."));
        repaint();
    }

    Plugin& fx;
    Card card;
    Loop loop;
    size_t slot = 0;
    Part hover = none, held = none;
    Point first, last;
    float at = 0, playhead = 0;
    bool dragging = false;
};

// ---- The numbers, side by side, each with its verdict

class Numbers final : public juce::Component {
public:
    Numbers() {
        setTitle("Numbers");
        setComponentID("numbers");
        point(-1);
    }
    struct Reading {
        bool known = false;
        float loudness = 0, crest = 0, width = 0, lowWidth = 0, correlation = 1;
    };
    void refresh(Reading ours, Reading theirs) {
        std::array<Line, rows> next;
        const auto say = [&](size_t i, const char* name, float a, float b, bool level, const auto& verdict) {
            const auto print = [&](const Reading& r, float v) { return !r.known ? words("–") : level && v < -39.5f ? String("mono") : figure(v); };
            next[i] = {name, print(ours, a), print(theirs, b), ours.known && theirs.known ? verdict(a - b) : String()};
        };
        const auto step = [](float d, float same, const char* more, const char* less, const char* neither) {
            return std::abs(d) < same ? String(neither) : (std::abs(d) > 30.f ? String("far") : String(std::abs(d), 1) + " dB") + " " + (d > 0 ? more : less);
        };
        say(0, "Loudness", ours.loudness, theirs.loudness, false, [&](float d) { return step(d, .5f, "louder", "quieter", "equally loud"); });
        say(1, "Peaks", ours.crest, theirs.crest, false, [&](float d) { return step(d, .5f, "less squashed", "more squashed", "equally squashed"); });
        say(2, "Width", ours.width, theirs.width, true, [&](float d) { return step(d, 1.f, "wider", "narrower", "equally wide"); });
        say(3, "Low width", ours.lowWidth, theirs.lowWidth, true, [&](float d) {
            // Down here both may be as good as mono, and then a difference is only arithmetic.
            return std::max(ours.lowWidth, theirs.lowWidth) < -25.f ? String("bass is central") : step(d, 1.f, "wider bass", "narrower bass", "equally wide bass");
        });
        say(4, "In mono", ours.correlation, theirs.correlation, false, [&](float) {
            const bool a = ours.correlation < .2f, b = theirs.correlation < .2f;
            return a && b ? String("both lose some") : a ? String("your mix loses some") : b ? String("reference loses some") : String("neither loses much");
        });
        if (next == lines) return;
        lines = next;
        String all;
        for (const auto& r : lines) all << r.name << ": mix " << r.ours << ", reference " << r.theirs << ", " << r.verdict << ". ";
        setDescription(all);
        repaint();
    }
    void mouseMove(const juce::MouseEvent& e) override { point(static_cast<int>((e.position.y - top) / each)); }
    void mouseExit(const juce::MouseEvent&) override { point(-1); }
    void paint(Graphics& g) override {
        const auto w = static_cast<float>(getWidth());
        small(g, {62, 0, 42, 15}, "Mix", mixPrint, right, 9.4f);
        small(g, {106, 0, 42, 15}, "Ref", discPrint, right, 9.4f);
        text(g, {160, 0, w - 160.f, 15}, "Your mix is", italic(12.6f), pencil, left);
        for (size_t i = 0; i < rows; ++i) {
            const Box a {0, top + each * static_cast<float>(i), w, each};
            line(g, a.getTopLeft(), a.getTopRight(), rule.withAlpha(.6f), .8f);
            const auto& r = lines[i];
            text(g, a.withWidth(64), r.name, type(11.6f), ink, left);
            text(g, a.withX(62).withWidth(42), r.ours, type(11.8f, 0, true), mixPrint, right);
            text(g, a.withX(106).withWidth(42), r.theirs, type(11.8f, 0, true), discPrint, right);
            text(g, a.withTrimmedLeft(160), r.verdict, type(11.8f), ink, left);
        }
    }
private:
    static constexpr size_t rows = 5;
    static constexpr float top = 17.f, each = 18.4f;
    struct Line {
        String name, ours, theirs, verdict;
        bool operator==(const Line&) const = default;
    };
    void point(int row) {
        constexpr std::array<const char*, rows> tips {
            "Loudness in LUFS over the whole stretch. Nearer to zero is louder. The reference is as released, before Match.",
            "How far the highest peak stands above the loudness, in dB. A small figure is a squashed record, a large one is open.",
            "What differs between left and right, against what they share, in dB. Nearer to zero is wider.",
            "The same, below 150 Hz only. Most finished records keep their bass in the middle, so this is usually well below zero.",
            "How alike left and right are: 1 is mono, 0 is unrelated. Below zero, sounds cancel when both speakers become one."};
        glass::explain(*this, juce::isPositiveAndBelow(row, static_cast<int>(rows)) ? tips[static_cast<size_t>(row)] : "Your mix since you started measuring, beside the loop of the reference.");
    }
    std::array<Line, rows> lines;
};

// ---- The face

class SpyFace final : public Face, public juce::FileDragAndDropTarget {
public:
    explicit SpyFace(Plugin& owner) : Face(owner, plum), fx(owner),
        scope(owner, cards, {[this] { fx.plainMix(); refresh(); }, [this] { putBack(); }, [this] { pick(chosen()); }, [this] { again(); }}),
        listen(owner), reel(owner),
        image(owner, S::image, plum, {"Stereo: as it is.", "Mono: both sides folded into one.", "Side: only what differs between left and right."}),
        run(owner, S::run, plum, {"With host: the reference plays and stops with your song.", "Always: the reference keeps playing when the host has stopped."}),
        ears(lessons, plum) {
        for (size_t i = 0; i < cards.size(); ++i) {
            const auto number = String(static_cast<int>(i) + 1);
            const int y = 497 + 27 * static_cast<int>(i);
            auto row = std::make_unique<glass::Press>("Reference " + number, "slot" + number, [this, i](Graphics& g, Box a, bool over, bool) { drawSlot(g, a, i, over); });
            row->setBounds(28, y, 178, 25);
            row->onClick = [this, i] { choose(i); };
            auto act = std::make_unique<glass::Press>("Load or clear " + number, "act" + number, [this, i](Graphics& g, Box a, bool over, bool) { drawAct(g, a, i, over); });
            act->setBounds(207, y, 24, 25);
            act->onClick = [this, i] { if (cards[i].stage == Stage::empty) pick(i); else drop(i); };
            addAndMakeVisible(*row);
            addAndMakeVisible(*act);
            rows[i] = std::move(row);
            acts[i] = std::move(act);
        }
        knobs(18, 522, "References", {});
        knobs(550, 118, "Level", {S::trim});
        relabel(S::trim, "Reference");
        knobs(678, 304, "Numbers", {});
        load = &button("load", "Load", {462, 473, 66, 21}, Style::paperKey, "Choose a finished record from your own files for the chosen slot.", [this] { pick(chosen()); });
        reel.setBounds(238, 497, 290, 76);
        run.setBounds(268, 579, 154, 26);
        reel.onAsk = [this] { pick(chosen()); };
        numbers.setBounds(692, 494, 280, 112);

        toggle(S::learn, {28, 409, 62, 35});
        listen.setBounds(99, 394, 242, 52);
        toggle(S::match, {350, 409, 62, 35});
        image.setBounds(508, 409, 166, 35);
        ears.onMove = [this] {
            fx.drawerOpen.store(ears.isOpen());
            fx.lesson.store(ears.page());
            arrange();
        };
        ears.onSetUp = [this](int which) { setUp(which); };
        for (auto* c : std::initializer_list<juce::Component*> {&scope, &listen, &reel, &image, &run, &numbers, &ears}) addAndMakeVisible(c);
        setUpKey = dynamic_cast<Button*>(ears.findChildWithID("setUp"));
        refresh();
    }
    // The record never plays on behind a closed window: nothing would say whose sound it was.
    // Mono, Side and the window stay, to be heard while another track is being put right.
    ~SpyFace() override { fx.set(Spyglass::listen, 0, true); }

    int framesPerSecond() const override { return 60; }
    void animate() override { scope.animate(); }
    Rect covered() const override { return scope.solid(); }

    void refresh() override {
        fx.records.tend();
        const auto settings = fx.settings();
        const auto slot = static_cast<size_t>(choice(settings, S::slot));
        const auto version = fx.records.version();
        const bool fresh = std::exchange(known, version) != version;
        if (fresh) {
            for (size_t i = 0; i < cards.size(); ++i) {
                auto next = fx.records.card(i);
                if (next.note.isNotEmpty() && next.note != cards[i].note) status(next.note, 200);
                cards[i] = std::move(next);
                explainSlot(i);
            }
        }
        if (fresh || slot != lit) { lit = slot; repaint(18, 471, 522, 139); }
        if (fx.stale.exchange(false)) fx.kept.reset();
        const bool learning = on(settings, S::learn);
        if (fx.drawerOpen.load() != ears.isOpen() || fx.lesson.load() != ears.page() || !arranged) {
            ears.show(fx.drawerOpen.load(), fx.lesson.load());
            arrange();
        }
        if (learning != ears.isVisible()) arrange();
        const auto& card = cards[slot];
        const bool ready = card.stage == Stage::ready;
        setUpKey->setButtonText(ready ? "Set it up" : "Load one");
        scope.offerReturn(learning && fx.kept.has_value());
        scope.refresh(settings, notice(settings, slot), learning && ears.isOpen());
        reel.refresh(card, slot, fresh);
        compare(card);

        const auto& view = fx.engine.view;
        std::array<float, 4> next {std::round(view.matched.load() * 10.f), ready ? 1.f : 0.f, settings[S::match], 0};
        String biggest;
        float most = 0;
        for (size_t i = 0; i < regions.size(); ++i)
            if (const auto& gap = scope.differences()[i]; gap.known && std::abs(gap.db) > most) { most = std::abs(gap.db); biggest = gap.full(regions[i]); next[3] = gap.db; }
        if (next != shown || biggest != sentence) { shown = next; sentence = biggest; repaint(strip); }
    }

    void draw(Graphics& g) override {
        if (!g.clipRegionIntersects(strip)) return;
        const auto quiet = plum.light.withAlpha(.85f);
        const bool matching = shown[2] > .5f, ready = shown[1] > .5f;
        const float gain = shown[0] * .1f;
        const String told = !matching ? "Reference at its own level"
            : !ready ? String("Equal loudness") : std::abs(gain) < .05f ? String("Reference as it is") : "Reference turned " + String(gain < 0 ? "down" : "up");
        text(g, {351, 390, 156, 17}, told, italic(12.4f), plum.light, left);
        const Box beside {420, 409, 86, 35};
        if (matching && ready) text(g, beside, String(std::abs(gain), 1) + " dB", type(14.6f, 0, true), discLight, left);
        else if (!matching) glass::paragraph(&g, beside.withTrimmedTop(3.f), "probably louder", italic(12.4f), discLight);
        small(g, {510, 391, 120, 15}, "Image", quiet, left, 9.4f);
        if (ears.isVisible() && ears.isOpen()) return;
        const Box corner {700, 391, ears.isVisible() ? 230.f : 272.f, 54};
        small(g, corner.withHeight(15), "Biggest difference", quiet, left, 9.4f);
        glass::paragraph(&g, corner.withTrimmedTop(18), sentence.isEmpty() ? String("Known once both have played for a few seconds.") : sentence + ".",
                         sentence.isEmpty() ? italic(13.f) : type(13.f, 0, true), sentence.isEmpty() ? plum.light : shown[3] > 0 ? mixLight : discLight);
    }

    // Records dropped from Finder. On a slot they go there; anywhere else, to the chosen slot or the next free one.
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void fileDragEnter(const juce::StringArray& files, int x, int y) override { fileDragMove(files, x, y); }
    void fileDragMove(const juce::StringArray&, int x, int y) override {
        aim(slotAt({x, y}));
        scope.welcome(scope.getBounds().contains(x, y));
    }
    void fileDragExit(const juce::StringArray&) override { aim(-1); scope.welcome(false); }
    void filesDropped(const juce::StringArray& files, int x, int y) override {
        aim(-1);
        scope.welcome(false);
        int target = slotAt({x, y});
        for (const auto& path : files) {
            if (target < 0) target = static_cast<int>(vacant());
            take(static_cast<size_t>(target), juce::File(path));
            cards[static_cast<size_t>(target)] = fx.records.card(static_cast<size_t>(target)); // so the next one goes elsewhere
            target = -1;
            if (std::none_of(cards.begin(), cards.end(), [](const Card& c) { return c.stage == Stage::empty; })) break;
        }
        refresh();
    }

private:
    size_t chosen() const { return static_cast<size_t>(juce::roundToInt(unit.value(S::slot))); }
    size_t vacant() const {
        if (cards[chosen()].stage == Stage::empty) return chosen();
        for (size_t i = 0; i < cards.size(); ++i) if (cards[i].stage == Stage::empty) return i;
        return chosen();
    }
    int slotAt(juce::Point<int> p) const {
        if (reel.getBounds().contains(p)) return static_cast<int>(chosen());
        for (size_t i = 0; i < rows.size(); ++i) if (rows[i]->getBounds().getUnion(acts[i]->getBounds()).contains(p)) return static_cast<int>(i);
        return -1;
    }
    void aim(int slot) { if (std::exchange(aimed, slot) != slot) repaint(18, 471, 522, 139); }
    void tellHost() { fx.updateHostDisplay(juce::AudioProcessor::ChangeDetails {}.withNonParameterStateChanged(true)); }

    void take(size_t slot, const juce::File& file) {
        fx.records.load(slot, file);
        unit.set(S::slot, static_cast<float>(slot), true);
        tellHost();
    }
    void choose(size_t slot) {
        unit.set(S::slot, static_cast<float>(slot), true);
        if (cards[slot].stage == Stage::empty) pick(slot);
        refresh();
    }
    void drop(size_t slot) {
        const auto name = cards[slot].name;
        fx.records.clear(slot);
        tellHost();
        status("Cleared " + name + ". The file itself is untouched.");
        refresh();
    }
    void pick(size_t slot) {
        if (fx.asked) { fx.asked(slot); return; }
        filePicker = std::make_unique<juce::FileChooser>("Choose a finished record", fx.records.folder(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.aac;*.mp4;*.caf");
        SafePointer<SpyFace> self(this);
        filePicker->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self, slot](const juce::FileChooser& f) {
            if (self == nullptr || f.getResult() == juce::File()) return;
            self->take(slot, f.getResult());
            self->refresh();
        });
    }
    void again() {
        fx.records.measureAgain();
        status("Measuring again from now.");
        refresh();
    }

    // Says what is being heard, and why it is not the plain mix. The engine knows whether; the controls know why.
    Notice notice(const Settings& s, size_t slot) const {
        const auto& view = fx.engine.view;
        Notice n;
        if (view.guarded.load()) { n.kind = Notice::bounce; n.says = "Offline bounce: passing your mix untouched."; return n; }
        if (!view.altered.load()) {
            n.says = "You are hearing your mix, untouched.";
            if (!on(s, S::match)) n.aside = "Match is off: the reference will probably be louder.";
            return n;
        }
        n.kind = Notice::bent;
        n.disc = choice(s, S::listen) == S::reference;
        // While another file loads into a slot, the record already in it plays on.
        if (n.disc && view.held[slot].load() == nullptr) {
            const auto now = cards[slot].stage;
            n.says = "You are not hearing your mix: reference " + String(static_cast<int>(slot) + 1)
                + (now == Stage::missing ? " is missing." : now == Stage::empty ? " is empty." : " is still loading.");
            return n;
        }
        if (n.disc && !view.moving.load()) { n.says = "Not your mix. Waiting for the host to play. Or set Run to Always."; return n; }
        juce::StringArray why;
        if (n.disc) why.add("this is the reference");
        if (on(s, S::window) && !(atBottom(s[S::windowLow]) && atTop(s[S::windowHigh]))) why.add("only " + range(s[S::windowLow], s[S::windowHigh]));
        if (const int how = choice(s, S::image); how != S::stereo) why.add(how == S::mono ? "in mono" : "the sides only");
        n.says = n.disc ? "You are not hearing your mix: " : "You are not hearing your mix as it is: ";
        n.says << why.joinIntoString(", ") << ".";
        if (why.isEmpty()) n.says = "You are not hearing your mix.";
        return n;
    }
    void compare(const Card& card) {
        const auto& m = fx.engine.view.mixMeter;
        Numbers::Reading ours, theirs;
        ours.known = fx.engine.view.averaged.load() >= 3.f && m.integrated.load() > -69.f;
        ours.loudness = m.integrated.load();
        ours.crest = m.peak.load() - ours.loudness;
        ours.width = m.width.load();
        ours.lowWidth = m.lowWidth.load();
        ours.correlation = m.correlation.load();
        const auto& a = card.measured;
        theirs = {card.stage == Stage::ready && a.valid, a.loudness, a.crest, a.width, a.lowWidth, a.correlation};
        numbers.refresh(ours, theirs);

        String s, t;
        if (card.stage == Stage::ready) {
            const auto loop = reel.looping();
            s = card.loop.whole() && !reel.moving() ? String("Whole record") : "Loop " + clock(loop.from) + " to " + clock(loop.to);
            t = a.valid && !card.measuring ? figure(a.loudness) + " LUFS" : words("measuring…");
        }
        if (s != loopText || t != loopLevel) { loopText = s; loopLevel = t; reel.setDescription(s + ", " + t); repaint(425, 575, 108, 34); }
    }

    // Learn off gives the whole stage to the picture. The controls under it never move.
    void arrange() {
        arranged = true;
        const bool learning = unit.value(S::learn) > .5f, open = learning && ears.isOpen();
        const int edge = 974, drawer = ears.isOpen() ? glass::Drawer::openWidth : glass::Drawer::closedWidth;
        ears.setBounds(edge - drawer, 91, drawer, 360);
        ears.setVisible(learning);
        scope.setBounds(28, 91, open ? 646 : learning ? 902 : 944, 294);
        scope.resized(); // the picture is taller without its words, even at the same width
        repaint(stage);
    }
    void setUp(int which) {
        if (cards[chosen()].stage != Stage::ready) {
            status("This lesson needs a reference. Choose a finished record first.", 200);
            pick(chosen());
            return;
        }
        if (!fx.kept) fx.kept = fx.settings();
        const auto& s = starts[static_cast<size_t>(which)];
        const bool narrow = !(atBottom(s.low) && atTop(s.high));
        for (const auto& [parameter, value] : std::array<std::pair<size_t, float>, 7> {{{S::listen, 0.f}, {S::match, s.match ? 1.f : 0.f}, {S::trim, 0.f},
                 {S::windowLow, s.low}, {S::windowHigh, s.high}, {S::window, narrow ? 1.f : 0.f}, {S::image, static_cast<float>(s.image)}}})
            unit.set(parameter, value, true);
        status("Set for this lesson. My settings back, above the picture, undoes it.", 200);
        refresh();
    }
    // The chosen record and Run are left as they are now, since no lesson moves them. Listen comes back to the mix.
    void putBack() {
        if (!fx.kept) return;
        const auto values = *std::exchange(fx.kept, std::nullopt);
        for (const auto i : {S::match, S::trim, S::window, S::windowLow, S::windowHigh, S::image}) unit.set(i, values[i], true);
        unit.set(S::listen, S::mix, true);
        status("Your own settings are back.");
        refresh();
    }

    // ---- What is printed on the shelf of records

    void explainSlot(size_t i) {
        const auto& c = cards[i];
        const auto number = String(static_cast<int>(i) + 1);
        glass::explain(*rows[i], c.stage == Stage::empty ? "Reference " + number + " is empty. Click to load a finished record, or drop one here."
            : c.stage == Stage::missing ? c.name + " is not at " + c.path : c.stage == Stage::loading ? "Loading " + c.name + "." : "Compare with " + c.name + ".");
        glass::explain(*acts[i], c.stage == Stage::empty ? "Load a finished record here." : "Take " + c.name + " off the list. The file itself is not touched.");
    }
    void drawSlot(Graphics& g, Box a, size_t i, bool over) const {
        const auto& c = cards[i];
        const bool mine = i == lit, there = aimed == static_cast<int>(i);
        const auto in = a.reduced(.5f, 1.f);
        g.setColour(mine ? discLight.interpolatedWith(paper, .55f) : over ? paper : paper.withAlpha(.55f));
        g.fillRoundedRectangle(in, 4.f);
        g.setColour(there || mine ? discPrint : rule);
        g.drawRoundedRectangle(in.reduced(.5f), 4.f, there ? 2.f : 1.f);
        text(g, in.withWidth(22), String(static_cast<int>(i) + 1), type(11.6f, 0, true), mine ? discPrint.darker(.3f) : pencil, middle);
        const auto end = c.stage == Stage::ready ? clock(c.seconds) : c.stage == Stage::loading ? words("loading…") : c.stage == Stage::missing ? String("missing") : String();
        const auto font = type(10.8f);
        const float room = end.isEmpty() ? 6.f : wide(font, end) + 12.f;
        text(g, in.withTrimmedRight(6), end, font, c.stage == Stage::missing ? Colour(0xffa8391a) : pencil, right);
        text(g, in.withTrimmedLeft(23).withTrimmedRight(room), c.stage == Stage::empty ? String("empty") : c.name,
             c.stage == Stage::empty ? italic(12.6f) : type(11.8f, 0, mine), c.stage == Stage::empty ? pencil : ink, left);
    }
    void drawAct(Graphics& g, Box a, size_t i, bool over) const {
        const auto c = a.getCentre();
        const auto colour = over ? plum.accent : pencil;
        const bool add = cards[i].stage == Stage::empty;
        const float d = add ? 4.5f : 3.4f;
        if (add) { line(g, c.translated(-d, 0), c.translated(d, 0), colour, 1.6f); line(g, c.translated(0, -d), c.translated(0, d), colour, 1.6f); }
        else { line(g, c.translated(-d, -d), c.translated(d, d), colour, 1.5f); line(g, c.translated(-d, d), c.translated(d, -d), colour, 1.5f); }
    }
    void paintOverChildren(Graphics& g) override {
        if (!g.clipRegionIntersects({238, 575, 292, 34})) return;
        small(g, {238, 582, 28, 20}, "Run", pencil, left, 9.4f);
        text(g, {430, 577, 100, 15}, loopText, type(10.8f), ink, left);
        text(g, {430, 591, 100, 15}, loopLevel, type(10.8f, 0, true), discPrint, left);
    }

    static inline const Rect strip {18, 387, 964, 71};
    Plugin& fx;
    std::array<Card, S::slots> cards;
    Scope scope;
    Pair listen;
    Reel reel;
    glass::Switch image, run;
    Numbers numbers;
    glass::Drawer ears;
    std::array<std::unique_ptr<glass::Press>, S::slots> rows, acts;
    Button *load = nullptr, *setUpKey = nullptr;
    std::array<float, 4> shown {};
    String sentence, loopText, loopLevel;
    uint32_t known = 0;
    size_t lit = 0;
    int aimed = -1;
    bool arranged = false;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<SpyFace>(*this));
}
} // namespace spyglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new spyglass::Plugin(); }
#endif
