// The tests use a private profile and no DAW or network. Only an explicit
// --silent-device run opens a Core Audio output to use its hardware clock.
#include "Plugin.h"
#include "Tutor.h"
#include "Bridge.h"
#include "DeviceProbe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace whittle;
using juce::AudioProcessor;
using juce::File;
using juce::MidiMessage;
using juce::String;
using juce::Thread;
using juce::var;
namespace {
void require(bool ok, const String& why) {
    if (!ok) throw std::runtime_error(why.toStdString());
}
bool near(float a, float b, float tolerance = 0.00002f) {
    return std::abs(a-b) <= tolerance * std::max(1.0f, std::abs(b));
}
bool same(const Patch& a, const Patch& b) {
    for (size_t i = 0; i < paramCount; ++i)
        if (!near(a[i], b[i])) return false;
    return true;
}
void passed(const String& name) { std::cout << "PASS  " << name << std::endl; }

struct Automation : juce::AudioProcessorListener {
    int writes = 0, begins = 0, ends = 0;
    void audioProcessorParameterChanged(AudioProcessor*, int, float) override { ++writes; }
    void audioProcessorParameterChangeGestureBegin(AudioProcessor*, int) override { ++begins; }
    void audioProcessorParameterChangeGestureEnd(AudioProcessor*, int) override { ++ends; }
    void audioProcessorChanged(AudioProcessor*, const ChangeDetails&) override {}
    bool quiet() const { return writes == 0 && begins == 0 && ends == 0; }
};
struct Transport : juce::AudioPlayHead {
    bool recording = false;
    double tempo = 100.;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsRecording(recording);
        info.setBpm(tempo);
        return info;
    }
};
auto processor(AudioProcessor::WrapperType type) {
    AudioProcessor::setTypeOfNextNewPlugin(type);
    auto p = std::make_unique<Plugin>();
    AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_Undefined);
    return p;
}

struct Rig {
    std::unique_ptr<Plugin> owned;
    Plugin& p;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::AudioBuffer<float> audio {2,128};
    juce::MidiBuffer midi;
    Automation spy;
    Transport transport;

    explicit Rig(AudioProcessor::WrapperType type = AudioProcessor::wrapperType_VST3)
        : owned(processor(type)), p(*owned) {
        p.setPlayHead(&transport);
        p.setRateAndBufferSizeDetails(48000, 128);
        p.prepareToPlay(48000, 128);
        p.addListener(&spy);
    }
    ~Rig() {
        closePanel();
        p.removeListener(&spy);
        p.setPlayHead(nullptr);
        p.releaseResources();
    }
    void panel() {
        editor.reset(p.createEditorAndMakeActive());
        require(editor != nullptr, "Missing editor");
    }
    void closePanel() {
        if (editor) p.editorBeingDeleted(editor.get());
        editor.reset();
    }
    juce::MemoryBlock state() {
        juce::MemoryBlock bytes;
        p.getStateInformation(bytes);
        return bytes;
    }
    void restore(const juce::MemoryBlock& bytes) {
        p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    }
    void strike(int note = 60, int offset = 0, int velocity = 94) {
        midi.addEvent(MidiMessage::noteOn(1, note, static_cast<juce::uint8>(velocity)), offset);
    }
    void lift(int note = 60) { midi.addEvent(MidiMessage::noteOff(1, note), 0); }
    void cc(int key, int value) { midi.addEvent(MidiMessage::controllerEvent(1, key, value), 0); }
    float play(int count = 1) {
        float peak = 0;
        for (int i = 0; i < count; ++i) {
            audio.clear();
            p.processBlock(audio, midi);
            require(midi.isEmpty(), "Unexpected MIDI output");
            const float m = audio.getMagnitude(0, audio.getNumSamples());
            require(std::isfinite(m) && m <= 1.00001f, "Non-finite or out-of-range audio");
            peak = std::max(peak, m);
        }
        return peak;
    }
    void cycle(int blocks = 1) { play(blocks); p.service(); }
    void settle() {
        p.panic();
        cycle(8);
        p.reset();
        cycle(8);
    }
};

void hostAndPresets(const File& root) {
    Rig r;
    auto& p = r.p;
    require(!p.learning() && p.stage() == 8 && !p.isStandalone(), "DAW must open in Play, Studio");
    Engine reference;
    reference.prepare(48000);
    require(p.getParameters().size() == 88 && p.getLatencySamples() == reference.latencySamples(), "Host contract");
    constexpr int counts[] = {2,8,13,21,31,37,55,87};
    for (int s = 1; s <= 8; ++s) {
        int n = 0;
        p.setStage(s);
        for (size_t i = 0; i < paramCount; ++i) n += i != output && isOpen(i, s);
        require(counts[s-1] == n && same(p.yours(), defaults()), "Incorrect curtain at " + String(s));
    }
    for (size_t i = 0; i < paramCount; ++i) {
        auto* ctl = dynamic_cast<juce::AudioProcessorParameterWithID*>(p.getParameters()[static_cast<int>(i)]);
        require(ctl && ctl->paramID == specs[i].id && ctl->getVersionHint() >= 1, "Host order/ID " + String(static_cast<int>(i)));
        require(near(ctl->getValue(), ctl->getDefaultValue()), "Wrong host default");
        require(ctl->getName(80).isNotEmpty(), "Unnamed parameter");
    }
    p.edit(cutoff, 1760);
    p.edit(unison, 3);
    p.edit(resonance, 0.99f);
    p.edit(level2, 0.64f);
    const auto full = p.yours();
    p.setStage(2);
    p.edit(level2, 0.1f);
    require(near(p.yours()[level2],0) && near(p.yours()[resonance],.9f) && near(p.value(level2),full[level2]),
            "Hidden controls must be parked and the stop respected");
    const auto parked = r.state();
    const auto file = root.getChildFile("Sound and stage.whittlepreset");
    require(p.savePreset(file).wasOk() && file.existsAsFile(), "Save preset");
    Rig second(AudioProcessor::wrapperType_AudioUnit);
    second.restore(parked);
    require(second.p.stage() == 2 && same(second.p.yours(), p.yours()), "Song must store its curtain");
    second.p.setStage(8);
    require(same(second.p.yours(),full), "Song must retain parked values");
    require(second.p.openPreset(file).wasOk() && same(second.p.yours(),p.yours()), "Preset must sound as saved");
    const auto safe = second.state();
    const auto broken = root.getChildFile("Broken.whittlepreset");
    require(broken.replaceWithText("<Whittle version=\"1\"><Control id=\"cutoff\" value=\"nan\"/></Whittle>"), "Test data");
    require(second.p.openPreset(broken).failed(), "Malformed preset accepted");
    const auto control = String("<Control id=\"cutoff\" value=\"1000\"/>");
    for (const auto* header : {"version=\"1.5\"", "version=\"1\" stage=\"2.5\"", "version=\"1\" stage=\"8x\"",
                               "version=\"1\" stage=\"4294967298\"", "version=\"1\" stage=\"0\""}) {
        require(broken.replaceWithText(String("<Whittle ")+header+">"+control+"</Whittle>"), "Test header");
        require(second.p.openPreset(broken).failed() && second.state()==safe, "Damaged preset header accepted");
    }
    const auto badPreset=[&](const String& body) {
        require(broken.replaceWithText("<Whittle version=\"1\">"+body+"</Whittle>"), "Test preset");
        require(second.p.openPreset(broken).failed() && second.state()==safe, "Invalid preset changed the song");
    };
    badPreset(control+control);
    badPreset("<Control id=\"wave1\" value=\"1.5\"/>");
    badPreset("<Control id=\"cutoff\" value=\"5050Hz\"/>");
    badPreset("<Control id=\"cutoff\" value=\"50000\"/>");
    badPreset("<Control id=\"unknown\" value=\"1\"/>");
    second.p.setStateInformation(nullptr, 0);
    second.p.setStateInformation("bad", 3);
    require(second.state() == safe, "Damaged state changed good sound");
    require(broken.replaceWithText("<Whittle version=\"2\">"+control+"<Control id=\"later\" value=\"1\"/></Whittle>") &&
            second.p.openPreset(broken).wasOk() && second.p.stage()==8 && near(second.p.value(cutoff),snap(cutoff,1000.f))
            && near(second.p.value(unison),specs[unison].initial),"Preset migration failed");
    p.setStage(8);
    require(same(p.yours(),full) && r.spy.writes > 0 && r.spy.ends == r.spy.begins, "Unbalanced Play gestures");
    for (size_t i = 0; i < sounds().size(); ++i) {
        p.loadSound(static_cast<int>(i));
        require(same(p.yours(),sounds()[i].patch), "Factory recall " + String(static_cast<int>(i+1)));
        auto bytes = r.state();
        second.restore(bytes);
        require(same(second.p.yours(), p.yours()), "Factory cross-format recall");
        r.settle();
        r.strike();
        require(r.play(260) > 0.0001f, "Silent factory sound " + String(static_cast<int>(i+1)));
        r.lift();
        r.play(4);
    }
    passed(String(static_cast<int>(sounds().size())) + " playing sounds, 88 host IDs, all curtains, portable presets and song recall");
}

void isolation() {
    Rig r;
    auto& p = r.p;
    p.edit(fine2, -13.f);
    p.edit(level2, .4f);
    p.edit(cutoff, 2431.f);
    const auto song = r.state();
    r.spy.writes = r.spy.begins = r.spy.ends = 0;
    for (size_t i = 0; i < lessons().size(); ++i) {
        const auto& item = lessons()[i];
        const auto tag = "lesson " + String(static_cast<int>(i + 1));
        p.openLesson(static_cast<int>(i));
        r.settle();
        require(p.stage() == item.stage && same(p.yours(), item.start) && same(p.target(), item.target), "Wrong " + tag);
        require(!p.revealed() && !p.peeking() && !p.listening() && p.afterword().isEmpty(), "Revealed " + tag);
        View v;
        require(!p.look(Side::target, v), "Target trace before Peek");
        r.strike();
        const auto a = r.play(36);
        p.setListening(true);
        const auto b = r.play(46);
        require(a > 0 && b > 0 && p.voices() >= 1, "Missing held note in " + tag);
        require(p.blind() && !p.result() && !p.look(Side::yours, v) && !p.look(Side::target,v)
                && near(p.meter(0),0) && near(p.meter(1),0) && !p.shownTarget(cutoff), "Leak in " + tag);
        p.setPeeking(true);
        require(!p.blind() && p.look(Side::target,v) && !p.shownTarget(cutoff), "Peek should show trace only");
        p.setPeeking(false);
        r.lift();
        p.edit(cutoff, 1000.f);
        require(!p.listening(), "Editing should return to YOURS");
        p.edit(output,-6);
        p.edit(output,0);
        p.startAgain();
        require(same(p.yours(),item.start), "Start again failed in " + tag);
        require(r.spy.quiet() && r.state()==song, "Exercise edited or automated the song in " + tag);
        const auto at = p.stage();
        p.setStage(8);
        p.setStage(at);
        require(same(p.yours(), item.start) && same(p.target(), item.target), "Unshutter changed a lesson");
    }
    p.openLesson(0);
    p.reveal();
    require(p.revealed() && p.wasRevealed(0) && p.shownTarget(cutoff) && p.afterword().isNotEmpty(), "Reveal");
    p.setLearning(false);
    require(r.state() == song && r.spy.quiet(), "Leaving Learn changed song state");
    p.openLesson(4);
    p.edit(cutoff,375);
    const auto made = p.yours();
    p.keepYours();
    require(!p.learning() && same(p.yours(),made) && p.canGoBack(), "Keep Yours");
    p.goBack();
    require(r.state()==song, "Undo Keep Yours lost the song");
    p.openLesson(1);
    p.setListening(true);
    p.setNonRealtime(true);
    r.cycle();
    require(!p.learning() && !p.listening() && r.state()==song, "Bounce must use the song");
    p.setNonRealtime(false);
    p.openLesson(1);
    r.transport.recording = true;
    r.cycle();
    require(!p.learning() && r.state()==song, "Recording must use the song");
    passed("40 targets, held-note A/B, blind meters and traces, host automation, Keep Yours, undo, recording and bounce");
}

void playability() {
    Rig r;
    auto& p = r.p;
    r.strike(64,99);
    r.play();
    require(near(r.audio.getMagnitude(0, 0, 99), 0.f) && r.audio.getMagnitude(0, 99, 29)>0.f, "Late note-on moved");
    r.cc(64,127);
    r.play();
    r.lift(64);
    require(r.play(98)>0.f && !p.keyDown(64) && p.voices()>0, "Pedal did not take over");
    r.cc(64,0);
    r.play(260);
    require(p.voices()==0, "Pedal left stuck notes");
    r.strike(60);
    r.play(10);
    p.processBlockBypassed(r.audio,r.midi);
    require(near(r.audio.getMagnitude(0,128),0.f) && near(r.play(25),0.f), "Bypass left sounding notes");
    p.openLesson(0);
    r.settle();
    p.edit(cutoff, 1400);
    const auto unmoved = p.value(cutoff);
    p.midiLearn(cutoff);
    r.cc(74,5); r.cycle();
    require(!p.midiSource(cutoff).isEmpty(), "MIDI learn");
    r.cc(74,7); r.cycle();
    require(near(p.value(cutoff),unmoved), "MIDI pickup jumped");
    r.cc(74,119); r.cycle();
    require(p.value(cutoff)>unmoved, "MIDI pickup never arrived");
    p.midiLearn(paddleControl);
    r.strike(36); r.cycle();
    r.lift(36); r.cycle();
    require(!p.listening() && !p.midiSource(paddleControl).isEmpty(), "Pad capture toggled target");
    r.strike(); r.cycle();
    r.strike(36); r.cycle();
    require(p.listening() && p.keyDown(60) && !p.keyDown(36) && p.voices()==1, "Pad must switch without triggering a note");
    r.lift(36); r.cycle();
    r.strike(36); r.cycle();
    require(!p.listening(), "Pad second strike failed");
    p.midiForget(paddleControl);
    p.midiForget(cutoff);
    r.settle();
    p.openLesson(0);
    r.settle();
    r.strike(69);
    p.edit(wave1, saw);
    p.edit(cutoff, 20000.f);
    r.play(80);
    View v;
    require(p.look(Side::yours, v) && v.live && near(v.frequency,440,.01f), "Live analyser tuning");
    auto energy = [&v](float hz) {
        float peak = -100.f;
        for (int i = 0; i < View::bars; ++i)
            if (std::abs(View::barFrequency(i)-hz) < hz * .055f)
                peak = std::max(peak,v.before[static_cast<size_t>(i)]);
        return peak;
    };
    const float saw2 = energy(880.f);
    p.edit(wave1,pulse);
    r.play(70);
    require(p.look(Side::yours,v) && energy(440.f)>-50.f && energy(880.f) < saw2-22 && energy(1320.f)>-50.f,
            "Spectrum does not show even harmonics falling away");
    p.edit(cutoff, 240);
    r.play(70);
    require(p.look(Side::yours,v) && near(v.cutoff,240,.02f), "Live filter position");
    bool showsLoss = false;
    for (size_t i = 0; i < v.before.size(); ++i)
        if (v.before[i]>-54 && v.after[i]<v.before[i]-18) showsLoss = true;
    require(showsLoss, "Missing before/after spectrum");
    passed("MIDI offsets, pedal, bypass, soft pickup, pad, live spectrum and real filter trace");
}

void sameNote() {
    Rig heard, control;
    auto sound = defaults();
    sound[ampA] = 90; sound[ampR] = 560; sound[mode] = legato; sound[glide] = 160;
    sound[delayTime] = 122; sound[delayMix] = .45f; sound[delayFeedback] = .47f;
    sound[chorusMix] = .3f; sound[noiseLevel] = .07f;
    for (auto* r : {&heard, &control}) {
        auto& p = r->p;
        p.openLesson(firstLesson(7));
        r->settle();
        for (size_t i = 0; i < paramCount; ++i) if (isOpen(i,7)) p.edit(i,sound[i]);
        p.replaceTarget(p.yours());
        require(p.tutored() && same(p.yours(),p.target()), "Paired test setup");
        r->settle();
    }
    for (int i = 0; i < 720; ++i) {
        if (i%13 == 4) heard.p.setListening(!heard.p.listening());
        for (auto* r : {&heard,&control}) {
            if (i==0) r->strike();
            if (i==61) r->strike(67,74);
            if (i==100) r->lift(60);
            if (i==171) r->lift(67);
            r->play();
        }
        for (int ch = 0; ch < 2; ++ch) for (int s = 0; s < 128; ++s)
            require(near(heard.audio.getSample(ch,s),control.audio.getSample(ch,s), 1.e-7f),
                    "Switch altered an identical held note");
    }
    passed("Identical TARGET and YOURS null through attack, legato glide, release and echo");
}

void printSong() {
    for (bool offline : {false,true}) {
        Rig reference, audition;
        auto& p = audition.p;
        p.openLesson(10);
        audition.settle();
        p.setListening(true);
        audition.strike(52);
        audition.cc(64,127);
        audition.cc(1,111);
        audition.cycle(150);
        require(p.blind() && p.voices()>0,"Audition setup");
        for (auto* r : {&reference,&audition}) {
            if (offline) r->p.setNonRealtime(true);
            else r->transport.recording = true;
            r->strike(67, 87);
        }
        float delta=0.f;
        // Let the message thread service the exit immediately after the first
        // audio block. It must not reset the just-recorded song note again.
        for (int i=0; i<80; ++i) {
            if (i==66) { reference.lift(67); audition.lift(67); }
            reference.cycle();
            audition.cycle();
            for (int ch=0; ch<2; ++ch) for (int s=0; s<128; ++s)
                delta=std::max(delta,std::abs(reference.audio.getSample(ch,s)-audition.audio.getSample(ch,s)));
        }
        require(delta<1.e-7f && !p.learning() && !p.listening(),
                String(offline ? "Bounce" : "Recording") + " differs from a fresh song render by " + String(delta,8));
    }
    passed("Held TARGET to host recording and offline bounce prints the song from sample zero");
}

void immediateRecall() {
    // Both legal orders occur in hosts. Prepare followed by late state must
    // have the same attack as loading the state before preparing the stream.
    for (bool offline : {false,true}) {
        Rig early, late;
        early.p.loadSound(16);
        early.p.edit(output,-1.7f);
        const auto song = early.state();
        early.p.setNonRealtime(offline);
        late.p.setNonRealtime(offline);
        early.p.releaseResources();
        early.p.prepareToPlay(48000,128);
        late.restore(song);
        early.strike(48,0,96);
        late.strike(48,0,96);
        float delta=0.f, peak=0.f;
        for (int i=0;i<220;++i) {
            peak=std::max(peak,early.play());
            late.play();
            for (int ch=0;ch<2;++ch) for (int s=0;s<128;++s)
                delta=std::max(delta,std::abs(early.audio.getSample(ch,s)-late.audio.getSample(ch,s)));
        }
        require(peak>.001f && delta<1.e-7f, "State recall changes the first note by " + String(delta,8));
    }
    passed("No pre-roll required after loading a song, in real time and offline");
}

void blockSizes() {
    // Send the same performance with zero-length callbacks and hostile block
    // boundaries. The reference is sample-at-a-time, as in the offline CLI.
    constexpr int frames = 38000;
    struct Event { int at, status, a, b; };
    constexpr Event events[] {
        {1,0x90,48,93}, {64,0x90,64,69}, {1069,0xb0,1,71}, {2385,0xe0,0,85},
        {3777,0xb0,64,127}, {4321,0x80,48,0}, {7155,0x80,64,0}, {8155,0xb0,64,0},
        {8511,0xe0,0,64}, {18232,0x90,61,106}, {19112,0x80,61,0}
    };
    constexpr int sizes[] {0, 1, 7, 63, 259, 31, 160, 1024, 17, 2001, 257, 99};
    Rig r;
    auto& p = r.p;
    p.loadSound(20);
    auto playing = p.yours();
    p.setNonRealtime(true);
    for (double rate : {44100.,48000.,96000.}) {
        Engine reference;
        reference.prepare(rate);
        reference.reset(1);
        r.transport.tempo = 100.;
        reference.update(playing,r.transport.tempo);
        p.releaseResources();
        p.setRateAndBufferSizeDetails(rate,2048);
        p.prepareToPlay(rate,2048);
        require(p.getLatencySamples()==reference.latencySamples(),"Host latency after a rate change");
        size_t next = 0, index = 0;
        int at = 0;
        double delta = 0, peak = 0;
        while (at < frames) {
            const int count = std::min(frames-at, sizes[index++ % std::size(sizes)]);
            juce::AudioBuffer<float> data(2,count);
            data.clear();
            auto first = next;
            while (next < std::size(events) && events[next].at < at + count) {
                const auto e = events[next++];
                r.midi.addEvent(MidiMessage(e.status,e.a,e.b),e.at-at);
            }
            p.processBlock(data,r.midi);
            for (int i=0; i<count; ++i) {
                while (first<next && events[first].at==at+i) {
                    const auto e = events[first++];
                    reference.event({e.status,e.a,e.b});
                }
                const auto x=reference.process();
                delta=std::max(delta,static_cast<double>(std::max(std::abs(x.l-data.getSample(0,i)),
                                                                std::abs(x.r-data.getSample(1,i)))));
                peak=std::max(peak,static_cast<double>(x.peak()));
            }
            at+=count;
        }
        require(delta<1.e-6 && peak>.001, "Block boundaries changed audio at " + String(rate) + ", error " + String(delta,8));
        require(near(p.tempo(),100.f),"Missing transport tempo");
        r.transport.tempo = 72.;
        r.play();
        require(near(p.tempo(),72.f),"Stale tempo on panel");
    }
    passed("Irregular and empty blocks agree with the offline engine at 44.1/48/96 kHz, latency and display tempo follow host");
}

void checks() {
    Rig r;
    auto& p = r.p;
    p.openLesson(2);
    r.settle();
    p.setListening(true);
    p.check();
    require(!p.listening(),"Check left the feedback hidden on TARGET");
    p.edit(cutoff, p.yours()[cutoff] > 1800 ? 500.f : 3700.f);
    r.cycle();
    require(!p.result() && !p.solved(2), "Stale score survived an edit");
    for (size_t i = 0; i < paramCount; ++i)
        if (isOpen(i,p.stage())) p.edit(i,p.target()[i]);
    p.check();
    for (int i = 0; i < 2000 && p.checking(); ++i) { r.cycle(); Thread::sleep(5); }
    require(p.result() && p.result()->valid && p.result()->match && p.recipeMatch() &&
            p.solved(2) && p.afterword().isNotEmpty(), "Worker score / progress");
    p.setListening(true);
    require(!p.result() && p.afterword().isEmpty(), "Score leak");
    p.setListening(false);
    p.openLesson(3);
    p.reveal();
    for (size_t i = 0; i < paramCount; ++i)
        if (isOpen(i,p.stage())) p.edit(i,p.target()[i]);
    p.check();
    for (int i = 0; i < 2000 && p.checking(); ++i) { r.cycle(); Thread::sleep(5); }
    require(p.result() && p.result()->match && !p.solved(3) && p.wasRevealed(3), "Reveal is practice");
    passed("Worker score, cancellation, blind results, solved and revealed progress");
}

void tutorTest(const File& cli, const File& root) {
    Rig r;
    auto& p = r.p;
    const auto song = r.state();
    p.openLesson(0);
    r.settle();
    Tutor tutor;
    require(!tutor.isEnabled() && tutor.setEnabled(true), "Pairing is opt-in");
    const auto id = tutor.status().fromLastOccurrenceOf(" ",false,false);
    bridge::Mailbox access;
    require(access.connect(id,false),"Pairing not visible");
    auto pump = [&](int steps) {
        for (int i = 0; i < steps; ++i) { r.cycle(); tutor.tick(p); Thread::sleep(5); }
    };
    auto waitFor = [&](const auto& test, int steps = 400) {
        for (int i = 0; i < steps; ++i) {
            pump(1);
            if (test()) return true;
        }
        return false;
    };
    require(waitFor([&] { return access.state().has_value(); }), "No published snapshot");
    auto command = [&](juce::StringArray args, bool good = true) {
        juce::ChildProcess child;
        args.insert(0,cli.getFullPathName());
        require(child.start(args), "Couldn't launch CLI");
        require(waitFor([&] { return !child.isRunning(); }, 3000), "CLI timeout");
        auto text = child.readAllProcessOutput();
        // The JUCE debug runtime announces its version on stderr before main.
        if (text.startsWith("JUCE v")) text = text.fromFirstOccurrenceOf("\n",false,false);
        auto reply = juce::JSON::parse(text);
        require(reply.isObject() && good == (child.getExitCode() == 0) && good != reply.hasProperty("error"),
                "Unexpected CLI result " + args[1] + " " + reply["error"].toString());
        require(!reply.hasProperty("b") && !reply.hasProperty("key") && !reply.hasProperty("target"), "Spoiler on CLI");
        return reply;
    };
    auto stat = command({"status","--session",id});
    require(static_cast<int>(stat["stage"])==1 && stat["yours"].isObject() && stat["yours"].getDynamicObject()->getProperties().size()==2,
            "CLI status exposed covered knobs");
    const auto a = p.yours(), b = p.target();
    command({"mystery","--stage","2","--session",id},false);
    command({"mystery","--stage","1","--focus","drive","--session",id},false);
    command({"mystery","--session",id,"--revision","321"},false);
    require(!p.tutored() && same(p.target(),b),"Rejected request changed B");
    const auto answer = command({"mystery","--session",id,"--stage","1","--revision",stat["revision"].toString()});
    require(answer["result"]=="loaded" && p.tutored() && same(a,p.yours()) && !same(b,p.target())
            && !p.listening() && p.afterword().isEmpty() && !p.shownTarget(cutoff) && r.state()==song, "Mystery wrote the wrong slot");
    const auto assessment = command({"check","--session",id,"--metrics"});
    require(assessment["valid"] && assessment["cue"].toString().isNotEmpty()
            && assessment["diagnostics"].hasProperty("sound") && assessment["diagnostics"].hasProperty("parameters"), "Missing audio or recipe score");
    auto mine = command({"yours","--session",id});
    require(mine["format"]=="whittle.patch.v1" && mine.hasProperty("values"), "Missing portable patch");
    const auto json = root.getChildFile("My sound.json");
    require(json.replaceWithText(juce::JSON::toString(mine)), "Make JSON");
    const auto path = json.getFullPathName();
    const auto preset = root.getChildFile("CLI and plug-in.whittlepreset");
    require(p.savePreset(preset).wasOk(),"Cannot save the stage-one preset");
    const auto saved = preset.getFullPathName();
    require(static_cast<bool>(command({"compare","--a",path,"--b",saved})["match"]),
            "The preset doesn't match the exported attempt");
    const auto wave = root.getChildFile("Probe.wav");
    command({"render","--patch",path,"--out",wave.getFullPathName()});
    require(wave.getSize()>48000, "Missing render");
    command({"render","--patch",path,"--out",wave.getFullPathName()},false);
    require(static_cast<bool>(command({"compare","--a",path,"--b",path})["match"]),"Portable sound self-check");

    // Exercise both the authenticated envelope and the idle gate. Queue a
    // valid request while playing and invalidate it with an edit before idle.
    const auto s = access.state();
    require(s.has_value(), "Lost pairing");
    const auto oldB = p.target();
    auto request = bridge::Request {b,id,s->key,bridge::randomHex(8),1,s->revision,bridge::now()};
    auto wrong = request;
    wrong.key = bridge::randomHex(16);
    require(access.send(bridge::Item::request,bridge::encode(wrong)), "Bad request test setup");
    require(waitFor([&] { return !access.hasRequest(); }) && same(p.target(),oldB),"Foreign request loaded");
    request.timestamp = bridge::now()-bridge::requestMs-500;
    require(access.send(bridge::Item::request,bridge::encode(request)), "Old request test setup");
    require(waitFor([&] {
        auto x = access.state();
        return x && x->reply==request.nonce && x->result=="expired";
    }) && same(p.target(),oldB), "Expired request loaded");
    r.strike(); pump(4);
    request.timestamp = bridge::now();
    request.nonce = bridge::randomHex(8);
    require(!p.canLoadTarget() && access.send(bridge::Item::request,bridge::encode(request)), "Idle gate setup");
    pump(42);
    require(access.hasRequest() && same(p.target(),oldB) && !access.send(bridge::Item::request,bridge::encode(request)),
            "A held note changed or pending request was overwritten");
    p.edit(cutoff,p.value(cutoff)>600 ? 444.f : 1024.f);
    require(waitFor([&] {
        auto x = access.state();
        return x && x->reply==request.nonce && x->result=="stale";
    }) && same(p.target(),oldB),"Stale request loaded");
    r.lift(); r.settle();
    request.timestamp = bridge::now();
    request.nonce = bridge::randomHex(8);
    request.revision = access.state()->revision;
    p.setListening(true);
    pump(4);
    require(!p.canLoadTarget() && access.send(bridge::Item::request,bridge::encode(request)), "TARGET gate");
    pump(40);
    require(access.hasRequest() && same(p.target(),oldB),"Target overwritten while listening");
    p.setListening(false);
    require(waitFor([&] { return same(p.target(),b); }),"Pending target never arrived after idle");
    Tutor second;
    Rig other;
    other.p.openLesson(8);
    other.settle();
    require(second.setEnabled(true), "Second pairing");
    second.tick(other.p);
    pump(55);
    command({"status"},false);
    const auto sibling = second.status().fromLastOccurrenceOf(" ",false,false);
    require(static_cast<int>(command({"status","--session",sibling})["stage"])==2,"Pairings crossed");
    second.setEnabled(false);
    p.setLearning(false);
    tutor.tick(p);
    require(!tutor.isEnabled() && !access.state() && r.state()==song && r.spy.quiet(), "Tutor persisted or wrote to the song");
    command({"status","--session",id},false);
    passed("Real CLI, render, private mystery, two pairings, pending notes, stale/expired requests and disconnection");
}

void pumpUI(Rig& r) {
    // No OS event loop runs in this harness. Invoke the editor's actual 30 Hz
    // callback explicitly so the rendered frame corresponds to this block.
    r.p.service();
    auto* timer = dynamic_cast<juce::Timer*>(r.editor.get());
    require(timer != nullptr,"No editor update callback");
    timer->timerCallback();
}
String accessible(juce::Component& c, bool inHost) {
    if (inHost) require(!c.getWantsKeyboardFocus(),"Host keyboard captured by " + c.getComponentID() + " " + c.getTitle());
    String text = c.getComponentID() + "|" + c.getTitle() + "|" + c.getDescription() + "\n";
    for (auto* child : c.getChildren()) if (child->isVisible()) text += accessible(*child, inHost);
    return text;
}
juce::Component* visibleID(juce::Component& c, const String& id) {
    if (c.getComponentID()==id) return &c;
    for (auto* child : c.getChildren()) if (child->isVisible())
        if (auto* match = visibleID(*child,id)) return match;
    return nullptr;
}
void press(Rig& r, const String& id) {
    auto* button = dynamic_cast<juce::Button*>(visibleID(*r.editor,id));
    require(button && button->isEnabled() && button->onClick, "Unusable button " + id);
    button->onClick();
    pumpUI(r);
}

// Hit-test from the editor, including the scale transform. A callback can be
// correct even if a neighbouring component sits on top of its button.
void clickButton(Rig& r, const String& id) {
    auto& e = *r.editor;
    auto* button = dynamic_cast<juce::Button*>(visibleID(e,id));
    require(button && button->isEnabled(), "Missing or disabled " + id);
    auto bounds = e.getLocalArea(button,button->getLocalBounds());
    require(e.getLocalBounds().contains(bounds), "Clipped " + id);
    bounds.reduce(5,5);
    require(!bounds.isEmpty(), "No usable hit area on " + id);
    for (auto point : {bounds.getCentre(),bounds.getTopLeft(),bounds.getBottomRight()}) {
        auto* hit = e.getComponentAt(point);
        require(hit == button, id + " obscured by " + (hit ? hit->getComponentID() : "nothing"));
    }
    const auto pos = button->getLocalPoint(&e,bounds.getCentre()).toFloat();
    const auto now = juce::Time::getCurrentTime();
    juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(),pos,
                           juce::ModifierKeys::leftButtonModifier,1.f,0.f,0.f,0.f,0.f,
                           button,button,now,pos,now,1,false);
    auto* target = static_cast<juce::Component*>(button);
    target->mouseEnter(event);
    target->mouseDown(event);
    target->mouseUp(event);
    target->mouseExit(event);
    pumpUI(r);
}
void navigation() {
    for (auto wrapper : {AudioProcessor::wrapperType_VST3,AudioProcessor::wrapperType_AudioUnit,
                         AudioProcessor::wrapperType_Standalone}) {
        Rig r(wrapper);
        r.panel();
        r.editor->setVisible(true);
        auto& p = r.p;
        p.setLearning(false);
        p.loadSound(0);
        pumpUI(r);
        const auto count = static_cast<int>(sounds().size());
        for (const int width : {930,1240,2480}) {
            r.editor->setSize(width,juce::roundToInt(width*800.0/1240));
            r.editor->resized();
            pumpUI(r);
            for (const int delta : {1,-1}) {
                for (int i=1;i<=count;++i) {
                    clickButton(r,delta>0 ? "next" : "previous");
                    const auto expect = (i*delta+count)%count;
                    require(p.soundIndex()==expect && p.soundName()==String::fromUTF8(sounds()[static_cast<size_t>(expect)].name),
                            "Patch navigation failed at " + String(expect));
                    const auto* menu=visibleID(*r.editor,"sound");
                    require(menu && menu->getTitle()=="Sound, "+p.soundName(),"Current sound missing from accessibility title");
                }
            }
            p.openLesson(0);
            pumpUI(r);
            r.spy.writes = r.spy.begins = r.spy.ends = 0;
            const auto saved = r.state();
            const auto total = static_cast<int>(lessons().size());
            for (const int delta : {1,-1}) {
                for (int i=1;i<=total;++i) {
                    clickButton(r,delta>0 ? "next" : "previous");
                    const auto expect = (i*delta+total)%total;
                    require(p.lessonIndex()==expect && p.stage()==lessons()[static_cast<size_t>(expect)].stage,
                            "Lesson navigation failed at " + String(expect));
                    const auto* menu=visibleID(*r.editor,"lessonMenu");
                    require(menu && menu->getTitle()=="Exercise, "+p.lessonTitle(),"Current lesson missing from accessibility title");
                }
            }
            require(r.spy.quiet() && saved==r.state(),"Browsing exercises changed Play");
            p.setLearning(false);
            pumpUI(r);
        }
    }
    passed("Both arrows hit and cycle every sound and exercise at three sizes in AU, VST3 and app");
}
juce::Image imageOf(Rig& r, int width, int height, float scale = 1.f) {
    auto& e = *r.editor;
    e.setSize(width,height);
    e.resized();
    pumpUI(r);
    const auto image = e.createComponentSnapshot(e.getLocalBounds(),true,scale);
    require(image.isValid() && image.getWidth() == juce::roundToInt(static_cast<float>(width)*scale)
            && image.getHeight()==juce::roundToInt(static_cast<float>(height)*scale),"Editor snapshot dimensions");
    return image;
}
void png(const File& dir, const String& name, const juce::Image& image) {
    const auto file = dir.getChildFile(name + ".png");
    juce::FileOutputStream stream(file);
    require(stream.openedOk() && stream.setPosition(0) && stream.truncate().wasOk() && juce::PNGImageFormat().writeImageToStream(image,stream),
            "Cannot save " + file.getFullPathName());
}

// The temporary profile deliberately leaves a gap. Exercise three is
// selected with only the first exercise solved.
void lessonJourney(const File& folder) {
    Rig r;
    auto& p = r.p;
    p.clearProgress();
    r.panel();
    r.editor->setVisible(true);
    auto& editor = *r.editor;
    const auto song = r.state();
    const auto capture = [&](const String& name) {
        if (folder != File{}) png(folder,name,imageOf(r,1240,800));
    };
    const auto title = [&](const String& id, const String& words) {
        const auto* c = visibleID(editor,id);
        require(c && c->getTitle().containsIgnoreCase(words), "Missing " + words + " on " + id);
    };
    const auto check = [&](bool correct) {
        if (correct) {
            const auto goal = p.target();
            for (size_t i = 0; i < paramCount; ++i)
                if (i != output && isOpen(i,p.stage())) p.edit(i,goal[i]);
            pumpUI(r);
        }
        clickButton(r,"check");
        for (int i = 0; i < 2000 && p.checking(); ++i) { r.cycle(); Thread::sleep(5); }
        pumpUI(r);
        require(p.result() && p.result()->valid && p.result()->match == correct, "Wrong exercise feedback");
    };
    clickButton(r,"learn");
    require(p.stage()==1 && p.lessonIndex()==0 && p.solvedCount()==0, "Fresh course entry");
    require(!visibleID(editor,"onward") && !visibleID(editor,"revisit"), "Next step offered before trying");
    check(true);
    require(p.solved(0) && p.lessonIndex()==0, "Read the explanation before advancing");
    title("onward","Next exercise, Empty Bottle");
    clickButton(r,"onward");
    require(p.lessonIndex()==1 && !p.result(), "Next exercise after Blue Door");
    clickButton(r,"pip2");
    require(p.lessonIndex()==2 && p.solvedCount()==1 && !p.solved(1), "Position confused with progress");
    title("pip0","Blue Door, matched");
    title("pip1","Empty Bottle");
    title("pip2","Paper Boat, current");
    require(!visibleID(editor,"pip1")->getTitle().containsIgnoreCase("matched"), "Skipped row looks matched");
    capture("paper-boat");
    check(false);
    require(p.lessonIndex()==2 && !p.solved(2) && !visibleID(editor,"onward"), "A miss advanced the lesson");
    capture("listening-cue");
    p.edit(cutoff,821.f);
    pumpUI(r);
    const auto attempt = p.yours();
    clickButton(r,"pip2");
    require(same(p.yours(),attempt), "Selecting the current row reset the attempt");
    clickButton(r,"pip1");
    require(p.lessonIndex()==1 && !p.result(), "Returning to the missing exercise kept stale feedback");
    clickButton(r,"next");
    require(p.lessonIndex()==2 && !p.solved(1), "Free navigation changed a mark");
    clickButton(r,"pip4");
    check(true);
    require(p.solved(4) && p.solvedCount()==2, "Finishing the last row completed skipped exercises");
    title("onward","Next stage, Brightness");
    title("revisit","Still to match, Empty Bottle");
    clickButton(r,"play");
    require(!visibleID(editor,"onward") && !visibleID(editor,"revisit") && !visibleID(editor,"pip4"),
            "Hidden lesson buttons remain available in Play");
    clickButton(r,"learn");
    require(p.lessonIndex()==4 && p.solvedCount()==2, "Returning to Learn moved the bookmark");
    title("onward","Next stage, Brightness");
    title("revisit","Still to match, Empty Bottle");
    clickButton(r,"revisit");
    require(p.lessonIndex()==1, "The named gap opened the wrong exercise");
    clickButton(r,"pip4");
    clickButton(r,"onward");
    require(p.stage()==2 && p.lessonIndex()==firstLesson(2), "Source did not lead into Brightness");
    clickButton(r,"stage4");
    const int layers = firstLesson(4);
    require(p.lessonIndex()==layers && p.stage()==4 && visibleID(editor,"wave2"),
            "Layers opened without its new controls");
    title("noteLayers","New in stage 4");
    capture("learn-layers");
    p.edit(cutoff,613.f);
    pumpUI(r);
    const auto mine = p.yours(), goal = p.target();
    for (auto id : {"tabBrightness","tabShape","tabLayers"}) {
        clickButton(r,id);
        require(p.stage()==4 && p.lessonIndex()==layers && same(mine,p.yours()) && same(goal,p.target()),
                "A section switch changed the exercise or the attempt");
    }
    require(visibleID(editor,"wave2") && !visibleID(editor,"lfo1Rate"), "Layers exposed a later section");
    for (auto id : {"tabMotion","tabTouch","tabRoutes","tabSpace","plate8"}) {
        const auto* locked = visibleID(editor,id);
        require(!locked || !locked->isEnabled(), "A future section is clickable in Learn: " + String(id));
    }
    clickButton(r,"stage8");
    require(p.learning() && p.stage()==8 && p.lessonIndex()==layers, "Studio selected another lesson");
    clickButton(r,"stage8");
    require(p.stage()==4 && p.lessonIndex()==layers && same(mine,p.yours()) && same(goal,p.target()),
            "Leaving Studio lost the attempt");
    clickButton(r,"stage1");
    require(p.lessonIndex()==1, "Returning to Source missed the first gap");
    clickButton(r,"reveal");
    check(true);
    require(p.revealed() && !p.solved(1) && p.solvedCount()==2, "A revealed answer earned a tick");
    title("revisit","Again, by ear, Empty Bottle");
    clickButton(r,"revisit");
    require(!p.revealed() && !p.result() && p.lessonIndex()==1, "The retry did not hide the answer");
    clickButton(r,"stage7");
    clickButton(r,"pip5");
    check(true);
    title("onward","still to match, Empty Bottle");
    clickButton(r,"onward");
    require(p.stage()==1 && p.lessonIndex()==1 && p.solvedCount()==3, "The last match ignored an earlier gap");
    clickButton(r,"play");
    require(!p.learning() && r.spy.quiet() && r.state()==song, "Tutorial controls wrote the song");
    passed("Exercise names, next steps, unfinished rows, Layers, Studio, retry by ear and return to Play");
}
void display(const File& folder) {
    const bool save = folder != File{};
    if (save) require(folder.createDirectory().wasOk(), "Cannot make screenshot directory");
    Rig r;
    auto& p = r.p;
    r.panel();
    const int w = r.editor->getWidth(), h = r.editor->getHeight();
    require(w > 0 && h > 0, "Empty editor");
    const auto* bounds = r.editor->getConstrainer();
    const int small = bounds && bounds->getMinimumWidth() > 0 ? bounds->getMinimumWidth() : juce::roundToInt(w*.82);
    const int big = bounds && bounds->getMaximumWidth() >= w ? bounds->getMaximumWidth() : juce::roundToInt(w*1.4);
    std::cout << "Editor " << w << "x" << h << ", widths " << small << ", " << big << std::endl;
    for (int stage = 1; stage <= 8; ++stage) {
        if (stage < 8) p.openLesson(firstLesson(stage));
        else { p.setLearning(false); p.loadSound(16); p.setStage(8); }
        r.settle();
        r.strike(57); r.cycle(100);
        const auto label = "stage-" + String(stage);
        auto medium = imageOf(r,w,h);
        auto description = accessible(*r.editor,true);
        require(description.contains("cutoff|") && description.contains("wave1"), "Source missing " + label);
        if (stage == 1) require(!description.contains("resonance|") && !description.contains("ampA|") &&
                                !description.contains("delayMix|"), "Controls exposed through a plate");
        if (save) {
            png(folder,label,medium);
            png(folder,label+"-small",imageOf(r,small,juce::roundToInt(1.0*h*small/w)));
            png(folder,label+"-large",imageOf(r,big,juce::roundToInt(1.0*h*big/w)));
            png(folder,label+"-retina",imageOf(r,w,h,2.f));
        }
    }

    // Play can show a covered section. Learn only shows tabs with usable controls.
    // Both must offer the same parameters at the same stage, including Studio.
    constexpr const char* tabs[] = {"Brightness","Shape","Layers","Motion","Touch","Routes","Space"};
    for (bool learning : {false,true}) for (int s = 1; s<=8; ++s) {
        if (learning && s==1) { p.openLesson(0); pumpUI(r); }
        else press(r,"stage"+String(s));
        require(p.stage()==s && p.learning()==learning,"A stage button failed");
        if (!learning && s==8 && save) {
            r.settle();
            r.strike(57);
            r.cycle(100);
        }
        std::array<bool,paramCount> reached {};
        const auto inspect = [&] {
            if (learning) require(!accessible(*r.editor,true).containsIgnoreCase("press to lift"),
                                  "Learn asks the player to lift a plate");
            for (size_t i = 0; i < paramCount; ++i) {
                if (auto* c = visibleID(*r.editor,specs[i].id)) {
                    const auto area = r.editor->getLocalArea(c,c->getLocalBounds());
                    require(!area.isEmpty() && r.editor->getLocalBounds().contains(area)
                            && c->getTitle().isNotEmpty(),"Clipped or untitled " + String(specs[i].id));
                    reached[i] = true;
                }
            }
        };
        inspect(); // Source has no tabs in Learn
        for (int i = 0; i < static_cast<int>(std::size(tabs)); ++i) {
            const auto id = "tab" + String(tabs[i]);
            const auto available = !learning || s >= std::min(i + 2,7);
            require((visibleID(*r.editor,id) != nullptr) == available, "Unexpected visibility of " + id);
            if (!available) continue;
            press(r,id);
            inspect();
            if (!learning && s==8 && save) png(folder,"studio-"+String(tabs[i]).toLowerCase(),imageOf(r,w,h));
        }
        for (size_t i = 0; i < paramCount; ++i)
            require(reached[i] == isOpen(i,s), "Visibility of " + String(specs[i].id) + " at stage " + String(s));
    }
    const juce::KeyPress space(juce::KeyPress::spaceKey,{},' ');
    require(!r.editor->keyPressed(space),"VST3 consumed the transport key");
    // Two different mystery sounds with the same attempt, header and note.
    // Compare the entire visible text tree as well as every rendered pixel.
    p.openLesson(0);
    juce::Image blind;
    String first;
    for (int i = 0; i < 2; ++i) {
        r.settle();
        auto target = defaults();
        target[wave1] = static_cast<float>(i*3);
        target[cutoff] = i == 0 ? 20000.f : 225.f;
        p.replaceTarget(target);
        r.settle();
        p.setListening(true);
        r.strike();
        r.cycle(120);
        pumpUI(r);
        auto frame = imageOf(r,w,h);
        auto description = accessible(*r.editor,true);
        if (save) png(folder,"blind-"+String(i+1),frame);
        require(p.blind() && description.containsIgnoreCase("Target, listening"), "Blind accessible title");
        require(description.contains("Exercise, A sealed sound"), "Accessible menu must announce only the mystery title");
        if (i == 0) { blind = frame; first = description; continue; }
        require(first == description,"Target hinted at by visible accessible text");
        int difference = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (frame.getPixelAt(x,y)!=blind.getPixelAt(x,y)) ++difference;
        require(difference==0, "Blind mystery screenshot leaked " + String(difference) + " pixels");
    }
    p.openLesson(firstLesson(2)+1);
    r.settle();
    r.strike(); r.cycle(72);
    pumpUI(r);
    press(r,"peek");
    require(p.peeking(),"Peek button");
    if (save) png(folder,"peek",imageOf(r,w,h));
    press(r,"reveal");
    require(p.revealed(),"Reveal button");
    if (save) png(folder,"reveal",imageOf(r,w,h));
    p.setListening(true);
    r.editor->setSize(1085,700);
    r.closePanel();
    require(!p.learning() && !p.listening(),"Closing DAW editor left TARGET playing");
    r.panel();
    require(r.editor->getWidth()==1085 && r.editor->getHeight()==700,"Lost per-instance editor size");
    Rig au(AudioProcessor::wrapperType_AudioUnit);
    au.panel();
    pumpUI(au);
    require(!au.editor->keyPressed(space),"AU consumed the transport key");
    accessible(*au.editor,true);
    passed("Stage 1-8 screens, silent plates, AU and VST3 keyboard focus, two blind targets pixel-identical and no accessible clue");
}

void app() {
    Patch last {};
    {
        Rig app(AudioProcessor::wrapperType_Standalone);
        auto& p = app.p;
        require(p.isStandalone() && p.learning() && p.stage() == 1, "First app launch");
        app.panel();
        pumpUI(app);
        require(app.editor->getWantsKeyboardFocus(),"App keyboard focus");
        const auto space = juce::KeyPress(juce::KeyPress::spaceKey,{},' ');
        require(app.editor->keyPressed(space) && app.editor->keyPressed(space),"Space was ignored");
        app.cycle(12);
        require(p.voices() == 1, "Space note missing");
        app.editor->focusLost(juce::Component::focusChangedDirectly);
        app.cycle(200);
        require(p.voices()==0, "Space note hung");
        app.strike(73); app.cycle();
        app.lift(73); app.cycle(200);
        p.hold(true); app.cycle(8);
        require(p.keyDown(73), "Space didn't remember last note");
        p.hold(false); app.cycle(200);
        p.openLesson(16);
        p.edit(ampR,642.f);
        last = p.yours();
        p.setListening(true);
    }
    {
        Rig app(AudioProcessor::wrapperType_Standalone);
        auto& p = app.p;
        require(p.learning() && !p.listening() && p.lessonIndex()==16 && p.stage()==3 && same(p.yours(),last),
                "App did not resume YOURS");
    }
    passed("Standalone first launch, Space, MIDI and resume");
}
} // namespace

int main(int argc, char** argv) {
    try {
        juce::ScopedJuceInitialiser_GUI gui;
        File cli, folder;
        int deviceSeconds = 0;
        for (int i=1; i<argc; ++i) {
            const String option(argv[i]);
            require(i+1<argc,"Missing file argument");
            const auto arg = String::fromUTF8(argv[++i]);
            if (option=="--silent-device") {
                deviceSeconds=arg.getIntValue();
                require(deviceSeconds>=1 && deviceSeconds<=600 && arg.containsOnly("0123456789"),"Supply 1 to 600 seconds");
                continue;
            }
            auto path = File::getCurrentWorkingDirectory().getChildFile(arg);
            if (option=="--cli") cli = path;
            else if (option=="--out") folder = path;
            else require(false,"Unknown option");
        }
        const auto root = File::getSpecialLocation(File::tempDirectory).getChildFile("whittle-test-" + bridge::randomHex(8));
        require(!root.exists() && root.createDirectory().wasOk() && setenv("WHITTLE_DATA_DIR",root.getFullPathName().toRawUTF8(),1)==0,
                "No private test directory");
        if (deviceSeconds>0) {
#if JUCE_MAC
            const bool ok = test::silentDeviceTrial(deviceSeconds);
            require(root.deleteRecursively(),"Test directory cleanup");
            require(ok,"Silent device timing test");
            return 0;
#else
            require(false,"The silent hardware probe needs macOS");
#endif
        }
        app();
        hostAndPresets(root);
        navigation();
        display(folder);
        isolation();
        playability();
        sameNote();
        printSong();
        immediateRecall();
        blockSizes();
        checks();
        if (cli!=File{}) tutorTest(cli,root);
        lessonJourney(folder);
        require(root.deleteRecursively(),"Test directory cleanup");
        std::cout << "Whittle session checks passed." << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << std::endl;
        return 1;
    }
}
