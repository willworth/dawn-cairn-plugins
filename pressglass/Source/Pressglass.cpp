#include "Pressglass.h"

namespace pressglass {
using namespace dawn;

namespace {
using P = Pressglass;

struct Law {
    float ratio, width;
    bool feedback;
};

constexpr float fetEdge = .095f, optoWarmth = .060f, tubeWarmth = .115f;

Law law(P::Topology type, const P::Settings& p) noexcept {
    const float r = p[P::ratio], k = p[P::knee];
    switch (type) {
        case P::vca: return {r, k, false};
        case P::fet: return {r, .5f + .2f*k, true};
        case P::opto: return {1.f + 6.f * (r - 1.f) / (r + 5.f), 12.f + .55f*k, true};
        case P::variMu: return {r, 28.f + .6f*k, true};
    }
    return {1, 0, false};
}

float over(float x, float width) noexcept {
    const float z = x + .5f * width;
    if (z <= 0) return 0;
    return z >= width ? x : .5f * z * z / width;
}

float loss(Law c, float x) noexcept {
    return (1.f - 1.f / c.ratio) * over(x, c.width);
}

P::Character response(P::Topology type, const P::Settings& p, Law c) noexcept {
    const float a = p[P::attack], r = p[P::release];
    P::Character v {a, r, 0, c.width, c.ratio, c.feedback, type != P::fet};
    if (c.feedback) {
        v.ratio = 1.f / (1.f - (1.f - 1.f / c.ratio) * unit(.5f + 10.f / c.width));
    }
    switch (type) {
        case P::vca: break;
        case P::fet:
            v.attackMs = .02f + .78f * std::log(a / .05f) / std::log(5000.f);
            v.releaseMs = 50.f + 1050.f * std::pow((r - 20.f) / 2480.f, .72f);
            break;
        case P::opto:
            v.attackMs = 10.f + .18f * a;
            v.releaseMs = 120.f + .72f * (r - 20.f);
            v.tailMs = 1300.f + 3300.f * unit(loss(c, 10.f) / 16.f);
            break;
        case P::variMu:
            v.attackMs = 5.f + 65.f * std::sqrt((a - .05f) / 249.95f);
            v.releaseMs = 200.f + 4800.f * (r - 20.f) / 2480.f;
            break;
    }
    return v;
}

P::Settings bounded(P::Settings p) noexcept {
    for (size_t i = 0; i < P::count; ++i)
        p[i] = P::controls[i].clamp(p[i], P::presets.front().values[i]);
    return p;
}

P::Topology typeOf(const P::Settings& p) noexcept {
    return static_cast<P::Topology>(static_cast<int>(p[P::topology]));
}

double flush(double x) noexcept { return std::abs(x) < 1.e-25 ? 0. : x; }
float level(double power) noexcept {
    return 3.01029996f * std::log2(std::max(1.e-9f, static_cast<float>(power)));
}
} // namespace

Pressglass::Character Pressglass::character(const Settings& values) noexcept {
    const auto p = bounded(values);
    const auto type = typeOf(p);
    return response(type, p, law(type, p));
}

float Pressglass::curve(const Settings& values, float inputDb) noexcept {
    const auto p = bounded(values);
    const float x = clean(inputDb, -90.f);
    const auto type = typeOf(p);
    const float attenuation = loss(law(type, p), x - p[threshold]);
    const float y = x - attenuation;
    if (type == vca || attenuation <= 0) return y;
    // Include the change in sine power from the colour term in process().
    // These are the cycle means of the squared transfer, divided by A²/2.
    const float a = dbGain(std::min(19.f, x)), r = std::sqrt(1.f + a*a);
    const float depth = unit(attenuation / 12.f);
    if (type == fet) {
        const float k = depth * fetEdge;
        return y + level((1-k)*(1-k) + 4*(1-k)*k/(r*(r+1)) + k*k/(r*r*r));
    }
    const float k = depth * (type == opto ? optoWarmth : tubeWarmth);
    return y + level(1 + k*k*(r-1)*(2*r+1)/(r*r*r*(r+1)));
}

double Pressglass::Filter::tick(double x, size_t i) noexcept {
    const double y = b0 * x + s1[i];
    s1[i] = flush(b1 * x - a1 * y + s2[i]);
    s2[i] = flush(b2 * x - a2 * y);
    return y;
}

double Pressglass::Weight::power(Frame x) noexcept {
    const auto l = cut.tick(shelf.tick(x.l, 0), 0);
    const auto r = cut.tick(shelf.tick(x.r, 1), 1);
    // Dual mono reads as a single channel. With no bus metadata in a Frame,
    // use the mean channel energy for stereo too (3.01 LU below the sum).
    return .5 * (l * l + r * r);
}

void Pressglass::prepare(float sampleRate) {
    rate = std::clamp(clean(sampleRate, 48000.f), 8000.f, 384000.f);
    hop = decltype(view.trace)::hop(rate);
    interval = static_cast<int>(std::lround(.01f * rate));
    fade = static_cast<int>(std::lround(.006f * rate));
    hold = static_cast<int>(std::lround(.009f * rate));
    peakDecay = 1.f - coefficient(rate, .0008f);
    averageStep = coefficient(rate, .0015f);
    const auto corner = std::tan(std::numbers::pi * 52. / rate);
    pivot = corner / (1. + corner);
    memoryStep = coefficient(rate, .8f);
    matchStep = coefficient(rate, .85f);
    slew = 3.f / rate;
    reset();
}

void Pressglass::reset() noexcept {
    params.prepare(rate);
    last = {};
    highpass = {};
    power = {};
    bass = {};
    crest = {};
    cell = {};
    reduction = slow = memory = 0;
    sensed = -90;
    gain = 1;
    applied = even = odd = 0;
    selecting = changing = column = elapsed = active = 0;
    cursor = filled = 0;
    lanes = {};
    bucket = total = {};
    matching = wanted = automatic = 0;
    audible = false;
    monitor = {1, 0, 0};
    view.reductionNow.store(0);
    view.matched.store(0);
    view.loudnessIn.store(-90);
    view.loudnessOut.store(-90);

    // BS.1770 K weighting. Prewarp each corner independently. The RLB
    // high-pass has a unity numerator, unlike a normalised audio high-pass.
    const double g = std::tan(std::numbers::pi * 1681.974450955533 / rate);
    const double d = g / .7071752369554196, s = 1. / (1. + d + g*g);
    const double h = std::pow(10., 3.999843853973347 / 20.);
    const double b = std::pow(h, .4996667741545416);
    const double k = std::tan(std::numbers::pi * 38.13547087602444 / rate);
    const double q = k / .5003270373238773, t = 1. / (1. + q + k*k);
    for (auto& m : meters) {
        m.shelf = {s*(h + b*d + g*g), 2*s*(g*g - h), s*(h - b*d + g*g),
                   2*s*(g*g - 1.), s*(1. - d + g*g)};
        m.cut = {1, -2, 1, 2*t*(k*k - 1.), t*(1. - q + k*k)};
    }
}

void Pressglass::update(const Settings& values, Transport) noexcept {
    const bool first = params.initial;
    const auto previous = params.v[listen];
    params.set(values, controls, presets.front().values);
    const auto& p = params.v;
    if (first) {
        monitor = {};
        monitor[static_cast<size_t>(p[listen])] = 1;
        automatic = p[match];
    } else if (std::abs(p[listen] - previous) > .5f) selecting = fade;

    const auto next = typeOf(p);
    if (!first && next != family) {
        // Keep both the control voltage and the colour continuous, even if a
        // second switch arrives part way through a transition.
        startDb = applied;
        startEven = even;
        startOdd = odd;
        changing = fade;
        reduction = slow = applied;
        memory = 0;
        // FET does not update the power integrators. Discard their old
        // charge instead of recalling a note from a previous type.
        if (next == fet || family == fet) {
            power = {};
            bass = {};
        } else if (family == vca || next == vca) {
            const double scale = next == vca ? 1. / gain : gain;
            for (auto& a : power) {
                a.first *= scale*scale;
                a.second *= scale*scale;
            }
            for (auto& s : bass) s *= scale;
        }
        crest = {};
    }
    family = next;
    tune(p);
}

void Pressglass::tune(const Settings& p) noexcept {
    if (std::abs(p[sidechain] - last[sidechain]) > 0) {
        const double g = std::tan(std::numbers::pi * p[sidechain] / rate);
        const double d = std::numbers::sqrt2 * g, s = 1. / (1. + d + g*g);
        highpass.b0 = highpass.b2 = s;
        highpass.b1 = -2. * s;
        highpass.a1 = 2. * (g*g - 1.) * s;
        highpass.a2 = (1. - d + g*g) * s;
        last[sidechain] = p[sidechain];
    }
    if (std::abs(last[topology] - p[topology]) + std::abs(last[attack] - p[attack]) +
        std::abs(last[release] - p[release]) + std::abs(last[knee] - p[knee]) +
        std::abs(last[ratio] - p[ratio]) <= 0) return;
    last = p;
    const auto c = law(family, p);
    const auto v = response(family, p, c);
    cell = {};
    cell.width = c.width;
    cell.ratio = c.ratio;
    cell.slope = 1.f - 1.f / c.ratio;
    float up = v.attackMs, down = v.releaseMs;
    switch (family) {
        case vca:
            // A short attack can get ahead of the power average on a pick.
            cell.front = 1.f - smooth((up - 2.f) / 4.f);
            up -= (1.f - cell.front) * 2.f;
            down -= 2.5f + 6.5f * cell.front;
            break;
        case fet:
            down -= 9.f;
            cell.edge = fetEdge;
            break;
        case opto: {
            // 72% quick, 28% slow. Solve the two exponentials for the time
            // at which their sum is 1/e. The slow cell remembers the session.
            const float rest = .28f * std::exp(-down / v.tailMs);
            down = -down / std::log((.36787944f - rest) / .72f);
            cell.warmth = optoWarmth;
            break;
        }
        case variMu:
            // On a wide bend the initial, nearly straight part of the
            // feedback drive predicts less loss than the final operating point.
            up = .924f * up - .95f;
            up *= lerp(1, 10.f / over(10.f, c.width), unit((c.ratio - 2.f) / 8.f));
            cell.warmth = tubeWarmth;
            break;
    }
    cell.rise = coefficient(rate, .001f * up);
    cell.fall = coefficient(rate, .001f * down);
}

double Pressglass::Average::tick(double x, double step) noexcept {
    first = flush(first + step * (x - first));
    second = flush(second + step * (first - second));
    return second;
}

float Pressglass::Peak::tick(float x, int length, float decay) noexcept {
    if (x < 1.e-20f) x = 0;
    if (x >= value) {
        value = x;
        remaining = length;
    } else if (remaining > 0) --remaining;
    else value = value < 1.e-20f ? 0.f : value * decay;
    return value;
}

float Pressglass::control(Frame in, const Settings& p) noexcept {
    const double l = highpass.tick(in.l, 0), r = highpass.tick(in.r, 1);
    // Sense the attenuator output before colour. In the VCA the tap moves
    // ahead of the attenuator. Link after averaging to avoid phase dependence.
    const float tap = family == vca ? 1.f : gain;
    double energy = 0;
    if (family != fet) {
        // The complementary low/high pair is in quadrature. Its powers add
        // flat but cancel detector ripple around a bass note, without making
        // the meter wait a whole bass cycle for a pick or a consonant.
        const auto average = [&](double x, size_t i) {
            const double move = pivot * (x - bass[i]);
            const double low = bass[i] + move, high = x - low;
            bass[i] = flush(low + move);
            return power[i].tick(2. * (low*low + high*high), averageStep);
        };
        energy = std::max(average(l*tap, 0), average(r*tap, 1));
    }
    if (family == fet || family == vca) {
        const float peak = crest.tick(static_cast<float>(std::max(std::abs(l), std::abs(r))) * tap, hold, peakDecay);
        const double floor = peak * peak;
        energy = family == fet ? floor : energy + cell.front * std::max(0., floor - energy);
    }
    sensed = level(energy);
    const float x = sensed - p[threshold];
    float demand = 0, charge = cell.rise;
    if (family == vca) demand = cell.slope * over(x, cell.width);
    else {
        // The panel specifies the bend at the input, but the feedback tap
        // sees the output. Invert y = x - loss(x) inside the knee. Divide
        // charging current by the local loop gain to keep the attack stable.
        const float z = x + .5f * cell.width;
        if (x >= .5f * cell.width / cell.ratio) {
            demand = (cell.ratio - 1.f) * x;
            charge /= cell.ratio;
        } else if (z > 0) {
            const float slope = std::sqrt(1.f - 2.f * cell.slope * z / cell.width);
            demand = z * (1.f - slope) / (1.f + slope);
            charge *= slope;
        }
    }
    double discharge = cell.fall;
    if (family == fet) discharge /= .9 + .2 * std::min(1., reduction / 15.);
    reduction = flush(reduction + (demand - reduction) * (demand > reduction ? charge : discharge));
    if (family != opto) return static_cast<float>(reduction);

    const double exposure = std::min(1., reduction / 16.);
    memory = flush(memory + (exposure - memory) * (exposure > memory ? memoryStep : .07 * memoryStep));
    const double leak = 1. / (rate * (1.3 + 3.3 * memory));
    slow = flush(slow + (demand - slow) * (demand > slow ? charge : leak));
    return static_cast<float>(.72 * reduction + .28 * slow);
}

void Pressglass::measure(Frame in, Frame blend, Frame out) noexcept {
    bucket[0] += meters[0].power(in);
    bucket[1] += meters[1].power(blend);
    bucket[2] += meters[2].power(out);
    if (++elapsed < interval) return;
    elapsed = 0;
    audible = bucket[0] > interval * 1.1725e-6; // -60 LUFS
    if (audible && active < 40) ++active;
    for (size_t i = 0; i < total.size(); ++i)
        total[i] += bucket[i] - (filled == history.size() ? history[cursor][i] : 0.);
    history[cursor] = bucket;
    bucket = {};
    cursor = (cursor + 1) % history.size();
    filled = std::min(history.size(), filled + 1);
    const double n = static_cast<double>(filled) * interval;
    const float input = level(total[0] / n) - .691f;
    view.loudnessIn.store(input, std::memory_order_relaxed);
    view.loudnessOut.store(level(total[2] / n) - .691f, std::memory_order_relaxed);
    if (audible && active >= 40)
        wanted = std::clamp(input + .691f - level(total[1] / n), -12.f, 24.f);
}

void Pressglass::draw(Frame in, Frame out, Frame shaved) noexcept {
    const auto add = [this](size_t index, Frame x) {
        const float centre = .5f * (x.l + x.r);
        lanes[index] = column ? std::min(lanes[index], centre) : centre;
        lanes[index + 1] = column ? std::max(lanes[index + 1], centre) : centre;
    };
    add(View::inLow, in);
    add(View::outLow, out);
    add(View::shavedLow, shaved);
    view.reductionNow.store(-applied, std::memory_order_relaxed);
    if (++column == hop) {
        lanes[View::detector] = sensed;
        lanes[View::reduction] = -applied;
        view.trace.push(lanes);
        column = 0;
    }
}

Frame Pressglass::process(Frame in) noexcept {
    in = in.checked();
    const auto& p = params.tick();
    tune(p);
    applied = control(in, p);
    even = cell.warmth;
    odd = cell.edge;
    if (changing > 0) {
        const float t = smooth(1.f - static_cast<float>(--changing) / static_cast<float>(fade));
        applied = lerp(startDb, applied, t);
        even = lerp(startEven, even, t);
        odd = lerp(startOdd, odd, t);
    }
    const float next = dbGain(-applied);
    // During charge the FET peak capacitor sees its own gain being turned
    // down. Leaving the original peak there would keep charging past unity.
    if (family == fet && next < gain) crest.value *= next / gain;
    gain = next;
    float multiplier = gain;
    if (applied > 0 && (even > 0 || odd > 0)) {
        // Drive the same gain cell with both channels. A signed term gives
        // second harmonic, a square term third, without moving a stereo image.
        const float middle = .5f * (in.l + in.r);
        const float square = .5f * (in.l * in.l + in.r * in.r);
        const float drive = unit(applied / 12.f);
        multiplier *= 1.f + drive * (even * middle - odd * square) / (1.f + square);
    }
    const Frame compressed {in.l * multiplier, in.r * multiplier};
    const Frame shaved {in.l - compressed.l, in.r - compressed.r};
    const Frame blend = p[mix] >= 1 ? compressed : Frame {in.l - p[mix] * shaved.l, in.r - p[mix] * shaved.r};
    if (audible && in.peak() > 0)
        matching = flush(matching + std::clamp((wanted - matching) * matchStep, -slew, slew));
    automatic += std::clamp(p[match] - automatic, -params.step, params.step);
    const float matched = automatic * static_cast<float>(matching);
    view.matched.store(matched, std::memory_order_relaxed);
    const float trim = dbGain((1.f - automatic) * p[makeup] + matched);
    const Frame out {blend.l * trim, blend.r * trim};
    measure(in, blend, out);
    draw(in, out, shaved);

    const std::array<Frame, 3> paths {out, in, shaved};
    const auto choice = static_cast<size_t>(p[listen]);
    if (selecting <= 0) return paths[choice];
    Frame sum;
    for (size_t i = 0; i < paths.size(); ++i) {
        monitor[i] += ((i == choice ? 1.f : 0.f) - monitor[i]) / static_cast<float>(selecting);
        sum.l += monitor[i] * paths[i].l;
        sum.r += monitor[i] * paths[i].r;
    }
    --selecting;
    return sum;
}
} // namespace pressglass
