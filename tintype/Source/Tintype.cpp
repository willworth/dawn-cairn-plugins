#include "Tintype.h"

namespace tintype {
using namespace dawn;

void Tintype::prepare(float sampleRate) {
    rate = std::clamp(clean(sampleRate, 48000.f), 8000.f, 384000.f);
    dt = 1.f / rate;
    for (size_t i = 0; i <= tableSize; ++i)
        sine[i] = std::sin(tau * static_cast<float>(i) / static_cast<float>(tableSize));
    for (size_t i = 0; i < stereo.size(); ++i)
        stereo[i] = .64f * std::sin(2.4f * static_cast<float>(i));
    low = cutoff(rate, 780);
    high = cutoff(rate, 7400);
    bendSpeed = coefficient(rate / stride, .006f);
    exprStep = coefficient(rate, .004f);
    transient = coefficient(rate, .0018f);
    room.prepare(rate);
    plate = &stock()[0];
    reset();
}

void Tintype::reset() noexcept {
    voices = {};
    controllers = {};
    clock = 0;
    latchOn = false;
    wheel = pressure = 0;
    expr = exprTarget = 1;
    bleed = {};
    room.reset();
    noise = {};
    params.prepare(rate);
    publish();
}

void Tintype::update(const Settings& values, Transport) noexcept {
    params.set(values, controls, presets.front().values);
    if (revision != album.revision()) {
        Plate candidate;
        uint64_t v;
        if (album.copy(candidate, v)) {
            revision = v;
            custom = candidate;
            loaded = custom.valid();
        }
    }
    const auto& p = params.v;
    plate = loaded && p[usePrint] > .5f ? &custom : &stock()[static_cast<size_t>(p[subject])];
    if (latchOn && p[latch] < .5f)
        for (auto& v : voices) v.latched = false;
    latchOn = p[latch] > .5f;
}

void Tintype::retire(Voice& voice) noexcept {
    // When all sixteen keys are sounding, carry the old waveform into a short
    // declick tail rather than replacing it with a discontinuity.
    bleed.l += voice.lastL;
    bleed.r += voice.lastR;
    voice = {};
}

void Tintype::start(int channel, int note, int velocity) noexcept {
    Voice* slot = nullptr;
    for (auto& v : voices) {
        if (v.note == note && v.channel == channel && v.held()) {
            if (v.latched && latchOn) { v.down = v.latched = v.pedalled = false; return; }
            v.down = v.latched = v.pedalled = false;
        }
        if (v.note < 0) slot = &v;
    }
    if (slot == nullptr) {
        slot = &*std::min_element(voices.begin(), voices.end(), [](const auto& a, const auto& b) {
            if (a.held() != b.held()) return !a.held();
            if (!a.held()) return a.envelope < b.envelope;
            return a.age < b.age;
        });
    }
    auto& v = *slot;
    retire(v);
    v.channel = channel;
    v.note = note;
    v.age = clock;
    v.velocity = static_cast<float>(velocity) / 127.f;
    v.down = true;
    v.latched = latchOn;
    v.pan = .13f * std::clamp(static_cast<float>(note - 60) / 30.f, -1.f, 1.f);
    v.bend = controllers[static_cast<size_t>(channel)].bend;
    for (auto& part : v.partials) part.phase = .5f + noise.bipolar() * .48f;
}

void Tintype::stop(Voice& v) noexcept {
    v.down = false;
    v.pedalled = controllers[static_cast<size_t>(v.channel)].pedal;
}

void Tintype::changeController(int channel, int id, int value) noexcept {
    auto& c = controllers[static_cast<size_t>(channel)];
    const float normal = static_cast<float>(value) / 127.f;
    if (id == 1) c.wheel = wheel = normal;
    if (id == 11) c.expression = exprTarget = normal;
    if (id == 64 || id == 121) {
        c.pedal = id == 64 && value >= 64;
        if (!c.pedal) for (auto& v : voices) if (v.channel == channel) v.pedalled = false;
    }
    if (id == 121) {
        c = {};
        wheel = pressure = 0;
        exprTarget = 1;
    }
    if (id == 120 || id == 123) {
        for (auto& v : voices) {
            if (v.channel != channel) continue;
            if (id == 120) retire(v);
            else v.down = v.latched = v.pedalled = false;
        }
    }
}

void Tintype::event(Event e) noexcept {
    if (e.kind == hush) { reset(); return; }
    if (e.kind == releaseManual) {
        for (auto& v : voices) if (v.channel == 16 && v.down) stop(v);
        return;
    }
    const int channel = e.kind >= keyDown ? 16 : e.kind & 15;
    const auto kind = e.kind & 0xf0;
    const int note = std::clamp(e.a, 0, 127), value = std::clamp(e.b, 0, 127);
    if (e.kind == keyDown || (kind == 0x90 && value > 0)) start(channel, note, value);
    else if (e.kind == keyUp || kind == 0x80 || kind == 0x90) {
        for (auto& v : voices) if (v.note == note && v.channel == channel && v.down) stop(v);
    } else if (kind == 0xb0) changeController(channel, note, value);
    else if (kind == 0xe0)
        controllers[static_cast<size_t>(channel)].bend = static_cast<float>((value << 7) + note - 8192) / 4096.f;
    else if (kind == 0xd0) pressure = static_cast<float>(note) / 127.f;
    else if (kind == 0xa0) {
        for (auto& v : voices) if (v.note == note && v.channel == channel) v.touch = static_cast<float>(value) / 127.f;
    }
}

float Tintype::read(float phase) const noexcept {
    const auto address = phase * static_cast<float>(tableSize);
    const auto i = static_cast<size_t>(address);
    return lerp(sine[i], sine[i + 1], address - static_cast<float>(i));
}

void Tintype::preparePartials(Voice& v, const Settings& p) noexcept {
    const auto& controlsForKey = controllers[static_cast<size_t>(v.channel)];
    follow(v.bend, controlsForKey.bend, bendSpeed);
    const auto fundamental = hz(v.note) * std::exp2(v.bend / 12.f) * dt;
    // The mod wheel winds the print back towards the attack. Let it go
    // for the original trajectory, even with Fix down.
    const float progress = p[fixed] > .5f ? 1.f : smooth(v.time * 1000.f / p[develop]);
    const auto target = progress * p[position] * (1.f - wheel);
    if (v.time == 0.f) v.pos = target;
    follow(v.pos, target, bendSpeed);
    const float frame = std::clamp(v.pos, 0.f, 1.f) * static_cast<float>(Plate::frames - 1);
    const size_t a = static_cast<size_t>(frame), b = std::min(a + 1, Plate::frames - 1);
    const float fraction = frame - static_cast<float>(a);
    const float force = unit(v.velocity + std::max(v.touch, pressure) * .68f);
    const float velocityFilter = (1.f - force) * .12f;
    const float volume = (.18f + .82f * v.velocity) * (1.f + .18f * v.touch);
    v.noisy = volume * lerp(plate->noise[a], plate->noise[b], fraction) * p[grain] * .53f;
    for (size_t i = 0; i < Plate::partials; ++i) {
        auto& osc = v.partials[i];
        const auto freq = fundamental * tuning[i];
        // Fade partials before Nyquist. A note or pitch bend near the boundary
        // changes level continuously instead of toggling individual harmonics.
        const auto band = unit((.481f - freq) * 13.f);
        const auto amp = lerp(plate->amplitude[a][i], plate->amplitude[b][i], fraction);
        const auto gainForKey = tilt[i] * volume * band / (1.f + velocityFilter * (tuning[i] - 1.f));
        const auto inc = std::min(.49f, freq);
        if (v.time == 0.f) osc.frequency = inc;
        osc.change = (inc - osc.frequency) / stride;
        osc.delta = (amp * gainForKey - osc.level) / stride;
    }
}

Frame Tintype::process(Frame) noexcept {
    const auto& p = params.tick();
    const bool control = (clock % stride) == 0;
    if (control) {
        opening = coefficient(rate, .00041f * p[attack]);
        closing = coefficient(rate, .00021715f * p[release]);
        fadeStep = coefficient(rate, .00048f * p[develop] + .033f);
        gain = .235f * dbGain(p[output]);
        for (size_t i = 0; i < Plate::partials; ++i) {
            const auto ratio = plate->ratio[i];
            tuning[i] = lerp(ratio, std::round(ratio), p[focus]);
            tilt[i] = std::min(1.82f, std::pow(ratio, (p[brightness] - .5f) * 1.33f));
        }
    }

    Frame y = bleed;
    follow(bleed.l, 0, transient);
    follow(bleed.r, 0, transient);
    for (auto& v : voices) {
        if (v.note < 0) continue;
        if (control || v.time == 0.f) preparePartials(v, p);
        if (v.held()) follow(v.envelope, 1, opening);
        else if (follow(v.envelope, 0, closing) < .00004f) { v = {}; continue; }
        float centre = 0, side = 0;
        for (size_t i = 0; i < Plate::partials; ++i) {
            auto& o = v.partials[i];
            o.level += o.delta;
            o.frequency += o.change;
            const auto value = o.level * read(o.phase);
            centre += value;
            side += value * stereo[i];
            o.phase += o.frequency;
            if (o.phase >= 1.f) o.phase -= 1.f;
        }
        const float random = noise.bipolar();
        centre += v.noisy * (follow(v.lp, random, high) - follow(v.hp, random, low));
        side += v.pan * centre;
        const float hold = 1.f - p[fade] * (1.f - follow(v.contour, 0, fadeStep));
        v.lastL = hold * v.envelope * (centre + side);
        v.lastR = hold * v.envelope * (centre - side);
        y.l += v.lastL;
        y.r += v.lastR;
        v.time = std::min(v.time + dt, 8.f);
    }
    ++clock;
    const float amp = gain * follow(expr, exprTarget, exprStep);
    const auto reflected = room.tick(y, p[halo]);
    const auto mid = .5f * (reflected.l + reflected.r);
    return {ceiling(amp * lerp(mid, reflected.l, p[width])), ceiling(amp * lerp(mid, reflected.r, p[width]))};
}

void Tintype::publish() noexcept {
    std::array<float, 128> playing {};
    int n = 0;
    float pos = params.v[position];
    uint64_t age = 0;
    for (const auto& v : voices) {
        if (v.note < 0) continue;
        ++n;
        if (v.age >= age) { pos = v.pos; age = v.age; }
        const auto i = static_cast<size_t>(v.note);
        playing[i] = std::max(playing[i], v.held() ? 1.f : v.envelope * .7f);
    }
    for (size_t i = 0; i < playing.size(); ++i) view.keys[i].store(playing[i], std::memory_order_relaxed);
    view.frame.store(pos);
    view.wheel.store(wheel);
    view.voices.store(n);
}
} // namespace tintype
