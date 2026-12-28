// Headless lab for the see-through effects: real audio, real editors, real clicks, and pictures to look at.
#include "Check.h"
#include "GlassKit.h"
#include "pressglass/Source/Plugin.h"
#include "roomglass/Source/Plugin.h"

#include <juce_audio_utils/juce_audio_utils.h>

using namespace check;

namespace {
using juce::File;
using juce::String;
using Buffer = juce::AudioBuffer<float>;
using PG = pressglass::Pressglass;
using Lane = PG::View::Lane;
using RG = roomglass::Roomglass;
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
    return result();
}
