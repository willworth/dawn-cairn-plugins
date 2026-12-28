#include "Check.h"
#include "afterword/Source/Plugin.h"
#include "patter/Source/Plugin.h"
#include "tintype/Source/Plugin.h"

// One pen, three ways. Bounce a single hit from Patter, put that actual file
// through Tintype's importer, then use the resulting keyboard to feed Afterword.
// These are offline performance examples. Nothing opens a microphone or speaker.
namespace {
using namespace check;
using juce::File;
using juce::MidiBuffer;
using juce::MidiMessage;
using P = patter::Patter;
using T = tintype::Tintype;
using A = afterword::Afterword;
constexpr int block = 192;

int samples(double seconds) { return static_cast<int>(std::lround(seconds * sr)); }
void note(MidiBuffer& midi, double at, int key, int velocity, double length) {
    midi.addEvent(MidiMessage::noteOn(1, key, static_cast<juce::uint8>(velocity)), samples(at));
    midi.addEvent(MidiMessage::noteOff(1, key), samples(at + length));
}

Samples render(dawn::ProcessorBase& p, double seconds, const MidiBuffer& notes = {}, std::span<const Frame> in = {}) {
    Samples y(static_cast<size_t>(samples(seconds)));
    for (int i = 0; i < samples(seconds); i += block) {
        const int n = std::min(block, samples(seconds) - i);
        juce::AudioBuffer<float> data(2, n);
        data.clear();
        for (int j = 0; j < n && static_cast<size_t>(i + j) < in.size(); ++j) {
            const auto v = in[static_cast<size_t>(i + j)];
            data.setSample(0, j, v.l);
            data.setSample(1, j, v.r);
        }
        MidiBuffer midi;
        midi.addEvents(notes, i, n, -i);
        p.processBlock(data, midi);
        for (int j = 0; j < n; ++j)
            y[static_cast<size_t>(i + j)] = {data.getSample(0, j), data.getSample(1, j)};
    }
    return y;
}

void append(Samples& output, std::span<const Frame> section) {
    output.insert(output.end(), section.begin(), section.end());
}
void printSection(Samples& reel, const std::string& name, Samples section, float target) {
    const auto fade = std::min<size_t>(section.size(), sr / 12);
    for (size_t i = 0; i < fade; ++i) {
        auto& v = section[section.size() - i - 1];
        const float k = smooth(float(i) / float(fade));
        v.l *= k;
        v.r *= k;
    }
    wav(name + ".wav", section, target);
    if (rms(section) < 1.e-6 || peak(section) > 1.f) return;
    const auto level = std::min(.82f / peak(section), target / static_cast<float>(rms(section)));
    for (auto v : section) reel.push_back({v.l * level, v.r * level});
    reel.resize(reel.size() + sr / 5);
}
template <class Plugin> void save(Plugin& p, const File& path) {
    const auto xml = p.snapshot();
    const auto data = xml->toString();
    const bool saved = path.replaceWithText(data);
    auto read = juce::parseXML(path);
    Plugin check;
    test(saved && read && check.restore(*read, false) && check.snapshot()->toString() == data,
         path.getFileName().toStdString() + " loads into a fresh instance");
}
} // namespace

void firstListen(const juce::File& folder) {
    using namespace check;
    destination = folder.getFullPathName().toStdString();
    Samples reel;
    patter::Plugin desk;
    desk.prepareToPlay(sr, block);
    desk.set(P::colour, .38f, false);
    desk.set(P::decay, .68f, false);
    desk.set(P::kit, .86f, false);
    desk.set(P::direct, 0, false);
    desk.set(P::metre, 1, false);
    desk.set(P::guide, 1, false);
    MidiBuffer taps;
    note(taps, .09, 38, 112, .04);
    auto pen = render(desk, .76, taps);
    wav("The nib.wav", pen, .037f);
    auto rhythm = pen;
    desk.post({P::record});
    taps.clear();
    struct Tap { double at; int drum, force; };
    for (auto hit : std::initializer_list<Tap>{{0, 36, 118}, {.014, 42, 63}, {.242, 42, 74}, {.381, 38, 44},
          {.508, 38, 95}, {.746, 36, 99}, {.876, 42, 41}, {1.018, 42, 88}, {1.23, 38, 65}, {1.367, 42, 50}})
        note(taps, hit.at, hit.drum, hit.force, .035);
    append(rhythm, render(desk, 1.5, taps));
    desk.post({P::record});
    desk.post({P::preview});
    append(rhythm, render(desk, 1.5));
    const auto take = desk.engine.pattern();
    test(take.size == 10 && take.duration == 1500000 && patter::writeMidi(take, desk.activeGrid(),
         folder.getChildFile("Three beats.mid")), "Patter first pass and three-beat MIDI");
    desk.set(P::metre, 2, false);
    append(rhythm, render(desk, 1.5));
    desk.post({P::preview});
    append(rhythm, render(desk, .38));
    test(patter::writeMidi(take, desk.activeGrid(), folder.getChildFile("Two beats.mid")),
         "Same take with two dotted beats");
    save(desk, folder.getChildFile("The same six.patterpreset"));
    printSection(reel, "1 Patter", std::move(rhythm), .072f);

    tintype::Plugin glass;
    glass.prepareToPlay(sr, block);
    const auto exposure = tintype::readAudio(folder.getChildFile("The nib.wav"));
    test(exposure.error.isEmpty() && glass.use(exposure.plate), "Tintype takes a print of the Patter hit on disk");
    if (!exposure.plate.valid()) return;
    std::cout << "      Nib root " << exposure.plate.root << " Hz, " << exposure.plate.seconds << " s\n";
    glass.set(T::develop, 1330, false);
    glass.set(T::position, .84f, false);
    glass.set(T::fade, .38f, false);
    glass.set(T::focus, .77f, false);
    glass.set(T::brightness, .51f, false);
    glass.set(T::grain, .40f, false);
    glass.set(T::attack, 9.f, false);
    glass.set(T::width, .82f, false);
    glass.set(T::halo, .74f, false);
    glass.set(T::release, 1480, false);
    save(glass, folder.getChildFile("Nib at dusk.tintypepreset"));
    MidiBuffer keys;
    note(keys, .06, 67, 103, 1.1);
    note(keys, 1.61, 43, 74, 2.71);
    note(keys, 1.68, 55, 84, 2.64);
    note(keys, 1.76, 62, 96, 2.54);
    note(keys, 1.82, 69, 84, 2.47);
    for (int i = 0; i <= 160; ++i) {
        const auto intensity = std::sin(i * std::numbers::pi / 160.);
        keys.addEvent(MidiMessage::controllerEvent(1, 1, int(127. * intensity)),
                      samples(3.12 + .007 * i));
    }
    auto keyboard = pen;
    append(keyboard, render(glass, 5.79, keys));
    test(rms(region(keyboard, 3.2, 4.8)) > .01, "The pen sustains as a keyboard");
    printSection(reel, "2 Tintype", std::move(keyboard), .059f);

    afterword::Plugin back;
    back.prepareToPlay(sr, block);
    back.setCurrentProgram(2);
    back.set(A::floorDb, -46, false);
    back.set(A::pause, 125, false);
    back.set(A::length, 2.f, false);
    back.set(A::reach, 1010, false);
    back.set(A::swell, .22f, false);
    back.set(A::scatter, 0.f, false);
    back.set(A::shade, .26f, false);
    back.set(A::send, .96f, false);
    save(back, folder.getChildFile("The other hand.afterwordpreset"));
    keys.clear();
    glass.reset();
    note(keys, .025, 67, 94, .36);
    note(keys, .408, 74, 103, .43);
    note(keys, 3.36, 55, 93, .64);
    note(keys, 3.40, 62, 85, .56);
    note(keys, 3.48, 69, 104, .51);
    auto dry = render(glass, 6.6, keys);
    for (size_t i = 0; i < dry.size(); ++i) {
        const auto time = float(i) / sr;
        const auto damp = smooth(((time < 3.36f ? .95f : 4.19f) - time) * 18.f);
        dry[i].l *= damp;
        dry[i].r *= damp;
    }
    auto answer = render(back, 6.6, {}, dry);
    test(back.engine.view.replies == 2 && rms(region(answer, 1.34, 2.24)) > .006 &&
         rms(region(answer, 4.5, 5.8)) > .006, "Afterword answers both keyboard phrases");
    printSection(reel, "3 Afterword", std::move(answer), .061f);
    wav("First listen.wav", reel);
}
