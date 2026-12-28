#include "Afterword.h"
#include "Check.h"

using namespace check;
using FX = afterword::Afterword;

namespace {
template <class Input>
Samples run(FX& fx, int n, int block, FX::Settings p, Input input, int rate = sr) {
    fx.prepare(static_cast<float>(rate));
    Samples output(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        if (i % block == 0) fx.update(p);
        output[static_cast<size_t>(i)] = fx.process(input(i, fx));
        if ((i + 1) % block == 0) fx.publish();
    }
    fx.publish();
    return output;
}
float vowel(float t, float f) {
    const float vibrato = .045f * std::sin(tau * t * 5.f);
    float y = 0;
    for (int h = 1; h <= 16; ++h) {
        const auto freq = h * f;
        const auto z = (freq - 525.f) / 118.f, q = (freq - 1190.f) / 184.f;
        const auto weight = 1.f / h + .72f * std::exp(-z * z) + .36f * std::exp(-q * q);
        y += weight * std::sin(tau * freq * t + h * vibrato);
    }
    return .102f * y * smooth(t * 19.f);
}
} // namespace

int main(int argc, char** argv) {
    if (!options(argc, argv)) return 2;
    FX fx;
    auto p = FX::presets[1].values;
    p[FX::wetOnly] = 1;
    auto phrase = [](int i, FX&) {
        const float t = float(i) / sr;
        return t < .65f ? both(.21f * std::sin(tau * (t < .28f ? 162.f : 441.f) * t)) : Frame{};
    };
    const auto a = run(fx, 3 * sr, 37, p, phrase);
    const auto b = run(fx, 3 * sr, 1024, p, phrase);
    test(difference(a, b) == 0, "Identical output across 37 and 1024 sample hosts");
    test(fx.view.replies == 1, "One and only one answer to one ending");
    test(peak(region(a, 0, .733)) == 0, "No wet sound while the source plays or during the requested pause");
    test(at(region(a, .86, 1.06), 441) > .10 && at(region(a, .86, 1.06), 162) < .001, "Last part heard first");
    test(at(region(a, 1.2, 1.3), 162) > .10 && at(region(a, 1.2, 1.3), 441) < .001, "First part heard last");
    test(peak(region(a, 1.6, 3.)) == 0, "No recirculation");
    auto pause = [&](int i, FX& f) {
        if (i >= sr && i < sr * 2) return both(.15f * std::sin(tau * 236 * (float(i) / sr)));
        return phrase(i, f);
    };
    auto gated = run(fx, sr * 3, 64, p, pause);
    test(peak(region(gated, 1.045, 2)) < .00004f && fx.view.replies == 2, "New phrase interrupts and re-arms");
    auto quiet = run(fx, 2 * sr, 73, p, [](int i, FX&) {
        const auto level = i < sr / 2 ? .82f : (i > sr * 7 / 10 && i < sr ? .009f : 0.f);
        return both(level * std::sin(.057f * float(i)));
    });
    test(peak(region(quiet, .75, .99)) < .00004f && fx.view.replies == 2,
         "A soft phrase after a loud one also closes the reply");
    auto low = run(fx, sr, 128, p, [](int i, FX&) { return both(i < sr / 2 ? .0003f : 0); });
    test(peak(low) == 0 && fx.view.replies == 0, "No response to sub-floor noise");
    p[FX::manual] = 1;
    test(peak(run(fx, 2 * sr, 128, p, phrase)) == 0, "Hand mode waits");
    auto pedal = run(fx, 2 * sr, 128, p, [&](int i, FX& f) {
        if (i == sr || i == sr + 100) f.event({0xb0, 64, 127});
        if (i == int(1.33 * sr)) f.event({FX::cut});
        return phrase(i, f);
    });
    test(peak(pedal) > .05f && fx.view.replies == 1, "CC64 edge triggers once");
    test(peak(region(pedal, 1.38, 2)) == 0, "Cut falls silent");
    p[FX::manual] = 0;
    p[FX::wetOnly] = 0;
    p[FX::send] = 0;
    const auto dry = run(fx, 2 * sr, 201, p, phrase);
    bool exact = true;
    for (int i = 0; i < 2 * sr; ++i) exact = exact && dry[static_cast<size_t>(i)].l == phrase(i, fx).l;
    test(exact, "Dry at unity is bit-transparent");
    fx.event({FX::cut});
    p[FX::wetOnly] = 1;
    fx.update(p);
    for (int i = 0; i < sr / 4; ++i) fx.process(both(.95f));
    const auto muted = fx.process(both(.95f));
    p[FX::wetOnly] = 0;
    fx.update(p);
    for (int i = 0; i < sr / 4; ++i) fx.process(both(.95f));
    test(muted.peak() == 0.f && fx.process(both(.95f)).l == .95f, "Wet only automation reaches true silence and unity");
    p[FX::send] = 1;
    p[FX::wetOnly] = 1;
    p[FX::length] = 2;
    p[FX::pitch] = 0;
    auto shifted = run(fx, 3 * sr, 257, p, [](int i, FX&) {
        const float t = float(i) / sr;
        return t < .8f ? Frame{.2f * std::sin(tau * 320 * t), 0} : Frame{};
    });
    const auto octave = region(shifted, 1.18, 2.26);
    test(at(octave, 160) > .06 && at(octave, 320) < .01, "Half-speed pitch at twice the length");
    test(std::all_of(shifted.begin(), shifted.end(), [](auto f) { return f.r == 0; }), "No leakage into an empty channel");
    auto high = p;
    high[FX::pitch] = 2;
    high[FX::length] = .5f;
    const auto up = run(fx, 2 * sr, 125, high, [](int i, FX&) {
        const auto t = double(i) / sr;
        return t < .8 ? both(.2f * float(std::sin(tau * 19000. * t) + std::sin(tau * 650. * t))) : Frame{};
    });
    const auto bright = region(up, .99, 1.21);
    test(at(bright, 1300) > .14 && at(bright, 10000) < .001, "High octave suppresses folded treble");
    auto clean = p;
    clean[FX::pitch] = 1;
    clean[FX::scatter] = 0;
    for (int rate : {44100, 48000, 96000}) {
        double weakest = 1;
        for (int key : {33, 40, 46, 52, 60, 69, 76, 82, 91}) {
            const auto freq = hz(key);
            auto answer = run(fx, rate * 2, 73, clean, [=](int i, FX&) {
                const auto x = i < rate * 3 / 5 ? .23f * std::sin(tau * freq * (float(i) / rate)) : 0.f;
                return Frame {x, -x};
            }, rate);
            weakest = std::min(weakest, rms(region(answer, 1., 1.7, rate)));
        }
        test(weakest > .08, "Clean stretch has no pitch cancellation even in side-only audio at " + std::to_string(rate));
    }
    auto longP = p;
    longP[FX::reach] = 2400;
    longP[FX::length] = 3;
    longP[FX::pause] = 800;
    longP[FX::scatter] = 1;
    const auto longRun = run(fx, 18 * sr, 231, longP, [](int i, FX&) {
        return i > 5 * sr && i < 8 * sr ? both(.3f * std::sin(.037f * float(i))) : Frame{};
    });
    test(fx.view.replies == 1 && rms(region(longRun, 14., 15.)) > .01 && peak(region(longRun, 16.3, 18.)) == 0,
         "Longest answer survives ring wrap");
    for (const auto& patch : FX::presets) {
        auto q = patch.values;
        q[FX::wetOnly] = 1;
        const auto audio = run(fx, sr * 4, 97, q, phrase);
        test(rms(audio) > .001 && peak(audio) < .91 && fx.view.replies == 1, patch.name);
    }
    torture<FX>();
    if (!destination.empty()) {
        for (int k : {0, 1, 2, 5}) {
            const auto& patch = FX::presets[static_cast<size_t>(k)];
            const auto sample = run(fx, 10 * sr, 64, patch.values, [k](int i, FX&) {
                const float t = static_cast<float>(i) / sr;
                const float s = t < 3.6f ? t - .13f : t - 3.6f;
                if (s < 0 || s > 1.32f) return Frame{};
                const auto f = t < 3.6f ? 146.83f : 196.f;
                const float raw = k == 1 ? pluck(s, f, .98f) : vowel(s, f * (1.f + .02f * s));
                return both(raw * smooth((1.32f - s) * 29.f));
            });
            wav(std::string(patch.name) + ".wav", sample);
        }
    }
    return result();
}
