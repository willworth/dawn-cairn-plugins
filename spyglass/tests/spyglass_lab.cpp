// Headless lab for Spyglass: real audio, real files, a real editor, real clicks, and pictures to look at.
#include "GlassLab.h"
#include "Plugin.h"

#include <thread>

using namespace lab;

namespace {
using S = spyglass::Spyglass;
using Records = spyglass::Records;
using Stage = Records::Stage;
using Plugin = spyglass::Plugin;
using Place = juce::Point<float>;

// ---- Sounds of the lab's own making

// Four bars. The home version has a boomy, wide low end, thick low mids and a dull top.
Samples song(bool finished) {
    constexpr int length = 8 * sr;
    Samples y(static_cast<size_t>(length));
    Random noise {77}, other {1234567};
    float hatL = 0, hatR = 0, wash = 0;
    constexpr std::array<float, 4> roots {82.4f, 110.f, 73.4f, 98.f};
    for (int i = 0; i < length; ++i) {
        const float t = float(i) / sr, beat = std::fmod(t, .5f);
        const float root = roots[static_cast<size_t>(t / 2.f) % 4];
        const float bar = std::fmod(t, 2.f);
        const float kick = std::sin(tau * (52.f * beat + 3.2f * (1.f - std::exp(-28.f * beat)))) * std::exp(-(finished ? 13.f : 6.f) * beat) * (std::fmod(t, 1.f) < .5f ? 1.f : .5f);
        const float bass = pluck(std::fmod(t, 1.f), root * .5f, finished ? 2.6f : 1.1f);
        const float strumL = pluck(beat, root * 2.f, 5.f) + .8f * pluck(beat - .006f, root * 3.f, 5.f) + .6f * pluck(beat - .012f, root * 4.f, 5.f);
        const float strumR = pluck(beat - .011f, root * 2.f, 5.4f) + .8f * pluck(beat - .019f, root * 2.52f, 5.f) + .6f * pluck(beat - .004f, root * 5.04f, 5.f);
        float voice = 0;
        const float line = smooth(bar * 5.f) * smooth((1.8f - bar) * 5.f);
        for (int h = 1; h <= 14; ++h)
            voice += line * std::sin(tau * root * 4.f * float(h) * t + .06f * std::sin(tau * 5.2f * t)) / std::pow(float(h), finished ? 1.05f : 1.6f);
        const float n = noise.bipolar(), m = other.bipolar(), tick = std::exp(-32.f * std::fmod(t, .25f));
        hatL += .55f * (n - hatL); hatR += .55f * (m - hatR);
        wash += .03f * (n - wash);
        const float topL = (n - hatL) * tick, topR = (m - hatR) * tick;
        const float mud = pluck(beat, root * 3.f, 3.f) + 3.f * wash * std::exp(-4.f * beat);
        Frame x;
        if (finished) {
            const float middle = .85f * kick + .8f * bass + .17f * voice;
            x = {middle + .5f * strumL + .16f * topL, middle + .5f * strumR + .16f * topR};
            x = {.89f * std::tanh(1.7f * x.l), .89f * std::tanh(1.7f * x.r)};
        } else {
            const float middle = .42f * kick + .09f * voice + .3f * mud;
            x = {middle + .55f * bass + .27f * strumL + .07f * strumR + .016f * topL, middle + .16f * bass + .07f * strumL + .27f * strumR + .016f * topR};
            x = {.6f * x.l, .6f * x.r};
        }
        y[static_cast<size_t>(i)] = {std::clamp(x.l, -.97f, .97f), std::clamp(x.r, -.97f, .97f)};
    }
    return y;
}
const Samples& home() { static const auto s = song(false); return s; }
// The finished one as a record is built: a quiet opening, a verse, a chorus and an ending.
const Samples& record() {
    static const auto s = [] {
        const auto four = song(true);
        Samples y;
        for (const float level : {.2f, .5f, 1.f, .4f, .55f, 1.f, .25f})
            for (const auto x : four) y.push_back({x.l * level, x.r * level});
        return y;
    }();
    return s;
}
// One steady tone in each region, so the size of every difference is known.
constexpr std::array<float, 6> tones {40, 130, 340, 1000, 3500, 9000};
Samples chord(const std::array<float, 6>& db, float seconds) {
    Samples y(static_cast<size_t>(seconds * float(sr)));
    for (size_t i = 0; i < y.size(); ++i)
        for (size_t k = 0; k < tones.size(); ++k)
            y[i].l = y[i].r += dawn::dbGain(db[k]) * float(std::sin(2 * std::numbers::pi * double(tones[k]) * double(i) / sr));
    return y;
}

// A folder of its own, gone when the lab is done.
struct Shelf {
    File folder = File::createTempFile("spyglass-lab");
    Shelf() { folder.createDirectory(); }
    ~Shelf() { folder.deleteRecursively(); }
    File write(const String& name, const Samples& audio, double rate = sr, int channels = 2) const {
        const auto file = folder.getChildFile(name);
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions {}
            .withSampleRate(rate).withNumChannels(channels).withBitsPerSample(24));
        std::vector<float> l, r;
        for (const auto x : audio) { l.push_back(x.l); r.push_back(x.r); }
        const std::array<const float*, 2> data {l.data(), r.data()};
        writer->writeFromFloatArrays(data.data(), channels, static_cast<int>(audio.size()));
        return file;
    }
};
std::unique_ptr<Shelf> shelf;
struct Files { File finished, tones, mono, other, brief, notes, silent; } files;

// ---- A host

struct Head final : juce::AudioPlayHead {
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(playing);
        return info;
    }
};
struct Desk {
    Head head;
    Plugin plugin;
    const Samples* source = &home();
    size_t at = 0;
    bool wire = true; // every block so far came out as it went in
    std::vector<size_t> asked;
    Desk() {
        plugin.setPlayHead(&head);
        plugin.asked = [this](size_t slot) { asked.push_back(slot); };
        start(sr);
    }
    void start(double rate) { plugin.setRateAndBufferSizeDetails(rate, block); plugin.prepareToPlay(rate, block); }
    void play(float seconds) {
        for (int left = std::max(block, static_cast<int>(seconds * sr)); left > 0; left -= block) {
            Buffer audio(2, block);
            juce::MidiBuffer midi;
            for (int i = 0; i < block; ++i, at = (at + 1) % source->size()) {
                const auto x = head.playing ? (*source)[at] : Frame {};
                audio.setSample(0, i, x.l);
                audio.setSample(1, i, x.r);
            }
            const Buffer before(audio);
            plugin.processBlock(audio, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i) wire = wire && std::bit_cast<uint32_t>(audio.getSample(ch, i)) == std::bit_cast<uint32_t>(before.getSample(ch, i));
        }
    }
    // Keeps the host running until something has happened, or it plainly never will.
    template <class Done> bool until(Done done, int most = 200000) {
        for (int i = 0; i < most / 2; ++i) {
            play(0);
            if (done()) return true;
            juce::Thread::sleep(2);
        }
        return false;
    }
    Stage stage(size_t slot) const { return plugin.records.card(slot).stage; }
    const S::Clip* held(size_t slot) const { return plugin.engine.view.held[slot].load(); }
    bool ready(size_t slot) { return until([&] { return stage(slot) == Stage::ready && held(slot) != nullptr && held(slot) == plugin.records.clip(slot).lock().get(); }); }
    bool load(size_t slot, const File& file) { plugin.records.load(slot, file); return ready(slot); }
    bool measured(size_t slot) { return until([&] { const auto c = plugin.records.card(slot); return !c.measuring && c.measured.valid; }); }
};

Place in(const juce::Component& c, float x, float y) { return {x * float(c.getWidth()), y * float(c.getHeight())}; }
void drag(Window& w, juce::Component& part, Place from, Place by, bool shift = false) {
    part.mouseMove(pull(part, from, from));
    part.mouseDown(pull(part, from, from, shift));
    for (int i = 1; i <= 4; ++i) {
        part.mouseDrag(pull(part, from, from + by * (float(i) / 4.f), shift));
        w.editor.advance();
    }
    part.mouseUp(pull(part, from, from + by, shift));
    w.editor.advance();
}
void click(Window& w, juce::Component& part, Place at) {
    part.mouseMove(pull(part, at, at));
    part.mouseDown(pull(part, at, at));
    part.mouseUp(pull(part, at, at));
    w.editor.advance();
}
void twice(Window& w, juce::Component& part, Place at) {
    click(w, part, at);
    part.mouseDown(mouse(part, at.x, at.y));
    part.mouseDoubleClick(mouse(part, at.x, at.y));
    part.mouseUp(mouse(part, at.x, at.y));
    w.editor.advance();
}
// Finds a handle the way a hand does: by where the pointer changes.
float handle(juce::Component& part, float y, bool last) {
    float first = -1, end = -1, x = 0;
    for (; x < float(part.getWidth()); ++x) {
        part.mouseMove(mouse(part, x, y));
        const bool on = part.getMouseCursor() == juce::MouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        if (on && (first < 0 || (last && end < x - 1.5f))) first = x;
        if (on) end = x;
        else if (first >= 0 && !last) break;
    }
    part.mouseExit(mouse(part, 0, 0));
    return first < 0 ? -1 : .5f * (first + end);
}
String help(juce::Component& c) { return c.getProperties()["help"].toString(); }
bool near(float a, float b, float within) { return std::abs(a - b) <= within; }
bool shows(Window& w, const char* id) { return w.part(id).isVisible(); }
String says(Window& w) { return w.part("scope").getDescription(); }
bool laid(Window& w) { return inside(w.face) && apart(w.face); }

// ---- Loading, lending and letting go

void loading() {
    Desk d;
    auto& p = d.plugin;
    Window w(p);
    w.editor.advance();
    test(d.stage(0) == Stage::empty && shows(w, "invite") && laid(w), "An empty Spyglass invites a first record");
    w.press("slot3");
    w.press("invite");
    w.press("act2");
    w.press("load");
    test(d.asked == std::vector<size_t> {2, 2, 1, 2} && near(p.value(S::slot), 2, .01f), "Every way of loading asks for a file for the right slot");
    click(w, w.part("reel"), {60, 40});
    test(d.asked.size() == 5 && d.asked.back() == 2, "So does a click on the empty waveform");
    p.set(S::slot, 0, false);

    p.records.load(0, files.finished);
    const auto now = d.stage(0);
    w.editor.advance();
    test(now == Stage::loading && help(w.part("slot1")).startsWith("Loading"), "A slot says that it is loading");
    test(d.ready(0), "A file reaches the engine");
    w.editor.advance();
    const auto card = p.records.card(0);
    test(card.name == "A Finished Record" && near(float(card.seconds), 56, .01f) && card.overview && card.loop.whole() && card.measured.valid, "The slot has its name, length, shape and loudness");
    test(help(w.part("slot1")).contains("A Finished Record") && !shows(w, "invite") && w.part("reel").getDescription().startsWith("Whole record"), "The panel shows it and stops inviting");

    const auto first = p.records.clip(0);
    {
        // The engine has not been told yet, because the host is not running.
        p.records.load(0, files.other);
        for (int i = 0; i < 100000 && d.stage(0) != Stage::ready; ++i) juce::Thread::sleep(2); // slow under a sanitiser
        for (int i = 0; i < 5; ++i) { p.records.tend(); juce::Thread::sleep(20); }
        test(d.held(0) == first.lock().get() && !first.expired(), "A replaced record is kept while the engine still holds it");
        const auto second = p.records.clip(0);
        d.play(0);
        test(d.held(0) == second.lock().get(), "The engine takes up the new one");
        test(d.until([&] { return first.expired(); }) && !second.expired(), "Only then is the old one freed");
    }
    {
        const auto old = p.records.clip(0);
        p.records.load(0, files.finished);
        juce::Thread::sleep(3);
        p.records.load(0, files.mono);
        test(d.ready(0) && p.records.card(0).name == "Mono" && d.until([&] { return old.expired(); }), "A second file chosen during a load wins");
        const auto clip = p.records.clip(0).lock();
        test(clip->left == clip->right && !clip->left.empty(), "A mono file plays from both sides");
    }
    {
        const auto held = d.held(0);
        for (const auto& [file, reason] : std::array<std::pair<File, const char*>, 3> {{{files.notes, "Could not read this file. Try WAV"}, {files.silent, "There is no sound"}, {shelf->folder.getChildFile("nowhere.wav"), "not where it was"}}}) {
            p.records.load(0, file);
            const bool done = d.until([&] { return d.stage(0) != Stage::loading; });
            w.editor.advance();
            const auto after = p.records.card(0);
            test(done && after.note.contains(reason) && after.name == "Mono" && after.stage == Stage::ready && d.held(0) == held, "A bad file says why and changes nothing: " + String(reason).toStdString());
        }
        p.records.load(1, files.notes);
        test(d.until([&] { return d.stage(1) != Stage::loading; }) && d.stage(1) == Stage::empty && d.held(1) == nullptr, "A bad file leaves an empty slot empty");
    }
    {
        const auto old = p.records.clip(0);
        w.press("act1");
        test(d.stage(0) == Stage::empty && d.until([&] { return d.held(0) == nullptr && old.expired(); }) && files.mono.existsAsFile(), "Clearing empties the engine's slot, frees the sound and leaves the file");
    }
    auto& target = dynamic_cast<juce::FileDragAndDropTarget&>(w.face);
    const juce::StringArray one {files.mono.getFullPathName()};
    const auto row = w.part("slot3").getBounds().getCentre();
    target.fileDragEnter(one, row.x, row.y);
    target.filesDropped(one, row.x, row.y);
    test(d.ready(2) && near(p.value(S::slot), 2, .01f), "A file dropped on a slot loads there, and is chosen");
    const auto glass = w.part("scope").getBounds().getCentre();
    target.fileDragEnter({files.finished.getFullPathName(), files.other.getFullPathName()}, glass.x, glass.y);
    target.filesDropped({files.finished.getFullPathName(), files.other.getFullPathName()}, glass.x, glass.y);
    test(d.ready(0) && d.ready(1) && d.stage(2) == Stage::ready, "Two dropped on the picture fill the empty slots");
}

void formats() {
    Desk d;
    auto& p = d.plugin;
    // The Mac's own encoder makes the kind of file most people have.
    const auto song = shelf->folder.getChildFile("Bought.m4a");
    juce::ChildProcess encoder;
    const bool made = encoder.start(juce::StringArray {"/usr/bin/afconvert", "-f", "m4af", "-d", "aac", files.finished.getFullPathName(), song.getFullPathName()}) && encoder.waitForProcessToFinish(30000);
    test(made && d.load(0, song) && near(float(p.records.card(0).seconds), 56, .1f) && near(p.records.card(0).measured.loudness, S::analyse(*p.records.clip(0).lock(), 0, 56 * sr).loudness, .1f), "An M4A loads like any other");
    const auto endless = shelf->write("Endless.wav", Samples(size_t(610 * 8000), Frame {.1f, .1f}), 8000, 1);
    test(d.load(1, endless) && near(float(p.records.card(1).seconds), 600, .01f) && p.records.card(1).note.contains("ten minutes"), "A very long file is cut at ten minutes, and says so");
}

void lifetimes() {
    std::array<std::weak_ptr<const S::Clip>, 3> clips;
    {
        Desk d;
        for (size_t i = 0; i < 3; ++i) { d.load(i, i == 0 ? files.finished : files.brief); clips[i] = d.plugin.records.clip(i); }
        d.plugin.records.load(0, files.other); // replaced but never taken up
        test(!clips[0].expired() && !clips[1].expired(), "Three records are alive");
    }
    test(std::all_of(clips.begin(), clips.end(), [](const auto& c) { return c.expired(); }), "All are freed with the plugin, a load still running");
    {
        Desk d;
        d.plugin.records.load(0, files.finished);
        for (int i = 0; i < 12; ++i) { Window w(d.plugin); w.editor.advance(); d.play(0); juce::Thread::sleep(3); }
        test(d.ready(0), "Windows may open and close during a load");
    }
    {
        // The hard case: records come and go as fast as they can while a host never stops asking for sound.
        Desk d;
        std::atomic<bool> stop {false};
        std::thread host([&] { while (!stop.load()) d.play(0); });
        std::vector<std::weak_ptr<const S::Clip>> seen;
        for (int i = 0; i < 150; ++i) {
            const auto slot = static_cast<size_t>(i % 2);
            if (i % 7 == 6) d.plugin.records.clear(slot);
            else d.plugin.records.load(slot, i % 3 == 0 ? files.brief : files.silent);
            d.plugin.records.seek(slot, .1);
            juce::Thread::sleep(i % 5);
            seen.push_back(d.plugin.records.clip(slot));
        }
        d.plugin.records.clear(0);
        d.plugin.records.clear(1);
        juce::Thread::sleep(300);
        stop.store(true);
        host.join();
        d.plugin.records.tend();
        test(d.held(0) == nullptr && d.held(1) == nullptr && std::all_of(seen.begin(), seen.end(), [](const auto& c) { return c.expired(); }), "Records swapped under a running host leave nothing behind");
    }
}

void rates() {
    Desk d;
    auto& p = d.plugin;
    d.load(0, files.finished);
    d.load(1, files.brief);
    test(near(p.records.clip(1).lock()->rate, sr, .1f) && near(float(p.records.card(1).seconds), .6f, .01f), "A 44.1 kHz file plays at the session's rate, the same length");
    p.records.setLoop(0, {16, 24}, true);
    const auto old = p.records.clip(0);
    d.start(96000);
    test(d.held(0) == nullptr && d.held(1) == nullptr, "The engine empties both at a new sample rate");
    test(d.ready(0) && d.ready(1) && near(p.records.clip(0).lock()->rate, 96000, .1f) && near(p.records.clip(1).lock()->rate, 96000, .1f), "Both are made again from their files");
    test(d.until([&] { return old.expired(); }), "The old ones are freed");
    const auto card = p.records.card(0);
    test(near(float(card.loop.from), 16, .001f) && near(float(card.loop.to), 24, .001f) && d.until([&] { return p.engine.view.position[0].load() >= 16 * 96000; }), "The loop keeps its place in seconds");
    d.start(44100);
    d.start(sr);
    test(d.ready(0) && near(p.records.clip(0).lock()->rate, sr, .1f), "Two changes at once end on the last");
}

void sessions() {
    juce::MemoryBlock state;
    const auto lost = shelf->write("Gone Tomorrow.wav", home());
    {
        Desk d;
        auto& p = d.plugin;
        d.load(0, files.finished);
        d.load(1, lost);
        d.load(3, files.mono);
        p.records.setLoop(0, {16, 24}, true);
        p.records.setLoop(1, {1, 3}, true);
        for (const auto& [i, v] : std::array<std::pair<size_t, float>, 7> {{{S::listen, 1}, {S::window, 1}, {S::windowLow, 200}, {S::windowHigh, 500}, {S::image, 1}, {S::trim, -2}, {S::slot, 3}}}) p.set(i, v, false);
        p.drawerOpen.store(true);
        p.lesson.store(3);
        p.getStateInformation(state);
        test(state.getSize() < 6000, "A session holds paths and never sound");
        const auto own = p.snapshot();
        test(own->getChildByName("Controls")->getDoubleAttribute("listen") < .5 && own->getChildByName("Controls")->getDoubleAttribute("window") > .5 && own->getChildByName("References") == nullptr,
             "A personal preset keeps its window, never starts on the reference and names no records");
    }
    lost.deleteFile();
    Desk d;
    auto& p = d.plugin;
    const auto began = juce::Time::getMillisecondCounter();
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    juce::MemoryBlock early;
    p.getStateInformation(early);
    test(juce::Time::getMillisecondCounter() - began < 100 && early == state, "A session opens at once, and saved again straight away it is the same");
    test(p.value(S::listen) < .5f && p.value(S::window) < .5f && p.value(S::image) < .5f, "It opens on the untouched mix: never the reference, never narrowed");
    test(near(p.value(S::windowLow), 200, .1f) && near(p.value(S::windowHigh), 500, .1f) && near(p.value(S::trim), -2, .01f) && near(p.value(S::slot), 3, .01f), "The window's edges and everything else come back");
    test(d.ready(0) && d.ready(3) && d.until([&] { return d.stage(1) == Stage::missing; }) && d.stage(2) == Stage::empty, "Two records come back, one is missing and one slot is empty");
    const auto a = p.records.card(0), b = p.records.card(1);
    test(a.name == "A Finished Record" && near(float(a.loop.from), 16, .001f) && near(float(a.loop.to), 24, .001f) && b.name == "Gone Tomorrow", "Names and loops are kept, the missing one's too");
    p.set(S::slot, 0, false);
    test(d.until([&] { return p.engine.view.position[0].load() >= 16 * sr; }) && d.measured(0) && near(p.records.card(0).measured.loudness, p.records.clip(0).lock()->whole.loudness + 3, 2), "The engine has the restored loop");
    p.reset();
    d.play(.1f);
    juce::Thread::sleep(120);
    d.play(.1f);
    test(p.engine.view.position[0].load() >= 16 * sr, "And keeps it through a host's reset");
    Window w(p);
    test(w.drawer().isOpen() && w.drawer().page() == 3, "The notebook opens where it was left");
    w.press("slot2");
    test(shows(w, "invite") && dynamic_cast<juce::Button&>(w.part("invite")).getButtonText() == "Find it" && help(w.part("slot2")).contains("Gone Tomorrow"), "A missing record can be found again");
    const auto found = shelf->write("Moved.wav", home());
    test(d.load(1, found) && near(float(p.records.card(1).loop.to), 3, .001f), "Once found it keeps its loop");
    const auto kept = p.records.clip(0).lock().get();
    p.getStateInformation(state);
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    test(p.records.clip(0).lock().get() == kept && d.stage(0) == Stage::ready, "Undo does not load again what is already here");
    auto old = p.snapshot();
    old->removeChildElement(old->getChildByName("GuidedEars"), true);
    test(p.restore(*old, false) && d.stage(0) == Stage::ready, "A state without references leaves them alone");
}

// ---- The panel

void controls() {
    Desk d;
    auto& p = d.plugin;
    Window w(p);
    for (const int width : {750, 1000, 1750}) {
        w.editor.setSize(width, juce::roundToInt(width * .64));
        w.editor.advance();
        test(render(w.editor).getWidth() == width && laid(w), "Empty, it draws at " + std::to_string(width) + " wide");
    }
    d.load(0, files.finished);
    d.load(1, files.other);
    for (const int width : {750, 1000, 1750}) {
        w.editor.setSize(width, juce::roundToInt(width * .64));
        w.editor.advance();
        test(render(w.editor).getWidth() == width && laid(w), "With records, it draws at " + std::to_string(width) + " wide");
    }
    w.editor.setSize(1000, 640);
    for (const auto& [i, names] : std::array<std::pair<size_t, juce::StringArray>, 3> {{{S::listen, {"Mix", "Reference"}}, {S::image, {"Stereo", "Mono", "Side"}}, {S::run, {"With host", "Always"}}}}) {
        auto& part = w.part(p.specs[i].id);
        bool ok = true;
        for (int k = names.size(); --k >= 0;) {
            p.set(i, k == 0 ? 1.f : 0.f, false);
            Watch watch(p.parameter(i));
            auto& key = dynamic_cast<juce::Button&>(*Window::find(part, names[k]));
            key.onClick();
            ok = ok && juce::roundToInt(p.value(i)) == k && watch.whole(1) && key.getToggleState() && !key.getWantsKeyboardFocus();
            p.set(i, k == 0 ? 1.f : 0.f, false);
            ok = ok && !key.getToggleState();
            p.set(i, float(k), false);
            ok = ok && key.getToggleState();
        }
        p.set(i, 0, false);
        test(ok, std::string(p.specs[i].name) + " sets its parameter in one gesture and follows the host");
    }
    for (const size_t i : {S::match, S::learn}) {
        auto& key = dynamic_cast<juce::Button&>(w.part(p.specs[i].id));
        Watch watch(p.parameter(i));
        key.setToggleState(false, juce::sendNotificationSync);
        const bool off = p.value(i) < .5f && watch.whole(1);
        p.set(i, 1, false);
        test(off && key.getToggleState(), std::string(p.specs[i].name) + " switches in one gesture and follows the host");
    }
    auto& knob = dynamic_cast<juce::Slider&>(w.part("trim"));
    knob.setValue(-3, juce::sendNotificationSync);
    const bool there = near(p.value(S::trim), -3, .01f);
    p.set(S::trim, 4, false);
    test(there && near(float(knob.getValue()), 4, .01f), "Reference level is bound both ways");
    Watch watch(p.parameter(S::slot));
    w.press("slot2");
    test(near(p.value(S::slot), 1, .01f) && watch.whole(1), "A click on a slot chooses it");
}

void windowCheck() {
    Desk d;
    auto& p = d.plugin;
    d.load(0, files.finished);
    Window w(p);
    auto& scope = w.part("scope");
    const float y = float(scope.getHeight()) * .4f;
    settle(w.editor);
    const float left = handle(scope, y, false), right = handle(scope, y, true);
    test(left > 20 && right > 850, "Both edges wait at the ends of the picture");
    const float perOctave = (right - left) / std::log2(1000.f);
    {
        Watch on(p.parameter(S::window)), low(p.parameter(S::windowLow)), high(p.parameter(S::windowHigh));
        click(w, scope, {left, y});
        test(on.changes + low.changes + high.changes + on.begun + low.begun == 0, "A plain click on an edge writes nothing");
        drag(w, scope, {left, y}, {3 * perOctave, 0});
        test(near(p.value(S::windowLow), 160, 3) && p.value(S::window) > .5f && low.whole(1) && on.whole(1) && high.begun == 0, "Dragging the left edge in opens a window, in one gesture on each control it moves");
    }
    drag(w, scope, {right, y}, {-4 * perOctave, 0});
    test(near(p.value(S::windowHigh), 1250, 25), "The right edge is the top");
    {
        Watch low(p.parameter(S::windowLow)), high(p.parameter(S::windowHigh)), on(p.parameter(S::window));
        drag(w, scope, {left + 4 * perOctave, y}, {perOctave, 0});
        test(near(p.value(S::windowLow), 320, 7) && near(p.value(S::windowHigh), 2500, 50) && low.whole(1) && high.whole(1) && on.begun == 0, "Dragging the middle slides both by the same interval");
    }
    drag(w, scope, {left + 5.5f * perOctave, y}, {2000, 0});
    test(near(p.value(S::windowHigh), 20000, 2) && near(p.value(S::windowHigh) / p.value(S::windowLow), 7.8f, .2f), "Slid against the end it keeps its width");
    p.set(S::windowLow, 200, false);
    p.set(S::windowHigh, 500, false);
    w.editor.advance();
    drag(w, scope, {left + perOctave * std::log2(10.f), y}, {600, 0});
    test(p.value(S::windowLow) < 500 && p.value(S::windowLow) > 430, "One edge cannot cross the other");
    drag(w, scope, {left + perOctave * std::log2(p.value(S::windowLow) / 20.f), y}, {-perOctave, 0});
    const float whole = p.value(S::windowLow);
    p.set(S::windowLow, 446.f, false);
    w.editor.advance();
    drag(w, scope, {left + perOctave * std::log2(446.f / 20.f), y}, {-perOctave, 0}, true);
    test(p.value(S::windowLow) > 380 && whole < 230, "Shift makes the same drag finer");
    Watch on(p.parameter(S::window));
    twice(w, scope, {left + 7 * perOctave, y});
    const bool off = p.value(S::window) < .5f;
    twice(w, scope, {left + 7 * perOctave, y});
    test(off && p.value(S::window) > .5f && on.whole(2), "Double-click switches the window off, and on again as it was");
    bool heard = true, away = true;
    for (int i = 0; i < 6; ++i) {
        const auto& way = S::presets[size_t(i + 1)].values;
        const auto id = "region" + String(i + 1);
        w.press(id);
        heard = heard && p.value(S::window) > .5f && near(p.value(S::windowLow) / way[S::windowLow], 1, .005f) && near(p.value(S::windowHigh) / way[S::windowHigh], 1, .005f);
        w.press(id);
        away = away && p.value(S::window) < .5f;
        w.press(id);
    }
    test(heard && away, "A click on a region opens the window its way of listening opens, and a second click closes it");
    Watch open(p.parameter(S::windowLow));
    {
        Window brief(p);
        p.setCurrentProgram(3);
        settle(brief.editor);
        auto& there = brief.part("scope");
        const float at = handle(there, y, false);
        there.mouseDown(pull(there, {at, y}, {at, y}));
        there.mouseDrag(pull(there, {at, y}, {at + 12, y}));
    }
    test(open.begun == open.ended, "Closing the window mid-drag ends the gesture");
}

void loops() {
    Desk d;
    auto& p = d.plugin;
    d.load(0, files.finished);
    Window w(p);
    auto& reel = w.part("reel");
    const float from = 9, wide = float(reel.getWidth()) - 18, y = 45;
    const auto at = [&](double seconds) { return Place {from + wide * float(seconds / 56), y}; };
    drag(w, reel, at(0), at(16) - at(0));
    drag(w, reel, at(56), at(24) - at(56));
    auto card = p.records.card(0);
    test(near(float(card.loop.from), 16, .3f) && near(float(card.loop.to), 24, .3f), "Both ends of the loop can be dragged");
    test(d.measured(0) && p.records.card(0).measured.loudness > p.records.clip(0).lock()->whole.loudness - .5f, "The loop is measured once the hand lets go");
    w.editor.advance();
    test(reel.getDescription().startsWith("Loop 0:1") && reel.getDescription().contains("LUFS"), "Its times and its own loudness are shown");
    const auto direct = S::analyse(*p.records.clip(0).lock(), size_t(p.records.card(0).loop.from * sr + .5), size_t(p.records.card(0).loop.to * sr + .5));
    test(near(direct.loudness, p.records.card(0).measured.loudness, .01f), "And it is the loudness of exactly that stretch");
    d.until([&] { return p.engine.view.position[0].load() >= int(15.5 * sr); });
    click(w, reel, at(20));
    d.play(0); d.play(0);
    test(near(float(p.engine.view.position[0].load()) / sr, 20, .3f), "A click plays from there");
    click(w, reel, at(50));
    d.play(0); d.play(0);
    const float place = float(p.engine.view.position[0].load()) / sr;
    test(place > 15.5f && place < 24.5f, "A click outside the loop stays in the loop");
    bool inside = true;
    for (int i = 0; i < 100; ++i) { d.play(.1f); const float s = float(p.engine.view.position[0].load()) / sr; inside = inside && s > 15.6f && s < 24.4f; }
    test(inside, "The engine goes round the loop");
    drag(w, reel, at(30), at(40) - at(30));
    card = p.records.card(0);
    test(near(float(card.loop.from), 30, .3f) && near(float(card.loop.to), 40, .3f), "Dragging across makes a new loop");
    twice(w, reel, at(35));
    test(p.records.card(0).loop.whole() && d.measured(0) && near(p.records.card(0).measured.loudness, p.records.clip(0).lock()->whole.loudness, .001f), "Double-click takes the whole record");
    // With no host running, a long drag must not flood the engine with messages.
    p.records.setLoop(0, {10, 20}, true);
    for (int i = 0; i < 2000; ++i) p.records.setLoop(0, {10 + i * .001, 20}, false);
    p.records.setLoop(0, {12, 20}, true);
    d.until([&] { return p.engine.view.averaged.load() >= 0 && p.engine.view.position[0].load() >= 12 * sr; });
    test(p.engine.view.position[0].load() >= 12 * sr, "Two thousand moves with the host asleep end where the hand did");
}

// The notice is up exactly when the engine says that something else is being heard.
void notices() {
    Desk d;
    auto& p = d.plugin;
    d.load(0, files.finished);
    Window w(p);
    bool agrees = true;
    const auto look = [&](std::initializer_list<const char*> contains) {
        d.play(.1f);
        w.editor.advance();
        agrees = agrees && shows(w, "plainMix") == p.engine.view.altered.load() && laid(w);
        const auto s = says(w);
        const bool all = std::all_of(contains.begin(), contains.end(), [&](const char* part) { return s.contains(part); });
        if (!all) std::cout << "      it says: " << s << '\n';
        return all;
    };
    d.wire = true;
    test(look({"You are hearing your mix, untouched"}) && d.wire && !shows(w, "plainMix"), "On the plain mix it says so, and the sound is a wire");
    p.set(S::listen, 1, false);
    test(look({"not hearing your mix", "the reference"}) && shows(w, "plainMix"), "Reference is named");
    p.set(S::windowLow, 200, false); p.set(S::windowHigh, 500, false); p.set(S::window, 1, false); p.set(S::image, 1, false);
    test(look({"the reference", "only 200 to 500 Hz", "in mono"}), "So are the window and mono on top of it");
    p.set(S::listen, 0, false);
    test(look({"not hearing your mix as it is", "200 to 500 Hz"}), "And with your own mix narrowed");
    p.set(S::window, 0, false); p.set(S::image, 2, false);
    test(look({"the sides only"}), "And the sides");
    p.set(S::listen, 1, false); p.set(S::window, 1, false);
    d.play(.1f);
    w.editor.advance();
    {
        Watch a(p.parameter(S::listen)), b(p.parameter(S::window)), c(p.parameter(S::image));
        w.press("plainMix");
        test(a.whole(1) && b.whole(1) && c.whole(1) && p.value(S::listen) + p.value(S::window) + p.value(S::image) < .01f, "One click goes back to the plain mix, in proper gestures");
    }
    test(look({"untouched"}) && !shows(w, "plainMix"), "And the notice goes");
    d.wire = true;
    d.play(.2f);
    test(d.wire, "What leaves is the mix, bit for bit");
    p.set(S::window, 1, false); p.set(S::windowLow, 20, false); p.set(S::windowHigh, 20000, false);
    test(look({"untouched"}) && !shows(w, "plainMix"), "A window with both edges at the ends is no window");
    p.set(S::window, 0, false);

    p.set(S::listen, 1, false);
    d.head.playing = false;
    test(look({"Waiting for the host to play", "Always"}), "With the host stopped it says why the reference is silent");
    p.set(S::run, 1, false);
    test(look({"the reference"}) && !says(w).contains("Waiting"), "On Always it plays on");
    d.head.playing = true;
    p.set(S::run, 0, false);
    w.press("slot4");
    test(look({"reference 4 is empty"}), "An empty slot is named as the reason for silence");
    p.set(S::slot, 0, false);
    p.setNonRealtime(true);
    d.play(.1f);
    d.wire = true;
    test(look({"Offline bounce", "untouched"}) && !shows(w, "plainMix") && d.wire && p.engine.view.guarded.load(), "An offline bounce passes the mix and says so");
    p.setNonRealtime(false);
    test(look({"not hearing your mix"}) && agrees, "The notice was there exactly when the engine said so, every time");
    p.set(S::image, 1, false);
    {
        Window brief(p);
    }
    test(p.value(S::listen) < .01f && p.value(S::image) > .99f, "Closing the window stops the reference and keeps the way of listening");
}

void gaps() {
    Desk d;
    auto& p = d.plugin;
    constexpr std::array<float, 6> ours {-24, -22, -20, -28, -34, -40}, theirs {-20, -22, -26, -24, -30, -30};
    const auto mix = chord(ours, 8);
    d.source = &mix;
    d.load(0, files.tones);
    p.records.measureAgain();
    Window w(p);
    const auto told = [&](int i) { return help(w.part("region" + String(i + 1))); };
    d.play(2);
    w.editor.advance();
    test(!told(0).contains("your mix has"), "No difference is claimed after two seconds");
    d.play(6);
    w.editor.advance();
    std::vector<float> l, r;
    for (const auto x : mix) { l.push_back(x.l); r.push_back(x.r); }
    const float apart = S::make(l, r, sr, sr)->whole.loudness - p.records.card(0).measured.loudness;
    const auto agree = [&] {
        bool ok = true;
        for (int i = 0; i < 6; ++i) {
            const float expected = ours[size_t(i)] - theirs[size_t(i)] - apart;
            const auto s = told(i);
            const float amount = s.fromFirstOccurrenceOf("mix has ", false, false).getFloatValue();
            const bool right = std::abs(expected) < .5f ? s.contains("about the same") : s.contains(expected > 0 ? " more" : " less") && near(amount, std::abs(expected), .35f);
            if (!right) std::cout << "      expected " << expected << ", it says " << s << '\n';
            ok = ok && right;
        }
        return ok;
    };
    test(agree(), "Every region's difference has the right sign and size");
    p.set(S::match, 0, false);
    p.set(S::trim, 6, false);
    d.play(1);
    w.editor.advance();
    test(agree(), "Match off and the level turned up leave the differences as they were");
    p.set(S::match, 1, false);
    p.set(S::trim, 0, false);
    const auto numbers = w.part("numbers").getDescription();
    test(numbers.contains(std::abs(apart) < .5f ? "equally loud" : apart > 0 ? "louder" : "quieter") && numbers.contains("neither loses much") && numbers.contains("squashed"), "The numbers have their verdicts");
    w.press("again");
    d.play(.1f);
    w.editor.advance();
    test(!told(2).contains("your mix has"), "Start again forgets them");
    d.play(8);
    w.editor.advance();
    test(agree(), "And finds them again");
    p.records.setLoop(0, {1, 5}, true);
    d.play(.1f);
    w.editor.advance();
    test(!told(2).contains("your mix has"), "Another loop has to be heard before it is compared");
    d.play(7);
    w.editor.advance();
    test(agree(), "Then it is");
}

void pictures() {
    Desk d;
    auto& p = d.plugin;
    d.load(0, files.finished);
    d.head.playing = false;
    d.play(.5f);
    Window w(p);
    settle(w.editor);
    for (int i = 0; i < 6; ++i) settle(w.editor);
    const auto area = w.part("scope").getBounds().withTrimmedTop(50).withTrimmedBottom(90);
    const auto still = render(w.editor);
    settle(w.editor);
    test(same(still, render(w.editor), area), "It holds still in silence");
    d.head.playing = true;
    d.play(2);
    for (int i = 0; i < 10; ++i) w.editor.advance();
    const auto first = render(w.editor);
    d.play(.21f);
    for (int i = 0; i < 4; ++i) w.editor.advance();
    const auto second = render(w.editor);
    test(!same(still, first, area) && !same(first, second, area), "The spectra move with the sound");
    test(!same(first, second, w.part("reel").getBounds()), "So does the playhead");
    {
        auto patched = first.createCopy();
        juce::Graphics g(patched);
        g.reduceClipRegion(w.face.covered());
        w.editor.paintEntireComponent(g, false);
        test(same(patched, second, w.face.covered(), 1), "A partial repaint matches a full one");
    }
    std::vector<juce::Image> seen {second};
    bool apartAll = true;
    for (const auto* id : {"Reference", "region4", "plainMix", "Mono", "Side"}) {
        w.press(id);
        d.play(.05f);
        w.editor.advance();
        seen.push_back(render(w.editor));
        const auto lane = w.part("scope").getBounds().withTrimmedTop(24).withHeight(24);
        apartAll = apartAll && !same(seen[seen.size() - 2], seen.back(), lane);
    }
    test(apartAll, "Reference, a window, the plain mix, mono and the sides each look different");
}

void learning() {
    Desk d;
    auto& p = d.plugin;
    Window w(p);
    w.press("spine");
    auto& drawer = w.drawer();
    test(drawer.isOpen() && drawer.page() == -1 && laid(w) && w.part("scope").getWidth() >= 640, "The open notebook leaves the picture 640 wide");
    w.press("lesson4");
    const auto before = p.settings();
    test(dynamic_cast<juce::Button&>(w.part("setUp")).getButtonText() == "Load one", "Without a reference a lesson offers to load one");
    w.press("setUp");
    test(d.asked == std::vector<size_t> {0} && before == p.settings() && !p.kept, "And moves nothing until there is one");
    d.load(0, files.finished);
    w.editor.advance();
    test(dynamic_cast<juce::Button&>(w.part("setUp")).getButtonText() == "Set it up", "With one, it sets up");
    p.set(S::trim, 2.5f, false);
    p.set(S::windowLow, 300, false);
    p.set(S::run, 1, false);
    const auto mine = p.settings();
    w.press("contents");
    struct Expect { float low, high; int image; bool match; };
    constexpr std::array<Expect, Plugin::lessonCount> expect {{{20, 20000, 0, true}, {20, 20000, 0, false}, {20, 80, 0, true}, {200, 500, 0, true}, {2000, 6000, 0, true},
        {6000, 20000, 0, true}, {20, 20000, 0, true}, {20, 20000, 1, true}, {20, 20000, 2, true}, {20, 20000, 0, true}}};
    bool fits = true, promises = true;
    for (int i = 0; i < Plugin::lessonCount; ++i) {
        w.press(i == 0 ? "lesson1" : "forward");
        const bool fit = drawer.page() == i && drawer.fits() && laid(w);
        if (!fit) std::cout << "      lesson " << i + 1 << " does not fit\n";
        fits = fits && fit;
        // From the worst place a learner could have left things.
        for (const size_t k : {S::listen, S::match, S::trim, S::window, S::windowLow, S::windowHigh, S::image}) if (i > 0) p.set(k, p.specs[k].high, false);
        w.press("setUp");
        const auto& e = expect[size_t(i)];
        const bool good = p.value(S::listen) < .5f && near(p.value(S::windowLow), e.low, .1f) && near(p.value(S::windowHigh), e.high, 1) && juce::roundToInt(p.value(S::image)) == e.image &&
            (p.value(S::match) > .5f) == e.match && (p.value(S::window) > .5f) == (e.high - e.low < 19000) && near(p.value(S::trim), 0, .01f);
        if (!good) std::cout << "      lesson " << i + 1 << " is not set as described\n";
        promises = promises && good;
    }
    test(fits, "All ten lessons fit their page");
    test(promises, "Set it up does what each lesson says, from anywhere");
    test(shows(w, "putBack"), "The way back is on show");
    w.press("putBack");
    bool back = !shows(w, "putBack");
    for (size_t i = 0; i < S::count; ++i) back = back && near(p.value(i), mine[i], .001f);
    test(back, "My settings back undoes ten lessons in a row");
    p.set(S::learn, 0, false);
    w.editor.advance();
    test(!drawer.isVisible() && laid(w) && w.part("scope").getWidth() == 944, "Learn off is the same tool without the notebook");
    // What two lessons say about records in general is at least true of the engine: sides only is empty in a mono one.
    d.load(1, files.mono);
    test(p.records.card(1).measured.lowWidth < -59.f && p.records.card(1).measured.width < -59.f, "A mono record has nothing at the sides");
}

// ---- Pictures

void album() {
    if (out == File {}) return;
    Desk d;
    auto& p = d.plugin;
    Window w(p);
    const auto photo = [&](const String& name, int width = 1000, float pixels = 1.f) {
        // Sound and picture together, as in a session, so the spectrum is caught in motion.
        takePhoto(w.editor, "Spyglass" + name, width, pixels, [&] {
            for (int i = 0; i < 40; ++i) { d.play(1.f / 60.f); w.editor.advance(); }
        });
    };
    d.play(3);
    photo("-empty");
    photo("-empty-small", 750);
    const auto lost = shelf->write("Old Favourite, First Pressing.wav", home());
    d.load(0, files.finished);
    d.load(1, files.other);
    d.load(2, lost);
    p.records.setLoop(0, {16, 24}, true);
    d.measured(0);
    const auto listen = [&] { d.at = 0; p.records.seek(0, 16); d.play(14.35f); };
    listen();
    photo("");
    photo("-small", 750);
    photo("-large", 1400);
    photo("-retina", 1000, 2.f);
    w.press("Reference");
    listen();
    photo("-reference");
    w.press("region3");
    photo("-reference-window");
    photo("-reference-window-small", 750);
    w.press("plainMix");
    w.press("region3");
    listen();
    photo("-window");
    w.press("plainMix");
    w.press("Mono");
    listen();
    photo("-mono");
    w.press("Side");
    photo("-side");
    w.press("plainMix");
    dynamic_cast<juce::Button&>(w.part("match")).setToggleState(false, juce::sendNotificationSync);
    listen();
    photo("-unmatched");
    p.set(S::match, 1, false);
    p.setNonRealtime(true);
    d.play(.2f);
    photo("-offline");
    p.setNonRealtime(false);
    w.press("Reference");
    d.head.playing = false;
    d.play(.2f);
    photo("-waiting");
    photo("-waiting-small", 750);
    d.head.playing = true;
    w.press("Mix");
    juce::MemoryBlock state;
    p.getStateInformation(state);
    lost.deleteFile();
    p.records.clear(2);
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    d.until([&] { return d.stage(2) == Stage::missing; });
    w.press("slot3");
    photo("-missing");
    w.press("slot1");
    listen();
    w.press("spine");
    photo("-lessons");
    photo("-lessons-small", 750);
    for (int i = 1; i <= Plugin::lessonCount; ++i) {
        w.press("contents");
        w.press("lesson" + String(i));
        w.press("setUp");
        listen();
        photo("-lesson-" + String(i).paddedLeft('0', 2));
        if (i == 4) photo("-lesson-small", 750);
    }
    w.press("putBack");
    w.press("contents");
    w.press("spine");
    p.set(S::learn, 0, false);
    listen();
    photo("-plain");
    photo("-plain-small", 750);
}
} // namespace

int main(int argc, char** argv) {
    return run(argc, argv, [] {
        shelf = std::make_unique<Shelf>();
        files.finished = shelf->write("A Finished Record.wav", record());
        files.other = shelf->write("Another Record With A Long Name (Remastered).wav", Samples(record().begin(), record().begin() + 30 * sr));
        files.mono = shelf->write("Mono.wav", Samples(home().begin(), home().begin() + 4 * sr), sr, 1);
        files.brief = shelf->write("Brief.wav", Samples(home().begin(), home().begin() + 26460), 44100);
        files.silent = shelf->write("Silent.wav", Samples(4800));
        files.tones = shelf->write("Tones.wav", chord({-20, -22, -26, -24, -30, -30}, 8));
        files.notes = shelf->folder.getChildFile("Notes.wav");
        files.notes.replaceWithText("Not a recording at all.");
        {
            Plugin plugin;
            generic(plugin);
        }
        loading();
        formats();
        lifetimes();
        rates();
        sessions();
        controls();
        windowCheck();
        loops();
        notices();
        gaps();
        pictures();
        learning();
        album();
        shelf.reset();
    });
}
