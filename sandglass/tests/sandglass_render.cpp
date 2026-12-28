#include "Sandglass.h"
#include "Voice.h"
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

using namespace check;
using FX = sandglass::Sandglass;
using Settings = FX::Settings;
using V = FX::View;

namespace {
constexpr auto start = FX::presets.front().values;
constexpr std::array speeds {"Fast", "Medium", "Slow"};
constexpr std::array modes {"Split", "Wide"};
constexpr std::array listens {"Output", "Dry", "Delta", "Detector"};
float tone(int i, double f, int rate = sr) { return float(std::cos(2*std::numbers::pi*f*i/rate)); }
double db(double gain) { return 20*std::log10(std::max(gain, 1.e-12)); }
float cut(FX& fx) { return -fx.view.reductionNow.load(); }
std::string number(double v) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(3) << v;
    return s.str();
}

Samples render(FX& fx, const Samples& x, Settings p, int block = 137) {
    fx.prepare(sr);
    Samples y(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        if (i%block == 0) fx.update(p);
        y[i] = fx.process(x[i]);
        if (i%block == size_t(block-1)) fx.publish();
    }
    fx.publish();
    return y;
}
double change(const Samples& in, const Samples& out, double from, double to) {
    return db(rms(region(out,from,to))/rms(region(in,from,to)));
}
bool exact(Frame a, Frame b) { return std::bit_cast<uint64_t>(a) == std::bit_cast<uint64_t>(b); }

void singing(FX& fx, const Samples& voice) {
    using namespace voice;
    Samples soft = voice;
    for (auto& v : soft) v = both(v.l*dbGain(-12));
    auto p = start;
    for (int mode : {FX::split, FX::wide}) {
        p[FX::mode] = float(mode);
        const auto y = render(fx,voice,p);
        std::cout << modes[mode] << " " << fx.view.caught << " events, deepest " << fx.view.deepest
                  << ", mean " << fx.view.typical << " dB, Find " << fx.view.foundHz << " Hz\n";
        const auto quieter = render(fx,soft,p);
        std::array<double,5> sum {};
        std::array<int,5> n {};
        double vowel = 0, error = 0;
        for (auto s : score) {
            const double a = s.start, b = a+s.length();
            const auto heard = change(voice,y,a,b);
            sum[s.sound] += heard;
            ++n[s.sound];
            error = std::max(error, std::abs(heard-change(soft,quieter,a,b)));
            if (s.sound != breath)
                vowel = std::max(vowel,std::abs(change(voice,y,b+.045,a+s.duration-.02)));
        }
        for (size_t i = 0; i < sum.size(); ++i) sum[i] /= n[i];
        test(sum[ess] < -3 && sum[ess] > -5.05 && sum[tee] < -1.6 && sum[sh] < -.25 && sum[ch] < -.5,
             std::string(modes[mode])+" S "+number(sum[ess])+" dB, Sh "+number(sum[sh])+" dB, Ch "+number(sum[ch])+" dB, T "+number(sum[tee])+" dB");
        test(vowel < .13 && std::abs(sum[breath]) < .08,
             "Largest settled vowel change "+number(vowel)+" dB, breath "+number(sum[breath])+" dB");
        test(error < .005, "Same threshold 12 dB down, largest event difference "+number(error)+" dB");
        test(fx.view.caught == 13, "Counts the consonants once across the whole phrase");
    }
    p = FX::presets[2].values;
    const auto lower = render(fx,voice,p);
    const auto shChange = change(voice,lower,.95,1.10);
    test(shChange < -3.4, "Retuned for Sh, change "+number(shChange)+" dB");
}

void timing(FX& fx) {
    Random rng;
    auto noise = voice::air(6600, sr/8, rng);
    std::array<double,3> last {};
    for (int mode : {FX::split,FX::wide}) {
        for (int speed : {FX::fast, FX::medium, FX::slow}) {
            auto p = start;
            p[FX::speed] = float(speed);
            p[FX::mode] = float(mode);
            p[FX::range] = 6;
            fx.prepare(sr);
            fx.update(p);
            for (int i = 0; i < sr/4; ++i) fx.process(both(.18f*tone(i,195)));
            Samples out;
            float most = 0;
            for (auto x : noise) {
                out.push_back(fx.process(x));
                most = std::max(most,cut(fx));
            }
            std::string facts;
            bool ordered = true;
            size_t k = 0;
            for (int ms : {1,2,5}) {
                const auto down = change(noise,out,0,.001*ms);
                facts += "  "+std::to_string(ms)+" ms "+number(down)+" dB";
                ordered &= down < 0 && (speed == FX::fast || down > last[k]+.02);
                last[k++] = down;
            }
            test(ordered && most <= 6 && most > 5.95, std::string(modes[mode])+" "+speeds[speed]+" front, cumulative RMS"+facts);
            float previous = cut(fx), ripple = 0, tail = 0;
            for (int i = 0; i < sr/2; ++i) {
                const auto y = fx.process(both(.17f*tone(i,164)+.08f*tone(i,492)));
                if (i > sr/250) ripple = std::max(ripple,cut(fx)-previous);
                if (i == int(.004*FX::times[speed].releaseMs*sr)) tail = cut(fx);
                previous = cut(fx);
                ordered &= y.l == y.r;
            }
            test(ordered && ripple < .00001 && tail < .16 && previous == 0,
                 std::string(speeds[speed])+" lets go without a second tug, "+number(tail)+" dB left at four release times");
        }
    }
    for (int rate : {22050,32000,44100,48000,88200,96000,192000}) {
        auto p = start;
        fx.prepare(float(rate));
        fx.update(p);
        int hit = 0;
        for (int i = 0; i < rate/4; ++i) {
            fx.process(both(.09f*tone(i,6600,rate)));
            if (!hit && cut(fx)>=3.15f) hit = i+1;
        }
        test(hit > 0 && hit*1000.0/rate < 1.15 && std::abs(cut(fx)-5)<.001,
             std::to_string(rate)+" Hz, 63% in "+number(hit*1000./rate)+" ms");
    }
}

void thresholdLaw(FX& fx) {
    // At band centre the relative level is 0 dB. Exercise the first
    // decibel, the straight section and the hard cap independently.
    for (float amplitude : {.45f,.045f,.00045f}) {
        bool ok = true;
        for (auto [threshold,expected] : std::array<std::pair<float,float>,6> {{
                 {0,0},{-.5f,.125f},{-1,.5f},{-3,2.5f},{-6,5},{-24,5}}}) {
            auto p = start;
            p[FX::threshold] = threshold;
            fx.prepare(sr);
            fx.update(p);
            for (int n=0; n<sr/10; ++n) {
                fx.process(both(amplitude*tone(n,6600)));
                ok &= cut(fx)<=5 && cut(fx)>=0;
            }
            ok &= std::abs(cut(fx)-expected)<.005;
        }
        test(ok,"Relative law, soft start and hard cap at "+number(db(amplitude))+" dBFS");
    }
    // A gain ride on the whole phrase should not change decisions in
    // the middle of a consonant.
    auto p = start;
    fx.prepare(sr);
    fx.update(p);
    for (int i=0; i<sr; ++i) {
        const float amount = dbGain(-27.f+23.f*tone(i,3));
        fx.process(both(amount*tone(i,6600)));
    }
    test(fx.view.caught==1 && std::abs(cut(fx)-5)<.001, "One continuous S through a 46 dB level ride");
}

void counters(FX& fx) {
    auto p = start;
    fx.prepare(sr);
    for (int i = 1; i <= 5; ++i) {
        p[FX::range] = float(i+1);
        fx.update(p);
        for (int j = 0; j < sr/3; ++j) fx.process(both(.12f*tone(j,210)));
        for (int j = 0; j < sr/8; ++j) fx.process(both(.11f*tone(j,6600)));
        if (i < 5) for (int j = 0; j < sr/8; ++j) fx.process({});
    }
    test(fx.view.caught == 5 && std::abs(fx.view.deepest+6)<.005 && std::abs(fx.view.typical+4)<.005,
         "Five separate events, deepest 6 dB, mean of their peaks 4 dB");
    fx.event({FX::clear});
    test(fx.view.caught == 0 && fx.view.deepest == 0 && fx.view.typical == 0 && fx.view.confidence == 0 && cut(fx)>5.9,
         "Reset clears counts and Find without changing the sound");
}

void find(FX& fx) {
    for (float f : {3600.f, 7100.f, 9500.f}) {
        Random rng;
        const auto hiss = voice::air(f,sr/3,rng);
        auto p = start;
        p[FX::frequency] = f < 5000 ? 11000 : 2000;
        p[FX::range] = 0;
        render(fx,hiss,p);
        const auto hz = fx.view.foundHz.load(), conf = fx.view.confidence.load(), spread = fx.view.spread.load();
        test(std::abs(std::log2(hz/f)) < 1./3 && conf > .5 && spread > .01 && spread < .5 && fx.view.caught == 0,
             "Find "+number(f)+" Hz at "+number(hz)+" Hz, spread "+number(spread)+" octaves, confidence "+number(conf));
    }
    for (int i = 0; i < 7*sr; ++i) fx.process({});
    test(fx.view.confidence == 0, "Find ages out with no new evidence");
    fx.reset();
    fx.update(start);
    for (int i = 0; i < 2*sr; ++i)
        fx.process(both(.2f*tone(i,220)+.15f*tone(i,650)+.03f*tone(i,2110)));
    test(fx.view.confidence < .05 && fx.view.caught == 0, "A sustained vowel offers no Find suggestion");
}


void paths(FX& fx, Samples x) {
    // Include proper stereo, anti-phase transients and signed zeros in the null.
    for (size_t i = 0; i < x.size(); ++i) x[i].r *= i%2 ? -.6f : -.4f;
    for (int mode : {FX::split,FX::wide}) {
        auto p = start;
        p[FX::mode] = float(mode);
        const auto out = render(fx,x,p,37);
        const auto repeat = render(fx,x,p,1024);
        const std::string tag = modes[mode];
        test(std::equal(out.begin(),out.end(),repeat.begin(),exact),tag+" bit-identical in 37 and 1024 sample blocks");
        p[FX::listen] = FX::dry;
        const auto dry = render(fx,x,p);
        p[FX::listen] = FX::delta;
        const auto delta = render(fx,x,p);
        bool null = true;
        for (size_t i = 0; i < x.size(); ++i)
            null &= exact(dry[i],x[i]) && exact(delta[i],{dry[i].l-out[i].l,dry[i].r-out[i].r});
        test(null && peak(delta) > .02,tag+" Dry bit-exact and Delta exactly Dry minus Output");
        p[FX::threshold] = 0;
        test(peak(render(fx,x,p)) == 0,tag+" Delta goes completely silent at 0 dB threshold");
        p[FX::listen] = FX::output;
        const auto idle = render(fx,x,p);
        test(std::equal(x.begin(),x.end(),idle.begin(),exact),tag+" idle is bit-exact");
        p[FX::threshold] = -24;
        p[FX::range] = 0;
        const auto zero = render(fx,x,p);
        test(std::equal(x.begin(),x.end(),zero.begin(),exact),tag+" Range zero is a wire");
        p[FX::range] = 7;
        fx.prepare(sr);
        fx.update(p);
        bool linked = true, limited = true;
        for (int i = 0; i < sr; ++i) {
            const float a = .5f*tone(i,7150);
            const auto y = fx.process({-.125f*a,a});
            linked &= std::abs(y.l+.125f*y.r)<1.e-7;
            limited &= cut(fx)<=7 && cut(fx)>=0;
        }
        test(linked && limited && cut(fx)>6.99,tag+" linked even with phase inverted, no more than Range");
        fx.reset();
        fx.update(p);
        for (auto v : x) {
            const auto y = fx.process(both(v.l));
            linked &= y.l == y.r;
        }
        test(linked,tag+" mono stays mono");
    }
    auto p = start;
    p[FX::mode] = FX::wide;
    fx.prepare(sr);
    fx.update(p);
    bool scalar = true;
    for (auto v : x) {
        const auto y = fx.process(v);
        const float k = dbGain(-cut(fx));
        scalar &= exact(y,{v.l*k,v.r*k});
    }
    test(scalar,"Wide is one pure gain on both channels, sample for sample");
    fx.reset();
    fx.update(start);
    test(fx.process({2,-2}).peak() > 1, "First sample passes, no look-ahead or output ceiling");
}

void curves(FX& fx) {
    // Hold the detector at full reduction with a left-channel pilot and
    // measure the right independently, including the skirts of the dip.
    for (int rate : {22050,44100,48000,96000,192000}) {
        double worst = 0, error = 0;
        for (float centre : {2300.f,6600.f,12000.f})
            for (float width : {.05f,.52f,1.f})
                for (int listen : {FX::detector,FX::output}) {
                    auto p = start;
                    p[FX::frequency] = centre;
                    p[FX::width] = width;
                    p[FX::listen] = float(listen);
                    p[FX::threshold] = -23;
                    p[FX::range] = 13;
                    const float pilot = FX::centre(centre,float(rate));
                    fx.prepare(float(rate));
                    fx.update(p);
                    for (float f : {250.f, 1700.f, 3200.f, 5500.f, pilot, 8100.f, 11000.f, 16700.f}) {
                        if (f >= .49f*rate) continue;
                        double dry = 0, wet = 0;
                        for (int i = 0; i < rate/20; ++i) {
                            const float a = .01f*tone(i,f,rate);
                            const auto y = fx.process({.6f*tone(i,pilot,rate),a});
                            if (i < rate/40) continue;
                            dry += a*a;
                            wet += y.r*y.r;
                        }
                        const auto c = FX::response(p,f,float(rate));
                        const double miss = std::abs(db(std::sqrt(wet/dry))-(listen == FX::detector ? c.detectorDb : c.reductionDb));
                        if (listen == FX::detector) worst = std::max(worst,miss);
                        else error = std::max(error,miss);
                    }
                }
        test(worst<.25 && error<.25,std::to_string(rate)+" Hz, worst Detector error "+number(worst)+" dB, Split "+number(error)+" dB");
    }
    auto p = start;
    p[FX::range] = 8;
    p[FX::threshold] = -16;
    Samples x(sr);
    for (int i = 0; i < sr; ++i) x[i] = both(.22f*(tone(i,6600)+tone(i,220)));
    auto y = render(fx,x,p);
    p[FX::listen] = FX::delta;
    const auto delta = render(fx,x,p);
    const auto tail = region(delta,.4,1);
    const auto leak = db(at(tail,220)/at(tail,6600));
    const auto bass = db(at(region(y,.4,1),220)/.22);
    test(leak < -28 && std::abs(bass) < .02 && std::abs(db(at(region(y,.4,1),6600)/.22)+8)<.01,
        "Split Delta, 220 Hz relative to 6.6 kHz "+number(leak)+" dB, change to body "+number(bass)+" dB");
    p[FX::listen] = FX::detector;
    const auto detector = render(fx,x,p);
    p[FX::mode] = FX::wide;
    p[FX::threshold] = 0;
    test(difference(detector,render(fx,x,p))==0 && std::abs(FX::response(p,220).reductionDb+8)<.001,
         "Detector independent of Mode and Threshold. Wide drops the entire line");
}

void telemetry(FX& fx) {
    for (int rate : {22050,44100,48000,96000,192000}) {
        fx.prepare(float(rate));
        const auto base = fx.view.trace.written();
        constexpr int bin = 100;
        const auto f = V::frequency(bin);
        auto p = start;
        p[FX::frequency] = f;
        fx.update(p);
        bool good = true;
        double energy = 0;
        int n = 0;
        for (int i = 0; i < rate; ++i) {
            const float v = .1f*tone(i,f,rate);
            fx.process({v,-v});
            energy += v*v;
            ++n;
            const auto written = fx.view.trace.written();
            if (written == base+uint64_t(i)*200/rate) continue;
            const auto c = fx.view.trace.read(written-1);
            const auto expected = db(std::sqrt(energy/n));
            good &= std::abs(expected-c[V::input])<.001;
            if (i > rate/5)
                good &= std::abs(c[V::band]-expected)<.01 && std::abs(c[V::after]-expected+5)<.01
                    && std::abs(c[V::removed]-expected-db(1-dbGain(-5)))<.01
                    && std::abs(c[V::reduction]+5)<.001 && std::abs(c[V::verdict])<.01 && std::abs(c[V::margin]-9)<.01;
            energy = 0;
            n = 0;
        }
        test(good && fx.view.trace.written()==base+200,"Seven trace lanes and exactly 200 columns per second at "+std::to_string(rate)+" Hz");
        const auto frames = fx.view.frames.load();
        const auto in = fx.view.in[bin].load(), out = fx.view.out[bin].load();
        test(frames>=42 && frames<=44 && std::abs(in+20)<.5 && std::abs(in-out-5)<.05 && fx.view.in[bin-4]<-38,
             std::to_string(rate)+" Hz anti-phase stereo, spectra "+number(in)+" / "+number(out)+" dB, "+std::to_string(frames)+" fps");
        fx.reset();
        fx.update(start);
        for (int i = 0; i < rate; ++i) fx.process({});
        for (size_t i = 0; i < V::points; ++i) good &= fx.view.in[i]==-120 && fx.view.out[i]==-120;
        test(good && cut(fx)==0, "Both spectra return to the floor on reset");
    }
}

void robustness(FX& fx) {
    // Subtract a second engine whose automation is one sample late. This
    // rejects the natural edge of the source and reveals a control step.
    FX later;
    for (size_t k = 0; k < FX::count; ++k) {
        auto p = start;
        fx.prepare(sr);
        later.prepare(sr);
        fx.update(p);
        later.update(p);
        const auto& spec = FX::controls[k];
        double worst = 0, radius = 0, prior = 0;
        for (int i = 0; i < sr; ++i) {
            if (i>=2400 && i%16==0) {
                const int leg = i/2400;
                const float t = float(i%2400)/2400;
                p[k] = spec.unit == Unit::choice ? float(leg%(1+int(spec.high))) :
                    lerp(spec.low,spec.high,leg%2 ? t : 1-t);
                fx.update(p);
            }
            const Frame x {.3f*tone(i,6000),.3f*tone(i+2,6000)};
            const auto y = fx.process(x), z = later.process(x);
            later.update(p);
            worst = std::max(worst,double(std::max(std::abs(y.l-z.l),std::abs(y.r-z.r))));
            const auto level = std::hypot(y.l,y.r);
            if (i >= 2400) radius = std::max(radius,std::abs(level-prior));
            prior = level;
        }
        test(worst < .009 && radius < .009,std::string(spec.name)+" 50 ms sweeps or steps, largest edge "+number(worst)+", radius jump "+number(radius));
    }
    Random rng;
    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (int rate : {8000,22050,32000,44100,48000,88200,96000,192000}) {
        bool ok = true;
        fx.prepare(float(rate));
        for (int i = 0; i < rate; ++i) {
            if (i%113 == 0) {
                Settings p;
                for (auto& f : p) f = rng.bipolar()*1.e30f;
                p[(i/113)%FX::count] = i%2 ? nan : inf;
                p[FX::listen] = float((i/113)%4);
                fx.update(p);
                fx.event({0x90,72,127});
            }
            const auto y = fx.process({i%5 ? rng.bipolar()*1.e20f : nan, i%7 ? rng.bipolar() : inf});
            ok &= std::isfinite(y.l) && std::isfinite(y.r) && y.peak()<32 && cut(fx)>=0 && cut(fx)<=18
               && std::isfinite(fx.view.foundHz) && std::isfinite(fx.view.confidence);
        }
        fx.update(start);
        for (int i = 0; i < rate; ++i) {
            const auto y = fx.process({});
            ok &= std::fpclassify(y.l)!=FP_SUBNORMAL && std::fpclassify(y.r)!=FP_SUBNORMAL;
            if (i > rate/2) ok &= y.peak()==0 && cut(fx)==0;
        }
        for (int i = 0; i < rate/8; ++i) fx.process(both(.18f*tone(i,FX::centre(6600,float(rate)),rate)));
        ok &= std::abs(cut(fx)-5)<.01;
        fx.reset();
        fx.update(start);
        ok &= fx.process({}).peak()==0 && fx.view.caught==0;
        test(ok,"Hostile input, zero decay and clean recovery at "+std::to_string(rate)+" Hz");
    }
}

Samples cymbals() {
    Samples x(8*sr);
    Random rng;
    for (int hit = 0; hit < 30; ++hit) {
        const int from = hit*sr/4 + (hit%2 ? 750 : 0);
        const bool open = hit%8 == 0 || hit%8 == 6;
        const auto wash = voice::air(8600, std::min(int(x.size())-from,sr), rng, 1.65f);
        const float strength = open ? 1.f : hit%2 ? .34f : .52f;
        for (size_t i = 0; i < wash.size(); ++i) {
            const float t = float(i)/sr;
            const float ring = .025f*(tone(int(i),431)+tone(int(i),1447)+tone(int(i),3311))
                              + .04f*std::exp(-140*t)*tone(int(i),1867);
            const float hat = strength*smooth(t*1800)*std::exp(-(open ? 4.6f : 24.f)*t)*(wash[i].l+ring);
            const float kick = hit%4 ? 0.f : .32f*std::sin(tau*57*t+10*(1-std::exp(-48*t)))*std::exp(-12*t);
            x[from+i].l += kick+.82f*hat;
            x[from+i].r += kick+hat;
        }
    }
    return x;
}

Samples guitar() {
    Samples x(8*sr);
    Random rng;
    constexpr std::array<float,8> roots {110,146.83f,130.81f,164.81f,146.83f,110,130.81f,110};
    for (int beat = 0; beat < 8; ++beat) {
        const float root = roots[beat];
        const auto air = voice::air(3450, sr/6, rng, 5);
        double slide = 0;
        for (int i = 0; i < sr; ++i) {
            const float t = float(i)/sr;
            const float chord = (.65f*pluck(t,root,4)+.44f*pluck(t-.021f,root*1.5f,4)
                            +.48f*pluck(t-.05f,root*2,4)+.5f*pluck(t-.32f,root*2.5f,8)
                            +.39f*pluck(t-.57f,root*3,9))*smooth((1-t)*8);
            float squeak = 0;
            const int j = i-int(.78*sr);
            if (beat<7 && j>=0 && j<int(air.size())) {
                const float u = float(j)/air.size();
                const float travel = beat%2 ? 1-u : u;
                slide += tau*(2800+1220*travel+60*rng.bipolar())/sr;
                squeak = (.087f*float(std::sin(slide))+.48f*air[j].l)*smooth(8*u)*smooth(2*(1-u))
                    * (.74f+.22f*std::sin(tau*6*u));
            }
            x[beat*sr+i] = {chord+squeak,.91f*chord+.98f*squeak};
        }
    }
    return x;
}

// Parallel feedback combs, then two all-pass diffusers per side. The same
// empty room is used for every pass. All delay storage is offline only.
Samples room(const Samples& x, bool returnsOnly) {
    Samples y(x.size());
    for (int side : {0,1}) {
        std::vector<float> wet(x.size());
        for (int delay : {1423,1559,1667,1789,1913,2029}) {
            const size_t n = delay+side*47;
            std::vector<float> line(n);
            for (size_t i = 0; i < x.size(); ++i) {
                const auto v = line[i%n];
                line[i%n] = (side ? x[i].r : x[i].l) + .84f*v;
                wet[i] += v*.17f;
            }
        }
        for (int delay : {379,163}) {
            const size_t n = delay+side*29;
            std::vector<float> line(n);
            for (size_t i = 0; i < x.size(); ++i) {
                const float v = wet[i], y0 = line[i%n]-.63f*v;
                line[i%n] = v+.63f*y0;
                wet[i] = y0;
            }
        }
        for (size_t i = 0; i < x.size(); ++i)
            (side ? y[i].r : y[i].l) = (returnsOnly ? 0.f : side ? x[i].r : x[i].l) + .72f*wet[i]*smooth(float(x.size()-i)/4800);
    }
    return y;
}

void presets(FX& fx, const Samples& voice, const Samples& metal, const Samples& strings) {
    for (size_t j = 0; j < FX::presets.size(); ++j) {
        const auto& preset = FX::presets[j];
        const auto p = preset.values;
        bool ok = true;
        for (size_t i = 0; i < p.size(); ++i) ok &= FX::controls[i].clamp(p[i],0) == p[i];
        const auto& x = j==6 ? metal : j==7 ? strings : voice;
        const auto y = render(fx,x,p);
        const double amount = change(x,y,.04,.16);
        const auto deepest = -fx.view.deepest.load();
        ok &= std::isfinite(peak(y)) && deepest > p[FX::range]-.15 && deepest <= p[FX::range];
        switch (j) {
            case 0: ok &= amount < -3; break;
            case 1: ok &= amount > -3 && amount < -1; break;
            case 2: ok &= change(x,y,.95,1.10)<-4 && amount > -2; break;
            case 3: ok &= change(x,y,.56,.594)<-2.6 && p[FX::speed]==float(FX::fast); break;
            case 4: ok &= amount < -3.4 && p[FX::mode]==float(FX::wide); break;
            case 5: ok &= p[FX::speed]==float(FX::slow) && amount < -3; break;
            case 6: ok &= change(x,y,1.55,1.68)<-1 && p[FX::speed]==float(FX::slow); break;
            case 7: ok &= change(x,y,.81,.9)<-3 && std::abs(change(x,y,.1,.3))<.1; break;
            case 8: ok &= amount < -8 && change(x,y,.05,.118)<-10; break;
        }
        test(ok,std::string(preset.name)+" controls in range and intended effect, deepest "+number(deepest)+" dB");
    }
}

bool writeWave(const std::string& name, const Samples& audio, float gain) {
    const auto path = destination/name;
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
    return file.good() && std::filesystem::file_size(path) == size+44;
}

struct Take {
    std::string name;
    Settings knobs;
    int listen;
    int reverb = 0; // 1 with the voice, 2 return only
};

void demos(FX& fx, const Samples& x, const Samples& metal, const Samples& strings) {
    if (destination.empty()) return;
    std::ofstream guide(destination/"Listen in this order.txt");
    guide << "Sandglass   /   Listen in this order\n\n"
          << "Play each group from top to bottom at one volume. Each group shares one gain.\n"
          << "The singer, cymbals, strings and room are synthetic. The voice models vowel shapes\n"
          << "and different kinds of hiss. Try your own words before judging the lisp.\n"
          << "Settings below give centre, width, threshold, range, speed, mode and what you hear.\n";
    size_t files = 0;
    const auto group = [&](const std::string& name, const char* cue, const Samples& input, std::initializer_list<Take> takes) {
        guide << "\n" << name << "\n" << cue << "\n";
        std::vector<Samples> tracks;
        std::vector<std::string> names;
        float maximum = 0;
        for (auto take : takes) {
            auto& p = take.knobs;
            p[FX::listen] = float(take.listen);
            auto audio = render(fx,input,p);
            if (take.reverb) audio = room(audio,take.reverb==2);
            maximum = std::max(maximum,peak(audio));
            const auto num = std::to_string(tracks.size()+1);
            names.push_back(name+" - "+num+" "+take.name+".wav");
            guide << "  " << num << "  " << take.name << "    " << p[FX::frequency] << " Hz, " << int(std::round(100*p[FX::width]))
                  << "%, " << p[FX::threshold] << " dB, " << p[FX::range] << " dB, " << speeds[int(p[FX::speed])] << ", "
                  << modes[int(p[FX::mode])] << ", " << listens[take.listen] << "\n";
            tracks.emplace_back(std::move(audio));
        }
        const float gain = std::min(.87f/maximum, .083f/float(rms(input)));
        bool good = true;
        for (size_t i = 0; i < tracks.size(); ++i) {
            const auto& wave = tracks[i];
            good &= wave.size()==8*sr && peak(wave)*gain<1 && rms(wave)>.0005 && writeWave(names[i],wave,gain);
            ++files;
        }
        test(good,name+", 8 seconds, 48 kHz stereo 24-bit, shared gain "+number(gain));
    };
    group("1 Voice","Follow the S as it softens, then check that Delta carries the hiss with very little tune.",x,
        {{"Dry",start,FX::dry},{"Output",start,FX::output},{"Delta",start,FX::delta}});
    auto low = start;
    low[FX::width] = .15f;
    low[FX::frequency] = 2200;
    auto right = low, high = low;
    right[FX::frequency] = 6800;
    high[FX::frequency] = 11800;
    group("2 Detector","Listen for the change from vowel to hiss to a thin top edge as the band moves up.",x,
        {{"Too low",low,FX::detector},{"On the S",right,FX::detector},{"Too high",high,FX::detector}});
    auto split = start;
    split[FX::range] = 8;
    split[FX::threshold] = -12;
    auto wide = split;
    wide[FX::mode] = FX::wide;
    group("3 Split and Wide","Follow the pitch under each consonant and listen for more of it in the second Delta.",x,
        {{"Dry",split,FX::dry},{"Split",split,FX::output},{"Wide",wide,FX::output},
         {"Split Delta",split,FX::delta},{"Wide Delta",wide,FX::delta}});
    const auto tooMuch = FX::presets[8].values;
    group("4 The lisp","Hear the front of the word almost disappear, then come back as the cut eases.",x,
        {{"Dry",start,FX::dry},{"Too much",tooMuch,FX::output},{"Back to five",start,FX::output}});
    const auto kit = FX::presets[6].values, fret = FX::presets[7].values;
    group("5 Cymbals","Follow the wash behind the stick and check that the kick stays put.",metal,
        {{"Dry",kit,FX::dry},{"Output",kit,FX::output},{"Delta",kit,FX::delta}});
    group("6 Wound strings","Listen between chords for the fingers changing position.",strings,
        {{"Dry",fret,FX::dry},{"Output",fret,FX::output},{"Delta",fret,FX::delta}});
    group("7 Before the room","Compare the splash after each S, first with the voice and then in the reverb alone.",x,
        {{"Voice into room",split,FX::dry,1},{"Tamed into room",split,FX::output,1},
         {"Room alone",split,FX::dry,2},{"Room alone after cut",split,FX::output,2}});
    guide.close();
    test(guide.good() && files==24 && files*(8*sr*6+44)<60000000,"Guide and 24 comparisons below 60 MB");
}

void speed(FX& fx, const Samples& x) {
    for (int mode : {FX::split,FX::wide}) {
        auto p = start;
        p[FX::mode] = float(mode);
        double sum = 0;
        fx.prepare(sr);
        const auto wall = std::chrono::steady_clock::now();
        const auto cpu = std::clock();
        for (int repeat = 0; repeat < 4; ++repeat)
            for (size_t i = 0; i < x.size(); ++i) {
                if (i%128 == 0) fx.update(p);
                sum += fx.process({x[i].l,x[i].r*.9f}).l;
                if (i%128 == 127) fx.publish();
            }
        const double seconds = 4.*x.size()/sr;
        const double spent = double(std::clock()-cpu)/CLOCKS_PER_SEC;
        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now()-wall;
        const double factor = seconds/spent;
        test(factor > 150 && std::isfinite(sum), std::string(modes[mode])+" stereo with Find and both spectra, 48 kHz, "
            +std::to_string(int(factor))+"x CPU, "+std::to_string(int(seconds/elapsed.count()))+"x wall");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (!options(argc,argv)) return 2;
    FX fx;
    const auto x = voice::sing();
    singing(fx,x);
    timing(fx);
    thresholdLaw(fx);
    counters(fx);
    find(fx);
    paths(fx,x);
    curves(fx);
    telemetry(fx);
    robustness(fx);
    const auto metal = cymbals(), strings = guitar();
    presets(fx,x,metal,strings);
    demos(fx,x,metal,strings);
    speed(fx,x);
    return result();
}
