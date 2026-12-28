#include "Patter.h"

namespace patter {
using namespace dawn;

void Patter::Stroke::fire(int source, float amp, float pitch, float tailLength, float sampleRate, float variation) noexcept {
    *this = {};
    lane = source;
    gain = amp;
    envelope = 1.f;
    const auto size = (.68f + .72f * pitch) * (1.f + .018f * variation);
    const auto ring = .24f + 1.8f * tailLength;
    pan = (lane == 0 ? 0.f : (lane == 1 ? -.09f : .16f)) + .07f * variation;
    auto resonance = [&](size_t i, float frequency, float duration, float strength) {
        body[i].tune(sampleRate, frequency * size, duration * ring);
        body[i].strike(strength);
    };
    if (lane == 0) { // The desk, struck through a felt blotter.
        resonance(0, 76, .105f, .8f);
        resonance(1, 125, .052f, .42f);
        resonance(2, 201, .032f, .27f);
        resonance(3, 535, .014f, .13f);
        filter = cutoff(sampleRate, 1070.f * size);
        loss = coefficient(sampleRate, .012f * ring);
    } else if (lane == 1) { // A metal pen, its clip and the board underneath it.
        resonance(0, 408, .045f, .43f);
        resonance(1, 1065, .033f, .32f);
        resonance(2, 2577, .019f, .26f);
        resonance(3, 3911, .012f, .21f);
        filter = cutoff(sampleRate, 2650.f * size);
        loss = coefficient(sampleRate, .024f * ring);
    } else { // Noise driving four small resonances as the sheet springs back.
        resonance(0, 1910, .003f, 0);
        resonance(1, 3290, .002f, 0);
        resonance(2, 5170, .0014f, 0);
        resonance(3, 7180, .001f, 0);
        filter = cutoff(sampleRate, 2170.f * size);
        loss = coefficient(sampleRate, .062f * ring);
    }
    attack = coefficient(sampleRate, lane == 2 ? .0038f : .0006f);
}

Frame Patter::Stroke::tick(float random, float dt) noexcept {
    time += dt;
    envelope -= loss * envelope;
    const auto low = follow(previous, random, filter);
    const auto high = random - low;
    float sample = 0;
    if (lane == 2) {
        const float grain = (std::abs(random) > .84f ? .38f : .035f) * high * envelope;
        for (auto& m : body) sample += m.tick(grain);
        sample = .125f * sample + .42f * high * envelope;
    } else {
        for (auto& m : body) sample += m.tick();
        sample += envelope * (lane == 0 ? .54f * low : .58f * high);
    }
    const auto transient = follow(sand, 1.f, attack);
    const auto x = gain * transient * sample;
    if (envelope < 1.e-5f && time > 1.85f) lane = -1;
    return {x * (1.f - pan), x * (1.f + pan)};
}

Grid Patter::grid(const Settings& values, double bpm) noexcept {
    const auto m = static_cast<size_t>(controls[metre].clamp(values[metre], 0));
    const auto b = 1 << static_cast<int>(controls[bars].clamp(values[bars], 0));
    return {measures[m], b, unit(clean(values[pull])), values[sync] > .5f && bpm >= 10 && bpm <= 999 ? bpm : 0.};
}

void Patter::prepare(float sampleRate) {
    rate = std::clamp(clean(sampleRate, 48000.f), 8000.f, 384000.f);
    reset();
}

void Patter::reset() noexcept {
    clock = first = 0;
    position = 0;
    mode = live;
    tick = next = voice = 0;
    lane = -1;
    strokes = {};
    take = {};
    click = {};
    pedal = full = dirty = false;
    noise = {};
    detector = {};
    detector.decaySlow = coefficient(rate, .024f);
    detector.decayMeter = coefficient(rate, .075f);
    detector.window = static_cast<int>(.0045f * rate);
    detector.lag = static_cast<size_t>(.008f * rate);
    params.prepare(rate);
    publish();
}

void Patter::update(const Settings& values, Transport transport) noexcept {
    if (incoming.revision() != applied.load()) {
        uint64_t version;
        Pattern loaded;
        if (incoming.copy(loaded, version)) {
            kept = loaded;
            prior = take = {};
            havePrior = full = false;
            mode = live;
            store();
            applied.store(version);
        }
    }
    params.set(values, controls, presets.front().values);
    hostTempo = transport.bpm >= 10 && transport.bpm <= 999 ? transport.bpm : 0;
    const auto newGrid = grid(params.goal, hostTempo);
    if (mode == looping && (timing.measure.numerator != newGrid.measure.numerator || timing.bars != newGrid.bars)) {
        const int beats = newGrid.bars * newGrid.measure.numerator / newGrid.measure.group;
        tick = static_cast<int>(std::ceil(position * beats));
    }
    timing = newGrid;
}

void Patter::store() noexcept {
    saved.publish(kept);
    ++revision;
}

Pattern Patter::pattern() const noexcept {
    if (incoming.revision() != applied.load()) return incoming.read();
    return saved.read();
}

bool Patter::restore(const Pattern& data) noexcept {
    if (!data.valid()) return false;
    incoming.publish(data);
    return true;
}

uint32_t Patter::since(int64_t at) const noexcept {
    const auto us = std::round(static_cast<double>(at - first) * 1000000. / rate);
    return static_cast<uint32_t>(std::clamp(us, 0., static_cast<double>(Pattern::longest)));
}

void Patter::finish() noexcept {
    if (mode == armed) { mode = live; return; }
    if (mode != recording) return;
    if (detector.remaining > 0) classify();
    if (mode != recording) return;
    take.duration = std::clamp(std::max(since(clock), take.hits[static_cast<size_t>(take.size - 1)].us + 1u),
                               120000u, Pattern::longest);
    prior = kept;
    havePrior = true;
    kept = take;
    mode = live;
    store();
}

void Patter::edit(Event e) noexcept {
    if (mode == armed || mode == recording || kept.size == 0) return;
    // The edit is one complete gesture. No incremental drag events reach the
    // audio thread, and Undo swaps the whole take, including its original feel.
    const int index = e.a / 3, row = e.a % 3;
    if (e.a < 0 || (e.kind == addHit ? kept.size >= Pattern::limit : index >= kept.size)) return;
    prior = kept;
    havePrior = true;
    full = false;
    if (e.kind == setVelocity) {
        kept.hits[static_cast<size_t>(index)].velocity = std::clamp(e.b, 1, 127);
        store();
        return;
    }
    int velocity = 91;
    if (e.kind != addHit) {
        velocity = kept.hits[static_cast<size_t>(index)].velocity;
        --kept.size;
        for (int j = index; j < kept.size; ++j)
            kept.hits[static_cast<size_t>(j)] = kept.hits[static_cast<size_t>(j + 1)];
    }
    if (e.kind != eraseHit) {
        const auto us = std::min(static_cast<uint32_t>(std::max(0, e.b)), kept.duration - 1);
        int j = kept.size++;
        while (j > 0 && kept.hits[static_cast<size_t>(j - 1)].us > us) {
            kept.hits[static_cast<size_t>(j)] = kept.hits[static_cast<size_t>(j - 1)];
            --j;
        }
        kept.hits[static_cast<size_t>(j)] = {us, row, velocity};
    }
    if (kept.size == 0) { kept = {}; mode = live; }
    if (mode == looping) {
        next = 0;
        while (next < kept.size && timing.position(kept, next) < position) ++next;
    }
    store();
}

void Patter::event(Event e) noexcept {
    if (e.kind >= eraseHit && e.kind <= setVelocity) edit(e);
    else if (e.kind == record) {
        if (mode == armed || mode == recording) finish();
        else {
            mode = armed;
            full = false;
            take = {};
            position = 0;
            detector.remaining = 0;
        }
    } else if (e.kind == preview) {
        if (mode == recording || mode == armed) finish();
        if (mode == looping || !kept.size) mode = live;
        else {
            mode = looping;
            next = tick = 0;
            position = 0;
        }
    } else if (e.kind == clear) {
        if (mode != recording && mode != armed && kept.size) {
            prior = kept;
            kept = {};
            havePrior = true;
            store();
        }
        mode = live;
        full = false;
    } else if (e.kind == undo && havePrior && mode != recording && mode != armed) {
        std::swap(kept, prior);
        mode = live;
        full = false;
        store();
    } else if (e.kind == pad) hit(std::clamp(e.a, 0, 2), e.b, clock);
    else if ((e.kind & 0xf0) == 0x90 && e.b > 0) {
        // GM kick, snare/rim and closed/pedal/open hats from an electronic kit.
        if (e.a == 35 || e.a == 36) hit(0, e.b, clock);
        if (e.a == 37 || e.a == 38 || e.a == 40) hit(1, e.b, clock);
        if (e.a == 42 || e.a == 44 || e.a == 46) hit(2, e.b, clock);
    } else if ((e.kind & 0xf0) == 0xb0) {
        if (e.a == 64) {
            if (e.b >= 64 && !pedal) event({ record });
            pedal = e.b >= 64;
        } else if (e.a == 120 || e.a == 123) {
            if (mode == looping) mode = live;
            pedal = false;
            if (e.a == 120) { strokes = {}; click = {}; }
        } else if (e.a == 121) pedal = false;
    }
}

void Patter::play(int index, int velocity) noexcept {
    const auto& p = params.v;
    const float v = static_cast<float>(std::clamp(velocity, 1, 127)) / 127.f;
    const float gain = lerp(.68f, .07f + .93f * v, p[accent]);
    strokes[static_cast<size_t>(voice)].fire(index, gain, p[colour], p[decay], rate, noise.bipolar());
    voice = (voice + 1) % static_cast<int>(strokes.size());
    view.flash[static_cast<size_t>(index)].push(v);
    lane = index;
}

void Patter::hit(int index, int velocity, int64_t onset) noexcept {
    play(index, velocity);
    if (mode == armed) { mode = recording; first = onset; }
    if (mode != recording || take.size == Pattern::limit) return;
    const auto us = std::min(Pattern::longest - 1, since(onset));
    // A MIDI event can arrive during an audio attack's analysis window.
    int i = take.size++;
    while (i > 0 && take.hits[static_cast<size_t>(i - 1)].us > us) {
        take.hits[static_cast<size_t>(i)] = take.hits[static_cast<size_t>(i - 1)];
        --i;
    }
    take.hits[static_cast<size_t>(i)] = {us, index, std::clamp(velocity, 1, 127)};
    dirty = true;
    if (take.size == Pattern::limit) { full = true; finish(); }
}

void Patter::classify() noexcept {
    auto& d = detector;
    d.remaining = 0;
    // RMS first difference / RMS signal approximates spectral brightness.
    // Energy from both channels avoids losing a transient when they cancel in mono.
    const auto brightness = std::sqrt(d.diff / std::max(1.e-14f, d.energy)) * rate / tau;
    const int surface = static_cast<int>(params.v[sort]);
    const int index = surface > 0 ? surface - 1 : (brightness < 610.f ? 0 : (brightness < 3100.f ? 1 : 2));
    const float strength = unit(std::sqrt(d.peak / std::max(.23f, threshold * 6.f)));
    hit(index, static_cast<int>(14.f + 113.f * strength + .5f), d.onset);
}

void Patter::detect(Frame x) noexcept {
    auto& d = detector;
    const float peak = x.peak();
    d.inLevel = std::max(peak, d.inLevel * (1.f - d.decayMeter));
    if (d.refractory > 0) --d.refractory;
    // Compare with the floor from 8 ms ago, not the preceding sample. Otherwise
    // a smooth pick attack raises its own threshold before it ever crosses it.
    const float priorPeak = d.history[d.cursor];
    d.history[d.cursor] = d.slow;
    if (++d.cursor >= d.lag) d.cursor = 0;
    if (d.refractory == 0 && peak >= threshold && (priorPeak < .7f * threshold || peak > 1.85f * priorPeak)) {
        d.onset = clock;
        d.energy = d.diff = d.peak = 0;
        d.remaining = d.window;
        d.refractory = static_cast<int>(.001f * params.v[gap] * rate);
    }
    d.slow = std::max(peak, d.slow * (1.f - d.decaySlow));
    if (d.remaining > 0) {
        d.peak = std::max(peak, d.peak);
        const auto dl = x.l - d.lastL, dr = x.r - d.lastR;
        d.energy += x.l * x.l + x.r * x.r;
        d.diff += dl * dl + dr * dr;
        if (--d.remaining == 0) classify();
    }
    d.lastL = x.l;
    d.lastR = x.r;
}

void Patter::loop() noexcept {
    while (next < kept.size && position >= timing.position(kept, next)) {
        // As in the MIDI export, coincident hits on a pad become one accent.
        // A hit returns to its own time and velocity when Pull is turned down.
        const auto at = timing.position(kept, next);
        std::array<int, 3> velocities {};
        do {
            const auto& h = kept.hits[static_cast<size_t>(next++)];
            auto& v = velocities[static_cast<size_t>(h.lane)];
            v = std::max(v, h.velocity);
        } while (next < kept.size && timing.position(kept, next) <= at);
        for (size_t j = 0; j < velocities.size(); ++j)
            if (velocities[j] > 0) play(static_cast<int>(j), velocities[j]);
    }
    const int groupCount = timing.measure.numerator / timing.measure.group;
    const int pulses = groupCount * timing.bars;
    if (tick < pulses && position >= double(tick) / pulses) {
        if (params.v[guide] > .5f) {
            const bool downbeat = tick % groupCount == 0;
            click.tune(rate, downbeat ? 1760.f : 880.f, .028f);
            click.strike(downbeat ? .159f : .112f);
        }
        ++tick;
    }
    position += 1. / (timing.seconds(kept) * rate);
    if (position >= 1.) {
        position -= 1.;
        next = tick = 0;
    }
}

Frame Patter::process(Frame in) noexcept {
    const auto& p = params.tick();
    if ((clock & 15) == 0) {
        threshold = dbGain(p[floorDb]);
        outGain = dbGain(p[output]);
    }
    in = in.checked();
    detect(in);
    if (mode == recording && clock - first >= static_cast<int64_t>(rate * 32.f)) {
        full = true;
        finish();
    }
    if (mode == looping) loop();
    Frame drums;
    for (auto& s : strokes) {
        if (s.lane < 0) continue;
        const auto sample = s.tick(noise.bipolar(), 1.f / rate);
        drums.l += sample.l;
        drums.r += sample.r;
    }
    ++clock;
    const float marker = click.tick();
    const float kitLevel = .48f * p[kit];
    if (p[direct] == 1.f && outGain == 1.f && kitLevel == 0.f && marker == 0.f) return in;
    return {ceiling(outGain * (p[direct] * in.l + kitLevel * drums.l + marker)),
            ceiling(outGain * (p[direct] * in.r + kitLevel * drums.r + marker))};
}

void Patter::publish() noexcept {
    if (dirty) { view.take.publish(take); dirty = false; }
    view.state.store(mode);
    view.canUndo.store(havePrior);
    view.latest.store(lane);
    view.staged.store(take.size);
    view.input.store(detector.inLevel);
    view.host.store(hostTempo);
    view.elapsed.store(mode == recording ? static_cast<float>(since(clock)) * .000001f : 0.f);
    view.full.store(full);
    view.progress.store(mode == looping ? static_cast<float>(position) : 0.f);
    view.revision.store(revision);
}

} // namespace patter
