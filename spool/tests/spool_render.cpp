#include "SpoolEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {
using Audio = juce::AudioBuffer<float>;
using Params = spool::SpoolParamSnapshot;
using Command = spool::UiAudioCommand;
constexpr int sr = 48000;
constexpr double tau = 2 * std::numbers::pi;
int failures = 0;

template<class... Values>
void check(bool passed, const std::string& label, Values... values) {
    std::cout << (passed ? "PASS " : "FAIL ") << label;
    ((std::cout << values), ...);
    std::cout << std::endl;
    if (!passed) ++failures;
}

int frames(double time, int rate = sr) { return static_cast<int>(std::lround(time * rate)); }
double db(double x) { return 20 * std::log10(std::max(x, 1.e-9)); }
double frequency(int note) { return 440 * std::exp2((note - 69) / 12.0); }

Audio silence(double duration, int channels = 2, int rate = sr) {
    Audio data(channels, frames(duration, rate));
    data.clear();
    return data;
}

void tone(Audio& a, double t0, double duration, double hz, double amp = 0.17, int rate = sr) {
    const int start = frames(t0, rate), count = frames(duration, rate);
    for (int i = 0; i < count && i + start < a.getNumSamples(); ++i) {
        const double edge = std::min({ 1., i * 120. / rate, (count - i) * 120. / rate });
        const float sample = static_cast<float>(amp * edge * std::sin(i * (tau * hz / rate)));
        for (int ch = 0; ch < a.getNumChannels(); ++ch) a.addSample(ch, start + i, sample);
    }
}

struct Rig {
    spool::SpoolEngine engine;
    spool::SpoolTelemetry meters;
    spool::LockFreeCommandQueue<64> queue;

    explicit Rig(int rate = sr) { engine.prepare(rate); }

    void process(Audio& a, const Params& p, int start = 0, int count = -1,
                 int block = 257, int inputs = 2, const juce::MidiBuffer& midi = {}) {
        if (count < 0) count = a.getNumSamples() - start;
        if (inputs > a.getNumChannels()) inputs = a.getNumChannels();
        juce::MidiBuffer messages;
        for (int i = start; i < start + count; i += block) {
            int n = std::min(block, start + count - i);
            Audio slice(a.getArrayOfWritePointers(), a.getNumChannels(), i, n);
            messages.clear();
            if (!midi.isEmpty()) messages.addEvents(midi, i, n, -i);
            engine.processBlock(slice, inputs, messages, p, meters, queue);
        }
    }
};

Params plain() {
    Params p;
    p.room = p.wear = p.bleed = p.dropouts = p.flutter = 0;
    p.mix = p.feedback = 1;
    for (auto& loop : p.loops) loop = { 1.2f, 0, 0, false };
    p.loops[0] = { 1.2f, 1, 0, true };
    return p;
}

bool safe(const Audio& a) {
    for (int ch = 0; ch < a.getNumChannels(); ++ch) {
        const auto* x = a.getReadPointer(ch);
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (!(std::abs(x[i]) < 0.935f)) return false;
    }
    return true;
}

double rms(const Audio& a, double t, double length, int rate = sr, int ch = 0) {
    const int start = frames(t, rate);
    return a.getRMSLevel(ch, start, std::min(a.getNumSamples() - start, frames(length, rate)));
}

double peak(const Audio& a) { return a.getMagnitude(0, a.getNumSamples()); }

double difference(const Audio& a, const Audio& b) {
    double y = 0;
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (int n = 0; n < a.getNumSamples(); ++n)
            y = std::max(y, std::abs(static_cast<double>(a.getSample(c, n) - b.getSample(c, n))));
    return y;
}

double partial(const Audio& a, double start, double length, double hz, int rate = sr) {
    std::complex<double> sum {};
    const int n = frames(length, rate);
    const auto* x = a.getReadPointer(0, frames(start, rate));
    for (int i = 0; i < n; ++i)
        sum += static_cast<double>(x[i]) * std::polar(1.0, -tau * hz * i / rate);
    return 2 * std::abs(sum) / n;
}

double pitch(const Audio& a, double start, double length) {
    int count = 0;
    double first = 0, last = 0;
    const auto* x = a.getReadPointer(0, frames(start));
    for (int i = 1; i < frames(length); ++i) {
        if (x[i] > 0 && x[i - 1] <= 0) {
            last = i - x[i] / (x[i] - x[i - 1]);
            if (count++ == 0) first = last;
        }
    }
    return count < 2 ? 0 : (count - 1) * sr / (last - first);
}

// A step or a single bad sample makes a sharp corner even at a zero
// crossing. Use a slow, clean carrier so its curvature is known.
double corner(const Audio& a) {
    double worst = 0;
    for (int ch = 0; ch < a.getNumChannels(); ++ch) {
        const auto* x = a.getReadPointer(ch);
        for (int i = 2; i < a.getNumSamples(); ++i)
            worst = std::max(worst, std::abs(x[i] - 2. * x[i-1] + x[i-2]));
    }
    return worst;
}

void stress() {
    Params p;
    p.mix = p.room = p.feedback = p.dropouts = p.bleed = p.wear = p.flutter = 1;
    p.varispeed = 12;
    p.outputDb = 6;
    for (auto& loop : p.loops) loop = { 24, 1, 0, true };
    Rig rig;
    constexpr int size = 256;
    Audio data(2, size), input(2, size);
    for (int n = 0; n < size; ++n)
        for (int ch = 0; ch < 2; ++ch)
            input.setSample(ch, n, static_cast<float>(0.62 * std::sin(tau * (ch + 1) * n / size)
                                                     + 0.32 * std::sin(tau * 11 * n / size)));
    double high = 0, finalRms = 0;
    bool valid = true;
    const juce::MidiBuffer none;
    int seconds = 180;
    for (int run = 0; run < 2; ++run) {
        double elapsed = 0;
        for (int pos = 0; pos < seconds * sr; pos += size) {
            for (int c = 0; c < 2; ++c) data.copyFrom(c, 0, input, c, 0, size);
            const auto t = std::chrono::steady_clock::now();
            rig.engine.processBlock(data, 2, none, p, rig.meters, rig.queue);
            elapsed += std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
            valid &= safe(data);
            high = std::max(high, peak(data));
            finalRms = data.getRMSLevel(0, 0, size);
        }
        check(valid && high > 0.8 && finalRms > 0.001 && elapsed < seconds,
              run ? "CPU at unity speed, all effects up" : "Stress, all maxima incl +12 and 24s",
              " seconds=", seconds, " peak=", high, " last RMS=", finalRms,
              " core%=", elapsed * 100 / seconds);
        p.varispeed = 0;
        seconds = 30;
    }
}


void times() {
    Rig rig;
    auto p = plain();
    p.feedback = 0;
    constexpr std::array seconds { 1.21, 1.53, 1.71, 2.09 };
    for (size_t i = 0; i < seconds.size(); ++i)
        p.loops[i] = { static_cast<float>(seconds[i]), 1, 0, true };
    auto x = silence(3);
    x.setSample(0, frames(.117), .25f);
    rig.process(x, p);
    for (size_t j = 0; j < seconds.size(); ++j) {
        const auto* start = x.getReadPointer(0, frames(.117));
        const int offset = frames(seconds[j] - .07);
        const auto* found = std::max_element(start + offset, start + offset + frames(.14));
        const auto err = (found - start) - frames(seconds[j]);
        check(std::abs(err) <= 1 && *found > .24f, "Reel " + std::to_string(j + 1),
              " time=", (found - start) / double(sr), "s error=", err, " samples");
    }
}

void transport() {
    Rig rig;
    for (float semis : { -12.f, 12.f, 5.37f }) {
        rig.engine.reset();
        auto p = plain();
        auto a = silence(1.201);
        tone(a, 0, 1.2, 330);
        rig.process(a, p);
        p.freeze = true;
        p.varispeed = semis;
        auto y = silence(1);
        rig.process(y, p);
        const double hz = pitch(y, .39, .16), expected = 330 * std::exp2(semis / 12.);
        check(std::abs(hz - expected) < .1 && rms(y, .39, .16) > .09, "Lever " + std::to_string(semis),
              " measured Hz=", hz, " expected=", expected);

        rig.engine.reset();
        p.freeze = false;
        const double period = 1.2 / std::exp2(semis / 12.);
        auto b = silence(2 * period + .05);
        tone(b, .05, .45, 513);
        tone(b, .05, .45, 6700, .08);
        rig.process(b, p);
        const double fund = partial(b, period + .1, .30, 513);
        const double top = partial(b, period + .1, .30, 6700);
        check(std::abs(fund - .17) < .002 && std::abs(top - .08) < .003,
              "Record/play at same lever " + std::to_string(semis), " 513Hz=", fund, " 6.7kHz=", top);
    }

    rig.engine.reset();
    auto p = plain();
    p.varispeed = -12;
    auto high = silence(3);
    tone(high, 0, .48, 18200);
    rig.process(high, p);
    const double alias = db(partial(high, 2.5, .3, 5800) / .17);
    check(alias < -30, "Half-speed write alias rejection", " dB=", alias);

    rig.engine.reset();
    p = plain();
    auto ref = silence(1.2);
    for (int n = 0; n < ref.getNumSamples(); ++n) {
        const double t = n / double(sr);
        ref.setSample(0, n, static_cast<float>(.2 * std::sin(tau * (72 * t + 236 * t * t))));
    }
    auto x = ref;
    rig.process(x, p);
    p.reverse = p.freeze = true;
    auto reverse = silence(2);
    rig.process(reverse, p);
    // A symmetrical stop/start has zero net travel to within the
    // motor's rounding error. Find the sub-block alignment independently.
    double best = 0;
    for (int lag = -32; lag <= 32; ++lag) {
        double dot = 0, xx = 0, yy = 0;
        for (int i = frames(.05); i < frames(1.15); i += 3) {
            double u = ref.getSample(0, frames(1.2) - 1 - i);
            double v = reverse.getSample(0, frames(.68) + i + lag);
            dot += u*v; xx += u*u; yy += v*v;
        }
        best = std::max(best, dot / std::sqrt(xx * yy));
    }
    check(best > .999, "Reverse chirp vs reversed original", " correlation=", best);
    p.motor = false;
    auto stop = silence(1);
    rig.process(stop, p);
    const float position = rig.meters.loops[0].position.load();
    auto wait = silence(.5);
    rig.process(wait, p);
    const float drift = std::abs(rig.meters.loops[0].position.load() - position);
    p.motor = true;
    auto spin = silence(1);
    rig.process(spin, p);
    check(rms(stop, 0, .1) > .04 && rms(stop, .36, .64) == 0 && drift == 0 && rms(spin, .5, .5) > .04,
          "Stop, park and spin up", " stopped RMS=", rms(stop, .36, .64),
          " drift=", drift, " resumed RMS=", rms(spin, .5, .5));

    rig.engine.reset();
    p.freeze = false;
    p.feedback = 0;
    auto back = ref;
    rig.process(back, p);
    auto forward = silence(1.2);
    rig.process(forward, p);
    double error = 0;
    for (int n = frames(.04); n < frames(1.16); ++n)
        error = std::max(error, std::abs(double(ref.getSample(0, n) - forward.getSample(0, n))));
    check(error < 1.e-5, "Fresh playing on reversed tape stays forward", " max error=", error);
}

void ageing() {
    Rig rig;
    for (float fb : { 0.f, 1.f }) {
        rig.engine.reset();
        auto p = plain();
        p.feedback = fb;
        auto a = silence(25);
        tone(a, .1, .7, 330);
        tone(a, .1, .7, 13000, .07);
        rig.process(a, p);
        const double first = rms(a, 1.4, .4);
        const double second = rms(a, 2.6, .4);
        const double last = rms(a, 24.2, .4);
        const double treble = partial(a, 24.2, .4, 13000);
        const bool ok = fb > 0 ? std::abs(first - last) < 1.e-7 && std::abs(treble - .07) < 1.e-6
                               : second == 0 && last == 0;
        check(first > .10 && ok, fb > 0 ? "Feedback 1" : "Feedback 0",
              " RMS passes 1/2/20=", first, "/", second, "/", last, " last 13k=", treble);
    }
    double prev = 1;
    for (float wear : { 0.f, .35f, 1.f }) {
        rig.engine.reset();
        auto p = plain();
        p.wear = wear;
        auto a = silence(11);
        tone(a, .1, .8, 220, .16);
        tone(a, .1, .8, 7300, .07);
        rig.process(a, p);
        auto level = [&](int pass, int hz) { return partial(a, pass * 1.2 + .2, .6, hz); };
        const double lf = level(8, 220), hf = level(8, 7300);
        const double loss = db(hf / level(1, 7300));
        check(lf > .02 && lf < .17 && hf < prev && (wear == 0 ? std::abs(loss) < .001 : loss < -6)
                  && (wear < 1 || loss < -35), "Wear " + std::to_string(wear),
              " 220Hz passes 1/4/8=", level(1,220), "/", level(4,220), "/", lf,
              " 7.3k=", level(1,7300), "/", level(4,7300), "/", hf, " HF dB=", loss);
        prev = hf;
    }

    for (float send : { 0.f, 1.f }) {
        rig.engine.reset();
        auto p = plain();
        p.bleed = send;
        p.loops[1].level = 0;
        p.loops[1].armed = true;
        p.loops[0].armed = false;
        p.loops[2].level = 1;
        p.loops[0].pan = -1;
        p.loops[2].pan = 1;
        auto a = silence(4);
        tone(a, .15, .55, 330);
        rig.process(a, p);
        double l = rms(a, 2.57, .4), r = rms(a, 2.57, .4, sr, 1);
        check(rms(a, 1.4, .4) == 0 && (send > 0 ? std::min(l,r) > .012 : std::max(l,r) == 0),
              "Bleed " + std::to_string(send) + " from reel 2 to 1 and 3", " RMS=", l, "/", r);
    }

    rig.engine.reset();
    auto p = plain();
    p.bleed = 1;
    for (auto& loop : p.loops) loop.level = .5f;
    auto a = silence(38);
    tone(a, .16, .6, 250);
    rig.process(a, p);
    double ratio = rms(a, 36.2, .5) / rms(a, 1.4, .5);
    check(std::abs(ratio - 1) < .0001, "Closed bleed network, 30 passes", " sum ratio=", ratio);

    rig.engine.reset();
    p = plain();
    auto b = silence(62);
    tone(b, .1, 61.8, 330, .38);
    rig.process(b, p);
    const double maximum = peak(b);
    check(safe(b) && maximum > .75 && std::abs(rms(b, 51, 1.2) - rms(b, 60, 1.2)) < .001,
          "Unity overdub settles", " peak=", maximum, " RMS=", rms(b, 51, 1.2), "/", rms(b, 60, 1.2));
}

void switches() {
    Rig rig;
    for (bool pedal : { false, true }) {
        rig.engine.reset();
        auto p = plain();
        auto x = silence(1.13);
        tone(x, .12, .8, 330, .17);
        tone(x, .12, .8, 9000, .08);
        rig.process(x, p);
        p.wear = p.bleed = 1;
        p.feedback = 0;
        p.freeze = !pedal;
        juce::MidiBuffer controls;
        if (pedal) controls.addEvent(juce::MidiMessage::controllerEvent(15, 64, 64), 17);
        auto y = silence(19.2);
        tone(y, .08, 19, 1100, .4);
        rig.process(y, p, 0, -1, 8191, 2, controls);
        double bass = partial(y, 18.3, .50, 330), top = partial(y, 18.3, .50, 9000);
        const double leak = partial(y, 18.3, .50, 1100);
        check(std::abs(bass - .17) < .00001 && std::abs(top - .08) < .00001 && leak < .00001
              && rig.meters.frozen.load() && rig.meters.pedal.load() == pedal && rig.meters.loops[0].recordGain.load() == 0,
              pedal ? "CC64 seals 16 passes" : "Hold seals 16 passes", " 330Hz=", bass, " 9kHz=", top, " new=", leak);
    }

    auto p = plain();
    auto gated = [&](int down, int up, bool useMidi) {
        rig.engine.reset();
        auto a = silence(2.4);
        tone(a, .12, .92, 222);
        if (useMidi) {
            juce::MidiBuffer events;
            events.addEvent(juce::MidiMessage::controllerEvent(3, 64, 64), down);
            events.addEvent(juce::MidiMessage::controllerEvent(11, 64, 127), down + 791);
            events.addEvent(juce::MidiMessage::controllerEvent(3, 64, 63), down + 1971);
            events.addEvent(juce::MidiMessage::controllerEvent(11, 64, 63), up);
            rig.process(a, p, 0, -1, a.getNumSamples(), 2, events);
        } else {
            rig.process(a, p, 0, down);
            p.freeze = true;
            rig.process(a, p, down, up - down);
            p.freeze = false;
            rig.process(a, p, up);
        }
        return a;
    };
    auto midi = gated(17171, 38777, true);
    auto button = gated(17171, 38777, false);
    auto late = gated(17172, 38778, false);
    const double residual = difference(midi, button), oneSample = difference(midi, late);
    check(residual == 0 && oneSample > .0001 && rms(midi, 1.65, .25) == 0 && rms(midi, 2.1, .1) > .09,
          "Overlapping CC64 channels vs sample-offset Hold", " error=", residual, " shifted one sample=", oneSample);

    for (bool arm : { false, true }) {
        rig.engine.reset();
        p = plain();
        p.loops[0].armed = arm;
        p.record = !arm;
        auto x = silence(2.4);
        tone(x, .1, .7, 300);
        rig.process(x, p);
        check(peak(x) == 0, arm ? "Record off" : "Arm off", " wet peak=", peak(x));
    }

    rig.engine.reset();
    p = plain();
    p.loops[0].muted = true;
    p.feedback = .5;
    auto x = silence(3.6);
    tone(x, .1, .7, 300);
    rig.process(x, p, 0, frames(2.35));
    p.loops[0].muted = false;
    rig.process(x, p, frames(2.35));
    check(rms(x, 1.4, .4) == 0 && std::abs(partial(x, 2.6, .4, 300) - .085) < .0001,
          "Mute ages the hidden tape", " muted RMS=", rms(x, 1.4, .4), " return=", partial(x, 2.6, .4, 300));

    rig.engine.reset();
    p = plain();
    auto first = silence(1.2);
    tone(first, .07, .9, 300);
    rig.process(first, p);
    auto& m = rig.meters.loops[0];
    const float bright = m.level[31].load(), fresh = m.age[31].load();
    auto play = silence(6);
    rig.process(play, p);
    const float old = m.age[31].load();
    check(bright > .6 && bright < .91 && old > fresh + .3f,
          "Tape bins under the head", " level=", bright, " fresh/old=", fresh, "/", old);
}

void edits() {
    Rig rig;
    for (int mode = 0; mode < 4; ++mode) {
        rig.engine.reset();
        auto p = plain();
        p.room = mode == 0 ? 1 : 0;
        auto a = silence(5.2);
        tone(a, 0, 1.2, 97.7, .23);
        tone(a, 1.65, .15, 173);
        rig.process(a, p, 0, frames(1.6));
        p.freeze = mode == 1;
        p.motor = mode < 2;
        const double commandTime = mode == 3 ? 2.0 : 1.6;
        if (mode == 3) rig.process(a, p, frames(1.6), frames(.4));
        rig.queue.push({ mode == 0 ? Command::Type::ClearAll : Command::Type::ClearLoop, 0 });
        rig.process(a, p, frames(commandTime), frames(.45));
        p.freeze = false;
        p.motor = true;
        rig.process(a, p, frames(commandTime + .45));
        float maxBin = 0;
        for (auto& level : rig.meters.loops[0].level) maxBin = std::max(maxBin, level.load());
        const double silent = rms(a, commandTime + .22, 2.9);
        check(silent == 0 && maxBin == 0 && corner(a) < .002 && rms(a, 1.3, .2) > .1,
              mode == 0 ? "Clear all during input" : mode == 1 ? "Clear held tape" : mode == 2 ? "Clear while braking" : "Clear parked tape",
              " RMS after fade=", silent, " bin=", maxBin, " corner=", corner(a));
    }

    rig.engine.reset();
    auto p = plain();
    p.loops[0].lengthSeconds = 2.37f;
    auto a = silence(8.5);
    tone(a, .1, .35, 183);
    tone(a, 1.66, .35, 390);
    rig.process(a, p, 0, frames(2.61));
    p.freeze = true;
    p.loops[0].lengthSeconds = 1.2f;
    rig.process(a, p, frames(2.61), frames(1.2));
    p.loops[0].lengthSeconds = 2.37f;
    rig.process(a, p, frames(3.81));
    double lost = partial(a, 4.2, 3.8, 390);
    check(lost < .00015 && rms(a, 4, 4.5) > .02 && corner(a) < .002,
          "Cut then re-extend cannot resurrect tail", " removed 390Hz=", lost, " kept RMS=", rms(a, 4, 4.5));

    const auto test = [&](int scenario) {
        rig.engine.reset();
        auto y = silence(10);
        tone(y, 0, 8, 71.3, .14);
        auto params = plain();
        if (scenario == 3) params.dropouts = 1;
        if (scenario == 4) params.feedback = 0;
        if (scenario == 5) params.flutter = 1;
        if (scenario == 6) params.mix = .54;
        constexpr double window = .71;
        for (int i = 0; i < 14; ++i) {
            if (i > 2) {
                const bool on = i % 2 == 0;
                switch (scenario) {
                    case 0:
                        if (i == 3 || i == 4) params.record = on;
                        if (i == 5 || i == 6) params.loops[0].armed = on;
                        if (i == 7 || i == 8) params.loops[0].muted = !on;
                        if (i == 9 || i == 10) params.freeze = !on;
                        if (i == 11 || i == 12) params.motor = on;
                        if (i == 13) params.reverse = true;
                        break;
                    case 1: params.loops[0].lengthSeconds = on ? 1.21f : 1.83f; break;
                    case 2: params.varispeed = on ? -12 : 12; break;
                    case 6:
                        params.loops[0].pan = on ? -1 : 1;
                        params.loops[0].level = on ? 1.f : .2f;
                        params.mix = on ? 1.f : .1f;
                        params.room = params.wear = params.bleed = on ? 1.f : 0.f;
                        params.outputDb = on ? 6.f : -12.f;
                        break;
                    default: break;
                }
            }
            rig.process(y, params, frames(i * window), i == 13 ? -1 : frames(window));
        }
        return y;
    };
    constexpr std::array names { "all switches", "splices", "lever sweeps", "deep dropouts", "seams",
                                 "full flutter", "pan, gain, room, mix, bleed and wear" };
    for (int i = 0; i < 7; ++i) {
        auto y = test(i);
        const double stressCorner = corner(y);
        check(stressCorner < .004 && peak(y) > .09, std::string("Click check, ") + names[static_cast<size_t>(i)],
              " worst corner=", stressCorner);
        if (i == 0) {
            y.addSample(0, frames(3.2), .01f);
            check(corner(y) > .018, "Click detector catches injected -40dB sample", " corner=", corner(y));
        }
    }
}

void flakes() {
    Rig rig;
    auto p = plain();
    // The last flake on this length is cut through its centre. Check the
    // wrap at full depth as well as a flake away from the join.
    p.loops[0].lengthSeconds = 1.32f;
    p.dropouts = 1;
    auto a = silence(1.32 * 13);
    tone(a, 0, 1.396, 83, .20);
    const int lap = frames(1.32);
    std::array<float, 13> holes {};
    for (int i = 0; i < 13; ++i) {
        p.freeze = i >= 8;
        const int pos = i * lap;
        rig.process(a, p, pos, frames(.312));
        holes[static_cast<size_t>(i)] = rig.meters.loops[0].dropout.load();
        rig.process(a, p, pos + frames(.312), lap - frames(.312));
    }
    const double clicking = corner(a);
    double change = 0;
    for (int i = 0; i < lap; ++i)
        change = std::max(change, std::abs(double(a.getSample(0, 9*lap+i) - a.getSample(0, 12*lap+i))));
    check(holes[7] > holes[1] + .22 && holes[9] == holes[12] && change < .00001 && clicking < .003,
          "Position-locked oxide, cut flake and Hold", " depth=", holes[1], "/", holes[7],
          " held error=", change, " corner=", clicking);
}

void hosts() {
    Rig rig;
    auto p = plain();
    for (auto [in, out] : { std::pair{1,1}, std::pair{1,2}, std::pair{2,2} }) {
        rig.engine.reset();
        auto a = silence(2, out);
        tone(a, .1, .45, 271);
        if (out > 1) a.applyGain(1, 0, a.getNumSamples(), -.5f);
        rig.process(a, p, 0, -1, 9533, in);
        const double l = rms(a, 1.4, .25), r = rms(a, 1.4, .25, sr, out - 1);
        const double sign = a.getSample(0, frames(1.401)) * a.getSample(out-1, frames(1.401));
        check(l > .1 && std::abs(r/l - (in == 1 ? 1 : .5)) < .00001 && (in == 1 ? sign > 0 : sign < 0),
              "Channels " + std::to_string(in) + " to " + std::to_string(out), " RMS L/R=", l, "/", r);
    }
    double reference = 0;
    for (int rate : { 48000, 44100, 88200, 96000, 192000 }) {
        Rig other(rate);
        p = plain();
        p.wear = .64f;
        p.feedback = .9f;
        auto a = silence(4, 2, rate);
        tone(a, .1, .7, 330, .17, rate);
        other.process(a, p);
        const double gain = partial(a, 2.6, .4, 330, rate);
        if (rate == sr) reference = gain;
        check(safe(a) && std::abs(gain - reference) < .001 && rms(a, 0, 1.29, rate) == 0 && gain > .12,
              "Rate " + std::to_string(rate), " pass 2=", gain, " delta=", gain - reference);
    }

    auto render = [&](int block) {
        rig.engine.reset();
        Params c = spool::getFactoryPresets()[15].params;
        auto a = silence(6);
        tone(a, .02, 4.9, 137);
        tone(a, .19, 3.4, 797);
        juce::MidiBuffer events;
        events.addEvent(juce::MidiMessage::controllerEvent(6,64,127), 76448);
        events.addEvent(juce::MidiMessage::controllerEvent(6,64,0), 102512);
        rig.process(a, c, 0, frames(2.5), block, 2, events);
        c.reverse = true;
        c.loops[0].lengthSeconds = 1.57f;
        c.varispeed = 8.15f;
        rig.queue.push({ Command::Type::ClearLoop, 2 });
        rig.process(a, c, frames(2.5), -1, block);
        return a;
    };
    auto referenceAudio = render(271);
    for (int block : { 271, 1, 4096, 300000 }) {
        double err = difference(referenceAudio, render(block));
        check(err == 0 && safe(referenceAudio), block == 271 ? "Deterministic reset" : "Block " + std::to_string(block),
              " max error=", err);
    }
    rig.engine.reset();
    p = plain();
    p.mix = 0;
    auto a = silence(2);
    tone(a, 0, 2, 1200, .701);
    auto dry = a;
    rig.process(a, p);
    check(difference(dry, a) == 0, "Dry bit transparency", " max error=", difference(dry, a));
    rig.engine.reset();
    p.outputDb = 6;
    tone(a, 0, 2, 109, 12);
    rig.process(a, p);
    check(safe(a) && peak(a) > .93, "Zero-latency ceiling", " peak=", peak(a));

    rig.engine.reset();
    p = plain();
    p.mix = .5;
    p.room = 1;
    auto b = silence(3);
    b.setSample(0, 0, std::numeric_limits<float>::quiet_NaN());
    b.setSample(1, 10, std::numeric_limits<float>::infinity());
    b.setSample(0, 20, -1.e25f);
    tone(b, .3, .42, 250);
    p.loops[1].lengthSeconds = std::numeric_limits<float>::quiet_NaN();
    p.varispeed = std::numeric_limits<float>::infinity();
    rig.process(b, p);
    check(safe(b) && rms(b, 0, .2) == 0 && rms(b, 1.52, .33) > .1,
          "NaN, Inf, absurd input and broken controls", " initial RMS=", rms(b, 0, .2), " recovered=", rms(b, 1.52, .33));
}

void presets() {
    Rig rig;
    for (const auto& preset : spool::getFactoryPresets()) {
        rig.engine.reset();
        const auto& p = preset.params;
        const double speed = std::exp2(p.varispeed / 12.);
        const double first = p.loops.front().lengthSeconds / speed;
        const double longest = p.loops.back().lengthSeconds / speed;
        auto y = silence(2 + 3 * longest);
        tone(y, .11, .83, 196, .16);
        tone(y, .24, .69, 493.88, .10);
        tone(y, .38, .56, 739.99, .073);
        rig.process(y, p, 0, -1, 1024);
        const double dry = rms(y, .12, .75);
        const double echo = rms(y, first - .25, 1.6);
        const double early = rms(y, 1, longest);
        const double tail = rms(y, 1 + 2 * longest, longest);
        check(safe(y) && dry > .075 && echo > .014 && echo < dry && tail > .0001 && tail < early
              && juce::String::fromUTF8(preset.note.c_str()).length() <= 62, preset.name,
              " peak=", peak(y), " dry/first RMS=", dry, "/", echo, " tail dB=", db(tail / early));
    }
}

void seamLevel() {
    Rig rig;
    auto p = plain();
    auto a = silence(6.6);
    // 400 Hz makes the local RMS of any 5 ms window independent of phase.
    // Start away from the join so both sides carry exactly two layers.
    tone(a, .14, 3.04, 400, .09);
    rig.process(a, p, 0, frames(3.21));
    p.freeze = true;
    rig.process(a, p, frames(3.21));
    double worst = 0;
    for (double t : { 3.6, 4.8, 6.0 }) {
        const double before = rms(a, t - .035, .005);
        for (int j = -12; j <= 12; ++j)
            worst = std::max(worst, std::abs(db(rms(a, t + .001 * j - .0025, .005) / before)));
    }
    check(worst < .5 && rms(a, 3.58, .04) > .09, "Continuous tone across clean splice", " worst dB=", worst);
    rig.engine.reset();
    p = plain();
    p.loops[0].lengthSeconds = 2.19f;
    auto loud = silence(11);
    tone(loud, 0, 2.18, 83.1, .61);
    rig.process(loud, p, 0, frames(2.81));
    p.freeze = true;
    p.loops[0].lengthSeconds = 1.37f;
    rig.process(loud, p, frames(2.81), frames(3.3));
    p.loops[0].lengthSeconds = 2.11f;
    rig.process(loud, p, frames(6.11));
    check(corner(loud) < .004 && peak(loud) > .59 && rms(loud, 8, 2) > .2,
          "Loud cut and extension", " peak=", peak(loud), " corner=", corner(loud));
}

// Original short performances for the four reels. Render the instruments
// first so note tails carry across the transport gestures.
double rise(double x) {
    x = std::clamp(x, 0., 1.);
    return x*x*(3 - 2*x);
}

struct Performance {
    Audio data;
    uint32_t seed = 9377123u;
    explicit Performance(double duration) : data(silence(duration)) {}

    double noise() {
        seed = seed * 1664525u + 1013904223u;
        return double(seed >> 8) / 8388608. - 1.;
    }

    void add(int i, double value, double pan) {
        data.addSample(0, i, static_cast<float>(value * (1 - pan)));
        data.addSample(1, i, static_cast<float>(value * (1 + pan)));
    }

    void pluck(double start, int key, double strength, double duration = 3.8) {
        // Modal string, picked at a different point on each stroke. Upper
        // modes are stretched by stiffness and die into the soundboard.
        const double f = frequency(key);
        const double point = .184 + .038 * noise();
        const int offset = frames(start), count = frames(duration);
        const double pan = .11 * noise();
        for (int h = 1; h <= 34; ++h) {
            double hz = f * h * std::sqrt(1 + .000043 * h*h);
            if (hz > 11500) break;
            const double body = 1 + .44 * std::exp(-std::pow((hz-191)/54, 2))
                                  + .30 * std::exp(-std::pow((hz-406)/100, 2));
            const double gain = .19 * strength * body * std::sin(.5*tau*point*h) / std::pow(h, 1.24);
            const double loss = std::exp(-(.78 + .13 * h + .028 * h*h) / sr);
            const double rad = tau * hz / sr, cosine = std::cos(rad), sine = std::sin(rad);
            double x = gain, y = 0;
            for (int i = 0; i < count; ++i) {
                double next = loss * (x*cosine - y*sine);
                y = loss * (x*sine + y*cosine);
                x = next;
                const double envelope = rise(i / 92.) * rise((count - i) / 4500.);
                add(offset + i, y * envelope, pan);
            }
        }
        double grit = 0;
        for (int i = 0; i < frames(.1); ++i) {
            grit += .25 * (noise() - grit);
            add(offset + i, strength * .023 * grit * std::exp(-i / 400.) * rise(i / 36.), pan);
        }
    }

    void bowed(double start, int key, double duration, double strength, bool voice = false) {
        // Slow pitch settling, independently phased vibrato, moving vowel
        // formants or the viola's bridge resonance, and a little bow air.
        const int copies = voice ? 3 : 1;
        for (int player = 0; player < copies; ++player) {
            const double f = frequency(key) * (1 + (voice ? .0022 * (player-1) : 0));
            const double vib = 4.85 + .48 * noise(), offset = tau * noise();
            const int begin = frames(start + player * .021);
            const double pan = voice ? .21 * (player - 1) : .03 * noise();
            std::array<double, 32> gains {}, shifts {};
            const int count = std::min(31, static_cast<int>(8200 / f));
            for (int h = 1; h <= count; ++h) {
                const double hz = h * f;
                auto bell = [hz](double centre, double width) {
                    const double ratio = (hz - centre) / width;
                    return 1. / (1 + ratio * ratio);
                };
                const auto k = static_cast<size_t>(h);
                if (voice) {
                    gains[k] = (.19 + 1.6*bell(450,95) + .77*bell(975,122) + .53*bell(2510,205))
                               / std::pow(h, 1.32);
                    shifts[k] = (1.85*bell(685,111) + 1.17*bell(1190,155) - 1.20*bell(450,95))
                                / std::pow(h, 1.32);
                } else {
                    gains[k] = (.38 + .65*bell(270,66) + .98*bell(531,104)
                                + .65*bell(945,178) + .84*bell(2570,415)) / std::pow(h, 1.12);
                    shifts[k] = gains[k] * (.16 - .42*bell(2630,790));
                }
            }

            double phase = offset, breath = 0, slow = 0;
            for (int n = 0; n < frames(duration); ++n) {
                const double t = n / double(sr);
                const double env = rise(t / (voice ? .34 : .145)) * rise((duration - t) / (voice ? .56 : .24));
                const double motion = .5 - .5 * std::cos(tau * t / duration);
                const double vibrato = std::sin(tau * (vib*t + .052*std::sin(4*t)) + offset);
                phase += tau * f / sr * (1 - .014 * std::exp(-17*t) + .0036 * vibrato * rise(t / .49)
                                          + .0008 * std::sin(6.6*t + offset));
                const double cosine = 2 * std::cos(phase);
                double prev = 0, value = std::sin(phase), sum = 0;
                for (int h = 1; h <= count; ++h) {
                    const auto k = static_cast<size_t>(h);
                    sum += (gains[k] + shifts[k] * motion) * value;
                    const double next = cosine * value - prev;
                    prev = value;
                    value = next;
                }
                breath += .23 * (noise() - breath);
                slow += .044 * (breath - slow);
                const double air = (breath - slow) * (voice ? .035 : .083);
                const double swell = .82 + .19 * motion + .031*vibrato;
                add(begin + n, strength * env * swell * (sum + air) * (voice ? .063 : .133), pan);
            }
        }
    }
};

struct Demo {
    const char* file;
    size_t preset;
    double duration;
};

Audio play(const Demo& demo) {
    Performance music(demo.duration);
    const auto& preset = spool::getFactoryPresets().at(demo.preset);
    Params p = preset.params;
    Rig rig;
    auto& a = music.data;
    auto runTo = [&](double start, double end) {
        rig.process(a, p, frames(start), frames(end) - frames(start), 512);
    };
    if (demo.preset == 0) {
        // D major, open bass strings behind a high answer. Hold the
        // accumulated chord underneath a short unprinted fill.
        music.pluck(.18, 38, .94, 5);
        music.pluck(.94, 45, .75);
        music.pluck(1.38, 52, .69);
        music.pluck(2.16, 59, .66);
        music.pluck(2.69, 66, .72);
        music.pluck(3.43, 64, .5);
        music.pluck(5.41, 47, .77, 4.7);
        music.pluck(6.16, 54, .7);
        music.pluck(6.53, 62, .68);
        music.pluck(8.13, 57, .51);
        music.pluck(10.27, 38, .76);
        music.pluck(11.02, 52, .57);
        music.pluck(12.14, 59, .53);
        music.pluck(15.71, 69, .66, 2.8);
        music.pluck(16.46, 66, .68, 3.1);
        music.pluck(17.65, 64, .57, 2.8);
        music.pluck(19.62, 62, .67, 2.9);
        runTo(0, 14.5);
        p.freeze = true;
        runTo(14.5, 23);
        p.freeze = false;
        runTo(23, demo.duration);
    } else if (demo.preset == 8) {
        // D minor. The first phrase descends an octave under the new bow.
        music.bowed(.16, 62, 2.14, .87);
        music.bowed(2.09, 65, 1.66, .73);
        music.bowed(3.52, 69, 2.63, .82);
        music.bowed(6.26, 67, 1.34, .57);
        music.bowed(9.42, 57, 3.17, .79);
        music.bowed(12.41, 60, 2.08, .68);
        music.bowed(14.32, 62, 3.21, .71);
        music.bowed(18.19, 53, 2.37, .63);
        music.bowed(20.37, 50, 3.53, .72);
        runTo(0, 8.18);
        p.varispeed = -12;
        runTo(8.18, demo.duration);
    } else if (demo.preset == 9) {
        music.bowed(.25, 59, 3.55, .81, true);
        music.bowed(3.99, 64, 3.62, .89, true);
        runTo(0, 8.67);
        p.reverse = true;
        music.bowed(9.99, 55, 3.01, .8, true);
        music.bowed(13.45, 54, 2.43, .73, true);
        music.bowed(16.15, 52, 4.25, .92, true);
        runTo(8.67, demo.duration);
    } else {
        // One suspended A minor figure, no further input after 10 s.
        music.pluck(.21, 45, .94, 5.3);
        music.pluck(1.26, 52, .85, 5.5);
        music.pluck(2.13, 60, .81, 5);
        music.pluck(2.87, 67, .66, 4.3);
        music.pluck(4.14, 71, .61, 4.1);
        music.pluck(5.24, 64, .58, 4.5);
        runTo(0, demo.duration);
    }
    a.applyGainRamp(0, frames(.05), 0.f, 1.f);
    a.applyGainRamp(a.getNumSamples() - frames(3.7), frames(3.7), 1.f, 0.f);
    if (const auto high = peak(a); high > .001 && safe(a)) a.applyGain(static_cast<float>(.82 / high));
    return std::move(music.data);
}

bool writeWave(const juce::File& path, const Audio& a) {
    juce::TemporaryFile temp(path);
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> file = temp.getFile().createOutputStream();
    if (!file) return false;
    auto options = juce::AudioFormatWriterOptions{}.withSampleRate(sr).withNumChannels(2).withBitsPerSample(24);
    auto writer = format.createWriterFor(file, options);
    if (!writer || !writer->writeFromAudioSampleBuffer(a, 0, a.getNumSamples()) || !writer->flush()) return false;
    writer.reset();
    auto input = temp.getFile().createInputStream();
    if (!input) return false;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(input.release(), true));
    if (!reader || reader->numChannels != 2 || reader->bitsPerSample != 24
        || reader->sampleRate != sr || reader->lengthInSamples != a.getNumSamples()) return false;
    reader.reset();
    return temp.overwriteTargetFileWithTemporary();
}

struct Spectrum {
    double centroid = 0, high = 0, low = 0, power = 0;

    Spectrum(const Audio& a, double time, double seconds) {
        constexpr int size = 4096;
        juce::dsp::FFT fft(12);
        juce::dsp::WindowingFunction<float> window(size, juce::dsp::WindowingFunction<float>::hann);
        std::array<float, 2 * size> data {};
        for (int offset = frames(time); offset + size <= frames(time + seconds); offset += size) {
            std::copy_n(a.getReadPointer(0, offset), size, data.begin());
            window.multiplyWithWindowingTable(data.data(), size);
            fft.performFrequencyOnlyForwardTransform(data.data(), true);
            for (int i = 0; i < size / 2; ++i) {
                const double hz = double(i * sr) / size;
                const double x = data[static_cast<size_t>(i)], e = x*x;
                power += e;
                centroid += e * hz;
                if (hz > 6000) high += e;
                if (hz < 70) low += e;
            }
        }
        centroid /= std::max(power, 1.e-20);
        low /= std::max(power, 1.e-20);
        high /= std::max(power, 1.e-20);
    }
};

void demos(const juce::File& directory) {
    constexpr std::array bank {
        Demo { "01-four-track-guitar-pad.wav", 0, 43 },
        Demo { "02-half-speed-viola-cloud.wav", 8, 48 },
        Demo { "03-reverse-tape-choir.wav", 9, 44 },
        Demo { "04-oxide-garden.wav", 4, 57 }
    };
    for (const auto& demo : bank) {
        auto a = play(demo);
        Spectrum start(a, .1, 3), end(a, demo.duration - 12, 8);
        double dry = db(rms(a, 0, 3)), body = db(rms(a, 7, 11)), tail = db(rms(a, demo.duration - 12, 8));
        const double edge = corner(a);
        check(safe(a) && peak(a) > .71 && peak(a) < .89 && dry > -36 && body > -36 && tail > -65
              && tail < body && end.high < .05 && end.low < .35 && edge < .1 && rms(a, demo.duration-.01, .01) < .001,
              std::string(demo.file) + " analysis", " peak dB=", db(peak(a)), " RMS dB dry/body/tail=", dry, "/", body,
              "/", tail, " centroid Hz=", start.centroid, " to ", end.centroid, " tail sub/treble%=",
              100*end.low, "/", 100*end.high, " max corner=", edge);
        const bool ok = directory.createDirectory().wasOk() && safe(a) && writeWave(directory.getChildFile(demo.file), a);
        check(ok, demo.file, " 48k stereo 24-bit frames=", a.getNumSamples());
    }
}
} // namespace
int main(int argc, char** argv) {
    std::cout << std::fixed << std::setprecision(5);
    juce::File dir = juce::File::getCurrentWorkingDirectory().getChildFile("demos");
    if (argc == 3 && std::string_view(argv[1]) == "--out") {
        dir = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2]));
    } else if (argc != 1) {
        std::cerr << "usage: spool_render [--out dir]\n";
        return 2;
    }
    presets();
    times();
    transport();
    ageing();
    switches();
    edits();
    seamLevel();
    flakes();
    hosts();
    stress();
    demos(dir);
    return failures == 0 ? 0 : 1;
}
