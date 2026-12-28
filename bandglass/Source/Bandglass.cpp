#include "Bandglass.h"
#include <complex>

namespace bandglass {
using namespace dawn;

namespace {
using B = Bandglass;
using std::numbers::pi;
constexpr std::array<size_t,B::bands> frequency {
    B::lowCut,B::lowShelf,B::lowFreq,B::midFreq,B::highFreq,B::highShelf,B::highCut
};
bool cut(B::Band b) noexcept { return b == B::cutLow || b == B::cutHigh; }
bool shelf(B::Band b) noexcept { return b == B::shelfLow || b == B::shelfHigh; }
double square(double x) noexcept { return x*x; }
double gain(double db) noexcept { return std::exp2(db/6.020599913279624); }
double flush(double x) noexcept { return std::abs(x) < 1.e-25 ? 0. : x; }
float level(double energy) noexcept { return static_cast<float>(10*std::log10(std::max(1.e-9,energy))); }

float value(const B::Settings& p, size_t i) noexcept {
    return B::controls[i].clamp(p[i],B::presets.front().values[i]);
}

float curve(B::Shape s, B::Band b, float hz) noexcept {
    if (!s.active) return 0;
    const double r = std::max(.0001,static_cast<double>(hz))/s.hz;
    if (cut(b)) {
        const double x = square(square(b == B::cutLow ? 1/r : r));
        return -level(1 + (s.q > 12 ? x*x : x));
    }
    const double a = gain(.5*s.gainDb);
    if (shelf(b)) {
        const double x = square(b == B::shelfLow ? r : 1/r), y = x/square(s.q);
        return level((square(a-x)+a*y)/(square(1/a-x)+y/a));
    }
    const double x = square((r-1/r)*s.q);
    return level((x+a*a)/(x+1/(a*a)));
}

// In the ordinary bilinear filter the frequency variable is tan(w), w = pi*f/fs.
// Replace its square x by R(x) ~= atan(sqrt(x))^2. Rational interpolation of
// R(x)/x at zero and five Chebyshev points in log(1+x), from 0 to log(47).
// The frequency error is under 0.020% through 20 kHz at 44.1 kHz. Factoring
// the squared magnitude gives a minimum-phase cascade, with no audio delay.
constexpr double a = .4952320318899872, b = .02263880596918584;
constexpr double c = 1.1616348434991013, d = .28934325583567255, e = .009851542617160614;

double warped(double f) noexcept {
    // On low-rate sessions, keep an out-of-band centre beyond the
    // audible range. Only the skirt of that band should reach the audio.
    if (f >= .455) return pi*f;
    const double x = square(std::tan(pi*f));
    return std::sqrt(x*(1+x*(a+x*b))/(1+x*(c+x*(d+x*e))));
}

using Complex = std::complex<double>;
using Roots = std::array<Complex,3>;

// Solve R(x) = z for one analogue root. Cardano's larger cube root avoids
// cancellation. One Newton correction recovers the small bass root accurately.
Roots roots(Complex z) noexcept {
    const Complex scale = 1./(b-e*z);
    const Complex p = (a-d*z)*scale, q = (1.-c*z)*scale, r = -z*scale;
    const Complex h = (p*p-3.*q)/9., k = p*q/6.-p*p*p/27.-.5*r;
    const Complex t = std::sqrt(k*k-h*h*h);
    const Complex v = std::pow(std::norm(k+t) > std::norm(k-t) ? k+t : k-t,1./3.);
    Roots out;
    constexpr Complex u {-.5,.866025403784438647};
    size_t i = 0;
    for (Complex w : {v,v*u,v*std::conj(u)}) {
        auto x = w+h/w-p/3.;
        const Complex derivative = (3.*x+2.*p)*x+q;
        if (std::norm(derivative) > 1.e-16) x -= (((x+p)*x+q)*x+r)/derivative;
        out[i++] = x;
    }
    std::sort(out.begin(),out.end(),[](Complex l, Complex right) { return l.real() > right.real(); });
    return out;
}

// Stable spectral factors, written 1 + linear*s + quadratic*s^2. The
// three factors of the numerator and denominator of R are fixed.
using Factor = std::array<double,2>;
using Factors = std::array<Factor,3>;
Factor pair(double left, double right) noexcept { return {1/left+1/right,1/(left*right)}; }
constexpr double z1 = 1.5002854639015186, z2 = 4.429955257806606;
constexpr double p0 = 1.1005375887996438, p1 = 1.8391704300751701, p2 = 4.977611802808007;

// The real parts of two roots can cross on a high shelf. Sorting by
// frequency alone would swap their states mid-drag. Continue each factor
// along the shortest path from its previous position instead.
void align(Factors& next, const Factors& previous) noexcept {
    double cost[3][3];
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j) {
            const auto [l,q] = previous[i];
            const auto [m,r] = next[j];
            cost[i][j] = square((l-m)/(l+m))+square((q-r)/(q+r));
        }
    Factors closest = next;
    double best = cost[0][0]+cost[1][1]+cost[2][2];
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j) {
            if (i == j) continue;
            const size_t k = 3-i-j;
            const double move = cost[0][i]+cost[1][j]+cost[2][k];
            if (move < best) { closest = {next[i],next[j],next[k]}; best = move; }
        }
    next = closest;
}

Factors factors(double centre, double damping) noexcept {
    const double h = damping*.5;
    Factors out;
    if (h <= 1) {
        const Complex pole = centre*Complex{h,std::sqrt(1-h*h)};
        const auto x = roots(-pole*pole);
        for (size_t i = 0; i < 3; ++i) {
            const Complex inverse = 1./std::sqrt(-x[i]);
            out[i] = {2*std::abs(inverse.real()), std::norm(inverse)};
        }
    } else {
        const double k = h+std::sqrt(h*h-1);
        const auto x = roots(-square(centre/k)), y = roots(-square(centre*k));
        for (size_t i = 0; i < 3; ++i)
            out[i] = pair(std::sqrt(-x[i].real()),std::sqrt(-y[i].real()));
    }
    return out;
}

} // namespace

Bandglass::Shape Bandglass::shape(const Settings& p, Band job) noexcept {
    if (job >= bands) return {};
    const auto index = frequency[job];
    const float f = value(p,index);
    if (cut(job))
        return {f,0,value(p,slope) > 0 ? 24.f : 12.f,job == cutLow ? f > 20 : f < 20000};
    const auto family = static_cast<Type>(static_cast<int>(value(p,type)));
    const float db = value(p,index+1);
    float q = 0;
    if (shelf(job)) q = family == clean ? .70710678f : family == console ? .89f : 1.08f;
    else {
        q = value(p,index+2);
        if (family == console) q = std::min(24.f,q*(.50f+.15f*std::abs(db)));
        if (family == passive) q = (db < 0 ? 1.2f : .88f)*q/(.55f+q);
    }
    // A host stores 0 dB as a few ten-millionths, which must still count as nothing in circuit.
    return {f,db,q,value(p,lowShelfOn+static_cast<size_t>(job)-1) > 0 && std::abs(db) >= .005f};
}

float Bandglass::band(const Settings& p, Band job, float hz) noexcept { return curve(shape(p,job),job,hz); }
float Bandglass::response(const Settings& p, float hz) noexcept {
    float sum = 0;
    for (size_t i = 0; i < bands; ++i) sum += band(p,static_cast<Band>(i),hz);
    return sum;
}
float Bandglass::hidden(float centre, float db, float hz) noexcept {
    return curve({centre,db,quizQ,true},bellMid,hz);
}

void Bandglass::Path::request(Shape next, bool first, int samples) noexcept {
    const bool starting = !goal.active && next.active && (first || mix <= 0);
    if (first || next.active != goal.active) {
        fading = first ? 0 : samples;
        if (first) mix = next.active ? 1 : 0;
        else increment = ((next.active ? 1. : 0.)-mix)/samples;
        if (starting) {
            filters = {};
            length = 0;
            moving = 0;
        }
    }
    if (!next.active) {
        goal.active = false;
        return;
    }
    dirty |= !goal.active || std::abs(next.hz-goal.hz)+std::abs(next.gainDb-goal.gainDb)
                            +std::abs(next.q-goal.q) > 0;
    goal = next;
}

void Bandglass::Path::tune(Band job, bool soloing, double rateHz, int samples, double step) noexcept {
    if (!dirty || !goal.active) return;
    const bool start = !length;
    dirty = false;
    auto follow = [&](float old, float target, bool logarithmic) {
        if (start || std::abs(old-target) < 2.e-6f*std::max(1.f,std::abs(target))) return target;
        dirty = true;
        return static_cast<float>(logarithmic ? old*std::pow(target/old,step) : old+step*(target-old));
    };
    current = {follow(current.hz,goal.hz,true),follow(current.gainDb,goal.gainDb,false),
               follow(current.q,goal.q,true),true};
    const double f = warped(current.hz/rateHz);
    const bool cutting = cut(job) || (soloing && shelf(job));
    const bool highpass = job == cutLow || job == shelfHigh;
    const double height = gain(.5*current.gainDb);
    const double steep = cut(job) ? std::clamp(current.q/12.-1,0.,1.) : 0.;
    const size_t groups = cut(job) && (steep > 0 || length > 3) ? 2 : 1;
    for (size_t group = 0; group < groups; ++group) {
        double dc = 1;
        Factors poles, zeros;
        if (cutting) {
            const double damping = group ? .7653668647301796 : std::lerp(std::numbers::sqrt2,1.8477590650225735,steep);
            poles = factors(f,damping);
            if (highpass) zeros = {Factor{0,1/(f*f)},pair(z1,z1),pair(z2,z2)};
            else zeros = {pair(p0,p0),pair(p1,p1),pair(p2,p2)};
        } else if (soloing) {
            poles = factors(f,1./current.q);
            zeros = {Factor{1/(f*current.q),1/(f*current.q*p0)},pair(z1,p1),pair(z2,p2)};
        } else if (shelf(job)) {
            const double ratio = job == shelfLow ? std::sqrt(height) : 1/std::sqrt(height);
            poles = factors(f/ratio,1./current.q);
            zeros = factors(f*ratio,1./current.q);
            if (job == shelfLow) dc = height*height;
        } else {
            poles = factors(f,1/(current.q*height));
            zeros = factors(f,height/current.q);
        }
        if (group*3 < length) {
            align(poles,priorPoles[group]);
            if (!cutting && !soloing) align(zeros,priorZeros[group]);
        }
        priorPoles[group] = poles;
        priorZeros[group] = zeros;
        for (size_t i = 0; i < 3; ++i) {
            const size_t at = group*3+i;
            const auto [l,q] = poles[i];
            const double g = 1/std::sqrt(q), damp = l*g, norm = 1/(1+g*(damp+g));
            const double n0 = i == 0 ? ((cutting ? highpass : soloing) ? 0 : dc) : 1;
            const double n1 = zeros[i][0]*(i ? 1 : dc);
            const double n2 = zeros[i][1]*(i ? 1 : dc);
            const double bp = g*norm*(n0+n1-g*(damp+g)*n2);
            const double direct = n2*g*g+g*bp;
            const double wet = group ? steep : 1;
            auto& target = end[at];
            target = {2*norm-1,2*g*norm,1-2*g*g*norm,1+wet*(direct-1),wet*bp,wet*(n0-direct)};
            auto& m = filters[at].m;
            if (start || at >= length) {
                m = target;
                if (!start) { m.direct = 1; m.bandpass = m.lowpass = 0; }
            }
            const double delta = 1./samples;
            filters[at].step = {(target.r-m.r)*delta,(target.t-m.t)*delta,(target.u-m.u)*delta,
                                (target.direct-m.direct)*delta,(target.bandpass-m.bandpass)*delta,
                                (target.lowpass-m.lowpass)*delta};
        }
    }
    length = groups*3;
    moving = start ? 0 : samples;
}

// A convex blend of contractive state transitions is itself contractive.
// Interpolate this matrix, not direct-form coefficients carrying yesterday's
// delay-line scale. The two states are always the same physical quantities.
inline Bandglass::Stereo Bandglass::Section::tick(Stereo x) noexcept {
    const Stereo y = x*m.direct + band*m.bandpass + low*m.lowpass;
    const Stereo move = x-low, v = band;
    band = v*m.r + move*m.t;
    low = x - move*m.u + v*m.t;
    return y;
}

inline void Bandglass::Section::advance() noexcept {
    m.r += step.r; m.t += step.t; m.u += step.u;
    m.direct += step.direct; m.bandpass += step.bandpass; m.lowpass += step.lowpass;
}

void Bandglass::Section::flush() noexcept {
    if (std::abs(band.l)+std::abs(low.l) < 1.e-25) band.l = low.l = 0;
    if (std::abs(band.r)+std::abs(low.r) < 1.e-25) band.r = low.r = 0;
}

inline Bandglass::Stereo Bandglass::Path::run(Stereo x) noexcept {
    if (!goal.active && !fading) return x;
    if (moving) {
        if (--moving) {
            for (size_t i = 0; i < length; ++i) filters[i].advance();
        } else {
            for (size_t i = 0; i < length; ++i) filters[i].m = end[i];
            if (length == 6 && current.q <= 12) length = 3;
        }
    }
    Stereo y = x;
    for (size_t i = 0; i < length; ++i) y = filters[i].tick(y);
    if (!fading) return y;
    mix = --fading ? mix+increment : (goal.active ? 1 : 0);
    return x+(y-x)*mix;
}

void Bandglass::Ramp::set(double target, int samples) noexcept {
    if (samples && std::abs(target-goal) <= 0) return;
    goal = target;
    left = samples;
    if (samples) step = (goal-value)/samples;
    else value = goal;
}

inline double Bandglass::Ramp::tick() noexcept {
    if (left) value = --left ? value+step : goal;
    return value;
}

void Bandglass::prepare(float sampleRate) {
    rate = std::clamp(dawn::clean(sampleRate,48000.f),8000.f,384000.f);
    interval = static_cast<int>(std::lround(.01*rate));
    fade = static_cast<int>(std::lround(.008*rate));
    stride = static_cast<int>(std::lround(rate/2400));
    glide = -std::expm1(-stride/(.005*rate));
    slew = 3./rate;
    matchStep = -std::expm1(-1./(.85*rate));
    // Nine shelves with interleaved poles and zeros, two octaves between
    // successive poles. A final small shelf compensates near Nyquist.
    double w = 2;
    for (size_t i = 0; i < 9; ++i) {
        noisePole[i] = std::exp(-w);
        noiseZero[i] = square(noisePole[i]);
        w *= .25;
    }
    noisePole[9] = -.22813139008652317;
    noiseZero[9] = -.3161226239159912;
    noiseGain = 18.59148377805797;
    for (size_t i = 0; i < noisePole.size(); ++i)
        noiseGain *= (1-noisePole[i])/(1-noiseZero[i]);
    reset();
}

void Bandglass::reset() noexcept {
    initial = true;
    eq = {};
    audition = {};
    question = {};
    settings = {};
    untilTune = selecting = 0;
    monitor = {};
    noise = trim = automatic = engaged = {};
    random = {};
    memory = {};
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

inline double Bandglass::pink() noexcept {
    double x = random.bipolar()*noiseGain;
    for (size_t i = 0; i < noisePole.size(); ++i) {
        const double y = x+memory[i];
        memory[i] = y*noisePole[i]-x*noiseZero[i];
        x = y;
    }
    return x;
}

// Removing the last band must also remove any remembered Match gain.
// Keep measuring, so a quick bypass comparison can recover the same level.
void Bandglass::checkFlat(int ramp) noexcept {
    const bool activeEQ = std::any_of(eq.begin(),eq.end(),[](const auto& path){ return path.goal.active; });
    engaged.set(activeEQ || question.goal.active ? 1 : 0,ramp);
}

void Bandglass::update(const Settings& values, Transport) noexcept {
    bool changed = initial;
    for (size_t i = 0; i < count; ++i) {
        const float next = value(values,i);
        changed |= std::abs(next-settings[i]) > 0;
        settings[i] = next;
    }
    if (!changed) return;
    const int ramp = initial ? 0 : fade;
    const auto selected = static_cast<size_t>(settings[solo]);
    const auto listening = selected ? 2+selected : static_cast<size_t>(settings[listen]);
    if (monitor[listening].goal < 1) selecting = ramp;
    for (size_t i = 0; i < monitor.size(); ++i) monitor[i].set(i == listening ? 1. : 0.,ramp);
    noise.set(settings[source],ramp);
    trim.set(settings[output],ramp);
    automatic.set(settings[match],ramp);
    for (size_t i = 0; i < bands; ++i) {
        auto s = shape(settings,static_cast<Band>(i));
        eq[i].request(s,initial,fade);
        if (i >= shelfLow && i <= shelfHigh) {
            s.gainDb = 0;
            s.active = selected == i;
            // The monitor already fades this path. Keep the old solo alive
            // until that fade ends, even when changing straight to another.
            if (s.active) audition[i-1].request(s,true,fade);
        }
    }
    for (auto& path : eq)
        if (!path.length && path.goal.active) untilTune = 0;
    if (selected && !audition[selected-1].length) untilTune = 0;
    checkFlat(ramp);
    initial = false;
}

void Bandglass::event(Event action) noexcept {
    if (action.kind != quiz) return;
    if (!question.length || !question.goal.active) untilTune = 0;
    question.request({static_cast<float>(std::clamp(action.a,20,20000)),
                      static_cast<float>(std::clamp(action.b,-180,180))*.1f,quizQ,action.b != 0},
                     false,fade);
    checkFlat(fade);
}

inline Bandglass::Stereo Bandglass::Weight::Biquad::tick(Stereo x) noexcept {
    const auto y = x*b0+z1;
    z1 = x*b1-y*a1+z2;
    z2 = x*b2-y*a2;
    return y;
}

inline double Bandglass::Weight::power(Stereo x) noexcept {
    const auto y = cut.tick(shelf.tick(x));
    return .5*(y.l*y.l+y.r*y.r);
}

void Bandglass::measure(Stereo dry, Stereo wet, Stereo out) noexcept {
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
    view.loudnessOut.store(level(total[2]/n)-.691f,std::memory_order_relaxed);
    // Very quiet gaps in a groove can fall below the relative BS.1770
    // gate on just one side of the EQ. Keep the actual three-second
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

Frame Bandglass::process(Frame in) noexcept {
    if (--untilTune <= 0) {
        untilTune = stride;
        auto tune = [&](Path& path, Band job, bool soloing) {
            if (path.dirty) path.tune(job,soloing,rate,stride,glide);
            if (path.goal.active || path.fading)
                for (size_t i = 0; i < path.length; ++i) path.filters[i].flush();
        };
        for (size_t i = 0; i < bands; ++i) tune(eq[i],static_cast<Band>(i),false);
        tune(question,bellMid,false);
        for (size_t i = 0; i < audition.size(); ++i) tune(audition[i],static_cast<Band>(i+1),true);
    }
    in = in.checked();
    // Keep the source running through switches, including its bass history.
    const auto v = static_cast<float>(pink());
    if (const double blend = noise.tick(); blend > 0) {
        in = blend >= 1 ? Frame{v,v} : Frame{lerp(in.l,v,static_cast<float>(blend)),lerp(in.r,v,static_cast<float>(blend))};
    }
    const Stereo dry {in.l,in.r};
    Stereo wet = dry;
    for (auto& path : eq) wet = path.run(wet);
    if (question.goal.active || question.fading) {
        const auto hiddenBand = question.run(dry);
        if (question.mix >= 1) wet = hiddenBand;
        else if (question.mix > 0) wet = hiddenBand+(wet-dry)*(1-question.mix);
    }
    if (audible && in.peak() > 0)
        matching = flush(matching+std::clamp((wanted-matching)*matchStep,-slew,slew));
    const double fraction = automatic.tick(), matched = fraction*matching*engaged.tick();
    view.matched.store(static_cast<float>(matched),std::memory_order_relaxed);
    const auto out = wet*gain((1-fraction)*trim.tick()+matched);
    measure(dry,wet,out);
    const auto equalised = wet.frame();
    spectrum.tick(in,equalised,view);
    const Frame delta {equalised.l-in.l,equalised.r-in.r};
    if (!selecting) {
        if (monitor[hearOutput].value >= 1) return out.frame();
        if (monitor[hearDry].value >= 1) return in;
        if (monitor[hearDelta].value >= 1) return delta;
    } else {
        for (auto& ramp : monitor) ramp.tick();
        --selecting;
    }
    Stereo sum = out*monitor[hearOutput].value + dry*monitor[hearDry].value
               + Stereo{delta.l,delta.r}*monitor[hearDelta].value;
    for (size_t i = 0; i < audition.size(); ++i) {
        const double weight = monitor[3+i].value;
        if (weight > 0) sum = sum+audition[i].run(dry)*weight;
        else audition[i].goal.active = false;
    }
    return sum.frame();
}
} // namespace bandglass
