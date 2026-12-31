#include "Panel.h"
#include "Check.h"
#include "afterword/Source/Plugin.h"
#include "patter/Source/Plugin.h"
#include "tintype/Source/Plugin.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <chrono>
#include <string_view>
#include <thread>

using namespace check;

void firstListen(const juce::File& folder);

namespace {
using juce::String;
using juce::File;
using juce::AudioProcessor;
using juce::MidiMessage;
using juce::MidiBuffer;
using Buffer = juce::AudioBuffer<float>;
using TK = tintype::Tintype;
using PT = patter::Patter;
using AW = afterword::Afterword;
constexpr int block = 128;
File out;

void takePhoto(dawn::ui::Editor& editor, const String& name, int width, float pixels = 1.f) {
    if (out == File{}) return;
    const int height = juce::roundToInt(width * .64);
    editor.setSize(width, height);
    editor.advance();
    juce::Image image(juce::Image::ARGB, juce::roundToInt(width * pixels), juce::roundToInt(height * pixels), true);
    {
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(pixels));
        editor.paintEntireComponent(g, false);
    }
    const auto file = out.getChildFile(name + ".png");
    juce::MemoryOutputStream bytes;
    test(juce::PNGImageFormat().writeImageToStream(image, bytes) &&
         file.replaceWithData(bytes.getData(), bytes.getDataSize()),
         ("Snapshot " + name).toStdString());
}

void drawSizes(dawn::ui::Editor& editor, String name) {
    takePhoto(editor, name + "-small", 750);
    takePhoto(editor, name + "-large", 1400);
    takePhoto(editor, name + "-retina", 1000, 2.f);
    takePhoto(editor, name, 1000);
}

template <class P> void editorCheck(P& p) {
    auto base = std::unique_ptr<juce::AudioProcessorEditor>(p.createEditor());
    auto& editor = dynamic_cast<dawn::ui::Editor&>(*base);
    auto& face = editor.getFace();
    const auto tag = p.getName().toStdString();
    test(!editor.getWantsKeyboardFocus() && !editor.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)),
         tag + " leaves space to the host");
    auto* program = dynamic_cast<juce::ComboBox*>(face.findChildWithID("program"));
    auto* next = dynamic_cast<juce::Button*>(face.findChildWithID("next"));
    next->onClick();
    editor.advance();
    test(p.getCurrentProgram() == 1 && program->getSelectedItemIndex() == 1, tag + " preset arrows follow host");
    program->setSelectedItemIndex(0, juce::sendNotificationSync);
    test(p.getCurrentProgram() == 0, tag + " factory menu recalls original");
    bool inside = true;
    for (auto* child : face.getChildren()) inside = inside && face.getLocalBounds().contains(child->getBounds());
    test(inside, tag + " controls fit stage");
    p.set(0, p.specs[0].high, false);
    juce::MemoryBlock state;
    p.getStateInformation(state);
    p.setCurrentProgram(2);
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    test(std::abs(p.value(0) - p.specs[0].high) < .001f && p.getCurrentProgram() == 0,
         tag + " manual edit and preset recall together");
    const auto beforeCorrupt = p.value(0);
    p.setStateInformation("bad", 3);
    test(p.value(0) == beforeCorrupt, tag + " broken session leaves sound untouched");
    p.setCurrentProgram(0);
    p.releaseResources();
}

juce::MouseEvent mouse(juce::Component& target, float x, float y, bool shift = false) {
    const auto flags = juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0);
    return {juce::Desktop::getInstance().getMainMouseSource(), {x, y}, flags,
            1.f, 0.f, 0.f, 0.f, 0.f, &target, &target, juce::Time::getCurrentTime(), {x, y},
            juce::Time::getCurrentTime(), 1, false};
}

void audio(AudioProcessor& p, MidiBuffer& messages, int n = block) {
    Buffer data(2, n);
    data.clear();
    p.processBlock(data, messages);
}

bool makeFile(juce::AudioFormat& format, const File& path) {
    std::unique_ptr<juce::OutputStream> output(path.createOutputStream());
    if (!output) return false;
    auto writer = format.createWriterFor(output, juce::AudioFormatWriterOptions().withSampleRate(sr)
        .withNumChannels(2).withBitsPerSample(24));
    if (!writer) return false;
    Buffer data(2, sr);
    for (int i = 0; i < sr; ++i) {
        const auto t = static_cast<float>(i) / sr;
        const auto x = .32f * std::sin(dawn::tau * 347.2f * t) + .18f * pluck(t, 694.4f);
        data.setSample(0, i, x);
        data.setSample(1, i, -x);
    }
    return writer->writeFromAudioSampleBuffer(data, 0, sr);
}

void tintypeCheck() {
    tintype::Plugin plugin;
    plugin.prepareToPlay(sr, block);
    MidiBuffer midi;
    std::unique_ptr<juce::AudioProcessorEditor> base(plugin.createEditor());
    auto& editor = dynamic_cast<dawn::ui::Editor&>(*base);
    auto& face = editor.getFace();
    auto& target = dynamic_cast<juce::FileDragAndDropTarget&>(face);
    takePhoto(editor, "Tintype-idle", 1000);
    auto on = mouse(face, 53, 420);
    face.mouseDown(on);
    audio(plugin, midi);
    test(plugin.engine.view.keys[48] == 1, "Mouse key plays C3");
    face.mouseDrag(mouse(face, 79, 365));
    audio(plugin, midi);
    test(plugin.engine.view.keys[49] == 1 && plugin.engine.view.keys[48] < 1, "Black keys take priority while dragging");
    face.mouseUp(on);
    audio(plugin, midi);
    test(plugin.engine.view.keys[49] < 1, "Key-up releases the drag");
    face.mouseDown(mouse(face, 220, 173));
    face.mouseUp(mouse(face, 220, 173));
    test(plugin.value(TK::position) < .01f, "Scrub the attack");
    plugin.setCurrentProgram(0);
    plugin.reset();
    face.status({}, 0);
    for (int note : {49, 56, 64, 68}) midi.addEvent(MidiMessage::noteOn(1, note, (juce::uint8)87), 12);
    audio(plugin, midi, 14000);
    drawSizes(editor, "Tintype");
    plugin.reset();
    juce::WavAudioFormat wavFormat;
    juce::AiffAudioFormat aiff;
    juce::FlacAudioFormat flac;
    for (auto* format : std::array<juce::AudioFormat*, 3>{&wavFormat, &aiff, &flac}) {
        juce::TemporaryFile sound(format->getFileExtensions()[0]);
        const auto path = sound.getFile();
        const bool ok = makeFile(*format, path);
        const auto exposed = tintype::readAudio(path);
        test(ok && exposed.plate.valid() && std::abs(exposed.plate.root - 347.2f) < 2,
             "Opposite phase " + format->getFormatName().toStdString() + " loads");
    }
    juce::MemoryBlock stored;
    tintype::Plate image;
    {
        juce::TemporaryFile source(".wav");
        const auto file = source.getFile();
        test(makeFile(wavFormat, file), "Created disposable test WAV");
        target.filesDropped({file.getFullPathName()}, 50, 90);
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        while (plugin.value(TK::usePrint) < .5f && std::chrono::steady_clock::now() < end) {
            editor.advance();
            std::this_thread::yield();
        }
        image = plugin.engine.album.read();
        test(plugin.value(TK::usePrint) > .5f && image.valid(), "Real editor file drop produced a playable plate");
        plugin.getStateInformation(stored);
        // The JUCE header contains a binary length, so decoding the entire
        // memory block as UTF-8 would stop at the first interior zero byte.
        const std::string_view bytes(static_cast<const char*>(stored.getData()), stored.getSize());
        test(bytes.size() < 5000 && bytes.find("print=\"") != std::string_view::npos &&
             bytes.find(file.getFileName().toStdString()) == std::string_view::npos &&
             bytes.find(file.getParentDirectory().getFullPathName().toStdString()) == std::string_view::npos,
             "Compact state contains the print without a source name or path");
    }
    tintype::Plugin copy;
    copy.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    test(copy.engine.album.read() == image && copy.value(TK::usePrint) > .5f, "Recalled complete print with original removed");
    plugin.prepareToPlay(sr, block);
    copy.prepareToPlay(sr, block);
    Buffer x(2, 8192), y(2, 8192);
    x.clear(); y.clear();
    midi.addEvent(MidiMessage::noteOn(1, 69, (juce::uint8)111), 45);
    MidiBuffer clone(midi);
    plugin.processBlock(x, midi);
    copy.processBlock(y, clone);
    bool same = x.getMagnitude(0, x.getNumSamples()) > .05f;
    for (int ch = 0; ch < 2; ++ch)
        same = same && std::equal(x.getReadPointer(ch), x.getReadPointer(ch) + x.getNumSamples(), y.getReadPointer(ch));
    test(same, "Recalled print sounds sample-identical without its file");
    takePhoto(editor, "Tintype-imported", 1000);
}

void afterwordCheck() {
    afterword::Plugin plugin;
    plugin.prepareToPlay(sr, block);
    MidiBuffer midi;
    std::unique_ptr<juce::AudioProcessorEditor> base(plugin.createEditor());
    auto& editor = dynamic_cast<dawn::ui::Editor&>(*base);
    auto& face = editor.getFace();
    takePhoto(editor, "Afterword-idle", 1000);
    auto pointer = mouse(face, 816, 213);
    face.mouseDown(pointer); face.mouseUp(pointer);
    test(plugin.value(AW::floorDb) > -30 && plugin.value(AW::floorDb) < -27, "Input meter sets threshold");
    plugin.setCurrentProgram(0);
    Buffer input(2, block);
    for (int j = 0; j < 1370; ++j) {
        for (int i = 0; i < block; ++i) {
            const float t = static_cast<float>(j * block + i) / sr;
            const float s = std::fmod(t, 2.03f) - .08f;
            const auto v = (s < .94f) ? pluck(s, 196.f) + .68f * pluck(s - .28f, 294.f)
                        + .59f * pluck(s - .5f, 329.64f) + .28f * pluck(s - .74f, 392.f) : 0.f;
            for (int ch = 0; ch < 2; ++ch) input.setSample(ch, i, v);
        }
        plugin.processBlock(input, midi);
        if (j % 12 == 0) editor.advance();
    }
    test(plugin.engine.view.replies == 2, "Two phrases, two replies through the live processor");
    drawSizes(editor, "Afterword");
    dynamic_cast<juce::Button*>(face.findChildWithID("cut"))->onClick();
    audio(plugin, midi, 4500);
    test(plugin.engine.view.state == AW::listening, "Panel Cut reaches the engine");
    plugin.reset();
    dynamic_cast<juce::Button*>(face.findChildWithID("testNote"))->onClick();
    Buffer silent(2, 2 * sr);
    silent.clear();
    plugin.processBlock(silent, midi);
    test(silent.getMagnitude(0, sr / 2) > .05f && silent.getMagnitude(sr, sr) > .005f && plugin.engine.view.replies == 1,
         "Test note works through the real reply path without a microphone");
}

void verifyMidi(const patter::Pattern& take, const patter::Grid& grid, const File& file) {
    const bool saved = patter::writeMidi(take, grid, file);
    juce::FileInputStream stream(file);
    juce::MidiFile midi;
    const bool opened = saved && midi.readFrom(stream) && midi.getNumTracks() == 1;
    test(opened, "Standard MIDI file reads back as one track");
    if (!opened) return;
    const auto* track = midi.getTrack(0);
    int notes = 0, off = 0;
    std::array<double, 128> starts;
    starts.fill(-1.);
    bool correct = true, tempo = false, meter = false, clocks = false;
    const auto duration = grid.quarters() * midi.getTimeFormat();
    for (auto* event : *track) {
        const auto& m = event->message;
        if (m.isTempoMetaEvent()) tempo = std::abs(60. / m.getTempoSecondsPerQuarterNote() - grid.bpm(take)) < .001;
        if (m.isTimeSignatureMetaEvent()) {
            int num = 0, den = 0;
            m.getTimeSignatureInfo(num, den);
            meter = num == grid.measure.numerator && den == grid.measure.denominator;
            clocks = m.getRawData()[5] == (grid.measure.group == 3 ? 36 : 24);
        }
        if (m.isNoteOff()) {
            ++off;
            auto& start = starts[static_cast<size_t>(m.getNoteNumber())];
            const auto length = m.getTimeStamp() - start;
            correct = correct && start >= 0 && length >= 1 && length <= midi.getTimeFormat() / 16 &&
                      m.getTimeStamp() <= duration && m.getChannel() == 10;
            start = -1.;
        }
        if (!m.isNoteOn()) continue;
        if (notes >= take.size) { correct = false; break; }
        const auto& hit = take.hits[static_cast<size_t>(notes)];
        auto& start = starts[static_cast<size_t>(m.getNoteNumber())];
        correct = correct && start < 0;
        start = m.getTimeStamp();
        // Even a hit just a microsecond before Finish must have one full
        // MIDI tick for the note before its note-off at the loop boundary.
        const auto expected = std::min(duration - 1., duration * grid.position(take, notes));
        correct = correct && std::abs(m.getTimeStamp() - expected) <= .51
                  && m.getChannel() == 10 && m.getVelocity() == hit.velocity &&
                  m.getNoteNumber() == patter::noteNumbers[static_cast<size_t>(hit.lane)];
        ++notes;
    }
    test(notes == take.size && notes == off && correct, "MIDI notes, lengths, channel, velocities, timing and no guide clicks");
    test(tempo && meter && clocks && std::abs(midi.getLastTimestamp() - duration) < .1, "Tempo, metre, beat grouping and loop end");
}

void pairedHits() {
    patter::Pattern p;
    p.duration = 2000000;
    p.size = 4;
    p.hits[0] = {0, 0, 78};
    p.hits[1] = {16200, 0, 119};
    p.hits[2] = {72000, 1, 23};
    p.hits[3] = {1999999, 2, 91};
    const auto loose = PT::grid(PT::presets[0].values, 0.);
    juce::TemporaryFile temp(".mid");
    verifyMidi(p, loose, temp.getFile());
    auto aligned = loose;
    aligned.tighten = 1.f;
    juce::MidiFile file;
    const bool saved = patter::writeMidi(p, aligned, temp.getFile());
    juce::FileInputStream stream(temp.getFile());
    const bool opened = saved && file.readFrom(stream) && file.getNumTracks() == 1;
    int notes = 0;
    bool accents = opened;
    if (opened) for (auto* e : *file.getTrack(0)) {
        const auto& m = e->message;
        if (!m.isNoteOn()) continue;
        if (notes == 0) accents = accents && m.getNoteNumber() == 36 && m.getVelocity() == 119;
        if (notes == 2) accents = accents && m.getNoteNumber() == 42 && m.getTimeStamp() == 15 * file.getTimeFormat() / 4;
        ++notes;
    }
    test(accents && notes == 3 && p.hits[0].velocity == 78, "Pull combines doubled hits without swallowing a final upbeat");
}

void patterCheck() {
    patter::Plugin plugin;
    plugin.prepareToPlay(sr, block);
    MidiBuffer midi;
    std::unique_ptr<juce::AudioProcessorEditor> base(plugin.createEditor());
    auto& editor = dynamic_cast<dawn::ui::Editor&>(*base);
    auto& face = editor.getFace();
    takePhoto(editor, "Patter-idle", 1000);
    auto press = [&](const char* id) { dynamic_cast<juce::Button*>(face.findChildWithID(id))->onClick(); };
    press("record");
    audio(plugin, midi);
    editor.advance();
    test(plugin.engine.view.state == PT::armed, "Panel Record arms at first hit");
    face.mouseDown(mouse(face, 100, 235));
    const std::array<int, 17> positions {0, 10940, 17583, 24200, 36020, 41700, 47890, 59270, 71660, 78115, 85305, 95343,
                                          108163, 120416, 125640, 131434, 138430};
    for (size_t i = 1; i < positions.size(); ++i) {
        const auto note = std::array<int, 5>{36, 42, 42, 38, 36}[i % 5];
        midi.addEvent(MidiMessage::noteOn(10, note, static_cast<juce::uint8>(47 + i * 31 % 78)), positions[i]);
    }
    audio(plugin, midi, 144000);
    press("record");
    audio(plugin, midi);
    auto take = plugin.engine.pattern();
    test(take.valid() && take.size == static_cast<int>(positions.size()) && take.duration == 3000000,
         "Panel tap + MIDI offsets captured without a count-in");
    plugin.set(PT::bars, 1, true);
    plugin.set(PT::guide, 1, true);
    for (int metre : {1, 2}) {
        plugin.set(PT::metre, static_cast<float>(metre), true);
        juce::TemporaryFile temp(".mid");
        const auto midiFile = out == File{} ? temp.getFile() : out.getChildFile(metre == 1 ? "with-three-beats.mid" : "with-two-beats.mid");
        verifyMidi(take, plugin.activeGrid(), midiFile);
    }
    editor.advance();
    press("preview");
    audio(plugin, midi, 87342);
    drawSizes(editor, "Patter");
    juce::MemoryBlock state;
    plugin.getStateInformation(state);
    patter::Plugin copy;
    copy.prepareToPlay(44100, 64);
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    audio(copy, midi);
    test(copy.engine.pattern().hits == take.hits && copy.engine.pattern().duration == take.duration &&
         copy.engine.view.state == PT::live, "Session reopens at 44.1 kHz, complete take and no autoplay");
    plugin.setCurrentProgram(3);
    audio(plugin, midi);
    test(plugin.value(PT::metre) == 2 && plugin.engine.pattern().hits == take.hits, "Sound changes leave metre and notes alone");
    // Drag one hit while looping, and undo it without changing the others.
    face.mouseDown(mouse(face, 241, 223));
    auto drop = mouse(face, 241, 223).withNewPosition(juce::Point<float>(289, 281));
    face.mouseDrag(drop);
    face.mouseUp(drop);
    audio(plugin, midi);
    editor.advance();
    const auto edited = plugin.engine.pattern();
    test(edited.hits[0].lane == 1 && edited.hits[0].us > 0 && edited.size == take.size,
         "Timeline drag changes time and drum while looping");
    press("undo"); audio(plugin, midi); editor.advance();
    test(plugin.engine.pattern().hits == take.hits, "Panel undo restores pre-drag timing");
    const auto start = mouse(face, 241, 223, true);
    const auto soft = start.withNewPosition(juce::Point<float>(275, 288));
    face.mouseDown(start);
    face.mouseDrag(soft);
    face.mouseUp(soft);
    audio(plugin, midi);
    auto expected = take;
    expected.hits[0].velocity -= 65;
    test(plugin.engine.pattern().hits == expected.hits, "Shift-drag adjusts velocity alone across lane boundaries");
    press("undo"); audio(plugin, midi); editor.advance();
    test(plugin.engine.pattern().hits == take.hits, "One undo restores the entire velocity gesture");
    press("clear"); audio(plugin, midi); editor.advance();
    test(plugin.engine.pattern().size == 0, "Clear via editor");
    press("undo"); audio(plugin, midi);
    test(plugin.engine.pattern().hits == take.hits, "Undo via editor");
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
    const bool instrument = types.getFirst()->isInstrument;
    test(plugin->getTotalNumInputChannels() == (instrument ? 0 : 2) && plugin->getTotalNumOutputChannels() == 2, name + " bus layout");
    for (int rate : {44100, 48000, 96000}) {
        plugin->prepareToPlay(rate, block);
        plugin->reset();
        Buffer buffer(2, block);
        MidiBuffer midi;
        bool sane = true, offset = true;
        float maximum = 0, wet = 0;
        for (int start = 0; start < rate * 2; start += block) {
            buffer.clear();
            if (start == 0 && instrument) midi.addEvent(MidiMessage::noteOn(1, 60, (juce::uint8)111), 53);
            if (instrument && start == block * 80) midi.addEvent(MidiMessage::noteOff(1, 60), 21);
            if (!instrument)
                for (int i = 0; i < block; ++i) {
                    const auto t = static_cast<float>(start + i) / rate;
                    float x = 0;
                    if (name == "Afterword" && t < .55f) x = .19f * std::sin(1577.f * t);
                    if (name == "Patter" && t < .012f) x = .31f * std::sin(890.f * t);
                    buffer.setSample(0, i, x); buffer.setSample(1, i, x);
                }
            plugin->processBlock(buffer, midi);
            if (start == 0 && instrument) offset = buffer.getMagnitude(0, 53) == 0;
            for (int i = 0; i < block; ++i) {
                for (int ch = 0; ch < 2; ++ch) {
                    const auto v = buffer.getSample(ch, i);
                    sane = sane && std::isfinite(v) && std::abs(v) <= 1.f;
                    maximum = std::max(maximum, std::abs(v));
                    if (start + i > (name == "Afterword" ? .75 : .025) * rate) wet = std::max(wet, std::abs(v));
                }
            }
        }
        test(sane && offset && maximum > .01f && wet > .002f, name + " renders a real signal through the binary at " + std::to_string(rate));
        plugin->releaseResources();
    }
    // Test the controls as they appear through the actual VST3 wrapper.
    juce::AudioProcessorParameter* output = nullptr;
    for (auto* p : plugin->getParameters())
        if (p->getName(80) == "Output") output = p;
    if (output == nullptr) { test(false, name + " output automation"); return; }
    plugin->prepareToPlay(sr, block);
    MidiBuffer empty;
    const auto original = output->getValue();
    output->setValueNotifyingHost(.25f);
    audio(*plugin, empty);
    const float saved = output->getValue();
    juce::MemoryBlock bytes;
    plugin->getStateInformation(bytes);
    output->setValueNotifyingHost(.89f);
    audio(*plugin, empty);
    const float changed = output->getValue();
    plugin->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    audio(*plugin, empty);
    test(bytes.getSize() > 0 && std::abs(saved - .25f) < .003f && changed > .85f &&
         std::abs(saved - output->getValue()) < .003f, name + " VST3 state restores automated output level");
    output->setValueNotifyingHost(original);
    audio(*plugin, empty);
    plugin->releaseResources();

    // Mono guitar/voice track, with either a mono or a stereo return. For
    // Patter, the input is silent so only a real incoming pad can make sound.
    for (int channels = 1; channels <= (instrument ? 1 : 2); ++channels) {
        const auto description = name + (channels == 1 ? " mono" : " mono to stereo");
        auto layout = plugin->getBusesLayout();
        if (!instrument) layout.inputBuses.getReference(0) = juce::AudioChannelSet::mono();
        layout.outputBuses.getReference(0) = juce::AudioChannelSet::canonicalChannelSet(channels);
        const bool ok = plugin->setBusesLayout(layout);
        test(ok, description + " VST3 bus negotiation");
        if (!ok) continue;
        plugin->prepareToPlay(sr, block);
        plugin->reset();
        Buffer buffer(channels, block);
        float heard = 0.f;
        bool finite = true;
        for (int start = 0; start < sr / 2; start += block) {
            buffer.clear();
            MidiBuffer midi;
            if (start == 0 && name != "Afterword")
                midi.addEvent(MidiMessage::noteOn(10, instrument ? 65 : 36, static_cast<juce::uint8>(102)), 11);
            if (name == "Afterword") {
                for (int i = 0; i < block && start + i < sr * .24; ++i)
                    buffer.setSample(0, i, .25f * std::sin(.045f * float(start + i)));
                if (start == 77 * block) midi.addEvent(MidiMessage::controllerEvent(1, 64, 127), 0);
            }
            plugin->processBlock(buffer, midi);
            for (int ch = 0; ch < channels; ++ch) {
                const auto level = buffer.getMagnitude(ch, 0, block);
                finite = finite && std::isfinite(level) && level < 1.f;
                // This window falls before the first possible automatic answer.
                if (name != "Afterword" || (start > sr * .25 && start < sr * .38))
                    heard = std::max(heard, level);
            }
        }
        test(finite && heard > .005f, description + (name == "Afterword" ? " pedal reply" : " real MIDI note"));
        plugin->releaseResources();
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    for (int i = 1; i < argc; ++i) {
        if (String(argv[i]) == "--out" && i + 1 < argc) {
            out = File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i]));
            if (out.createDirectory().failed()) return 2;
        } else if (String(argv[i]) == "--listen" && i + 1 < argc) {
            const auto folder = File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i]));
            if (folder.createDirectory().failed()) return 2;
            firstListen(folder);
        } else if (String(argv[i]) == "--vst3" && i + 1 < argc) {
            host(File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[++i])));
        } else return 2;
    }
    tintype::Plugin keys;
    afterword::Plugin echo;
    patter::Plugin rhythm;
    editorCheck(keys);
    editorCheck(echo);
    editorCheck(rhythm);
    tintypeCheck();
    afterwordCheck();
    patterCheck();
    pairedHits();
    return result();
}
