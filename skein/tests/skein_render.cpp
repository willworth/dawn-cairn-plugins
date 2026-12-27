#include "SkeinEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <string>
#include <string_view>

namespace {

using Audio = juce::AudioBuffer<float>;
using Params = skein::SkeinParamSnapshot;
using Midi = juce::MidiMessage;
using Command = skein::UiAudioCommand;
using Tuning = skein::HarpTuning;
constexpr int sampleRate = 48000;

int frames(double seconds, int rate = sampleRate) {
    return static_cast<int>(std::lround(seconds * rate));
}

struct Score {
    juce::MidiBuffer midi;

    void event(double time, const Midi& message) {
        midi.addEvent(message, frames(time));
    }

    void note(double time, int key, float velocity, double length) {
        event(time, Midi::noteOn(1, key, velocity));
        event(time + length, Midi::noteOff(1, key));
    }

    void swell(double start, double crest, double end, int peak) {
        constexpr int steps = 48;
        for (int i = 0; i <= steps; ++i) {
            const double x = static_cast<double>(i) / steps;
            const int amount = static_cast<int>(std::round(0.5 * peak * (1.0 - std::cos(std::numbers::pi * x))));
            event(std::lerp(start, crest, x), Midi::controllerEvent(1, 1, amount));
            event(std::lerp(crest, end, x), Midi::controllerEvent(1, 1, peak - amount));
        }
    }
};

// Consecutive calls continue the same instrument. Deliberately use an odd
// block size so event positions and control-rate boundaries rarely coincide.
struct Rig {
    skein::SkeinEngine engine;
    skein::SkeinTelemetry telemetry;
    skein::LockFreeCommandQueue<64> queue;
    int rate;

    explicit Rig(int sampleRateHz = sampleRate) : rate(sampleRateHz) {
        engine.prepare(rate);
        telemetry.reset();
    }

    Audio render(double seconds, const Params& params, const Score& score = {}, int blockSize = 257) {
        Audio output(2, frames(seconds, rate));
        juce::MidiBuffer blockMidi;
        for (int start = 0; start < output.getNumSamples(); start += blockSize) {
            const int count = std::min(blockSize, output.getNumSamples() - start);
            Audio block(output.getArrayOfWritePointers(), 2, start, count);
            blockMidi.clear();
            blockMidi.addEvents(score.midi, start, count, -start);
            engine.processBlock(block, blockMidi, params, queue, telemetry);
        }
        return output;
    }
};

struct Stats {
    double rms = 0.0, peak = 0.0;
    bool valid = true;

    bool safe() const { return valid && peak < 0.94; }
    bool audible() const { return safe() && rms > 0.00025 && peak > 0.002; }
};

Stats measure(const Audio& data, int first = 0, int end = -1) {
    Stats stats;
    if (end < 0) end = data.getNumSamples();
    if (first < 0 || first >= end || end > data.getNumSamples()) return { 0.0, 0.0, false };
    for (int channel = 0; channel < data.getNumChannels(); ++channel) {
        for (int i = first; i < end; ++i) {
            const double value = data.getSample(channel, i);
            if (! std::isfinite(value)) return { 0.0, 0.0, false };
            stats.peak = std::max(stats.peak, std::abs(value));
            stats.rms += value * value;
        }
    }
    stats.rms = std::sqrt(stats.rms / ((end - first) * data.getNumChannels()));
    return stats;
}

double difference(const Audio& a, const Audio& b) {
    double power = 0.0;
    for (int ch = 0; ch < 2; ++ch) {
        for (int i = 0; i < a.getNumSamples(); ++i) {
            const double delta = a.getSample(ch, i) - b.getSample(ch, i);
            power += delta * delta;
        }
    }
    return std::sqrt(power / (2 * a.getNumSamples()));
}

// A small bank of Hann-windowed DFT measurements distinguishes stretched
// partials even when the four samples have very similar broadband RMS.
double partial(const Audio& data, double frequency) {
    const int first = frames(0.018);
    const int count = frames(0.44);
    double real = 0.0, imag = 0.0;
    const double step = 2.0 * std::numbers::pi / sampleRate;
    for (int i = 0; i < count; ++i) {
        const double window = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / (count - 1));
        const double sample = window * data.getSample(0, first + i);
        real += sample * std::cos(step * frequency * i);
        imag += sample * std::sin(step * frequency * i);
    }
    return 4.0 * std::hypot(real, imag) / count;
}

struct Results {
    int failures = 0;

    void row(bool ok, const std::string& name, const Stats& stats, const std::string& extra = {}) {
        if (! ok) ++failures;
        std::cout << (ok ? "PASS  " : "FAIL  ") << std::left << std::setw(29) << name
                  << std::right << std::fixed << std::setprecision(6) << std::setw(12) << stats.peak
                  << std::setw(12) << stats.rms << "  " << (stats.valid ? extra : "non-finite sample")
                  << '\n';
    }
};

void checkPresets(Results& results) {
    std::cout << "      Preset / check                       Peak         RMS  Evidence\n";
    Score score;
    score.note(0.049, 50, 0.74f, 1.55);
    score.note(0.293, 57, 0.62f, 1.22);
    score.note(0.568, 66, 0.83f, 0.82);
    score.swell(0.10, 0.78, 1.55, 96);
    score.event(0.83, Midi::channelPressureChange(1, 59));
    score.event(1.31, Midi::channelPressureChange(1, 0));
    for (const auto& preset : skein::getFactoryPresets()) {
        Rig rig;
        auto params = preset.params;
        const auto playing = measure(rig.render(1.80, params, score));
        params.drone = false;
        const auto decay = rig.render(7.5, params);
        const auto tail = measure(decay, frames(7.0));
        const bool ok = playing.audible() && measure(decay).safe() && tail.peak < 0.00020
                     && tail.rms < 0.000035 && rig.telemetry.activeVoices.load() == 0;
        results.row(ok, preset.name, playing, "tail peak " + std::to_string(tail.peak));
    }
}

Params isolated() {
    Params p;
    p.bow = p.body = p.age = p.space = p.sympathy = p.strike = 0.0f;
    p.pluck = 0.9f;
    p.position = 0.21f;
    p.brightness = 0.74f;
    p.decay = 4.0f;
    p.material = 0.33f;
    p.harpKey = 2;
    p.harpTuning = static_cast<int>(Tuning::OpenChord);
    return p;
}

void checkMaterials(Results& results) {
    Score strike;
    strike.note(0.0, 57, 0.86f, 0.7);
    auto p = isolated();
    constexpr std::array<float, 4> axis { 0.0f, 0.33f, 0.67f, 1.0f };
    constexpr std::array<const char*, 4> names { "Wood", "Wire", "Glass", "Stone" };
    // Two distinct fourth modes and two distinct second modes, all on A3.
    const std::array<double, 4> ratios { 4.24, 4.0 * std::sqrt(1.0056 / 1.00035), 2.32, 2.756 };
    for (size_t i = 0; i < axis.size(); ++i) {
        Rig rig;
        p.material = axis[i];
        const auto audio = rig.render(0.6, p, strike);
        const auto stats = measure(audio);
        const double own = partial(audio, 220.0 * ratios[i]);
        double other = 0.0;
        for (size_t j = 0; j < axis.size(); ++j)
            if (i != j) other = std::max(other, partial(audio, 220.0 * ratios[j]));
        const double contrast = 20.0 * std::log10((own + 1.0e-12) / (other + 1.0e-12));
        results.row(stats.audible() && own > 0.00025 && contrast > 12.0, std::string("Mode / ") + names[i],
                    stats, std::to_string(contrast) + " dB separation");
    }
}

void checkHarp(Results& results) {
    Rig dry, wet;
    Score score;
    score.note(0.0, 50, 0.81f, 1.25);
    auto p = isolated();
    const auto a = dry.render(1.2, p, score);
    p.sympathy = 0.8f;
    const auto b = wet.render(1.2, p, score);
    const double delta = difference(a, b);
    const auto shared = wet.telemetry.harpEnergy[2].load();
    const auto unrelated = wet.telemetry.harpEnergy[3].load();
    results.row(measure(a).audible() && measure(b).audible() && delta > 0.0005
                    && dry.telemetry.harpEnergy[2].load() < 1.0e-7f && shared > 2.0f * unrelated,
                "Harp / 0.0 vs 0.8", measure(b), "RMS difference " + std::to_string(delta));

    Rig strum;
    p.sympathy = 0.0f;
    strum.queue.push({ Command::Type::StrumHarpString, 5, 0.84f });
    const auto plucked = measure(strum.render(0.25, p));
    results.row(plucked.audible() && strum.telemetry.activeVoices.load() == 0
                    && strum.telemetry.harpEnergy[5].load() > 0.01f
                    && strum.telemetry.harpEnergy[4].load() < 0.00001f, "UI / isolated harp strum", plucked);

    Rig shadow;
    p.harpTuning = static_cast<int>(Tuning::Shadow);
    p.sympathy = 0.8f;
    p.bow = 0.5f;
    Score bass;
    bass.note(0.0, 48, 0.61f, 1.4);
    bass.note(0.1, 41, 0.69f, 0.42);
    const auto first = measure(shadow.render(0.35, p, bass));
    const bool followsLowest = shadow.telemetry.harpMidi[0].load() == 41;
    Score lift;
    lift.event(0.17, Midi::noteOff(1, 41));
    const auto second = measure(shadow.render(0.35, p, lift));
    results.row(first.audible() && second.audible() && followsLowest
                    && shadow.telemetry.harpMidi[0].load() == 48, "Shadow / bass handover", second);

    // Keep one engine running so a missing dirty flag on any individual
    // selector shows up. The held bass fixes Shadow's unshifted root.
    Rig sweep;
    sweep.queue.push({ Command::Type::NoteOn, 50, 0.6f });
    bool matched = true;
    for (int tuning = 0; tuning < 10; ++tuning) {
        p.harpTuning = tuning;
        for (int k = 0; k < 12; ++k) {
            p.harpKey = tuning % 2 == 0 ? k : 11 - k;
            for (int octave = -1; octave <= 1; ++octave) {
                p.harpOctave = k % 2 == 0 ? octave : -octave;
                const auto expected = skein::getHarpMidiNotes(static_cast<Tuning>(tuning),
                                                              p.harpKey, p.harpOctave, 50);
                const auto audio = sweep.render(0.002, p);
                matched &= measure(audio).safe();
                for (size_t i = 0; i < expected.size(); ++i)
                    matched &= sweep.telemetry.harpMidi[i].load() == expected[i];
            }
        }
    }
    const auto end = measure(sweep.render(0.08, p));
    results.row(matched && end.audible(), "Harp / 12 keys x 10 x 3", end);
}

void checkDrone(Results& results) {
    auto p = isolated();
    p.pluck = 0.0f;
    p.decay = 0.9f;
    p.drone = true;
    Rig rig;
    const auto bed = measure(rig.render(1.0, p), frames(0.45));
    const bool playing = rig.telemetry.droneActive.load() && rig.telemetry.activeVoices.load() == 2;
    p.drone = false;
    const auto tail = measure(rig.render(1.8, p), frames(1.65));
    results.row(bed.audible() && playing && ! rig.telemetry.droneActive.load()
                    && rig.telemetry.activeVoices.load() == 0 && tail.valid && tail.peak < 1.0e-5,
                "Drone / automatic fifth", bed, "released " + std::to_string(tail.peak));

    Rig captured;
    p.bow = 0.56f;
    captured.queue.push({ Command::Type::NoteOn, 53, 0.65f });
    captured.render(0.12, p);
    p.drone = true;
    captured.render(0.1, p);
    captured.queue.push({ Command::Type::NoteOff, 53, 0.0f });
    Score overlay;
    overlay.note(0.042, 65, 0.8f, 0.21);
    const auto sustained = measure(captured.render(1.95, p, overlay), frames(1.6));
    const auto& t = captured.telemetry;
    const bool held = t.droneActive.load() && t.activeVoices.load() == 1
                   && std::abs(t.voiceMidi[0].load() - 53.0f) < 0.01f;
    p.drone = false;
    captured.render(1.9, p);
    results.row(held && sustained.audible() && t.activeVoices.load() == 0, "Drone / held + overlay", sustained);
}

void checkEvents(Results& results) {
    auto p = isolated();
    p.bow = 0.73f;
    p.decay = 0.78f;
    Rig small, large;
    Score score;
    score.midi.addEvent(Midi::noteOn(1, 60, 0.68f), 131);
    score.event(0.15, Midi::controllerEvent(1, 64, 127));
    score.event(0.18, Midi::noteOff(1, 60));
    score.event(0.20, Midi::controllerEvent(1, 1, 98));
    score.event(0.22, Midi::aftertouchChange(1, 60, 73));
    score.event(0.23, Midi::channelPressureChange(1, 85));
    score.event(0.27, Midi::pitchWheel(1, 16383));
    const auto a = small.render(0.84, p, score, 37);
    const auto b = large.render(0.84, p, score, 1024);
    const double residual = difference(a, b);
    const bool timing = measure(a, 0, 131).peak < 1.0e-9 && measure(a, 131, 171).peak > 0.001;
    const bool expressive = small.telemetry.modWheel.load() > 0.75f
                         && std::abs(small.telemetry.voiceMidi[0].load() - 62.0f) < 0.01f
                         && small.telemetry.bowActivity.load() > 0.5f;
    Score pedalUp;
    pedalUp.event(0.035, Midi::controllerEvent(1, 64, 0));
    const auto lifted = measure(small.render(1.5, p, pedalUp), frames(1.4));
    results.row(timing && expressive && residual < 1.0e-7 && measure(a).audible()
                    && lifted.valid && lifted.peak < 1.0e-5 && small.telemetry.activeVoices.load() == 0,
                "MIDI / 37 vs 1024 samples", measure(a), "difference " + std::to_string(residual));

    Rig audition;
    auto modal = p;
    modal.harpKey = 7;
    modal.harpTuning = static_cast<int>(Tuning::Mixolydian);
    modal.harpOctave = 1;
    audition.queue.push({ Command::Type::TriggerAudition, 0, 0.0f });
    const auto chord = measure(audition.render(1.4, modal));
    const int count = audition.telemetry.activeVoices.load();
    const auto notes = skein::getHarpMidiNotes(Tuning::Mixolydian, 7, 1);
    bool inTune = true, flatSeven = false;
    for (size_t i = 0; i < 5; ++i) {
        const int pitch = static_cast<int>(std::lround(audition.telemetry.voiceMidi[i].load()));
        inTune &= std::find(notes.begin(), notes.end(), pitch) != notes.end();
        flatSeven |= pitch == 77; // F5
    }
    audition.render(3.5, modal);
    results.row(chord.audible() && count == 5 && inTune && flatSeven
                && audition.telemetry.activeVoices.load() == 0, "UI / modal audition + release", chord);

    Rig crowded;
    crowded.engine.enqueue(crowded.queue, { Command::Type::NoteOn, 57, 0.66f });
    const auto held = measure(crowded.render(0.35, p));
    for (int i = 0; i < 63; ++i)
        crowded.engine.enqueue(crowded.queue, { Command::Type::StrumHarpString, 3, 0.0f });
    crowded.engine.enqueue(crowded.queue, { Command::Type::NoteOff, 57, 0.0f });
    const auto afterRelease = measure(crowded.render(1.5, p), frames(1.4));
    results.row(held.audible() && afterRelease.valid && afterRelease.peak < 1.0e-5
                    && crowded.telemetry.activeVoices.load() == 0, "UI / full queue release", held);

    Rig mono;
    Audio buffer(1, frames(0.5));
    mono.engine.processBlock(buffer, score.midi, p, mono.queue, mono.telemetry);
    const auto monoStats = measure(buffer);
    results.row(monoStats.audible() && std::abs(monoStats.peak - mono.telemetry.outPeakL.load()) < 1.0e-6
                    && std::abs(monoStats.peak - mono.telemetry.outPeakR.load()) < 1.0e-6,
                "Mono / meter agreement", monoStats);

    for (const int rate : { 44100, 48000, 96000 }) {
        Rig stress(rate);
        Params loud;
        loud.bow = loud.strike = loud.pluck = loud.age = loud.brightness = loud.space = loud.sympathy = 1.0f;
        loud.decay = 12.0f;
        loud.outputDb = 6.0f;
        loud.attack = 0.002f;
        loud.material = 1.0f;
        Score keys;
        for (int i = 0; i < 32; ++i)
            keys.midi.addEvent(Midi::noteOn(1, i < 24 ? 38 + i : 96 + i, 1.0f), 131 * i);
        keys.midi.addEvent(Midi::controllerEvent(1, 1, 127), 151);
        keys.midi.addEvent(Midi::channelPressureChange(1, 127), 619);
        keys.midi.addEvent(Midi::pitchWheel(1, 16383), 1291);
        const auto stressAudio = measure(stress.render(0.66, loud, keys));
        const int polyphony = stress.telemetry.activeVoices.load();
        Score panic;
        panic.midi.addEvent(Midi::allSoundOff(1), 93);
        const auto cut = measure(stress.render(0.32, loud, panic), 93);
        results.row(stressAudio.audible() && polyphony == skein::kMaxVoices && cut.valid && cut.peak < 1.0e-9,
                    "Overload / " + std::to_string(rate) + " Hz", stressAudio, "panic peak " + std::to_string(cut.peak));
    }

    Rig invalid;
    p.age = std::numeric_limits<float>::quiet_NaN();
    p.decay = std::numeric_limits<float>::infinity();
    p.outputDb = -std::numeric_limits<float>::infinity();
    const auto sanitised = measure(invalid.render(0.6, p, score));
    results.row(sanitised.audible(), "Invalid parameter recovery", sanitised);
}

// Original short studies. A small rubato between hands keeps the percussive
// presets articulate. The slower instruments get room to lean into the bow.
Score study(size_t index) {
    Score s;
    s.swell(0.03, 1.77, 3.52, 73);
    s.swell(3.59, 5.37, 7.31, 101);
    switch (index) {
        case 0:
            s.note(0.08, 48, 0.53f, 2.92);
            s.note(0.32, 55, 0.48f, 2.48);
            s.note(0.73, 62, 0.68f, 0.96);
            s.note(1.64, 63, 0.74f, 0.66);
            s.note(2.28, 67, 0.59f, 1.20);
            s.note(3.17, 46, 0.63f, 1.47);
            s.note(3.49, 65, 0.62f, 0.55);
            s.note(3.99, 62, 0.53f, 0.71);
            s.note(4.73, 43, 0.62f, 2.04);
            s.note(4.98, 58, 0.65f, 1.82);
            s.note(5.47, 60, 0.74f, 1.65);
            s.event(5.61, Midi::channelPressureChange(1, 53));
            s.event(6.26, Midi::channelPressureChange(1, 17));
            s.event(6.67, Midi::channelPressureChange(1, 0));
            break;
        case 1:
            s.event(0.02, Midi::controllerEvent(1, 64, 127));
            s.note(0.11, 38, 0.62f, 0.35);
            s.note(0.19, 57, 0.58f, 0.45);
            s.note(0.23, 64, 0.68f, 0.56);
            s.note(0.89, 69, 0.77f, 0.37);
            s.note(1.37, 66, 0.52f, 0.39);
            s.note(1.73, 62, 0.47f, 0.50);
            s.event(2.16, Midi::controllerEvent(1, 64, 0));
            s.note(2.22, 47, 0.67f, 1.18);
            s.note(2.32, 57, 0.57f, 1.14);
            s.note(2.36, 61, 0.58f, 0.95);
            s.note(2.94, 66, 0.72f, 0.56);
            s.note(3.69, 43, 0.62f, 1.57);
            s.note(3.82, 59, 0.70f, 0.85);
            s.note(4.33, 62, 0.61f, 0.60);
            s.note(4.68, 69, 0.72f, 0.76);
            s.note(5.25, 67, 0.48f, 0.36);
            s.note(5.67, 50, 0.59f, 1.04);
            s.note(5.76, 57, 0.47f, 0.98);
            s.note(5.80, 66, 0.62f, 1.18);
            s.note(6.51, 64, 0.44f, 0.90);
            break;
        case 2:
            s.note(0.07, 38, 0.72f, 3.08);
            s.note(0.29, 57, 0.55f, 1.71);
            s.note(0.51, 62, 0.76f, 1.25);
            s.note(0.86, 64, 0.61f, 1.55);
            s.note(1.47, 69, 0.79f, 0.88);
            s.note(1.96, 66, 0.58f, 1.12);
            s.note(2.21, 57, 0.43f, 0.83);
            s.note(2.47, 62, 0.62f, 0.66);
            s.note(3.26, 43, 0.69f, 1.81);
            s.note(3.66, 59, 0.57f, 1.22);
            s.note(3.91, 62, 0.65f, 1.32);
            s.note(4.16, 69, 0.71f, 1.23);
            s.note(4.43, 74, 0.60f, 0.85);
            s.note(5.14, 71, 0.52f, 0.74);
            s.note(5.59, 38, 0.65f, 1.22);
            s.note(5.82, 57, 0.53f, 1.09);
            s.note(5.91, 64, 0.66f, 1.09);
            s.note(6.03, 69, 0.54f, 1.01);
            break;
        case 3:
            s.note(0.03, 50, 0.49f, 5.38);
            s.note(0.73, 69, 0.49f, 2.87);
            s.note(1.54, 64, 0.62f, 2.64);
            s.note(2.54, 73, 0.52f, 2.16);
            s.note(3.88, 59, 0.58f, 2.40);
            s.note(4.47, 66, 0.47f, 2.03);
            s.note(5.19, 74, 0.43f, 1.92);
            break;
        default:
            s.note(0.12, 36, 0.77f, 2.51);
            s.note(0.86, 55, 0.56f, 1.92);
            s.note(1.42, 62, 0.71f, 1.35);
            s.note(2.04, 63, 0.43f, 0.79);
            s.note(2.97, 43, 0.72f, 1.94);
            s.note(3.40, 58, 0.48f, 1.78);
            s.note(3.91, 65, 0.66f, 1.21);
            s.note(4.76, 62, 0.61f, 1.13);
            s.note(5.51, 36, 0.68f, 1.12);
            s.note(5.76, 55, 0.48f, 0.95);
            s.note(6.09, 67, 0.41f, 0.90);
            break;
    }
    return s;
}

bool writeWave(const juce::File& path, const Audio& audio) {
    juce::WavAudioFormat format;
    auto stream = path.createOutputStream();
    if (! stream || ! stream->openedOk()) return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        format.createWriterFor(stream.get(), sampleRate, 2u, 24, {}, 0));
    if (! writer) return false;
    stream.release(); // A successful JUCE writer owns the stream.
    if (! writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()) || ! writer->flush())
        return false;
    writer.reset();

    auto input = path.createInputStream();
    if (! input) return false;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(input.release(), true));
    return reader && reader->numChannels == 2 && reader->bitsPerSample == 24
        && std::abs(reader->sampleRate - sampleRate) < 0.1 && reader->lengthInSamples == audio.getNumSamples();
}

void demos(Results& results, const juce::File& directory) {
    const auto& presets = skein::getFactoryPresets();
    if (presets.size() < 5) {
        std::cerr << "Need five factory presets to render the studies.\n";
        ++results.failures;
        return;
    }
    const auto created = directory.createDirectory();
    if (created.failed()) {
        std::cerr << "Cannot create output directory. " << created.getErrorMessage() << '\n';
        ++results.failures;
        return;
    }
    std::cout << "\n48 kHz / 24-bit / stereo\n";
    for (size_t i = 0; i < 5; ++i) {
        Rig rig;
        auto audio = rig.render(9.75, presets[i].params, study(i));
        const auto stats = measure(audio);
        const int fade = frames(0.20);
        audio.applyGainRamp(audio.getNumSamples() - fade, fade, 1.0f, 0.0f);
        const auto name = juce::File::createLegalFileName(
            "0" + juce::String(static_cast<int>(i + 1)) + " - " + juce::String::fromUTF8(presets[i].name.c_str()));
        const auto path = directory.getNonexistentChildFile(name, ".wav");
        const bool ok = stats.audible() && writeWave(path, audio);
        results.row(ok, presets[i].name, stats, path.getFullPathName().toStdString());
    }
}

} // namespace

int main(int argc, char** argv) {
    const auto usage = "Usage: skein_render [--out <dir>]\n";
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    if (argc != 1 && (argc != 3 || std::string_view(argv[1]) != "--out" || *argv[2] == '\0')) {
        std::cerr << usage;
        return 2;
    }
    const auto path = juce::String::fromUTF8(argc == 3 ? argv[2] : "demos");
    const auto directory = juce::File::getCurrentWorkingDirectory().getChildFile(path);
    Results results;
    checkPresets(results);
    checkMaterials(results);
    checkHarp(results);
    checkDrone(results);
    checkEvents(results);
    demos(results, directory);
    std::cout << "\n" << (results.failures == 0 ? "PASS" : "FAIL")
              << " / " << results.failures << " failed checks or renders\n";
    return results.failures == 0 ? 0 : 1;
}
