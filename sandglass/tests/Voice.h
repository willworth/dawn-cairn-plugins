#pragma once

// A repeatable vocal exercise for the bench and the panel. Separate consonant,
// breath and voiced sources give us known boundaries for the measurements.
#include "Check.h"

namespace voice {
using namespace check;

enum Sound { ess, sh, tee, breath, ch };
struct Syllable {
    double start, duration;
    Sound sound;
    float centre, pitch, strength, f1, f2;
    double length() const { return sound == tee ? .034 : sound == breath ? duration : sound == sh ? .15 : sound == ch ? .095 : .12; }
};
constexpr std::array<Syllable, 14> score {{
    {.04, .53, ess, 6800, 164.81f, .9f, 530, 1300},
    {.56, .38, tee, 8300, 185, .54f, 395, 1850},
    {.95, .72, sh, 3960, 220, .88f, 690, 1180},
    {1.70, .52, ess, 7320, 196, .55f, 390, 2120},
    {2.24, .33, tee, 7910, 185, .77f, 550, 1080},
    {2.59, .67, ess, 6210, 164.81f, .82f, 470, 1600},
    {3.32, .36, breath, 1250, 0, .28f, 0, 0},
    {3.72, .51, ch, 4400, 146.83f, .48f, 520, 1130},
    {4.25, .48, ess, 6790, 185, .42f, 580, 1390},
    {4.75, .40, tee, 8950, 196, .85f, 340, 2310},
    {5.16, .69, ess, 7550, 246.94f, 1, 675, 1220},
    {5.93, .41, sh, 3810, 220, .64f, 610, 1160},
    {6.36, .51, tee, 8100, 196, .48f, 380, 1890},
    {6.90, .95, ess, 6990, 164.81f, .82f, 670, 1210}
}};

// Two resonances fed with noise. Direct form, independent of the plugin's filter.
struct Hiss {
    float b, a1, a2, z1 = 0, z2 = 0;
    Hiss(float hz, float q) {
        const float w = tau*hz/sr, a = std::sin(w)/(2*q);
        b = a/(1+a);
        a1 = -2*std::cos(w)/(1+a);
        a2 = (1-a)/(1+a);
    }
    float tick(float x) {
        const float y = b*x+z1;
        z1 = z2-a1*y;
        z2 = -b*x-a2*y;
        return y;
    }
};

inline Samples air(float centre, int n, Random& rng, float q = 3.8f) {
    Samples a(n);
    Hiss first(centre*.955f, q), second(centre*1.045f, q);
    for (auto& sample : a) sample = both(second.tick(first.tick(rng.bipolar())));
    const float gain = .14f/float(rms(a));
    for (auto& x : a) x = both(gain*x.l);
    return a;
}

inline Samples sing() {
    Samples x(8*sr);
    Random rng;
    for (const auto& s : score) {
        const int start = int(std::round(s.start*sr)), length = int(std::round(s.length()*sr));
        const auto hiss = air(s.centre, length, rng, s.sound == breath ? 1.f : s.sound == tee ? 2.4f : 3.8f);
        const float slope = s.sound == tee || s.sound == ch ? 1300.f : s.sound == breath ? 6.f : 180.f;
        for (int i = 0; i < length; ++i) {
            const float t = float(i)/sr, u = float(i)/length;
            const float env = smooth(t*slope)*smooth(4*(1-u))*(1-.38f*u+.08f*std::sin(tau*22*t));
            const float edge = s.sound==ch ? 1.f+.85f*std::exp(-t*140) : 1.f;
            x[start+i] = both(hiss[i].l*s.strength*env*edge);
        }
        if (s.sound == breath) continue;
        // A little voice overlaps the hiss so Split and Wide have something
        // different to do. The two formants change as the mouth opens.
        double phase = 0;
        for (int i = 0; i < int(s.duration*sr); ++i) {
            const float t = float(i)/sr, u = t/float(s.duration);
            const float f = s.pitch*(1-.07f*std::exp(-23*t)+.009f*std::sin(tau*5.25f*t)*smooth(4*t)-.014f*u*u);
            phase += 2*std::numbers::pi*f/sr;
            float body = 0;
            for (int h = 1; h <= 36; ++h) {
                const auto shape = [&](float centre, float width) {
                    const float z = (f*h-centre)/width;
                    return std::exp(-z*z);
                };
                const float brightness = .74f+.22f*std::sin(tau*1.35f*u)+.18f*std::sin(tau*3.2f*u);
                const auto weight = .62f/h + .48f*shape(s.f1*(1.12f-.19f*u), 116)
                    + .24f*shape(s.f2, 185) + .12f*brightness*shape(3010+245*std::sin(tau*u), 370);
                body += weight*float(std::sin(phase*h+.24*h));
            }
            const float overlap = s.sound==sh ? .21f : .14f;
            const float phrase = (.93f-.4f*u+.16f*std::sin(tau*(1.4f*u+.1f))+.065f*std::sin(tau*6.7f*t));
            const float env = smooth(55*t)*smooth((float(s.duration)-t)*9)*phrase
                            * (overlap+(1-overlap)*smooth((t-float(s.length())+.034f)*16));
            const float y = .23f*env*s.strength*(body+(.04f+.038f*std::sin(tau*1.8f*u))*rng.bipolar());
            x[start+i].l += y;
            x[start+i].r += y;
        }
    }
    return x;
}
} // namespace voice
