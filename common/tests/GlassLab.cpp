// Headless lab for the see-through effects: real audio, real editors, real clicks, and pictures to look at.
#include "Check.h"
#include "GlassKit.h"
#include "pressglass/Source/Plugin.h"
#include "roomglass/Source/Plugin.h"
#include "bandglass/Source/Plugin.h"

#include <juce_audio_utils/juce_audio_utils.h>

using namespace check;

namespace {
using juce::File;
using juce::String;
using Buffer = juce::AudioBuffer<float>;
using PG = pressglass::Pressglass;
using Lane = PG::View::Lane;
using RG = roomglass::Roomglass;
using BG = bandglass::Bandglass;
using Drawer = dawn::ui::glass::Drawer;
constexpr int block = 256;
File out;

void settle(dawn::ui::Editor& editor) { for (int i = 0; i < 40; ++i) editor.advance(); }

juce::Image render(dawn::ui::Editor& editor, float pixels = 1.f) {
    juce::Image image(juce::Image::ARGB, juce::roundToInt(float(editor.getWidth()) * pixels),
                      juce::roundToInt(float(editor.getHeight()) * pixels), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(pixels));
    editor.paintEntireComponent(g, false);
    return image;
}

void takePhoto(dawn::ui::Editor& editor, const String& name, int width = 1000, float pixels = 1.f,
               const std::function<void()>& justBefore = {}) {
    if (out == File{}) return;
    editor.setSize(width, juce::roundToInt(width * .64));
    settle(editor);
    // The output meter falls while the picture settles, so give it something fresh to show.
    if (justBefore) justBefore();
    editor.advance();
    const auto file = out.getChildFile(name + ".png");
    juce::MemoryOutputStream bytes;
    test(juce::PNGImageFormat().writeImageToStream(render(editor, pixels), bytes) &&
         file.replaceWithData(bytes.getData(), bytes.getDataSize()), ("Snapshot " + name).toStdString());
    editor.setSize(1000, 640);
}

// `rounding` allows for antialiasing against a clip edge, in steps of 1/255.
bool same(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area, int rounding = 0) {
    const auto far = [rounding](juce::uint8 x, juce::uint8 y) { return std::abs(int(x) - int(y)) > rounding; };
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (const auto p = a.getPixelAt(x, y), q = b.getPixelAt(x, y);
                far(p.getRed(), q.getRed()) || far(p.getGreen(), q.getGreen()) || far(p.getBlue(), q.getBlue())) return false;
    return true;
}

juce::MouseEvent mouse(juce::Component& target, float x, float y) {
    return {juce::Desktop::getInstance().getMainMouseSource(), {x, y}, juce::ModifierKeys::leftButtonModifier,
            1.f, 0.f, 0.f, 0.f, 0.f, &target, &target, juce::Time::getCurrentTime(), {x, y},
            juce::Time::getCurrentTime(), 1, false};
}
// The same, some way into a drag that began at `from`.
juce::MouseEvent pull(juce::Component& target, juce::Point<float> from, juce::Point<float> to, bool shift = false) {
    const int keys = juce::ModifierKeys::leftButtonModifier | (shift ? int(juce::ModifierKeys::shiftModifier) : 0);
    return {juce::Desktop::getInstance().getMainMouseSource(), to, keys, 1.f, 0.f, 0.f, 0.f, 0.f, &target, &target,
            juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, from != to};
}

// Counts host gestures on one parameter.
struct Watch final : juce::AudioProcessorParameter::Listener {
    explicit Watch(juce::AudioProcessorParameter& p) : parameter(p) { parameter.addListener(this); }
    ~Watch() override { parameter.removeListener(this); }
    void parameterValueChanged(int, float) override { ++changes; }
    void parameterGestureChanged(int, bool starting) override { ++(starting ? begun : ended); }
    bool whole(int n) const { return begun == n && ended == n; }
    juce::AudioProcessorParameter& parameter;
    int changes = 0, begun = 0, ended = 0;
};

// Two bars that ask something of a compressor: loud and quiet strums over a sung line.
float loop(float t) {
    t = std::fmod(t, 4.f);
    constexpr std::array<float, 8> loud {1.f, .34f, .62f, .3f, .92f, .4f, .74f, .22f};
    float y = 0;
    for (size_t i = 0; i < loud.size(); ++i) {
        const auto s = t - .5f * static_cast<float>(i);
        if (s < 0 || s > 1.f) continue;
        y += loud[i] * (.62f * pluck(s, 146.8f, 4.5f) + .5f * pluck(s - .008f, 220.f, 4.f) + .42f * pluck(s - .015f, 370.f, 4.f));
    }
    const float phrase = smooth((t - .9f) * 5.f) * smooth((2.8f - t) * 4.f);
    for (int h = 1; h <= 6; ++h)
        y += .15f * phrase * std::sin(tau * 293.7f * float(h) * t + .05f * std::sin(tau * 5.f * t)) / static_cast<float>(h * h);
    return std::clamp(y, -.97f, .97f);
}

// Short dry hits, a sung phrase, then silence, so tails can be seen falling.
float hits(float t) {
    t = std::fmod(t, 6.f);
    float y = 0;
    for (const float at : {0.f, .5f, 1.f}) y += .7f * pluck(t - at, at > .6f ? 330.f : 196.f, 16.f);
    Random noise {static_cast<uint32_t>(t * float(sr)) * 2654435761u + 1u};
    for (const float at : {0.f, .5f, 1.f}) if (t >= at) y += .4f * noise.bipolar() * std::exp(-60.f * (t - at));
    const float phrase = smooth((t - 1.6f) * 8.f) * smooth((3.2f - t) * 12.f);
    for (int h = 1; h <= 10; ++h)
        y += .16f * phrase * std::sin(tau * 246.9f * float(h) * t + .05f * std::sin(tau * 5.f * t)) / static_cast<float>(h);
    return std::clamp(y, -.97f, .97f);
}

template <class Plugin, float (*source)(float), int bar>
struct Player {
    Plugin plugin;
    int at = 0;
    float heard = 0;
    bool sane = true;
    Player() { plugin.setRateAndBufferSizeDetails(sr, block); plugin.prepareToPlay(sr, block); }
    void play(float seconds) {
        Buffer audio(2, block);
        juce::MidiBuffer midi;
        for (int left = static_cast<int>(seconds * sr); left > 0; left -= block, at += block) {
            for (int i = 0; i < block; ++i)
                for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, source(float((at + i) % (bar * sr)) / sr));
            plugin.processBlock(audio, midi);
            const auto peak = audio.getMagnitude(0, block);
            sane = sane && std::isfinite(peak) && peak <= 4.f;
            heard = std::max(heard, peak);
        }
    }
};

using Session = Player<pressglass::Plugin, loop, 4>;
using Stay = Player<roomglass::Plugin, hits, 6>;

struct Window {
    std::unique_ptr<juce::AudioProcessorEditor> base;
    dawn::ui::Editor& editor;
    dawn::ui::Face& face;
    explicit Window(auto& p) : base(p.createEditor()), editor(dynamic_cast<dawn::ui::Editor&>(*base)), face(editor.getFace()) {}
    // Any depth, because switches and the notebook hold their own buttons.
    static juce::Component* find(juce::Component& root, const String& id) {
        for (auto* c : root.getChildren()) {
            if (c->getComponentID() == id) return c;
            if (auto* deeper = find(*c, id)) return deeper;
        }
        return nullptr;
    }
    juce::Component& part(const String& id) { return *find(face, id); }
    void press(const String& id) {
        dynamic_cast<juce::Button&>(part(id)).onClick();
        editor.advance();
    }
    Drawer& drawer() { return dynamic_cast<Drawer&>(part("drawer")); }
};

bool inside(const juce::Component& parent) {
    for (auto* child : parent.getChildren())
        if (child->isVisible() && (!parent.getLocalBounds().contains(child->getBounds()) || !inside(*child))) return false;
    return true;
}
bool clickable(const juce::Component& c) {
    bool self = false, children = false;
    c.getInterceptsMouseClicks(self, children);
    return self;
}
// No two visible controls on the face may share a pixel, except a note laid over its own knob.
bool apart(const juce::Component& face) {
    std::vector<juce::Component*> seen;
    for (auto* child : face.getChildren()) {
        if (!child->isVisible() || (child->getComponentID().isEmpty() && !clickable(*child))) continue;
        for (auto* other : seen) if (child->getBounds().intersects(other->getBounds())) return false;
        seen.push_back(child);
    }
    return true;
}

// Holds for any face built on the shared panel.
void generic(auto& p) {
    const auto tag = p.getName().toStdString();
    Window w(p);
    test(!w.editor.getWantsKeyboardFocus() && !w.editor.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)), tag + " leaves space to the host");
    auto& program = dynamic_cast<juce::ComboBox&>(w.part("program"));
    w.press("next");
    test(p.getCurrentProgram() == 1 && program.getSelectedItemIndex() == 1, tag + " preset arrows follow host");
    p.setCurrentProgram(3);
    w.editor.advance();
    test(program.getSelectedItemIndex() == 3, tag + " menu follows a preset chosen by the host");
    program.setSelectedItemIndex(0, juce::sendNotificationSync);
    test(p.getCurrentProgram() == 0, tag + " factory menu recalls original");
    test(inside(w.face), tag + " controls fit the face");
    p.set(1, p.specs[1].high, false);
    juce::MemoryBlock state;
    p.getStateInformation(state);
    p.setCurrentProgram(2);
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    test(std::abs(p.value(1) - p.specs[1].high) < .001f && p.getCurrentProgram() == 0, tag + " state round-trips");
    const auto before = p.snapshot()->toString();
    p.setStateInformation("bad", 3);
    auto broken = p.snapshot();
    broken->getChildByName("Controls")->setAttribute(p.specs[1].id, 1.e6);
    broken->setAttribute("program", 4);
    juce::MemoryBlock bytes;
    juce::AudioProcessor::copyXmlToBinary(*broken, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    test(p.snapshot()->toString() == before, tag + " broken session leaves everything untouched");
    p.setCurrentProgram(0);
}

void switches() {
    Session s;
    auto& p = s.plugin;
    Window w(p);
    const std::array<std::pair<size_t, juce::StringArray>, 2> groups {{
        {PG::topology, {"Opto", "FET", "VCA", "Vari-Mu"}}, {PG::listen, {"Output", "Dry", "Delta"}}}};
    for (const auto& [parameter, names] : groups) {
        const std::string tag = p.specs[parameter].name;
        const auto& part = dynamic_cast<dawn::ui::glass::Switch&>(w.part(p.specs[parameter].id));
        bool clicks = true, follows = true, titled = true;
        for (int i = names.size(); --i >= 0;) {
            p.set(parameter, i == 0 ? 1.f : 0.f, false);
            Watch watch(p.parameter(parameter));
            w.press(names[i]);
            clicks = clicks && juce::roundToInt(p.value(parameter)) == i && watch.whole(1) && part.selected() == i;
        }
        for (int i = 0; i < names.size(); ++i) {
            p.set(parameter, static_cast<float>(i), false);
            const auto& key = dynamic_cast<juce::Button&>(w.part(names[i]));
            follows = follows && part.selected() == i && key.getToggleState();
            titled = titled && key.getTitle() == String(tag) + ": " + names[i] && !key.getWantsKeyboardFocus();
        }
        test(clicks, tag + " switch sets its parameter in one gesture");
        test(follows && titled, tag + " switch follows the host and names every choice");
    }
}

float lineOf(juce::Component& scope) {
    float first = -1, last = -1;
    for (int y = 0; y < scope.getHeight(); ++y) {
        scope.mouseMove(mouse(scope, 250, static_cast<float>(y)));
        if (scope.getMouseCursor() != juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor)) continue;
        if (first < 0) first = static_cast<float>(y);
        last = static_cast<float>(y);
    }
    return .5f * (first + last);
}

void scopeCheck() {
    Session s;
    auto& p = s.plugin;
    Window w(p);
    auto& scope = w.part("scope");
    s.play(4);
    test(p.engine.view.trace.written() >= 790 && p.engine.view.trace.written() <= 810, "The engine publishes 200 columns a second");
    settle(w.editor);
    const auto y = lineOf(scope);
    const float before = p.value(PG::threshold);
    {
        Watch watch(p.parameter(PG::threshold));
        scope.mouseDown(mouse(scope, 250, y));
        for (float d : {8.f, 19.f, 31.f}) scope.mouseDrag(mouse(scope, 250, y + d));
        test(watch.begun == 1 && watch.ended == 0, "Threshold drag holds one gesture open");
        scope.mouseUp(mouse(scope, 250, y + 31));
        test(watch.whole(1) && watch.changes == 3 && p.value(PG::threshold) < before - 5.f, "Dragging the line down lowers Threshold");
    }
    w.editor.advance();
    test(std::abs(lineOf(scope) - y - 31.f) < 1.1f, "The line stays under the pointer");
    const auto area = w.face.getLocalArea(&scope, scope.getLocalBounds()).withTrimmedTop(24);
    auto still = render(w.editor);
    s.play(.73f);
    settle(w.editor);
    auto moved = render(w.editor);
    test(!same(still, moved, area), "The X-ray moves with the sound");
    {
        // The in-between frames redraw only the glass. They must land on exactly the same picture.
        auto patched = still.createCopy();
        juce::Graphics g(patched);
        g.reduceClipRegion(w.face.covered());
        w.editor.paintEntireComponent(g, false);
        test(same(patched, moved, w.face.covered(), 1), "A partial repaint matches a full one");
    }
    const auto click = [&] { scope.mouseDown(mouse(scope, 250, 260)); scope.mouseUp(mouse(scope, 250, 260)); w.editor.advance(); };
    click();
    still = render(w.editor);
    s.play(22); // longer than the engine keeps
    settle(w.editor);
    test(same(still, render(w.editor), area), "A click freezes the X-ray, even past the end of the engine's memory");
    click();
    settle(w.editor);
    test(!same(still, render(w.editor), area), "A second click lets it run");
    test(s.sane && s.heard > .05f, "The loop comes through the processor");
}

void learning() {
    Session s;
    auto& p = s.plugin;
    Window w(p);
    auto& drawer = w.drawer();
    test(drawer.isVisible() && !drawer.isOpen() && w.part("law").isVisible(), "Learn starts with the notebook closed");
    {
        Watch learn(p.parameter(PG::learn)), match(p.parameter(PG::match));
        w.press("learn");
        test(p.value(PG::learn) < .5f && p.value(PG::match) < .5f && !drawer.isVisible() && !w.part("law").isVisible(),
             "Learn off puts away the notebook, the law and Match");
        test(w.part("makeup").isEnabled(), "Make-up works again when Match is off");
        w.press("learn");
        test(p.value(PG::learn) > .5f && p.value(PG::match) > .5f && drawer.isVisible() && learn.whole(2) && match.whole(2),
             "Learn on brings them back with proper gestures");
        test(!w.part("makeup").isEnabled(), "Make-up is dimmed while Match has the level");
    }
    p.set(PG::match, 0, false);
    p.set(PG::learn, 0, false);
    w.editor.advance();
    p.set(PG::learn, 1, false);
    w.editor.advance();
    test(p.value(PG::match) < .5f && drawer.isVisible(), "A host changing Learn leaves Match alone");
    p.setCurrentProgram(4);
    test(p.value(PG::match) < .5f && p.value(PG::learn) > .5f, "Presets leave Match and Learn alone");
    {
        // Only a hand on the key hands the level over. A host's automation must never write Make-up.
        p.set(PG::match, 1, false);
        p.set(PG::makeup, 2, false);
        s.play(6);
        w.editor.advance();
        p.set(PG::match, 0, false);
        w.editor.advance();
        test(std::abs(p.value(PG::makeup) - 2.f) < .01f, "A host switching Match off leaves Make-up alone");
        p.set(PG::match, 1, false);
        s.play(1);
        w.editor.advance();
        const float found = p.engine.view.matched.load();
        Watch watch(p.parameter(PG::makeup));
        w.press("match");
        test(p.value(PG::match) < .5f && watch.whole(1) && std::abs(p.value(PG::makeup) - found) < .4f &&
             std::abs(found - 2.f) > .2f, "Match off by hand copies the gain it found into Make-up");
    }

    w.press("spine");
    test(drawer.isOpen() && drawer.page() == -1 && inside(w.face) && apart(w.face) && w.part("scope").getWidth() >= 540 &&
         w.part("law").isVisible(), "The open notebook leaves the X-ray 540 wide and the law in view");
    bool ranges = true, gestures = true, fits = true, visible = true;
    for (int i = 0; i < pressglass::Plugin::lessonCount; ++i) {
        if (i == 0) w.press("lesson1");
        else w.press("forward");
        fits = fits && drawer.page() == i && drawer.fits() && inside(w.face);
        for (size_t k = 0; k < PG::count; ++k) p.set(k, p.specs[k].high, false);
        Watch watch(p.parameter(PG::threshold));
        w.press("setUp");
        gestures = gestures && watch.whole(1);
        for (size_t k = 0; k < PG::count; ++k)
            ranges = ranges && std::isfinite(p.value(k)) && p.value(k) >= p.specs[k].low && p.value(k) <= p.specs[k].high;
        ranges = ranges && p.value(PG::listen) < .5f && p.value(PG::match) > .5f && p.value(PG::learn) > .5f;
        s.play(6); // the first bar still carries the last lesson's release
        visible = visible && p.engine.view.trace.written() > 0;
        float deepest = 0;
        for (uint64_t c = 0; c < 400; ++c) deepest = std::min(deepest, p.engine.view.trace.read(p.engine.view.trace.written() - 1 - c)[Lane::reduction]);
        // Lesson 5 starts with next to nothing on purpose.
        const bool shown = i == 4 ? deepest > -3.f : deepest < -4.f;
        if (!shown) std::cout << "      lesson " << i + 1 << " reaches " << deepest << " dB\n";
        visible = visible && shown;
    }
    test(fits, "All ten lessons fit their page");
    test(ranges && gestures, "Set it up leaves every control in range on all ten lessons, with gestures");
    test(visible, "Every starting point does what its lesson says to the loop");
    w.press("back");
    test(drawer.page() == 8, "Back turns one page");

    juce::MemoryBlock state;
    p.getStateInformation(state);
    pressglass::Plugin copy;
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    Window again(copy);
    test(again.drawer().isOpen() && again.drawer().page() == 8, "A reopened session finds the same page");
    auto old = p.snapshot();
    old->removeChildElement(old->getChildByName("GuidedEars"), true);
    pressglass::Plugin earlier;
    test(earlier.restore(*old, false) && !earlier.drawerOpen.load() && std::abs(earlier.value(PG::ratio) - p.value(PG::ratio)) < .001f,
         "A state without a bookmark still loads");
    w.press("contents");
    test(drawer.page() == -1, "All lessons returns to the list");
    w.press("spine");
    test(!drawer.isOpen() && apart(w.face) && inside(w.face), "The spine closes the notebook");
}

void album() {
    if (out == File{}) return;
    Session s;
    auto& p = s.plugin;
    Window w(p);
    takePhoto(w.editor, "Pressglass-silent");
    const auto photo = [&](const String& name, int width = 1000, float pixels = 1.f) {
        takePhoto(w.editor, name, width, pixels, [&] { s.play(.05f); });
    };
    s.play(7.4f);
    photo("Pressglass-small", 750);
    photo("Pressglass-large", 1400);
    photo("Pressglass-retina", 1000, 2.f);
    photo("Pressglass");
    for (const auto* name : {"Opto", "FET", "VCA", "Vari-Mu"}) {
        w.press(name);
        s.play(8);
        photo("Pressglass-type-" + String(name).toLowerCase());
    }
    p.setCurrentProgram(0);
    w.press("Delta");
    s.play(8);
    photo("Pressglass-delta");
    w.press("Dry");
    s.play(4);
    photo("Pressglass-dry");
    w.press("Output");
    w.press("spine");
    s.play(8);
    photo("Pressglass-lessons");
    photo("Pressglass-lessons-small", 750);
    for (int i = 1; i <= pressglass::Plugin::lessonCount; ++i) {
        w.press("contents");
        w.press("lesson" + String(i));
        w.press("setUp");
        s.play(8);
        photo("Pressglass-lesson-" + String(i).paddedLeft('0', 2));
    }
    photo("Pressglass-lesson-small", 750);
    w.press("spine");
    p.setCurrentProgram(1);
    w.press("learn");
    s.play(8);
    photo("Pressglass-mix");
    photo("Pressglass-mix-small", 750);
    w.press("learn");
    p.setCurrentProgram(0);
    s.play(8);
    settle(w.editor);
    auto& scope = w.part("scope");
    scope.mouseDown(mouse(scope, 420, 250));
    scope.mouseUp(mouse(scope, 420, 250));
    scope.mouseMove(mouse(scope, 432, 200));
    photo("Pressglass-frozen");
}

// ---- Roomglass

// The inside of the drawn room, found only from where the pointer turns into a resize cursor.
juce::Rectangle<float> roomOf(juce::Component& plan) {
    const auto across = juce::MouseCursor(juce::MouseCursor::LeftRightResizeCursor), up = juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor);
    // A wall's grip reaches 4 px beyond its inner face.
    const auto scan = [&](const juce::MouseCursor& wanted, int length, auto at) {
        std::vector<int> edges;
        bool was = false;
        for (int i = 0; i <= length; ++i) {
            plan.mouseMove(at(float(i)));
            const bool on = i < length && plan.getMouseCursor() == wanted;
            if (on != was) edges.push_back(i);
            was = on;
        }
        return edges;
    };
    // Look along several lines, because the source or the pair may be standing on one.
    float l = 0, r = 0, t = 0, b = 0;
    for (const float y : {.45f, .5f, .55f, .6f, .65f}) {
        const auto e = scan(across, plan.getWidth(), [&](float x) { return mouse(plan, x, 23 + y * float(plan.getHeight() - 23)); });
        if (e.size() == 4) { l = float(e[1]) - 4.5f; r = float(e[2]) + 3.5f; break; }
    }
    for (const float x : {.5f, .45f, .55f, .4f, .6f}) {
        const auto e = scan(up, plan.getHeight(), [&](float y) { return mouse(plan, l + x * (r - l), y); });
        if (e.size() == 4) { t = float(e[1]) - 4.5f; b = float(e[2]) + 3.5f; break; }
    }
    plan.mouseExit(mouse(plan, 0, 0));
    return juce::Rectangle<float>::leftTopRightBottom(l, t, r, b);
}
juce::Point<float> onScreen(juce::Rectangle<float> room, const RG::Plan& plan, RG::Point p) {
    return {room.getX() + room.getWidth() * p.x / plan.width, room.getBottom() - room.getHeight() * p.y / plan.depth};
}
bool close(juce::Point<float> a, juce::Point<float> b, float within) { return a.getDistanceFrom(b) <= within; }

void drag(Window& w, juce::Component& part, juce::Point<float> from, juce::Point<float> by, int steps = 4) {
    part.mouseMove(pull(part, from, from));
    part.mouseDown(pull(part, from, from));
    for (int i = 1; i <= steps; ++i) {
        part.mouseDrag(pull(part, from, from + by * (float(i) / float(steps))));
        w.editor.advance();
    }
    part.mouseUp(pull(part, from, from + by));
}
void click(Window& w, juce::Component& part, juce::Point<float> at, bool shift = false) {
    part.mouseDown(pull(part, at, at, shift));
    part.mouseUp(pull(part, at, at, shift));
    w.editor.advance();
}

void roomSwitches() {
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    const std::array<std::pair<size_t, juce::StringArray>, 2> groups {{
        {RG::kind, {"Room", "Plate", "Spring", "Hall"}}, {RG::listen, {"All", "Direct", "Early", "Late"}}}};
    for (const auto& [parameter, names] : groups) {
        const std::string tag = std::string("Roomglass ") + p.specs[parameter].name;
        const auto& part = dynamic_cast<dawn::ui::glass::Switch&>(w.part(p.specs[parameter].id));
        bool clicks = true, follows = true;
        for (int i = names.size(); --i >= 0;) {
            p.set(parameter, i == 0 ? 1.f : 0.f, false);
            Watch watch(p.parameter(parameter));
            w.press(names[i]);
            clicks = clicks && juce::roundToInt(p.value(parameter)) == i && watch.whole(1) && part.selected() == i;
            p.set(parameter, i == 0 ? 1.f : 0.f, false);
            p.set(parameter, static_cast<float>(i), false);
            follows = follows && part.selected() == i && dynamic_cast<juce::Button&>(w.part(names[i])).getToggleState();
        }
        test(clicks, tag + " switch sets its parameter in one gesture");
        test(follows, tag + " switch follows the host");
    }
    w.press("All");
    auto& plan = w.part("floorplan");
    auto& early = w.part("early");
    settle(w.editor);
    const auto area = w.face.getLocalArea(&plan, plan.getLocalBounds()).withTrimmedTop(24);
    w.press("Room");
    settle(w.editor);
    const auto room = render(w.editor);
    const bool loud = early.getAlpha() > .99f;
    std::vector<juce::Image> faces {room};
    bool devices = loud;
    for (const auto* name : {"Plate", "Spring"}) {
        w.press(name);
        settle(w.editor);
        faces.push_back(render(w.editor));
        devices = devices && early.getAlpha() < .6f && early.isVisible() && early.isEnabled();
        click(w, plan, {float(plan.getWidth()) * .5f, 26.f});
        devices = devices && !w.part("swatches").isVisible();
    }
    test(devices, "Plate and Spring quieten Early and offer no walls");
    test(!same(faces[0], faces[1], area) && !same(faces[1], faces[2], area), "Each device has its own picture");
    w.press("Hall");
    test(early.getAlpha() > .99f, "Hall has its walls and Early back");
}

void floorplanCheck() {
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    auto& part = w.part("floorplan");
    // Apart from each other and from the middle, so each is easy to take hold of.
    for (const auto& [i, v] : std::array<std::pair<size_t, float>, 5> {{{RG::sourceX, .3f}, {RG::sourceY, .8f}, {RG::micX, .7f}, {RG::micY, .3f}, {RG::spread, .3f}}})
        p.set(i, v, false);
    settle(w.editor);
    auto room = roomOf(part);
    auto plan = RG::plan(p.settings());
    test(std::abs(room.getWidth() / room.getHeight() - plan.width / plan.depth) < .02f, "The room is drawn to scale");
    const auto origin = w.face.getLocalPoint(&part, juce::Point<int>());
    const auto colourAt = [&](const juce::Image& image, juce::Point<float> at) {
        return image.getPixelAt(origin.x + juce::roundToInt(at.x), origin.y + juce::roundToInt(at.y));
    };
    {
        const auto image = render(w.editor);
        const auto head = colourAt(image, onScreen(room, plan, plan.source));
        const auto l = colourAt(image, onScreen(room, plan, plan.micLeft)), r = colourAt(image, onScreen(room, plan, plan.micRight));
        const auto empty = colourAt(image, onScreen(room, plan, {plan.width * .5f, plan.depth * .12f}));
        test(head.getBlue() > head.getRed() + 30 && head.getBlue() > empty.getBlue() + 20 && l.getBrightness() > .4f && r.getBrightness() > .4f,
             "Source and both capsules are drawn where the plan puts them");
    }
    const auto grip = [&](const char* name, RG::Point where, size_t across, size_t back) {
        Watch x(p.parameter(across)), y(p.parameter(back));
        const auto from = onScreen(room, plan, where);
        const juce::Point<float> by {-31.f, 24.f};
        drag(w, part, from, by);
        plan = RG::plan(p.settings());
        const bool source = across == RG::sourceX;
        const auto now = source ? plan.source : RG::Point {.5f * (plan.micLeft.x + plan.micRight.x), .5f * (plan.micLeft.y + plan.micRight.y)};
        test(x.whole(1) && y.whole(1) && x.changes > 1, std::string(name) + " drag is one gesture on each axis");
        test(close(onScreen(room, plan, now), from + by, 1.5f), std::string(name) + " stays under the pointer");
    };
    grip("Source", plan.source, RG::sourceX, RG::sourceY);
    grip("Microphone", {.5f * (plan.micLeft.x + plan.micRight.x), .5f * (plan.micLeft.y + plan.micRight.y)}, RG::micX, RG::micY);
    {
        const auto from = onScreen(room, plan, plan.source);
        drag(w, part, from, {-900, -900});
        plan = RG::plan(p.settings());
        test(std::abs(p.value(RG::sourceX) * plan.width - .3f) < .02f && std::abs(plan.source.x - .3f) < .02f,
             "Dragged past a wall, the source stops where the engine keeps it");
    }
    p.setCurrentProgram(0);
    const std::array<juce::Point<float>, 4> outwards {{{0, -1}, {1, 0}, {0, 1}, {-1, 0}}};
    const std::array<const char*, 4> names {"Far", "Right", "Near", "Left"};
    bool sizes = true, follows = true, gestures = true;
    for (size_t i = 0; i < 4; ++i) {
        for (const float way : {-1.f, 1.f}) {
            p.setCurrentProgram(0);
            settle(w.editor);
            room = roomOf(part);
            const size_t mine = i % 2 == 0 ? RG::depth : RG::width, other = i % 2 == 0 ? RG::width : RG::depth;
            const float was = p.value(mine), still = p.value(other), scale = room.getWidth() / p.value(RG::width);
            const auto n = outwards[i];
            const juce::Point<float> at {i % 2 == 0 ? room.getX() + 20.f : n.x > 0 ? room.getRight() + 5.f : room.getX() - 5.f,
                                         i % 2 == 1 ? room.getY() + 20.f : n.y > 0 ? room.getBottom() + 5.f : room.getY() - 5.f};
            Watch watch(p.parameter(mine));
            drag(w, part, at, n * (40.f * way));
            gestures = gestures && watch.whole(1) && std::abs(p.value(other) - still) < .001f;
            sizes = sizes && (p.value(mine) - was) * way > .5f;
            // Inwards, and outwards while there is glass left, the wall keeps up with the hand.
            if (way < 0 || i % 2 == 1) follows = follows && std::abs(p.value(mine) - was - way * 40.f / scale) < .02f;
            settle(w.editor);
            const auto drawn = roomOf(part);
            const auto now = RG::plan(p.settings());
            const bool scaled = std::abs(drawn.getWidth() / drawn.getHeight() - now.width / now.depth) < .02f * now.width / now.depth;
            if (!scaled) std::cout << "      " << names[i] << " wall drew " << drawn.toString() << '\n';
            sizes = sizes && scaled;
        }
    }
    test(gestures, "Each wall moves only its own dimension, in one gesture");
    test(sizes, "Each wall resizes the room both ways and the room is redrawn to scale");
    test(follows, "A dragged wall keeps up with the pointer");
    p.setCurrentProgram(0);
    settle(w.editor);
    room = roomOf(part);
    drag(w, part, {room.getX() + 20.f, room.getY() - 5.f}, {0, -2000.f});
    test(std::abs(p.value(RG::depth) - 40.f) < .01f, "A long pull reaches the largest room");
    p.set(RG::width, 2, false);
    settle(w.editor);
    room = roomOf(part);
    test(room.getWidth() > 9.f && part.getLocalBounds().toFloat().contains(room.expanded(11.f)), "The narrowest room still has an inside and stays on the glass");
}

void wallsCheck() {
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    auto& part = w.part("floorplan");
    auto& card = w.part("swatches");
    settle(w.editor);
    const auto room = roomOf(part);
    const std::array<juce::Point<float>, 4> at {{{room.getX() + 20, room.getY() - 5}, {room.getRight() + 5, room.getY() + 20},
                                                 {room.getX() + 20, room.getBottom() + 5}, {room.getX() - 5, room.getY() + 20}}};
    const std::array<const char*, 4> ids {"velvet", "cedar", "stone", "plaster"};
    const std::array<float, 4> values {RG::velvet, RG::cedar, RG::stone, RG::plaster};
    bool one = true, offered = true;
    for (size_t i = 0; i < 4; ++i) {
        for (size_t k = 0; k < 4; ++k) p.set(RG::north + k, .5f, false);
        click(w, part, at[i]);
        offered = offered && card.isVisible() && inside(w.face) && !card.getBounds().contains(at[i].toInt());
        Watch watch(p.parameter(RG::north + i));
        w.press(ids[i]);
        one = one && watch.whole(1);
        for (size_t k = 0; k < 4; ++k) one = one && std::abs(p.value(RG::north + k) - (k == i ? values[i] : .5f)) < .002f;
        click(w, part, at[i]);
        offered = offered && !card.isVisible();
    }
    test(offered, "Clicking a wall opens its swatches inside the glass, and clicking again closes them");
    test(one, "A swatch changes only its own wall, in one gesture");
    click(w, part, at[1]);
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
    w.press("stone");
    juce::ModifierKeys::currentModifiers = {};
    const auto all = [&](float v) {
        for (size_t k = 0; k < 4; ++k) if (std::abs(p.value(RG::north + k) - v) > .002f) return false;
        return true;
    };
    test(all(RG::stone), "Shift on a swatch changes all four walls");
    click(w, part, {room.getCentreX(), room.getBottom() - 12});
    click(w, part, at[2], true);
    w.press("cedar");
    test(all(RG::cedar), "Shift on a wall takes hold of all four");
    p.set(RG::kind, RG::plate, false);
    w.editor.advance();
    test(!card.isVisible(), "The swatches go when the walls do");
}

void filterCheck() {
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    auto& graph = w.part("decayGraph");
    auto& button = dynamic_cast<juce::Button&>(w.part("abbeyRoad"));
    {
        Watch low(p.parameter(RG::lowCut)), high(p.parameter(RG::highCut));
        w.press("abbeyRoad");
        settle(w.editor);
        test(std::abs(p.value(RG::lowCut) - 600) < 1 && std::abs(p.value(RG::highCut) - 10000) < 10 && low.whole(1) && high.whole(1) && button.getToggleState(),
             "Abbey Road sets 600 Hz and 10 kHz as gestures and lights");
        w.press("abbeyRoad");
        settle(w.editor);
        test(p.value(RG::lowCut) < 20.5f && p.value(RG::highCut) > 19990 && !button.getToggleState(), "Pressed again it opens the filter");
    }
    w.press("abbeyRoad");
    p.set(RG::lowCut, 300, false);
    settle(w.editor);
    test(!button.getToggleState(), "It goes out when the values no longer hold");
    // The two corners are the only places on the graph with a resize cursor.
    const auto corner = [&](bool high) {
        float first = -1, last = -1;
        for (int i = 0; i < graph.getWidth(); ++i) {
            const int x = high ? graph.getWidth() - 1 - i : i;
            graph.mouseMove(mouse(graph, float(x), 60));
            const bool on = graph.getMouseCursor() == juce::MouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            if (on && first < 0) first = float(x);
            if (on) last = float(x);
            else if (first >= 0) break;
        }
        return juce::Point<float> {.5f * (first + last), 60};
    };
    for (const bool high : {false, true}) {
        const size_t mine = high ? RG::highCut : RG::lowCut, other = high ? RG::lowCut : RG::highCut;
        const float was = p.value(mine), rest = p.value(other);
        Watch watch(p.parameter(mine));
        const auto from = corner(high);
        drag(w, graph, from, {high ? -30.f : 25.f, 0});
        settle(w.editor);
        test(watch.whole(1) && std::abs(p.value(other) - rest) < .001f && (high ? p.value(mine) < was * .8f : p.value(mine) > was * 1.2f),
             std::string(high ? "High" : "Low") + " cut corner drags its own control in one gesture");
        test(close(corner(high), from + juce::Point<float>(high ? -30.f : 25.f, 0), 1.6f), std::string(high ? "High" : "Low") + " cut corner stays under the pointer");
    }
}

void roomMotion() {
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    auto& part = w.part("floorplan");
    settle(w.editor);
    const auto areaOf = [&](const char* id, int top) {
        auto& c = w.part(id);
        return w.face.getLocalArea(&c, c.getLocalBounds()).withTrimmedTop(top);
    };
    const auto silent = render(w.editor);
    s.play(3);
    // Not long enough for the lights to go out, as they do when a host stops.
    for (int i = 0; i < 6; ++i) w.editor.advance();
    const auto sounding = render(w.editor);
    test(!same(silent, sounding, areaOf("floorplan", 24)) && !same(silent, sounding, areaOf("arrivals", 24)) && !same(silent, sounding, areaOf("decayGraph", 28)),
         "All three pictures move with the sound");
    {
        auto patched = silent.createCopy();
        juce::Graphics g(patched);
        g.reduceClipRegion(w.face.covered());
        w.editor.paintEntireComponent(g, false);
        test(same(patched, sounding, w.face.covered(), 1), "A partial repaint of the floorplan matches a full one");
    }
    for (int i = 0; i < 5; ++i) settle(w.editor);
    test(same(silent, render(w.editor), areaOf("floorplan", 24), 2), "The room empties when the host stops");
    // Point at the stone-side bounce in the strip: both pictures answer.
    auto& strip = w.part("arrivals");
    p.setCurrentProgram(4);
    settle(w.editor);
    const auto plain = render(w.editor);
    bool found = false;
    for (int x = 30; x < strip.getWidth() && !found; ++x) {
        strip.mouseMove(mouse(strip, float(x), 80));
        w.editor.advance();
        found = !same(plain, render(w.editor), areaOf("floorplan", 24)) && !same(plain, render(w.editor), areaOf("arrivals", 0));
    }
    test(found, "Pointing at a stick lights its ray");
    strip.mouseExit(mouse(strip, 0, 0));
    w.editor.advance();
    test(same(plain, render(w.editor), areaOf("floorplan", 24)), "And leaving puts it out");
    // Moving the microphones moves the sticks.
    const auto room = roomOf(part);
    const auto plan = RG::plan(p.settings());
    const auto mics = onScreen(room, plan, {.5f * (plan.micLeft.x + plan.micRight.x), .5f * (plan.micLeft.y + plan.micRight.y)});
    drag(w, part, mics, {30, 10});
    settle(w.editor);
    test(!same(plain, render(w.editor), areaOf("arrivals", 24)), "Dragging the microphones moves the sticks");
    // An editor closed in the middle of a drag must not leave a gesture open.
    Watch open(p.parameter(RG::sourceX));
    {
        Window brief(p);
        settle(brief.editor);
        auto& there = brief.part("floorplan");
        const auto now = RG::plan(p.settings());
        there.mouseDown(mouse(there, onScreen(room, now, now.source).x, onScreen(room, now, now.source).y));
    }
    test(open.whole(1), "Closing the window mid-drag ends the gesture");
    test(s.sane && s.heard > .05f, "The room comes through the processor");
}

void roomLearning() {
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    auto& drawer = w.drawer();
    test(drawer.isVisible() && !drawer.isOpen() && w.part("arrivals").isVisible() && apart(w.face) && inside(w.face),
         "Roomglass starts in Learn with the notebook closed");
    dynamic_cast<juce::Button&>(w.part("learn")).setToggleState(false, juce::sendNotificationSync);
    w.editor.advance();
    test(p.value(RG::learn) < .5f && !drawer.isVisible() && !w.part("arrivals").isVisible() && w.part("floorplan").isVisible() &&
         w.part("decayGraph").isVisible() && apart(w.face) && inside(w.face), "Mix keeps the floorplan and the decay graph and puts the lessons away");
    p.set(RG::listen, RG::lateOnly, false);
    for (int i = 0; i < p.getNumPrograms(); ++i) p.setCurrentProgram(i);
    test(p.value(RG::learn) < .5f && juce::roundToInt(p.value(RG::listen)) == RG::lateOnly, "Presets leave Listen and Learn alone");
    p.set(RG::learn, 1, false);
    w.editor.advance();
    w.press("spine");
    test(drawer.isOpen() && drawer.page() == -1 && inside(w.face) && apart(w.face) && w.part("floorplan").getWidth() >= 380,
         "The open notebook leaves the floorplan 380 wide");
    bool fits = true, ranges = true, gestures = true, heard = true;
    for (int i = 0; i < roomglass::Plugin::lessonCount; ++i) {
        if (i == 0) w.press("lesson1");
        else w.press("forward");
        const bool fit = drawer.page() == i && drawer.fits() && inside(w.face) && apart(w.face);
        if (!fit) std::cout << "      lesson " << i + 1 << " does not fit\n";
        fits = fits && fit;
        for (size_t k = 0; k < RG::count; ++k) p.set(k, p.specs[k].high, false);
        Watch watch(p.parameter(RG::late));
        w.press("setUp");
        gestures = gestures && watch.whole(1);
        for (size_t k = 0; k < RG::count; ++k)
            ranges = ranges && std::isfinite(p.value(k)) && p.value(k) >= p.specs[k].low && p.value(k) <= p.specs[k].high;
        ranges = ranges && p.value(RG::listen) < .5f && p.value(RG::learn) > .5f;
        s.play(6); // the first bar still carries the tail of everything turned up
        s.heard = 0;
        s.play(6);
        const bool level = s.heard > .02f && s.heard < 1.f;
        if (!level) std::cout << "      lesson " << i + 1 << " peaks at " << s.heard << '\n';
        heard = heard && level;
    }
    test(fits, "All nine lessons fit their page");
    test(ranges && gestures, "Set it up leaves every Roomglass control in range on all nine lessons, with gestures");
    test(heard, "Every Roomglass starting point sounds, without overloading");
    w.press("back");
    test(drawer.page() == 7, "Back turns one Roomglass page");
    juce::MemoryBlock state;
    p.getStateInformation(state);
    roomglass::Plugin copy;
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    Window again(copy);
    test(again.drawer().isOpen() && again.drawer().page() == 7, "A reopened Roomglass session finds the same page");
    auto old = p.snapshot();
    old->removeChildElement(old->getChildByName("GuidedEars"), true);
    roomglass::Plugin earlier;
    test(earlier.restore(*old, false) && !earlier.drawerOpen.load() && std::abs(earlier.value(RG::width) - p.value(RG::width)) < .001f,
         "A Roomglass state without a bookmark still loads");
    w.press("contents");
    w.press("spine");
    test(!drawer.isOpen() && apart(w.face) && inside(w.face), "The spine closes the Roomglass notebook");
}

// What each lesson promises, asked of the engine's own numbers.
void lessonFacts() {
    roomglass::Plugin p;
    Window w(p);
    w.press("spine");
    const auto begin = [&](int i) {
        w.press("contents");
        w.press("lesson" + String(i));
        w.press("setUp");
        return RG::plan(p.settings());
    };
    const auto paper = [&](float material) {
        for (size_t i = 0; i < 4; ++i) p.set(RG::north + i, material, false);
        return RG::plan(p.settings());
    };
    const auto near = begin(2);
    test(near.distance < near.critical, "Lesson 2 starts inside the ring");
    p.set(RG::micY, .05f, false);
    const auto far = RG::plan(p.settings());
    test(far.distance > 4.f * far.critical, "Lesson 2 can walk well outside it");
    const auto stone = begin(3), velvet = paper(RG::velvet);
    test(stone.rt60[6] > 4.f * velvet.rt60[6] && velvet.rt60[0] > 2.f * velvet.rt60[6], "Lesson 3: velvet shortens the tail, treble most");
    const auto hard = begin(4);
    float first = 0, others = 0;
    for (int i = 0; i < hard.count; ++i) {
        const auto& b = hard.bounces[size_t(i)];
        const float g = .5f * (b.left + b.right);
        if (b.order == 1 && b.wall[0] == RG::northWall) first = g;
        else others = std::max(others, g);
    }
    test(first > 2.f * others, "Lesson 4: the stone wall's bounce stands 6 dB clear of the rest");
    const auto little = begin(5);
    p.set(RG::width, 20, false);
    p.set(RG::depth, 20, false);
    const auto soft = paper(RG::velvet);
    p.set(RG::decay, 4, false);
    test(soft.rt60[4] < .5f * little.rt60[4] && RG::plan(p.settings()).rt60[4] > little.rt60[4],
         "Lesson 5: the big soft room is shorter until Decay makes up the difference");
}

void roomAlbum() {
    if (out == File{}) return;
    Stay s;
    auto& p = s.plugin;
    Window w(p);
    const auto photo = [&](const String& name, int width = 1000, float pixels = 1.f) {
        takePhoto(w.editor, "Roomglass" + name, width, pixels, [&] { s.play(.05f); });
    };
    // Just after the phrase ends, with the tail falling.
    const auto listen = [&] { s.at = 0; s.play(3.25f); };
    listen();
    photo("-small", 750);
    photo("-large", 1400);
    photo("-retina", 1000, 2.f);
    listen();
    photo("");
    for (const auto& [name, program] : std::array<std::pair<const char*, int>, 4> {{{"plate", 6}, {"spring", 8}, {"hall", 10}, {"room", 3}}}) {
        p.setCurrentProgram(program);
        listen();
        photo("-type-" + String(name));
    }
    p.setCurrentProgram(4);
    for (const auto* name : {"Direct", "Early", "Late"}) {
        w.press(name);
        listen();
        photo("-listen-" + String(name).toLowerCase());
    }
    p.set(RG::kind, RG::plate, true);
    w.press("Early");
    listen();
    photo("-plate-early");
    w.press("All");
    p.setCurrentProgram(0);
    settle(w.editor);
    auto& part = w.part("floorplan");
    for (size_t i = 0; i < 4; ++i) p.set(RG::north + i, static_cast<float>(i) / 3.f, false);
    p.set(RG::micY, .35f, false);
    settle(w.editor);
    auto room = roomOf(part);
    click(w, part, {room.getRight() + 5, room.getY() + 20});
    listen();
    photo("-wall");
    click(w, part, {room.getX() + 20, room.getY() - 5});
    photo("-wall-far");
    click(w, part, {room.getX() + 20, room.getY() - 5});
    p.setCurrentProgram(2);
    listen();
    photo("-stairwell");
    p.setCurrentProgram(11);
    listen();
    photo("-cathedral");
    p.set(RG::width, 40, false);
    p.set(RG::depth, 12, false);
    photo("-wide");
    p.setCurrentProgram(4);
    settle(w.editor);
    auto& strip = w.part("arrivals");
    for (int x = strip.getWidth() / 3; x > 20; --x) strip.mouseMove(mouse(strip, float(x), 80));
    strip.mouseMove(mouse(strip, float(strip.getWidth()) * .34f, 80));
    photo("-pointed");
    strip.mouseExit(mouse(strip, 0, 0));
    p.setCurrentProgram(0);
    w.press("abbeyRoad");
    p.set(RG::predelay, 60, false);
    listen();
    photo("-abbey-road");
    p.setCurrentProgram(0);
    w.press("spine");
    listen();
    photo("-lessons");
    for (int i = 1; i <= roomglass::Plugin::lessonCount; ++i) {
        w.press("contents");
        w.press("lesson" + String(i));
        w.press("setUp");
        listen();
        photo("-lesson-" + String(i).paddedLeft('0', 2));
        if (i == 2) photo("-lesson-small", 750);
    }
    w.press("spine");
    p.set(RG::learn, 0, true);
    p.setCurrentProgram(10);
    listen();
    photo("-mix");
    photo("-mix-small", 750);
    p.setCurrentProgram(6);
    listen();
    photo("-mix-plate");
}

// ---- Bandglass

// Something in every octave: a bass, a strummed chord, a sung line and a brushed top.
float song(float t) {
    t = std::fmod(t, 4.f);
    float y = 0;
    for (int i = 0; i < 8; ++i) {
        const auto s = t - .5f * static_cast<float>(i);
        if (s < 0 || s > 1.4f) continue;
        for (const float f : {98.f, 146.8f, 196.f, 246.9f, 392.f}) y += .17f * pluck(s - f * .00004f, f, 2.6f);
        if (i % 2 == 0) y += .3f * std::sin(tau * 49.f * s) * std::exp(-3.f * s) * smooth(s * 90.f);
    }
    const float phrase = smooth((t - .6f) * 5.f) * smooth((3.4f - t) * 4.f);
    for (int h = 1; h <= 24; ++h)
        y += .07f * phrase * std::sin(tau * 293.7f * float(h) * t + .05f * float(h) * std::sin(tau * 5.f * t)) / std::sqrt(static_cast<float>(h));
    Random noise {static_cast<uint32_t>(t * float(sr)) * 2654435761u + 1u};
    y += .035f * noise.bipolar() * (.4f + std::exp(-14.f * std::fmod(t, .25f)));
    return std::clamp(y * .8f, -.97f, .97f);
}
float hush(float) { return 0.f; }
using Desk = Player<bandglass::Plugin, song, 4>;
using Quiet = Player<bandglass::Plugin, hush, 4>;

constexpr std::array<const char*, 7> bandNames {"Low cut", "Low shelf", "Low", "Mid", "High", "High shelf", "High cut"};
// The middle of a dot, found only from what the pointer is told while it wanders over the glass.
juce::Point<float> dot(Window& w, int band) {
    auto& scope = w.part("scope");
    const auto wanted = String(bandNames[size_t(band)]) + ":";
    juce::Point<float> sum;
    int n = 0;
    for (int y = 24; y < scope.getHeight() - 40; y += 2)
        for (int x = 0; x < scope.getWidth(); x += 2) {
            scope.mouseMove(mouse(scope, float(x), float(y)));
            if (!scope.getProperties()["help"].toString().startsWith(wanted)) continue;
            sum += {float(x), float(y)};
            ++n;
        }
    scope.mouseExit(mouse(scope, 0, 0));
    return n == 0 ? juce::Point<float> {-1, -1} : sum / float(n);
}
juce::MouseEvent keyed(juce::Component& target, juce::Point<float> from, juce::Point<float> to, int modifiers) {
    return {juce::Desktop::getInstance().getMainMouseSource(), to, juce::ModifierKeys::leftButtonModifier | modifiers, 1.f, 0.f, 0.f, 0.f, 0.f,
            &target, &target, juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, from != to};
}
void pullWith(Window& w, juce::Component& part, juce::Point<float> from, juce::Point<float> by, int modifiers) {
    part.mouseDown(keyed(part, from, from, modifiers));
    for (int i = 1; i <= 4; ++i) part.mouseDrag(keyed(part, from, from + by * (float(i) / 4.f), modifiers));
    part.mouseUp(keyed(part, from, from + by, modifiers));
    w.editor.advance();
}
juce::Slider& dial(Window& w, size_t parameter) { return dynamic_cast<juce::Slider&>(w.part(BG::controls[parameter].id)); }
constexpr std::array<size_t, 7> hzOf {BG::lowCut, BG::lowShelf, BG::lowFreq, BG::midFreq, BG::highFreq, BG::highShelf, BG::highCut};
constexpr std::array<size_t, 7> gainOf {BG::count, BG::lowShelfGain, BG::lowGain, BG::midGain, BG::highGain, BG::highShelfGain, BG::count};
constexpr std::array<size_t, 7> qOf {BG::count, BG::count, BG::lowQ, BG::midQ, BG::highQ, BG::count, BG::count};
constexpr std::array<size_t, 7> onOf {BG::count, BG::lowShelfOn, BG::lowOn, BG::midOn, BG::highOn, BG::highShelfOn, BG::count};

void bandControls() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    const std::array<std::pair<size_t, juce::StringArray>, 3> groups {{
        {BG::type, {"Clean", "Console", "Passive"}}, {BG::listen, {"Output", "Dry", "Delta"}}, {BG::slope, {"12 dB", "24 dB"}}}};
    for (const auto& [parameter, names] : groups) {
        const std::string tag = std::string("Bandglass ") + p.specs[parameter].name;
        auto& part = dynamic_cast<dawn::ui::glass::Switch&>(w.part(p.specs[parameter].id));
        bool clicks = true, follows = true;
        for (int i = names.size(); --i >= 0;) {
            p.set(parameter, i == 0 ? 1.f : 0.f, false);
            Watch watch(p.parameter(parameter));
            dynamic_cast<juce::Button&>(*Window::find(part, names[i])).onClick();
            clicks = clicks && juce::roundToInt(p.value(parameter)) == i && watch.whole(1) && part.selected() == i;
            p.set(parameter, i == 0 ? 1.f : 0.f, false);
            p.set(parameter, static_cast<float>(i), false);
            follows = follows && part.selected() == i;
        }
        test(clicks && follows, tag + " switch sets its parameter in one gesture and follows the host");
    }
    p.setCurrentProgram(0);
    w.press("Clean");
    // Every parameter has a control, and moving either end moves the other.
    bool bound = true;
    for (size_t i = 0; i < BG::count; ++i) {
        const auto& spec = p.specs[i];
        if (spec.unit == dawn::Unit::choice || spec.unit == dawn::Unit::toggle) continue;
        auto& knob = dial(w, i);
        for (const float share : {.8f, .3f}) {
            const float v = spec.low + share * (spec.high - spec.low);
            p.set(i, v, false);
            bound = bound && std::abs(knob.getValue() - double(v)) < .06;
        }
        knob.setValue(knob.getMaximum(), juce::sendNotificationSync);
        bound = bound && std::abs(p.value(i) - spec.high) < .001f;
    }
    test(bound, "Every Bandglass knob is bound to its parameter both ways");
    p.setCurrentProgram(0);
    w.editor.advance();

    bool rows = true, laid = true, readouts = true;
    for (int band = 0; band < 7; ++band) {
        w.press("band" + String(band + 1));
        for (int other = 0; other < 7; ++other) {
            const auto i = size_t(other);
            const bool mine = other == band;
            if (gainOf[i] == BG::count) continue;
            rows = rows && dial(w, hzOf[i]).isVisible() == mine && dial(w, gainOf[i]).isVisible() == mine && w.part(p.specs[onOf[i]].id).isVisible() == mine;
            if (qOf[i] != BG::count) rows = rows && dial(w, qOf[i]).isVisible() == mine;
        }
        const bool gained = gainOf[size_t(band)] != BG::count;
        rows = rows && p.selected.load() == band && w.part("flip").isVisible() == gained && w.part("solo").isVisible() == gained &&
               dial(w, BG::lowCut).isVisible() && dial(w, BG::highCut).isVisible() && dial(w, BG::output).isVisible() && w.part("slope").isVisible();
        laid = laid && inside(w.face) && apart(w.face);
        for (const auto i : {hzOf[size_t(band)], gainOf[size_t(band)], qOf[size_t(band)]})
            if (gained && i != BG::count) readouts = readouts && dial(w, i).getTextFromValue(dial(w, i).getValue()) == dawn::display(p.specs[i], p.value(i));
    }
    test(rows, "Choosing a band shows its own knobs and switches and no others");
    test(laid, "No band's controls overlap or leave the face");
    test(readouts, "Each band's knobs print its values");
    for (int width : {750, 1000, 1750}) {
        w.editor.setSize(width, juce::roundToInt(width * .64));
        w.editor.advance();
        test(render(w.editor).getWidth() == width, "Bandglass draws at " + std::to_string(width) + " wide");
    }
    w.editor.setSize(1000, 640);

    w.press("band4");
    p.set(BG::midGain, 6, false);
    {
        Watch watch(p.parameter(BG::midGain));
        w.press("flip");
        test(std::abs(p.value(BG::midGain) + 6.f) < .01f && watch.whole(1), "Flip turns +6 into -6 in one gesture");
        w.press("flip");
        test(std::abs(p.value(BG::midGain) - 6.f) < .01f, "And back");
    }
    {
        auto& on = dynamic_cast<juce::Button&>(w.part("midOn"));
        Watch watch(p.parameter(BG::midOn));
        on.setToggleState(false, juce::sendNotificationSync);
        test(p.value(BG::midOn) < .5f && watch.whole(1), "On takes the band out");
        p.set(BG::midOn, 1, false);
        test(on.getToggleState(), "And follows the host back in");
    }
    {
        Watch watch(p.parameter(BG::solo));
        w.press("solo");
        test(juce::roundToInt(p.value(BG::solo)) == BG::bellMid && dynamic_cast<juce::Button&>(w.part("solo")).getToggleState(), "Solo plays the chosen band");
        w.press("band5");
        test(juce::roundToInt(p.value(BG::solo)) == BG::bellHigh, "Solo follows the hand to another band");
        w.press("band7");
        test(p.value(BG::solo) < .5f && watch.whole(3), "Taking hold of a cut ends Solo");
        w.press("band4");
        w.press("solo");
        w.press("solo");
        test(p.value(BG::solo) < .5f, "A second press ends Solo");
        w.press("solo");
        p.set(BG::source, 1, false);
        bandglass::Plugin later;
        test(later.restore(*p.snapshot(), false) && later.value(BG::solo) < .5f && later.value(BG::source) < .5f && std::abs(later.value(BG::midGain) - 6.f) < .01f,
             "A saved session never opens with Solo or the noise on");
        p.set(BG::source, 0, false);
    }
    {
        Window brief(p);
    }
    test(p.value(BG::solo) < .5f, "Closing the window ends Solo");
    {
        Watch watch(p.parameter(BG::source));
        w.press("noise");
        const bool on = p.value(BG::source) > .5f;
        w.press("noise");
        test(on && p.value(BG::source) < .5f && watch.whole(2), "Noise swaps the source and swaps it back");
    }
    // A preset opens on the band it is about.
    const std::array<std::pair<int, int>, 6> about {{{0, 3}, {2, 2}, {3, 2}, {5, 5}, {8, 0}, {11, 3}}};
    bool ready = true;
    for (const auto& [program, band] : about) {
        p.setCurrentProgram(program);
        w.editor.advance();
        ready = ready && p.selected.load() == band;
    }
    test(ready, "A preset opens with its own band in hand");
}

void dotsCheck() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    auto& scope = w.part("scope");
    for (const auto& [i, v] : std::array<std::pair<size_t, float>, 8> {{{BG::lowCut, 40}, {BG::lowShelf, 100}, {BG::lowShelfGain, 6}, {BG::lowFreq, 300},
             {BG::lowGain, -6}, {BG::midGain, 6}, {BG::highFreq, 3500}, {BG::highCut, 15000}}}) p.set(i, v, false);
    p.set(BG::highGain, -8, false);
    p.set(BG::highShelfGain, 4, false);
    settle(w.editor);
    const auto start = p.settings();
    const auto reset = [&] { for (size_t i = 0; i < BG::count; ++i) p.set(i, start[i], false); w.editor.advance(); };
    bool found = true, sideways = true, upright = true, gestures = true, alone = true, stays = true;
    for (int band = 0; band < 7; ++band) {
        reset();
        const auto k = size_t(band);
        const auto from = dot(w, band);
        found = found && from.x > 0;
        const juce::Point<float> by {band == 6 ? -30.f : 26.f, band % 2 == 0 ? 21.f : -21.f};
        Watch hz(p.parameter(hzOf[k]));
        const float was = p.value(hzOf[k]), level = gainOf[k] == BG::count ? 0.f : p.value(gainOf[k]);
        {
            Watch gain(p.parameter(gainOf[k] == BG::count ? size_t(BG::output) : gainOf[k]));
            drag(w, scope, from, by);
            gestures = gestures && hz.whole(1) && hz.changes > 1 && gain.whole(gainOf[k] == BG::count ? 0 : 1);
        }
        sideways = sideways && (p.value(hzOf[k]) - was) * by.x > 0;
        if (gainOf[k] != BG::count) upright = upright && (p.value(gainOf[k]) - level) * by.y < 0;
        for (size_t i = 0; i < BG::count; ++i)
            if (i != hzOf[k] && i != gainOf[k]) alone = alone && std::abs(p.value(i) - start[i]) < .001f;
        const auto now = dot(w, band);
        const bool kept = std::abs(now.x - from.x - by.x) < 1.6f && std::abs(now.y - from.y - (gainOf[k] == BG::count ? 0.f : by.y)) < 1.6f;
        if (!kept) std::cout << "      band " << band + 1 << " from " << from.toString() << " to " << now.toString() << '\n';
        stays = stays && kept && p.selected.load() == band;
    }
    test(found, "All seven dots can be found with the pointer");
    test(sideways && upright, "Right is higher in pitch and up is louder, on every dot");
    test(gestures, "Each drag is one gesture on each control it moves");
    test(alone, "A drag moves its own band and nothing else, and cuts only sideways");
    test(stays, "The dot stays under the pointer and becomes the chosen band");

    reset();
    const auto mid = dot(w, 3);
    {
        Watch hz(p.parameter(BG::midFreq)), gain(p.parameter(BG::midGain));
        click(w, scope, mid);
        test(hz.changes + gain.changes + hz.begun + gain.begun == 0, "A plain click only chooses, and writes nothing");
    }
    drag(w, scope, mid, {0, -20});
    const float whole = p.value(BG::midGain) - 6.f;
    reset();
    pullWith(w, scope, mid, {0, -20}, juce::ModifierKeys::shiftModifier);
    const float fine = p.value(BG::midGain) - 6.f;
    test(fine > 0.f && fine < .3f * whole, "Shift makes the same drag finer");
    reset();
    {
        Watch q(p.parameter(BG::midQ)), gain(p.parameter(BG::midGain));
        pullWith(w, scope, mid, {0, -45}, juce::ModifierKeys::altModifier);
        test(std::abs(p.value(BG::midQ) - 2.f) < .05f && q.whole(1) && gain.changes == 0, "Option-drag changes Q alone, upwards for narrower");
    }
    reset();
    {
        Watch q(p.parameter(BG::midQ));
        juce::MouseWheelDetails wheel {0.f, .25f, false, false, false};
        scope.mouseWheelMove(mouse(scope, mid.x, mid.y), wheel);
        const float up = p.value(BG::midQ);
        wheel.deltaY = -.25f;
        scope.mouseWheelMove(mouse(scope, mid.x, mid.y), wheel);
        test(up > 1.2f && std::abs(p.value(BG::midQ) - 1.f) < .01f && q.whole(2), "The wheel narrows a bell and widens it again");
        const auto shelf = dot(w, 5);
        const auto before = p.settings();
        scope.mouseWheelMove(mouse(scope, shelf.x, shelf.y), wheel);
        test(before == p.settings(), "The wheel does nothing to a shelf");
    }
    {
        Watch on(p.parameter(BG::midOn));
        click(w, scope, {-50, -50});
        scope.mouseDown(keyed(scope, mid, mid, juce::ModifierKeys::commandModifier));
        scope.mouseUp(keyed(scope, mid, mid, juce::ModifierKeys::commandModifier));
        test(p.value(BG::midOn) < .5f && on.whole(1), "Cmd-click takes a band out");
        p.set(BG::midOn, 1, false);
    }
    bool zeroed = true;
    for (int band = 0; band < 7; ++band) {
        const auto k = size_t(band);
        const auto at = dot(w, band);
        // As a real double click arrives.
        scope.mouseDown(mouse(scope, at.x, at.y));
        scope.mouseUp(mouse(scope, at.x, at.y));
        scope.mouseDown(mouse(scope, at.x, at.y));
        scope.mouseDoubleClick(mouse(scope, at.x, at.y));
        scope.mouseUp(mouse(scope, at.x, at.y));
        w.editor.advance();
        zeroed = zeroed && (band == 0 ? p.value(BG::lowCut) < 20.01f : band == 6 ? p.value(BG::highCut) > 19999.f : std::abs(p.value(gainOf[k])) < .01f);
    }
    test(zeroed, "Double-click returns a gain to 0 dB and a cut to its end stop");
    p.set(BG::midFreq, 1000, false);
    p.set(BG::highFreq, 1000, false);
    w.press("band5");
    drag(w, scope, dot(w, 4), {25, 0});
    test(p.value(BG::highFreq) > 1050.f && std::abs(p.value(BG::midFreq) - 1000.f) < .1f, "Of two dots in one place, the chosen one moves");
    Watch open(p.parameter(BG::midFreq));
    {
        Window brief(p);
        settle(brief.editor);
        auto& there = brief.part("scope");
        const auto at = dot(brief, 3);
        there.mouseDown(pull(there, at, at));
        there.mouseDrag(pull(there, at, at + juce::Point<float>(12, 0)));
        test(open.begun == 1 && open.ended == 0, "A drag holds its gesture open");
    }
    test(open.whole(1), "Closing the window mid-drag ends the Bandglass gesture");
}

void bandPictures() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    auto& scope = w.part("scope");
    const auto area = w.face.getLocalArea(&scope, scope.getLocalBounds()).withTrimmedTop(24);
    const auto glassOnly = area.withTrimmedBottom(42);
    settle(w.editor);
    const auto empty = render(w.editor);
    settle(w.editor);
    test(same(empty, render(w.editor), area), "Bandglass holds still in silence");
    s.play(2);
    for (int i = 0; i < 10; ++i) w.editor.advance();
    const auto first = render(w.editor);
    s.play(.21f);
    for (int i = 0; i < 4; ++i) w.editor.advance();
    const auto second = render(w.editor);
    test(!same(empty, first, glassOnly) && !same(first, second, glassOnly), "The spectrum moves with the sound");
    {
        auto patched = first.createCopy();
        juce::Graphics g(patched);
        g.reduceClipRegion(w.face.covered());
        w.editor.paintEntireComponent(g, false);
        test(same(patched, second, w.face.covered(), 1), "A partial repaint of Bandglass matches a full one");
    }
    for (int i = 0; i < 12; ++i) settle(w.editor);
    test(same(empty, render(w.editor), glassOnly, 2), "The spectrum sinks when the host stops");

    std::vector<juce::Image> seen {render(w.editor)};
    bool states = true;
    const auto differs = [&] {
        w.editor.advance();
        seen.push_back(render(w.editor));
        for (size_t i = 0; i + 1 < seen.size(); ++i) states = states && !same(seen[i], seen.back(), glassOnly);
    };
    w.press("Delta"); differs();
    w.press("Dry"); differs();
    w.press("Output");
    w.press("solo"); differs();
    w.press("solo");
    w.press("noise"); differs();
    w.press("noise");
    test(states, "Output, Delta, Dry, Solo and Noise each have their own picture");

    // The line under the picture says what the Type gives.
    const auto line = area.withTop(area.getBottom() - 41).withHeight(20);
    p.set(BG::midQ, 2, false);
    std::vector<juce::Image> lines;
    for (const auto* name : {"Clean", "Console", "Passive"}) { w.press(name); lines.push_back(render(w.editor)); }
    test(!same(lines[0], lines[1], line) && !same(lines[1], lines[2], line), "Type changes the Q given under the picture");
    test(!same(lines[0], lines[1], glassOnly) && !same(lines[1], lines[2], glassOnly), "Type changes the drawn curve");
    w.press("Clean");
    // The curve really is where the engine says: look for its ivory at the peak.
    p.setCurrentProgram(0);
    settle(w.editor);
    const auto peak = dot(w, 3);
    const auto image = render(w.editor);
    const auto x = juce::roundToInt(peak.x) + scope.getX(), zero = scope.getY();
    p.set(BG::midGain, -6, false);
    settle(w.editor);
    const auto low = dot(w, 3);
    test(low.y > peak.y + 40 && !same(image, render(w.editor), {x - 30, zero + juce::roundToInt(peak.y) - 4, 60, 60}), "The curve goes where its dot goes");
}

void matchCheck() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    p.setCurrentProgram(6);
    w.editor.advance();
    p.set(BG::output, 3, false);
    test(!w.part("output").isEnabled() && dial(w, BG::output).getTextFromValue(3).isEmpty(), "Output is dimmed while Match has the level");
    w.press("match");
    test(std::abs(p.value(BG::output) - 3.f) < .01f && w.part("output").isEnabled(), "With nothing measured, Match off leaves Output alone");
    w.press("match");
    s.play(12);
    w.editor.advance();
    {
        p.set(BG::match, 0, false);
        w.editor.advance();
        const float left = p.value(BG::output);
        p.set(BG::match, 1, false);
        w.editor.advance();
        test(std::abs(left - 3.f) < .01f, "A host switching Match off leaves Output alone");
    }
    const float found = p.engine.view.matched.load();
    const auto loudness = [&] {
        double sum = 0;
        Buffer audio(2, block);
        juce::MidiBuffer midi;
        for (int left = 4 * sr / block; left > 0; --left, s.at += block) {
            for (int i = 0; i < block; ++i) for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, song(float((s.at + i) % (4 * sr)) / sr));
            p.processBlock(audio, midi);
            const double r = double(audio.getRMSLevel(0, 0, block));
            sum += r * r;
        }
        return 10 * std::log10(sum);
    };
    const double held = loudness();
    Watch watch(p.parameter(BG::output));
    w.press("match");
    const double freed = loudness();
    test(found < -1.f && watch.whole(1) && std::abs(p.value(BG::output) - p.engine.view.matched.load() - found) < .4f, "Match off copies the gain it found into Output");
    if (std::abs(freed - held) > .3) std::cout << "      " << held << " then " << freed << " dB\n";
    test(std::abs(freed - held) < .3, "And the level does not jump");
    p.set(BG::match, 1, false);
    p.set(BG::output, 0, false);
    s.play(6);
    w.press("learn");
    test(p.value(BG::learn) < .5f && p.value(BG::match) < .5f && p.value(BG::output) < -1.f && !w.drawer().isVisible() && !w.part("play").isVisible() &&
         inside(w.face) && apart(w.face), "Learn off puts away the lessons and Match, and keeps the level");
    w.press("learn");
    test(p.value(BG::learn) > .5f && p.value(BG::match) > .5f && w.drawer().isVisible(), "Learn on brings them back");
    p.set(BG::match, 0, false);
    p.set(BG::learn, 0, false);
    w.editor.advance();
    p.set(BG::learn, 1, false);
    w.editor.advance();
    test(p.value(BG::match) < .5f, "A host changing Bandglass Learn leaves Match alone");

    // A host stores 0 dB as a few ten-millionths. Flat must still mean nothing in circuit,
    // or Match would take seconds to let go of a curve that is no longer there.
    Desk plain;
    plain.plugin.setCurrentProgram(6);
    plain.play(1);
    plain.plugin.setCurrentProgram(11);
    bool none = true;
    for (size_t i = 0; i < BG::bands; ++i) none = none && !BG::shape(plain.plugin.settings(), static_cast<BG::Band>(i)).active;
    test(none, "Flat through a host's parameters leaves no band in circuit");
}

void bandLearning() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    p.setCurrentProgram(1);
    p.set(BG::output, 2.5f, false);
    w.editor.advance();
    const auto mine = p.settings();
    w.press("spine");
    auto& drawer = w.drawer();
    test(drawer.isOpen() && drawer.page() == -1 && inside(w.face) && apart(w.face) && w.part("scope").getWidth() >= 640, "The open notebook leaves the Bandglass picture 640 wide");
    // What each page promises, read back from the engine after its button is pressed.
    const auto check = [&](int lesson, const BG::Settings& now) {
        const auto shape = [&](BG::Band b) { return BG::shape(now, b); };
        int count = 0;
        for (int b = 0; b < 7; ++b) {
            // The host's own rounding can leave a gain a millionth of a decibel from zero.
            const auto x = shape(static_cast<BG::Band>(b));
            count += x.active && (b == 0 || b == 6 || std::abs(x.gainDb) > .04f);
        }
        const auto is = [](float a, float b) { return std::abs(a - b) < .01f * std::max(1.f, std::abs(b)); };
        const auto bell = [&](BG::Band b, float hz, float db, float q) { const auto x = shape(b); return x.active && is(x.hz, hz) && is(x.gainDb, db) && is(x.q, q); };
        const bool plain = juce::roundToInt(now[BG::type]) == BG::clean && now[BG::listen] < .5f && now[BG::solo] < .5f && std::abs(now[BG::output]) < .01f &&
                           (now[BG::match] > .5f) == (lesson != 2) && count == 1;
        switch (lesson) {
            case 1: return plain && bell(BG::bellMid, 1000, 9, 1);
            case 2: return plain && shape(BG::shelfHigh).active && is(shape(BG::shelfHigh).gainDb, 9);
            case 3: return plain && bell(BG::bellLow, 150, 10, 8);
            case 4: return plain && shape(BG::cutLow).active && is(shape(BG::cutLow).hz, 40);
            case 5: return plain && bell(BG::bellLow, 300, -4, 1);
            case 6: return plain && bell(BG::bellHigh, 3400, 4, 1) && is(now[BG::highShelf], 10000) && is(now[BG::highShelfGain], 4);
            case 7: return plain && bell(BG::bellMid, 1000, 6, .5f);
            case 8: return plain && bell(BG::bellHigh, 5000, 6, 1) && is(now[BG::highShelf], 5000) && is(now[BG::highShelfGain], 6);
            case 9: return plain && bell(BG::bellMid, 1000, 4, 2);
            case 10: return plain && bell(BG::bellMid, 2500, -4, 1);
            default: return false;
        }
    };
    const std::array<int, 10> hands {3, 5, 2, 0, 2, 4, 3, 4, 3, 3};
    bool fits = true, promises = true, gestures = true;
    for (int i = 0; i < bandglass::Plugin::lessonCount; ++i) {
        if (i == 0) w.press("lesson1");
        else w.press("forward");
        const bool fit = drawer.page() == i && drawer.fits() && inside(w.face) && apart(w.face);
        if (!fit) std::cout << "      lesson " << i + 1 << " does not fit\n";
        fits = fits && fit;
        if (i == 10) break;
        s.play(1.5f); // with sound measured, so that Match has something to hand over if it wrongly tries
        // From the worst place a learner could have left things.
        for (size_t k = 0; k < BG::count; ++k) if (k != BG::learn && k != BG::source) p.set(k, p.specs[k].high, false);
        Watch watch(p.parameter(BG::lowShelfGain));
        w.press("setUp");
        const bool good = check(i + 1, p.settings()) && p.selected.load() == hands[size_t(i)];
        if (!good) std::cout << "      lesson " << i + 1 << " is not set as described\n";
        promises = promises && good;
        gestures = gestures && watch.whole(1);
    }
    test(fits, "All eleven Bandglass lessons fit their page");
    test(promises && gestures, "Set it up does what each lesson says, with gestures, and hands over the right band");
    {
        // Lessons 7 and 9 quote what the engine does.
        auto v = BG::presets[11].values;
        const auto given = [&](float type, float gain, float q) { v[BG::type] = type; v[BG::midGain] = gain; v[BG::midQ] = q; return BG::shape(v, BG::bellMid).q; };
        test(given(BG::console, 12, 2) > given(BG::console, 4, 2) * 1.8f && given(BG::passive, 4, 12) < .9f && std::abs(given(BG::clean, 12, 2) - 2.f) < .001f,
             "Lesson 9: Console narrows as it rises and Passive stays broad");
    }
    test(w.part("putBack").isVisible(), "The way back is on show after a lesson has moved the knobs");
    // The first lesson above was pressed after every knob had been thrown to its top, so start again for this one.
    w.press("putBack");
    test(!w.part("putBack").isVisible() && !p.kept.has_value(), "It goes when it has been used");
    for (size_t i = 0; i < BG::count; ++i) p.set(i, mine[i], false);
    w.press("contents");
    w.press("lesson3");
    w.press("setUp");
    w.press("forward");
    w.press("setUp");
    w.press("putBack");
    bool back = true;
    for (size_t i = 0; i < BG::count; ++i) back = back && std::abs(p.value(i) - mine[i]) < .001f;
    test(back, "My settings back undoes two lessons in a row");
    w.press("back");
    w.press("band6");
    p.level.store(2);
    p.asked.store(7);
    p.right.store(5);
    p.streak.store(1);
    juce::MemoryBlock state;
    p.getStateInformation(state);
    bandglass::Plugin copy;
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    Window again(copy);
    test(again.drawer().isOpen() && again.drawer().page() == 2 && copy.selected.load() == 5 && dial(again, BG::highShelfGain).isVisible() &&
         copy.level.load() == 2 && copy.asked.load() == 7 && copy.right.load() == 5 && copy.streak.load() == 1,
         "A reopened Bandglass session finds the page, the band and the score");
    auto old = p.snapshot();
    old->removeChildElement(old->getChildByName("GuidedEars"), true);
    old->removeChildElement(old->getChildByName("Desk"), true);
    bandglass::Plugin earlier;
    test(earlier.restore(*old, false) && !earlier.drawerOpen.load() && earlier.selected.load() == 3, "A Bandglass state without a bookmark still loads");
    w.press("contents");
    w.press("spine");
    test(!drawer.isOpen() && apart(w.face) && inside(w.face), "The spine closes the Bandglass notebook");
}

// How much louder a tone comes out than it went in, through the whole processor.
float through(bandglass::Plugin& p, float hz) {
    Buffer audio(2, block);
    juce::MidiBuffer midi;
    double in = 0, sum = 0;
    for (int at = 0; at < sr; at += block) {
        for (int i = 0; i < block; ++i)
            for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, .1f * float(std::sin(2 * std::numbers::pi * double(hz) * (at + i) / sr)));
        const double dry = double(audio.getRMSLevel(0, 0, block));
        p.processBlock(audio, midi);
        const double wet = double(audio.getRMSLevel(0, 0, block));
        if (at > sr / 2) { in += dry * dry; sum += wet * wet; }
    }
    return float(10 * std::log10(sum / in));
}
// The settings, and nothing else, are what is heard.
bool honest(bandglass::Plugin& p, bool expected = true) {
    p.set(BG::match, 0, false);
    p.set(BG::source, 0, false);
    p.set(BG::listen, 0, false);
    bool ok = true;
    for (const float hz : {126.f, 500.f, 1000.f, 2000.f, 8000.f}) {
        const float want = BG::response(p.settings(), hz) + p.value(BG::output), got = through(p, hz);
        if (std::abs(want - got) > .2f) {
            if (expected) std::cout << "      " << hz << " Hz: " << got << " for " << want << " dB\n";
            ok = false;
        }
    }
    return ok;
}

// Where a frequency is on the glass, read from the two dots whose settings are known.
float across(Window& w, bandglass::Plugin& p, float hz) {
    const auto a = dot(w, 3), b = dot(w, 1);
    const float f = p.value(BG::midFreq), g = p.value(BG::lowShelf);
    return a.x + (b.x - a.x) * std::log(hz / f) / std::log(g / f);
}

void blindCheck() {
    Desk s;
    auto& p = s.plugin;
    p.seed.store(11);
    Window w(p);
    p.setCurrentProgram(1);
    p.set(BG::listen, BG::hearDelta, false);
    p.set(BG::match, 0, false);
    s.play(3);
    settle(w.editor);
    auto& scope = w.part("scope");
    const auto area = w.face.getLocalArea(&scope, scope.getLocalBounds()).withTrimmedTop(24).withTrimmedBottom(42);
    const auto mine = p.settings();
    const float at125 = across(w, p, 125), at8k = across(w, p, 8000);
    const auto place = [&](float hz) { return at125 + (at8k - at125) * std::log(hz / 125.f) / std::log(64.f); };
    const auto guess = [&](float hz) { click(w, scope, {place(hz), 120}); };
    // What is really playing, found by listening: the candidate that stands out most between Output and Dry.
    const auto hear = [&](std::initializer_list<float> from) {
        float best = 0, most = -1;
        std::array<float, 32> gains {};
        size_t n = 0;
        float mean = 0;
        for (const float hz : from) { gains[n] = through(p, hz); mean += gains[n++]; }
        mean /= float(n);
        n = 0;
        for (const float hz : from) { if (const float d = std::abs(gains[n++] - mean); d > most) { most = d; best = hz; } }
        return best;
    };
    w.press("play");
    test(p.value(BG::listen) < .5f && p.value(BG::match) > .5f && w.part("stop").isVisible() && !w.part("play").isEnabled(), "A blind round starts on Output with Match on");
    bool aside = true;
    for (size_t i = 0; i < 25; ++i) if (i != BG::listen && i != BG::match) aside = aside && std::abs(p.value(i) - mine[i]) < .001f;
    test(aside, "The round moves none of the user's bands");
    test(!w.part("type").isEnabled() && !w.part("match").isEnabled() && !w.part("lowCut").isEnabled() && !w.part("midFreq").isVisible() && w.part("listen").isEnabled() &&
         inside(w.face) && apart(w.face), "The equaliser's controls step aside and Listen stays");
    juce::MemoryBlock state;
    p.getStateInformation(state);
    {
        bandglass::Plugin saved;
        saved.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        test(std::abs(saved.value(BG::listen) - float(BG::hearDelta)) < .01f && saved.value(BG::match) < .5f && saved.value(BG::source) < .5f,
             "A session saved during a round keeps the user's own switches");
    }
    const auto still = p.settings();
    drag(w, scope, {place(1000), 120}, {30, 20}); // this lands as a guess, never as a move
    test(still == p.settings() && p.asked.load() == 1, "The dots are out of reach during a round");
    w.press("next round");
    settle(w.editor);
    // Settle the sound, then hold the picture beside one with another answer: they must be the same.
    s.play(1);
    settle(w.editor);
    const auto covered = render(w.editor);
    {
        for (auto& level : p.engine.view.out) level.store(-20.f);
        for (int i = 0; i < 3; ++i) w.editor.advance();
        test(same(covered, render(w.editor), area), "The covered picture gives nothing away");
    }
    p.set(BG::match, 0, false); // single tones would lead it a dance; Stop puts it back in any case
    const float first = hear({125, 500, 2000, 8000});
    const int before = p.right.load(), tries = p.asked.load();
    guess(first);
    test(p.right.load() == before + 1 && p.asked.load() == tries + 1 && p.streak.load() == 1, "The place that sounds boosted is the right answer");
    settle(w.editor);
    test(!same(covered, render(w.editor), area), "The answer uncovers the bell");
    guess(125);
    test(p.asked.load() == tries + 1, "A second click after the answer counts for nothing");
    w.press("next round");
    const float second = hear({125, 500, 2000, 8000});
    test(std::abs(second - first) > 1.f, "The next question is a different one");
    guess(second < 1000 ? 8000 : 125);
    test(p.right.load() == before + 1 && p.asked.load() == tries + 2 && p.streak.load() == 0 && p.level.load() == 0, "A wrong answer ends the streak and takes nothing else away");
    for (int i = 0; i < 3; ++i) {
        w.press("next round");
        guess(hear({125, 500, 2000, 8000}));
    }
    test(p.streak.load() == 3 && p.level.load() == 0, "Three in a row are counted");
    w.press("next round");
    test(p.level.load() == 1 && p.asked.load() == 0, "And the next question is one level up");
    const float octave = hear({125, 250, 500, 1000, 2000, 4000, 8000});
    guess(octave * 1.36f); // 0.44 of an octave
    test(p.right.load() == 1, "On level 2 nearly half an octave out still counts");
    w.press("next round");
    guess(hear({125, 250, 500, 1000, 2000, 4000, 8000}) * 1.5f); // 0.58
    test(p.right.load() == 1 && p.asked.load() == 2, "And more than half does not");
    w.press("level");
    w.press("level");
    test(p.level.load() == 3 && p.asked.load() == 0, "Level steps through the levels and starts the score again");
    p.set(BG::match, 0, false);
    // A guess on each side of the tolerance, wherever the hidden band is, and both signs of gain turn up.
    bool cuts = false, boosts = false, fair = true;
    for (int i = 0; i < 12; ++i) {
        float centre = 0, most = 0, level = 0;
        std::array<float, 21> gains {};
        for (size_t k = 0; k < 21; ++k) gains[k] = through(p, 1000.f * std::exp2((float(k) - 10.f) / 3.f));
        auto sorted = gains;
        std::sort(sorted.begin(), sorted.end());
        for (size_t k = 0; k < 21; ++k)
            if (const float d = gains[k] - sorted[10]; std::abs(d) > most) { most = std::abs(d); level = d; centre = 1000.f * std::exp2((float(k) - 10.f) / 3.f); }
        (level > 0 ? boosts : cuts) = true;
        const int was = p.right.load();
        const bool inside3 = i % 2 == 0;
        guess(centre * std::exp2((centre > 1000 ? -1.f : 1.f) * (inside3 ? .28f : .42f)));
        const bool good = p.right.load() == was + (inside3 ? 1 : 0);
        if (!good) std::cout << "      " << centre << " Hz at " << level << " dB\n";
        fair = fair && good;
        w.press("next round");
    }
    test(cuts && boosts, "Level 4 asks about cuts as well as boosts");
    test(fair, "Levels 3 and 4 allow a third of an octave and no more");
    test(p.level.load() == 3, "There is nothing above level 4");
    w.press("Dry");
    test(std::abs(through(p, 1000)) < .05f && w.part("stop").isVisible(), "Dry takes the hidden band away and the round goes on");
    w.press("stop");
    bool restored = true;
    for (size_t i = 0; i < BG::count; ++i) {
        const bool good = std::abs(p.value(i) - mine[i]) < .001f;
        if (!good) std::cout << "      " << p.specs[i].id << " is " << p.value(i) << ", was " << mine[i] << '\n';
        restored = restored && good;
    }
    test(restored && !w.part("stop").isVisible() && w.part("type").isEnabled() && w.part("lowCut").isEnabled(), "Stop gives back every switch");
    test(honest(p), "After Stop, the sound is the user's own settings");

    const auto starts = [&](Window& at) { at.press("play"); s.play(.3f); };
    {
        auto brief = std::make_unique<Window>(p);
        starts(*brief);
        test(!honest(p, false), "While a round runs, the hidden band is what is heard");
        brief.reset();
    }
    test(honest(p), "Closing the window in the middle of a round removes the hidden band");
    {
        auto brief = std::make_unique<Window>(p);
        starts(*brief);
        click(*brief, brief->part("scope"), {300, 120});
        brief.reset();
    }
    test(honest(p), "So does closing it after an answer");
    starts(w);
    w.press("learn");
    test(!w.part("stop").isVisible() && honest(p), "Learn off ends a round");
    w.press("learn");
    starts(w);
    p.setCurrentProgram(4);
    w.editor.advance();
    test(!w.part("stop").isVisible() && honest(p), "Choosing a preset ends a round");
    starts(w);
    p.set(BG::source, 1, false);
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    w.editor.advance();
    test(!w.part("stop").isVisible() && std::abs(p.value(BG::listen) - float(BG::hearDelta)) < .01f && p.value(BG::source) < .5f, "A restored session ends a round and keeps its own switches");
    test(honest(p), "And sounds like itself");
    starts(w);
    p.releaseResources();
    p.prepareToPlay(sr, block);
    for (int i = 0; i < 40; ++i) { s.play(.02f); w.editor.advance(); }
    test(!honest(p, false), "A host that resets the engine does not lose the round");
    w.press("stop");
    test(honest(p), "And Stop still ends it");

    Quiet q;
    q.plugin.seed.store(3);
    Window silent(q.plugin);
    q.play(1);
    settle(silent.editor);
    silent.press("play");
    auto& next = dynamic_cast<juce::Button&>(silent.part("next round"));
    test(next.getButtonText() == "Use noise" && next.isEnabled(), "With nothing playing, a round offers pink noise");
    silent.press("next round");
    q.heard = 0;
    q.play(1);
    settle(silent.editor);
    test(q.plugin.value(BG::source) > .5f && q.heard > .01f && next.getButtonText() == "Next" && !next.isEnabled(), "And plays it");
    silent.press("stop");
    test(q.plugin.value(BG::source) < .5f, "Stop puts the source back");
    silent.press("spine");
    silent.press("lesson11");
    silent.press("setUp");
    test(silent.part("stop").isVisible() && apart(silent.face) && inside(silent.face), "The last lesson starts a round with the notebook open");
}

void bandAlbum() {
    if (out == File{}) return;
    Desk s;
    auto& p = s.plugin;
    p.seed.store(5);
    Window w(p);
    const auto photo = [&](const String& name, int width = 1000, float pixels = 1.f) {
        // Sound and picture together, as in a session, so the spectrum is caught in motion.
        takePhoto(w.editor, "Bandglass" + name, width, pixels, [&] {
            for (int i = 0; i < 40; ++i) { s.play(1.f / 60.f); w.editor.advance(); }
        });
    };
    takePhoto(w.editor, "Bandglass-silent");
    const auto listen = [&] { s.at = 0; s.play(6.35f); };
    const auto curve = [&] {
        p.setCurrentProgram(1);
        for (const auto& [i, v] : std::array<std::pair<size_t, float>, 12> {{{BG::lowCut, 55}, {BG::lowShelf, 110}, {BG::lowShelfGain, 3}, {BG::lowFreq, 280}, {BG::lowGain, -5.5f},
                 {BG::lowQ, 1.4f}, {BG::midFreq, 1100}, {BG::midGain, 3.5f}, {BG::highFreq, 3400}, {BG::highGain, -3}, {BG::highShelfGain, 5}, {BG::highShelf, 9000}}})
            p.set(i, v, false);
        w.press("band3");
    };
    curve();
    listen();
    photo("-small", 750);
    photo("-large", 1400);
    photo("-retina", 1000, 2.f);
    listen();
    photo("");
    p.setCurrentProgram(0);
    p.set(BG::midQ, 2, false);
    p.set(BG::midGain, 9, false);
    for (const auto* name : {"Clean", "Console", "Passive"}) {
        w.press(name);
        listen();
        photo("-type-" + String(name).toLowerCase());
    }
    curve();
    w.press("Delta");
    listen();
    photo("-delta");
    w.press("Dry");
    listen();
    photo("-dry");
    w.press("Output");
    w.press("band4");
    w.press("solo");
    listen();
    photo("-solo");
    w.press("solo");
    p.set(BG::source, 1, false);
    listen();
    photo("-noise");
    p.set(BG::source, 0, false);
    w.press("band1");
    listen();
    photo("-cut");
    p.setCurrentProgram(11);
    listen();
    photo("-flat");
    curve();
    w.press("spine");
    listen();
    photo("-lessons");
    photo("-lessons-small", 750);
    for (int i = 1; i <= 10; ++i) {
        w.press("contents");
        w.press("lesson" + String(i));
        w.press("setUp");
        listen();
        photo("-lesson-" + String(i).paddedLeft('0', 2));
        if (i == 6) photo("-lesson-small", 750);
    }
    w.press("contents");
    w.press("lesson11");
    listen();
    w.press("setUp");
    listen();
    photo("-lesson-11");
    w.press("stop");
    w.press("spine");
    p.level.store(1);
    w.press("play");
    listen();
    auto& scope = w.part("scope");
    settle(w.editor);
    scope.mouseMove(mouse(scope, 300, 120));
    photo("-quiz");
    photo("-quiz-small", 750);
    click(w, scope, {430, 120});
    listen();
    photo("-quiz-reveal");
    photo("-quiz-reveal-small", 750);
    w.press("stop");
    p.level.store(0);
    w.press("play");
    listen();
    photo("-quiz-first");
    w.press("stop");
    curve();
    w.press("band4");
    settle(w.editor);
    const auto at = dot(w, 3);
    scope.mouseMove(mouse(scope, at.x, at.y));
    scope.mouseDown(pull(scope, at, at));
    scope.mouseDrag(pull(scope, at, at + juce::Point<float>(20, -30)));
    listen();
    photo("-dragging");
    scope.mouseUp(pull(scope, at, at));
    scope.mouseExit(mouse(scope, 0, 0));
    w.press("learn");
    curve();
    listen();
    photo("-plain");
    photo("-plain-small", 750);
}

void host(const File& file) {
    juce::AudioPluginFormatManager manager;
    auto vst = std::make_unique<juce::VST3PluginFormat>();
    juce::OwnedArray<juce::PluginDescription> types;
    vst->findAllTypesForFile(types, file.getFullPathName());
    manager.addFormat(std::move(vst));
    const auto name = file.getFileNameWithoutExtension().toStdString();
    test(types.size() == 1, "VST3 discovery " + name);
    if (types.size() != 1) return;
    String reason;
    auto plugin = manager.createPluginInstance(*types.getFirst(), sr, block, reason);
    test(plugin != nullptr, "VST3 opened " + name + " " + reason.toStdString());
    if (!plugin) return;
    test(!plugin->acceptsMidi() && plugin->getTotalNumInputChannels() == 2 && plugin->getTotalNumOutputChannels() == 2,
         name + " is a plain stereo insert");
    const auto layout = [](int ins, int outs) {
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add(juce::AudioChannelSet::canonicalChannelSet(ins));
        l.outputBuses.add(juce::AudioChannelSet::canonicalChannelSet(outs));
        return l;
    };
    for (const auto& [ins, outs] : std::array<std::pair<int, int>, 3> {{{1, 1}, {1, 2}, {2, 2}}}) {
        const auto tag = name + " " + std::to_string(ins) + " in, " + std::to_string(outs) + " out";
        const bool accepted = plugin->setBusesLayout(layout(ins, outs));
        test(accepted, tag + " accepted");
        if (!accepted) continue;
        plugin->prepareToPlay(sr, block);
        Buffer audio(std::max(ins, outs), block);
        juce::MidiBuffer midi;
        std::array<float, 2> heard {};
        bool sane = true;
        for (int at = 0; at < 2 * sr; at += block) {
            audio.clear();
            for (int ch = 0; ch < ins; ++ch)
                for (int i = 0; i < block; ++i) audio.setSample(ch, i, loop(float(at + i) / sr));
            plugin->processBlock(audio, midi);
            for (int ch = 0; ch < outs; ++ch) {
                const auto peak = audio.getMagnitude(ch, 0, block);
                sane = sane && std::isfinite(peak) && peak < 4.f;
                heard[static_cast<size_t>(ch)] = std::max(heard[static_cast<size_t>(ch)], peak);
            }
        }
        test(sane && heard[0] > .05f && (outs == 1 || heard[1] > .05f), tag + " carries sound");
        plugin->releaseResources();
    }
    test(!plugin->setBusesLayout(layout(2, 1)), name + " refuses stereo in, mono out");
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    for (int i = 1; i < argc; ++i) {
        if (String(argv[i]) == "--out" && i + 1 < argc) {
            out = File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i]));
            if (out.createDirectory().failed()) return 2;
        } else if (String(argv[i]) == "--vst3" && i + 1 < argc) {
            host(File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i])));
        } else return 2;
    }
    {
        pressglass::Plugin press;
        roomglass::Plugin space;
        generic(press);
        generic(space);
        bandglass::Plugin bands;
        generic(bands);
    }
    switches();
    scopeCheck();
    learning();
    album();
    roomSwitches();
    floorplanCheck();
    wallsCheck();
    filterCheck();
    roomMotion();
    roomLearning();
    lessonFacts();
    roomAlbum();
    bandControls();
    dotsCheck();
    bandPictures();
    matchCheck();
    bandLearning();
    blindCheck();
    bandAlbum();
    return result();
}
