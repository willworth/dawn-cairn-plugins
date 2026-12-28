// Shared by the headless panel labs of the see-through effects: real audio, real editors,
// real clicks, and pictures to look at. Each lab is one program, so each plugin can keep its own.
#pragma once

#include "Check.h"
#include "GlassKit.h"
#include "Processor.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace lab {
using namespace check;
using juce::File;
using juce::String;
using Buffer = juce::AudioBuffer<float>;
using Drawer = dawn::ui::glass::Drawer;
constexpr int block = 256;
inline File out;

inline void settle(dawn::ui::Editor& editor) { for (int i = 0; i < 40; ++i) editor.advance(); }

inline juce::Image render(dawn::ui::Editor& editor, float pixels = 1.f) {
    juce::Image image(juce::Image::ARGB, juce::roundToInt(float(editor.getWidth()) * pixels),
                      juce::roundToInt(float(editor.getHeight()) * pixels), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(pixels));
    editor.paintEntireComponent(g, false);
    return image;
}

inline void takePhoto(dawn::ui::Editor& editor, const String& name, int width = 1000, float pixels = 1.f,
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
inline bool same(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area, int rounding = 0) {
    const auto far = [rounding](juce::uint8 x, juce::uint8 y) { return std::abs(int(x) - int(y)) > rounding; };
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (const auto p = a.getPixelAt(x, y), q = b.getPixelAt(x, y);
                far(p.getRed(), q.getRed()) || far(p.getGreen(), q.getGreen()) || far(p.getBlue(), q.getBlue())) return false;
    return true;
}

inline juce::MouseEvent mouse(juce::Component& target, float x, float y) {
    return {juce::Desktop::getInstance().getMainMouseSource(), {x, y}, juce::ModifierKeys::leftButtonModifier,
            1.f, 0.f, 0.f, 0.f, 0.f, &target, &target, juce::Time::getCurrentTime(), {x, y},
            juce::Time::getCurrentTime(), 1, false};
}
// The same, some way into a drag that began at `from`.
inline juce::MouseEvent pull(juce::Component& target, juce::Point<float> from, juce::Point<float> to, bool shift = false) {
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
inline float loop(float t) {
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

inline bool inside(const juce::Component& parent) {
    for (auto* child : parent.getChildren())
        if (child->isVisible() && (!parent.getLocalBounds().contains(child->getBounds()) || !inside(*child))) return false;
    return true;
}
inline bool clickable(const juce::Component& c) {
    bool self = false, children = false;
    c.getInterceptsMouseClicks(self, children);
    return self;
}
// No two visible controls on the face may share a pixel, except a note laid over its own knob.
inline bool apart(const juce::Component& face) {
    std::vector<juce::Component*> seen;
    for (auto* child : face.getChildren()) {
        if (!child->isVisible() || (child->getComponentID().isEmpty() && !clickable(*child))) continue;
        for (auto* other : seen) if (child->getBounds().intersects(other->getBounds())) return false;
        seen.push_back(child);
    }
    return true;
}

// Holds for any face built on the shared panel.
inline void generic(auto& p) {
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

inline void host(const File& file) {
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

// Reads `--out <folder>` for pictures and `--vst3 <path>` for built plugins to open, then runs the checks.
inline int run(int argc, char** argv, const std::function<void()>& checks) {
    juce::ScopedJuceInitialiser_GUI gui;
    for (int i = 1; i < argc; ++i) {
        if (String(argv[i]) == "--out" && i + 1 < argc) {
            out = File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i]));
            if (out.createDirectory().failed()) return 2;
        } else if (String(argv[i]) == "--vst3" && i + 1 < argc) {
            host(File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i])));
        } else return 2;
    }
    checks();
    return result();
}
} // namespace lab
