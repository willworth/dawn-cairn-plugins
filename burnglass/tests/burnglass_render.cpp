#include "Burnglass.h"
#include "Check.h"

#include <chrono>
#include <ctime>
#include <complex>
#include <iomanip>
#include <sstream>

using namespace check;
using FX = burnglass::Burnglass;
using Settings = FX::Settings;
namespace fs = std::filesystem;

namespace {
constexpr double cycle = 2 * std::numbers::pi;
float tone(int i, double f = 1000, int rate = sr) { return float(std::cos(cycle * i * f / rate)); }
double db(double x) { return 20 * std::log10(std::max(x, 1.e-12)); }

double square(double x) { return x*x; }
constexpr std::array types {FX::tube, FX::tape, FX::transformer, FX::clip};
constexpr auto names = FX::names;
Settings setting(FX::Type family, float drive = 18, float focus = 0, float mix = 1, float bias = .8f) {
    return {float(family),drive,focus,bias,mix,0,FX::hearOutput,0,FX::input,1};
}
Settings flat() { return setting(FX::tube,0); }
bool same(Frame x, Frame y) { return std::bit_cast<uint64_t>(x) == std::bit_cast<uint64_t>(y); }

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

void speed(FX& fx, const Samples& input) {
    for (const auto type : types) {
        auto p = setting(type,18,3);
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
        test(factor > 100 && std::isfinite(sum), std::string(names[type]) + " stereo, 8x, Match and spectra at 48 kHz: "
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
        const float foot = step == 0 || step == 8 ? 1.f : step == 7 || step == 10 ? .72f : 0;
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
        top.tune(sr, 294, .064f);
        air.tune(sr, 105, .083f);
        for (int i = 0; i < int(length*sr); ++i) {
            const float t = float(i)/sr;
            const float noise = rng.bipolar();
            const float scrape = (noise - previous)*std::exp(-t*418);
            previous = noise;
            float y = .4f * check::pluck(t, f, 1.7f);
            for (auto& m : strings) y += .47f*m.tick();
            const float box = top.tick(.0024f*y) + air.tick(.0018f*y);
            y = y*smooth(t*2200) + .78f*scrape + box;
            place(x, start+i, strength*y*smooth(t*14000)*smooth((length-t)*32), pan);
        }
    };
    for (int bar : {0,1}) {
        const std::array<int,6> chord = bar ? std::array{43,50,55,59,62,69} : std::array{38,45,50,54,62,64};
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
        const std::array<int,8> notes {47,54,62,59,66,62,57,54};
        for (size_t i = 0; i < notes.size(); ++i)
            pick(3.f+.1875f*i, notes[i], .67f-.035f*i, .16f*rng.bipolar(), 1.5f-.16f*i);
        const std::array<int,5> d {45,52,55,62,64};
        for (int i = 0; i < 5; ++i) {
            pick(4.5f+.009f*i, d[i], .87f, .09f*i-.21f, .68f);
            pick(5.25f+.019f*i, d[4-i], .48f, .16f-.07f*i, .56f);
        }
        pick(5.83f, 47, .63f, -.11f, .17f);
        const std::array<int,6> last {38,45,50,57,62,66};
        for (int i = 0; i < 6; ++i)
            pick(6.f+.015f*i, last[i], .92f-.06f*i, .075f*i-.18f, 1.89f);
        pick(6.78f, 64, .32f, .22f, 1.18f);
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
                             + .23f*band(s.f2,151) + .14f*band(3250,390);
                vowel += w*float(std::sin(phase*h+.15*h));
            }
            const float env = smooth((t-.04f)*20)*smooth((s.duration-t)*8)*(1-.46f*u);
            place(x, int(s.start*sr)+i, hiss + s.volume*env*(vowel+.084f*noise));
        }
    };
    sing({.01f,.55f,146.83f,.76f,710,1180,.17f});
    sing({.52f,.37f,164.81f,.46f,375,1930,.015f});
    sing({.87f,.62f,220,1,580,1050,.43f});
    sing({1.62f,.47f,185,.44f,465,1470,.12f});
    sing({2.f,.94f,164.81f,.79f,680,1160,.03f});
    if (fullTake) {
        // An intake of breath through a narrowing mouth between the two lines.
        float low = 0, high = 0;
        for (int i = 0; i < sr/2; ++i) {
            const float u = 2.f*i/sr, noise = rng.bipolar();
            const auto body = follow(high,noise,.56f-.25f*u) - follow(low,noise,.09f);
            place(x, 3*sr+i, .112f*body*smooth(1.7f*u)*smooth(3.2f*(1-u)));
        }
        sing({3.62f,.42f,146.83f,.43f,394,1920,.061f});
        sing({4.f,.66f,185,.61f,631,1140,.024f});
        sing({4.61f,.48f,246.94f,.52f,401,1790,.16f});
        sing({5.05f,.82f,220,.94f,711,1230,.08f});
        sing({5.98f,.39f,185,.37f,470,1530,.018f});
        sing({6.35f,.48f,164.81f,.68f,512,990,.23f});
        sing({6.79f,1.08f,146.83f,.80f,667,1130,.49f});
    }
    // A little stand rumble and two close-mic plosives.
    float rumble = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i)/sr;
        const double puff = std::exp(-square((t-.895)*26)) + std::exp(-square((t-2.04)*29));
        const float air = .082f*tone(int(i),43) + .62f*follow(rumble,rng.bipolar(),.007f);
        place(x,int(i),air+.51f*float(puff)*tone(int(i),64));
    }
    finish(x);
    return x;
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
    auto p = flat();
    p[FX::output] = 6;
    p[FX::listen] = FX::hearDry;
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

void spectra(FX& fx) {
    using V = FX::View;
    for (const int rate : {44100,48000,96000,192000}) {
        for (double f : {50,1000,10000}) {
            fx.prepare(float(rate));
            fx.update(flat());
            const int point = int(std::round(12*std::log2(f/20)));
            for (int i = 0; i < 2*rate; ++i) {
                const auto x = .1f*tone(i,f,rate);
                fx.process({x,-x});
            }
            const auto peakDb = fx.view.in[point].load();
            const auto count = fx.view.frames.load();
            test(count >= 80 && std::abs(peakDb+20)<1.5 && std::abs(fx.view.out[point].load()+20)<1.5
                 && fx.view.in[point-4] < -32 && fx.view.in[point+4] < -32
                 && std::all_of(fx.view.delta.begin(),fx.view.delta.end(),[](auto& v) { return v.load() < -115; }),
                 std::to_string(rate)+" Hz, "+std::to_string(int(f))+" Hz anti-phase stereo at "+
                 std::to_string(peakDb)+" dBFS, "+std::to_string(count/2)+" frames/s and no Delta energy");
        }
        fx.reset();
        fx.update(flat());
        for (int i = 0; i < rate; ++i) fx.process({});
        bool silent = true;
        for (size_t i = 0; i < V::points; ++i) silent &= fx.view.in[i] == -120 && fx.view.out[i] == -120;
        test(silent,"Silence at -120 dBFS, "+std::to_string(rate)+" Hz");
    }
}

Samples sine(FX& fx, Settings p, double hz = 110, float amplitude = .25f, int rate = sr) {
    fx.prepare(float(rate));
    fx.update(p);
    Samples x(rate/5);
    const int warm = p[FX::source] > .5f ? rate*2 : rate/2;
    for (int i = 0; i < warm; ++i) fx.process(both(amplitude*tone(i,hz,rate)));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = fx.process(both(amplitude*tone(int(i)+warm,hz,rate)));
    return x;
}

// A coherent rectangular window and a least-squares fit to *every* legitimate
// in-band harmonic. Count all remaining energy (even DC and noise) as alias.
double aliases(const Samples& y, int rate, int hz) {
    std::vector<double> residual;
    for (auto v : y) residual.push_back(v.l);
    double fundamental = 0;
    for (int f = hz; f < rate/2; f += hz) {
        double a = 0, b = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            const double angle = cycle*f*i/rate;
            a += y[i].l*std::cos(angle);
            b += y[i].l*std::sin(angle);
        }
        a *= 2./y.size();
        b *= 2./y.size();
        if (f == hz) fundamental = std::hypot(a,b);
        for (size_t i = 0; i < y.size(); ++i) {
            const double angle = cycle*f*i/rate;
            residual[i] -= a*std::cos(angle)+b*std::sin(angle);
        }
    }
    double sum = 0;
    for (double v : residual) sum += v*v;
    return db(std::sqrt(sum*2/y.size()) / fundamental);
}

void aliasing(FX& fx) {
    for (int rate : {44100,48000,96000}) {
        for (float a : {.25f,1.f}) {
            const auto x = sine(fx,setting(FX::clip),5000,a,rate);
            const auto error = aliases(x,rate,5000);
            test(error < -80,"Clip 5 kHz, +18 dB, input "+std::to_string(db(a))+" dBFS at "+
                 std::to_string(rate)+" Hz, total alias "+std::to_string(error)+" dBc");
        }
    }
}

Settings louder() { return setting(FX::tube,20,0,1,.3f); }

void louderLesson(FX& fx) {
    const auto steel = guitar(true);
    const auto wet = render(fx,steel,louder());
    const auto rise = integrated(wet)-integrated(steel);
    const auto fall = db(peak(steel)/peak(wet));
    test(rise > 1 && fall > 1,"Louder lesson, peaks down "+std::to_string(fall)+
         " dB while loudness rises "+std::to_string(rise)+" LU");
}

void laws(FX& fx, const Samples& drumsIn) {
    std::array<double,4> loss {}, third {};
    for (auto t : types) {
        const std::string label = names[t];
        auto p = setting(t);
        const auto toneAt = [&](int drive) {
            auto patch = p;
            patch[FX::drive] = float(drive);
            const auto y = sine(fx,patch);
            std::array<double,9> h {};
            for (int i = 1; i <= 8; ++i) h[i] = at(y,110*i);
            for (int i = 2; i <= 8; ++i) h[i] = db(h[i]/h[1]);
            return h;
        };
        const auto h = toneAt(18), soft = toneAt(10), hard = toneAt(24);
        const int main = t == FX::tube ? 2 : 3;
        bool signature = h[main] > -29 && h[main] > soft[main]+3 && hard[main] > h[main]+1;
        for (int i = 2; i <= 8; ++i)
            if (i != main) signature &= h[i] < h[main]-6;
        if (t != FX::tube) for (int i : {2,4,6,8}) signature &= h[i] < -105;
        third[t] = h[3];
        test(signature,label+" H2 "+std::to_string(h[2])+", H3 "+std::to_string(h[3])+", H5 "+
             std::to_string(h[5])+" dBc, growth from 10 through 18 to 24 dB");
        const auto wet = render(fx,drumsIn,p);
        loss[t] = db(peak(drumsIn)/peak(wet));
        test(std::abs(peak(region(wet,2,3))-fx.view.peakOut)<1.e-6 &&
             std::abs(peak(region(drumsIn,2,3))-fx.view.peakIn)<1.e-6 && std::isfinite(loss[t]),
             label+" drum peak reduction "+std::to_string(loss[t])+" dB, loudness change "+
             std::to_string(integrated(wet)-integrated(drumsIn))+" LU");

        // Compare unfiltered samples tapped at the 8x stage, before DC
        // removal and the tape shelves. Exercise both halves of each curve.
        double worst = 0;
        for (float drive : {0,6,18,30}) {
            p[FX::drive] = drive;
            fx.prepare(sr);
            fx.update(p);
            for (int i = 0; i < sr/2; ++i) {
                fx.process(both(.96f*tone(i,37)));
                if ((i+1)%(sr/100) == 0)
                    worst = std::max(worst,std::abs(double(FX::curve(p,fx.view.stageIn))-fx.view.stageOut));
            }
        }
        test(worst < 2.e-6,label+" plotted curve agrees with actual 8x stage, worst "+std::to_string(worst));

        auto bright = setting(t,18,9);
        auto dark = setting(t,18,-9);
        double deviation = 0;
        for (auto settingNow : {bright,dark}) {
            for (float f : {50,700,4000,16000}) {
                auto small = sine(fx,settingNow,f,.00001f);
                deviation = std::max(deviation,std::abs(db(at(small,f)/.00001)));
                settingNow[FX::drive] = .1f;
                const auto quiet = sine(fx,settingNow,f,.12f);
                deviation = std::max(deviation,std::abs(db(at(quiet,f)/.12)));
                settingNow[FX::drive] = 18;
            }
        }
        test(deviation < .25,label+" small-signal unity and low Drive, Focus at both stops, worst "+
             std::to_string(deviation)+" dB");
    }
    test(loss[FX::clip] > 3 && loss[FX::clip] > loss[FX::tube] && loss[FX::clip] > loss[FX::tape] &&
         loss[FX::clip] > loss[FX::transformer] && third[FX::clip] > third[FX::tape]+5,
         "Clip shaves the most and has a stronger third than Tape");
    auto ratio = [&](Settings p, int f, int h, float a = .25f) {
        auto y = sine(fx,p,f,a);
        return db(at(y,f*h)/at(y,f));
    };
    const auto bright = setting(FX::clip,18,8), dark = setting(FX::clip,18,-8);
    const auto lo = ratio(dark,90,3)-ratio(bright,90,3);
    const auto hi = ratio(bright,3800,3)-ratio(dark,3800,3);
    test(lo > 10 && hi > 10, "Focus moves third harmonic by "+std::to_string(lo)+" dB at 90 Hz and "+
         std::to_string(hi)+" dB the other way at 3.8 kHz");
    const auto iron = setting(FX::transformer);
    test(ratio(iron,90,3) > ratio(iron,4000,3)+30, "Transformer spares the top");
    const auto band = [&](int f) {
        auto y = sine(fx,setting(FX::tape),f,.12f);
        return db(at(y,f)/.12);
    };
    const auto bass = band(40), mid = band(1000), air = band(14000);
    test(bass > mid+.4 && air < mid-1, "Tape bass bump and treble loss, 40 Hz, 1 kHz, 14 kHz: "+
         std::to_string(bass)+", "+std::to_string(mid)+", "+std::to_string(air)+" dB");
    auto valve = setting(FX::tube);
    valve[FX::bias] = 0;
    test(ratio(valve,110,2) < -100 && ratio(setting(FX::tube),110,2) > -20,
         "Tube Bias brings in the octave");
}

void paths(FX& fx, const Samples& x) {
    for (auto t : types) {
        auto p = setting(t,0,9);
        p[FX::match] = 1;
        auto y = render(fx,x,p);
        p[FX::listen] = FX::hearDelta;
        auto silent = render(fx,x,p);
        test(std::equal(y.begin(),y.end(),x.begin(),same) && peak(silent)==0,
             std::string(names[t])+" Drive zero, Mix 100%, bit-exact wire and silent Delta");
        p = setting(t,18,-3);
        y = render(fx,x,p,37);
        const auto large = render(fx,x,p,1024);
        test(difference(y,large)==0,std::string(names[t])+" identical 37 and 1024 sample blocks");
        p[FX::mix] = .37f;
        const auto blend = render(fx,x,p);
        double error = 0;
        for (size_t i = 0; i < x.size(); ++i)
            error = std::max({error,std::abs(.63*x[i].l+.37*y[i].l-blend[i].l),std::abs(.63*x[i].r+.37*y[i].r-blend[i].r)});
        p[FX::mix] = 0;
        test(error < 2.e-7 && difference(render(fx,x,p),x)==0,std::string(names[t])+" linear parallel Mix and exact end stop");
        p[FX::mix] = 1;
        p[FX::output] = 15;
        p[FX::match] = 1;
        p[FX::listen] = FX::hearDry;
        const auto dry = render(fx,x,p);
        p[FX::listen] = FX::hearDelta;
        const auto delta = render(fx,x,p);
        bool exact = peak(delta) > .001;
        for (size_t i = 0; i < x.size(); ++i)
            exact &= same(dry[i],x[i]) && same({y[i].l-x[i].l,y[i].r-x[i].r},delta[i]);
        test(exact,std::string(names[t])+" bit-exact Dry and Output minus Dry equals Delta even with trim and Match on Delta");
    }
    auto p = setting(FX::clip,24);
    p[FX::match] = 1;
    auto matched = render(fx,x,p,37);
    p[FX::output] = -24;
    test(difference(matched,render(fx,x,p,1024))==0,"Match ignores Output, independent of block length");
    p[FX::drive] = 0;
    fx.update(p);
    for (int i = 0; i < sr/10; ++i) fx.process(x[i]);
    test(fx.view.matched==0 && same(fx.process({.25f,-.5f}),{.25f,-.5f}), "Drive back to zero releases remembered Match gain");
}

void telemetry(FX& fx) {
    for (int rate : {22050,44100,48000,96000,192000}) {
        auto p = setting(FX::tube);
        p[FX::source] = FX::testTone;
        p[FX::listen] = FX::hearDry;
        const auto dry = sine(fx,p,997,.8f,rate);
        const auto fundamental = at(dry,110,rate);
        double trash = 0;
        for (int h = 2; h <= 8; ++h) trash += at(dry,110*h,rate);
        test(std::abs(fundamental-.25) < 1.e-6 && db(trash/fundamental) < -120 &&
             at(dry,997,rate)<1.e-6,"Test tone replaces input, pure 110 Hz at "+std::to_string(db(fundamental))+
             " dBFS, "+std::to_string(rate)+" Hz");
        bool ok = true;
        for (auto t : types) {
            p[FX::type] = float(t);
            p[FX::listen] = FX::hearOutput;
            const auto y = sine(fx,p,997,.9f,rate);
            const auto f = at(y,110,rate);
            double thd = 0;
            for (int h = 2; h <= 40; ++h) {
                const auto v = at(y,110*h,rate)/f;
                thd += v*v;
                if (h <= 8) ok &= std::abs(std::max(-120.,db(v))-fx.view.harmonics[h-2]) < .4;
            }
            ok &= std::abs(100*std::sqrt(thd)-fx.view.thd) < .02 && std::abs(peak(y)-fx.view.peakOut)<.003;
            const auto wave = fx.view.wave.read(fx.view.wave.written()-1);
            for (size_t i = 0; i < FX::View::samples; ++i)
                ok &= std::abs(wave[2*i]-.25*std::sin(2*cycle*i/FX::View::samples)) < .018;
            ok &= std::abs(fx.view.peakIn-.25)<.001 && fx.view.typical > .135 && fx.view.reach > .21;
        }
        test(ok,"Actual H2 to H8, THD, triggered waveform, stage levels and peaks at "+std::to_string(rate)+" Hz");
    }
    auto p = setting(FX::clip);
    p[FX::source] = FX::testTone;
    p[FX::listen] = FX::hearDelta;
    auto delta = sine(fx,p);
    const auto energy = [&](const auto& spectrum, int from = 46, int to = 51) {
        double sum = 0;
        for (int i = from; i <= to; ++i) sum += std::pow(10.,spectrum[i].load()/10.);
        return .5*db(sum);
    };
    test(std::abs(energy(fx.view.delta,27,32)-db(at(delta,110))) < .5,
         "Delta fundamental is measured after complex subtraction");
    test(std::abs(energy(fx.view.delta)-db(at(delta,330)))<.5 && energy(fx.view.in)<-90 &&
         std::abs(energy(fx.view.out)-db(at(delta,330)))<.5,"Input ghost, new third and complex Delta on the spectrum");
}
void matching(FX& fx, const Samples& input, const std::string& name) {
    Samples reference;
    for (int i = 0; i < 4; ++i) reference.insert(reference.end(),input.begin(),input.end());
    const double original = integrated(reference);
    for (auto t : types) {
        auto p = setting(t);
        p[FX::output] = 18;
        p[FX::match] = 1;
        fx.prepare(sr);
        fx.update(p);
        Samples last(reference.size());
        float low = 24, high = -24, prev = 0, fastest = 0;
        bool start = true;
        for (int pass = 0; pass < 9; ++pass) {
            for (size_t i = 0; i < input.size(); ++i) {
                const auto y = fx.process(input[i]);
                if (pass >= 5) last[(pass-5)*input.size()+i] = y;
                const float gain = fx.view.matched.load();
                if (pass == 0 && i < sr*4/10) start &= gain == 0;
                if (pass >= 5) { low = std::min(low,gain); high = std::max(high,gain); }
                fastest = std::max(fastest,std::abs(gain-prev)*sr);
                prev = gain;
            }
        }
        const auto error = integrated(last)-original;
        const auto meters = fx.view.loudnessOut.load()-fx.view.loudnessIn.load();
        for (int i = 0; i < sr; ++i) fx.process({});
        test(start && fastest<3.1 && high-low<.5 && std::abs(error)<.5 && std::abs(meters)<.5 && prev==fx.view.matched,
             name+" "+names[t]+" Match, hold, slew, ripple "+std::to_string(high-low)+" dB, error "+
             std::to_string(error)+" LU, short-term metered difference "+std::to_string(meters));
    }
}

void modulation() {
    // Delay the control move in a second engine by one sample. Subtraction
    // removes the edge of the audio itself, even during a cymbal hit.
    FX a, b;
    auto noise = drums();
    for (size_t j = 0; j < FX::count; ++j) {
        auto p = setting(FX::tube);
        p[FX::output] = -4;
        a.prepare(sr);
        b.prepare(sr);
        a.update(p);
        b.update(p);
        double jump = 0;
        const auto& spec = FX::controls[j];
        int step = 0;
        for (size_t i = 0; i < noise.size(); ++i) {
            if (i%433 == 0) {
                ++step;
                p[j] = spec.unit == Unit::choice ? float(step%(1+int(spec.high))) : step%2 ? spec.high : spec.low;
                a.update(p);
            }
            if (i%433 == 1) b.update(p);
            const auto v = a.process(noise[i]), w = b.process(noise[i]);
            jump = std::max(jump,double(std::max(std::abs(v.l-w.l),std::abs(v.r-w.r)))/(1+v.peak()));
        }
        test(jump < .025,std::string(spec.name)+" rapid moves, largest relative step "+std::to_string(jump));
    }
}

void stress(FX& fx) {
    Random rng;
    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (int rate : {8000,22050,32000,44100,48000,88200,96000,176400,192000}) {
        bool ok = true;
        fx.prepare(float(rate));
        for (int i = 0; i < rate; ++i) {
            if (i%173 == 0) {
                Settings p;
                for (auto& f : p) f = rng.bipolar()*1.e30f;
                p[(i/173)%FX::count] = i%2 ? nan : inf;
                p[FX::type] = float(i%4);
                if (i%3 == 0) p[FX::listen] = p[FX::source] = 0;
                fx.update(p);
                fx.event({0x90,72,127});
                fx.publish();
            }
            const auto y = fx.process({i%5 ? rng.bipolar()*1.e20f : nan,i%7 ? rng.bipolar() : inf});
            ok &= std::isfinite(y.l) && std::isfinite(y.r) && std::isfinite(fx.view.matched)
               && std::isfinite(fx.view.loudnessIn) && std::isfinite(fx.view.loudnessOut);
        }
        fx.update(setting(FX::tape));
        for (int i = 0; i < rate*3; ++i) {
            const auto y = fx.process({});
            ok &= std::fpclassify(y.l)!=FP_SUBNORMAL && std::fpclassify(y.r)!=FP_SUBNORMAL;
            if (i > rate*2) ok &= y.peak()==0;
        }
        fx.update(flat());
        for (int i = 0; i < rate/4; ++i) {
            const Frame input {.5f,-.2f};
            const auto y = fx.process(input);
            if (i > rate/5) ok &= same(y,input);
        }
        for (auto t : types) {
            fx.reset();
            fx.update(setting(t));
            for (int i = 0; i < rate/20; ++i) {
                const auto y = fx.process(both(rng.bipolar()));
                ok &= y.l==y.r && fx.view.matched==0;
            }
        }
        fx.reset();
        fx.update(setting(FX::tube));
        for (int i = 0; i < rate/10; ++i) ok &= fx.process({}).peak()==0 && fx.view.matched==0;
        test(ok,"Hostile input, recovery, exact mono and reset at "+std::to_string(rate)+" Hz");
    }
}

void presets(FX& fx, const Samples& x) {
    for (size_t j = 0; j < FX::presets.size(); ++j) {
        const auto& preset = FX::presets[j];
        auto p = preset.values;
        bool ok = true;
        for (size_t i = 0; i < FX::count; ++i)
            ok &= FX::controls[i].clamp(p[i],0)==p[i] && FX::controls[i].inPreset==(i<FX::listen);
        p[FX::match] = 0;
        const auto wet = render(fx,x,p);
        ok &= std::isfinite(peak(wet)) && rms(wet)>.001 && ((difference(x,wet)==0)==(j==7));
        const auto y = sine(fx,p);
        const auto partial = [&](int h) { return db(at(y,h*110)/at(y,110)); };
        const auto shave = db(peak(x)/peak(wet));
        switch (j) {
            case 0: ok &= partial(2)>-22; break;
            case 1: ok &= partial(2)>-35 && p[FX::mix]<.7; break;
            case 2: ok &= p[FX::type]==float(FX::tape) && shave>1; break;
            case 3: ok &= partial(3)>-20 && p[FX::focus]<0; break;
            case 4: ok &= shave>1 && shave<3.5; break;
            case 5: ok &= p[FX::mix]<.3 && partial(3)>-40; break;
            case 6: ok &= partial(3)>-14 && shave>5; break;
            case 7: ok &= p[FX::drive]==0; break;
        }
        test(ok,std::string(preset.name)+" controls in range and intended response, drum peaks down "+std::to_string(shave)+" dB");
    }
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
    if (folder.empty()) return {};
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
    return {};
}

Samples bassLine() {
    Samples x(8*sr);
    constexpr std::array<int,16> line {28,28,35,31,33,33,31,35,28,35,40,38,33,31,30,28};
    for (size_t i = 0; i < line.size(); ++i) {
        const auto start = int(i)*sr/2+(i%2 ? 540 : 0);
        const float f = hz(line[i]), length = i%4 == 1 ? .29f : .48f;
        for (int j = 0; j < sr/2; ++j) {
            const float s = float(j)/sr;
            const auto v = tau*f*(s+.00038f*(1-std::exp(-s*53)));
            const auto env = smooth(s*145)*smooth((length-s)*32)*std::exp(-s*2.7f);
            place(x,start+j,(i%4 ? .79f : 1.f)*env*(std::sin(v)+.065f*std::sin(2*v+.15f)));
        }
    }
    finish(x,.55f);
    return x;
}

// Apply the very same small-speaker roll-off AFTER each render. A fourth-
// order high-pass at 200 Hz, including the dry comparison and Delta.
Samples speaker(Samples x) {
    for (auto q : {.5411961001,1.306562965}) {
        const double g = std::tan(std::numbers::pi*200/sr), norm = 1/(1+g/q+g*g);
        for (auto channel : {&Frame::l,&Frame::r}) {
            double z1 = 0, z2 = 0;
            for (auto& sample : x) {
                const double a = sample.*channel*norm, y = a+z1;
                z1 = z2-2*a-2*(g*g-1)*norm*y;
                z2 = a-(1-g/q+g*g)*norm*y;
                sample.*channel = float(y);
            }
        }
    }
    return x;
}

Samples groove() {
    const auto bar = drums();
    Samples x(8*sr);
    for (size_t i = 0; i < x.size(); ++i) {
        const auto v = bar[i%bar.size()];
        const float level = i < bar.size() ? 1.f : i < bar.size()*2 ? .84f : .95f;
        x[i] = {level*v.l,level*v.r};
    }
    finish(x);
    return x;
}

struct Take {
    std::string label;
    Settings settings;
    bool match = true, delta = true;
};

void group(FX& fx, std::ostream& guide, const std::string& title, const std::string& cue,
           const Samples& input, std::initializer_list<Take> takes, bool small = false) {
    if (input.empty()) {
        std::cout << "SKIP  " << title << " needs its dry WAV supplied with --sources\n";
        guide << '\n' << title << " needs the original recording supplied with --sources.\n";
        return;
    }
    std::vector<std::pair<std::string,Samples>> files {{"Dry",input}};
    guide << '\n' << title << '\n' << cue << '\n';
    const double reference = integrated(input);
    double error = 0;
    bool ok = true;
    for (const auto& take : takes) {
        auto p = take.settings;
        const auto first = files.size()+1;
        guide << first;
        if (take.delta) guide << " and " << first+1;
        guide << "   " << names[int(p[FX::type])] << "   Drive " << p[FX::drive] << " dB   Focus " << p[FX::focus]
              << " dB   Bias " << 100*p[FX::bias] << "%   Mix " << 100*p[FX::mix] << "%   Output " << p[FX::output]
              << " dB   Match " << (take.match ? "on" : "off") << '\n';
        p[FX::match] = take.match;
        const auto print = [&](FX::Listen listen) {
            p[FX::listen] = float(listen);
            // Give Match a soundcheck, then print the complete pass with
            // Match still following the performance, as on a loop in a DAW.
            auto audio = render(fx,input,p,128,3);
            for (size_t i = 0; i < audio.size(); ++i) {
                const float f = smooth(float(i)/48)*smooth(float(audio.size()-1-i)/480);
                audio[i].l *= f;
                audio[i].r *= f;
            }
            return audio;
        };
        files.emplace_back(take.label+" Output",print(FX::hearOutput));
        const auto change = integrated(files.back().second)-reference;
        if (take.match) error = std::max(error,std::abs(change));
        else ok &= change>1;
        std::cout << title << " " << take.label << " " << change << " LU vs Dry\n";
        if (take.delta) files.emplace_back(take.label+" Delta",print(FX::hearDelta));
    }
    if (small) {
        guide << "4 to 6   The same three files again with a 200 Hz low cut after each, 24 dB an octave.\n";
        for (size_t i = 0; i < 3; ++i) files.emplace_back("Small speaker "+files[i].first,speaker(files[i].second));
        const double lift = integrated(files[4].second)-integrated(files[3].second);
        test(lift>8,"Bass through the small speaker gains "+std::to_string(lift)+" LU");
    }
    float maximum = 0;
    for (const auto& file : files) maximum = std::max(maximum,peak(file.second));
    const auto gain = std::min(.89f/maximum,dbGain(float(-24-reference)));
    for (size_t i = 0; i < files.size(); ++i) {
        const auto& [label,audio] = files[i];
        const auto file = title+" - "+std::to_string(i+1)+" "+label+".wav";
        ok &= peak(audio)>.00001 && peak(audio)*gain<1 && audio.size()==8*sr &&
              (destination.empty() || writeWave(destination/file,audio,gain));
    }
    test(ok && error<.5,title+" — "+std::to_string(files.size())+" renders, peak "+std::to_string(gain*maximum)+
         ", max Match error "+std::to_string(error)+" LU");
}

void demos(FX& fx, const fs::path& folder) {
    const auto sung = voice(true), steel = guitar(true);
    std::ostringstream guide;
    guide << "BURNGLASS     Listen in this order\n\n"
             "Keep your volume steady. Each group shares one recording level.\n"
             "Dry is the original. Output is the result. Delta is the change before\n"
             "Output level and Match, so the two Match examples share one Delta.\n"
             "Match has had two passes to settle. Bias only affects Tube.\n"
             "All examples use Input. Negative Focus pushes the bass harder, positive the treble.\n";

    group(fx,guide,"1 Four bends",
          "Follow the same ringing chord through the four shapes, from Tube’s extra octave to Clip’s rasp.",
          steel,{{"Tube",setting(FX::tube)},{"Tape",setting(FX::tape)},
                 {"Transformer",setting(FX::transformer)},{"Clip",setting(FX::clip)}});
    const auto lift = louder();
    group(fx,guide,"2 Louder",
          "The peaks fall as loudness rises in file 2, so compare Dry with file 3 to judge the tone at equal loudness.",
          steel,{{"Match off",lift,false,false},{"Match on",lift}});
    group(fx,guide,"3 Bass",
          "Keep the volume down for the second trip through the line and listen for the tune reappearing above the missing bottom.",
          bassLine(),{{"Transformer",FX::presets[3].values}},true);
    group(fx,guide,"4 Drums",
          "Compare the crack of the loudest hits with the weight of the rest of the kit.",
          groove(),{{"Drum Tops",FX::presets[4].values}});
    group(fx,guide,"5 Voice",
          "Follow the strong vowels as the extra octave lifts them out of the breath around them.",
          sung,{{"A Step Closer",FX::presets[1].values}});
    group(fx,guide,"6 Too far",
          "Listen for separate strings turning into a single buzz on the opening chord.",
          steel,{{"Too Far",FX::presets[6].values}});
    group(fx,guide,"7 Footboard",
          "On Folk Stomp, listen for a rounder footfall underneath the softer tick.",
          source(folder,"footboard","01-4-4-folk-stomp.wav"),{{"Tape",setting(FX::tape,16)}});
    group(fx,guide,"8 Skein",
          "On Felt and Cedar, listen for the edge of the note showing through a little parallel grit.",
          source(folder,"skein","02 - Felt & Cedar.wav"),{{"Parallel Grit",FX::presets[5].values}});
    if (!destination.empty()) {
        std::ofstream file(destination/"Listen in this order.txt");
        file << guide.str();
        file.close();
        test(file.good(),"Listening guide and settings");
    }
}

} // namespace
int main(int argc, char** argv) {
    fs::path sources;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i+1 == argc || (flag != "--out" && flag != "--sources")) {
            std::cerr << "usage: burnglass_render [--out demo-folder] [--sources wav-folder]\n";
            return 2;
        }
        (flag == "--out" ? destination : sources) = argv[++i];
    }
    FX fx;
    std::cout << std::unitbuf;
    const auto kit = drums();
    aliasing(fx);
    speed(fx,kit);
    laws(fx,kit);
    louderLesson(fx);
    weighting(fx);
    spectra(fx);
    telemetry(fx);
    paths(fx,kit);
    modulation();
    stress(fx);
    presets(fx,kit);
    matching(fx,kit,"Drums");
    matching(fx,guitar(),"Guitar");
    matching(fx,voice(),"Voice");
    if (!destination.empty() || !sources.empty()) {
        if (!destination.empty()) fs::create_directories(destination);
        demos(fx,sources);
    }
    return result();
}
