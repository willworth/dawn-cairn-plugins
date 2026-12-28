#include "Patter.h"
#include "Check.h"

using namespace check;
using namespace patter;
using FX = Patter;

namespace {
constexpr std::array<double, 6> taps {.0, .262, .504, .742, 1.029, 1.219};
constexpr std::array<int, 6> lanes {0, 2, 1, 0, 1, 2};
constexpr std::array<int, 6> velocities {112, 62, 86, 102, 74, 45};

float tap(int lane, float elapsed) {
    constexpr std::array<float, 3> f {165, 1210, 5800};
    return .38f * std::sin(tau * f[static_cast<size_t>(lane)] * elapsed) *
           smooth(780 * elapsed) * std::exp(-42.f * elapsed);
}

Samples play(FX& fx, int rate, int block, FX::Settings p, bool fromAudio, bool pads = false, bool invert = true) {
    fx.prepare(static_cast<float>(rate));
    Samples output(static_cast<size_t>(rate * 4));
    for (int i = 0; i < rate * 4; ++i) {
        if (i % block == 0) fx.update(p);
        if (i == 0) fx.event({FX::record});
        if (i == rate * 17 / 10) fx.event({FX::record});
        if (i == rate * 2) fx.event({FX::preview});
        if (i == rate * 35 / 10) fx.event({FX::preview});
        float value = 0;
        for (size_t j = 0; j < taps.size(); ++j) {
            const int sample = static_cast<int>(std::llround((taps[j] + .2) * rate));
            if (fromAudio && i >= sample && i - sample < .14 * rate)
                value += tap(lanes[j], float(i - sample) / rate) * velocities[j] / 127.f;
            if (i != sample || fromAudio) continue;
            if (pads) fx.event({FX::pad, lanes[j], velocities[j]});
            else fx.event({0x99, noteNumbers[static_cast<size_t>(lanes[j])], velocities[j]});
        }
        output[static_cast<size_t>(i)] = fx.process({value, invert ? -value : value});
        if ((i + 1) % block == 0) fx.publish();
    }
    fx.publish();
    return output;
}
} // namespace

int main(int argc, char** argv) {
    if (!options(argc, argv)) return 2;
    const auto settings = FX::presets[0].values;
    FX fx;
    auto first = play(fx, sr, 37, settings, false);
    auto take = fx.pattern();
    test(take.valid() && take.duration == 1500000 && take.size == 6, "First tap defines beat one, not the Record button");
    bool same = true;
    for (size_t i = 0; i < taps.size(); ++i)
        same = same && take.hits[i] == Hit{static_cast<uint32_t>(std::llround(taps[i] * 1.e6)), lanes[i], velocities[i]};
    test(same, "Exact unquantised times, lanes and velocities");
    test(rms(region(first, 2.0, 3.5)) > .01, "Audible loop");
    FX other;
    auto second = play(other, sr, 512, settings, false, true);
    test(difference(first, second) == 0, "UI pads and MIDI sound identical across 37 and 512 samples");
    for (int rate : {32000, 44100, 48000, 96000, 192000}) {
        FX audio;
        auto y = play(audio, rate, 137, settings, true);
        auto captured = audio.pattern();
        const auto description = " at " + std::to_string(rate);
        test(captured.valid() && captured.size == 6, "Six real attacks, no duplicates" + description);
        bool assigned = true;
        for (size_t i = 0; i < taps.size(); ++i) {
            const auto& h = captured.hits[i];
            if (h.lane != lanes[i]) std::cout << "    attack " << i << " got " << h.lane << " expected " << lanes[i] << '\n';
            assigned = assigned && h.lane == lanes[i] && std::abs(.000001 * h.us - taps[i]) < .002;
        }
        test(assigned, "Opposite-polarity stereo sorted and timed within 2 ms" + description);
        test(peak(y) < .99f && rms(y) > .005, "Headroom" + description);
    }
    FX one;
    one.prepare(sr);
    one.update(settings);
    one.event({FX::record});
    for (int i = 0; i < sr; ++i) {
        const float t = float(i) / sr;
        one.process(both(.18f * smooth(t * 70.f) * std::sin(tau * 180 * t)));
    }
    one.event({FX::record});
    test(one.pattern().size == 1, "Smooth onset triggers once on a sustained note");
    one.event({FX::record});
    for (int i = 0; i < sr; ++i) one.process(both(.0006f * std::sin(float(i))));
    one.event({FX::record});
    test(one.pattern().size == 1, "A silent take keeps the previous performance");
    one.event({FX::record});
    for (int i = 0; i < sr * 8 / 10; ++i) {
        const float strength = (i / (sr / 10)) % 2 == 0 ? 1.f : .1f;
        one.process(both(strength * tap(1, float(i % (sr / 10)) / sr)));
    }
    one.event({FX::record});
    const auto ghosts = one.pattern();
    test(ghosts.size == 8 && ghosts.hits[1].velocity < ghosts.hits[0].velocity, "Quiet strokes 20 dB below adjacent accents");
    auto dry = settings;
    dry[FX::direct] = 1;
    dry[FX::kit] = dry[FX::output] = 0;
    one.update(dry);
    for (int i = 0; i < sr / 4; ++i) one.process({});
    const auto signal = one.process({.97f, -.98f});
    test(signal.l == .97f && signal.r == -.98f, "Dry-only monitoring returns to exact unity");

    auto three = settings;
    three[FX::metre] = 1;
    auto six = three;
    six[FX::metre] = 2;
    auto a = FX::grid(three, 110), b = FX::grid(six, 110);
    test(a.bpm(take) == 120 && b.bpm(take) == 120 && a.measure.group == 1 && b.measure.group == 3, "3/4 and 6/8 have different groups at the same quarter tempo");
    bool equivalent = true;
    for (int i = 0; i < take.size; ++i)
        equivalent = equivalent && a.position(take, i) == b.position(take, i);
    test(equivalent, "Regrouping never moves a tap");
    six[FX::pull] = 1;
    six[FX::sync] = 1;
    const auto tight = FX::grid(six, 90);
    test(tight.seconds(take) == 2 && std::abs(tight.position(take, 1) - 1. / 6) < 1.e-7, "Host tempo and full grid pull");
    test(FX::grid(six, 0).seconds(take) == 1.5, "Absent host leaves timing alone");

    fx.event({FX::clear});
    test(fx.pattern().size == 0, "Clear");
    fx.event({FX::undo});
    test(fx.pattern().size == 6, "Undo brings the performance back");
    fx.event({FX::moveHit, 3 + 1, 675000});
    test(fx.pattern().valid() && fx.pattern().hits[2] == Hit{675000, 1, velocities[1]}, "Reorder a hit without losing touch");
    fx.event({FX::undo});
    test(fx.pattern().hits == take.hits, "Undo restores pre-drag timing");
    fx.event({FX::eraseHit, 0});
    test(fx.pattern().valid() && fx.pattern().hits[0].us == 262000 && fx.pattern().duration == 1500000, "Remove the downbeat without closing the space");
    fx.event({FX::addHit, 0, 143000});
    test(fx.pattern().size == 6 && fx.pattern().hits[0].us == 143000 && fx.pattern().valid(), "Add a missing hit before the first one");
    fx.prepare(96000);
    test(fx.pattern().duration == 1500000, "Sample rate changes keep the performance");
    auto invalid = take;
    invalid.hits[1].us = invalid.duration;
    test(!fx.restore(invalid) && fx.pattern().size == 6, "Malformed session data rejected");
    FX restored;
    test(restored.restore(take) && restored.pattern().hits == take.hits, "Host save immediately after restore is consistent");
    restored.prepare(sr);
    restored.update(settings);
    restored.publish();
    test(restored.view.state == FX::live && restored.pattern().size == 6, "Recalled hit timing never auto-plays");
    restored.event({0xb0, 64, 127});
    restored.event({0xb0, 64, 127});
    restored.publish();
    test(restored.view.state == FX::armed, "Pedal listens to down edges only");
    for (int i = 0; i < Pattern::limit; ++i) {
        restored.event({FX::pad, i % 3, 83});
        restored.process({});
    }
    restored.publish();
    test(restored.pattern().size == Pattern::limit && restored.pattern().valid() && restored.view.full,
         "Full take stops and saves automatically");
    for (const auto& patch : FX::presets) {
        FX engine;
        const auto example = play(engine, sr, 128, patch.values, true);
        test(peak(example) < .98f && rms(region(example, 2., 3.5)) > .005, patch.name);
    }
    torture<FX>();
    if (!destination.empty()) {
        for (int version = 0; version < 3; ++version) {
            auto patch = settings;
            patch[FX::guide] = version == 0 ? 0.f : 1.f;
            patch[FX::metre] = static_cast<float>(version);
            if (version != 0) patch[FX::kit] = .55f;
            FX demo;
            const auto audio = play(demo, sr, 96, patch, version == 0, false, false);
            wav(std::array<std::string, 3>{"Audio to paper.wav", "In three.wav", "In two.wav"}[static_cast<size_t>(version)], audio);
        }
    }
    return result();
}
