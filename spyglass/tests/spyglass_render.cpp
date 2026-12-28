#include "Spyglass.h"
#include "Check.h"

#include <chrono>
#include <complex>
#include <ctime>
#include <iomanip>
#include <sstream>

using namespace check;
using FX = spyglass::Spyglass;
using Settings = FX::Settings;
using Clip = FX::Clip;
namespace fs = std::filesystem;

namespace {
constexpr double turn = 2*std::numbers::pi;
constexpr auto flat = FX::presets[0].values;
std::string number(double v, int places = 3) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(places) << v;
    return s.str();
}
double db(double x) { return 20*std::log10(std::max(x,1.e-12)); }
double square(double x) { return x*x; }
float tone(int i, double f = 997, int rate = sr) { return float(std::cos(turn*f*i/rate)); }
bool same(Frame a, Frame b) { return std::bit_cast<uint64_t>(a) == std::bit_cast<uint64_t>(b); }

Clip wave(int n, int rate = sr, double f = 997, float amplitude = .1f) {
    Clip c;
    c.rate = float(rate);
    c.left.resize(n);
    for (int i = 0; i < n; ++i) c.left[i] = amplitude*tone(i,f,rate);
    c.right = c.left;
    return c;
}
Frame read(const Clip& c, size_t i) { return {c.left[i],c.right[i]}; }
std::shared_ptr<const Clip> make(const Samples& x, float scale = 1) {
    std::vector<float> l, r;
    for (auto v : x) { l.push_back(v.l*scale); r.push_back(v.r*scale); }
    return FX::make(l,r,sr,sr);
}
Settings listen(size_t preset = 0, bool match = false) {
    auto p = FX::presets[preset].values;
    p[FX::listen] = FX::reference;
    p[FX::match] = match;
    return p;
}

void wire() {
    FX fx;
    auto c = wave(sr);
    fx.offer(0,&c);
    fx.prepare(sr);
    auto p = flat;
    const auto tiny = std::numeric_limits<float>::denorm_min();
    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const Frame probes[] {{-0.f,0.f},{tiny,-tiny},{-2.7f,30.f},{inf,nan},{.1234567f,-.2f}};
    for (int mode : {0,1,2}) {
        p[FX::window] = mode != 0;
        if (mode == 2) { p = listen(3,true); p[FX::image] = FX::side; }
        fx.update(p,{120,true,mode == 2});
        bool exact = !fx.view.altered && fx.view.guarded == (mode == 2);
        for (int i = 0; i < sr/4; ++i) {
            const auto v = probes[i%std::size(probes)];
            exact &= same(v,fx.process(v)) && !fx.view.altered;
        }
        test(exact && (mode == 2 || fx.view.moving),
             mode == 2 ? "Offline guard overrides Reference, Low Mids and Side, bit for bit" :
             std::string(mode ? "Both edges at end stops" : "Mix with a running record")+
             " is a wire, including overload, negative zero, denormals, infinity and NaN");
    }
}

using Clock = std::chrono::steady_clock;
void converter() {
    for (auto [input,output] : {std::pair{44100,48000},{48000,44100},{96000,48000},{22050,48000},{48000,48000}}) {
        const auto rates = std::to_string(input)+" -> "+std::to_string(output);
        const double pass = std::min(20000.,.45*std::min(input,output));
        const int n = input/4;
        std::vector<float> l(n), r(n);
        double worst = 0, residual = 0, stop = 0;
        bool ok = true;
        // A quadrature pair exposes level ripple and time/phase errors at
        // every polyphase offset. Residual includes *all* in-band images.
        for (const double f : {37.,997.,.65*pass,.95*pass,pass}) {
            for (int i = 0; i < n; ++i) {
                l[i] = tone(i,f,input);
                r[i] = float(std::sin(turn*f*i/input));
            }
            const auto c = FX::make(l,r,input,float(output));
            if (!c || c->size() != size_t(std::llround(double(n)*output/input))) { ok = false; continue; }
            if (input == output) ok &= l == c->left && r == c->right;
            double error = 0, power = 0;
            const size_t count = c->size()-512;
            for (size_t i = 256; i < count+256; ++i) {
                const auto x = read(*c,i);
                power += square(x.l)+square(x.r);
                error += square(x.l-std::cos(turn*f*i/output))+square(x.r-std::sin(turn*f*i/output));
            }
            worst = std::max(worst,std::abs(.5*db(power/count)));
            residual = std::max(residual,std::sqrt(error/count));
        }
        // A continuous sweep covers the spaces between the stationary tones.
        auto chirp = [&](double t) { return float(std::sin(turn*(20*t+2*(pass-20)*t*t))); };
        for (int i = 0; i < n; ++i) l[i] = chirp(double(i)/input);
        const auto sweep = FX::make(l,{},input,float(output));
        ok &= sweep && sweep->left == sweep->right;
        double delta = 0;
        for (size_t i = 256; i+256 < sweep->size(); ++i)
            delta = std::max(delta,std::abs(double(sweep->left[i])-chirp(double(i)/output)));
        if (output < input) {
            for (int i = 0; i < n; ++i) {
                const double t = double(i)/input;
                l[i] = float(std::cos(turn*(.5*output*t+(input-output)*t*t)));
                r[i] = tone(i,.5*output+9,input);
            }
            const auto c = FX::make(l,r,input,float(output));
            for (size_t i = 256; i+256 < c->size(); ++i) stop = std::max(stop,double(read(*c,i).peak()));
        }
        std::fill(l.begin(),l.end(),0);
        l[input/10] = 1;
        const auto impulse = FX::make(l,l,input,float(output));
        const auto pos = std::max_element(impulse->left.begin(),impulse->left.end())-impulse->left.begin();
        ok &= pos == output/10 && impulse->left == impulse->right;
        test(ok && worst < .05 && db(residual)<-100 && db(delta)<-100 && db(stop)<-100,
             rates+" mono, length, impulse, level error "+number(worst,6)+" dB, sine residual "+number(db(residual),1)+
             " dB, sweep peak error "+number(db(delta),1)+" dB"+(input>output ? ", stop peak "+number(db(stop),1)+" dB" : ""));
    }
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> invalid {0,nan,0};
    test(!FX::make({}, {},sr,sr) && !FX::make(invalid,{},sr,sr) && !FX::make(invalid,{},0,nan),
         "Empty and non-finite files rejected");
    {
        std::vector<float> tooLong(size_t(Clip::longest)*8000+1);
        auto c = FX::make(tooLong,{},8000,8000);
        test(c && c->size() == size_t(Clip::longest)*8000 && !c->whole.valid,"File capped at ten minutes");
    }
    auto longFile = wave(240*44100,44100);
    for (size_t i = 0; i < longFile.size(); ++i) longFile.right[i] *= -.75f;
    const auto begin = Clock::now();
    auto longClip = FX::make(longFile.left,longFile.right,44100,sr);
    const auto seconds = std::chrono::duration<double>(Clock::now()-begin).count();
    test(longClip && longClip->whole.valid && longClip->size()==240*sr && seconds<2,
         "Four minutes of stereo including gated analysis and spectrum in "+number(seconds)+" s");
    FX fx;
    fx.offer(0,longClip.get());
    fx.prepare(sr);
    fx.update(listen(0,true));
    fx.event({FX::loopFrom,0,sr});
    fx.event({FX::loopTo,0,239*sr});
    for (int i = 0; i < 3*sr; ++i) fx.process({.05f*tone(i),-.0375f*tone(i)});
    test(std::abs(fx.view.matched+6.0206)<.05,"Match locks against a 238-second loop inside a four-minute record");
}

// Independent BS.1770 reference at 48 kHz. Direct form I with the published
// constants, 400 ms windows, 75% overlap, absolute and relative gates.
// Sum stereo power as specified for a stereo master.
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
        energy[(i/hop)%4] += l*l + r*r;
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

void speed() {
    FX fx;
    auto c = wave(3*sr);
    Random rng;
    for (auto& x : c.right) x = rng.bipolar()*.1f;
    fx.offer(0,&c);
    fx.prepare(sr);
    auto p = listen(3,true);
    double sum = 0;
    const auto start = Clock::now();
    const auto cpu = std::clock();
    for (int i = 0; i < 12; ++i)
        for (size_t j = 0; j < c.size(); ++j) {
            if (!(j%128)) fx.update(p);
            sum += fx.process({c.right[j],c.left[j]}).l;
        }
    const double factor = 36.*CLOCKS_PER_SEC/double(std::clock()-cpu);
    const double wall = 36./std::chrono::duration<double>(Clock::now()-start).count();
    test(factor>150 && std::isfinite(sum) && fx.view.moving && fx.view.frames>1400,
         "48 kHz stereo reference, both cuts, Match, meters and spectra "+number(factor,0)+"x CPU, "+number(wall,0)+"x wall");
}

Samples noise(int seconds, bool pink = false) {
    Samples audio(seconds*sr);
    Random rng;
    // Interleaved pole and zero shelves as in the Bandglass pink source.
    struct Filter {
        std::array<double,10> pole {}, zero {}, delay {};
        Filter() {
            double w = 2;
            for (int j = 0; j < 9; ++j) {
                pole[j] = std::exp(-w);
                zero[j] = square(pole[j]);
                w *= .25;
            }
            pole[9] = -.22813139008652317;
            zero[9] = -.3161226239159912;
        }
        float tick(double x) {
            for (size_t j = 0; j < delay.size(); ++j) {
                const auto y = x+delay[j];
                delay[j] = y*pole[j]-x*zero[j];
                x = y;
            }
            return float(x*.012);
        }
    } l, r;
    for (auto& x : audio) x = pink ? Frame{l.tick(rng.bipolar()),r.tick(rng.bipolar())}
                                    : Frame{.1f*rng.bipolar(),.1f*rng.bipolar()};
    return audio;
}

void analysis() {
    for (int rate : {22050,44100,48000,96000,192000}) {
        auto c = wave(rate,rate,997,dbGain(-23));
        const auto a = FX::analyse(c,0,c.size());
        c = wave(rate,rate,7000,.1f);
        const auto b = FX::analyse(c,0,c.size());
        c = wave(rate,rate,1000,.1f);
        const auto d = FX::analyse(c,0,c.size());
        test(a.valid && std::abs(a.loudness+23)<.1 && std::abs(b.loudness+16.7)<.15 &&
             std::abs(d.loudness+20)<.1 && std::abs(a.peak+23)<.001 && std::abs(a.crest)<.1 &&
             a.width == -60 && a.lowWidth == -60 && a.correlation == 1,
             std::to_string(rate)+" Hz stereo, 997 Hz at −23 dBFS reads "+number(a.loudness)+
             " LUFS, 7 kHz at −20 reads "+number(b.loudness)+", 1 kHz, sample peak, crest and mono image");
    }
    auto c = wave(sr,sr,80);
    for (auto& x : c.right) x = -x;
    const auto flipped = FX::analyse(c,0,c.size());
    const auto unrelated = make(noise(5))->whole;
    test(flipped.width==60 && flipped.lowWidth==60 && flipped.correlation == -1 &&
         std::abs(unrelated.width)<.1 && std::abs(unrelated.lowWidth)<1 && std::abs(unrelated.correlation)<.01,
         "Width, low width and correlation of inverted and uncorrelated channels");
    for (int i = 0; i < sr; ++i) {
        const auto hi = .2f*tone(i,3000);
        c.right[i] = c.left[i]-hi;
        c.left[i] += hi;
    }
    auto split = FX::analyse(c,0,c.size());
    test(std::abs(split.width-6.02)<.01 && split.lowWidth<-40 && std::abs(split.correlation+.6)<.001,
         "Centred bass below 150 Hz, treble in the sides");
    const auto empty = FX::analyse(wave(sr,sr,30,0),0,sr);
    test(!empty.valid && empty.peak==-120 && empty.loudness==-70 && empty.width==-60 && empty.correlation==1 &&
         std::all_of(empty.spectrum.begin(),empty.spectrum.end(),[](float v) { return v==-120; }) &&
         !FX::analyse(c,c.size(),0).valid,"Silence and empty ranges return quiet defaults");

    Samples testSignal(8*sr);
    for (size_t i = 0; i < testSignal.size(); ++i) {
        const float envelope = i < 2*sr ? .001f : i<3*sr ? .23f : i<6*sr ? 0 : .035f;
        testSignal[i] = {envelope*tone(int(i)),envelope*tone(int(i),300)};
    }
    const auto record = make(testSignal);
    const double error = record->whole.loudness-integrated(testSignal);
    test(std::abs(error)<.01 && std::abs(record->whole.peak-db(.23))<.01 &&
         std::abs(record->whole.crest-record->whole.peak+integrated(testSignal))<.01,
         "400 ms gates on loud, quiet and silent passages vs independent direct-form BS.1770, "+number(error)+" LU");

    auto pink = make(noise(50,true));
    const auto& curve = pink->whole.spectrum;
    const double mean = std::accumulate(curve.begin(),curve.end(),0.)/curve.size();
    double worst = 0;
    for (auto v : curve) worst = std::max(worst,std::abs(v-mean));
    test(worst<1.5,"Stereo pink noise, worst deviation from flat across all 120 points "+number(worst)+" dB");
}

void meters() {
    for (int rate : {44100,48000,96000,192000}) {
        FX fx;
        constexpr size_t point = 67;
        const double f = FX::frequency(point);
        auto c = wave(3*rate,rate,f);
        for (auto& x : c.right) x = -x;
        const auto analyse = FX::analyse(c,0,c.size());
        auto p = listen(1);
        p[FX::trim] = -6;
        p[FX::image] = FX::mono;
        fx.offer(0,&c);
        fx.prepare(float(rate));
        fx.update(p);
        for (size_t i = 0; i < c.size(); ++i) fx.process(both(c.left[i]));
        auto& v = fx.view;
        const auto& mix = v.mixMeter;
        const auto& ref = v.referenceMeter;
        test(v.frames>=120 && std::abs(v.mix[point]+20)<.3 && std::abs(v.reference[point]+26)<.3 &&
             v.reference[point-5]<-40 && std::abs(analyse.spectrum[point]+20)<.3 &&
             std::abs(v.mixAverage[point]+20)<.3 && std::abs(v.referenceAverage[point]+26)<.3 &&
             std::abs(mix.peak+20)<.01 && std::abs(ref.peak+20)<.01 &&
             std::abs(mix.loudness-analyse.loudness)<.05 && std::abs(ref.integrated-analyse.loudness)<.05 &&
             mix.width == -60 && ref.width == 60 && mix.correlation==1 && ref.correlation==-1 &&
             std::abs(v.averaged-3)<.03,
             std::to_string(rate)+" Hz, "+number(v.frames/3.,0)+" frames/s, pre-Window spectra "+
             number(v.mix[point])+" and "+number(v.reference[point])+" dBFS, meters read raw stereo");
        const auto time = v.averaged.load(), before = v.mixAverage[point].load();
        fx.update(p,{120,false});
        for (int i = 0; i < rate/4; ++i) fx.process({4,-4});
        test(!v.moving && v.averaged==time && v.mixAverage[point]==before && std::abs(mix.peak+20)<.01,
             std::to_string(rate)+" Hz, transport stop freezes meters and averages");
        fx.event({FX::forget});
        test(v.averaged==0 && mix.peak==-120 && ref.peak==-120 && mix.integrated==-70 && ref.integrated==-70 &&
             v.mixAverage[point]==-120 && v.referenceAverage[point]==-120,"Forget clears both sides");
    }
    const auto c = make(noise(6,true));
    constexpr int start = 12567, end = 243894;
    const auto slice = FX::analyse(*c,start,end);
    FX fx;
    fx.offer(0,c.get());
    fx.prepare(sr);
    auto p = listen(3,true);
    p[FX::trim] = 3;
    fx.update(p);
    fx.event({FX::loopFrom,0,start});
    fx.event({FX::loopTo,0,end});
    auto& v = fx.view;
    double worst = 0;
    for (int lap = 0; lap < 3; ++lap) {
        for (int i = start; i < end; ++i) fx.process(both(.05f*tone(i,500)));
        for (size_t i = 0; i < FX::points; ++i) {
            if (FX::frequency(i)<40 || FX::frequency(i)>16000) continue;
            worst = std::max(worst,std::abs(double(v.referenceAverage[i])-v.matched-slice.spectrum[i]));
        }
    }
    const auto& m = v.referenceMeter;
    test(worst<1 && std::abs(m.peak-slice.peak)<.01 && std::abs(m.integrated-slice.loudness)<.1 &&
         std::abs(m.width-slice.width)<.05 && std::abs(m.lowWidth-slice.lowWidth)<.1 &&
         std::abs(m.correlation-slice.correlation)<.01,
         "Raw reference meter, matched power average vs loop analysis after one to three laps, worst "+number(worst,6)+" dB");
    fx.event({FX::loopFrom,0,50000});
    test(v.mixMeter.peak > -50 && m.peak==-120 && v.referenceAverage[67]==-120 && v.mixAverage[67]>-120,
         "Loop edits restart only the record's readings");
}

void decks() {
    FX fx;
    auto first = std::make_unique<Clip>(wave(sr,sr,0,.4f));
    auto second = wave(2*sr,sr,0,-.4f);
    auto third = wave(3*sr,sr,0,.15f);
    auto fourth = wave(4*sr,sr,0,-.15f);
    fx.offer(0,first.get());
    fx.prepare(sr);
    auto& v = fx.view;
    bool ok = v.held[0]==first.get();
    fx.offer(1,&second);
    fx.reset();
    ok &= v.held[1]==&second;
    fx.offer(2,&third);
    fx.offer(3,&fourth);
    auto p = flat;
    fx.update(p,{120,false});
    for (int i = 0; i < sr/4; ++i) fx.process({});
    test(ok && v.held[2]==&third && v.held[3]==&fourth && !v.moving && v.position[0]==0,
         "Offers consumed by prepare, reset and update, With host waits for Play");
    p[FX::run] = FX::always;
    ok = true;
    for (int j = 0; j < 4; ++j) {
        p[FX::slot] = float(j);
        fx.update(p,{120,false});
        fx.event({FX::loopFrom,j,5000+j});
        fx.event({FX::loopTo,j,6000+2*j});
        for (int i = 0; i < 2233; ++i) fx.process({});
        ok &= v.moving && !v.altered;
    }
    for (int j = 0; j < 4; ++j) ok &= v.position[j]==5233-j;
    test(ok,"Four independent playheads and loop lengths, Always moves under Mix with host stopped");
    p = listen();
    fx.update(p);
    fx.event({FX::seek,0,5873});
    for (int i = 0; i < 853; ++i) fx.process({});
    ok = v.position[0]==5726;
    fx.event({FX::loopTo,0,4900});
    fx.event({FX::seek,0,sr-7});
    for (int i = 0; i < 10; ++i) fx.process({});
    test(ok && v.position[0]==3,"Seek, wrap and reversed loop restore whole clip");
    fx.event({FX::loopTo,0,15000});
    for (int i = 0; i < 960; ++i) fx.process({});
    auto shorter = wave(9000,sr,0,-.4f);
    fx.offer(0,&shorter);
    auto prev = fx.process({}).l;
    fx.update(p);
    first.reset(); // poison an accidental borrow after acknowledgement under ASan
    double jump = 0;
    for (int i = 0; i < 4500; ++i) {
        const auto y = fx.process({}).l;
        jump = std::max(jump,std::abs(double(y-prev)));
        prev = y;
    }
    test(v.held[0]==&shorter && v.position[0]==5500 && prev==-.4f && jump<.006,
         "Mid-play hand-off releases old clip immediately, shorter loop clamped, largest step "+number(jump,5));
    auto wrong = wave(sr,44100);
    fx.offer(0,&wrong);
    fx.update(p);
    for (int i = 0; i < sr/10; ++i) fx.process(both(.3f));
    ok = !v.moving && !v.held[0] && fx.process(both(.3f)).peak()==0 && v.altered;
    fx.offer(1,nullptr);
    p[FX::slot] = 1;
    fx.update(p);
    test(ok && !v.held[1] && !v.moving && fx.process(both(.3f)).peak()==0,
         "Rate mismatch and null are silent slots, never an accidental return to Mix");
}


void matching() {
    Samples input(3*sr);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = {.09f*tone(int(i)),.09f*tone(int(i),800)};
    const auto mix = integrated(input);
    for (float offset : {9,-6}) {
        FX fx;
        auto p = listen(0,true);
        const auto record = make(input,dbGain(offset));
        fx.offer(0,record.get());
        fx.prepare(sr);
        fx.update(p);
        Samples heard(input.size());
        double lock = 0;
        for (int pass = 0; pass < 3; ++pass) {
            for (size_t i = 0; i < input.size(); ++i) {
                heard[i] = fx.process(input[i]);
                if (std::abs(fx.view.matched+offset) > .5) lock = pass*3.+double(i+1)/sr;
            }
        }
        const auto error = integrated(heard)-mix;
        const auto shown = fx.view.matched.load();
        const auto actual = integrated(heard)-record->whole.loudness;
        const auto raw = fx.view.referenceMeter.integrated.load();
        test(lock <= 3 && std::abs(error)<.5 && std::abs(actual-shown)<.05 && std::abs(raw-record->whole.loudness)<.05,
             number(offset,0)+" dB reference, locks in "+number(lock)+" s, heard error "+number(error,4)+
             " LU, gain "+number(actual)+" dB vs display "+number(shown));
        for (int i = 0; i < sr; ++i) fx.process({});
        bool hold = fx.view.matched==shown;
        fx.update(p,{120,false});
        for (int i = 0; i < sr; ++i) fx.process(both(.3f*tone(i)));
        hold &= fx.view.matched==shown;
        p[FX::match] = 0;
        p[FX::trim] = 2.75f;
        fx.update(p);
        for (int j = 0; j < 2; ++j)
            for (size_t i = 0; i < heard.size(); ++i) heard[i] = fx.process(input[i]);
        test(hold && fx.view.matched==2.75f && std::abs(integrated(heard)-record->whole.loudness-2.75)<.05
             && std::abs(fx.view.referenceMeter.integrated-raw)<.01,
             "Silence and stopped host hold Match, switching it off leaves only +2.75 dB trim and raw meters");
    }

    FX fx;
    auto c = make(input);
    fx.offer(0,c.get());
    fx.prepare(sr);
    auto p = listen(0,true);
    fx.update(p);
    double maximum = -100, minimum = 100, slew = 0, prior = 0;
    for (int i = 0; i < 96*sr; ++i) {
        // Eight bars at 120 beats per minute. Measure one complete pair
        // after filling the rolling programme and letting the gain settle.
        const auto scale = i/(16*sr)%2 ? 1.f : dbGain(-9);
        auto x = input[i%input.size()];
        fx.process({x.l*scale,x.r*scale});
        const double g = fx.view.matched.load();
        if (i>=64*sr) { maximum = std::max(maximum,g); minimum = std::min(minimum,g); }
        if (i>3*sr && i%480 == 0) slew = std::max(slew,100*std::abs(g-prior));
        if (i%480 == 0) prior = g;
    }
    test(slew<=1.01 && slew>.1 && maximum-minimum<.3,
         "Alternating eight-bar sections 9 dB apart, maximum slew "+number(slew)+
         " dB/s, steady peak-to-peak ripple "+number(maximum-minimum,5)+" dB");
    fx.reset();
    fx.update(p);
    for (int i = 0; i < 3*sr; ++i) fx.process(both(4*tone(i)));
    test(fx.view.matched==24,"Match cannot raise a quiet reference by more than 24 dB");

    Samples varied(9*sr);
    for (size_t i = 0; i < varied.size(); ++i)
        varied[i] = both((i<2*sr ? .5f : i<6*sr ? .05f : .1f)*tone(int(i)));
    const auto whole = make(varied);
    fx.offer(0,whole.get());
    fx.reset();
    fx.update(p);
    fx.event({FX::loopFrom,0,2*sr});
    fx.event({FX::loopTo,0,9*sr});
    const double wanted = mix-FX::analyse(*whole,2*sr,9*sr).loudness;
    for (int i = 0; i < 3*sr; ++i) fx.process(input[i]);
    test(std::abs(fx.view.matched-wanted)<.1,
         "Match uses the entire selected loop, including a louder passage still ahead of the playhead");
}

void images() {
    for (auto mode : {FX::mono,FX::side}) {
        FX fx;
        fx.prepare(sr);
        auto p = flat;
        p[FX::image] = mode;
        fx.update(p);
        bool exact = fx.view.altered;
        Random rng;
        for (int i = 0; i < sr; ++i) {
            const Frame x {rng.bipolar(),rng.bipolar()};
            const auto v = mode == FX::mono ? .5f*(x.l+x.r) : .5f*(x.l-x.r);
            exact &= same(fx.process(x),both(v));
            if (mode == FX::side) exact &= fx.process(both(x.r)).peak()==0;
        }
        test(exact,mode == FX::mono ? "Mono exactly (L+R)/2 in both ears" : "Side exactly (L−R)/2, mono disappears");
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
        const auto rotation = std::polar(1.,-turn/size);
        for (size_t i = 0; i < n; i += size) {
            Complex w = 1;
            for (size_t k = i; k < i+size/2; ++k) {
                const auto a = x[k], b = w*x[k+size/2];
                x[k] = a+b;
                x[k+size/2] = a-b;
                w *= rotation;
            }
        }
    }
}

void switches() {
    FX fx;
    auto a = wave(sr,sr,0,.4f), b = wave(sr,sr,0,-.4f);
    // Two plateaux with a ramp between them. The loop boundary and the
    // seek below would both click at full scale without the splice.
    for (size_t i = 0; i < b.size(); ++i)
        b.left[i] = b.right[i] = .4f-.8f*smooth(float(i)/12000);
    fx.offer(0,&a);
    fx.offer(1,&b);
    fx.prepare(sr);
    auto p = flat;
    p[FX::match] = 0;
    const Frame dry {-.4f,.15f};
    Frame previous = dry;
    double jump = 0;
    const auto run = [&](int n) {
        fx.update(p);
        for (int i = 0; i < n; ++i) {
            const auto x = fx.process(dry);
            jump = std::max({jump,std::abs(double(x.l-previous.l)),std::abs(double(x.r-previous.r))});
            previous = x;
        }
    };
    run(1000);
    p[FX::listen] = FX::reference;
    run(479);
    const bool nearly = previous.l>.39f;
    run(1);
    bool exact = nearly && previous.l==.4f;
    fx.event({FX::seek,1,16000});
    p[FX::slot] = 1;
    run(3000);
    fx.event({FX::loopFrom,1,9});
    fx.event({FX::loopTo,1,20000});
    run(6000);
    fx.event({FX::seek,1,17000});
    run(2000);
    fx.event({FX::loopTo,1,14000});
    run(3000);
    p[FX::listen] = FX::mix;
    run(600);
    exact &= same(previous,dry) && !fx.view.altered;
    p[FX::image] = FX::side;
    run(95);
    p[FX::image] = FX::mono;
    run(550);
    p[FX::image] = FX::stereo;
    run(520);
    p = FX::presets[3].values;
    run(sr/4);
    p = flat;
    run(sr/4);
    test(exact && same(previous,dry) && !fx.view.altered && jump<.007,
         "10 ms Listen, Image, Window, slot, seek and loop changes including wrap, worst DC step "+number(jump,6));
}


double law(const Settings& p, double hz) {
    const auto low = p[FX::windowLow], high = p[FX::windowHigh];
    const auto corner = [](double x) { return -10*std::log10(1+std::pow(x,8.)); };
    if (!p[FX::window]) return 0;
    return (low>20 ? corner(low/hz) : 0)+(high<20000 ? corner(hz/high) : 0);
}

void curves() {
    FX fx;
    for (int rate : {44100,48000,96000}) {
        for (size_t j : {1,2,3,4,5,6,9}) {
            const auto& patch = FX::presets[j];
            fx.prepare(float(rate));
            fx.update(patch.values);
            Transform x(32768);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = fx.process(i ? Frame{} : both(.75f)).l/.75;
            fft(x);
            double worst = 0, where = 0, rejection = -240;
            for (size_t i = 1; i < x.size()/2; ++i) {
                const double hz = double(i)*rate/x.size();
                if (hz<20 || hz>20000) continue;
                const auto expected = law(patch.values,hz);
                const double actual = db(std::abs(x[i]));
                // Do not divide float roundoff by a vanishing transfer.
                // Still bound the absolute residual throughout that stopband.
                if (expected < -110) { rejection = std::max(rejection,actual); continue; }
                const double error = std::abs(actual-expected);
                if (error>worst) { worst = error; where = hz; }
            }
            test(worst<.25 && rejection< -109.75,
                 std::string(patch.name)+" "+std::to_string(rate)+" Hz Butterworth sweep to −110 dB, worst "+
                 number(worst,5)+" dB at "+number(where,1)+" Hz");
        }
    }

    constexpr int rate = 192000;
    auto p = flat;
    p[FX::window] = 1;
    p[FX::windowLow] = 30;
    fx.prepare(rate);
    fx.update(p);
    std::vector<double> y(rate);
    double re = 0, im = 0;
    for (int i = -rate; i < rate; ++i) {
        const auto v = fx.process(both(.5f*tone(i,30,rate)));
        if (i<0) continue;
        const double a = turn*30*i/rate;
        y[i] = v.l;
        re += v.l*std::cos(a);
        im += v.l*std::sin(a);
    }
    double signal = 0, noiseFloor = 0;
    for (int i = 0; i < rate; ++i) {
        const double a = turn*30*i/rate, fitted = 2*(re*std::cos(a)+im*std::sin(a))/rate;
        signal += square(fitted);
        noiseFloor += square(y[i]-fitted);
    }
    const auto measured = db(2*std::sqrt(2*signal/rate));
    const auto residual = db(std::sqrt(noiseFloor/signal));
    bool flush = true;
    fx.process({4,-4});
    for (int i = 0; i < 2*rate; ++i) {
        const auto x = fx.process({});
        flush &= std::fpclassify(x.l)!=FP_SUBNORMAL && std::fpclassify(x.r)!=FP_SUBNORMAL;
        if (i>rate*3/2) flush &= x.peak()==0;
    }
    test(std::abs(measured-law(p,30))<.001 && residual< -120 && flush,
         "30 Hz high-pass at 192 kHz, "+number(measured,5)+" dB, THD+N "+number(residual,1)+" dB and exact decay");
}

void sweeps() {
    FX fx;
    auto p = FX::presets[2].values;
    fx.prepare(sr);
    fx.update(p);
    double peakLevel = 0, step = 0, previous = 0;
    constexpr int span = sr/20;
    for (int i = 0; i < 20*span; ++i) {
        if (!(i%16)) {
            const float saw = float(i%span)/span;
            const float t = i/span%2 ? 1-saw : saw;
            p[FX::windowLow] = 20*std::pow(1000.f,t);
            p[FX::windowHigh] = 20000*std::pow(.001f,t);
            fx.update(p);
        }
        const auto v = fx.process({.25f*tone(i,500),.25f*tone(i+24,500)});
        const double radius = std::hypot(v.l,v.r);
        peakLevel = std::max(peakLevel,radius);
        if (i>=span) step = std::max(step,std::abs(radius-previous));
        previous = radius;
    }
    test(peakLevel<.5 && step<.02,"50 ms opposing edge sweeps through crossed controls, peak "+
         number(peakLevel)+", maximum envelope step "+number(step,6));
}

Samples render(const Samples& input, const Clip& c, int block) {
    FX fx;
    fx.offer(0,&c);
    fx.prepare(sr);
    auto p = listen(2,true);
    Samples out(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (i==sr) { p[FX::windowLow] = 155; p[FX::image] = FX::side; }
        if (i==2*sr) p[FX::listen] = FX::mix;
        if (i%block==0 || i%sr==0) fx.update(p);
        out[i] = fx.process(input[i]);
    }
    return out;
}

void stress() {
    const auto x = noise(3,true);
    const auto c = make(x,2);
    const auto a = render(x,*c,37), b = render(x,*c,1024);
    test(std::equal(a.begin(),a.end(),b.begin(),same),"37 and 1024 sample blocks agree bit for bit through automation");
    Random rng;
    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (int rate : {8000,22050,44100,48000,96000,192000}) {
        auto clip = wave(rate,rate);
        FX fx;
        fx.offer(0,&clip);
        fx.prepare(float(rate));
        bool ok = true;
        for (int i = 0; i < rate; ++i) {
            if (!(i%173)) {
                Settings p;
                for (auto& f : p) f = rng.bipolar()*1.e30f;
                p[(i/173)%FX::count] = i%2 ? nan : inf;
                p[FX::listen] = FX::reference;
                p[FX::slot] = 0;
                if (i%3) p[FX::windowLow] = p[FX::windowHigh] = 50+19000*std::abs(rng.bipolar());
                fx.update(p);
                fx.event({FX::seek,-1,-50});
                fx.event({FX::loopTo,0,i%5 ? 500 : 0});
                fx.event({0x90,72,127});
            }
            const auto y = fx.process({i%5 ? rng.bipolar()*1.e30f : nan,i%7 ? rng.bipolar() : inf});
            ok &= std::isfinite(y.l) && std::isfinite(y.r) && std::isfinite(fx.view.matched);
        }
        const auto& v = fx.view;
        for (const auto* m : {&v.mixMeter,&v.referenceMeter})
            ok &= std::isfinite(m->loudness) && std::isfinite(m->integrated) && std::isfinite(m->peak)
               && std::isfinite(m->width) && std::isfinite(m->lowWidth) && std::isfinite(m->correlation);
        for (const auto* curve : {&v.mix,&v.reference,&v.mixAverage,&v.referenceAverage})
            for (const auto& bin : *curve) ok &= std::isfinite(bin);
        fx.reset();
        fx.update(flat);
        ok &= v.frames==0 && v.matched==0 && !v.altered && v.averaged==0;
        for (int i = 0; i < rate/4; ++i) ok &= same(fx.process({}),{});
        test(ok,"Hostile samples, settings and events, finite state and reset at "+std::to_string(rate)+" Hz");
    }
}

void presets() {
    constexpr std::array<int,10> bottom {20,20,60,200,500,2000,6000,20,20,150};
    constexpr std::array<int,10> top {20000,80,250,500,2000,6000,20000,20000,20000,6000};
    for (size_t j = 0; j < FX::presets.size(); ++j) {
        FX fx;
        fx.prepare(sr);
        const auto& patch = FX::presets[j];
        const auto& p = patch.values;
        fx.update(p);
        bool ok = true;
        for (size_t i = 0; i < FX::count; ++i) ok &= FX::controls[i].clamp(p[i],0)==p[i];
        const bool filtered = (j>=1 && j<=6) || j==9;
        ok &= bool(p[FX::window])==filtered && p[FX::windowLow]==bottom[j] && p[FX::windowHigh]==top[j];
        ok &= int(p[FX::image])==(j==7||j==9 ? FX::mono : j==8 ? FX::side : FX::stereo);
        ok &= int(p[FX::listen])==FX::mix && p[FX::match]==1 && p[FX::trim]==0;
        const Frame dry {.5f,-.2f};
        const auto v = fx.process(dry);
        ok &= fx.view.altered==(j!=0) && same(dry,v)==(j==0) && (v.l==v.r)==(j>=7);
        test(ok,std::string(patch.name)+" in range with the intended band and image");
    }
}


// Four bars at 120. Keep the performance common to both prints, down to
// the pick noise and the two slightly different acoustic guitar takes.
struct Band {
    static constexpr int length = 8*sr;
    std::vector<float> kick, snare, hats, bass, spread, vocal, left, right;
    Random rng;

    Band() : kick(length), snare(length), hats(length), bass(length), spread(length),
             vocal(length), left(length), right(length) {
        drums();
        strings();
        sing();
    }

    void drums() {
        for (int step = 0; step < 32; ++step) {
            const int beat = step%8, start = step*(sr/4)+(step%2 ? 520 : 0);
            const float foot = beat==0 ? 1.f : beat==3 ? .68f : beat==4 ? .88f :
                               (step==15 || step==29) ? .56f : 0;
            const float stick = beat==2 || beat==6 ? .89f : step==13 || step==23 ? .28f : 0;
            const float hat = beat%2 ? .54f : beat==0 ? .9f : .76f;
            float last = 0, middle = 0;
            for (int i = 0; i < sr/2 && start+i<length; ++i) {
                const float t = float(i)/sr;
                const float noise = rng.bipolar(), high = noise-last;
                last = noise;
                follow(middle,noise,.53f);
                const auto attack = smooth(2000*t);
                kick[start+i] += foot*attack*(std::sin(tau*(51*t+1.6f*(1-std::exp(-74*t))))*std::exp(-11*t)
                                 + .31f*high*std::exp(-380*t));
                const auto drum = .72f*std::sin(tau*186*t)+.25f*std::sin(tau*315*t);
                snare[start+i] += stick*attack*(drum*std::exp(-24*t)+(.84f*middle+.26f*high)*std::exp(-15*t));
                hats[start+i] += hat*high*attack*std::exp(-(beat==7 ? 14 : 54)*t);
            }
        }
    }

    void pick(std::vector<float>& track, double start, int note, float strength, float cents, float duration) {
        const auto first = int(start*sr);
        const float f = hz(note)*std::exp2(cents/1200);
        std::array<Mode,24> partials;
        for (size_t j = 0; j < partials.size(); ++j) {
            const float k = float(j+1);
            partials[j].tune(sr,f*k*(1+.000017f*k*k),.74f/(1+.049f*k*k));
            partials[j].strike(std::sin(.67f*k)/std::pow(k,.91f));
        }
        Mode box;
        box.tune(sr,294,.04f);
        float previous = 0;
        for (int i = 0; i < int(duration*sr) && first+i < length; ++i) {
            const float t = float(i)/sr, noise = rng.bipolar();
            float y = .37f*(noise-previous)*std::exp(-248*t);
            previous = noise;
            for (auto& m : partials) y += m.tick();
            y += box.tick(.00135f*y);
            track[first+i] += strength*y*smooth(t*1200)*smooth((duration-t)*24);
        }
    }
    void strings() {
        constexpr int chords[4][6] {{40,47,54,55,59,64},{36,43,52,55,59,64},
                                     {43,47,50,55,62,67},{38,45,50,54,57,64}};
        constexpr int roots[] {28,24,31,26};
        for (int bar = 0; bar < 4; ++bar) {
            for (int hit : {0,3,4,6,7}) {
                const bool up = hit%2;
                if (hit==7 && (bar==1 || bar==3)) continue;
                for (int take : {0,1}) {
                    for (int i = 0; i < (up ? 4 : 6); ++i) {
                        const auto time = 2*bar+.25*hit+(up ? .012 : 0)+(take ? .017 : 0)
                                        + i*(take ? .009 : .011)+.002*std::abs(rng.bipolar());
                        const float strength = (hit==0 ? .74f : up ? .35f : .52f)*(1+.11f*rng.bipolar());
                        pick(take ? right : left,time,chords[bar][up ? 5-i : i],strength,
                             (take ? 3.f : -3.f)+1.4f*rng.bipolar(),hit==0 ? 1.12f : hit==4 ? .85f : .48f);
                    }
                }
            }
            for (int beat = 0; beat < 4; ++beat) {
                const float f = hz(roots[bar]+(beat==1 ? 7 : beat==3 ? 12 : 0));
                for (int i = 0; i < sr/2; ++i) {
                    const float t = float(i)/sr;
                    const float a = tau*f*t;
                    const float amplitude = (beat%2 ? .7f : 1.f)*smooth(62*t)*smooth(16*(.49f-t))*std::exp(-1.85f*t);
                    const int at = 2*bar*sr+beat*(sr/2)+i;
                    bass[at] = amplitude*(std::sin(a)+.21f*std::sin(2*a)+.11f*std::sin(3*a));
                    spread[at] = amplitude*std::cos(a);
                }
            }
        }
    }

    void sing() {
        // Wordless vowel sounds, with a scoop onto each note and a little
        // breath between them. The mouth closes on the longer notes.
        struct Note { float time, duration; int midi; float formant, second, level; };
        for (auto n : std::array<Note,10>{{
                {.21f,.54f,59,525,1180,.82f},{.72f,.4f,62,380,1950,.59f},{1.09f,.83f,64,670,1150,.96f},
                {2.01f,.45f,62,570,1240,.72f},{2.48f,1.14f,59,430,1680,.86f},
                {4.16f,.6f,55,540,1320,.76f},{4.75f,.39f,59,380,1940,.68f},{5.08f,.83f,62,620,1130,.88f},
                {6.01f,.5f,57,430,1540,.68f},{6.47f,1.31f,54,540,1100,.95f}}}) {
            double phase = 0;
            float last = 0;
            for (int i = 0; i < int(n.duration*sr); ++i) {
                const float t = float(i)/sr, u = t/n.duration;
                const float f = hz(n.midi)*(1-.05f*std::exp(-38*t)+.008f*std::sin(tau*5.2f*t)*smooth(t*4)-.014f*u*u);
                phase += turn*f/sr;
                float sum = 0;
                for (int h = 1; h <= 28; ++h) {
                    const auto form = [=](float centre, float width) {
                        return float(std::exp(-square((f*h-centre)/width)));
                    };
                    const float w = .51f/h+.48f*form(n.formant*(1.12f-.22f*u),118)
                                        +.27f*form(n.second,175)+.13f*form(3060,430);
                    sum += w*float(std::sin(phase*h+.15*h));
                }
                const float noise = rng.bipolar();
                const float consonant = .22f*(noise-last)*smooth(t*80)*smooth((.095f-t)*23);
                last = noise;
                const float envelope = n.level*smooth((t-.03f)*21)*smooth((n.duration-t)*8)*(1-.38f*u);
                vocal[int(n.time*sr)+i] += consonant+envelope*(sum+.058f*noise);
            }
        }
        for (int i = 5500; i < length; ++i) vocal[i] += .11f*vocal[i-5500]+.064f*vocal[i-3200];
    }

    Samples print(bool finished) const {
        Samples x(length);
        float low = 0, hi = 0, dull = 0, dark = 0;
        for (int i = 0; i < length; ++i) {
            const float edges = smooth(float(i)/240)*smooth(float(length-1-i)/5200);
            const float guitar = .5f*(left[i]+right[i]);
            float mid, side;
            if (finished) {
                mid = .48f*kick[i]+.37f*snare[i]+.103f*hats[i]+.37f*bass[i]+.27f*vocal[i]+.146f*guitar;
                side = .071f*(left[i]-right[i])+.034f*hats[i]-.033f*snare[i];
                // Round the peaks in the centre so bass cannot modulate the guitar width.
                mid = .69f*std::tanh(2.45f*mid);
                side = .41f*std::tanh(3.2f*side);
            } else {
                const float box = follow(hi,guitar,.053f)-follow(low,guitar,.028f);
                mid = .41f*kick[i]+.18f*snare[i]+.032f*hats[i]+.22f*bass[i]+.17f*vocal[i]+.13f*guitar+.54f*box;
                mid = .74f*follow(dark,follow(dull,mid,.47f),.47f);
                side = .24f*spread[i]+.004f*(left[i]-right[i]);
            }
            x[i] = {(mid+side)*edges,(mid-side)*edges};
        }
        return x;
    }
};

bool writeWave(const fs::path& path, const Samples& audio, float volume) {
    std::ofstream file(path,std::ios::binary);
    auto put = [&](uint32_t x, int n) {
        for (int i = 0; i < n; ++i) file.put(char((x >> (8*i)) & 255));
    };
    const auto size = uint32_t(audio.size()*6);
    file.write("RIFF",4); put(size+36,4); file.write("WAVEfmt ",8);
    put(16,4); put(1,2); put(2,2); put(sr,4); put(sr*6,4); put(6,2); put(24,2);
    file.write("data",4); put(size,4);
    for (auto x : audio)
        for (float v : {x.l,x.r}) put(uint32_t(std::lround(8388607.f*v*volume)),3);
    file.close();
    return file.good() && fs::file_size(path) == size+44;
}

Samples monitor(const Samples& mix, const Clip& ref, bool matched) {
    FX fx;
    fx.offer(0,&ref);
    fx.prepare(sr);
    fx.update(listen(0,matched));
    Samples out(mix.size());
    // Give the running match several laps before the take. Every window
    // below hears exactly this same matched performance.
    for (int lap = 0; lap < (matched ? 9 : 1); ++lap)
        for (size_t i = 0; i < mix.size(); ++i) out[i] = fx.process(mix[i]);
    return out;
}

Samples windowed(const Samples& x, int preset) {
    FX fx;
    fx.prepare(sr);
    fx.update(FX::presets[preset].values);
    Samples y(x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = fx.process(x[i]);
    return y;
}

void demos() {
    Band band;
    const auto mix = band.print(false), master = band.print(true);
    const auto disc = make(master);
    const auto raw = monitor(mix,*disc,false), matched = monitor(mix,*disc,true);
    const auto matchError = integrated(matched)-integrated(mix);
    struct File { std::string name; Samples signal; };
    std::vector<File> files;
    files.push_back({"1 Loud is not better - 1 Mix",mix});
    files.push_back({"1 Loud is not better - 2 Reference as it is",raw});
    files.push_back({"1 Loud is not better - 3 Reference matched",matched});
    const auto pair = [&](const std::string& title, int preset) {
        files.push_back({title+" - 1 Mix",windowed(mix,preset)});
        files.push_back({title+" - 2 Reference matched",windowed(matched,preset)});
    };
    pair("2 Bottom Octave",1);
    pair("3 Low Mids",3);
    pair("4a Presence",5);
    pair("4b Air",6);
    pair("5 Mono Check",7);
    pair("6 Sides Only",8);
    pair("7 Small Speaker",9);
    float highest = 0;
    for (const auto& file : files) highest = std::max(highest,peak(file.signal));
    const auto volume = .88f/highest;
    bool ok = true;
    for (const auto& file : files) {
        const auto level = volume*peak(file.signal);
        ok &= level>1.e-4f && level<1 && file.signal.size()==8*sr &&
              writeWave(destination/(file.name+".wav"),file.signal,volume);
    }
    test(ok && files.size()==17 && std::abs(matchError)<.2,
         "17 stereo 24-bit demos, one shared gain, peak "+number(volume*highest)+" and Match error "+number(matchError)+" LU");

    const auto a = make(mix,volume)->whole, b = make(raw,volume)->whole;
    std::ofstream guide(destination/"Listen in this order.txt");
    guide << R"(SPYGLASS     Listen in this order

These are two mixes of the same four bars. Play the numbered files in order
and leave the volume alone. Every file shares one recording level. A window
lets you hear just one part of the sound, from the bass to the top notes.
Hz measures frequency. Higher numbers mean higher notes.

Use slot 1, Run with host, Reference level 0 dB. Start with Whole Mix.
In every pair, switch Listen from Mix to Reference with Match on.
Match adjusts the whole record before you narrow the window.

1   Loud is not better     Whole Mix, Window off, Stereo
Compare Mix with Reference at full level (Match off), then decide how much of
the improvement you still hear when the extra loudness goes away (Match on).

2   Bottom Octave          Window 20 to 80 Hz, Stereo
Listen for the gaps between the kick drum and the changing bass notes.

3   Low Mids               Window 200 to 500 Hz, Stereo
Hear how the wooden thump of the guitar can hide the tune of the voice.

4   Presence and air       a) Window 2000 to 6000 Hz, b) 6000 to 20000 Hz, Stereo
First follow the start of each wordless note, then listen for the breath,
the pick on the strings and the little metal ticks from the drum kit.

5   Mono Check             Window off, Mono
With both speakers playing the same thing, listen for a change in the weight
of the bass compared with the first group.

6   Sides Only             Window off, Side
Listen for what differs between the speakers, especially the bass in the mix
and the two guitar takes in the reference.

7   Small Speaker          Window 150 to 6000 Hz, Mono
Follow the tune once the deep bass and the very top have gone.

WHAT YOU HEARD

LUFS measures loudness over the whole passage. A less negative number is louder.
A dB is a step in level. Crest is how far the peaks stand above the loudness.
Width compares what differs between the speakers with what they share.
A more negative width means more of the sound sits in the middle.

Whole Mix                         Mix     Reference before Match
)";
    const auto row = [&](const std::string& label, double left, double right) {
        guide << std::left << std::setw(29) << label << std::right << std::setw(8) << number(left,1)
              << std::setw(12) << number(right,1) << '\n';
    };
    row("Loudness (LUFS)",a.loudness,b.loudness);
    row("Crest (dB)",a.crest,b.crest);
    row("Width (dB)",a.width,b.width);
    row("Width below 150 Hz (dB)",a.lowWidth,b.lowWidth);
    guide << "\nAverage level by window after Match, measured over all eight seconds.\n"
             "A plus means the reference has more sound in that region.\n\n";
    for (int j : {1,2,3,4,5,6}) {
        const double change = db(rms(windowed(matched,j))/rms(windowed(mix,j)));
        guide << std::left << std::setw(29) << FX::presets[j].name << (change>=0 ? "+" : "") << number(change,1) << " dB\n";
    }
    guide.close();
    test(guide.good() && b.loudness-a.loudness>4 && b.crest<a.crest && b.lowWidth<a.lowWidth-10,
         "Guide, settings, measured table and audible differences in level, crest and bass width");
}


void boundaries() {
    // The irrational-looking ratio takes the interpolated phase path.
    // Also cover both extremes of the file-rate range.
    for (auto [input,output] : {std::pair{44117,48000},{384000,8000},{8000,192000}}) {
        const double f = .44*std::min(input,output);
        const auto src = wave(input,input,f,1);
        const auto c = FX::make(src.left,{},input,float(output));
        double error = 0;
        for (int i = output/8; i < 7*output/8; ++i)
            error += square(c->left[i]-std::cos(turn*f*i/output));
        const double residual = db(std::sqrt(error/(.375*output)));
        test(c->size()==size_t(output) && residual< -100,std::to_string(input)+" -> "+std::to_string(output)+
             " Hz near the passband limit, residual "+number(residual,1)+" dB");
    }

    FX fx;
    auto c = wave(6*sr,sr,FX::frequency(67));
    std::fill(c.left.begin()+2*sr,c.left.begin()+4*sr,0);
    c.right = c.left;
    const auto ref = FX::make(c.left,{},sr,sr);
    fx.offer(0,ref.get());
    fx.prepare(sr);
    fx.update(listen(0,true));
    const auto& v = fx.view;
    for (int i = 0; i < 2*sr; ++i) fx.process(both(c.left[i]*.5f));
    const float avg = v.mixAverage[67], elapsed = v.averaged, before = v.mixMeter.integrated;
    for (int i = 2*sr; i < 4*sr; ++i) fx.process({});
    test(v.mixAverage[67]==avg && v.averaged==elapsed && v.mixMeter.integrated==before && v.mix[67]==-120,
         "A two-second rest freezes the averages, clock and integrated reading while the live signal vanishes");
    for (int i = 4*sr; i < 6*sr; ++i) fx.process(both(c.left[i]*.5f));
    double error = 0;
    for (size_t j = 12; j <= 115; ++j) {
        const double expected = std::max(-120.,double(ref->whole.spectrum[j])+v.matched.load());
        error = std::max(error,std::abs(v.referenceAverage[j]-expected));
    }
    test(error<1 && std::abs(v.referenceMeter.integrated-ref->whole.loudness)<.05,
         "Programme resumes across silence, gated loudness and long spectrum agree with offline analysis");

    // A one-sample selection has no discontinuity once it has faded in.
    fx.event({FX::loopFrom,0,500});
    fx.event({FX::loopTo,0,501});
    fx.update(listen());
    Frame last;
    for (int i = 0; i < sr/10; ++i) last = fx.process({});
    test(v.position[0]==500 && same(last,read(*ref,500)),"One-sample loop reaches its sample without a permanent fade");

    auto loaded = wave(sr,sr,0,.1f);
    fx.offer(1,&loaded);
    fx.update(flat);
    fx.prepare(44100);
    test(!v.held[0] && !v.held[1] && !v.moving,"A sample-rate change retires incompatible clips");

    // At low rates the top of the picture is above Nyquist. Check
    // individual centres in the bottom, middle and top analysis layers.
    for (int rate : {22050,44100,48000,96000,192000}) {
        double worst = 0;
        for (size_t j : {0,16,39,63,91,114}) {
            if (FX::frequency(j)>.45*rate) continue;
            const auto sine = wave(4*rate,rate,FX::frequency(j));
            const auto a = FX::analyse(sine,0,sine.size());
            worst = std::max(worst,std::abs(double(a.spectrum[j])+20));
        }
        test(worst<1.5,std::to_string(rate)+" Hz, six spectrum centres from 20 Hz up, worst sine error "+number(worst)+" dB");
    }
}


void returns() {
    FX fx;
    auto c = wave(sr,sr,997,.15f);
    fx.offer(0,&c);
    fx.prepare(sr);
    fx.update(listen(3));
    for (int i = 0; i < sr/2; ++i) fx.process({});
    auto p = listen(2);
    p[FX::image] = FX::side;
    fx.update(p,{120,true,true});
    const Frame dry {-.57f,.36f};
    bool clean = true;
    for (int i = 0; i < 128; ++i) clean &= same(dry,fx.process(dry));
    fx.update(flat);
    test(clean && same(dry,fx.process(dry)) && !fx.view.altered && !fx.view.guarded,
         "Returning from an offline bounce to Mix is a wire from sample one");
    fx.reset();
    fx.update(listen());
    bool exact = true;
    for (int i = 0; i < 2*sr; ++i) {
        const auto y = fx.process(dry);
        if (i>=sr/100) exact &= same(y,read(c,i%sr));
    }
    test(exact,"A seamless one-second loop passes its non-zero join unchanged");

    fx.reset();
    p = listen(0,true);
    p[FX::run] = FX::always;
    fx.update(p);
    for (int i = 0; i < 7*sr; ++i) fx.process(both((i<4*sr ? .2f : .02f)*tone(i)));
    const float prior = fx.view.matched;
    const auto at = fx.view.position[0].load();
    fx.update(p,{120,false});
    for (int i = 0; i < sr/2; ++i) fx.process(both(.4f*tone(i)));
    test(fx.view.moving && fx.view.matched==prior && fx.view.position[0]==at+sr/2,
         "Always keeps playing with a stopped host but holds the acquired Match gain");
    fx.reset();
    fx.update(flat);
    for (int i = 0; i < 7*sr; ++i) fx.process(both((i<4*sr ? .2f : .02f)*tone(i)));
    const auto& m = fx.view.mixMeter;
    test(std::abs(m.loudness-db(.02))<.1 && std::abs(m.integrated-db(.2))<.3 && std::abs(m.peak-db(.2))<.01,
         "Short-term reads only the last three seconds, gated programme and peak retain the louder first section");
}

} // namespace
int main(int argc, char** argv) {
    if (!options(argc,argv)) return 2;
    std::cout << std::unitbuf;
    wire();
    speed();
    converter();
    analysis();
    meters();
    boundaries();
    returns();
    decks();
    matching();
    images();
    switches();
    curves();
    sweeps();
    stress();
    presets();
    if (!destination.empty()) demos();
    return result();
}
