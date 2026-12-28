#include "Afterword.h"

namespace afterword {
using namespace dawn;

void Afterword::prepare(float sampleRate) {
    rate = std::clamp(clean(sampleRate, 48000.f), 8000.f, 384000.f);
    // 2.4 s of history + 800 ms pause + 3x stretch + a generous guard.
    tape.resize(static_cast<size_t>(rate * 11.f) + 32);
    release = coefficient(rate, .0045f);
    decay = coefficient(rate, .47f);
    dryStep = coefficient(rate, .003f);
    kill = coefficient(rate, .004f);
    step = std::max(1, static_cast<int>(rate * 4.f / View::width));
    reset();
}

void Afterword::reset() noexcept {
    // All reads are restricted to samples written since this reset.
    clock = start = lastSound = 0;
    latestTrigger = -1;
    peakClock = column = replies = current = voiced = history = 0;
    dryPeak = wetPeak = level = phrasePeak = lastSpan = 0;
    heard = autoPending = pedal = pendingReply = false;
    noise = {};
    answers = {};
    testString = {};
    testTime = -1;
    params.prepare(rate);
    for (auto& v : view.direct) v.store(0, std::memory_order_relaxed);
    for (auto& v : view.backwards) v.store(0, std::memory_order_relaxed);
    publish();
}

void Afterword::update(const Settings& values, Transport) noexcept {
    const bool first = params.initial;
    params.set(values, controls, presets.front().values);
    if (first) direct = 1.f - params.v[wetOnly];
}

void Afterword::interrupt() noexcept {
    for (auto& a : answers) a.dying = true;
}

void Afterword::event(Event e) noexcept {
    if (e.kind == reply) pendingReply = true;
    if (e.kind == cut) {
        interrupt();
        pendingReply = autoPending = false;
        if (testTime >= 0) testTime = std::max(testTime, static_cast<int>(rate * .815f));
    }
    if (e.kind == testNote && testTime < 0) {
        // A single, damped string for checking the plug-in without a live input.
        // Nothing triggers this on startup, preset change, or host playback.
        testTime = 0;
        testString = {};
        for (size_t i = 0; i < testString.size(); ++i) {
            const auto part = static_cast<float>(i + 1);
            testString[i].tune(rate, 196.f * part * (1.f + .00008f * part * part), .89f / (1.f + .13f * part));
            testString[i].strike(.218f * std::sin(part * .86f) / std::pow(part, .76f));
        }
    }
    if ((e.kind & 0xf0) != 0xb0) return;
    if (e.a == 64) {
        if (e.b >= 64 && !pedal) pendingReply = true;
        pedal = e.b >= 64;
    } else if (e.a == 120 || e.a == 123) {
        event({cut});
        pedal = false;
    } else if (e.a == 121) pedal = false;
}

void Afterword::scatterGrain(Grain& g, const Answer& a) noexcept {
    // Jitter is derived from the same clock on both channels. A clean reverse
    // remains phase-coherent even when the source has extreme stereo width.
    g.offset = a.spread * noise.bipolar() * std::min(.28f * static_cast<float>(a.span), .115f * rate);
    g.drift = a.spread * noise.bipolar() * .018f;
    g.pan = a.spread * noise.bipolar() * .7f;
}

// Regularly spaced grains can null a sustained note if a hop happens to move
// the reader half a period. Match a short stereo waveform in the overlap with
// the previous grain. A bounded two-pass search runs once per hop, with the
// search radius shrinking to zero as Scatter takes over.
void Afterword::alignGrain(Grain& g, const Answer& a, float axis, float slope) const noexcept {
    if (a.spread >= .22f || (std::abs(a.speed - slope) < 1.e-6f && a.spread == 0.f)) return;
    const int hop = a.grainSize / 4;
    const float h = static_cast<float>(hop);
    const int radius = static_cast<int>(std::min(.012f * rate, .7f * h) * (1.f - a.spread / .22f));
    if (radius < 2) return;
    const auto* older = &a.grains.front();
    for (const auto& other : a.grains)
        if (other.age == hop) older = &other;
    const float proposed = axis + h * (2.f * slope - .5f * (a.speed + g.drift)) + g.offset;
    const float previous = axis + h * (slope + .5f * (a.speed + older->drift)) + older->offset;
    const int centre = static_cast<int>(std::round(previous));
    const int target = centre + static_cast<int>(std::round(proposed - previous));
    const int wing = static_cast<int>(std::min(rate * .006f, h * a.speed * .6f));
    const int lo = std::max(-radius, wing - target);
    const int hi = std::min(radius, a.span - 1 - wing - target);
    if (centre < wing || centre + wing >= a.span || lo >= hi) return;

    // Irregular sampling avoids always landing on the same phase of a high note.
    constexpr std::array<int, 16> points {-100, -87, -72, -55, -46, -34, -22, -9, 3, 21, 33, 47, 58, 76, 84, 100};
    std::array<int, points.size()> taps {};
    std::array<Frame, points.size()> reference {};
    const int end = static_cast<int>(static_cast<size_t>(a.end) % tape.size());
    const auto sample = [&](int back) {
        const int i = end - back;
        return tape[static_cast<size_t>(i < 0 ? i + static_cast<int>(tape.size()) : i)];
    };
    float energy = 0;
    for (size_t i = 0; i < taps.size(); ++i) {
        taps[i] = wing * points[i] / 100;
        const auto x = reference[i] = sample(centre + taps[i]);
        energy += x.l * x.l + x.r * x.r;
    }
    if (energy < 1.e-10f) return;
    int best = 0;
    float score = .15f;
    const auto tryShift = [&](int shift) {
        float dot = 0, power = 0;
        for (size_t i = 0; i < taps.size(); ++i) {
            const auto v = sample(target + shift + taps[i]);
            dot += reference[i].l * v.l + reference[i].r * v.r;
            power += v.l * v.l + v.r * v.r;
        }
        const float distance = static_cast<float>(shift) / static_cast<float>(radius);
        const float match = 2.f * dot / (energy + power) - .055f * distance * distance;
        if (match > score) { score = match; best = shift; }
    };
    const int stride = std::max(1, radius / 80);
    for (int i = lo; i <= hi; i += stride) tryShift(i);
    const int coarse = best;
    if (stride > 1)
        for (int i = std::max(lo, coarse - stride); i <= std::min(hi, coarse + stride); ++i) tryShift(i);
    if (score > .15f)
        g.offset += previous - proposed + static_cast<float>(target + best - centre);
}

void Afterword::trigger(bool byHand) noexcept {
    pendingReply = autoPending = false;
    const auto& p = params.v;
    if (!byHand && p[manual] > .5f) return;
    // A hand reply may recall the most recent ending, but never old or unwritten audio.
    if (voiced < static_cast<int>(.006f * rate) || clock - lastSound > static_cast<int64_t>(1.2f * rate)
        || (latestTrigger >= 0 && clock - latestTrigger < static_cast<int64_t>(.025f * rate))) return;

    const auto span = static_cast<int>(std::min<int64_t>(lastSound - start + 1,
                                             static_cast<int64_t>(p[reach] * .001f * rate)));
    if (span < static_cast<int>(.009f * rate)) return;
    interrupt();
    current = 1 - current;
    auto& a = answers[static_cast<size_t>(current)];
    a = {};
    a.end = lastSound;
    a.span = span;
    a.duration = static_cast<int>(static_cast<float>(span) * p[length] + .5f);
    a.grainSize = 4 * std::max(8, std::min(span / 9, static_cast<int>(rate * .026f)));
    a.speed = p[pitch] < .5f ? .5f : (p[pitch] > 1.5f ? 2.f : 1.f);
    a.spread = p[scatter];
    a.rise = static_cast<float>(a.duration) * (.023f + .72f * p[swell]);
    for (size_t i = 0; i < a.grains.size(); ++i) {
        auto& g = a.grains[i];
        g.age = static_cast<int>(i) * a.grainSize / 4;
        scatterGrain(g, a);
    }
    latestTrigger = clock;
    ++replies;
    lastSpan = static_cast<float>(span) / rate;
}

Frame Afterword::read(const Answer& answer, float back) const noexcept {
    // Mirror instead of wrapping a grain which strays past one end. Wrapping
    // would splice the attack against the tail in the middle of a grain.
    const float limit = static_cast<float>(answer.span - 1);
    if (back < 0.f || back > limit)
        back = limit - std::abs(std::fmod(std::abs(back), 2.f * limit) - limit);
    const auto offset = static_cast<int>(back);
    const auto ix = static_cast<size_t>(answer.end - offset) % tape.size();
    auto a = tape[ix], b = tape[ix == 0 ? tape.size() - 1 : ix - 1];
    if (answer.speed > 1.f) {
        // Reading at double speed halves the usable bandwidth. A Blackman-
        // windowed half-band filter stops bright sibilants folding into bass.
        // Mirror the small kernel too, so no other phrase can get in.
        const auto tap = [&](int delta) {
            int i = offset + delta;
            if (i < 0) i = -i;
            if (i >= answer.span) i = 2 * (answer.span - 1) - i;
            int index = static_cast<int>(ix) + offset - i;
            const int n = static_cast<int>(tape.size());
            if (index < 0) index += n;
            if (index >= n) index -= n;
            return tape[static_cast<size_t>(index)];
        };
        const auto filtered = [&](int delta) {
            constexpr std::array<float, 4> weights {.298638775f, -.058844011f, .010951990f, -.000664994f};
            const auto v = tap(delta);
            Frame y {.499836481f * v.l, .499836481f * v.r};
            for (size_t j = 0; j < weights.size(); ++j) {
                const int d = static_cast<int>(2 * j + 1);
                const auto x1 = tap(delta - d), x2 = tap(delta + d);
                y.l += weights[j] * (x1.l + x2.l);
                y.r += weights[j] * (x1.r + x2.r);
            }
            return y;
        };
        a = filtered(0);
        b = filtered(1);
    }
    const auto t = back - static_cast<float>(offset);
    return {lerp(a.l, b.l, t), lerp(a.r, b.r, t)};
}

Frame Afterword::render(Answer& a) noexcept {
    if (!a.active()) return {};
    if (a.dying && follow(a.fade, 0, kill) < .00004f) { a.pos = a.duration; return {}; }
    const float span = static_cast<float>(a.span), pos = static_cast<float>(a.pos);
    const float slope = span / static_cast<float>(a.duration);
    const float axis = pos * slope;
    Frame y;
    if (a.speed == 1.f && a.span == a.duration && a.spread == 0.f) {
        y = read(a, pos);
    } else {
        const auto size = static_cast<float>(a.grainSize);
        Grain* fresh = nullptr;
        for (auto& g : a.grains) {
            const float loc = static_cast<float>(g.age);
            const float window = .25f - .25f * std::cos(tau * loc / size);
            const auto back = axis + (loc - .5f * size) * (a.speed + g.drift - slope) + g.offset;
            const auto x = read(a, back);
            y.l += x.l * window * (1.f - g.pan);
            y.r += x.r * window * (1.f + g.pan);
            if (++g.age == a.grainSize) {
                g.age = 0;
                scatterGrain(g, a);
                fresh = &g;
            }
        }
        if (fresh && !a.dying) alignGrain(*fresh, a, axis + slope, slope);
    }
    const float rise = smooth(pos / a.rise);
    const float remaining = static_cast<float>(a.duration - a.pos - 1);
    const float fall = smooth(remaining / std::min(.078f * rate, .25f * static_cast<float>(a.duration)));
    const float gain = a.fade * rise * fall * (1.f + .52f * a.spread);
    ++a.pos;
    return {gain * follow(a.filtered.l, y.l, filter), gain * follow(a.filtered.r, y.r, filter)};
}

Frame Afterword::process(Frame in) noexcept {
    in = in.checked();
    const auto& p = params.tick();
    if (testTime >= 0) {
        const auto t = static_cast<float>(testTime++) / rate;
        float sample = 0;
        for (auto& m : testString) sample += m.tick();
        sample *= smooth(t * 500.f) * smooth((.83f - t) * 70.f);
        in.l += sample;
        in.r += sample;
        if (t >= .83f) testTime = -1;
    }
    if ((clock & 15) == 0) {
        threshold = dbGain(p[floorDb]);
        filter = cutoff(rate, 17500.f * std::exp2(-4.3f * p[shade]));
        outGain = dbGain(p[output]);
    }
    tape[static_cast<size_t>(clock) % tape.size()] = in;
    const auto peak = in.peak();
    level = std::max(peak, level * (1.f - release));
    // Hysteresis keeps a decaying string from opening and closing the gate
    // repeatedly. A second, relative threshold catches slow fades above noise.
    const float openAt = std::max(threshold, phrasePeak * .13f);
    const float shutAt = std::max(threshold * .64f, phrasePeak * .065f);
    if (!heard && level > openAt) {
        if (!autoPending) {
            start = std::max<int64_t>(0, clock - static_cast<int64_t>(.006f * rate));
            voiced = 0;
            phrasePeak = 0;
        }
        interrupt();
        heard = autoPending = true;
    }
    if (heard) {
        phrasePeak = std::max(peak, phrasePeak * (1.f - decay));
        if (level >= shutAt) {
            lastSound = clock;
            if (voiced < 1000000) ++voiced;
        } else heard = false;
    }
    if (pendingReply) trigger(true);
    else if (!heard && autoPending && static_cast<float>(clock - lastSound) >= rate * p[pause] * .001f)
        trigger(false);
    // Let the threshold fall with a quiet gap. A whisper after a loud note
    // must still be able to interrupt its reply, even within the same breath.
    if (!heard) phrasePeak = std::min(phrasePeak * (1.f - decay), 14.f * level);

    const auto first = render(answers[0]), second = render(answers[1]);
    const Frame wet {first.l + second.l, first.r + second.r};
    const auto d = glide(direct, 1.f - p[wetOnly], dryStep);
    const auto combine = [d, &p, this](float x, float y) {
        if (d == 1.f && outGain == 1.f && (p[send] == 0.f || y == 0.f)) return x;
        return ceiling((d * x + p[send] * y) * outGain);
    };
    dryPeak = std::max(dryPeak, peak);
    wetPeak = std::max(wetPeak, wet.peak() * p[send]);
    if (++peakClock >= step) {
        if (std::max(dryPeak, wetPeak) > .0008f) history = static_cast<int>(View::width) + 1;
        if (history > 0) {
            --history;
            const auto i = static_cast<size_t>(column);
            view.direct[i].store(dryPeak, std::memory_order_relaxed);
            view.backwards[i].store(wetPeak, std::memory_order_relaxed);
            column = (column + 1) % static_cast<int>(View::width);
        }
        peakClock = 0;
        dryPeak = wetPeak = 0;
    }
    ++clock;
    return {combine(in.l, wet.l), combine(in.r, wet.r)};
}

void Afterword::publish() noexcept {
    const auto& a = answers[static_cast<size_t>(current)];
    const float progress = a.active() ? static_cast<float>(a.pos) / static_cast<float>(a.duration) : 0.f;
    view.progress.store(progress);
    view.captured.store(lastSpan);
    view.state.store(a.active() ? (a.dying ? interrupted : answering) :
                     (heard ? playing : (autoPending ? waiting : listening)));
    view.input.store(level);
    view.replies.store(replies);
    view.head.store(column);
}
} // namespace afterword
