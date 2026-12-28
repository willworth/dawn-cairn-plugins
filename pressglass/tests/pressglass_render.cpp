#include "Pressglass.h"
#include "Check.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

using namespace check;
using FX = pressglass::Pressglass;
using Settings = FX::Settings;
namespace fs = std::filesystem;

namespace {
constexpr std::array types {FX::vca, FX::fet, FX::opto, FX::variMu};
constexpr std::array names {"Opto", "FET", "VCA", "Vari-Mu"};
constexpr double cycle = 2 * std::numbers::pi;
float tone(int i, double f = 1000, int rate = sr) { return float(std::cos(cycle * i * f / rate)); }
double db(double x) { return 20 * std::log10(std::max(x, 1.e-12)); }
float gr(FX& fx) { return -fx.view.reductionNow.load(); }

Settings setup(FX::Topology type) {
    auto p = FX::presets[0].values;
    p[FX::topology] = float(type);
    p[FX::threshold] = -20;
    p[FX::match] = 0;
    return p;
}

Samples render(FX& fx, const Samples& input, Settings p, int block = 137, int repeats = 1) {
    fx.prepare(sr);
    Samples audio(input.size());
    for (int pass = 0; pass < repeats; ++pass) {
        for (size_t i = 0; i < input.size(); ++i) {
            if (i % block == 0) fx.update(p);
            audio[i] = fx.process(input[i]);
            if ((i + 1) % block == 0) fx.publish();
        }
        fx.publish();
    }
    return audio;
}

struct Times { double up = 0, down = 0; };

Times burst(FX& fx, Settings p, int rate) {
    fx.prepare(float(rate));
    fx.update(p);
    const auto c = FX::character(p);
    Times result;
    std::vector<float> attack(size_t(std::max(rate, int(rate * c.attackMs * .01))));
    for (size_t i = 0; i < attack.size(); ++i) {
        fx.process(both(dbGain(-10) * tone(int(i), 1000, rate)));
        attack[i] = gr(fx);
    }
    const double full = attack.back();
    // Start at a crest. Otherwise the wait for the first peak can be many
    // times longer than the entire FET attack. Interpolate the crossing.
    double prev = 0;
    const auto crossing = [&](int i, double v, double target) {
        return (i + (target - prev) / (v - prev)) * 1000. / rate;
    };
    const double target = full * std::exp(-1.);
    for (size_t i = 0; i < attack.size(); ++i) {
        const double v = attack[i];
        if (v >= full-target) { result.up = crossing(int(i), v, full-target); break; }
        prev = v;
    }
    prev = full;
    for (int i = 0; i < rate * c.releaseMs * .002; ++i) {
        fx.process({});
        const double v = gr(fx);
        if (v <= target) { result.down = crossing(i, v, target); break; }
        prev = v;
    }
    return result;
}

void times(FX& fx) {
    std::cout << "Type     Asked A/R ms   Panel A/R ms   Measured A/R ms at 48 kHz\n";
    std::array<Times, 4> measured {};
    for (const auto type : types) {
        const auto p = setup(type);
        const auto c = FX::character(p);
        const auto t = measured[type] = burst(fx,p,sr);
        std::cout << std::setw(7) << names[type] << "  10/120         " << c.attackMs << "/" << c.releaseMs
                  << "    " << t.up << "/" << t.down << '\n';
    }
    for (const auto type : types) {
        bool ok = true;
        constexpr std::array requests {Times{10,120}, Times{.05,20}, Times{.3,20}, Times{2,30},
                                       Times{4,70}, Times{6,80}, Times{30,400}, Times{250,2500}};
        for (auto pair : requests) {
            auto p = setup(type);
            p[FX::attack] = float(pair.up);
            p[FX::release] = float(pair.down);
            const auto c = FX::character(p);
            const auto t = pair.up == 10 ? measured[type] : burst(fx,p,sr);
            const bool close = std::abs(t.up / c.attackMs - 1) < .20 && std::abs(t.down / c.releaseMs - 1) < .20;
            if (!close)
                std::cout << names[type] << " asked " << pair.up << "/" << pair.down
                          << " panel " << c.attackMs << "/" << c.releaseMs << " measured " << t.up << "/" << t.down << '\n';
            if (type == FX::opto) ok &= t.up >= 9.5;
            ok &= close && (type != FX::vca || (c.attackMs == p[FX::attack] && c.releaseMs == p[FX::release]));
        }
        for (float attack : {.05f, 10.f, 170.f}) {
            for (float ratio : {1.5f, 4.f, 12.f, 20.f}) {
                auto p = setup(type);
                p[FX::ratio] = ratio;
                p[FX::attack] = attack;
                p[FX::knee] = ratio > 4 ? 24 : 0;
                const auto c = FX::character(p);
                const auto t = burst(fx,p,sr);
                ok &= std::abs(t.up / c.attackMs - 1) < .20 && std::abs(t.down / c.releaseMs - 1) < .20;
                if (std::abs(t.up / c.attackMs - 1) >= .2)
                    std::cout << names[type] << " " << attack << " " << ratio << " " << t.up << " panel " << c.attackMs << "\n";
            }
        }
        test(ok, std::string(names[type]) + " 63% times across the controls");
        bool stable = true;
        for (int rate : {22050,44100,96000,192000}) {
            const auto t = burst(fx, setup(type), rate);
            stable &= std::abs(t.up / measured[type].up - 1) < .12 && std::abs(t.down / measured[type].down - 1) < .12;
        }
        test(stable, std::string(names[type]) + " timing from 22.05 to 192 kHz");
    }
    test(measured[FX::fet].up < 1 && measured[FX::opto].up >= 9.5 && measured[FX::variMu].up > measured[FX::opto].up
         && measured[FX::variMu].down > measured[FX::opto].down, "FET grabs first, Vari-Mu takes longest at 10/120");

    auto tail = [&](int duration, float level) {
        auto p = setup(FX::opto);
        p[FX::attack] = .05f;
        fx.prepare(sr);
        fx.update(p);
        for (int i = 0; i < duration; ++i) fx.process(both(level * tone(i)));
        const auto initial = gr(fx);
        for (int i = 0; i < sr / 2; ++i) fx.process({});
        const auto half = gr(fx);
        for (int i = 0; i < sr; ++i) fx.process({});
        return Times {half / initial, -1. / std::log(gr(fx) / half)};
    };
    const auto brief = tail(sr/5, .32f), held = tail(4*sr, 1.f);
    std::cout << "Opto late release time constants " << brief.down << " / " << held.down << " s\n";
    test(brief.up > .12 && held.up < .42 && brief.down > 1 && held.down > 1.3 * brief.down,
         "Opto returns most gain early, then remembers long loud notes");
}

void curves(FX& fx) {
    for (const auto type : types) {
        double worst = 0;
        auto p = setup(type);
        for (auto [ratio, knee] : {std::pair{2,0}, {4,6}, {8,12}, {20,24}}) {
            p[FX::ratio] = float(ratio);
            p[FX::knee] = float(knee);
            for (float x : {-34,-25,-20,-16,-10,-2,4}) {
                fx.prepare(sr);
                fx.update(p);
                double sum = 0;
                for (int i = 0; i < sr; ++i) {
                    const double v = fx.process(both(dbGain(x) * tone(i))).l;
                    if (i >= sr*3/4) sum += v*v;
                }
                const auto y = db(std::sqrt(sum * 8 / sr)), expected = double(FX::curve(p, x));
                worst = std::max(worst, std::abs(y - expected));
                if (std::abs(y-expected) > .75)
                    std::cout << names[type] << " ratio " << ratio << " knee " << knee << " in " << x
                              << " predicted " << expected << " out " << y << '\n';
                if (type == FX::vca) {
                    const double u = x + 20;
                    const double bend = knee && std::abs(u) < .5*knee ? std::pow(u + .5*knee, 2)/(2*knee) : std::max(0., u);
                    if (std::abs(expected - x + (1.-1./ratio)*bend) > 1.e-5) worst = 100;
                }
            }
        }
        test(worst < .75, std::string(names[type]) + " static sine law, worst error " + std::to_string(worst) + " dB");
    }
}

void speed(FX& fx, const Samples& input) {
    for (const auto type : types) {
        auto p = setup(type);
        p[FX::match] = 1;
        fx.prepare(sr);
        double sum = 0;
        // This is a single-threaded render. Measure DSP cost in CPU seconds
        // and also report wall time, which includes descheduling during builds.
        const auto start = std::chrono::steady_clock::now();
        const auto cpu = std::clock();
        for (int repeat = 0; repeat < 5; ++repeat)
            for (size_t i = 0; i < input.size(); ++i) {
                if (i % 128 == 0) fx.update(p);
                sum += fx.process(input[i]).l;
                if (i % 128 == 127) fx.publish();
            }
        const double spent = double(std::clock() - cpu) / CLOCKS_PER_SEC;
        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
        const double seconds = 5. * input.size() / sr;
        const double factor = seconds / (spent > 0 ? spent : elapsed.count());
        test(factor > 150 && std::isfinite(sum), std::string(names[type]) + " stereo, Match and X-ray at 48 kHz: "
             + std::to_string(int(factor)) + "x CPU, " + std::to_string(int(seconds / elapsed.count())) + "x wall");
    }
}

// Three seconds for the repeating meter tests. The longer listening takes
// continue the performance with fresh notes, dynamics and articulations.
void place(Samples& x, int i, float y, float pan = 0) {
    if (i < 0 || size_t(i) >= x.size()) return;
    x[size_t(i)].l += y * (1 - pan);
    x[size_t(i)].r += y * (1 + pan);
}

void finish(Samples& x, float ceiling = .78f) {
    const auto gain = ceiling / peak(x);
    for (size_t i = 0; i < x.size(); ++i) {
        const float k = gain * smooth(float(i)/50) * smooth(float(x.size()-1-i)/1400);
        x[i].l *= k;
        x[i].r *= k;
    }
}

Samples drums() {
    Samples x(3*sr);
    Random rng;
    for (int step = 0; step < 16; ++step) {
        const int start = step * 3*sr/16 + (step%2 ? 750 : 0);
        const float foot = step == 0 || step == 8 ? 1.f : step == 6 || step == 11 ? .72f : 0;
        const float snare = step == 4 || step == 12 ? .85f : step == 7 || step == 15 ? .17f : 0;
        const float hat = step%2 ? .05f : step%4 ? .19f : .115f;
        float last = 0, middle = 0;
        for (int i = 0; i < sr/2; ++i) {
            const float t = float(i)/sr;
            const float noise = rng.bipolar();
            const float treble = noise - last;
            last = noise;
            follow(middle, noise, .41f);
            const float kick = std::sin(tau * (51*t + 1.65f*(1-std::exp(-t*79)))) * std::exp(-t*12)
                             + .38f*treble*std::exp(-600*t);
            const float skin = .56f*std::sin(tau*184*t) + .29f*std::sin(tau*305*t);
            const float wire = (.85f*middle + .24f*treble) * std::exp(-t*18);
            place(x, start+i, foot*kick*smooth(1800*t));
            place(x, start+i, snare*(skin*std::exp(-29*t) + wire), -.12f);
            place(x, start+i, hat*treble*std::exp(-t*(step == 10 ? 10 : 52)), .39f);
        }
    }
    // A little spill from the opposite side of the kit.
    for (size_t i = 1620; i < x.size(); ++i) {
        x[i].r += .14f * x[i-1301].l;
        x[i].l += .13f * x[i-1619].r;
    }
    finish(x);
    return x;
}

Samples guitar(bool fullTake = false) {
    Samples x((fullTake ? 8 : 3)*sr);
    Random rng;
    const auto pick = [&](float time, int note, float strength, float pan, float length) {
        const float f = hz(note);
        const int start = int(time*sr);
        float previous = 0;
        std::array<Mode, 22> strings;
        for (size_t i = 0; i < strings.size(); ++i) {
            const float h = float(i+1);
            strings[i].tune(sr, f*h*(1+.000018f*h*h), .71f/(1+.075f*h*h));
            strings[i].strike(std::sin(.55f*h)/h);
        }
        Mode top, air;
        top.tune(sr, 213, .047f);
        air.tune(sr, 105, .083f);
        for (int i = 0; i < int(length*sr); ++i) {
            const float t = float(i)/sr;
            const float noise = rng.bipolar();
            const float scrape = (noise - previous)*std::exp(-t*418);
            previous = noise;
            float y = .4f * check::pluck(t, f, 1.7f);
            for (auto& m : strings) y += .47f*m.tick();
            const float box = top.tick(.004f*y) + air.tick(.0018f*y);
            y = y*smooth(t*2200) + .78f*scrape + box;
            place(x, start+i, strength*y*smooth(t*14000)*smooth((length-t)*32), pan);
        }
    };
    for (int bar : {0,1}) {
        const std::array<int,6> chord = bar ? std::array{43,47,50,57,59,67} : std::array{40,47,52,55,62,66};
        const float base = 1.5f*bar;
        for (int i = 0; i < 6; ++i)
            pick(base+.012f*i, chord[i], i == 0 ? 1.f : .66f, .08f*i-.21f, 1.48f);
        pick(base+.38f, chord[4], .51f, -.19f, .74f);
        pick(base+.56f, chord[3], .33f, .17f, .73f);
        pick(base+.74f, chord[1], .75f, -.15f, .74f);
        pick(base+.94f, chord[5], .66f, .16f, .51f);
        pick(base+1.14f, chord[3], .37f, -.11f, .32f);
        pick(base+1.32f, chord[4], .29f, .1f, .17f);
    }
    if (fullTake) {
        // A softer picked answer, an upstroke, then a long ringing chord.
        const std::array<int,8> notes {45,52,55,59,64,59,55,52};
        for (size_t i = 0; i < notes.size(); ++i)
            pick(3.f+.1875f*i, notes[i], .67f-.035f*i, .16f*rng.bipolar(), 1.5f-.16f*i);
        const std::array<int,5> d {50,57,62,64,66};
        for (int i = 0; i < 5; ++i) {
            pick(4.5f+.009f*i, d[i], .87f, .09f*i-.21f, .68f);
            pick(5.25f+.019f*i, d[4-i], .48f, .16f-.07f*i, .56f);
        }
        pick(5.83f, 47, .63f, -.11f, .17f);
        const std::array<int,6> last {40,47,52,55,59,64};
        for (int i = 0; i < 6; ++i)
            pick(6.f+.015f*i, last[i], .92f-.06f*i, .075f*i-.18f, 1.89f);
        pick(6.78f, 66, .32f, .22f, 1.18f);
    }
    finish(x);
    return x;
}

Samples voice(bool fullTake = false) {
    Samples x((fullTake ? 8 : 3)*sr);
    Random rng;
    struct Syllable { float start, duration, pitch, volume, f1, f2, hiss; };
    const auto sing = [&](Syllable s) {
        double phase = 0;
        float previous = 0;
        for (int i = 0; i < int(s.duration*sr); ++i) {
            const float t = float(i)/sr, u = t/s.duration;
            const float f = s.pitch * (1-.055f*std::exp(-38*t)+.009f*std::sin(tau*5.4f*t)*smooth(5*t)-.018f*u*u);
            phase += cycle*f/sr;
            const float noise = rng.bipolar();
            const float hiss = (noise-previous)*s.hiss*smooth(t*90)*smooth((.087f-t)*26);
            previous = noise;
            float vowel = 0;
            for (int h = 1; h <= 30; ++h) {
                const auto band = [=](float centre, float width) {
                    const float z = (f*h-centre)/width;
                    return std::exp(-z*z);
                };
                const auto w = .51f/h + .48f*band(s.f1*(1.09f-.15f*u),108)
                             + .23f*band(s.f2,151) + .076f*band(2680,280);
                vowel += w*float(std::sin(phase*h+.15*h));
            }
            const float env = smooth((t-.04f)*20)*smooth((s.duration-t)*8)*(1-.46f*u);
            place(x, int(s.start*sr)+i, hiss + s.volume*env*(vowel+.041f*noise));
        }
    };
    sing({.01f,.55f,155.56f,.76f,710,1180,.17f});
    sing({.52f,.37f,196,.46f,375,1930,.015f});
    sing({.87f,.62f,174.61f,1,580,1050,.28f});
    sing({1.62f,.47f,146.83f,.44f,465,1470,.12f});
    sing({2.f,.94f,155.56f,.79f,680,1160,.03f});
    if (fullTake) {
        // An intake of breath through a narrowing mouth between the two lines.
        float low = 0, high = 0;
        for (int i = 0; i < sr/2; ++i) {
            const float u = 2.f*i/sr, noise = rng.bipolar();
            const auto body = follow(high,noise,.56f-.25f*u) - follow(low,noise,.09f);
            place(x, 3*sr+i, .112f*body*smooth(1.7f*u)*smooth(3.2f*(1-u)));
        }
        sing({3.62f,.42f,130.81f,.43f,394,1920,.061f});
        sing({4.f,.66f,155.56f,.61f,631,1140,.024f});
        sing({4.61f,.48f,174.61f,.52f,401,1790,.16f});
        sing({5.05f,.82f,196,.94f,711,1230,.08f});
        sing({5.98f,.39f,174.61f,.37f,470,1530,.018f});
        sing({6.35f,.48f,146.83f,.68f,512,990,.23f});
        sing({6.79f,1.08f,155.56f,.80f,667,1130,.052f});
    }
    finish(x);
    return x;
}

void paths(FX& fx, const Samples& input) {
    std::array<Samples,4> sound;
    for (auto type : types) {
        auto p = setup(type);
        p[FX::match] = 1;
        const auto shortBlocks = render(fx, input, p, 37);
        const auto longBlocks = render(fx, input, p, 1024);
        const std::string label = names[type];
        test(difference(shortBlocks,longBlocks) == 0, label + " identical across 37/1024 sample hosts");
        p[FX::match] = 0;
        auto y = render(fx, input, p);
        sound[type] = y;
        p[FX::listen] = FX::delta;
        auto shaved = render(fx, input, p);
        p[FX::match] = 1;
        p[FX::makeup] = 12;
        p[FX::mix] = .25f;
        bool independent = difference(shaved, render(fx, input, p)) == 0;
        p[FX::listen] = FX::dry;
        auto dry = render(fx, input, p);
        bool exact = true;
        for (size_t i = 0; i < y.size(); ++i) {
            exact &= std::bit_cast<uint64_t>(dry[i]) == std::bit_cast<uint64_t>(input[i]);
            y[i].l += shaved[i].l;
            y[i].r += shaved[i].r;
        }
        test(independent && exact && difference(y,dry) < 1.e-6f && peak(shaved) > .01f,
             label + " Output + Delta nulls against bit-exact Dry, Delta ignores trim and Mix");
        p = setup(type);
        p[FX::threshold] = 0;
        Samples small = input;
        for (auto& frame : small) { frame.l *= .08f; frame.r *= .08f; }
        auto untouched = render(fx, small, p);
        p[FX::listen] = FX::delta;
        test(difference(untouched,small) == 0 && peak(render(fx,small,p)) == 0, label + " exact idle and silent Delta");
        p = setup(type);
        p[FX::threshold] = -32;
        fx.prepare(sr);
        fx.update(p);
        bool linked = true, mono = true;
        for (int i = 0; i < sr; ++i) {
            Frame frame {.05f*tone(i,200), i%12000 < 1800 ? .93f*tone(i,557) : 0.f};
            const auto out = fx.process(frame);
            linked &= std::abs(out.l * frame.r - out.r * frame.l) < 1.e-7f;
            const auto centre = fx.process(both(frame.l));
            mono &= centre.l == centre.r;
        }
        test(mono && linked && gr(fx) > .4f, label + " hard-right hits share gain, identical mono channels");
    }
    bool distinct = true;
    for (size_t i = 0; i < sound.size(); ++i)
        for (size_t j = 0; j < i; ++j) distinct &= difference(sound[i],sound[j]) > .02f;
    test(distinct,"All four gain cells give distinct envelopes on the same drum phrase");
    auto p = setup(FX::vca);
    p[FX::ratio] = 1;
    p[FX::makeup] = 12;
    fx.prepare(sr);
    fx.update(p);
    test(fx.process({8,-8}).l == 8*dbGain(12), "No latency or ceiling above full scale");
    p[FX::mix] = .38f;
    p[FX::ratio] = 6;
    auto blend = render(fx, input, p);
    p[FX::mix] = 1;
    p[FX::makeup] = 0;
    auto wet = render(fx, input, p);
    for (size_t i = 0; i < wet.size(); ++i) {
        wet[i].l = dbGain(12)*lerp(input[i].l,wet[i].l,.38f);
        wet[i].r = dbGain(12)*lerp(input[i].r,wet[i].r,.38f);
    }
    test(difference(blend,wet) < 1.e-6f, "Make-up follows parallel blend");
}

void harmonics(FX& fx) {
    for (auto type : types) {
        auto probe = [&](float threshold, float f) {
            auto p = setup(type);
            p[FX::threshold] = threshold;
            p[FX::knee] = 0;
            p[FX::release] = 20;
            fx.prepare(sr);
            fx.update(p);
            Samples result(sr/2);
            for (int i = 0; i < 2*sr; ++i) {
                const auto out = fx.process(both((threshold == 0 ? .12f : .48f)*tone(i,f)));
                if (i >= 3*sr/2) result[i-3*sr/2] = out;
            }
            const auto fundamental = at(result,f);
            double even = 0, odd = 0;
            for (int h = 2; h <= 9; ++h) (h%2 ? odd : even) += std::pow(at(result,f*h)/fundamental,2);
            return std::pair{std::sqrt(even),std::sqrt(odd)};
        };
        auto [e0,o0] = probe(0,1000);
        auto [e1,o1] = probe(-12,1000);
        auto [e2,o2] = probe(-32,1000);
        auto [bassEven,bassOdd] = probe(-14,50);
        double worstOdd = bassOdd;
        for (float f : {41.2f, 65.4f, 82.4f, 110.f, 147.f})
            worstOdd = std::max(worstOdd,probe(-14,f).second);
        const double light = std::hypot(e1,o1), heavy = std::hypot(e2,o2);
        const bool character = type == FX::vca ? heavy < .0002 :
            heavy > .001 && heavy > 1.5*light && (type == FX::fet ? o2 > 3*e2 : e2 > 3*o2);
        std::cout << names[type] << " THD % light " << 100*light << " heavy " << 100*heavy
                  << " 50 Hz light " << 100*std::hypot(bassEven,bassOdd) << '\n';
        test(std::hypot(e0,o0) < .000001 && character && worstOdd < .007,
             std::string(names[type]) + " colour, harmonic family and bass ripple");
    }
}

void sidechain(FX& fx) {
    Samples input(sr*2);
    for (int i = 0; i < 2*sr; ++i) input[i] = both(.72f*tone(i,50)+.015f*tone(i,2000));
    auto p = setup(FX::vca);
    p[FX::threshold] = -22;
    render(fx,input,p);
    const auto deep = gr(fx);
    p[FX::sidechain] = 150;
    auto filtered = render(fx,input,p);
    const auto output = region(filtered,1,2);
    test(deep > 10 && gr(fx) < 2 && std::abs(db(at(output,50)/at(output,2000)) - db(.72/.015)) < .1,
         "150 Hz detector cut spares the bass and stops the kick pulling down treble");
    p[FX::ratio] = 1;
    test(difference(input,render(fx,input,p)) == 0, "No audio filtering with detector cut engaged");
}

// Independent BS.1770 reference at 48 kHz. Direct form I with the published
// constants, 400 ms windows, 75% overlap, absolute and relative gates.
// Mean the two channels so a mono host duplicating a channel reads mono.
double integrated(const Samples& x) {
    struct Path {
        double x1 = 0, x2 = 0, s1 = 0, s2 = 0, y1 = 0, y2 = 0;
        double tick(double in) {
            double shelf = 1.53512485958697*in - 2.69169618940638*x1 + 1.19839281085285*x2
                           + 1.69065929318241*s1 - .73248077421585*s2;
            double out = shelf - 2*s1 + s2 + 1.99004745483398*y1 - .99007225036621*y2;
            x2 = x1; x1 = in; s2 = s1; s1 = shelf; y2 = y1; y1 = out;
            return out;
        }
    } left, right;
    std::vector<double> blocks;
    std::array<double,4> energy {};
    constexpr int hop = sr/10;
    for (size_t i = 0; i < x.size(); ++i) {
        const double l = left.tick(x[i].l), r = right.tick(x[i].r);
        energy[(i/hop)%4] += .5*(l*l + r*r);
        if ((i+1)%hop) continue;
        if (i+1 >= 4*hop)
            blocks.push_back(std::accumulate(energy.begin(),energy.end(),0.)/(4*hop));
        energy[((i+1)/hop)%4] = 0;
    }
    const auto gated = [&](double minimum) {
        double sum = 0;
        int n = 0;
        for (auto block : blocks) if (block > minimum) { sum += block; ++n; }
        return sum/std::max(n,1);
    };
    constexpr double floor = 1.1725e-7;
    return -.691 + .5*db(gated(std::max(floor,.1*gated(floor))));
}

void weighting(FX& fx) {
    auto p = setup(FX::vca);
    p[FX::ratio] = 1;
    p[FX::makeup] = 6;
    p[FX::listen] = FX::dry;
    for (int rate : {22050,44100,48000,96000,192000}) {
        auto measure = [&](float f) {
            fx.prepare(float(rate));
            fx.update(p);
            for (int i = 0; i < rate; ++i) fx.process(both(.1f*tone(i,f,rate)));
            return fx.view.loudnessIn.load();
        };
        auto mid = measure(997), high = measure(7000);
        const auto heard = fx.view.loudnessOut.load();
        test(std::abs(mid+23) < .1 && std::abs(high+19.7) < .15 && std::abs(heard-high-6) < .01,
             "K weighting at " + std::to_string(rate) + " Hz, 997 Hz and 7 kHz, Output metered during Dry");
    }
}

void matching(FX& fx, const Samples& input, const char* source) {
    Samples reference;
    for (int i = 0; i < 4; ++i) reference.insert(reference.end(),input.begin(),input.end());
    const auto original = integrated(reference);
    for (auto type : types) {
        auto p = setup(type);
        p[FX::match] = 1;
        p[FX::makeup] = -12;
        p[FX::threshold] = -30;
        p[FX::ratio] = 8;
        p[FX::attack] = 3;
        fx.prepare(sr);
        fx.update(p);
        Samples last(reference.size());
        float low = 24, high = -12, prev = 0, fastest = 0;
        bool start = true;
        for (int pass = 0; pass < 9; ++pass) {
            for (size_t i = 0; i < input.size(); ++i) {
                const auto sample = fx.process(input[i]);
                if (pass >= 5) last[(pass-5)*input.size() + i] = sample;
                const float gain = fx.view.matched.load();
                if (pass == 0 && i < sr*4/10) start &= gain == 0;
                if (pass >= 5) { low = std::min(low,gain); high = std::max(high,gain); }
                fastest = std::max(fastest,std::abs(gain-prev)*sr);
                prev = gain;
            }
        }
        const auto error = integrated(last) - original;
        const auto meters = fx.view.loudnessOut.load()-fx.view.loudnessIn.load();
        for (int i = 0; i < sr; ++i) fx.process({});
        test(start && fastest < 3.1f && low > 3 && high <= 24 && high-low < .5f && std::abs(error) < .5
             && std::abs(meters) < .5 && prev == fx.view.matched.load(),
             std::string(source) + " " + names[type] + " Match, silence hold, slew, ripple and integrated error "
             + std::to_string(error) + " LU");
    }
}

void telemetry(FX& fx) {
    for (int rate : {44100,48000,96000}) {
        using V = FX::View;
        fx.prepare(float(rate));
        const int hop = decltype(fx.view.trace)::hop(float(rate));
        const auto start = fx.view.trace.written();
        auto p = setup(FX::vca);
        p[FX::makeup] = 3;
        p[FX::listen] = FX::delta;
        fx.update(p);
        bool correct = true;
        for (int j = 0; j < 200; ++j) {
            std::array<float,6> extrema {10,-10,10,-10,10,-10};
            for (int i = 0; i < hop; ++i) {
                const float a = .5f*tone(j*hop+i,1000,rate);
                const Frame input {a,-.25f*a};
                const auto shaved = fx.process(input);
                const float dry = .5f*(input.l+input.r), cut = .5f*(shaved.l+shaved.r);
                const std::array values {dry,(dry-cut)*dbGain(3),cut};
                for (size_t k = 0; k < values.size(); ++k) {
                    extrema[2*k] = std::min(extrema[2*k], values[k]);
                    extrema[2*k+1] = std::max(extrema[2*k+1], values[k]);
                }
                if (std::abs(a) > .001f)
                    correct &= std::abs(db((a-shaved.l)/a) + gr(fx)) < .00004;
            }
            const auto v = fx.view.trace.read(start+j);
            for (size_t k = 0; k < extrema.size(); ++k) correct &= std::abs(extrema[k]-v[k]) < 1.e-6f;
            correct &= v[V::reduction] == -gr(fx) && gr(fx) >= 0;
            if (j > 20) correct &= std::abs(v[V::detector]-db(.5)) < .08;
        }
        const double hz = double(rate)/hop;
        test(correct && fx.view.trace.written() == start+200 && std::abs(hz-200)<.5,
             "All eight X-ray lanes and hop at " + std::to_string(rate) + " Hz");
    }
}

void automation(FX& fx) {
    for (auto control : {FX::threshold,FX::ratio,FX::attack,FX::release,FX::knee,FX::sidechain,
                         FX::makeup,FX::mix,FX::topology,FX::listen,FX::match}) {
        auto p = setup(FX::vca);
        p[FX::threshold] = -28;
        p[FX::makeup] = control == FX::match ? 12 : 0;
        fx.prepare(sr);
        fx.update(p);
        // Quadrature tone: radius removes the natural sine slope. A step
        // in gain, even at a zero crossing in one channel, remains visible.
        double worst = 0, previous = 0;
        for (int i = 0; i < 2*sr; ++i) {
            if (i >= sr/2 && i%4800 == 0) {
                const auto& spec = FX::controls[control];
                const auto step = i/4800;
                if (control == FX::topology || control == FX::listen) p[control] = float(step%(1+int(spec.high)));
                else p[control] = step%2 ? spec.high : spec.low;
                fx.update(p);
            }
            const auto y = fx.process({.25f*tone(i),.25f*tone(i+12)});
            const double level = 4*std::hypot(y.l,y.r);
            if (i >= sr/2) worst = std::max(worst,std::abs(level-previous)/std::max(1.,previous));
            previous = level;
        }
        test(worst < .012, std::string("No click stepping ") + FX::controls[control].name);
    }
    auto p = setup(FX::fet);
    fx.prepare(sr);
    fx.update(p);
    for (int i = 0; i < sr; ++i) fx.process(both(tone(i)));
    p[FX::listen] = FX::dry;
    fx.update(p);
    for (int i = 0; i < 480; ++i) fx.process(both(tone(i)));
    test(fx.process({8,-8}).l == 8, "Listen settles to exact unity");
}

void stress(FX& fx) {
    Random rng;
    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (int rate : {8000,22050,44100,48000,96000,192000}) {
        bool ok = true;
        fx.prepare(float(rate));
        for (int i = 0; i < 2*rate; ++i) {
            if (i % 173 == 0) {
                Settings p;
                for (auto& value : p) value = rng.bipolar()*1.e30f;
                p[(i/173)%FX::count] = (i%2 ? nan : inf);
                p[FX::topology] = float(i%4);
                fx.update(p);
                fx.event({0x90,72,127});
                fx.publish();
            }
            const auto y = fx.process({i%5 ? rng.bipolar()*1.e20f : nan, i%7 ? rng.bipolar() : inf});
            ok &= std::isfinite(y.l) && std::isfinite(y.r) && y.peak() <= 132 && gr(fx) >= 0 && gr(fx) < 100;
            ok &= std::isfinite(fx.view.loudnessIn.load()) && std::isfinite(fx.view.loudnessOut.load());
        }
        fx.update(setup(FX::vca));
        for (int i = 0; i < rate; ++i) fx.process(both(.2f*tone(i,1000,rate)));
        ok &= gr(fx) > 1 && gr(fx) < 8;
        for (auto type : types) {
            fx.reset();
            fx.update(setup(type));
            for (int i = 0; i < rate/10; ++i) {
                const auto y = fx.process({});
                ok &= y.l == 0 && y.r == 0 && gr(fx) == 0 && fx.view.matched.load() == 0;
            }
        }
        test(ok,"Hostile input, recovery and exact reset at " + std::to_string(rate) + " Hz");
    }
}

void limits(FX& fx, const Samples& input) {
    auto p = setup(FX::fet);
    p[FX::threshold] = -60;
    p[FX::ratio] = 20;
    p[FX::match] = 1;
    render(fx,input,p,128,5);
    const auto ceiling = fx.view.matched.load();
    for (int i = 0; i < sr; ++i) fx.process(both(1.e-6f*tone(i)));
    test(ceiling > 23.9f && ceiling <= 24 && fx.view.matched.load() == ceiling, "Match limits gain on extreme attenuation");
    p[FX::threshold] = -24;
    p[FX::mix] = .42f;
    p[FX::makeup] = 24;
    const auto a = render(fx,input,p,64,5);
    p[FX::makeup] = -12;
    const auto b = render(fx,input,p,64,5);
    test(difference(a,b) == 0 && std::abs(integrated(a)-integrated(input)) < .5,
         "Match takes over Make-up and measures the parallel blend");

    bool good = true;
    for (const auto& preset : FX::presets) {
        const auto audio = render(fx,input,preset.values);
        good &= std::isfinite(peak(audio)) && rms(audio) > .001 && difference(input,audio) > .001f;
    }
    test(good,"All twelve starting points engage on the vocal");
}

Samples readWave(const fs::path& path) {
    std::ifstream file(path,std::ios::binary);
    auto number = [&](int count) {
        uint32_t v = 0;
        for (int i = 0; i < count; ++i) v |= uint32_t(file.get() & 255) << (8*i);
        return v;
    };
    auto tag = [&] {
        std::string id(4,' ');
        file.read(id.data(),4);
        return id;
    };
    if (tag() != "RIFF") return {};
    number(4);
    if (tag() != "WAVE") return {};
    bool pcm = false;
    while (file) {
        const auto id = tag();
        const auto size = number(4);
        if (!file) break;
        const auto next = file.tellg() + std::streamoff(size) + std::streamoff(size & 1);
        if (id == "fmt " && size >= 16) {
            const auto code = number(2), channels = number(2), rate = number(4);
            number(4);
            const auto align = number(2), bits = number(2);
            if (code == 0xfffe && size >= 40) file.seekg(8,std::ios::cur);
            pcm = (code == 1 || (code == 0xfffe && size >= 40 && number(2) == 1))
                  && channels == 2 && rate == sr && align == 6 && bits == 24;
        } else if (pcm && id == "data") {
            Samples x(std::min(size/6,8u*sr));
            auto sample = [&] { return float(std::bit_cast<int32_t>(number(3)<<8)) / 2147483648.f; };
            for (auto& frame : x) frame = {sample(),sample()};
            if (file) return x;
            break;
        }
        file.seekg(next);
    }
    return {};
}

bool writeWave(const fs::path& path, const Samples& audio, float gain) {
    std::ofstream file(path,std::ios::binary);
    auto put = [&](uint32_t x, int n) {
        for (int i = 0; i < n; ++i) file.put(char((x >> (8*i)) & 255));
    };
    const auto size = uint32_t(audio.size()*6);
    file.write("RIFF",4); put(size+36,4); file.write("WAVEfmt ",8);
    put(16,4); put(1,2); put(2,2); put(sr,4); put(sr*6,4); put(6,2); put(24,2);
    file.write("data",4); put(size,4);
    for (auto x : audio)
        for (float v : {x.l,x.r}) put(uint32_t(std::lround(8388607.f * v * gain)),3);
    file.close();
    return file.good() && fs::file_size(path) == size+44;
}

Samples source(const fs::path& folder, const std::string& sub, const std::string& name) {
    for (const auto& dir : {folder,folder/sub}) {
        auto audio = readWave(dir/name);
        if (audio.empty() || peak(audio) < .0001f) continue;
        for (size_t i = 0; i < audio.size(); ++i) {
            const auto env = smooth(float(i)/48)*smooth(float(audio.size()-1-i)/1200);
            audio[i].l *= env;
            audio[i].r *= env;
        }
        return audio;
    }
    test(false,"Read 48 kHz stereo 24-bit source " + name);
    return {};
}

struct Take {
    std::string label;
    Settings settings;
    bool delta = true;
};

Settings knobs(FX::Topology type, float threshold, float ratio, float attack, float release,
               float knee, float cut, float mix = 1, float makeup = 0, bool match = true) {
    return {float(type),threshold,ratio,attack,release,knee,cut,makeup,mix,FX::output,float(match),1};
}

Samples listen(FX& fx, const Samples& input, Settings p) {
    fx.prepare(sr);
    fx.update(p);
    // One unprinted soundcheck lets the real Match meter learn the material.
    // Leave a gap, then print one uninterrupted performance from the start.
    for (auto x : input) fx.process(x);
    for (int i = 0; i < sr; ++i) fx.process({});
    Samples result(input.size());
    for (size_t i = 0; i < input.size(); ++i) result[i] = fx.process(input[i]);
    return result;
}

void group(FX& fx, std::ostream& guide, const std::string& title, const std::string& cue,
           const Samples& input, std::initializer_list<Take> takes) {
    if (input.empty()) return;
    guide << '\n' << title << '\n' << cue << '\n'
          << "Files  Type     Threshold  Ratio  Attack  Release  Knee  Low cut  Make-up  Mix    Match\n";
    std::vector<std::pair<std::string,Samples>> files;
    files.emplace_back("Dry",input);
    const auto reference = integrated(input);
    double error = 0;
    bool ok = true;
    for (const auto& take : takes) {
        auto p = take.settings;
        const auto first = files.size()+1;
        const auto numbers = std::to_string(first) + (take.delta ? "-" + std::to_string(first+1) : "");
        std::ostringstream ratio;
        ratio << p[FX::ratio];
        guide << std::left << std::setw(7) << numbers << std::setw(9) << names[int(p[FX::topology])]
              << std::setw(11) << p[FX::threshold] << std::setw(7) << (ratio.str() + ":1")
              << std::setw(8) << p[FX::attack] << std::setw(9) << p[FX::release] << std::setw(6) << p[FX::knee]
              << std::setw(9) << p[FX::sidechain] << std::setw(9) << p[FX::makeup]
              << std::setw(7) << (std::to_string(std::lround(100*p[FX::mix])) + "%")
              << (p[FX::match] ? "on" : "off") << '\n';
        files.emplace_back(take.label + " Output",listen(fx,input,p));
        const double change = integrated(files.back().second)-reference;
        if (p[FX::match]) error = std::max(error,std::abs(change));
        else ok &= change > 1;
        std::cout << title << " " << take.label << " " << change << " LU vs Dry\n";
        if (take.delta) {
            p[FX::listen] = FX::delta;
            files.emplace_back(take.label + " Delta",listen(fx,input,p));
        }
    }

    float maximum = 0;
    for (const auto& file : files) maximum = std::max(maximum,peak(file.second));
    // Keep headroom for the loudest crest across the whole comparison.
    const auto gain = std::min(.88f/maximum,dbGain(float(-25-reference)));
    for (size_t i = 0; i < files.size(); ++i) {
        const auto& [label,audio] = files[i];
        const auto name = title + " - " + std::to_string(i+1) + " " + label + ".wav";
        const bool safe = peak(audio) > 0 && peak(audio)*gain < 1;
        ok &= safe && (destination.empty() || writeWave(destination/name,audio,gain));
    }
    test(ok && error < .5,title + " — " + std::to_string(files.size()) + " renders, max Match error "
         + std::to_string(error) + " LU");
}

void demos(FX& fx, const fs::path& folder) {
    const auto sung = voice(true);
    std::ostringstream guide;
    guide << "PRESSGLASS     Listen in this order\n\n"
             "Play each group in number order and leave your volume alone. File 1 is Dry, the original.\n"
             "Output is the result. Delta is the sound taken away before the volume is adjusted.\n"
             "Match learns the level during a soundcheck, then keeps the result as loud as the original.\n"
             "Each file plays once, with the same volume adjustment across its group.\n\n"
             "Threshold sets where compression starts. Ratio sets how firmly it holds louder notes.\n"
             "Attack and Release are how quickly it grips and lets go, in milliseconds.\n"
             "Knee softens the transition. Low cut (Hz) makes the compressor less sensitive to bass.\n"
             "Make-up adds volume unless Match is on. Threshold, Knee and Make-up are in decibels (dB).\n"
             "Mix is the percentage of compressed sound. The numbers are the knob settings.\n";

    group(fx,guide,"1 Voice",
          "Compare how Opto and FET catch the first vowel and bring up the breath between lines.",
          sung,{{"Opto",knobs(FX::opto,-19,4,8,180,6,80)},
                {"FET",knobs(FX::fet,-19,4,8,180,6,80)}});
    const auto pick = knobs(FX::vca,-23,5,35,150,4,60);
    auto quick = pick;
    quick[FX::attack] = .2f;
    group(fx,guide,"2 Guitar - The pick",
          "Hear how a faster attack moves more of the pick’s click into Delta.",
          guitar(true),{{"Slow attack",pick},{"Fast attack",quick}});

    if (folder.empty()) {
        std::cout << "SKIP  Groups 3–6 need the Footboard and Skein WAVs supplied with --sources\n";
        guide << "\nGroups 3 to 6 need the separate Footboard and Skein recordings.\n";
    } else {
        const auto stomp = source(folder,"footboard","01-4-4-folk-stomp.wav");
        const auto shuffle = source(folder,"footboard","04-blues-train-shuffle.wav");
        const auto felt = source(folder,"skein","02 - Felt & Cedar.wav");
        const auto slow = knobs(FX::vca,-30,10,1,360,0,20);
        auto pump = slow;
        pump[FX::release] = 20;
        group(fx,guide,"3 Drums - Release",
              "On Folk Stomp, listen for the sound between hits swelling back in as the release gets shorter.",
              stomp,{{"Smooth release",slow},{"Pumping",pump}});
        const auto deep = knobs(FX::vca,-25,6,4,150,3,20);
        auto cut = deep;
        cut[FX::sidechain] = 150;
        group(fx,guide,"4 Drums - Low cut",
              "On Blues Train Shuffle, listen for the lighter taps staying clear when the low thump hits.",
              shuffle,{{"20 Hz",deep},{"150 Hz",cut}});
        const auto crushed = knobs(FX::fet,-32,20,.1f,65,0,60);
        auto blend = crushed;
        blend[FX::mix] = .35f;
        group(fx,guide,"5 Drums - Parallel",
              "Listen for the first knock of Folk Stomp returning as the original comes back into the mix.",
              stomp,{{"Crushed 100 percent",crushed,false},{"Blend 35 percent",blend,false}});
        const auto cell = [](FX::Topology type) { return knobs(type,-27,5,10,140,6,35); };
        group(fx,guide,"6 Four types - Felt and Cedar",
              "Follow the same ringing note from its first strike to its fade and hear when each type lets go.",
              felt,{{"Opto",cell(FX::opto)},{"FET",cell(FX::fet)},{"VCA",cell(FX::vca)},{"Vari-Mu",cell(FX::variMu)}});
    }
    const auto loud = knobs(FX::vca,-16,10,15,160,2,80,1,8,false);
    auto matched = loud;
    matched[FX::match] = 1;
    group(fx,guide,"7 Match",
          "Compare the louder second file with Dry, then decide if you still prefer it at equal volume.",
          sung,{{"Make-up +8 dB",loud,false},{"Match on",matched,false}});
    if (!destination.empty()) {
        std::ofstream file(destination/"Listen in this order.txt");
        file << guide.str();
        file.close();
        test(file.good(),"Listening notes with the settings used for each take");
    }
}
} // namespace

int main(int argc, char** argv) {
    fs::path sources;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i+1 == argc || (flag != "--out" && flag != "--sources")) {
            std::cerr << "usage: pressglass_render [--out demo-folder] [--sources wav-folder]\n";
            return 2;
        }
        (flag == "--out" ? destination : sources) = argv[++i];
    }
    FX fx;
    std::cout << std::unitbuf;
    times(fx);
    curves(fx);
    auto rhythm = drums(), picked = guitar(), sung = voice();
    paths(fx,rhythm);
    harmonics(fx);
    sidechain(fx);
    weighting(fx);
    matching(fx,rhythm,"Drums");
    matching(fx,picked,"Guitar");
    matching(fx,sung,"Voice");
    limits(fx,sung);
    telemetry(fx);
    automation(fx);
    stress(fx);
    speed(fx,picked);
    if (!destination.empty() || !sources.empty()) {
        if (!destination.empty()) fs::create_directories(destination);
        demos(fx,sources);
    }
    return result();
}
