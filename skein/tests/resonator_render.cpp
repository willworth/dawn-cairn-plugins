#include "ResonatorEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <string>
#include <string_view>

namespace {

using Audio = juce::AudioBuffer<float>;
using Params = skein::ResonatorParamSnapshot;
using Midi = juce::MidiMessage;
using Command = skein::UiAudioCommand;
using Tuning = skein::HarpTuning;
constexpr int sampleRate = 48000;
constexpr int shadow = static_cast<int>(Tuning::Shadow);
constexpr double tau = 2.0 * std::numbers::pi;

int frames(double seconds, int rate = sampleRate) {
    return static_cast<int>(std::lround(seconds * rate));
}

double frequency(int note) {
    return 440.0 * std::exp2((note - 69) / 12.0);
}

Audio silence(double seconds, int rate = sampleRate, int channels = 2) {
    Audio data(channels, frames(seconds, rate));
    data.clear();
    return data;
}

Audio tone(double hz, double seconds, bool guitar = false, int rate = sampleRate, int channels = 2) {
    auto signal = silence(seconds, rate, channels);
    const int count = signal.getNumSamples();
    for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double phase = tau * hz * t;
        const double edge = std::min({ 1.0, t * 280.0, 180.0 * (count - i) / rate });
        double x = 0.21 * std::sin(phase);
        if (guitar)
            x = std::exp(-1.4 * t) * (0.13 * std::sin(phase) + 0.18 * std::sin(2.001 * phase)
              + 0.081 * std::sin(3.005 * phase + 0.3) + 0.048 * std::sin(4.012 * phase));
        for (int ch = 0; ch < channels; ++ch)
            signal.setSample(ch, i, static_cast<float>(x * edge * (ch == 0 ? 1.0 : 0.84)));
    }
    return signal;
}

struct Rig {
    skein::ResonatorEngine engine;
    skein::SkeinTelemetry telemetry;
    skein::LockFreeCommandQueue<64> queue;
    skein::ResonatorEngine::Meters meters;

    explicit Rig(int rate = sampleRate) {
        engine.prepare(rate);
        telemetry.reset();
    }

    // Only the test harness allocates. The engine receives a non-owning
    // slice and the same sample-relative MIDI positions a DAW would send.
    void process(Audio& data, const Params& p, int start, int count, int blockSize = 257,
                 int inputs = 2, const juce::MidiBuffer& midi = {}) {
        juce::MidiBuffer blockMidi;
        for (int pos = start; pos < start + count; pos += blockSize) {
            const int n = std::min(blockSize, start + count - pos);
            Audio block(data.getArrayOfWritePointers(), data.getNumChannels(), pos, n);
            blockMidi.clear();
            blockMidi.addEvents(midi, pos, n, -pos);
            meters = engine.processBlock(block, inputs, blockMidi, p, queue, telemetry);
        }
    }

    Audio render(Audio data, const Params& p, int blockSize = 257, int inputs = 2,
                 const juce::MidiBuffer& midi = {}) {
        process(data, p, 0, data.getNumSamples(), blockSize, inputs, midi);
        return data;
    }

    void strum(int stringIndex, float velocity = 0.8f) {
        engine.enqueue(queue, { Command::Type::StrumHarpString, stringIndex, velocity });
    }

    void catchFreeze() {
        engine.enqueue(queue, { Command::Type::CatchFreeze, 0, 0.0f });
    }
};

struct Stats {
    double rms = 0.0, peak = 0.0;
    bool valid = true;
    bool safe() const { return valid && peak < 0.94; }
    bool audible() const { return safe() && rms > 0.0002 && peak > 0.001; }
};

Stats measure(const Audio& data, int first = 0, int end = -1) {
    if (end < 0) end = data.getNumSamples();
    if (first < 0 || first >= end || end > data.getNumSamples()) return { 0.0, 0.0, false };
    Stats stats;
    for (int ch = 0; ch < data.getNumChannels(); ++ch) {
        for (int i = first; i < end; ++i) {
            const double x = data.getSample(ch, i);
            if (! std::isfinite(x)) return { 0.0, 0.0, false };
            stats.rms += x * x;
            stats.peak = std::max(stats.peak, std::abs(x));
        }
    }
    stats.rms = std::sqrt(stats.rms / ((end - first) * data.getNumChannels()));
    return stats;
}

double maxDifference(const Audio& a, const Audio& b, int end = -1) {
    if (end < 0) end = a.getNumSamples();
    double delta = 0.0;
    for (int ch = 0; ch < a.getNumChannels(); ++ch) {
        for (int i = 0; i < end; ++i) {
            const double error = a.getSample(ch, i) - b.getSample(ch, i);
            if (! std::isfinite(error)) return std::numeric_limits<double>::infinity();
            delta = std::max(delta, std::abs(error));
        }
    }
    return delta;
}

double maxStep(const Audio& data) {
    double jump = 0.0;
    for (int ch = 0; ch < data.getNumChannels(); ++ch)
        for (int i = 1; i < data.getNumSamples(); ++i)
            jump = std::max(jump, std::abs(static_cast<double>(data.getSample(ch, i))
                                         - data.getSample(ch, i - 1)));
    return jump;
}

// Hann-windowed amplitude, with enough resolution to separate the two
// neighbouring fourth partials of wood and wire.
double partial(const Audio& data, double hz) {
    double real = 0.0, imag = 0.0;
    const int count = data.getNumSamples();
    for (int i = 0; i < count; ++i) {
        const double x = data.getSample(0, i) * (0.5 - 0.5 * std::cos(tau * i / (count - 1)));
        real += x * std::cos(tau * hz * i / sampleRate);
        imag += x * std::sin(tau * hz * i / sampleRate);
    }
    return 4.0 * std::hypot(real, imag) / count;
}

struct Results {
    int checks = 0, failures = 0;

    void row(bool ok, const std::string& name, const Stats& stats, const std::string& extra = {}) {
        ++checks;
        if (! ok) ++failures;
        std::cout << (ok ? "PASS  " : "FAIL  ") << std::left << std::setw(34) << name
                  << std::right << std::fixed << std::setprecision(6) << std::setw(12) << stats.peak
                  << std::setw(12) << stats.rms << "  " << (stats.valid ? extra : "non-finite sample")
                  << '\n';
    }
};

Params isolated() {
    Params p;
    p.body = p.age = p.space = 0.0f;
    p.mix = 1.0f;
    p.sympathy = 0.85f;
    p.decay = 2.4f;
    p.harpKey = 2;
    p.harpTuning = static_cast<int>(Tuning::OpenChord);
    return p;
}

void checkPresets(Results& results) {
    const auto& presets = skein::getResonatorFactoryPresets();
    std::cout << "      Preset / check                            Peak         RMS  Evidence\n";
    results.row(presets.size() == 16, "Factory bank", {}, std::to_string(presets.size()) + " presets");
    auto chord = tone(frequency(50), 0.92, true);
    for (int key : { 55, 57, 62 }) {
        const auto note = tone(frequency(key), 0.92);
        for (int ch = 0; ch < 2; ++ch)
            chord.addFrom(ch, 0, note, ch, 0, chord.getNumSamples(), 0.46f);
    }

    for (const auto& preset : presets) {
        Rig rig;
        const auto& p = preset.params;
        const auto playing = measure(rig.render(chord, p));
        // No dry signal survives this boundary. Measure the actual preset
        // blend, so a broken wet path can't pass on the input alone.
        const auto tail = rig.render(silence(p.freeze ? 2.5 : 2.0 + 1.55 * p.decay), p);
        const auto bloom = measure(tail, frames(0.005), frames(0.15));
        const auto late = measure(tail, tail.getNumSamples() - frames(0.30));
        const bool ring = p.freeze ? late.audible() : late.peak < 0.00020 && late.rms < 0.00004;
        results.row(playing.audible() && measure(tail).safe() && bloom.audible() && ring,
                    preset.name, playing, "wet RMS " + std::to_string(bloom.rms)
                    + (p.freeze ? "  held " : "  tail ") + std::to_string(late.rms));
    }
}

void checkHarp(Results& results) {
    const auto signal = tone(frequency(50), 0.72);
    Params p;
    Rig dry;
    p.mix = 0.0f;
    const auto bypass = dry.render(signal, p);
    const auto delta = maxDifference(signal, bypass);
    results.row(measure(bypass).safe() && delta < 1.0e-8, "Dry / stereo unity", measure(bypass),
                "max error " + std::to_string(delta));

    Rig closed, open, detuned;
    p = isolated();
    p.sympathy = 0.0f;
    const auto off = measure(closed.render(signal, p));
    p.sympathy = 0.85f;
    const auto on = measure(open.render(signal, p), frames(0.34));
    const auto neighbour = measure(detuned.render(tone(frequency(51), 0.72), p), frames(0.34));
    const float matched = open.telemetry.harpEnergy[2].load();
    const float other = open.telemetry.harpEnergy[3].load();
    results.row(off.safe() && off.peak < 1.0e-8 && on.audible() && matched > 0.1f,
                "Sympathy / 0 vs 0.85", on, "closed peak " + std::to_string(off.peak));
    results.row(on.audible() && neighbour.safe() && on.rms > 5.0 * neighbour.rms && matched > 5.0f * other,
                "Selectivity / D3 vs D#3", on, "off-key RMS " + std::to_string(neighbour.rms));

    Rig strum;
    p.sympathy = 0.0f;
    strum.strum(5);
    const auto pluck = measure(strum.render(silence(0.18), p));
    results.row(pluck.audible() && strum.telemetry.harpEnergy[5].load() > 0.05f
                && strum.telemetry.harpEnergy[4].load() < 1.0e-7f,
                "UI / isolated strum", pluck);
    for (int i = 0; i < 63; ++i) strum.strum(i % 12);
    strum.engine.enqueue(strum.queue, { Command::Type::AllNotesOff, 0, 0.0f });
    const auto stopped = measure(strum.render(silence(0.25), p));
    results.row(stopped.safe() && stopped.peak < 1.0e-8, "UI / panic with full queue", stopped);

    constexpr std::array<float, 4> axis { 0.0f, 0.33f, 0.67f, 1.0f };
    constexpr std::array<double, 4> ratios { 4.24, 4.0105, 2.32, 2.756 };
    constexpr std::array<const char*, 4> names { "Wood", "Wire", "Glass", "Stone" };
    p.decay = 5.0f;
    for (size_t i = 0; i < axis.size(); ++i) {
        Rig rig;
        p.material = axis[i];
        rig.strum(4);
        const auto audio = rig.render(silence(0.45), p);
        const double own = partial(audio, 220.0 * ratios[i]);
        double strongest = 0.0;
        for (size_t j = 0; j < axis.size(); ++j)
            if (i != j) strongest = std::max(strongest, partial(audio, 220.0 * ratios[j]));
        const double contrast = 20.0 * std::log10((own + 1.0e-12) / (strongest + 1.0e-12));
        results.row(measure(audio).audible() && own > 0.0005 && contrast > 18.0,
                    std::string("Partial / ") + names[i], measure(audio),
                    std::to_string(contrast) + " dB separation");
    }
}

void checkTunings(Results& results) {
    const auto c = skein::getHarpMidiNotes(Tuning::DiatonicMajor, 0);
    const auto g = skein::getHarpMidiNotes(Tuning::DiatonicMajor, 7);
    const auto mixolydian = skein::getHarpMidiNotes(Tuning::Mixolydian, 7);
    const auto response = [](Tuning tuning, int key, int note) {
        Rig rig;
        auto p = isolated();
        p.harpKey = key;
        p.harpTuning = static_cast<int>(tuning);
        return measure(rig.render(tone(frequency(note), 0.65), p), frames(0.30));
    };
    // Of the twelve physical strings, C has F3 and G has F#4.
    const auto fInC = response(Tuning::DiatonicMajor, 0, 53);
    const auto fInG = response(Tuning::DiatonicMajor, 7, 53);
    const auto sharpInC = response(Tuning::DiatonicMajor, 0, 66);
    const auto sharpInG = response(Tuning::DiatonicMajor, 7, 66);
    results.row(c == std::array { 36, 43, 48, 50, 52, 53, 55, 57, 59, 60, 64, 67 }
                && g == std::array { 43, 50, 55, 57, 59, 60, 62, 64, 66, 67, 71, 74 }
                && fInC.audible() && fInG.safe() && fInC.rms > 5.0 * fInG.rms
                && sharpInG.audible() && sharpInC.safe() && sharpInG.rms > 5.0 * sharpInC.rms,
                "Major / C vs G", fInC, "F#4 in G " + std::to_string(sharpInG.rms));

    const auto flat = response(Tuning::Mixolydian, 7, 65);
    const auto natural = response(Tuning::DiatonicMajor, 7, 65);
    const auto sharp = response(Tuning::Mixolydian, 7, 66);
    auto expected = g;
    expected[8] = 65;
    results.row(mixolydian == expected && flat.audible() && natural.safe() && sharp.safe()
                && flat.rms > 5.0 * natural.rms && sharpInG.rms > 5.0 * sharp.rms,
                "G Mixolydian / flat seventh", flat, "F4 in major " + std::to_string(natural.rms));

    Rig rig;
    auto p = isolated();
    p.harpKey = 7;
    p.harpTuning = static_cast<int>(Tuning::DiatonicMajor);
    for (const int octave : { -1, 0, 1 }) {
        p.harpOctave = octave;
        const auto notes = skein::getHarpMidiNotes(Tuning::DiatonicMajor, 7, octave);
        const auto transition = rig.render(silence(0.06), p);
        rig.strum(0);
        const auto pluck = rig.render(silence(0.52), p);
        bool matches = true;
        for (size_t i = 0; i < g.size(); ++i)
            matches &= notes[i] == g[i] + 12 * octave && rig.telemetry.harpMidi[i].load() == notes[i];
        const auto root = frequency(43 + 12 * octave);
        const auto fundamental = partial(pluck, root);
        results.row(matches && measure(transition).safe() && maxStep(transition) < 0.025
                    && measure(pluck).audible() && fundamental > 0.01
                    && fundamental > 10.0 * partial(pluck, root / 2.0),
                    "Harp octave / " + std::to_string(octave), measure(pluck),
                    std::to_string(root) + " Hz");
    }
}

void checkShadow(Results& results) {
    auto p = isolated();
    p.harpTuning = shadow;
    for (const int key : { 40, 50, 57, 75 }) {
        for (const bool guitar : { false, true }) {
            Rig rig;
            const auto audio = measure(rig.render(tone(frequency(key), 0.46, guitar), p));
            const auto& m = rig.meters;
            results.row(audio.safe() && std::abs(m.trackedMidiNote - key) <= 1 && m.trackedConfidence > 0.84f,
                        std::string(guitar ? "YIN / guitar " : "YIN / sine ") + std::to_string(key), audio,
                        "note " + std::to_string(m.trackedMidiNote) + "  confidence "
                        + std::to_string(m.trackedConfidence));
        }
    }
    for (const double hz : { 75.0, 650.0 }) {
        Rig edge;
        const auto audio = measure(edge.render(tone(hz, 0.43), p));
        const double key = 69.0 + 12.0 * std::log2(hz / 440.0);
        results.row(audio.safe() && std::abs(edge.meters.trackedMidiNote - key) <= 0.5
                    && edge.meters.trackedConfidence > 0.8f,
                    "YIN / " + std::to_string(static_cast<int>(hz)) + " Hz boundary", audio);
    }

    Rig rig;
    const auto first = measure(rig.render(tone(146.83, 0.38, true), p));
    const bool d = rig.telemetry.harpMidi[0].load() == 50;
    const auto second = measure(rig.render(tone(220.0, 0.42), p));
    const bool a = rig.telemetry.harpMidi[0].load() == 45 && rig.meters.trackedMidiNote == 57;
    rig.render(silence(0.25), p);
    results.row(first.audible() && second.audible() && d && a && rig.meters.trackedConfidence < 0.05f
                && rig.telemetry.harpMidi[0].load() == 45, "Shadow / D3, A3, silence", second);

    const auto holdKey = [&rig, &p](const Midi& message) {
        juce::MidiBuffer midi;
        midi.addEvent(message, 37);
        rig.render(tone(220.0, 0.15), p, 67, 2, midi);
        return rig.telemetry.harpMidi[0].load();
    };
    const int low = holdKey(Midi::noteOn(1, 41, 0.8f));
    const int high = holdKey(Midi::noteOn(2, 60, 0.8f));
    const int back = holdKey(Midi::noteOff(2, 60));
    const int automatic = holdKey(Midi::noteOff(1, 41));
    results.row(low == 41 && high == 48 && back == 41 && automatic == 45,
                "Shadow / MIDI priority and return", second);

    Rig small, large;
    juce::MidiBuffer midi;
    for (int i = 0; i < 10; ++i) {
        const int time = 9231 + 1179 * i;
        midi.addEvent(Midi::noteOn(1, 43 + i, 0.9f), time);
        midi.addEvent(Midi::noteOff(1, 43 + i), time + 1047);
    }
    const auto source = tone(146.83, 0.86);
    const auto shortBlocks = small.render(source, p, 37, 2, midi);
    const auto longBlocks = large.render(source, p, 1024, 2, midi);
    const auto delta = maxDifference(shortBlocks, longBlocks);
    const auto jump = maxStep(shortBlocks);
    results.row(measure(shortBlocks).audible() && delta < 1.0e-8 && jump < 0.025,
                "Retuning / 37 vs 1024 samples", measure(shortBlocks),
                "max error " + std::to_string(delta) + "  step " + std::to_string(jump));
}

void checkFreeze(Results& results) {
    auto p = isolated();
    p.harpTuning = shadow;
    p.decay = 0.95f;
    Rig rig;
    const auto played = measure(rig.render(tone(146.83, 0.66), p));
    p.freeze = true;
    const auto capture = measure(rig.render(silence(0.43), p), frames(0.08));
    juce::MidiBuffer midi;
    midi.addEvent(Midi::noteOn(1, 43, 0.8f), 1201);
    midi.addEvent(Midi::noteOff(1, 43), frames(0.76));
    const auto overlaid = rig.render(tone(220.0, 1.1), p, 127, 2, midi);
    const bool pinned = rig.telemetry.droneActive.load() && rig.telemetry.harpMidi[0].load() == 50
                     && rig.meters.trackedMidiNote == 57;
    const auto pad = rig.render(silence(6.0), p);
    const auto held = measure(pad, frames(5.5));
    const double ratio = held.rms / std::max(1.0e-10, capture.rms);
    results.row(played.audible() && capture.audible() && pinned && measure(overlaid).safe()
                && measure(pad).safe() && held.audible() && ratio > 0.80 && ratio < 1.20
                && partial(overlaid, 146.83) > 10.0 * partial(overlaid, 220.0),
                "Freeze / sustained, pitch pinned", held, "late/early " + std::to_string(ratio));
    p.freeze = false;
    const auto release = rig.render(silence(1.9), p);
    const auto overlap = measure(release, frames(0.06), frames(0.12));
    const auto tail = measure(release, frames(1.65));
    results.row(! rig.telemetry.droneActive.load() && rig.telemetry.harpMidi[0].load() == 45
                && measure(release).safe() && overlap.rms > 0.25 * held.rms && tail.peak < 1.0e-5,
                "Freeze / release and retune", overlap, "tail " + std::to_string(tail.peak));

    // Keep the key fixed to distinguish a decaying release from simply
    // discarding the old bank on a root change.
    Rig fixed;
    p.harpTuning = static_cast<int>(Tuning::OpenChord);
    p.freeze = true;
    fixed.render(silence(0.55), p);
    fixed.render(tone(146.83, 0.73), p);
    const auto armed = measure(fixed.render(silence(1.5), p), frames(1.2));
    p.freeze = false;
    const auto ring = fixed.render(silence(1.8), p);
    const auto near = measure(ring, frames(0.04), frames(0.09));
    const auto far = measure(ring, frames(1.6));
    results.row(armed.audible() && measure(ring).safe() && near.rms > 0.30 * armed.rms
                && near.rms < 0.95 * armed.rms && far.peak < 0.00002,
                "Freeze / armed start and decay", armed, "released " + std::to_string(far.peak));
}

void checkCatch(Results& results) {
    auto p = isolated();
    p.harpKey = 7;
    p.harpTuning = static_cast<int>(Tuning::DiatonicMajor);
    const auto triad = [](std::array<int, 3> keys) {
        auto chord = silence(0.65);
        for (const int key : keys) {
            const auto note = tone(frequency(key), 0.65);
            for (int ch = 0; ch < 2; ++ch)
                chord.addFrom(ch, 0, note, ch, 0, chord.getNumSamples(), 0.32f);
        }
        return chord;
    };

    Rig rig;
    rig.render(triad({ 50, 57, 66 }), p);
    p.freeze = true;
    const auto before = rig.render(silence(0.50), p);
    rig.catchFreeze();
    const auto change = rig.render(triad({ 55, 59, 62 }), p);
    const auto after = rig.render(silence(0.75), p);
    const auto late = measure(rig.render(silence(1.50), p), frames(1.0));
    const auto held = measure(after);
    const auto transition = measure(change);
    const double d = partial(before, frequency(50)), g = partial(after, frequency(55));
    results.row(rig.telemetry.droneActive.load() && measure(before).audible() && held.audible()
                && d > 0.01 && g > 0.01 && partial(after, frequency(59)) > 0.01
                && partial(after, frequency(50)) < d * 0.1 && partial(before, frequency(55)) < g * 0.1
                && late.safe() && late.rms > 0.65 * held.rms && late.rms < 1.35 * held.rms,
                "Catch / frozen D to G", held, "late RMS " + std::to_string(late.rms));

    double jump = maxStep(change);
    for (int ch = 0; ch < 2; ++ch)
        jump = std::max(jump, std::abs(static_cast<double>(change.getSample(ch, 0))
                            - before.getSample(ch, before.getNumSamples() - 1)));
    double floorRms = transition.rms;
    for (int i = 0; i < frames(0.32); i += frames(0.02))
        floorRms = std::min(floorRms, measure(change, i, i + frames(0.02)).rms);
    results.row(transition.safe() && transition.peak < 0.8 && jump < 0.025
                && floorRms > 0.15 * std::min(measure(before).rms, held.rms),
                "Catch / continuous overlap", transition,
                "step " + std::to_string(jump) + "  min RMS " + std::to_string(floorRms));

    // A missed downbeat should neither erase the pad nor leave the next
    // phrase armed for capture indefinitely. Check B3 (no lower octave string
    // shares its fundamental, avoiding slow sympathetic octave beating on G3).
    const double b3 = partial(after, frequency(59));
    rig.catchFreeze();
    const auto rest = measure(rig.render(silence(0.45), p), frames(0.32));
    const auto overlay = rig.render(triad({ 50, 57, 66 }), p);
    const double ob3 = partial(overlay, frequency(59)), od = partial(overlay, frequency(50));
    results.row(rest.audible() && measure(overlay).safe() && ob3 > 0.6 * b3
                && od < d * 0.1, "Catch / silent tap expires", rest,
                "B3 " + std::to_string(ob3) + "/" + std::to_string(b3) + " D3 " + std::to_string(od));
}

void checkPedal(Results& results) {
    auto p = isolated();
    p.decay = 0.95f;
    Rig rig;
    juce::MidiBuffer pedal;
    pedal.addEvent(Midi::controllerEvent(1, 64, 64), frames(0.44) + 37);
    rig.render(tone(frequency(50), 0.60), p, 127, 2, pedal);
    const auto held = rig.render(silence(1.2), p);
    const bool lit = rig.telemetry.droneActive.load();
    pedal.clear();
    pedal.addEvent(Midi::controllerEvent(1, 64, 63), 49);
    pedal.addEvent(Midi::controllerEvent(1, 64, 127), frames(0.58));
    rig.render(tone(frequency(57), 0.65), p, 127, 2, pedal);
    const auto replaced = rig.render(silence(1.2), p);
    results.row(lit && rig.telemetry.droneActive.load() && measure(held).audible()
                && measure(replaced).audible() && partial(held, frequency(50)) > 0.02
                && partial(replaced, frequency(57)) > 10.0 * partial(replaced, frequency(50)),
                "CC64 / press, lift, press", measure(replaced));
    pedal.clear();
    pedal.addEvent(Midi::controllerEvent(1, 64, 0), 123);
    const auto tail = rig.render(silence(1.8), p, 257, 2, pedal);
    const auto released = measure(tail, frames(1.6));
    results.row(! rig.telemetry.droneActive.load() && measure(tail).safe() && released.peak < 0.00002
                && measure(tail, 0, frames(0.05)).audible() && maxStep(tail) < 0.04,
                "CC64 / release and decay", released);

    // At the same sample the footswitch and button must open the same
    // window. Further pressure and pedal-up must leave the UI latch intact.
    Rig hand, foot;
    p.harpTuning = shadow;
    const auto first = tone(frequency(50), 0.55);
    hand.render(first, p);
    foot.render(first, p);
    p.freeze = true;
    hand.render(silence(0.25), p);
    foot.render(silence(0.25), p);
    constexpr int offset = 137;
    auto manual = tone(frequency(57), 0.67);
    pedal.clear();
    pedal.addEvent(Midi::controllerEvent(2, 64, 64), offset);
    pedal.addEvent(Midi::controllerEvent(2, 64, 101), frames(0.36));
    pedal.addEvent(Midi::controllerEvent(2, 64, 0), frames(0.47));
    const auto automatic = foot.render(manual, p, 1024, 2, pedal);
    hand.process(manual, p, 0, offset, 37);
    hand.catchFreeze();
    hand.process(manual, p, offset, manual.getNumSamples() - offset, 37);
    const auto delta = maxDifference(manual, automatic);
    const auto locked = foot.render(tone(frequency(50), 0.7), p);
    results.row(delta < 1.0e-8 && measure(automatic).safe() && measure(locked).audible()
                && foot.telemetry.droneActive.load() && foot.telemetry.harpMidi[0].load() == 45
                && foot.meters.trackedMidiNote == 50 && partial(locked, 220.0) > 10.0 * partial(locked, 146.83),
                "CC64 / latched Shadow Catch", measure(locked), "UI error " + std::to_string(delta));
}

void checkSafety(Results& results) {
    for (const int rate : { 44100, 48000, 96000 }) {
        for (const auto& layout : { std::array{ 1, 1 }, std::array{ 1, 2 }, std::array{ 2, 2 } }) {
            const auto [inputs, outputs] = layout;
            Rig rig(rate);
            auto signal = tone(146.83, 0.43, true, rate, outputs);
            if (inputs != outputs)
                for (int i = 0; i < signal.getNumSamples(); ++i)
                    signal.setSample(1, i, std::numeric_limits<float>::quiet_NaN());
            auto p = isolated();
            p.harpTuning = shadow;
            const auto audio = rig.render(signal, p, signal.getNumSamples(), inputs);
            const auto stats = measure(audio);
            const auto& t = rig.telemetry;
            const double peak = std::max(t.outPeakL.load(), t.outPeakR.load());
            const bool meters = std::abs(stats.peak - peak) < 1.0e-6 && rig.meters.inPeakL > 0.1f
                && rig.meters.inPeakR > 0.1f && t.bowActivity.load() > 0.01f
                && std::any_of(t.scope.begin(), t.scope.end(), [](const auto& x) { return std::abs(x.load()) > 0.001f; });
            double width = 0.0;
            if (outputs == 2)
                for (int i = 0; i < audio.getNumSamples(); ++i)
                    width += std::abs(audio.getSample(0, i) - audio.getSample(1, i));
            results.row(stats.audible() && meters && rig.meters.trackedMidiNote == 50
                        && rig.meters.trackedConfidence > 0.8f && (outputs == 1 || width > 1.0),
                        std::to_string(inputs) + " in / " + std::to_string(outputs) + " out / "
                        + std::to_string(rate) + " Hz", stats);
        }

        Rig stress(rate);
        Params p;
        p.sensitivity = p.age = p.space = p.sympathy = p.brightness = p.body = 1.0f;
        p.material = 1.0f;
        p.decay = 14.0f;
        p.outputDb = 6.0f;
        p.mix = 0.48f;
        auto hot = tone(146.83, 1.15, true, rate);
        const auto upper = tone(220.0, 1.15, true, rate);
        for (int ch = 0; ch < 2; ++ch) hot.addFrom(ch, 0, upper, ch, 0, hot.getNumSamples());
        hot.applyGain(14.0f);
        const auto loud = measure(stress.render(hot, p));
        p.freeze = true;
        const auto sustained = measure(stress.render(hot, p));
        stress.catchFreeze();
        const auto caught = measure(stress.render(hot, p));
        results.row(loud.safe() && sustained.safe() && caught.safe() && loud.peak > 0.90
                    && std::max({ loud.peak, sustained.peak, caught.peak }) <= 0.935001,
                    "Hot chord + Catch / " + std::to_string(rate) + " Hz", loud);
    }

    Rig invalid;
    Params p;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    p.age = p.brightness = p.material = p.sensitivity = p.mix = p.sympathy = nan;
    p.decay = p.space = inf;
    p.outputDb = p.body = -inf;
    p.harpTuning = std::numeric_limits<int>::max();
    auto damaged = tone(220.0, 0.20);
    damaged.setSample(0, 3, nan);
    damaged.setSample(1, 400, inf);
    damaged.setSample(0, 1920, -inf);
    invalid.strum(5, nan);
    const auto sanitised = measure(invalid.render(damaged, p));
    const auto recovered = measure(invalid.render(tone(146.83, 0.5), isolated()), frames(0.20));
    results.row(sanitised.safe() && recovered.audible() && invalid.meters.trackedMidiNote == 50,
                "Non-finite input and automation", recovered);
}

// Original dry sources for the A/B studies. Keep their acoustics separate
// from the effect so no sympathetic modes are baked into the reference.
struct Noise {
    uint32_t state = 0x4f9123a7u;
    double next() {
        state = 1664525u * state + 1013904223u;
        return static_cast<double>(state) / 2147483648.0 - 1.0;
    }
};

double smooth(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

void guitarNote(Audio& audio, Noise& noise, double start, int key, double strength, double position) {
    const int first = frames(start);
    const double root = frequency(key);
    const double duration = 1.88 + 0.52 * strength;
    const int count = std::min(frames(duration), audio.getNumSamples() - first);
    double previous = 0.0;
    for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        // A sharp initial pitch settling into the string, a moving pick
        // notch, and short-lived upper harmonics from string stiffness.
        const double phase = tau * root * (t + 0.00026 * (1.0 - std::exp(-31.0 * t)));
        double x = 0.0;
        for (int n = 1; n <= 14; ++n) {
            const double shape = std::sin(0.5 * tau * n * position) / std::pow(n, 1.22);
            const double length = std::exp(-t * (1.31 + 0.21 * n + 0.073 * n * n));
            const double ratio = n * std::sqrt(1.0 + 0.000081 * (n * n - 1));
            x += shape * length * std::sin(phase * ratio + 0.21 * n);
        }
        const double grain = noise.next();
        x += 0.095 * (grain - previous) * std::exp(-240.0 * t);
        previous = grain;
        x += (0.14 * std::sin(tau * 103.0 * t) + 0.09 * std::sin(tau * 202.0 * t)) * std::exp(-27.0 * t);
        x *= 0.42 * strength * smooth(1150.0 * t) * smooth((duration - t) / 0.16);
        const double pan = 0.008 * (key - 54);
        audio.addSample(0, first + i, static_cast<float>(x * (1.0 - pan)));
        audio.addSample(1, first + i, static_cast<float>(x * (1.0 + pan)));
    }
}

void sustainedNote(Audio& audio, Noise& noise, double start, double length,
                   int key, double strength, bool vocal) {
    const int first = frames(start);
    const int count = std::min(frames(length), audio.getNumSamples() - first);
    const double root = frequency(key);
    double phase = 0.0, breath = 0.0;
    for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const double u = t / length;
        const double wobble = std::sin(tau * (5.0 * t + 0.14 * u * u) + 0.71 * key);
        const double cents = (vocal ? 13.0 : 17.0) * smooth(t / 0.28) * wobble
                           - (vocal ? 39.0 : 16.0) * std::exp(-27.0 * t);
        phase += tau * root * std::exp2(cents / 1200.0) / sampleRate;
        const double envelope = smooth(t / (vocal ? 0.085 : 0.12)) * smooth((length - t) / 0.16);
        const double vowel = smooth((u - 0.08) / 0.74);
        double x = 0.0;
        for (int n = 1; n <= 18; ++n) {
            const auto peak = [hz = root * n](double centre, double width) {
                const double distance = (hz - centre) / width;
                return 1.0 / (1.0 + distance * distance);
            };
            // Vowel formants open from oo to ah. The viola keeps a much
            // broader bridge hill and more energy at the bow contact.
            const double colour = vocal
                ? 0.53 + 2.3 * peak(330.0 + 325.0 * vowel, 95.0)
                       + 1.65 * peak(870.0 + 300.0 * vowel, 135.0) + 1.5 * peak(2570.0, 170.0)
                : 0.8 + 0.95 * peak(435.0, 95.0) + 1.4 * peak(2330.0, 540.0);
            x += colour * std::sin(n * phase + 0.19 * n * n) / std::pow(n, vocal ? 1.47 : 1.13);
        }
        const double grain = noise.next();
        breath += 0.28 * (grain - breath);
        x += (vocal ? 0.054 : 0.11) * (breath - 0.12 * grain) * (1.0 + 2.2 * std::exp(-24.0 * t));
        x *= (vocal ? 0.175 : 0.215) * strength * envelope * (0.74 + 0.26 * std::sin(0.5 * tau * u));
        audio.addSample(0, first + i, static_cast<float>(x));
        audio.addSample(1, first + i, static_cast<float>(x));
    }
}

Audio study(size_t index) {
    auto dry = silence(12.5);
    Noise noise;
    if (index == 0) {
        constexpr std::array<int, 8> open { 38, 45, 54, 62, 57, 66, 64, 57 };
        constexpr std::array<int, 8> answer { 43, 50, 59, 62, 57, 69, 66, 62 };
        constexpr std::array<double, 8> times { 0.04, 0.318, 0.580, 0.835, 1.26, 1.56, 1.83, 2.17 };
        constexpr std::array<double, 8> touch { 0.84, 0.59, 0.64, 0.77, 0.48, 0.68, 0.51, 0.45 };
        for (int bar = 0; bar < 4; ++bar) {
            const auto& notes = bar == 2 ? answer : open;
            for (size_t i = 0; i < notes.size(); ++i)
                guitarNote(dry, noise, 2.50 * bar + times[i], notes[i], touch[i], 0.16 + 0.09 * touch[i]);
        }
    } else if (index == 1) {
        for (double offset : { 0.0, 2.5 }) {
            sustainedNote(dry, noise, offset + 0.04, 1.15, 50, 0.78, false);
            sustainedNote(dry, noise, offset + 1.09, 1.38, 57, 0.84, false);
        }
        sustainedNote(dry, noise, 4.62, 0.85, 64, 0.46, false);
        sustainedNote(dry, noise, 5.69, 1.29, 59, 0.72, false);
        sustainedNote(dry, noise, 7.12, 0.98, 55, 0.63, false);
        sustainedNote(dry, noise, 8.00, 1.76, 50, 0.81, false);
    } else if (index == 2) {
        for (double offset : { 0.0, 2.5, 5.0 }) {
            sustainedNote(dry, noise, offset + 0.08, 1.24, 50, 0.83, true);
            sustainedNote(dry, noise, offset + 1.26, 1.13, 57, 0.68, true);
        }
        sustainedNote(dry, noise, 7.61, 0.93, 52, 0.64, true);
        sustainedNote(dry, noise, 8.51, 1.54, 50, 0.79, true);
    } else {
        // The F natural in G7 and Dm7 rings on the cross-harp's flat seventh.
        const auto brush = [&](double start, std::array<int, 4> keys) {
            for (size_t i = 0; i < keys.size(); ++i)
                guitarNote(dry, noise, start + 0.026 * static_cast<double>(i), keys[i], 0.68, 0.24);
        };
        brush(0.04, { 43, 50, 59, 65 });
        brush(2.54, { 43, 50, 59, 65 });
        brush(5.04, { 55, 60, 64, 67 });
        brush(7.54, { 50, 57, 60, 65 });
        brush(9.42, { 43, 59, 62, 67 });
    }
    const double peak = measure(dry).peak;
    if (peak > 0.62) dry.applyGain(static_cast<float>(0.62 / peak));
    return dry;
}

bool writeWave(const juce::File& path, const Audio& audio) {
    juce::TemporaryFile temp(path);
    juce::WavAudioFormat format;
    auto stream = temp.getFile().createOutputStream();
    if (! stream || ! stream->openedOk()) return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        format.createWriterFor(stream.get(), sampleRate, 2u, 24, {}, 0));
    if (! writer) return false;
    stream.release(); // The writer owns it after successful construction.
    if (! writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()) || ! writer->flush())
        return false;
    writer.reset();

    auto input = temp.getFile().createInputStream();
    if (! input) return false;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(input.release(), true));
    if (! reader || reader->numChannels != 2 || reader->bitsPerSample != 24
        || std::abs(reader->sampleRate - sampleRate) > 0.1 || reader->lengthInSamples != audio.getNumSamples())
        return false;
    reader.reset();
    return temp.overwriteTargetFileWithTemporary();
}

void demos(Results& results, const juce::File& directory) {
    const auto& presets = skein::getResonatorFactoryPresets();
    const auto find = [&presets](std::string_view name) {
        return std::find_if(presets.begin(), presets.end(), [name](const auto& p) { return p.name == name; });
    };
    const std::array chosen { find("Guitar Open D Halo"), find("Frozen Shadow Bed"),
                              find("Vocal Cathedral Glass"), find("Cross-Harp Blues (G)") };
    const auto stone = find("Stone Nave Ring");
    if (std::find(chosen.begin(), chosen.end(), presets.end()) != chosen.end() || stone == presets.end()) {
        results.row(false, "Demo bank", {}, "missing a named factory preset");
        return;
    }
    const auto created = directory.createDirectory();
    if (created.failed()) {
        results.row(false, "Demo directory", {}, created.getErrorMessage().toStdString());
        return;
    }
    constexpr std::array<const char*, 4> names {
        "fx-01-guitar-open-d-halo.wav", "fx-02-viola-shadow-freeze.wav", "fx-03-voice-stone-glass.wav",
        "fx-04-diatonic-catch-jam.wav"
    };
    std::cout << "\n48 kHz / 24-bit / stereo, dry until 2.5 s\n";
    for (size_t i = 0; i < names.size(); ++i) {
        Rig rig;
        const auto dry = study(i);
        Audio audio(dry);
        auto p = chosen[i]->params;
        p.freeze = false;
        p.mix = 0.0f;
        p.outputDb = 0.0f;
        int position = 0;
        const auto until = [&](double time) {
            const int next = frames(time);
            rig.process(audio, p, position, next - position);
            position = next;
        };
        until(2.5);
        p.mix = 1.0f;
        p.outputDb = chosen[i]->params.outputDb;
        if (i == 1) {
            until(4.79);
            p.freeze = true;
            until(7.05);
            p.freeze = false;
        } else if (i == 2) {
            until(5.0);
            p = stone->params;
            p.mix = 1.0f;
        } else if (i == 3) {
            until(3.04);
            p.freeze = true;
            for (double time : { 5.04, 7.54, 9.42 }) {
                until(time);
                rig.catchFreeze();
            }
            until(10.40);
            p.freeze = false;
        }
        until(12.5);
        const int fade = frames(0.35);
        audio.applyGainRamp(audio.getNumSamples() - fade, fade, 1.0f, 0.0f);
        const auto stats = measure(audio);
        const auto path = directory.getChildFile(names[i]);
        const bool ok = stats.safe() && measure(audio, 0, frames(2.5)).audible()
                     && maxDifference(dry, audio, frames(2.5)) < 1.0e-8
                     && measure(audio, frames(2.55), frames(10.0)).audible()
                     && measure(audio, frames(10.25), frames(10.60)).audible()
                     && writeWave(path, audio);
        results.row(ok, names[i], stats, path.getFullPathName().toStdString());
    }
}

} // namespace

int main(int argc, char** argv) {
    constexpr auto usage = "Usage: resonator_render [--out <dir>]\n";
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    if (argc != 1 && (argc != 3 || std::string_view(argv[1]) != "--out" || *argv[2] == '\0')) {
        std::cerr << usage;
        return 2;
    }
    const auto path = juce::String::fromUTF8(argc == 3 ? argv[2] : "demos");
    Results results;
    checkPresets(results);
    checkHarp(results);
    checkTunings(results);
    checkShadow(results);
    checkFreeze(results);
    checkCatch(results);
    checkPedal(results);
    checkSafety(results);
    demos(results, juce::File::getCurrentWorkingDirectory().getChildFile(path));
    std::cout << "\n" << (results.failures == 0 ? "PASS" : "FAIL") << " / "
              << results.checks << " checks, " << results.failures << " failed\n";
    return results.failures == 0 ? 0 : 1;
}
