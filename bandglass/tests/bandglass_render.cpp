#include "Bandglass.h"
#include "Check.h"

#include <chrono>
#include <ctime>
#include <complex>
#include <iomanip>
#include <sstream>

using namespace check;
using FX = bandglass::Bandglass;
using Settings = FX::Settings;
namespace fs = std::filesystem;

namespace {
constexpr std::array types {FX::clean, FX::console, FX::passive};
constexpr std::array names {"Clean", "Console", "Passive"};
constexpr double cycle = 2 * std::numbers::pi;
float tone(int i, double f = 1000, int rate = sr) { return float(std::cos(cycle * i * f / rate)); }
double db(double x) { return 20 * std::log10(std::max(x, 1.e-12)); }

double square(double x) { return x*x; }

Settings flat(FX::Type family = FX::clean) {
    auto p = FX::presets.back().values;
    p[FX::type] = float(family);
    p[FX::match] = 0;
    return p;
}

Settings full(FX::Type family = FX::clean) {
    auto p = flat(family);
    p[FX::lowCut] = 68;
    p[FX::slope] = 1;
    p[FX::lowShelfGain] = 6;
    p[FX::lowGain] = -4;
    p[FX::midGain] = -9;
    p[FX::highGain] = 3;
    p[FX::highShelfGain] = 9;
    p[FX::highCut] = 18000;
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

void speed(FX& fx, const Samples& input) {
    for (const auto type : types) {
        auto p = full(type);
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
        test(factor > 150 && std::isfinite(sum), std::string(names[type]) + " stereo, seven bands, Match and spectra at 48 kHz: "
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
    // A little stand rumble and two close-mic plosives for the low cut.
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
                 && fx.view.in[point-4] < -32 && fx.view.in[point+4] < -32,
                 std::to_string(rate)+" Hz, "+std::to_string(int(f))+" Hz anti-phase stereo at "+
                 std::to_string(peakDb)+" dBFS, "+std::to_string(count/2)+" frames/s");
        }
        fx.reset();
        fx.update(flat());
        for (int i = 0; i < rate; ++i) fx.process({});
        bool silent = true;
        for (size_t i = 0; i < V::points; ++i) silent &= fx.view.in[i] == -120 && fx.view.out[i] == -120;
        test(silent,"Silence at -120 dBFS, "+std::to_string(rate)+" Hz");
    }
}

using Complex = std::complex<double>;
using Transform = std::vector<Complex>;

// Independent, full-resolution transform for offline transfer measurements.
void fft(Transform& x) {
    const auto n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t k = n/2;
        for (; (j&k); k /= 2) j ^= k;
        j |= k;
        if (j > i) std::swap(x[i],x[j]);
    }
    for (size_t size = 2; size <= n; size *= 2) {
        const auto turn = std::polar(1.,-cycle/size);
        for (size_t i = 0; i < n; i += size) {
            Complex w = 1;
            for (size_t k = i; k < i+size/2; ++k) {
                const auto a = x[k], b = w*x[k+size/2];
                x[k] = a+b;
                x[k+size/2] = a-b;
                w *= turn;
            }
        }
    }
}

struct Response {
    Transform bins;
    int rate;
    double hz(size_t i) const { return double(rate)*i/bins.size(); }
    double at(double f) const { return std::abs(bins[size_t(std::round(f*bins.size()/rate))]); }
    double level(double f) const { return db(at(f)); }
};

Response impulse(FX& fx, Settings p, int rate = sr, size_t n = 65536, Event event = {}) {
    fx.prepare(float(rate));
    fx.update(p);
    if (event.kind) {
        fx.event(event);
        for (int i = 0; i < rate/20; ++i) fx.process({});
    }
    Transform x(n);
    // A 1 kHz fourth-order high-pass is down 136 dB at 20 Hz. Average
    // different impulse mantissas there to remove float-output rounding.
    const int passes = p[FX::lowCut] > 600 && p[FX::slope] ? 128 : 1;
    for (int pass = 0; pass < passes; ++pass) {
        const float left = std::exp2(-float(pass)/passes), right = std::exp2(-(pass+.5f)/passes);
        for (size_t i = 0; i < n; ++i) {
            const auto v = fx.process(i == 0 ? Frame{left,right} : Frame{});
            x[i] += .5*(double(v.l)/left+double(v.r)/right)/passes;
        }
    }
    fft(x);
    return {std::move(x),rate};
}

constexpr std::array<size_t,7> freq {FX::lowCut,FX::lowShelf,FX::lowFreq,FX::midFreq,
                                      FX::highFreq,FX::highShelf,FX::highCut};
Settings single(FX::Band band, float f, float gain, float q, FX::Type type = FX::clean) {
    auto p = flat(type);
    const auto index = freq[band];
    p[index] = f;
    if (band == FX::cutLow || band == FX::cutHigh) p[FX::slope] = q == 24;
    else {
        p[index+1] = gain;
        if (band >= FX::bellLow && band <= FX::bellHigh) p[index+2] = q;
    }
    return p;
}

void curves(FX& fx) {
    for (int rate : {44100,48000,96000}) for (auto type : types) {
        double worst = 0;
        std::string where;
        auto inspect = [&](Settings p, FX::Band band, double seconds) {
            const size_t n = std::bit_ceil(size_t(rate*std::max(.09,seconds)));
            const auto response = impulse(fx,p,rate,n);
            for (size_t i = 1; response.hz(i) <= 20000; ++i) {
                const auto f = float(response.hz(i));
                if (f < 20) continue;
                const auto expected = band == FX::bands ? FX::response(p,f) : FX::band(p,band,f);
                const auto error = std::abs(db(std::abs(response.bins[i]))-expected);
                if (error > worst || !std::isfinite(error)) {
                    worst = error;
                    where = (band == FX::bands ? std::string("series") :
                            std::string(FX::controls[freq[band]].name)+" "+std::to_string(int(p[freq[band]])))
                          +" at "+std::to_string(f)+" Hz";
                }
            }
        };
        for (auto job : {FX::bellLow,FX::bellMid,FX::bellHigh}) {
            const auto& spec = FX::controls[freq[job]];
            for (float f : {spec.low,std::sqrt(spec.low*spec.high),spec.high})
                for (float q : {.3f,1.f,4.f,12.f}) for (float g : {-18.f,-6.f,6.f,18.f}) {
                    const auto p = single(job,f,g,q,type);
                    const auto shape = FX::shape(p,job);
                    const auto damp = 1./(shape.q*dbGain(g*.5f));
                    inspect(p,job,4.8*std::max(1/damp,damp)/f);
                }
        }
        for (auto job : {FX::shelfLow,FX::shelfHigh}) {
            const auto& spec = FX::controls[freq[job]];
            for (float f : {spec.low,std::sqrt(spec.low*spec.high),spec.high})
                for (float g : {-18.f,-3.f,3.f,18.f}) inspect(single(job,f,g,1,type),job,9./f);
        }
        const double toneError = worst;
        for (float slope : {12,24}) {
            for (float f : {20.1f,90.f,1000.f}) inspect(single(FX::cutLow,f,0,slope,type),FX::cutLow,std::max(.25,9./f));
            for (float f : {1000.f,12000.f,19999.f}) inspect(single(FX::cutHigh,f,0,slope,type),FX::cutHigh,.15);
        }
        inspect(full(type),FX::bands,1.);
        test(worst < .25,std::string(names[type])+" "+std::to_string(rate)+" Hz, worst impulse error "+
             std::to_string(worst)+" dB, "+where+", bells and shelves "+std::to_string(toneError)+" dB");
    }
}

bool same(Frame x, Frame y) { return std::bit_cast<uint64_t>(x) == std::bit_cast<uint64_t>(y); }

void paths(FX& fx, const Samples& input) {
    auto x = input;
    x[0] = {-0.f,8.f};
    x[1] = {-8.f,std::numeric_limits<float>::min()};
    const auto wire = render(fx,x,FX::presets.back().values);
    test(std::equal(x.begin(),x.end(),wire.begin(),same),"Flat, open cuts and Match form a bit-exact wire");
    // A host's parameter steps leave a few ten-millionths of a dB where the user set 0.
    auto nearly = FX::presets.back().values;
    for (auto gain : {FX::lowShelfGain,FX::lowGain,FX::midGain,FX::highGain,FX::highShelfGain}) nearly[gain] = 2.7e-7f;
    const auto stepped = render(fx,x,nearly);
    test(std::equal(x.begin(),x.end(),stepped.begin(),same),"0 dB as a host stores it is still a bit-exact wire");
    auto matched = single(FX::bellMid,1000,9,1);
    matched[FX::match] = 1;
    fx.prepare(sr);
    fx.update(matched);
    for (int i = 0; i < sr; ++i) fx.process(both(.1f*tone(i)));
    const bool engaged = fx.view.matched < -1;
    fx.update(FX::presets.back().values);
    for (int i = 0; i < sr/100; ++i) fx.process({});
    test(engaged && fx.view.matched==0 && same(fx.process({.25f,-.5f}),{.25f,-.5f}),
         "Taking the last band out also bypasses remembered Match gain");
    for (auto type : types) {
        auto p = full(type);
        const std::string name = names[type];
        bool equal = true;
        for (size_t i = 1; i <= 5; ++i) {
            auto off = p, zero = p;
            off[FX::lowShelfOn+i-1] = 0;
            zero[freq[i]+1] = 0;
            const auto bypassed = render(fx,input,off);
            const auto neutral = render(fx,input,zero);
            equal &= std::equal(bypassed.begin(),bypassed.end(),neutral.begin(),same);
        }
        test(equal,name+" bypassing any band equals setting its gain to zero, bit for bit");

        const auto wet = render(fx,x,p);
        p[FX::listen] = FX::hearDry;
        const auto dry = render(fx,x,p);
        p[FX::listen] = FX::hearDelta;
        p[FX::output] = 12;
        p[FX::match] = 1;
        const auto delta = render(fx,x,p);
        bool exact = true;
        for (size_t i = 0; i < x.size(); ++i)
            exact &= same(dry[i],x[i]) && std::abs(wet[i].l-x[i].l-delta[i].l)<1.e-6
                                      && std::abs(wet[i].r-x[i].r-delta[i].r)<1.e-6;
        test(exact && peak(delta) > .05,name+" Output minus bit-exact Dry nulls with Delta, independent of Match and trim");

        p[FX::listen] = FX::hearOutput;
        const auto shortBlocks = render(fx,input,p,37), longBlocks = render(fx,input,p,1024);
        Samples swapped = input, mono = input;
        for (auto& v : swapped) std::swap(v.l,v.r);
        for (auto& v : mono) v.r = v.l;
        auto reversed = render(fx,swapped,p);
        for (auto& v : reversed) std::swap(v.l,v.r);
        const auto centre = render(fx,mono,p);
        test(difference(shortBlocks,longBlocks)==0 && difference(shortBlocks,reversed)==0 &&
             std::all_of(centre.begin(),centre.end(),[](auto v){ return v.l == v.r; }),
             name+" identical at 37 and 1024 samples, channel symmetry and mono");
    }
    auto p = flat();
    p[FX::output] = 12;
    fx.prepare(sr);
    fx.update(p);
    test(std::abs(fx.process({8,-8}).l-8*dbGain(12)) < 1.e-5,"Zero latency, no ceiling above full scale");

    for (float g : {9,-9}) {
        p = single(FX::bellMid,1500,g,2);
        p[FX::listen] = FX::hearDelta;
        const auto r = impulse(fx,p);
        double worst = 0, maximum = 0, centre = 0;
        for (size_t i = 1; r.hz(i) <= 20000; ++i) {
            const double t = r.hz(i)/1500;
            const double law = std::abs(dbGain(g)-1)/std::hypot(1.,2*dbGain(.5f*g)*(t-1/t));
            const double measured = std::abs(r.bins[i]);
            if (measured > maximum) { maximum = measured; centre = r.hz(i); }
            worst = std::max(worst,std::abs(measured-law)/std::abs(dbGain(g)-1));
        }
        test(std::abs(centre-1500)<3 && worst < .05 && std::abs(maximum-std::abs(dbGain(g)-1))<.003,
             "Single bell Delta at "+std::to_string(int(g))+" dB, centre, scale and band-pass shape, peak-relative error "
             +std::to_string(worst));
    }
}

void families(FX& fx) {
    for (auto type : types) {
        bool correct = true;
        for (float g : {-12.f,-6.f,6.f,12.f}) for (float req : {.5f,1.f,6.f,12.f}) {
            const auto p = single(FX::bellMid,1500,g,req,type);
            const auto s = FX::shape(p,FX::bellMid);
            const auto r = impulse(fx,p,sr,131072);
            double best = 0, centre = 0, lo = 1.e6, hi = 0;
            for (size_t i = 1; r.hz(i) < 20000; ++i) {
                const auto y = std::copysign(1.,g)*db(std::abs(r.bins[i]));
                if (y > best) { best = y; centre = r.hz(i); }
                if (y >= std::abs(g)-3) { hi = r.hz(i); lo = std::min(lo,hi); }
            }
            // Q is centre / half-gain bandwidth. At a different depth the
            // analogue bell equation gives this factor for its -3 dB width.
            const double amplitude = dbGain(std::abs(g)), power = dbGain(2*(std::abs(g)-3));
            const double width = s.hz/s.q*std::sqrt((amplitude-power/amplitude)/(power-1));
            correct &= std::abs(centre/s.hz-1)<.01 && std::abs(best-std::abs(s.gainDb))<.01
                    && std::abs((hi-lo)/width-1)<.05;
        }
        test(correct,std::string(names[type])+" measured centres, gains and -3 dB widths agree with Shape");
    }
    double residual = 0;
    for (auto job : {FX::bellLow,FX::bellMid,FX::bellHigh,FX::shelfLow,FX::shelfHigh}) {
        const float f = FX::controls[freq[job]].high;
        const auto up = impulse(fx,single(job,f,18,8));
        const auto down = impulse(fx,single(job,f,-18,8));
        for (size_t i = 1; up.hz(i) <= 20000; ++i)
            residual = std::max(residual,std::abs(db(std::abs(up.bins[i]*down.bins[i]))));
    }
    test(residual < .01,"Clean boost then equal cut, worst residual "+std::to_string(residual)+" dB");
    auto q = [](FX::Type family, float g, float request) {
        return FX::shape(single(FX::bellMid,1000,g,request,family),FX::bellMid).q;
    };
    bool proportional = true, broad = true;
    for (float request : {.3f,1.f,3.f,12.f}) {
        proportional &= q(FX::console,1,request) < request && q(FX::console,-12,request) > request;
        broad &= q(FX::passive,6,request)<q(FX::passive,-6,request) && q(FX::passive,-6,request)<=1.2;
    }
    test(proportional && broad,"Console narrows with gain, Passive boosts broader than cuts, Q below 1.2");
    for (auto band : {FX::shelfLow,FX::shelfHigh}) {
        std::array<double,3> dip {}, bump {};
        for (auto type : types) {
            const double f = band == FX::shelfLow ? 200 : 5000;
            const auto r = impulse(fx,single(band,float(f),9,1,type));
            dip[type] = r.level(band == FX::shelfLow ? 2*f : f/2);
            bump[type] = r.level(band == FX::shelfLow ? f/2 : 2*f);
        }
        test(dip[0]>0 && dip[1]<-.1 && dip[2]<dip[1]-.25 && bump[0]<9 && bump[1]>9 && bump[2]>bump[1],
             std::string(band == FX::shelfLow ? "Low" : "High")+" shelf, monotone Clean, Console shoulder, deeper Passive dip");
    }
    for (float slope : {12,24}) {
        const auto low = impulse(fx,single(FX::cutLow,750,0,slope));
        const auto high = impulse(fx,single(FX::cutHigh,1500,0,slope));
        test(std::abs(low.level(750)+3.0103)<.01 && std::abs(high.level(1500)+3.0103)<.01
             && std::abs(low.level(187.5)-low.level(93.75)-slope)<.12 && std::abs(high.level(6000)-high.level(12000)-slope)<.12,
             std::to_string(int(slope))+" dB/octave, both measured slopes and -3 dB corners");
    }
}

void soloQuiz(FX& fx) {
    for (auto job : {FX::shelfLow,FX::bellLow,FX::bellMid,FX::bellHigh,FX::shelfHigh}) {
        auto p = flat();
        p[FX::solo] = float(job);
        p[FX::listen] = FX::hearDelta;
        p[FX::output] = 9;
        const float f = p[freq[job]];
        const auto r = impulse(fx,p);
        p[freq[job]+1] = 15;
        const auto other = impulse(fx,p);
        bool ok = r.bins == other.bins;
        if (job == FX::shelfLow) ok &= r.level(f/5)>-.05 && r.level(f*5)<-26;
        else if (job == FX::shelfHigh) ok &= r.level(19500)>-.2 && r.level(f/5)<-26;
        else ok &= std::abs(r.level(f)) < .01 && r.level(f/3)<-8 && r.level(3*f)<-8;
        test(ok,std::string("Solo ")+FX::controls[freq[job]].name+" passes its region at unity regardless of gain");
    }

    auto p = full(FX::passive);
    const auto saved = p;
    double worst = 0;
    for (int centre : {63,1000,16000}) for (int tenths : {-75,90}) {
        const auto r = impulse(fx,p,sr,131072,{FX::quiz,centre,tenths});
        for (size_t i = 1; r.hz(i) <= 20000; ++i) {
            const auto f = r.hz(i);
            if (f >= 20) worst = std::max(worst,std::abs(db(std::abs(r.bins[i]))-FX::hidden(centre,tenths/10.f,float(f))));
        }
    }
    test(worst<.25 && p==saved,"Quiz hides all seven bands and leaves settings untouched, worst "+std::to_string(worst)+" dB");
    FX uninterrupted;
    fx.prepare(sr);
    uninterrupted.prepare(sr);
    fx.update(p);
    uninterrupted.update(p);
    bool different = false, restored = true;
    double jump = 0, previous = 0;
    for (int i = 0; i < sr; ++i) {
        if (i == sr/4) fx.event({FX::quiz,1000,90});
        if (i == sr/2) fx.event({FX::quiz,0,0});
        const Frame v {.2f*tone(i),.2f*tone(i+12)};
        const auto ref = uninterrupted.process(v), y = fx.process(v);
        const double radius = std::hypot(y.l,y.r);
        if (i > sr/5) jump = std::max(jump,std::abs(radius-previous));
        previous = radius;
        if (i == sr/3) different = std::abs(y.l-ref.l)+std::abs(y.r-ref.r)>.2;
        if (i > sr/2+480) restored &= same(ref,y);
    }
    test(different && restored && jump<.003,"Quiz enters and leaves smoothly and restores uninterrupted EQ bit for bit");
}

Samples pink(FX& fx) {
    auto p = flat();
    p[FX::source] = FX::pinkNoise;
    const auto sample = render(fx,Samples(3*sr),p);
    const auto repeat = render(fx,Samples(3*sr,Frame{8,-3}),p);
    const double level = db(rms(sample));
    test(std::abs(level+20)<1 && difference(sample,repeat)==0 &&
         std::all_of(sample.begin(),sample.end(),[](auto v){return v.l==v.r;}),
         "Pink replaces input, dual mono, deterministic, "+std::to_string(level)+" dBFS RMS");

    p = full();
    p[FX::source] = FX::pinkNoise;
    p[FX::match] = 1;
    p[FX::listen] = FX::hearDry;
    fx.prepare(sr);
    fx.update(p);
    using V = FX::View;
    std::array<double,V::points> original {}, coloured {};
    std::array<double,10> octaves {};
    Transform spectrum(65536);
    int frames = 0;
    for (int pass = 0; pass < 48; ++pass) {
        for (size_t i = 0; i < spectrum.size(); ++i) {
            const auto v = fx.process({});
            spectrum[i] = v.l*(.5-.5*std::cos(cycle*i/spectrum.size()));
            if (pass >= 3 && i % 1200 == 0) {
                for (size_t j = 0; j < V::points; ++j) {
                    original[j] += std::pow(10.,fx.view.in[j].load()/10.);
                    coloured[j] += std::pow(10.,fx.view.out[j].load()/10.);
                }
                ++frames;
            }
        }
        fft(spectrum);
        for (size_t i = 1; i < spectrum.size()/2; ++i) {
            const double f = double(i)*sr/spectrum.size();
            if (f >= 20 && f < 20480) octaves[size_t(std::log2(f/20))] += std::norm(spectrum[i]);
        }
    }
    double slope = 0;
    for (size_t i = 1; i < octaves.size(); ++i)
        slope = std::max(slope,std::abs(.5*db(octaves[i]/octaves[i-1])));
    test(slope<1,"Pink power density falls 3 dB/octave from 20 Hz through 20 kHz, worst deviation "+std::to_string(slope));
    double mean = 0, error = 0, worst = 0;
    for (size_t i = 0; i < V::points; ++i) {
        mean += .5*db(original[i]/frames)/V::points;
        const double change = .5*db(coloured[i]/original[i]);
        error += std::abs(change-FX::response(p,V::frequency(i)))/V::points;
    }
    for (size_t i = 0; i < V::points; ++i)
        worst = std::max(worst,std::abs(.5*db(original[i]/frames)-mean));
    test(worst<1.5 && error<1.5,"Pink spectrum, worst deviation from level "+std::to_string(worst)
         +" dB, mean error in out minus in vs EQ "+std::to_string(error)+" dB");
    return sample;
}

void matching(FX& fx, const Samples& input, const std::string& name) {
    Samples reference;
    for (int i = 0; i < 4; ++i) reference.insert(reference.end(),input.begin(),input.end());
    const double original = integrated(reference);
    for (int testCase = 0; testCase < 4; ++testCase) {
        auto p = flat();
        if (testCase == 0 || testCase == 3) p[FX::highShelfGain] = 9;
        if (testCase == 1 || testCase == 3) p[FX::lowShelfGain] = 6;
        if (testCase == 2 || testCase == 3) p[FX::midGain] = -12;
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
        constexpr std::array cases {"high shelf","low shelf","mid cut","combined"};
        test(start && fastest<3.1 && high-low<.5 && std::abs(error)<.5 && std::abs(meters)<.5 && prev==fx.view.matched,
             name+" "+cases[testCase]+" Match, hold, slew, ripple "+std::to_string(high-low)+" dB, error "+
             std::to_string(error)+" LU, short-term metered difference "+std::to_string(meters));
    }
}

void precision(FX& fx) {
    for (int rate : {48000,192000}) {
        const auto p = single(FX::bellLow,30,12,10);
        fx.prepare(float(rate));
        fx.update(p);
        std::vector<double> y(rate);
        double re = 0, im = 0;
        for (int i = -5*rate; i < rate; ++i) {
            const double t = cycle*50*i/rate;
            const auto v = fx.process(both(dbGain(-6)*float(std::cos(t))));
            if (i < 0) continue;
            y[i] = v.l;
            re += y[i]*std::cos(t);
            im += y[i]*std::sin(t);
        }
        double signal = 0, noise = 0;
        for (int i = 0; i < rate; ++i) {
            const double t = cycle*50*i/rate;
            const double fitted = 2*(re*std::cos(t)+im*std::sin(t))/rate;
            noise += square(y[i]-fitted);
            signal += square(fitted);
        }
        const double thdn = db(std::sqrt(noise/signal));
        const double measured = db(std::sqrt(2*signal/rate))+6;
        test(thdn < -120 && std::abs(measured-FX::response(p,50))<.001,
             std::to_string(rate)+" Hz, 30 Hz Q 10 +12 dB, THD+N "+std::to_string(thdn)+" dB relative");
        fx.process({8,-8});
        bool silent = true;
        for (int i = 0; i < 17*rate; ++i) {
            const auto v = fx.process({});
            if (i > 16*rate) silent &= v.peak() == 0;
            silent &= std::fpclassify(v.l) != FP_SUBNORMAL && std::fpclassify(v.r) != FP_SUBNORMAL;
        }
        test(silent,"Loud impulse decays to exact zero without subnormals at "+std::to_string(rate)+" Hz");
    }
}

void modulation(FX& fx, const Samples& noise) {
    // Delay the automation by one sample in a second engine, with exactly
    // the same programme. Subtraction rejects the natural edge of a noise
    // sample and keeps steps caused by the controls, including phase jumps.
    FX later;
    constexpr int sweep = sr/20;
    for (bool pinkSource : {false,true}) {
        for (size_t j = 0; j <= FX::bands; ++j) {
            auto p = j == FX::bands ? full() : flat();
            fx.prepare(sr);
            later.prepare(sr);
            fx.update(p);
            later.update(p);
            double maximum = 0, jump = 0, radiusStep = 0, last = 0;
            const double frequency = j == 0 ? 125 : j == 6 ? 3600 : 500;
            const int quarter = int(sr/(4*frequency));
            for (int i = 0; i < 10*sweep; ++i) {
                if (i >= sweep && i%16 == 0) {
                    const int leg = i/sweep-1;
                    float t = float(i%sweep)/sweep;
                    if (leg%2) t = 1-t;
                    if (j < FX::bands) {
                        auto move = [&](size_t index, float u) {
                            const auto& spec = FX::controls[index];
                            p[index] = lerp(spec.low,spec.high,u);
                        };
                        const size_t k = freq[j];
                        move(k,t);
                        if (j != 0 && j != 6) move(k+1,leg<2 ? 1 : leg<4 ? 0 : t);
                        if (j >= 2 && j <= 4) move(k+2,leg<2 ? 1-t : t);
                    } else {
                        p[FX::type] = float(leg%3);
                        p[FX::slope] = float(leg%2);
                        p[FX::lowOn] = p[FX::highShelfOn] = float(leg%2);
                        p[FX::listen] = float(leg%3);
                        p[FX::solo] = leg%2 ? 0 : float(leg/2+1);
                        p[FX::source] = float((leg/2)%2);
                    }
                }
                fx.update(p);
                const Frame v = pinkSource ? noise[i] :
                    Frame{.15f*tone(i,frequency),.15f*tone(i+quarter,frequency)};
                const auto y = fx.process(v), z = later.process(v);
                later.update(p);
                jump = std::max(jump,double(std::max(std::abs(y.l-z.l),std::abs(y.r-z.r))));
                maximum = std::max(maximum,double(y.peak()));
                const double radius = std::hypot(y.l,y.r);
                if (i && j < FX::bands && !pinkSource && frequency != 3600)
                    radiusStep = std::max(radiusStep,std::abs(radius-last));
                last = radius;
            }
            const auto description = j == FX::bands ? "switches" : FX::controls[freq[j]].name;
            test(maximum<3.6 && jump<.08 && radiusStep<.045,std::string(description)+
                 (pinkSource ? " pink" : " sine")+" 50 ms sweeps, peak "+std::to_string(maximum)
                 +", control edge "+std::to_string(jump)+", radius step "+std::to_string(radiusStep));
        }
    }
    auto p = single(FX::bellHigh,4000,18,12,FX::console);
    fx.prepare(sr);
    fx.update(p);
    double maximum = 0;
    for (int i = 0; i < sr; ++i) {
        p[FX::highFreq] = 8500+7500*tone(i);
        fx.update(p);
        maximum = std::max(maximum,double(fx.process(noise[i]).peak()));
    }
    test(maximum<2,"1 kHz full-range wobble of a +18 dB Console bell stays bounded");
}

void shoulders(FX& fx) {
    for (auto type : types) {
        double largest = 0;
        for (auto job : {FX::shelfHigh,FX::bellHigh,FX::cutHigh}) {
            for (int rate : {22050,44100,48000}) {
                auto p = single(job,1500,18,1,type);
                fx.prepare(float(rate));
                fx.update(p);
                Complex previous;
                const double radians = cycle*.375;
                for (int i = 0; i < rate/4; ++i) {
                    const float t = std::min(1.f,float(i)/(rate*.15f));
                    p[freq[job]] = lerp(1500,job==FX::cutHigh ? 19999 : 16000,t);
                    fx.update(p);
                    const auto x = std::polar(.1,radians*i);
                    const auto y = fx.process({float(x.real()),float(x.imag())});
                    const auto ratio = Complex{y.l,y.r}/x;
                    if (i > rate/100) largest = std::max(largest,std::abs(ratio-previous)/std::max(1.,std::abs(previous)));
                    previous = ratio;
                }
            }
        }
        test(largest < .03,std::string(names[type])+" moving top octave, largest relative step "+std::to_string(largest));
    }
}

void stress(FX& fx) {
    Random rng;
    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (int rate : {8000,22050,44100,48000,96000,192000}) {
        bool ok = true;
        fx.prepare(float(rate));
        for (int i = 0; i < rate; ++i) {
            if (i%173 == 0) {
                Settings p;
                for (auto& f : p) f = rng.bipolar()*1.e30f;
                p[(i/173)%FX::count] = i%2 ? nan : inf;
                p[FX::type] = float(i%3);
                if (i%3 == 0) p[FX::listen] = p[FX::solo] = p[FX::source] = 0;
                fx.update(p);
                if (i%5==0) fx.event({FX::quiz,90000000,i%10 ? -20000 : 0});
                fx.event({0x90,72,127});
                fx.publish();
            }
            const auto y = fx.process({i%5 ? rng.bipolar()*1.e20f : nan,i%7 ? rng.bipolar() : inf});
            ok &= std::isfinite(y.l) && std::isfinite(y.r) && std::isfinite(fx.view.matched)
               && std::isfinite(fx.view.loudnessIn) && std::isfinite(fx.view.loudnessOut);
        }
        fx.event({FX::quiz,0,0});
        fx.update(flat());
        for (int i = 0; i < rate/4; ++i) {
            const Frame input {.5f,-.2f};
            const auto y = fx.process(input);
            if (i > rate/5) ok &= same(y,input);
        }
        fx.reset();
        fx.update(full());
        for (int i = 0; i < rate/10; ++i) ok &= fx.process({}).peak()==0 && fx.view.matched==0;
        test(ok,"Hostile input, recovery and exact reset at "+std::to_string(rate)+" Hz");
    }
}

void presets(FX& fx, const Samples& x) {
    for (size_t j = 0; j < FX::presets.size(); ++j) {
        const auto& preset = FX::presets[j];
        const auto& p = preset.values;
        bool ok = true;
        for (size_t i = 0; i < FX::count; ++i) ok &= FX::controls[i].clamp(p[i],0)==p[i];
        const auto y = render(fx,x,p);
        ok &= std::isfinite(peak(y)) && rms(y)>.001 && ((difference(x,y)==0)==(j==11));
        auto law = [&](float f){ return FX::response(p,f); };
        switch (j) {
            case 0: ok &= law(1000)>5.9; break;
            case 1: ok &= law(40)<-12 && law(260)<-2 && law(15000)>1; break;
            case 2: ok &= law(220)<-3 && law(50)<-7; break;
            case 3: ok &= law(400)>9.9 && law(250)<1; break;
            case 4: ok &= law(2500)<-2.9 && law(300)>-.5; break;
            case 5: ok &= law(16000)>3 && law(3000)<.1; break;
            case 6: ok &= law(16000)>8; break;
            case 7: ok &= law(50)>1 && law(250)<-3 && law(3500)>1; break;
            case 8: ok &= law(120)<-35 && law(1000)>-.1 && law(10000)<-35; break;
            case 9: ok &= p[FX::type]==float(FX::console) && law(3000)>3; break;
            case 10: ok &= p[FX::type]==float(FX::passive) && law(40)>3 && law(16000)>2; break;
            case 11: ok &= law(20)==0 && law(20000)==0; break;
        }
        test(ok,std::string(preset.name)+" controls in range and intended response");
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

struct Take {
    std::string label;
    Settings p;
    bool delta = true, match = true, sweep = false;
};

Samples listen(FX& fx, const Samples& input, const Take& take, bool delta) {
    auto p = take.p;
    p[FX::match] = take.match;
    p[FX::listen] = delta ? FX::hearDelta : FX::hearOutput;
    fx.prepare(sr);
    fx.update(p);
    Samples printed(input.size());
    // Give Match one soundcheck. Sweep on the soundcheck too, so no
    // extra adjustment or separate normalisation is needed on playback.
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < input.size(); ++i) {
            if (take.sweep && i%64==0) {
                p[FX::lowFreq] = 150*std::pow(800.f/150.f,float(i)/float(input.size()-64));
                fx.update(p);
            }
            printed[i] = fx.process(input[i]);
        }
        if (!pass) {
            if (take.sweep) { p[FX::lowFreq] = 150; fx.update(p); }
            for (int i = 0; i < sr; ++i) fx.process({});
        }
    }
    return printed;
}

void group(FX& fx, std::ostream& guide, const std::string& title, const std::string& cue,
           const Samples& input, std::initializer_list<Take> takes) {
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
        const auto first = files.size()+1;
        guide << first;
        if (take.delta) guide << " and " << first+1;
        guide << "   " << names[int(take.p[FX::type])];
        for (size_t j = 0; j < FX::bands; ++j) {
            const auto s = FX::shape(take.p,static_cast<FX::Band>(j));
            if (!s.active) continue;
            guide << "   " << FX::controls[freq[j]].name << ' ';
            if (take.sweep) guide << "sweeps from 150 to 800";
            else guide << s.hz;
            guide << " Hz";
            if (j==0 || j==6) guide << ", " << s.q << " dB per octave";
            else {
                guide << ", " << (s.gainDb>0 ? "+" : "") << s.gainDb << " dB";
                if (j>=2 && j<=4) guide << ", Q " << take.p[freq[j]+2];
            }
        }
        guide << (take.match ? "   Match on\n" : "   Match off\n");
        files.emplace_back(take.label+" Output",listen(fx,input,take,false));
        const auto change = integrated(files.back().second)-reference;
        if (take.match) error = std::max(error,std::abs(change));
        else ok &= change>1;
        std::cout << title << " " << take.label << " " << change << " LU vs Dry\n";
        if (take.delta) files.emplace_back(take.label+" Delta",listen(fx,input,take,true));
    }
    float maximum = 0;
    for (const auto& file : files) maximum = std::max(maximum,peak(file.second));
    const auto gain = std::min(.88f/maximum,dbGain(float(-24-reference)));
    for (size_t i = 0; i < files.size(); ++i) {
        const auto& [label,audio] = files[i];
        const auto name = title+" - "+std::to_string(i+1)+" "+label+".wav";
        ok &= peak(audio)>.00001 && peak(audio)*gain<1 && audio.size()==8*sr &&
              (destination.empty() || writeWave(destination/name,audio,gain));
    }
    test(ok && error<.5,title+" — "+std::to_string(files.size())+" renders, peak "+std::to_string(gain*maximum)+
         ", max Match error "+std::to_string(error)+" LU");
}

void demos(FX& fx, const fs::path& folder) {
    const auto sung = voice(true), strings = guitar(true);
    std::ostringstream guide;
    guide << "BANDGLASS     Listen in this order\n\n"
             "Play each group in order and leave your volume alone. File 1 is Dry, the original.\n"
             "Output is what you hear through the equaliser. Delta is the difference before\n"
             "any volume adjustment, including the way the filter shifts the timing of the sound.\n"
             "Match uses a soundcheck to bring Output back towards the loudness of Dry.\n"
             "All files in a group share one recording level. Start from Flat with Output at 0 dB.\n\n"
             "Hz measures frequency, from bass to treble. dB measures level, with + for a boost\n"
             "and − for a cut. Low, Mid and High are bells centred on the frequency shown.\n"
             "Q sets their width. Larger numbers make a narrower change. A shelf raises or lowers\n"
             "everything towards one end. A low cut removes bass below its setting. An octave\n"
             "is a doubling or halving of frequency. The figures below are the knob settings.\n";

    group(fx,guide,"1 Voice",
          "Listen for the rumble below the words, then for how much of the voice goes with it at 300 Hz.",
          sung,{{"90 Hz low cut",single(FX::cutLow,90,0,12)},
                {"300 Hz low cut",single(FX::cutLow,300,0,12),false}});
    group(fx,guide,"2 Guitar - Find the box",
          "Follow the moving whistle until the wooden body rings out, then hear that same note turned down.",
          strings,{{"Sweep",single(FX::bellLow,150,10,8),false,true,true},
                   {"294 Hz cut",single(FX::bellLow,294,-5,8)}});
    group(fx,guide,"3 Guitar - Mud",
          "Listen for the lower strings separating as a wider cut takes some thickness out of the chord.",
          strings,{{"Wide cut",single(FX::bellLow,250,-3.5f,.85f)}});
    group(fx,guide,"4 Voice - Presence and air",
          "Listen for the vowels coming closer with the first lift and the breath and S sounds with the second.",
          sung,{{"Presence",single(FX::bellHigh,3400,4,1)},{"Air",single(FX::shelfHigh,11000,4,1)}});
    group(fx,guide,"5 Wide and narrow",
          "On Skein’s Felt and Cedar, compare how many notes come through in each Delta.",
          source(folder,"skein","02 - Felt & Cedar.wav"),
          {{"Wide",single(FX::bellMid,1000,6,.5f)},{"Narrow",single(FX::bellMid,1000,6,6)}});
    auto family = [](FX::Type type) {
        auto p = single(FX::bellMid,750,6,2,type);
        p[FX::lowShelf] = 120;
        p[FX::lowShelfGain] = 4;
        return p;
    };
    group(fx,guide,"6 Three types",
          "On the same guitar, hear how much of the chord each type catches with the knobs left in place.",
          strings,{{"Clean",family(FX::clean)},{"Console",family(FX::console)},{"Passive",family(FX::passive)}});
    const auto bright = single(FX::shelfHigh,4500,9,1);
    group(fx,guide,"7 Match",
          "Decide whether you still prefer the brighter voice when the extra loudness goes away.",
          sung,{{"Match off",bright,false,false},{"Match on",bright,false}});
    auto drumsEQ = single(FX::bellMid,460,-4,1.7f);
    drumsEQ[FX::lowShelf] = 95;
    drumsEQ[FX::lowShelfGain] = 4;
    group(fx,guide,"8 Drums - Weight and snap",
          "On Footboard’s Folk Stomp, listen for a heavier footfall and the short knock above it.",
          source(folder,"footboard","01-4-4-folk-stomp.wav"),{{"Weight and snap",drumsEQ}});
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
            std::cerr << "usage: bandglass_render [--out demo-folder] [--sources wav-folder]\n";
            return 2;
        }
        (flag == "--out" ? destination : sources) = argv[++i];
    }
    FX fx;
    std::cout << std::unitbuf;
    const auto kit = drums();
    shoulders(fx);
    speed(fx,kit);
    weighting(fx);
    spectra(fx);
    curves(fx);
    paths(fx,kit);
    families(fx);
    soloQuiz(fx);
    precision(fx);
    matching(fx,kit,"Drums");
    matching(fx,guitar(),"Guitar");
    matching(fx,voice(),"Voice");
    const auto noise = pink(fx);
    matching(fx,noise,"Pink");
    modulation(fx,noise);
    stress(fx);
    presets(fx,kit);
    if (!destination.empty() || !sources.empty()) {
        if (!destination.empty()) fs::create_directories(destination);
        demos(fx,sources);
    }
    return result();
}
