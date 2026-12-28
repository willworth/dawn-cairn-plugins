#include "Sandglass.h"

namespace sandglass {
using namespace dawn;

namespace {
float sampleRateOf(float rate) noexcept { return std::clamp(clean(rate, 48000.f), 8000.f, 384000.f); }
float power(Frame x) noexcept { return .5f * (x.l*x.l + x.r*x.r); }
float level(double energy) noexcept { return 3.01029996f * std::log2(std::max(1.e-12f, static_cast<float>(energy))); }
double trim(double x) noexcept { return std::abs(x) < 1.e-24 ? 0. : x; }
} // namespace

float Sandglass::centre(float requested, float sampleRate) noexcept {
    return std::clamp(clean(requested, 6600.f), 2000.f, std::min(12000.f, .45f * sampleRateOf(sampleRate)));
}

void Sandglass::Band::tune(float centreHz, float amount, float rateHz) noexcept {
    const double w = 2. * std::numbers::pi * centreHz / rateHz;
    g = std::tan(.5 * w);
    // Compensate for compression of the top octave, within reason as we
    // approach Nyquist. The panel evaluates this same digital filter.
    k = (.18 + 1.28 * amount) * std::min(2., w / std::sin(w));
    scale = 1. / (1. + g*(g+k));
}

// Trapezoidal state variable filter. The integrator states retain their
// meaning while the centre moves. k normalises the peak to unity.
float Sandglass::Band::tick(float x, State& s) const noexcept {
    const double b = (s.first + g*(x - s.second)) * scale;
    s.first = trim(2.*b - s.first);
    s.second = trim(s.second + 2.*g*b);
    return static_cast<float>(k*b);
}

Sandglass::Curve Sandglass::response(const Settings& values, float hz, float sampleRate) noexcept {
    const auto get = [&](size_t i) { return controls[i].clamp(values[i], presets[0].values[i]); };
    const float fs = sampleRateOf(sampleRate);
    Band b;
    b.tune(centre(get(frequency), fs), get(width), fs);
    const double t = std::tan(std::numbers::pi * std::clamp(clean(hz), 0.f, fs*.5f) / fs);
    const double a = t*t - b.g*b.g, c = b.g * t * b.k;
    // For this bandpass Re(B) = |B|^2. The remainder 1-B is in
    // quadrature, so |1-B+gain*B|^2 = 1 + (gain^2-1)*|B|^2.
    const double fraction = c*c / (a*a + c*c);
    const double gain = dbGain(-get(range));
    return {level(fraction), get(mode) > .5f ? -get(range) : level(1. + (gain*gain-1.)*fraction)};
}

void Sandglass::prepare(float sampleRate) {
    rate = sampleRateOf(sampleRate);
    view.rate.store(rate);
    fade = static_cast<int>(std::lround(.007f * rate));
    average = coefficient(rate, .00027f);
    for (size_t i = 0; i < times.size(); ++i)
        steps[i] = {coefficient(rate, .001f*times[i].attackMs), coefficient(rate, .001f*times[i].releaseMs)};
    reset();
}

void Sandglass::reset() noexcept {
    params.prepare(rate, .008f);
    previous = {};
    filter = {};
    whole = selected = {};
    loss = blend = attack = release = 0;
    selecting = column = 0;
    weights = {};
    clock = 0;
    energy = {};
    verdict = margin = -120;
    peakLoss = 0;
    view.reductionNow.store(0);
    spectrum.prepare(rate, view);
    event({clear});
}

void Sandglass::event(Event action) noexcept {
    if (action.kind != clear) return;
    events = 0;
    skipPartial = column != 0;
    quiet = 0;
    eventPeak = maximum = 0;
    completed = 0;
    estimate = {};
    view.caught.store(0);
    view.deepest.store(0);
    view.typical.store(0);
    view.foundHz.store(0);
    view.spread.store(0);
    view.confidence.store(0);
}

void Sandglass::update(const Settings& values, Transport) noexcept {
    const bool first = params.initial;
    const auto prior = params.v[listen];
    params.set(values, controls, presets.front().values);
    const auto& p = params.v;
    if (first) {
        weights[static_cast<size_t>(p[listen])] = 1;
        blend = p[mode];
        const auto timing = steps[static_cast<size_t>(p[speed])];
        attack = timing.attack;
        release = timing.release;
    } else if (std::abs(p[listen]-prior) > .5f) selecting = fade;
}

float Sandglass::Power::tick(float value, float step) noexcept {
    follow(first, value, step);
    follow(second, first, step);
    if (second < 1.e-24f) first = second = 0;
    return second;
}

void Sandglass::find() noexcept {
    const auto [all, high, first, second] = spectrum.measurement();
    auto& e = estimate;
    // One vote per strong, concentrated frame, regardless of how loudly
    // it was sung. Do not follow a vowel, low room noise or diffuse air.
    const double share = high / std::max(all, 1.e-9);
    const double location = first / std::max(high, 1.e-15);
    const double variance = second/std::max(high, 1.e-15) - location*location;
    if (share > .48 && variance < .32) {
        const double weight = std::min(1., (share-.48)*4.);
        e.mass = .91*e.mass + weight;
        e.first = .91*e.first + weight*location;
        e.second = .91*e.second + weight*second/high;
        e.age = 0;
    } else if (e.mass > 0 && ++e.age > 120) {
        e.mass *= .95;
        e.first *= .95;
        e.second *= .95;
        if (e.mass < .01) e = {};
    }
    const double mean = e.mass > 0 ? e.first/e.mass : 0.;
    const double sigma = e.mass > 0 ? std::sqrt(std::max(0., e.second/e.mass-mean*mean)) : 0.;
    view.foundHz.store(e.mass > 0 ? static_cast<float>(std::exp2(mean)) : 0.f, std::memory_order_relaxed);
    view.spread.store(static_cast<float>(sigma), std::memory_order_relaxed);
    view.confidence.store(static_cast<float>(std::min(e.mass/3., 1.) * std::max(0., 1.-sigma)), std::memory_order_release);
}

// Count a cluster once, even if the band dips below threshold between
// teeth. Use the mean of the peaks, including the current one as it grows.
void Sandglass::tally(float cut, float relative) noexcept {
    if (relative > 0 && cut >= .5f) {
        if (quiet == 0) {
            ++events;
            completed += eventPeak;
            eventPeak = 0;
        }
        quiet = 7;
    } else if (quiet > 0) --quiet;
    if (quiet <= 0 || cut <= eventPeak) return;
    eventPeak = cut;
    maximum = std::max(maximum, cut);
    view.deepest.store(-maximum, std::memory_order_relaxed);
    view.typical.store(-static_cast<float>((completed + eventPeak)/events), std::memory_order_relaxed);
    view.caught.store(events, std::memory_order_release);
}

void Sandglass::draw(Frame in, Frame band, Frame out, Frame difference, float relative) noexcept {
    energy[0] += power(in);
    energy[1] += power(band);
    energy[2] += power(out);
    energy[3] += power(difference);
    verdict = std::max(verdict, relative);
    margin = std::max(margin, relative-params.v[threshold]);
    peakLoss = std::max(peakLoss, loss);
    view.reductionNow.store(-loss, std::memory_order_relaxed);
    ++column;
    clock += decltype(view.trace)::columnsPerSecond;
    if (clock < rate) return;
    clock -= rate;
    if (!skipPartial) tally(peakLoss, margin);
    skipPartial = false;
    const double scale = 1./column;
    view.trace.push({level(energy[0]*scale), level(energy[1]*scale), verdict, -peakLoss,
                     level(energy[2]*scale), level(energy[3]*scale), margin});
    column = 0;
    energy = {};
    verdict = margin = -120;
    peakLoss = 0;
}

Frame Sandglass::process(Frame in) noexcept {
    in = in.checked();
    const auto& p = params.tick();
    if (std::abs(p[frequency]-previous[frequency]) + std::abs(p[width]-previous[width]) > 0) {
        filter.tune(centre(p[frequency], rate), p[width], rate);
        previous = p;
    }
    const Frame band {filter.tick(in.l, filter.left), filter.tick(in.r, filter.right)};
    const float full = whole.tick(power(in), average);
    const float part = selected.tick(power(band), average);
    // Equal integration times cancel changes in level. A floor only on
    // the denominator stops a decaying filter voting for silence.
    const float relative = level(std::min(1.f, part/std::max(1.e-10f, full)));
    const float over = std::max(0.f, relative - p[threshold]);
    // Ease in over the first dB. A hard ceiling on demand and on the
    // moving envelope keeps Range true even when automated downwards.
    const float demand = std::min(p[range], over < 1.f ? .5f*over*over : over-.5f);
    const auto timing = steps[static_cast<size_t>(p[speed])];
    follow(attack, timing.attack, params.step);
    follow(release, timing.release, params.step);
    follow(loss, demand, demand > loss ? attack : release);
    loss = std::min(loss, p[range]);
    if (loss < .00001f) loss = 0;
    const float gain = dbGain(-loss);
    blend += std::clamp(p[mode]-blend, -1.f/static_cast<float>(fade), 1.f/static_cast<float>(fade));
    // Split = (dry - band) + gain*band, written as one subtraction to
    // preserve every bit at rest. The two paths add to dry at every sample.
    const auto apply = [&](float x, float b) {
        if (loss <= 0) return x;
        if (blend >= 1) return x*gain;
        return x - (1.f-gain)*lerp(b, x, blend);
    };
    const Frame out {apply(in.l, band.l), apply(in.r, band.r)};
    const Frame removed {in.l-out.l, in.r-out.r};
    draw(in, band, out, removed, relative);
    if (spectrum.tick(in, out, view)) find();

    const std::array<Frame, 4> paths {out, in, removed, band};
    const auto path = static_cast<size_t>(p[listen]);
    if (!selecting) return paths[path];
    Frame sum;
    for (size_t i = 0; i < weights.size(); ++i) {
        weights[i] += ((i == path ? 1.f : 0.f)-weights[i])/static_cast<float>(selecting);
        sum.l += weights[i]*paths[i].l;
        sum.r += weights[i]*paths[i].r;
    }
    --selecting;
    return sum;
}
} // namespace sandglass
