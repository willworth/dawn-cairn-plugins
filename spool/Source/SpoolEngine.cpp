#include "SpoolEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace spool {

namespace {
constexpr auto relaxed = std::memory_order_relaxed;
constexpr float tau = 2.0f * std::numbers::pi_v<float>;

float clean(float x) noexcept { return std::abs(x) <= 16.0f ? x : 0.0f; }
float unit(float x) noexcept { return std::clamp(clean(x), 0.0f, 1.0f); }
float smooth(float x) noexcept {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

struct Pair {
    float l = 0, r = 0;
    Pair operator+(Pair x) const noexcept { return { l + x.l, r + x.r }; }
    Pair operator-(Pair x) const noexcept { return { l - x.l, r - x.r }; }
    Pair operator*(float x) const noexcept { return { l * x, r * x }; }
    Pair operator*(Pair x) const noexcept { return { l * x.l, r * x.r }; }
    float peak() const noexcept { return std::max(std::abs(l), std::abs(r)); }
};

struct Ramp {
    float current = 0, target = 0;
    double delta = 0;
    int left = 0;
    void set(float x, int n) noexcept {
        if (n <= 0) {
            current = target = x;
            left = 0;
        } else if (std::abs(target - x) > 0) {
            target = x;
            left = n;
            delta = (static_cast<double>(target) - current) / n;
        }
    }
    float next() noexcept {
        if (left > 0) current = --left == 0 ? target : static_cast<float>(target - left * delta);
        return current;
    }
};

float limit(float x) noexcept {
    const float a = std::abs(x);
    if (a <= 0.71f) return x;
    return std::copysign(0.934f - 0.224f / (1.0f + (a - 0.71f) / 0.224f), x);
}

// At a non-integer rate, resample only the travelling signal. Never
// resample the old magnetisation back into itself on successive passes.
struct Interpolator {
    static constexpr int taps = 32, phases = 256, bands = 8, centre = taps / 2 - 1;
    using Kernel = std::array<float, taps>;
    std::array<std::array<Kernel, phases + 1>, bands + 1> table {};

    void prepare() noexcept {
        for (int b = 0; b <= bands; ++b) {
            const double cutoff = 1.0 - 0.875 * b / bands;
            for (int p = 0; p <= phases; ++p) {
                auto& row = table[static_cast<size_t>(b)][static_cast<size_t>(p)];
                double sum = 0;
                for (int i = 0; i < taps; ++i) {
                    const double x = i - centre - static_cast<double>(p) / phases;
                    const double a = std::numbers::pi * x;
                    const double window = 0.42 + 0.5 * std::cos(a * 2 / taps) + 0.08 * std::cos(a * 4 / taps);
                    const double w = (std::abs(x) < 1.e-12 ? cutoff : std::sin(a * cutoff) / a) * window;
                    row[static_cast<size_t>(i)] = static_cast<float>(w);
                    sum += w;
                }
                for (float& w : row) w /= static_cast<float>(sum);
            }
        }
    }

    template<class Fetch>
    Pair sample(float fraction, float cutoff, Fetch fetch) const noexcept {
        if (fraction <= 0 && cutoff >= 1) return fetch(0);
        const float phase = fraction * phases;
        const auto p = std::min(static_cast<size_t>(phase), static_cast<size_t>(phases - 1));
        const float u = phase - static_cast<float>(p);
        const float band = std::clamp((1 - cutoff) * (bands / 0.875f), 0.f, static_cast<float>(bands));
        const auto b = std::min(static_cast<size_t>(band), static_cast<size_t>(bands - 1));
        const float v = band - static_cast<float>(b);
        const auto& a = table[b][p];
        const auto& c = table[b][p + 1];
        const auto& d = table[b + 1][p];
        const auto& e = table[b + 1][p + 1];
        Pair y {};
        for (size_t i = 0; i < taps; ++i) {
            const float lo = a[i] + u * (c[i] - a[i]);
            const float hi = d[i] + u * (e[i] - d[i]);
            y = y + fetch(static_cast<int>(i) - centre) * (lo + v * (hi - lo));
        }
        return y;
    }
};

// A blank page reads as silence until its first write. Even Clear All
// at 192 kHz touches just the page flags, never 147 MB of audio.
struct Tape {
    static constexpr int page = 256;
    std::vector<Pair> data;
    std::vector<uint8_t> live;
    int length = 0;

    void prepare(int samples) {
        live.resize(static_cast<size_t>(samples / page + 1));
        data.resize(live.size() * page);
    }
    void clear() noexcept { std::fill(live.begin(), live.end(), uint8_t{}); }

    Pair read(int index) const noexcept {
        if (index < 0) index += length;
        if (index >= length) index -= length;
        const auto i = static_cast<size_t>(index);
        return live[i / page] ? data[i] : Pair{};
    }
    void store(int index, Pair sample) noexcept {
        const auto i = static_cast<size_t>(index);
        if (!live[i / page]) {
            if (sample.peak() <= 0) return;
            std::fill_n(data.data() + i / page * page, page, Pair{});
            live[i / page] = 1;
        }
        data[i] = sample;
    }
    void splice(int size, int edge) noexcept {
        if (size < length) {
            const int next = (size + page - 1) / page;
            std::fill(live.begin() + next, live.begin() + (length + page - 1) / page, uint8_t{});
            std::fill(data.begin() + size, data.begin() + next * page, Pair{});
        }
        // Only a physical cut creates a discontinuity. Soften both sides
        // once, leaving continuous notes untouched on every normal lap.
        const int join = std::min(length, size);
        for (int n = 0; n < edge; ++n) {
            const float taper = smooth(static_cast<float>(n) / static_cast<float>(edge));
            store(n, read(n) * taper);
            store(join - 1 - n, read(join - 1 - n) * taper);
        }
        length = size;
    }
};

float pole(double rate, double hz) noexcept {
    return static_cast<float>(1 - std::exp(-tau * hz / rate));
}

struct Oxide {
    Pair low, high, bump, dc, history;
    float lowK = 0, highK = 0, bumpK = 0, dcK = 0;
    void prepare(double rate) noexcept {
        lowK = pole(rate, 4900);
        highK = pole(rate, 9800);
        bumpK = pole(rate, 155);
        dcK = pole(rate, 21);
    }
    void reset() noexcept { low = high = bump = dc = history = {}; }

    static float bend(float x, float prev) noexcept {
        // Slightly different slopes on the two halves, with remanence.
        const float drive = (x > 0 ? 2.7f : 2.2f) * x + 0.34f * prev;
        return x / std::sqrt(1.0f + drive * drive);
    }

    Pair age(Pair x, float wear) noexcept {
        low = low + (x - low) * lowK;
        high = high + (low - high) * highK;
        bump = bump + (high - bump) * bumpK;
        // Convex low shelf before the DC blocker. The bump cannot grow
        // without bound, even with no decay set on the feedback control.
        const Pair flux = high * 0.905f + bump * 0.087f;
        const Pair y { bend(flux.l, history.l), bend(flux.r, history.r) };
        history = flux;
        dc = dc + (y - dc) * dcK;
        return x + (y - dc - x) * wear;
    }
};

// Short, damped, orthogonal four-line chamber, entirely outside the reels.
struct Chamber {
    struct Line {
        std::vector<float> data;
        size_t head = 0, valid = 0;
        float tone = 0;
        float read(float coefficient) noexcept {
            const float x = valid == data.size() ? data[head] : 0;
            tone += coefficient * (x - tone);
            return tone;
        }
        void write(float x) noexcept {
            data[head] = clean(x);
            if (++head == data.size()) head = 0;
            if (valid < data.size()) ++valid;
        }
    };
    std::array<Line, 4> lines;
    float k = 0;

    void prepare(double rate) {
        constexpr std::array ms { 29.7, 37.3, 43.1, 53.9 };
        k = pole(rate, 4100);
        for (size_t i = 0; i < lines.size(); ++i)
            lines[i].data.resize(static_cast<size_t>(std::lround(ms[i] * rate / 1000)));
    }
    void reset() noexcept {
        for (auto& line : lines) {
            line.valid = line.head = 0;
            line.tone = 0;
        }
    }
    Pair tick(Pair x) noexcept {
        const float a = lines[0].read(k), b = lines[1].read(k);
        const float c = lines[2].read(k), d = lines[3].read(k);
        lines[0].write(x.l + 0.34f * (a + b + c + d));
        lines[1].write(x.r + 0.34f * (a - b + c - d));
        lines[2].write(x.r + 0.34f * (a + b - c - d));
        lines[3].write(x.l + 0.34f * (a - b - c + d));
        return { (a + c - d) * 0.105f, (b + d - c) * 0.105f };
    }
};

float shade(float x) noexcept {
    return std::sqrt(std::min(1.0f, std::max(0.0f, 4.2f * x)));
}

struct Osc {
    double phase = 0, delta = 0;
    float next() noexcept {
        phase += delta;
        if (phase >= 1) phase -= 1;
        const float x = 2 * static_cast<float>(phase) - 1;
        const float s = 4 * x * (1 - std::abs(x));
        return s * (0.775f + 0.225f * std::abs(s));
    }
};

struct Flake {
    float centre = 0, radiusInv = 0, depth = 0, damage = 0;
};

// One traversal writes each cell once, even through a dead stop. The
// delayed write gives the sinc both sides of the incoming waveform and
// keeps the read head's trailing taps clear of the freshly written cells.
struct Print {
    Pair signal;
    double position = 0;
    float speed = 0, gain = 0, feedback = 0, cross = 0, wear = 0, loss = 0;
    float fresh = 0;
};

struct Reel {
    Tape tape;
    Oxide oxide;
    Osc wow, roll, flutter;
    std::array<Flake, 128> flakes {};
    int previousFlake = -1;
    float slotScale = 0, seamScale = 0;
    Ramp record, levelL, levelR, edit, clear;
    double pos = 0;
    int requested = 0, delay = 0, slew = 0, edge = 0;
    static constexpr unsigned mask = 1023;
    std::array<Print, mask + 1> history {};
    unsigned cursor = 0, filled = 0;
    std::array<float, kTapeBins> peaks {}, ages {};
    int bin = -1;
    float pressure = 0, pressureK = 0, binAge = 0, peak = 0, fresh = 0;
    float energy = 0, bleedIn = 0, dropout = 0, speed = 0, rec = 0;
    float readGain = 0, writeGain = 0, envelope = 0;
    Pair playback;
    bool clearing = false;

    void prepare(double rate, size_t i) {
        tape.prepare(static_cast<int>(rate * kMaxLoopSeconds));
        oxide.prepare(rate);
        pressureK = pole(rate, 180);
        delay = static_cast<int>(rate * 0.0025);
        slew = static_cast<int>(rate * 0.009);
        edge = static_cast<int>(rate * 0.003);
        seamScale = 1.0f / static_cast<float>(edge);
        slotScale = static_cast<float>(1.0 / (0.203 * rate));
        envelope = static_cast<float>(std::exp(-1.0 / (rate * 0.095)));
        const double n = static_cast<double>(i);
        wow.delta = (0.217 + n * 0.047) / rate;
        roll.delta = (0.716 + n * 0.113) / rate;
        flutter.delta = (5.71 + n * 1.328) / rate;
        uint32_t seed = 193939u * static_cast<unsigned>(i + 1);
        auto rand01 = [&seed] {
            seed = 1664525u * seed + 1013904223u;
            return static_cast<float>(seed >> 8) / 16777216.0f;
        };
        for (auto& f : flakes) {
            f.centre = 0.28f + 0.44f * rand01();
            f.radiusInv = 1 / (0.045f + 0.222f * rand01());
            f.depth = rand01();
        }
    }

    void reset(size_t i) noexcept {
        tape.clear();
        tape.length = 0;
        oxide.reset();
        pressure = 0;
        wow.phase = 0.183 * static_cast<double>(i);
        roll.phase = 0.291 * static_cast<double>(i);
        flutter.phase = 0.17 * static_cast<double>(i);
        pos = 0;
        energy = bleedIn = dropout = speed = rec = 0;
        edit.set(1, 0);
        clear.set(1, 0);
        clearing = false;
        cursor = filled = 0;
        previousFlake = bin = -1;
        peaks.fill(0);
        ages.fill(0);
        for (auto& f : flakes) f.damage = 0;
    }

    void erase(LoopTelemetry& m) noexcept {
        tape.clear();
        m.reset();
        peaks.fill(0);
        ages.fill(0);
        energy = bleedIn = peak = fresh = 0;
        previousFlake = bin = -1;
        for (auto& f : flakes) f.damage = 0;
        filled = 0;
        oxide.reset();
        pressure = 0;
        clear.set(1, slew);
        clearing = false;
    }

    void startClear(int fade) noexcept {
        clearing = true;
        clear.set(0, fade);
    }

    void configure(const LoopSettings& p, double rate, bool initial) noexcept {
        requested = static_cast<int>(std::lround(rate * std::clamp(std::isfinite(p.lengthSeconds)
                                    ? p.lengthSeconds : 6.f, kMinLoopSeconds, kMaxLoopSeconds)));
        if (initial) tape.length = requested;
        const int time = initial ? 0 : slew;
        edit.set(requested == tape.length ? 1.f : 0.f, time);
        const float theta = (1 + std::clamp(clean(p.pan), -1.f, 1.f)) * (tau / 8);
        const float gain = p.muted ? 0 : unit(p.level) * std::numbers::sqrt2_v<float>;
        levelL.set(gain * std::cos(theta), time);
        levelR.set(gain * std::sin(theta), time);
    }

    void splice(LoopTelemetry& m) noexcept {
        const int old = tape.length;
        tape.splice(requested, edge);
        if (pos >= requested) pos = std::fmod(pos, static_cast<double>(requested));
        auto oldPeaks = peaks, oldAges = ages;
        for (size_t i = 0; i < peaks.size(); ++i) {
            const size_t j = i * static_cast<size_t>(requested) / static_cast<size_t>(old);
            peaks[i] = j < peaks.size() ? oldPeaks[j] : 0;
            ages[i] = j < ages.size() ? oldAges[j] : 0;
            m.level[i].store(peaks[i], relaxed);
            m.age[i].store(ages[i], relaxed);
        }
        oxide.reset();
        pressure = 0;
        filled = 0;
        bin = -1;
        edit.set(1, slew);
    }

    float flakesAtHead(float amount, bool held, float seam) noexcept {
        const float slot = static_cast<float>(pos) * slotScale;
        const int index = static_cast<int>(slot);
        if (previousFlake != index) {
            if (previousFlake >= 0 && !held) {
                auto& d = flakes[static_cast<size_t>(previousFlake)].damage;
                d += (1 - d) * amount * 0.19f;
            }
            previousFlake = index;
        }
        const auto& f = flakes[static_cast<size_t>(index)];
        const float x = std::abs(slot - static_cast<float>(index) - f.centre) * f.radiusInv;
        const float depth = smooth(1.7f * amount + f.depth - 1.12f);
        const float hole = depth * (0.32f + 0.66f * f.damage) * smooth(1 - x / (0.68f + f.damage * 0.32f));
        // A cut can land halfway through a flake. Bring that hole into
        // the splice breath smoothly from either direction.
        const float breath = 0.32f * amount * smooth(1 - seam * 0.093f);
        return breath + (1 - breath) * hole * smooth(seam * 0.14f);
    }

    Pair read(float motor, float wobble, float damage, bool held, LoopTelemetry& m,
              const Interpolator& sinc) noexcept {
        if (edit.next() <= 0 && requested != tape.length) splice(m);
        if (clear.next() <= 0 && clearing) erase(m);
        const float movement = 0.66f * wow.next() + 0.23f * roll.next() + 0.11f * flutter.next();
        speed = motor * (1 + movement * wobble);
        const float velocity = std::abs(speed);
        const float seam = static_cast<float>(std::min(pos, tape.length - pos)) * seamScale;
        dropout = flakesAtHead(damage, held || clearing, seam);
        readGain = clear.current * edit.current * smooth((velocity - 0.025f) * 4.3f);
        // Finish the write fade one print delay before moving the head,
        // or the last queued cells would leave a step on the next pass.
        const float writeEdit = smooth((edit.current - 0.30f) / 0.70f);
        writeGain = clearing ? 0 : writeEdit * clear.current * smooth((velocity - 0.15f) * 7.f);
        const int i = static_cast<int>(pos);
        const float t = static_cast<float>(pos - i);
        const Pair sample = sinc.sample(t, velocity > 1 ? 1 / velocity : 1,
                                        [this, i](int d) { return tape.read(i + d); });
        playback = sample * (readGain * (1 - dropout));
        energy = std::max(playback.peak(), energy * envelope);
        return playback * Pair { levelL.next(), levelR.next() };
    }

    void mark(int index, Pair sample, float input, LoopTelemetry& m) noexcept {
        const int cell = index * kTapeBins / tape.length;
        if (bin != cell) {
            bin = cell;
            binAge = ages[static_cast<size_t>(cell)];
            peak = fresh = 0;
        }
        if (sample.peak() <= peak && input <= fresh && peak > 0) return;
        peak = std::max(peak, sample.peak());
        fresh = std::max(fresh, input);
        const auto i = static_cast<size_t>(cell);
        peaks[i] = shade(peak);
        m.level[i].store(peaks[i], relaxed);
        const float renewal = std::min(1.0f, fresh / (peak + 0.00001f));
        ages[i] = peak < 1.e-6f ? 0 : (binAge + (1 - binAge) * 0.113f) * (1 - renewal);
        m.age[i].store(ages[i], relaxed);
    }

    static float overdub(float x, float drive) noexcept {
        const float excess = std::abs(x) - 0.62f;
        if (excess <= 0) return x;
        const float bent = 1 - 0.38f / (1 + excess / 0.38f);
        return std::copysign(std::min(1.f, std::abs(x) + drive * (bent - std::abs(x))), x);
    }

    void print(const Interpolator& sinc, LoopTelemetry& m, float beforeHold) noexcept {
        const unsigned time = cursor - static_cast<unsigned>(delay);
        const auto& frame = history[time & mask];
        if (frame.gain <= 0) return;
        const int step = frame.speed > 0 ? 1 : -1;
        const double end = frame.position + frame.speed;
        int cell = static_cast<int>(frame.position);
        if (step > 0 && cell < frame.position) ++cell;
        for (; step > 0 ? cell < end : cell > end; cell += step) {
            const int index = cell < 0 ? cell + tape.length : (cell >= tape.length ? cell - tape.length : cell);
            const float fraction = static_cast<float>((cell - frame.position) / frame.speed);
            const Pair incoming = sinc.sample(fraction, std::abs(frame.speed), [&](int d) {
                if (filled < static_cast<unsigned>(delay + Interpolator::taps / 2) && static_cast<int>(filled) - delay + d < 0)
                    return Pair{};
                return history[(time + static_cast<unsigned>(d)) & mask].signal;
            });
            const Pair old = tape.read(index);
            const Pair aged = frame.wear > 0 ? oxide.age(old, frame.wear) : old;
            const Pair bed = aged * (frame.feedback * (1 - frame.cross) * (1 - frame.loss));
            // Engage the safety knee with write current, never on a silent
            // return. Smooth across zero crossings of a hot overdub.
            const float excitation = smooth(incoming.peak() * 32.f);
            pressure += (excitation - pressure) * (excitation > pressure ? pressureK : pressureK * 0.08f);
            const float drive = smooth(pressure * 1.6f);
            Pair result { overdub(bed.l + incoming.l, drive), overdub(bed.r + incoming.r, drive) };
            const float gain = frame.gain * beforeHold;
            if (gain < 1) result = old + (result - old) * gain;
            tape.store(index, result);
            mark(index, result, frame.fresh * gain, m);
        }
    }

    void advance(Pair input, Pair incoming, float cross, float feedback, float wear,
                 float open, float beforeHold, const Interpolator& sinc, LoopTelemetry& m) noexcept {
        const float gain = writeGain * open;
        const Pair liveInput = input * record.next();
        rec = record.current * gain;
        bleedIn = std::max(bleedIn * envelope, incoming.peak() * gain);
        auto& frame = history[cursor & mask];
        frame = { gain > 0 ? liveInput + incoming : Pair{}, pos, speed, gain, feedback, cross, wear,
                  dropout * 0.40f, liveInput.peak() };
        if (filled >= static_cast<unsigned>(delay) && !clearing) print(sinc, m, beforeHold);
        if (filled < mask) ++filled;
        ++cursor;
        pos += speed;
        if (pos >= tape.length) pos -= tape.length;
        if (pos < 0) pos += tape.length;
    }

    void publish(LoopTelemetry& m, double rate) noexcept {
        m.position.store(static_cast<float>(pos / tape.length), relaxed);
        m.speed.store(speed, relaxed);
        m.length.store(static_cast<float>(tape.length / rate), relaxed);
        m.energy.store(shade(energy), relaxed);
        m.bleedIn.store(shade(bleedIn), relaxed);
        m.dropout.store(dropout, relaxed);
        m.recordGain.store(rec, relaxed);
    }
};
} // namespace

struct SpoolEngine::Impl {
    std::array<Reel, kNumLoops> loops;
    Interpolator sinc;
    Chamber chamber;
    Ramp motor, lever, feedback, wear, flutter, dropouts, bleed, room, mix, output, roomTail;
    double rate = 48000;
    float decay = 0, inPeak = 0;
    Pair outPeak;
    int tick = 0, interval = 0, brake = 0, slew = 0, fade = 0, holdEdge = 0;
    int sinceSeal = 0, sinceOpen = 0;
    unsigned pedals = 0;
    bool initial = true, held = false, clearingAll = false;

    void prepare(double sr) {
        rate = std::isfinite(sr) ? std::clamp(sr, 8000., 384000.) : 48000;
        decay = static_cast<float>(std::exp(-1.0 / (0.16 * rate)));
        interval = static_cast<int>(rate * 0.004);
        brake = static_cast<int>(rate * 0.34);
        slew = static_cast<int>(rate * 0.013);
        fade = static_cast<int>(rate * 0.212);
        holdEdge = static_cast<int>(rate * 0.0025);
        sinc.prepare();
        chamber.prepare(rate);
        for (size_t i = 0; i < loops.size(); ++i) loops[i].prepare(rate, i);
        reset();
    }

    void reset() noexcept {
        for (size_t i = 0; i < loops.size(); ++i) loops[i].reset(i);
        chamber.reset();
        roomTail.set(1, 0);
        sinceSeal = sinceOpen = holdEdge;
        tick = 0;
        pedals = 0;
        inPeak = 0;
        outPeak = {};
        initial = true;
        held = clearingAll = false;
    }

    void controls(const SpoolParamSnapshot& p) noexcept {
        const int time = initial ? 0 : slew;
        const float direction = p.motor ? (p.reverse ? -1.f : 1.f) : 0;
        motor.set(direction, initial ? 0 : std::max(1, static_cast<int>(
                         std::abs(direction - motor.current) * static_cast<float>(brake))));
        lever.set(std::exp2(std::clamp(clean(p.varispeed), -12.f, 12.f) / 12),
                  initial ? 0 : static_cast<int>(rate * 0.28));
        feedback.set(unit(p.feedback), time);
        wear.set(unit(p.wear), time);
        const float f = unit(p.flutter);
        flutter.set(f * (0.006f + 0.07f * f), time);
        dropouts.set(unit(p.dropouts), time);
        bleed.set(0.134f * unit(p.bleed), time);
        room.set(unit(p.room), time);
        mix.set(unit(p.mix), time);
        output.set(juce::Decibels::decibelsToGain(std::clamp(std::isfinite(p.outputDb) ? p.outputDb : 0.f,
                                                             -24.f, 6.f)), time);
        for (size_t i = 0; i < loops.size(); ++i) {
            loops[i].configure(p.loops[i], rate, initial);
            loops[i].record.set(p.record && p.loops[i].armed ? 1.f : 0.f, time);
        }
    }

    void command(const UiAudioCommand& cmd) noexcept {
        if (cmd.type == UiAudioCommand::Type::ClearAll) {
            for (auto& loop : loops) loop.startClear(fade);
            clearingAll = true;
            roomTail.set(0, fade);
        } else if (juce::isPositiveAndBelow(cmd.loop, kNumLoops))
            loops[static_cast<size_t>(cmd.loop)].startClear(fade);
    }

    void controller(const juce::MidiMessageMetadata& event) noexcept {
        if (event.numBytes < 3 || (event.data[0] & 0xf0) != 0xb0) return;
        const unsigned bit = 1u << (event.data[0] & 15);
        if (event.data[1] == 64) {
            if (event.data[2] >= 64) pedals |= bit;
            else pedals &= ~bit;
        } else if (event.data[1] == 121) pedals &= ~bit;
    }

    Pair render(Pair input, bool seal, SpoolTelemetry& meters) noexcept {
        if (held != seal) {
            held = seal;
            if (held) sinceSeal = 0;
            else sinceOpen = 0;
        }
        // Taper the uncommitted edge on the approach to Hold. No sample
        // from the pedal-down interval is ever admitted into the print.
        const float before = sinceSeal < holdEdge
            ? 1 - smooth(static_cast<float>(sinceSeal++) / static_cast<float>(holdEdge)) : 1;
        const float open = held ? 0 : (sinceOpen < holdEdge
            ? smooth(static_cast<float>(sinceOpen++) / static_cast<float>(holdEdge)) : 1);
        const float speed = motor.next() * lever.next();
        const float fb = feedback.next(), dirt = wear.next(), wobble = flutter.next();
        const float damage = dropouts.next(), send = bleed.next();
        Pair wet {};
        for (size_t i = 0; i < loops.size(); ++i)
            wet = wet + loops[i].read(speed, wobble, damage, held, meters.loops[i], sinc);
        for (size_t i = 0; i < loops.size(); ++i) {
            const float left = i == 0 ? 0.35f * send : send;
            const float right = i == 3 ? 0.35f * send : send;
            // Each row and column of this coupling matrix sums to one.
            const Pair neighbours = (loops[(i + 3) % 4].playback * left
                                   + loops[(i + 1) % 4].playback * right) * fb;
            loops[i].advance(input, neighbours, left + right, fb, dirt, open, before, sinc, meters.loops[i]);
        }
        if (roomTail.next() <= 0 && clearingAll) {
            chamber.reset();
            clearingAll = false;
            roomTail.set(1, slew);
        }
        wet = wet + chamber.tick(wet) * (room.next() * roomTail.current);
        const float balance = mix.next();
        const Pair sum = (input * std::min(1.f, 2 * (1 - balance)) + wet * std::min(1.f, 2 * balance))
                       * output.next();
        return { limit(sum.l), limit(sum.r) };
    }

    void publish(SpoolTelemetry& m) noexcept {
        for (size_t i = 0; i < loops.size(); ++i) loops[i].publish(m.loops[i], rate);
        m.speed.store(motor.current * lever.current, relaxed);
        m.pedal.store(pedals != 0, relaxed);
        m.frozen.store(held, relaxed);
        m.inPeak.store(inPeak, relaxed);
        m.outPeakL.store(outPeak.l, relaxed);
        m.outPeakR.store(outPeak.r, relaxed);
    }

    void process(juce::AudioBuffer<float>& audio, int inputs, const juce::MidiBuffer& midi,
                 const SpoolParamSnapshot& p, SpoolTelemetry& meters, LockFreeCommandQueue<64>& commands) noexcept {
        if (interval == 0 || audio.getNumChannels() == 0) return;
        if (initial) meters.reset();
        controls(p);
        initial = false;
        UiAudioCommand cmd;
        while (commands.pop(cmd)) command(cmd);

        auto event = midi.cbegin();
        const auto end = midi.cend();
        float* left = audio.getWritePointer(0);
        float* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        for (int n = 0; n < audio.getNumSamples(); ++n) {
            while (event != end && (*event).samplePosition <= n) controller(*event++);
            const Pair input { clean(left[n]), clean(inputs > 1 && right ? right[n] : left[n]) };
            Pair out = render(input, p.freeze || pedals != 0, meters);
            if (!right) out.l = out.r = (out.l + out.r) * 0.5f;
            left[n] = out.l;
            if (right) right[n] = out.r;
            inPeak = std::max(inPeak * decay, input.peak());
            outPeak.l = std::max(outPeak.l * decay, std::abs(out.l));
            outPeak.r = std::max(outPeak.r * decay, std::abs(out.r));
            if (++tick == interval) {
                publish(meters);
                tick = 0;
            }
        }
        if (tick != 0) publish(meters);
    }
};

SpoolEngine::SpoolEngine() = default;
SpoolEngine::~SpoolEngine() = default;
void SpoolEngine::prepare(double sampleRate) {
    if (!impl) impl = std::make_unique<Impl>();
    impl->prepare(sampleRate);
}
void SpoolEngine::reset() noexcept { if (impl) impl->reset(); }

void SpoolEngine::processBlock(juce::AudioBuffer<float>& audio, int inputChannels, const juce::MidiBuffer& midi,
                               const SpoolParamSnapshot& controls, SpoolTelemetry& telemetry,
                               LockFreeCommandQueue<64>& commands) noexcept {
    juce::ScopedNoDenormals noDenormals;
    if (impl) impl->process(audio, inputChannels, midi, controls, telemetry, commands);
}
} // namespace spool
