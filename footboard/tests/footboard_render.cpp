#include "FootboardEngine.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {

using namespace footboard;
using Audio = juce::AudioBuffer<float>;
using Position = juce::AudioPlayHead::PositionInfo;
constexpr int rate = 48000;

void require(bool ok, const std::string& context) {
    if (!ok)
        throw std::runtime_error(context);
}

struct Rig {
    FootboardEngine engine;
    FootboardTelemetry telemetry;
    LockFreeCommandQueue<64> queue;
    AtomicPattern pattern;
    FootboardParamSnapshot params;
    juce::MidiBuffer midi;
    Position transport;

    explicit Rig(double fs = rate) { engine.prepare(fs); }
    void load(const FootboardPreset& preset) {
        pattern.loadFrom(preset.pattern);
        params = preset.params;
        params.playing = true;
        params.hostSync = false;
    }
    void dry() {
        params.room = params.wear = params.humanize = params.pocket = params.swing = 0;
        params.tone = 0.5f;
        params.tempo = 120;
        params.levels.fill(0.8f);
    }
    void note(int key, int sample, int velocity = 116) {
        midi.addEvent(juce::MidiMessage::noteOn(1, key, static_cast<juce::uint8>(velocity)), sample);
    }
    void process(Audio& buffer) {
        engine.processBlock(buffer, midi, params, pattern, telemetry, queue, transport);
        midi.clear();
    }
    template <class Before>
    Audio render(int length, int blockSize, Before before) {
        Audio audio(2, length);
        for (int offset = 0; offset < length; offset += blockSize) {
            const int count = std::min(blockSize, length - offset);
            Audio block(audio.getArrayOfWritePointers(), 2, offset, count);
            before(offset, count);
            process(block);
        }
        return audio;
    }
    Audio render(int length, int blockSize = 256) {
        return render(length, blockSize, [](int, int) {});
    }
};

float checkAudio(const Audio& audio, const std::string& name) {
    float peak = 0;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch) {
        const auto* samples = audio.getReadPointer(ch);
        for (int i = 0; i < audio.getNumSamples(); ++i) {
            if (!std::isfinite(samples[i]) || std::abs(samples[i]) >= 0.935f)
                throw std::runtime_error(name + " invalid output at sample " + std::to_string(i));
            peak = std::max(peak, std::abs(samples[i]));
        }
    }
    return peak;
}

int firstHit(const Audio& audio, int start = 0) {
    for (int i = start; i < audio.getNumSamples(); ++i)
        if (std::abs(audio.getSample(0, i)) > 1.0e-5f)
            return i;
    return -1;
}

int barSamples(const FootboardParamSnapshot& p) {
    const auto spec = getMeterSpec(static_cast<MeterId>(p.meter));
    return static_cast<int>(std::lround(60.0 * rate * spec.beatsPerBar / p.tempo));
}

void verifyFactory() {
    const auto& presets = getFactoryPresets();
    require(presets.size() == 32, "expected 32 factory presets");
    for (const auto& preset : presets) {
        Rig rig;
        rig.load(preset);
        const auto music = rig.render(2 * barSamples(rig.params));
        const float peak = checkAudio(music, preset.name);
        require(peak > 0.02f && music.getRMSLevel(0, 0, music.getNumSamples()) > 0.001f,
                preset.name + " silent while playing");
        require(rig.telemetry.isRunning && !rig.telemetry.usingHostClock, preset.name + " internal play");
        rig.params.playing = false;
        const auto tail = rig.render(3 * rate);
        checkAudio(tail, preset.name + " release");
        require(tail.getMagnitude(5 * rate / 2, rate / 2) < 1.0e-5f, preset.name + " residual tail");
        require(!rig.telemetry.isRunning && rig.telemetry.currentStep == -1, preset.name + " stop");
        std::cout << "  " << preset.name << "  peak " << peak << '\n';
    }
}

// Power-weighted centre of gravity of a single unwindowed strike. Preserve
// the attack at the head of the FFT and include the decay of the lowest mode.
double centroid(const Audio& audio) {
    constexpr int order = 16, n = 1 << order;
    juce::dsp::FFT fft(order);
    std::vector<float> spectrum(2 * n, 0);
    std::copy_n(audio.getReadPointer(0), std::min(n, audio.getNumSamples()), spectrum.data());
    fft.performFrequencyOnlyForwardTransform(spectrum.data(), true);
    double total = 0, moment = 0;
    for (size_t i = 1; i <= n / 2; ++i) {
        const double magnitude = spectrum[i];
        total += magnitude * magnitude;
        moment += static_cast<double>(i) * magnitude * magnitude;
    }
    require(total > 0, "empty FFT");
    return (moment / total) * rate / n;
}

void verifyVoices() {
    std::array<double, kNumVoices> hz {};
    for (size_t v = 0; v < hz.size(); ++v) {
        Rig rig;
        rig.dry();
        rig.note(kVoicePrimaryMidi[v], 23);
        const auto hit = rig.render(rate);
        const auto name = getVoiceNames()[static_cast<int>(v)].toStdString();
        require(checkAudio(hit, name) > 0.025f && !rig.telemetry.isRunning, name + " stopped MIDI");
        require(firstHit(hit) == 23, name + " MIDI offset");
        hz[v] = centroid(hit);
        std::cout << "  " << name << "  " << hz[v] << " Hz\n";
    }
    require(hz[0] < hz[2] && hz[2] < std::min(hz[1], hz[3])
            && std::max(hz[1], hz[3]) < std::min(hz[4], hz[5]), "voice spectral ordering");
    for (size_t i = 0; i < hz.size(); ++i)
        for (size_t j = 0; j < i; ++j)
            require(std::abs(hz[i] - hz[j]) > 10, "indistinguishable voice centroids");

    constexpr std::array<std::array<int, 4>, kNumVoices> mappings {{
        {36, 35, 48, 0}, {38, 50, 0, 0}, {40, 41, 43, 45},
        {37, 39, 76, 77}, {42, 54, 0, 0}, {44, 46, 70, 82}
    }};
    for (size_t v = 0; v < mappings.size(); ++v) {
        Rig rig;
        for (int note : mappings[v]) {
            if (note == 0) continue;
            rig.engine.reset();
            rig.note(note, 0);
            rig.render(256);
            for (size_t j = 0; j < mappings.size(); ++j)
                require((rig.telemetry.voiceEnergy[j] > 0.02f) == (v == j), "MIDI note " + std::to_string(note));
        }
    }

    Rig rig;
    require(rig.queue.push({ UiAudioCommand::Type::TriggerVoice, 1, 0.95f }), "pad enqueue");
    const auto pad = rig.render(1024, 1024);
    require(checkAudio(pad, "pad") > 0.05f && rig.telemetry.voiceEnergy[1] > 0.2f, "pad while stopped");
    require(rig.telemetry.outPeakL > 0 && rig.telemetry.outPeakR > 0
            && std::any_of(rig.telemetry.scope.begin(), rig.telemetry.scope.end(),
                           [](const auto& x) { return std::abs(x.load()) > 0.001f; }), "pad scope and peaks");
    rig.queue.push({ UiAudioCommand::Type::AllSoundOff, 0, 0 });
    require(checkAudio(rig.render(4096), "all sound off") < 1.0e-6f, "pad panic");
}

void verifyMeters() {
    constexpr std::array<int, 6> steps { 16, 12, 12, 12, 12, 10 };
    constexpr std::array<int, 6> pulses { 4, 4, 3, 2, 4, 5 };
    constexpr std::array<int, 6> beats { 4, 4, 3, 3, 4, 5 };
    for (size_t m = 0; m < steps.size(); ++m) {
        Rig rig;
        rig.dry();
        rig.params.meter = static_cast<int>(m);
        rig.params.playing = true;
        const int length = beats[m] * rate / 2;
        const auto name = getMeterNames()[static_cast<int>(m)].toStdString();
        const int stride = 250; // exactly divides every pulse and every bar at 120 BPM
        Audio block(2, stride);
        int reversals = 0, direction = 1;
        float previous = -1;
        for (int i = stride; i <= length + stride; i += stride) {
            rig.process(block);
            const float angle = rig.telemetry.pendulumAngle.load();
            const int slope = angle > previous ? 1 : -1;
            if (slope != direction)
                ++reversals;
            direction = slope;
            require(std::abs(angle - previous) < 0.04f, name + " discontinuous pendulum");
            previous = angle;
            const int local = i % length;
            require(rig.telemetry.currentStep == local * steps[m] / length, name + " wrong grid column");
            require(rig.telemetry.currentPulse == local * pulses[m] / length, name + " wrong pulse");
            require(std::abs(rig.telemetry.barPhase.load() - static_cast<double>(local) / length) < 1.0e-6,
                    name + " wrong phase");
            if (m == static_cast<size_t>(MeterId::SixEight) && i == length / 2)
                require(angle > 0.999f && rig.telemetry.currentStep == 6, "6/8 second swing on FOUR");
        }
        require(reversals == pulses[m], name + " reversal count");
        std::cout << "  " << name << "  " << reversals << " reversals per bar\n";
    }
}

Audio cell(int voice, int step, uint8_t strength, float pocket, float swing,
           float density, MeterId meter = MeterId::FourFour, float human = 0) {
    Rig rig;
    rig.dry();
    rig.params.playing = true;
    rig.params.meter = static_cast<int>(meter);
    rig.params.pocket = pocket;
    rig.params.swing = swing;
    rig.params.density = density;
    rig.params.humanize = human;
    rig.pattern.set(voice, step, strength);
    return rig.render(rate, 137);
}

void verifyFeel() {
    const int straight = firstHit(cell(3, 1, 2, 0, 0, 1));
    const int swung = firstHit(cell(3, 1, 2, 0, 1, 1));
    require(straight == 6000 && swung == 10000, "straight swing timing");
    const int shuffle = firstHit(cell(3, 2, 2, 0, 1, 1, MeterId::Shuffle));
    require(shuffle == 17680, "third triplet lilt");
    for (int v : { 1, 2, 3 }) {
        const int early = firstHit(cell(v, 4, 2, 1, 0, 1));
        const int late = firstHit(cell(v, 4, 2, -1, 0, 1));
        require(early == 24000 - 864 && late == 24000 + 864, "backbeat pocket");
    }
    require(firstHit(cell(0, 4, 2, 1, 0, 1)) == 24000, "anchored floorboard");
    require(firstHit(cell(3, 0, 2, 1, 0, 1)) == 0, "pushed first hit was lost");
    const int jitter = firstHit(cell(3, 4, 2, 0, 0, 1, MeterId::FourFour, 1)) - 24000;
    require(std::abs(jitter) > 0 && std::abs(jitter) <= 576, "human timing range");
    require(firstHit(cell(0, 0, 2, 0, 0, 1, MeterId::FourFour, 1)) == 0, "downbeat drift");

    const auto ghost = [](float density) { return checkAudio(cell(3, 0, 1, 0, 0, density), "ghost"); };
    const float whisper = ghost(0.5f);
    require(ghost(0) < 1.0e-6f && whisper > 0.01f && ghost(1) > 1.8f * whisper, "ghost curve");
    require(checkAudio(cell(3, 0, 2, 0, 0, 0), "normal") > whisper
            && checkAudio(cell(3, 0, 3, 0, 0, 0), "accent") > ghost(1), "density ate a main stroke");

    Rig rig;
    rig.dry();
    rig.params.playing = true;
    rig.params.pocket = 1;
    rig.pattern.set(3, 0, 2);
    const auto wrap = rig.render(2 * rate, 37);
    require(firstHit(wrap, rate) == 2 * rate - 864, "push across bar line");

    Rig lift;
    lift.dry();
    lift.params.playing = true;
    lift.params.density = 1;
    lift.pattern.set(3, 12, 2);
    const auto phrase = lift.render(8 * rate);
    // Measure after the random stick contact, in the resonant body.
    const auto body = [&](int bar) {
        return phrase.getRMSLevel(0, bar * 2 * rate + 72000 + 720, 1440);
    };
    require(body(3) > 1.12f * body(0) && body(0) > 0.001f, "bar four lift");
    std::cout << "  Swing +4000 samples, shuffle +1680, backbeats -864/+864, jitter "
              << jitter << ", ghost dynamics, bar wrap and fourth bar lift OK\n";
}

void verifyBus() {
    const auto strike = [](float tone, float room, float wear) {
        Rig rig;
        rig.dry();
        rig.params.tone = tone;
        rig.params.room = room;
        rig.params.wear = wear;
        rig.note(37, 0);
        auto audio = rig.render(rate);
        checkAudio(audio, "room and tape");
        return audio;
    };
    const auto dark = strike(0, 0, 0);
    const auto bright = strike(1, 0, 0);
    require(centroid(bright) > centroid(dark), "tone tilt");
    const auto room = strike(1, 1, 0);
    require(room.getRMSLevel(0, rate / 3, 4096) > 1.0e-5f
            && bright.getMagnitude(rate / 3, 4096) < 1.0e-6f, "wooden room decay");
    auto tape = strike(1, 0, 1);
    tape.addFrom(0, 0, bright, 0, 0, rate, -1.0f);
    require(tape.getRMSLevel(0, 0, 4096) > 0.001f, "tape processing");
    std::cout << "  Tone tilt, room decay and wear response OK\n";
}

void verifyTransport() {
    Rig rig;
    rig.dry();
    rig.pattern.set(3, 6, 3);
    auto& t = rig.telemetry;
    rig.transport.setIsPlaying(true);
    rig.transport.setBpm(132.0);
    rig.transport.setPpqPosition(1.5);
    require(firstHit(rig.render(128)) == 0 && t.usingHostClock && t.isRunning && t.currentStep == 6
            && std::abs(t.effectiveBpm.load() - 132) < 0.01f, "host start in middle of bar");
    rig.transport.setPpqPosition(0.0);
    rig.render(128);
    require(t.currentStep == 0, "host loop jump");
    rig.transport.setIsPlaying(false);
    rig.render(128);
    require(!t.isRunning && !t.usingHostClock, "host stop");

    rig.params.playing = true;
    rig.render(128);
    require(t.isRunning && !t.usingHostClock && std::abs(t.effectiveBpm.load() - 120) < 0.01f,
            "stopped host fallback");
    rig.transport.setIsPlaying(true);
    rig.transport.setBpm(std::numeric_limits<double>::quiet_NaN());
    rig.render(128);
    require(!t.usingHostClock && t.isRunning, "invalid BPM fallback");
    rig.transport.setBpm(154.0);
    rig.params.hostSync = false;
    rig.render(rate / 2);
    require(!t.usingHostClock && t.currentStep == 4, "internal clock override");
    rig.queue.push({ UiAudioCommand::Type::ResetBar, 0, 0 });
    rig.render(128);
    require(t.currentStep == 0 && t.barPhase < 0.002f, "UI reset bar");
    rig.params.playing = false;
    rig.render(128);
    require(!t.isRunning, "disabled host took control");
    std::cout << "  Host PPQ start/loop, stop, fallback, internal override and UI reset OK\n";
}

void verifyTaps() {
    std::array<double, 4> gaps {};
    int count = 0;
    double last = 0;
    const auto tap = [&](double time) { return tapTempoMs(time, last, gaps, count); };
    require(!tap(0), "first tap");
    const auto at = [&](double time, float expected) {
        const auto result = tap(time);
        require(result && std::abs(*result - expected) < 0.001f, "tap tempo at " + std::to_string(time));
    };
    at(500, 120);
    at(1200, 100);
    at(1800, 100);
    at(2400, 100);
    at(2900, 100); // evict first 500
    at(3400, 60000.0f / 550.0f); // evict 700
    require(!tap(5601), "tap did not time out");
    at(5701, 180);
    require(!tap(8100), "tap did not reset");
    at(10300, 45);
    std::cout << "  Tap tempo average, four-interval window, gap reset and bounds OK\n";
}

void verifyBlockSize() {
    const auto take = [](int size, bool host) {
        Rig rig;
        rig.load(getFactoryPresets().front());
        rig.params.swing = 0.875f;
        rig.params.humanize = 1;
        rig.params.pocket = 1;
        rig.params.tempo = 157.3f;
        rig.params.hostSync = host;
        rig.transport.setIsPlaying(host);
        rig.transport.setBpm(157.3);
        return rig.render(4 * rate, size, [&](int offset, int count) {
            if (host)
                rig.transport.setPpqPosition(0.625 + offset * 157.3 / (60.0 * rate));
            for (int event : { 15, 512, 12779, 23999, 98765 })
                if (event >= offset && event < offset + count)
                    rig.note(37, event - offset);
        });
    };
    for (bool host : { false, true }) {
        const auto a = take(37, host);
        const auto b = take(512, host);
        checkAudio(a, "37 samples");
        checkAudio(b, "512 samples");
        float error = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                error = std::max(error, std::abs(a.getSample(ch, i) - b.getSample(ch, i)));
        require(error < 1.0e-6f, "block size changed output");
        std::cout << "  " << (host ? "Host" : "Internal") << " 37 vs 512 maximum difference " << error << '\n';
    }
}

void verifySafety() {
    for (int fs : { 44100, 48000, 96000 }) {
        Rig rig(fs);
        rig.params.playing = true;
        rig.params.levels.fill(1);
        rig.params.outputDb = 6;
        rig.params.tempo = 180;
        rig.params.room = rig.params.tone = rig.params.density = 1;
        rig.params.pocket = -1;
        rig.params.swing = rig.params.humanize = 1;
        for (int v = 0; v < kNumVoices; ++v)
            for (int i = 0; i < kMaxSteps; ++i)
                rig.pattern.set(v, i, 3);

        const auto overload = rig.render(fs, 256, [&](int offset, int) {
            rig.params.wear = offset > fs / 2 ? 1.0f : 0.0f;
            if (offset > fs / 3) return;
            for (int repeat = 0; repeat < 10; ++repeat)
                for (int key : kVoicePrimaryMidi)
                    rig.note(key, 0, 127);
        });
        const float peak = checkAudio(overload, "overload");
        require(peak > 0.90f, "limiter was never exercised");
        std::cout << "  " << fs << " Hz overload peak " << peak << '\n';
    }

    Rig rig;
    const float bad = std::numeric_limits<float>::quiet_NaN();
    auto& p = rig.params;
    p.playing = true;
    p.tempo = p.pocket = p.room = p.tone = p.humanize = p.density = p.wear = p.swing = bad;
    p.outputDb = std::numeric_limits<float>::infinity();
    p.levels.fill(bad);
    rig.queue.push({ UiAudioCommand::Type::TriggerVoice, 1, bad });
    rig.pattern.set(3, 0, 3);
    Audio dirty(2, 1024);
    for (int ch = 0; ch < 2; ++ch)
        std::fill_n(dirty.getWritePointer(ch), dirty.getNumSamples(), bad);
    rig.process(dirty);
    checkAudio(dirty, "non-finite controls");
    require(std::isfinite(rig.telemetry.effectiveBpm.load()) && std::isfinite(rig.telemetry.pendulumAngle.load()),
            "non-finite telemetry");
    p = {};
    rig.note(36, 0);
    require(checkAudio(rig.render(rate / 2), "recovery") > 0.05f, "NaN recovery");
    std::cout << "  Non-finite controls, buffer and pad recovery OK\n";
}

void writeWave(const juce::File& destination, const Audio& audio) {
    juce::TemporaryFile temp(destination);
    juce::WavAudioFormat format;
    {
        auto stream = temp.getFile().createOutputStream();
        require(stream && stream->openedOk(), "WAV stream " + destination.getFullPathName().toStdString());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 2u, 24, {}, 0));
        require(writer != nullptr, "24-bit WAV writer");
        stream.release(); // ownership passed to the successful writer
        require(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "WAV write error");
    }
    {
        auto stream = temp.getFile().createInputStream();
        require(stream != nullptr, "reopen WAV");
        std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
        require(reader && reader->numChannels == 2 && reader->bitsPerSample == 24
                && std::abs(reader->sampleRate - rate) < 0.01 && reader->lengthInSamples == audio.getNumSamples(),
                "invalid WAV header or length");
        Audio decoded(2, audio.getNumSamples());
        require(reader->read(&decoded, 0, decoded.getNumSamples(), 0, true, true), "decode WAV");
        for (int ch = 0; ch < 2; ++ch)
            decoded.addFrom(ch, 0, audio, ch, 0, audio.getNumSamples(), -1.0f);
        require(decoded.getMagnitude(0, decoded.getNumSamples()) < 2.0e-6f, "WAV round-trip error");
    }
    require(temp.overwriteTargetFileWithTemporary(), "install verified WAV");
}

void demos(const juce::File& dir) {
    require(dir.createDirectory().wasOk(), "cannot create " + dir.getFullPathName().toStdString());
    struct Demo { MeterId meter; int bars; const char* file; };
    constexpr std::array<Demo, 5> choices {{
        { MeterId::FourFour, 4, "01-4-4-folk-stomp.wav" },
        { MeterId::ThreeFour, 4, "02-3-4-leonard-waltz.wav" },
        { MeterId::SixEight, 3, "03-6-8-sway-ballad.wav" },
        { MeterId::Shuffle, 4, "04-blues-train-shuffle.wav" },
        { MeterId::FiveFour, 3, "05-5-4-wooden-pocket.wav" }
    }};
    const auto& presets = getFactoryPresets();
    for (const auto& demo : choices) {
        const auto match = std::find_if(presets.begin(), presets.end(), [&](const auto& preset) {
            return preset.params.meter == static_cast<int>(demo.meter);
        });
        require(match != presets.end(), std::string("missing meter for ") + demo.file);
        Rig rig;
        rig.load(*match);
        if (demo.meter == MeterId::FourFour)
            rig.params.tempo = 103; // leave a full ring-out inside ten seconds
        const int length = barSamples(rig.params) * demo.bars;
        constexpr int tail = rate * 3 / 5;
        Audio audio(2, length + tail);
        for (int pos = 0; pos < audio.getNumSamples();) {
            const bool active = pos < length;
            const int count = std::min(128, (active ? length : audio.getNumSamples()) - pos);
            const float fraction = static_cast<float>(pos) / static_cast<float>(length);
            const float ramp = std::clamp((fraction - 0.37f) / 0.23f, 0.0f, 1.0f);
            rig.params.density = 0.065f + 0.935f * ramp * ramp * (3.0f - 2.0f * ramp);
            rig.params.playing = active;
            Audio block(audio.getArrayOfWritePointers(), 2, pos, count);
            rig.process(block);
            pos += count;
        }
        audio.applyGainRamp(audio.getNumSamples() - 2400, 2400, 1.0f, 0.0f);
        require(checkAudio(audio, demo.file) > 0.02f, "silent demo");
        writeWave(dir.getChildFile(demo.file), audio);
        std::cout << "  " << demo.file << "  " << static_cast<double>(audio.getNumSamples()) / rate
                  << " s  " << match->name << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("demos");
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--out" && i + 1 < argc) {
                dir = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[++i]));
            } else if (arg == "--help") {
                std::cout << "Usage: footboard_render [--out <directory>]\n";
                return 0;
            } else {
                throw std::runtime_error("usage: footboard_render [--out <directory>]");
            }
        }
        std::cout << std::fixed << std::setprecision(5) << "Factory grooves\n";
        verifyFactory();
        std::cout << "MIDI, pads and spectral centroids\n";
        verifyVoices();
        std::cout << "Pendulum and clocks\n";
        verifyMeters();
        verifyFeel();
        verifyTransport();
        verifyTaps();
        std::cout << "Determinism and safety\n";
        verifyBus();
        verifyBlockSize();
        verifySafety();
        std::cout << "48 kHz stereo / 24-bit WAVs in " << dir.getFullPathName().toStdString() << '\n';
        demos(dir);
        std::cout << "All checks passed. Five WAVs verified.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Footboard verification failed: " << e.what() << '\n';
        return 1;
    }
}
