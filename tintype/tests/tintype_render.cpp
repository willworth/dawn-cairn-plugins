#include "Tintype.h"
#include "Check.h"

using namespace check;
using namespace tintype;
using Synth = Tintype;

namespace {
std::vector<float> makeObject(int rate, bool cup) {
    std::vector<float> mono(static_cast<size_t>(2 * rate));
    for (int i = 0; i < 2 * rate; ++i) {
        const float t = float(i) / rate - .125f;
        if (t <= 0) continue;
        const float angle = tau * (cup ? 603.25f : 220.f) * t;
        mono[static_cast<size_t>(i)] = .31f * smooth(t * 410.f) * (std::sin(angle) * std::exp(-t * 1.44f)
            + .62f * std::sin(angle * (cup ? 2.81f : 2.f)) * std::exp(-t * 4.5f)
            + .47f * std::sin(angle * (cup ? 4.35f : 3.f)) * std::exp(-t * 7.2f));
    }
    return mono;
}

template <class Callback>
Samples run(Synth& synth, int n, int block, Synth::Settings p, Callback event, int rate = sr) {
    synth.prepare(static_cast<float>(rate));
    Samples result(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        if (i % block == 0) synth.update(p);
        event(i, synth);
        result[static_cast<size_t>(i)] = synth.process({});
        if ((i + 1) % block == 0) synth.publish();
    }
    synth.publish();
    return result;
}
} // namespace

int main(int argc, char** argv) {
    if (!options(argc, argv)) return 2;
    for (size_t i = 0; i < stock().size(); ++i) test(stock()[i].valid(), names[i]);
    Plate print;
    for (int rate : {22050, 44100, 48000, 96000, 192000}) {
        const auto label = " at " + std::to_string(rate);
        const auto note = makeObject(rate, false);
        const auto cup = makeObject(rate, true);
        test(expose(note, rate, print) && std::abs(print.root - 220.f) < 2.f, "Harmonic fingerprint root" + label);
        test(expose(cup, rate, print) && std::abs(print.root - 603.25f) < 2.f, "Inharmonic fingerprint root" + label);
        bool overtone = false;
        for (size_t i = 0; i < Plate::partials; ++i) {
            if (std::abs(print.ratio[i] - 2.81f) < .02f) {
                overtone = print.amplitude[0][i] > .25f && print.amplitude[0][i] > 4.f * print.amplitude.back()[i];
            }
        }
        test(overtone, "Non-integer ringing mode decays independently" + label);
    }
    Plate saved = print;
    for (int rate : {44100, 48000, 96000}) {
        std::vector<float> signal(static_cast<size_t>(rate));
        float error = 0;
        for (int key : {28, 30, 31, 40, 57, 69, 81, 88, 95}) {
            const auto pitch = hz(key);
            for (int i = 0; i < rate; ++i) signal[static_cast<size_t>(i)] = pluck(float(i) / rate, pitch, 1.8f);
            if (!expose(signal, rate, print)) { error = 1200.f; break; }
            error = std::max(error, 1200.f * std::abs(std::log2(print.root / pitch)));
        }
        test(error < 12.f, "Bass through the top of a keyboard within 12 cents at " + std::to_string(rate));
    }
    print = saved;
    std::vector<float> silent(sr);
    test(!expose(silent, sr, print) && saved == print, "Silence leaves a previous print untouched");
    test(!expose({}, sr, print) && !expose(silent, 0, print), "Bad audio refused");
    Random r;
    for (auto& f : silent) f = .55f * r.bipolar();
    test(expose(silent, sr, print) && print.valid(), "Unpitched noise makes a playable print");
    auto corrupt = saved;
    corrupt.ratio[1] = std::numeric_limits<float>::quiet_NaN();
    test(!corrupt.valid(), "Damaged plate rejected");
    Synth synth;
    synth.album.publish(saved);
    auto p = Synth::presets[0].values;
    p[Synth::usePrint] = 1;
    p[Synth::focus] = 0;
    p[Synth::fixed] = 1;
    p[Synth::position] = 0;
    p[Synth::grain] = 0;
    p[Synth::width] = 0;
    p[Synth::fade] = p[Synth::halo] = 0;
    auto note = [](int i, Synth& s) {
        if (i == 23) s.event({0x90, 57, 110});
        if (i == sr) s.event({0x80, 57});
    };
    auto a = run(synth, sr * 2, 37, p, note);
    auto b = run(synth, sr * 2, 512, p, note);
    test(difference(a, b) == 0, "Identical note across odd and normal host blocks");
    test(peak(std::span(a).first(23)) == 0 && peak(std::span(a).subspan(23, 64)) > .001, "Sample offset honoured");
    auto section = region(a, .12, .98);
    test(at(section, 220) > .08 && at(section, 603.25f) < .001, "Plays the key, not the source pitch");
    test(at(section, 618.2f) > .035 && at(section, 660.f) < .001, "Natural metal colour");
    test(std::all_of(a.begin(), a.end(), [](auto f) {return f.l == f.r;}), "Width zero is mono");
    p[Synth::focus] = 1;
    auto tuned = run(synth, sr * 2, 64, p, note);
    test(at(region(tuned, .12, .98), 660) > .035 && at(region(tuned, .12, .98), 618.2f) < .001, "Focus pulls the mode into tune");
    p[Synth::release] = 100;
    auto pedal = run(synth, sr * 3, 64, p, [&](int i, Synth& s) {
        note(i, s);
        if (i == 999) s.event({0xb0, 64, 127});
        if (i == sr + 1) s.event({0xe0, 127, 127});
        if (i == sr * 2) s.event({0xb0, 64, 0});
    });
    test(at(region(pedal, 1.2, 1.98), 246.94f) > .08, "Pitch bend reaches two semitones during pedal sustain");
    test(peak(region(pedal, 2.35, 3)) == 0, "Sustain pedal up releases");
    p[Synth::latch] = 1;
    auto latch = run(synth, sr * 3, 193, p, [&](int i, Synth& s) {
        note(i, s);
        if (i == 2 * sr) s.event({0x90, 57, 65});
    });
    test(rms(region(latch, 1.2, 1.9)) > .04 && peak(region(latch, 2.35, 3)) == 0, "Touch-to-hold, touch-to-release");
    auto dense = run(synth, sr, 128, p, [](int i, Synth& s) {
        if (i < 30000 && i % 100 == 0) s.event({0x90, (i / 100) % 128, 127});
    });
    test(peak(dense) < 1 && synth.view.voices == 16, "Voice stealing is bounded at 16");
    synth.event({Synth::hush});
    test(synth.process({}).peak() == 0, "Hush kills every note");
    for (const auto& patch : Synth::presets) {
        const auto chord = run(synth, 3 * sr, 256, patch.values, [](int i, Synth& s) {
            if (i == 0) for (int key : {48, 55, 62, 65}) s.event({0x90, key, 88});
            if (i == 2 * sr) s.event({0xb0, 123, 0});
        });
        std::cout << "      peak " << peak(chord) << ", rms " << rms(chord) << '\n';
        test(peak(chord) < .96f && rms(chord) > .018 && rms(chord) < .29, patch.name);
    }
    torture<Synth>();
    if (!destination.empty()) {
        for (int k : {0, 2, 5, 6}) {
            const auto& patch = Synth::presets[static_cast<size_t>(k)];
            const auto demo = run(synth, 7 * sr, 64, patch.values, [](int i, Synth& s) {
                if (i == sr / 10) s.event({0x90, 57, 80});
                if (i == 2 * sr) s.event({0x80, 57});
                if (i == int(2.5 * sr)) for (int key : {50, 57, 64, 65}) s.event({0x90, key, 82});
                if (i == 5 * sr) s.event({0xb0, 123, 0});
            });
            wav(std::string(patch.name) + ".wav", demo);
        }
        auto q = Synth::presets[0].values;
        q[Synth::usePrint] = 1;
        q[Synth::focus] = 0;
        q[Synth::grain] = .42f;
        const auto object = makeObject(sr, true);
        Plate source;
        test(expose(object, sr, source), "Demo object exposed");
        synth.album.publish(source);
        auto printed = run(synth, 7 * sr, 128, q, [](int i, Synth& s) {
            if (i == 2 * sr) s.event({0x90, 57, 108});
            if (i == 3 * sr) s.event({0x80, 57});
            if (i == 4 * sr) for (int key : {50, 57, 64}) s.event({0x90, key, 88});
            if (i == 5 * sr) s.event({0xb0, 123, 0});
        });
        for (size_t j = 0; j < object.size(); ++j) printed[j] = both(object[j] * .61f * smooth(float(object.size() - j) / 1500.f));
        wav("Object to keyboard.wav", printed);
    }
    return result();
}
