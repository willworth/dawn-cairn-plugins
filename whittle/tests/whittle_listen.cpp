// A short walk through the instrument. These are isolated notes and a chord,
// separate from the exercises, so listening to the demo gives away no target.
#include "Whittle.h"
#include "Check.h"

#include <string>

namespace {
using namespace whittle;
using check::Samples;
constexpr auto rate = check::sr;

struct Listening {
    Engine engine;
    Samples reel;
    Listening() { engine.prepare(rate); }

    void example(Patch p, double hold, double end, std::initializer_list<int> notes, int stage) {
        engine.reset(17);
        engine.update(effective(p, stage), 106.);
        for (auto note : notes) engine.event({0x90, note, 96});
        const auto length = static_cast<int>(std::lround(rate * end));
        const auto release = static_cast<int>(std::lround(rate * hold));
        Samples sound;
        sound.reserve(static_cast<size_t>(length));
        for (int i = 0; i < length; ++i) {
            if (i == release) for (auto note : notes) engine.event({0x80, note, 0});
            auto x = engine.process();
            const auto still = static_cast<float>(length-i-1);
            const auto gain = dawn::smooth(still / (rate * .12f));
            sound.push_back({x.l * gain, x.r * gain});
        }
        check::test(check::rms(sound) > .001 && check::peak(sound) < .78f && !engine.recoveries(),
                    "Audible, unclipped listening example at stage " + std::to_string(stage));
        reel.insert(reel.end(), sound.begin(), sound.end());
    }
};
}

int main(int argc, char** argv) {
    if (!check::options(argc, argv)) return 2;
    Listening d;
    auto p = defaults();
    // 0–3 s. Same low note, same open filter. Reduce the louder square a
    // little in this demo so the listener can concentrate on the missing octave.
    d.example(p, 1.15, 1.5, {45}, 1);
    p[wave1] = pulse; p[output] = -4.7f;
    d.example(p, 1.15, 1.5, {45}, 1);
    // 3–7 s. Start in the same place. Change only how quickly the filter closes.
    p = defaults(); p[cutoff] = 290.f; p[resonance] = .34f;
    p[envAmount] = 4.f; p[filterA] = 7; p[filterD] = 360;
    d.example(p, 1.7, 2, {45}, 2);
    p[filterD] = 1650;
    d.example(p, 1.7, 2, {45}, 2);
    // 7–9 s. Close the amplifier instead. The brief opening stays bright.
    p[envAmount] = 0; p[cutoff] = 4500; p[resonance] = 0;
    p[ampD] = 1650; p[ampS] = .02f;
    d.example(p, 1.7, 2, {45}, 3);
    check::wav("01 Hear the difference.wav", d.reel);
    const auto first = d.reel.size();

    // 9–15 s. A bare held chord, then its two-oscillator version in stereo.
    p = defaults(); p[wave1] = pulse; p[width1] = .41f;
    p[ampA] = 110; p[ampR] = 490; p[cutoff] = 1380;
    p[envAmount] = 1.5f; p[filterD] = 960; p[resonance] = .21f;
    p[output] = -4;
    d.example(p, 1.6, 2.4, {50,57,65}, 3);
    p[unison] = 3; p[detune] = 7; p[spread] = .83f;
    p[level2] = .48f; p[coarse2] = 12; p[fine2] = -7;
    p[lfo1Wave] = lfoTriangle; p[lfo1Rate] = .73f; p[lfo1Width] = .14f;
    p[drive] = 3; p[chorusMix] = .41f;
    p[delayMix] = .24f; p[delayTime] = 312; p[delayFeedback] = .39f;
    p[pingPong] = 1; p[tone] = 3600; p[ampR] = 1050;
    d.example(p, 2.03, 3.6, {50,57,65}, 8);
    check::wav("02 Spread and echo.wav", {d.reel.begin() + static_cast<std::ptrdiff_t>(first), d.reel.end()});
    // One fixed gain for the whole reel. The meter and matcher never depend on these demo WAVs.
    check::wav("First listen.wav", d.reel);
    return check::result();
}
