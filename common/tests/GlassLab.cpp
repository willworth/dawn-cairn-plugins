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

struct Session {
    pressglass::Plugin plugin;
    int at = 0;
    float heard = 0;
    bool sane = true;
    Session() { plugin.setRateAndBufferSizeDetails(sr, block); plugin.prepareToPlay(sr, block); }
    void play(float seconds) {
        Buffer audio(2, block);
        juce::MidiBuffer midi;
        for (int left = static_cast<int>(seconds * sr); left > 0; left -= block, at += block) {
            for (int i = 0; i < block; ++i)
                for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, loop(float((at + i) % (4 * sr)) / sr));
            plugin.processBlock(audio, midi);
            const auto peak = audio.getMagnitude(0, block);
            sane = sane && std::isfinite(peak) && peak <= 4.f;
            heard = std::max(heard, peak);
        }
    }
};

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
        Window w(space);
        takePhoto(w.editor, "Roomglass");
    }
    switches();
    scopeCheck();
    learning();
    album();
    return result();
}
