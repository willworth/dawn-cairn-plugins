#include "Burnglass.h"

namespace burnglass {
using namespace dawn;

namespace {
using B = Burnglass;
using std::numbers::pi;
double gain(double db) noexcept { return std::exp2(db/6.020599913279624); }
double flush(double x) noexcept { return std::abs(x) < 1.e-25 ? 0. : x; }
float level(double energy) noexcept { return static_cast<float>(10*std::log10(std::max(1.e-9,energy))); }

// Elliptic half-band coefficients, Valenzuela and Constantinides. Transition
// widths .018, .22 and .36 of the respective higher sampling rates. Alternating
// entries go to opposite legs. The final fold needs the sharpest filter.
constexpr std::array<double,11> outer {
    .033572969830123, .125767054477820, .255323991427981, .397779131519002, .533679825465230,
    .651909673856582, .748843044741197, .825788769120031, .886578569317408, .936011070471360, .979153569126732
};
constexpr std::array<double,5> middle {
    .031078935181195, .123225816833293, .275313812007933, .492467622169299, .797448680748795
};
constexpr std::array<double,4> inner {
    .034114690965895, .142884698811454, .350204029987393, .716264753437188
};

// All four laws have slope one through zero. A little lift in the shoulder
// lets the body of a note get louder while the tips are being rounded off.
// Return the difference only, so the clean term need never enter a filter.
inline double bend(size_t family, double x, double strength, double bias) noexcept {
    const double u = x*strength;
    const double t = u*u;
    switch (family) {
        case B::tube: {
            const double a = .105*t;
            const double even = .32*bias*u/(1+a);
            return x*((1+.74*a/(.20+a))/std::sqrt(1+a)-1+even);
        }
        case B::tape: {
            const double a = .245*t;
            return x*((1+.21*a/(.28+a))/std::sqrt(1+a)-1);
        }
        case B::transformer: return x*(1/std::sqrt(1+.22*t)-1);
        case B::clip: {
            const double a = .89*t;
            return x*((1+.32*a/(1+a))/std::sqrt(std::sqrt(1+a*a))-1);
        }
        default: return 0;
    }
}
} // namespace

float Burnglass::curve(const Settings& p, float x) noexcept {
    const auto value = [&](size_t i) { return controls[i].clamp(p[i],presets[0].values[i]); };
    const auto v = safeInput(x);
    return static_cast<float>(v+bend(static_cast<size_t>(value(type)),v,gain(value(drive))-1,value(bias)));
}

void Burnglass::Ramp::set(double target, int samples) noexcept {
    if (samples && std::abs(target-goal) <= 0) return;
    goal = target;
    left = samples;
    if (samples) step = (goal-value)/samples;
    else { value = goal; cached = gain(value); }
}

inline double Burnglass::Ramp::tick() noexcept {
    if (left) value = --left ? value+step : goal;
    return value;
}

inline double Burnglass::Ramp::db() noexcept {
    if (left) cached = gain(tick());
    return cached;
}

template<size_t N> void Burnglass::Half<N>::clearTiny() noexcept {
    for (auto* leg : {&up,&down})
        for (auto& v : *leg) v = {flush(v.l),flush(v.r)};
}

// Trapezoidal one-pole. H(s) = (a s + w)/(s + a w) and H(s,1/a)
// are exact inverses, also after the bilinear transform.
inline Burnglass::Stereo Burnglass::Pole::low(Stereo x, double k) noexcept {
    const auto step = (x-z)*k;
    const auto y = z+step;
    z = y+step;
    return y;
}

inline Burnglass::Stereo Burnglass::Pole::tilt(Stereo x, double w, double a) noexcept {
    return x*a+low(x,w*a/(1+w*a))*(1/a-a);
}

void Burnglass::prepare(float sampleRate) {
    rate = std::clamp(clean(sampleRate,48000.f),8000.f,384000.f);
    interval = static_cast<int>(std::lround(.01*rate));
    fade = static_cast<int>(std::lround(.012*rate));
    period = static_cast<int>(std::lround(.1*rate));
    waveStep = 2*rate/(toneHz*View::samples);
    slew = 3./rate;
    matchStep = -std::expm1(-1./(.85*rate));
    const auto corner = [&](double hz) {
        const double w = std::tan(pi*std::min(.41,hz/rate));
        return w/(1+w);
    };
    pivot = std::tan(pi*700/rate);
    low = corner(380);
    bass = corner(125);
    high = corner(4100);
    blockDC = corner(5);
    average = -std::expm1(-1./(.0003*rate));
    envelope = -std::expm1(-1./(.025*rate));
    reset();
}

void Burnglass::reset() noexcept {
    initial = true;
    first = {};
    second = {};
    third = {};
    pre = post = core = head = treble = dc = {};
    families = {};
    monitor = {};
    push = colour = balance = blend = trim = automatic = engaged = oscillator = {};
    fast = slow = envelopePower = {};
    phase = power = reach = 0;
    heat = {};
    view.stageIn.store(0);
    view.stageOut.store(0);
    peaks = {};
    peakDry = peakWet = last = 0;
    waveCount = -1;
    lane = wait = index = 0;
    energy = offset = 0;
    re = im = {};
    view.wave.push({});
    for (auto& h : view.harmonics) h.store(-120);
    view.thd.store(0);
    view.reach.store(0);
    view.typical.store(0);
    view.peakIn.store(0);
    view.peakOut.store(0);
    view.loudnessWet.store(-90);
    cursor = filled = 0;
    active = elapsed = 0;
    bucket = total = moment = {};
    block = available = 0;
    audible = false;
    matching = wanted = 0;
    view.matched.store(0);
    view.loudnessIn.store(-90);
    view.loudnessOut.store(-90);
    spectrum.prepare(rate,view);

    // K weighting at the session rate. The RLB numerator is deliberately
    // unnormalised. Meter the actual output separately as Match moves.
    const double g = std::tan(pi*1681.974450955533/rate);
    const double k = std::tan(pi*38.13547087602444/rate);
    const double shelfDamp = g/.7071752369554196, cutDamp = k/.5003270373238773;
    const double s = 1/(1+shelfDamp+g*g), t = 1/(1+cutDamp+k*k);
    const double h = gain(3.999843853973347), m = std::pow(h,.4996667741545416);
    for (auto& path : meter) {
        path.shelf = {s*(h+m*shelfDamp+g*g),2*s*(g*g-h),s*(h-m*shelfDamp+g*g),
                      2*s*(g*g-1),s*(1-shelfDamp+g*g)};
        path.cut = {1,-2,1,2*t*(k*k-1),t*(1-cutDamp+k*k)};
    }
}

void Burnglass::update(const Settings& p, Transport) noexcept {
    const auto v = [&](size_t i) { return controls[i].clamp(p[i],presets[0].values[i]); };
    const int ramp = initial ? 0 : fade;
    for (size_t i = 0; i < families.size(); ++i)
        families[i].set(i == static_cast<size_t>(v(type)) ? 1 : 0,ramp);
    for (size_t i = 0; i < monitor.size(); ++i)
        monitor[i].set(i == static_cast<size_t>(v(listen)) ? 1 : 0,ramp);
    push.set(v(drive),ramp);
    balance.set(v(focus),ramp);
    colour.set(v(bias),ramp);
    blend.set(v(mix),ramp);
    if (oscillator.goal < .5 && v(source) > .5f) {
        view.thd.store(0);
        for (auto& h : view.harmonics) h.store(-120);
    }
    oscillator.set(v(source),ramp);
    automatic.set(v(match),ramp);
    trim.set(v(match) > 0 || std::abs(v(output)) < .005f ? 0 : v(output),ramp);
    engaged.set(v(drive) > 0 && v(mix) > 0 ? 1 : 0,ramp);
    initial = false;
}

inline Burnglass::Stereo Burnglass::Weight::Biquad::tick(Stereo x) noexcept {
    const auto y = x*b0+z1;
    z1 = x*b1-y*a1+z2;
    z2 = x*b2-y*a2;
    return y;
}

inline double Burnglass::Weight::power(Stereo x) noexcept {
    const auto y = cut.tick(shelf.tick(x));
    return .5*(y.l*y.l+y.r*y.r);
}

void Burnglass::measure(Stereo dry, Stereo wet, Stereo out) noexcept {
    bucket[0] += meter[0].power(dry);
    bucket[1] += meter[1].power(wet);
    bucket[2] += meter[2].power(out);
    if (++elapsed < interval) return;
    elapsed = 0;
    for (auto& path : meter)
        for (auto* filter : {&path.shelf,&path.cut}) {
            auto& x = filter->z1;
            auto& y = filter->z2;
            x = {flush(x.l),flush(x.r)};
            y = {flush(y.l),flush(y.r)};
        }
    audible = bucket[0] > interval*1.1725e-6; // -60 LUFS
    if (audible && active < 40) ++active;
    for (size_t i = 0; i < total.size(); ++i) {
        total[i] += bucket[i] - (filled == history.size() ? history[cursor][i] : 0.);
        moment[i] += bucket[i] - (filled >= 40 ? history[(cursor+260)%history.size()][i] : 0.);
    }
    history[cursor] = bucket;
    bucket = {};
    cursor = (cursor+1)%history.size();
    filled = std::min(history.size(),filled+1);
    const double n = static_cast<double>(filled)*interval;
    const float dryDb = level(total[0]/n);
    view.loudnessIn.store(dryDb-.691f,std::memory_order_relaxed);
    view.loudnessWet.store(level(total[1]/n)-.691f,std::memory_order_relaxed);
    view.loudnessOut.store(level(total[2]/n)-.691f,std::memory_order_relaxed);
    // Very quiet gaps in a groove can fall below the relative BS.1770
    // gate on just one side of the bend. Keep the actual three-second
    // meters ungated, but account for that gate when matching the two.
    if (filled < 40 || cursor%10) return;
    blocks[block] = moment;
    block = (block+1)%blocks.size();
    available = std::min(blocks.size(),available+1);
    if (active < 40 || total[0] < n*1.1725e-6) return;
    const auto programme = [&](size_t i) {
        const auto mean = [&](double threshold) {
            double sum = 0;
            int used = 0;
            for (size_t j = 0; j < available; ++j)
                if (blocks[j][i] > threshold) { sum += blocks[j][i]; ++used; }
            return sum/std::max(1,used);
        };
        const double floor = 1.1725e-7*40*interval;
        return level(mean(std::max(floor,.1*mean(floor))));
    };
    // Split the difference in dB. This minimises the larger of the two
    // errors when the continuous and the gated readings disagree.
    const double shortTerm = dryDb-level(total[1]/n);
    wanted = std::clamp(.5*(shortTerm+programme(0)-programme(1)),-24.,24.);
}

Burnglass::Stereo Burnglass::stage(Stereo x) noexcept {
    const double tilt = balance.db();
    const double strength = push.db()-1;
    const double asymmetry = colour.tick();
    const auto full = pre.tilt(x,pivot,tilt);
    const auto bottom = core.low(full,low);
    size_t chosen = 0;
    for (size_t i = 0; i < families.size(); ++i)
        if (families[i].tick() > 0) chosen = i;
    const auto signal = full+(bottom-full)*families[transformer].value;
    reach = std::max({reach,std::abs(signal.l),std::abs(signal.r)});
    power += .5*(signal.l*signal.l+signal.r*signal.r);

    Stereo two[2], four[4], eight[8];
    first.expand(signal,outer,two);
    for (size_t i = 0; i < 2; ++i) second.expand(two[i],middle,four+2*i);
    for (size_t i = 0; i < 4; ++i) third.expand(four[i],inner,eight+2*i);

    const auto product = [](Stereo a, Stereo b) { return Stereo{a.l*b.l,a.r*b.r}; };
    // Separate the part that behaves like a gain from the new overtones.
    // Send it straight through, so a delayed negative copy of the input
    // cannot fight the dry signal when a loud peak is flattened. Estimate
    // that gain on a smoothed level, keeping audio-rate products out of it.
    fast = fast+(product(signal,signal)-fast)*average;
    slow = slow+(fast-slow)*average;
    envelopePower = envelopePower+(slow-envelopePower)*average;
    const double depth = strength*strength*(.055*families[tube].value+.28*families[tape].value
                                            +.21*families[transformer].value+1.35*families[clip].value);
    const auto fraction = [depth](double v) { return 1/(1+v*depth)-1; };
    const Stereo k {fraction(envelopePower.l),fraction(envelopePower.r)};
    const auto probe = eight[0].l;
    const auto run = [&](size_t i) {
        for (auto& v : eight)
            v = Stereo{bend(i,v.l,strength,asymmetry),bend(i,v.r,strength,asymmetry)}-product(v,k);
    };
    if (families[chosen].value < 1) {
        for (auto& v : eight) {
            Stereo result;
            for (size_t i = 0; i <= chosen; ++i)
                if (families[i].value > 0) {
                    const Stereo d {bend(i,v.l,strength,asymmetry),bend(i,v.r,strength,asymmetry)};
                    result = result+d*families[i].value;
                }
            v = result-product(v,k);
        }
    } else {
        switch (chosen) {
            case tube: run(tube); break;
            case tape: run(tape); break;
            case transformer: run(transformer); break;
            default: run(clip); break;
        }
    }
    if (elapsed+1 == interval) {
        view.stageIn.store(static_cast<float>(probe));
        view.stageOut.store(static_cast<float>(probe*(1+k.l)+eight[0].l));
    }
    for (size_t i = 0; i < 4; ++i) four[i] = third.reduce(eight+2*i,inner);
    for (size_t i = 0; i < 2; ++i) two[i] = second.reduce(four+2*i,middle);
    const auto change = first.reduce(two,outer);
    const auto difference = post.tilt(change+product(signal,k),pivot,1/tilt);
    // Keep DC out of the uneven stage, without high-passing the dry bass.
    const auto shifted = difference-dc.low(difference,blockDC);
    const auto wet = x+shifted;
    const auto body = head.low(wet,bass);
    const auto edge = wet-treble.low(wet,high);
    heat = heat+(product(full,full)*(strength*strength)-heat)*envelope;
    if (families[tape].value <= 0) return shifted;
    const auto warmth = [&](double v) { return families[tape].value*v/(.225+v); };
    return shifted+product(body*.16-edge*.54,{warmth(heat.l),warmth(heat.r)});
}

// Project the test signal onto the first eight exact harmonics. Total
// distortion comes from the remaining AC energy after removing the first,
// including partials too high to have a bar. No FFT bin rounding.
void Burnglass::analyse(double x) noexcept {
    if (oscillator.value < 1) {
        if (index) {
            re = im = {};
            energy = offset = 0;
            index = 0;
        }
        return;
    }
    const double c = std::cos(phase), s = std::sin(phase);
    double a = c, b = s;
    for (size_t i = 0; i < re.size(); ++i) {
        re[i] += x*a;
        im[i] += x*b;
        const double next = a*c-b*s;
        b = a*s+b*c;
        a = next;
    }
    energy += x*x;
    offset += x;
    if (++index < period) return;
    const auto powerAt = [&](size_t i) { return re[i]*re[i]+im[i]*im[i]; };
    const auto fundamental = std::max(1.e-18,powerAt(0));
    for (size_t i = 1; i < re.size(); ++i)
        view.harmonics[i-1].store(static_cast<float>(10*std::log10(std::max(1.e-12,powerAt(i)/fundamental))));
    const double excess = .5*(energy*period-offset*offset)/fundamental-1;
    view.thd.store(static_cast<float>(100*std::sqrt(std::max(0.,excess))));
    re = im = {};
    energy = offset = 0;
    index = 0;
}

void Burnglass::observe(Frame dry, Frame wet) noexcept {
    peakDry = std::max(peakDry,dry.peak());
    peakWet = std::max(peakWet,wet.peak());
    // Hold a short, triggered trace, choosing one channel so an anti-phase
    // pair never disappears. Force a new sweep even without a zero crossing.
    const float sample = lane ? dry.r : dry.l;
    if (waveCount < 0 && --wait <= 0 && ((last <= 0 && sample > 0) || wait < -interval*3)) {
        waveCount = 0;
        waveAt = 0;
    }
    last = sample;
    if (waveCount >= 0) {
        while (waveAt <= 0 && waveCount < static_cast<int>(View::samples)) {
            const auto i = static_cast<size_t>(waveCount++)*2;
            wave[i] = sample;
            wave[i+1] = lane ? wet.r : wet.l;
            waveAt += waveStep;
        }
        waveAt -= 1;
        if (waveCount == static_cast<int>(View::samples)) {
            view.wave.push(wave);
            waveCount = -1;
            wait = interval*4;
            lane = std::abs(dry.r) > std::abs(dry.l) ? 1 : 0;
        }
    }
    if (elapsed+1 < interval) return;
    peaks[cursor%peaks.size()] = {peakDry,peakWet};
    for (auto p : peaks) {
        peakDry = std::max(peakDry,p[0]);
        peakWet = std::max(peakWet,p[1]);
    }
    view.peakIn.store(peakDry);
    view.peakOut.store(peakWet);
    view.reach.store(static_cast<float>(reach));
    view.typical.store(static_cast<float>(std::sqrt(power/interval)));
    peakDry = peakWet = 0;
    power = reach = 0;
    first.clearTiny();
    second.clearTiny();
    third.clearTiny();
    for (auto* pole : {&pre,&post,&core,&head,&treble,&dc})
        pole->z = {flush(pole->z.l),flush(pole->z.r)};
    for (auto* f : {&fast,&slow,&envelopePower})
        *f = {flush(f->l),flush(f->r)};
    heat = {flush(heat.l),flush(heat.r)};
}

Frame Burnglass::process(Frame in) noexcept {
    in = in.checked();
    if (const double f = oscillator.tick(); f > 0) {
        const auto v = static_cast<float>(amplitude*std::sin(phase));
        in = f >= 1 ? Frame{v,v} : Frame{lerp(in.l,v,float(f)),lerp(in.r,v,float(f))};
    }
    const Stereo dry {in.l,in.r};
    const auto difference = stage(dry);
    const auto activeMix = engaged.tick();
    const auto share = blend.tick()*activeMix;
    const auto wet = share > 0 ? dry+difference*share : dry;
    if (audible && in.peak() > 0)
        matching = flush(matching+std::clamp((wanted-matching)*matchStep,-slew,slew));
    const double fraction = automatic.tick(), matched = fraction*matching*activeMix;
    view.matched.store(static_cast<float>(matched),std::memory_order_relaxed);
    // Ramp both contributions in dB. A handover at the same gain
    // stays level throughout, even with a different old manual trim.
    const auto out = wet*gain(trim.tick()+matched);
    const auto processed = wet.frame();
    observe(in,processed);
    measure(dry,wet,out);
    spectrum.tick(in,processed,view);
    analyse(wet.l);
    phase += (2*pi*toneHz)/rate;
    if (phase >= 2*pi) phase -= 2*pi;
    const Frame delta {processed.l-in.l,processed.r-in.r};
    for (auto& r : monitor) r.tick();
    if (monitor[hearOutput].value >= 1) return out.frame();
    if (monitor[hearDry].value >= 1) return in;
    if (monitor[hearDelta].value >= 1) return delta;
    return (out*monitor[hearOutput].value+dry*monitor[hearDry].value
            +Stereo{delta.l,delta.r}*monitor[hearDelta].value).frame();
}

} // namespace burnglass
