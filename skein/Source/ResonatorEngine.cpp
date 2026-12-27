#include "ResonatorEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace skein {
namespace {

constexpr float tau = 2.0f * std::numbers::pi_v<float>;
constexpr int tickSamples = 32;
constexpr double catchSeconds = 0.280;
constexpr size_t partialCount = 4;
constexpr auto relaxed = std::memory_order_relaxed;
using Params = ResonatorParamSnapshot;
using Notes = std::array<int, kNumSympatheticStrings>;

float clean(float value) noexcept { return std::isfinite(value) ? value : 0.0f; }
float unit(float value) noexcept { return std::clamp(clean(value), 0.0f, 1.0f); }
float pole(float hz, float dt) noexcept { return 1.0f - std::exp(-tau * hz * dt); }
float hzFor(int key) noexcept { return 440.0f * std::exp2(static_cast<float>(key - 69) / 12.0f); }

struct Stereo {
    float l = 0.0f, r = 0.0f;
    float mid() const noexcept { return 0.5f * (l + r); }
    void meter(Stereo sample) noexcept {
        l = std::max(l, std::abs(sample.l));
        r = std::max(r, std::abs(sample.r));
    }
};

struct Controls {
    using Ramp = juce::SmoothedValue<float>;
    Ramp sensitivity, material, brightness, decay, body, sympathy, age, space, mix, level;

    void target(const Params& p, double rate, bool initial) noexcept {
        const auto set = [rate, initial](Ramp& ramp, float value, double time = 0.020) {
            if (initial) {
                ramp.reset(rate, time);
                ramp.setCurrentAndTargetValue(value);
            } else {
                ramp.setTargetValue(value);
            }
        };
        set(sensitivity, unit(p.sensitivity));
        set(material, unit(p.material), 0.095);
        set(brightness, unit(p.brightness));
        set(decay, std::clamp(clean(p.decay), 0.25f, 14.0f));
        set(body, unit(p.body));
        set(sympathy, unit(p.sympathy));
        set(age, unit(p.age));
        set(space, unit(p.space));
        set(mix, unit(p.mix));
        set(level, juce::Decibels::decibelsToGain(std::clamp(clean(p.outputDb), -24.0f, 6.0f)));
    }

    void advance(Params& p) noexcept {
        p.sensitivity = sensitivity.getNextValue();
        p.material = material.getNextValue();
        p.brightness = brightness.getNextValue();
        p.decay = decay.getNextValue();
        p.body = body.getNextValue();
        p.sympathy = sympathy.getNextValue();
        p.age = age.getNextValue();
        p.space = space.getNextValue();
        p.mix = mix.getNextValue();
    }
};

// The detector is a side chain only. Low-pass and decimate to 6-12 kHz so
// even at 192 kHz the YIN window and cost per second stay small. A mirrored
// ring gives both halves of each difference calculation contiguous storage.
struct Tracker {
    static constexpr int capacity = 384;
    std::array<float, 2 * capacity> ring {};
    std::array<float, capacity / 2 + 1> difference {};
    std::array<float, 4> filter {};
    int stride = 1, divider = 0, index = 0, hop = 0, countdown = 0, window = 0, minLag = 0;
    float rate = 0.0f, lowPass = 0.0f, confidence = 0.0f;
    int note = 50, candidate = 50, agreements = 0;
    bool acquired = false;

    void prepare(float inputRate) noexcept {
        *this = {};
        stride = std::max(1, static_cast<int>(std::ceil(inputRate / 12000.0f)));
        rate = inputRate / static_cast<float>(stride);
        lowPass = pole(1550.0f, 1.0f / inputRate);
        hop = static_cast<int>(std::round(rate / 187.5f));
        minLag = static_cast<int>(rate / 650.0f);
        window = static_cast<int>(std::ceil(rate / 75.0f)) + 2;
        countdown = 2 * window;
    }

    void unvoiced() noexcept {
        agreements = 0;
        confidence *= 0.78f;
        if (confidence < 0.001f) confidence = 0.0f;
    }

    void estimate() noexcept {
        const auto* recent = ring.data() + index + capacity - window;
        float energy = 0.0f;
        for (int i = 0; i < window; ++i) energy += recent[i] * recent[i];
        if (energy < 1.0e-8f * static_cast<float>(window)) return unvoiced();

        // Cumulative mean normalised difference. Take the first convincing
        // valley, not the global minimum at a multiple of the true period.
        float sum = 0.0f;
        difference[0] = 1.0f;
        for (int lag = 1; lag <= window; ++lag) {
            float d = 0.0f;
            for (int i = 0; i < window; ++i) {
                const float error = recent[i] - recent[i - lag];
                d += error * error;
            }
            sum += d;
            const size_t j = static_cast<size_t>(lag);
            difference[j] = sum > 1.0e-12f ? d * static_cast<float>(lag) / sum : 1.0f;
            if (lag <= minLag) continue;
            const float a = difference[j - 2], b = difference[j - 1], c = difference[j];
            if (b >= 0.16f || b > a || b >= c) continue;
            const float fraction = 0.5f * (a - c) / std::max(1.0e-9f, a + c - 2.0f * b);
            const float hz = rate / (static_cast<float>(lag - 1) + fraction);
            if (hz < 74.5f || hz > 655.0f) return unvoiced();
            const float key = 69.0f + 12.0f * std::log2(hz / 440.0f);
            const int nearest = static_cast<int>(std::round(key));
            const int next = acquired && std::abs(key - static_cast<float>(note)) < 0.66f
                           ? note : nearest;
            if (next != candidate) {
                candidate = next;
                agreements = 0;
            }
            agreements = std::min(3, agreements + 1);
            if (agreements == 3) {
                note = candidate;
                acquired = true;
                confidence += 0.42f * (1.0f - b - confidence);
            } else {
                confidence *= 0.90f;
            }
            return;
        }
        unvoiced();
    }

    void push(float sample) noexcept {
        for (auto& stage : filter) {
            stage += lowPass * (sample - stage);
            sample = stage;
        }
        if (++divider < stride) return;
        divider = 0;
        ring[static_cast<size_t>(index)] = ring[static_cast<size_t>(index + capacity)] = sample;
        if (++index == capacity) index = 0;
        if (--countdown == 0) {
            estimate();
            countdown = hop;
        }
    }
};

// Most recent held MIDI note has priority. Keep channel identity so lifting
// one keyboard doesn't cancel the same key held on another.
struct Keys {
    std::array<uint64_t, 16 * 128> held {};
    uint64_t serial = 0;
    int latest = -1;

    void message(juce::MidiMessageMetadata event) noexcept {
        if (event.numBytes < 3) return;
        const auto* data = event.data;
        const int status = data[0] & 0xf0;
        const int key = data[1] & 127;
        const int base = (data[0] & 15) * 128;
        const int slot = base + key;
        if (status == 0x90 && data[2] != 0) {
            held[static_cast<size_t>(slot)] = ++serial;
            latest = slot;
            return;
        }
        if (status == 0x80 || status == 0x90) {
            held[static_cast<size_t>(slot)] = 0;
            if (slot != latest) return;
        } else if (status == 0xb0 && (key == 120 || key == 123)) {
            std::fill_n(held.begin() + base, 128, uint64_t{});
        } else {
            return;
        }
        latest = -1;
        uint64_t newest = 0;
        for (size_t i = 0; i < held.size(); ++i) {
            if (held[i] > newest) {
                newest = held[i];
                latest = static_cast<int>(i);
            }
        }
    }

    int root(int tracked) const noexcept {
        int key = latest >= 0 ? latest % 128 : tracked;
        // The harp has a bass register. Octave-fold rather than clamping
        // A3, B3, C4 etc. to the same G3.
        while (key > 55) key -= 12;
        while (key < 36) key += 12;
        return key;
    }
};

// A rotation in velocity / scaled displacement coordinates. Double precision
// matters here: a rounded float pole at unity can slowly amplify a held chord.
struct Mode {
    double velocity = 0.0, displacement = 0.0, c = 0.0, s = 0.0;
    float coupling = 0.0f, pickup = 0.0f;

    void tune(float hz, float t60, float weight, float dt, float free, float loss) noexcept {
        const double cycles = static_cast<double>(hz) * dt;
        const double angle = 2.0 * std::numbers::pi * std::min(cycles, 0.45);
        const double radius = std::exp(-6.907755278982137 * dt * free / t60);
        const double damped = radius * std::exp(-static_cast<double>(loss) * dt);
        c = damped * std::cos(angle);
        s = damped * std::sin(angle);
        // Peak response at resonance is independent of the pole radius.
        // Closing the loss port also closes the excitation port on Freeze.
        pickup = weight * unit((0.45f - static_cast<float>(cycles)) * 20.0f);
        coupling = static_cast<float>(2.0 * (1.0 - radius)) * pickup;
    }

    float step(float input, float pluck = 0.0f) noexcept {
        const double v = velocity;
        velocity = c * v - s * displacement + (coupling * input + pickup * pluck);
        displacement = s * v + c * displacement;
        return static_cast<float>(velocity);
    }

    double power() const noexcept {
        return 0.5 * (velocity * velocity + displacement * displacement);
    }
};

struct Material {
    std::array<float, partialCount> ratio {}, time {}, weight {};

    void update(const Params& p) noexcept {
        constexpr std::array<float, partialCount> wood  { 1.0f, 2.006f, 3.034f, 4.24f };
        constexpr std::array<float, partialCount> wire  { 1.0f, 2.001f, 3.004f, 4.0105f };
        constexpr std::array<float, partialCount> glass { 1.0f, 2.32f, 3.85f, 5.43f };
        constexpr std::array<float, partialCount> stone { 1.0f, 2.756f, 5.404f, 8.933f };
        const auto morph = [m = p.material](float a, float b, float c, float d) {
            if (m < 0.33f) return std::lerp(a, b, m / 0.33f);
            if (m < 0.67f) return std::lerp(b, c, (m - 0.33f) / 0.34f);
            return std::lerp(c, d, (m - 0.67f) / 0.33f);
        };
        const float damping = morph(0.74f, 0.22f, 0.08f, 0.15f) * (1.56f - p.brightness);
        const float ring = p.decay * morph(0.82f, 1.0f, 1.12f, 1.20f);
        const float tilt = morph(1.19f, 0.88f, 0.67f, 0.78f) + 0.85f * (0.50f - p.brightness);
        float sum = 0.0f;
        for (size_t i = 0; i < partialCount; ++i) {
            const float n = static_cast<float>(i);
            ratio[i] = morph(wood[i], wire[i], glass[i], stone[i]);
            time[i] = ring / (1.0f + damping * n * (1.0f + 0.14f * n));
            weight[i] = std::pow(1.0f + n, -tilt);
            sum += weight[i] * weight[i];
        }
        const float gain = 1.18f / std::sqrt(sum);
        for (auto& level : weight) level *= gain;
    }
};

struct Bank {
    std::array<Mode, partialCount> modes {};
    float root = 0.0f;

    void tune(const Material& shape, float drift, float dt, float free, float loss) noexcept {
        for (size_t i = 0; i < modes.size(); ++i) {
            const float hz = root * drift * shape.ratio[i];
            modes[i].tune(hz, shape.time[i] / (1.0f + 0.00006f * hz), shape.weight[i], dt, free, loss);
        }
    }

    float render(float input, float pluck) noexcept {
        float signal = 0.0f;
        for (auto& mode : modes) signal += mode.step(input, pluck);
        return signal;
    }

    double power() const noexcept {
        double sum = 0.0;
        for (const auto& mode : modes) sum += mode.power();
        return sum;
    }
};

struct String {
    Bank current, previous;
    Stereo pan;
    float offset = 0.0f, driftPhase = 0.0f, driftRate = 0.0f;
    float energy = 0.0f, velocity = 0.0f, contact = 1.0f;

    void prepare(size_t i) noexcept {
        const float index = static_cast<float>(i);
        offset = 0.78f * (2.0f * index / 11.0f - 1.0f);
        pan = { std::sqrt(0.5f - 0.5f * offset), std::sqrt(0.5f + 0.5f * offset) };
        driftPhase = std::fmod(index * 2.40f, tau);
        driftRate = 0.107f + 0.018f * index;
    }

    void strum(float strength) noexcept {
        velocity = 0.265f * unit(strength);
        contact = 0.0f;
    }

    void render(Stereo& output, float mid, float side, float currentGain, float oldGain,
                float step, float fall) noexcept {
        float pluck = 0.0f;
        if (contact < 1.0f) {
            const float t = std::min(1.0f, contact + 0.5f * step);
            pluck = velocity * step * 6.0f * t * (1.0f - t);
            contact += step;
        }
        float signal = currentGain * current.render(mid + offset * side, pluck);
        if (oldGain > 0.0f) signal += oldGain * previous.render(0.0f, 0.0f);
        energy = std::max(std::abs(signal), energy * fall);
        output.l += signal * pan.l;
        output.r += signal * pan.r;
    }
};

struct Harp {
    std::array<String, kNumSympatheticStrings> strings {};
    Notes notes {};
    float blend = 1.0f, hold = 0.0f, fall = 0.0f, pluckStep = 0.0f, dt = 0.0f;
    int capture = -1;
    bool frozen = false, releasing = false;
    float fadeStep = 0.0f;

    void prepare(float seconds) noexcept {
        *this = {};
        dt = seconds;
        fall = std::exp(-12.0f * dt);
        pluckStep = std::min(0.5f, dt * 2900.0f);
        for (size_t i = 0; i < strings.size(); ++i) strings[i].prepare(i);
    }

    double power() const noexcept {
        double sum = 0.0;
        for (const auto& string : strings) {
            sum += string.current.power();
            if (blend < 1.0f) sum += string.previous.power();
        }
        return sum;
    }

    void latch(bool enabled) noexcept {
        if (enabled == frozen) return;
        frozen = enabled;
        // A preset loaded with Freeze already on has nothing to hold. Arm
        // it for the first 300 ms of actual excitation, even after silence.
        capture = enabled && power() < 1.0e-9 ? 0 : -1;
    }

    bool locked() const noexcept { return frozen && capture < 0; }

    void retune(const Notes& next, float decay) noexcept {
        if (next == notes) return;
        if (blend < 1.0f) {
            // A third key needs the old bank. Finish the overlap first.
            fadeStep = dt / 0.038f;
            return;
        }
        // The player may have changed key under a held chord. On release
        // let that chord ring out at its own pitch while the new harp
        // starts from rest and responds immediately.
        releasing = hold > 0.0f;
        fadeStep = dt / (releasing ? decay : 0.038f);
        if (notes[0] != 0) blend = 0.0f;
        for (size_t i = 0; i < strings.size(); ++i) {
            auto& string = strings[i];
            string.previous = string.current;
            string.current = {};
            string.current.root = hzFor(next[i]);
        }
        notes = next;
    }

    void update(const Params& p, int root) noexcept {
        const double meanSquare = power();
        if (capture == 0 && meanSquare > 1.0e-8) capture = static_cast<int>(0.30f / dt);
        if (capture > 0 && (capture -= tickSamples) <= 0) capture = -1;
        if (! locked())
            retune(getHarpMidiNotes(static_cast<HarpTuning>(p.harpTuning), p.harpKey, p.harpOctave, root),
                   p.decay);

        const float step = tickSamples * dt / 0.014f;
        hold = std::clamp(hold + (locked() ? step : -step), 0.0f, 1.0f);
        // Sum of the modal mean squares estimates energy independently of
        // instantaneous beating. Above the knee add loss only, never gain.
        const float excess = std::max(0.0f, static_cast<float>(meanSquare) / 0.16f - 1.0f);
        const float loss = 16.0f * excess / (1.0f + excess);
        Material shape;
        shape.update(p);
        for (auto& string : strings) {
            string.driftPhase += tau * string.driftRate * tickSamples * dt;
            if (string.driftPhase >= tau) string.driftPhase -= tau;
            const float drift = 1.0f + (0.0021f * p.age + 0.00028f * hold) * std::sin(string.driftPhase);
            string.current.tune(shape, drift, dt, 1.0f - hold, loss);
            if (blend < 1.0f) string.previous.tune(shape, drift, dt, 1.0f - hold, loss);
        }
    }

    Stereo render(Stereo input) noexcept {
        // Preserve both sides of an in-progress crossfade if Freeze lands
        // between two notes. Coalesce any further changes until it finishes.
        const float weight = unit(blend * blend * (3.0f - 2.0f * blend));
        const float newGain = releasing ? 1.0f : weight;
        Stereo halo;
        for (auto& string : strings)
            string.render(halo, input.mid(), 0.5f * (input.r - input.l), newGain, 1.0f - weight, pluckStep, fall);
        if (! locked()) blend = std::min(1.0f, blend + fadeStep);
        return halo;
    }
};

struct Body {
    std::array<Mode, 3> modes {};

    void prepare(float dt) noexcept {
        modes = {};
        modes[0].tune(185.0f, 0.083f, 1.0f, dt, 1.0f, 0.0f);
        modes[1].tune(460.0f, 0.046f, 1.0f, dt, 1.0f, 0.0f);
        modes[2].tune(960.0f, 0.026f, 1.0f, dt, 1.0f, 0.0f);
    }

    Stereo render(Stereo in, float amount) noexcept {
        const float mid = in.mid();
        const float a = modes[0].step(mid), b = modes[1].step(mid), c = modes[2].step(mid);
        const float through = 1.0f - 0.16f * amount;
        return { through * in.l + amount * (0.65f * a + 0.47f * b + 0.33f * c),
                 through * in.r + amount * (0.58f * a + 0.54f * b + 0.30f * c) };
    }
};

// Four unequal delays, gently moving taps, an orthonormal Hadamard matrix
// and lossy feedback. Only prepare() changes the size of the delay lines.
struct Chamber {
    struct Line {
        std::vector<float> memory;
        int write = 0, valid = 0;
        float nominal = 0.0f, delay = 0.0f, slope = 0.0f, phase = 0.0f, damped = 0.0f;

        float read() noexcept {
            delay += slope;
            const int whole = static_cast<int>(delay);
            if (valid <= whole) return 0.0f;
            const int size = static_cast<int>(memory.size());
            const int index = write >= whole ? write - whole : write + size - whole;
            const int before = index == 0 ? size - 1 : index - 1;
            return std::lerp(memory[static_cast<size_t>(index)], memory[static_cast<size_t>(before)],
                             delay - static_cast<float>(whole));
        }

        void store(float input, float reflection, float filterCoeff, float feedback) noexcept {
            damped += filterCoeff * (reflection - damped);
            memory[static_cast<size_t>(write)] = input + feedback * damped;
            const int size = static_cast<int>(memory.size());
            if (++write == size) write = 0;
            if (valid < size) ++valid;
        }
    };

    std::array<Line, 4> lines;
    float filter = 0.0f;

    void prepare(float rate) {
        constexpr std::array<float, 4> times { 0.0269f, 0.0331f, 0.0413f, 0.0527f };
        for (size_t i = 0; i < lines.size(); ++i) {
            lines[i].nominal = rate * times[i];
            lines[i].memory.resize(static_cast<size_t>(rate * (times[i] + 0.00015f)) + 4);
        }
    }

    void clear() noexcept {
        // Invalidate history in constant time for UI panic.
        for (size_t i = 0; i < lines.size(); ++i) {
            auto& line = lines[i];
            line.write = line.valid = 0;
            line.delay = line.nominal;
            line.slope = line.damped = 0.0f;
            line.phase = static_cast<float>(i) * 1.45f;
        }
    }

    void update(float space, float dt) noexcept {
        filter = pole(4850.0f + 3300.0f * space, dt);
        for (size_t i = 0; i < lines.size(); ++i) {
            auto& line = lines[i];
            line.phase += tau * tickSamples * dt * (0.117f + 0.037f * static_cast<float>(i));
            if (line.phase > tau) line.phase -= tau;
            const float depth = (0.000033f + 0.000052f * space) / dt;
            line.slope = (line.nominal + depth * std::sin(line.phase) - line.delay) / tickSamples;
        }
    }

    Stereo render(Stereo in, float space) noexcept {
        const float a = lines[0].read(), b = lines[1].read();
        const float c = lines[2].read(), d = lines[3].read();
        const float feedback = 0.29f + 0.598f * space;
        lines[0].store( 0.65f * in.l, 0.5f * (a + b + c + d), filter, feedback);
        lines[1].store( 0.65f * in.r, 0.5f * (a - b + c - d), filter, feedback);
        lines[2].store(-0.65f * in.r, 0.5f * (a + b - c - d), filter, feedback);
        lines[3].store( 0.65f * in.l, 0.5f * (a - b - c + d), filter, feedback);
        const float through = 1.0f - 0.24f * space, wet = 0.29f * space;
        return { through * in.l + wet * (a + b + c - d),
                 through * in.r + wet * (a - b - c - d) };
    }
};

float driven(float input, float gain) noexcept {
    const float x = input * gain;
    return x / std::sqrt(1.0f + x * x);
}

float warm(float x, float age, float& dc, float highPass) noexcept {
    const float y = x + age * (0.15f - 0.42f * x) * (x * x / (1.0f + x * x));
    dc += highPass * (y - dc);
    return y - dc;
}

struct Limiter {
    static constexpr float ceiling = 0.935f;
    float envelope = ceiling, recovery = 0.0f;

    Stereo render(Stereo bus) noexcept {
        // Zero latency, linked channels. Below threshold the gain is exactly
        // one unless recovering from a previous overload.
        envelope = std::max({ ceiling, std::abs(bus.l), std::abs(bus.r), envelope * recovery });
        const float gain = ceiling / envelope;
        return { std::clamp(bus.l * gain, -ceiling, ceiling),
                 std::clamp(bus.r * gain, -ceiling, ceiling) };
    }
};

} // namespace

struct ResonatorEngine::Impl {
    Tracker tracker;
    Keys keys;
    Harp harp, outgoing;
    juce::SmoothedValue<float> catchFade { 1.0f };
    int pendingCatch = 0;
    unsigned pedalChannels = 0;
    Body body;
    Chamber chamber;
    Limiter limiter;
    Controls controls;
    Params p;
    Stereo inputDC, outputDC;
    std::atomic<bool> panic { false };
    float rate = 0.0f, dt = 0.0f, filter = 0.0f, activity = 0.0f;
    int tick = 0, scopePeriod = 1, scopeCountdown = 0;
    uint32_t scopePos = 0;
    bool initial = true;

    void silence() noexcept {
        harp.prepare(dt);
        catchFade.setCurrentAndTargetValue(1.0f);
        pendingCatch = 0;
        pedalChannels = 0;
        body.prepare(dt);
        chamber.clear();
        keys = {};
        inputDC = outputDC = {};
        activity = 0.0f;
        limiter.envelope = Limiter::ceiling;
        tick = 0;
    }

    void reset() noexcept {
        if (rate <= 0.0f) return;
        silence();
        tracker.prepare(rate);
        initial = true;
        scopePos = 0;
        scopeCountdown = scopePeriod;
        panic.store(false, relaxed);
    }

    bool freezeActive() const noexcept { return p.freeze || pedalChannels != 0; }

    void updateLatch() noexcept {
        if (! freezeActive()) pendingCatch = 0;
        harp.latch(freezeActive() && ! catchFade.isSmoothing());
    }

    void catchFreeze() noexcept {
        // A tap just ahead of the downbeat mustn't fade the pad into
        // silence. If nothing is played during the window, keep the pad.
        if (freezeActive()) pendingCatch = static_cast<int>(rate * catchSeconds);
    }

    void beginCatch() noexcept {
        pendingCatch = 0;
        // Keep the entire sounding harp (even a half-finished retune) at
        // its old pitch. The new one can follow Shadow independently.
        // A second tap extends capture without rewinding the crossfade.
        float start = 0.0f;
        if (catchFade.isSmoothing()) {
            start = catchFade.getCurrentValue();
        } else {
            outgoing = harp;
            harp.prepare(dt);
            tick = 0;
        }
        catchFade.reset(rate, catchSeconds);
        catchFade.setCurrentAndTargetValue(start);
        catchFade.setTargetValue(1.0f);
    }

    void midiEvent(juce::MidiMessageMetadata event) noexcept {
        keys.message(event);
        if (event.numBytes < 3 || (event.data[0] & 0xf0) != 0xb0) return;
        const int cc = event.data[1];
        if (cc != 64 && cc != 120 && cc != 121) return;
        const unsigned channel = 1u << (event.data[0] & 15u);
        const bool wasDown = (pedalChannels & channel) != 0;
        const bool down = cc == 64 && event.data[2] >= 64;
        if (down) pedalChannels |= channel;
        else pedalChannels &= ~channel;
        // Half-pedals can send a stream of values above the threshold.
        if (p.freeze && down && ! wasDown) catchFreeze();
        updateLatch();
    }

    void command(const UiAudioCommand& cmd) noexcept {
        if (cmd.type == UiAudioCommand::Type::AllNotesOff) {
            silence();
        } else if (cmd.type == UiAudioCommand::Type::CatchFreeze) {
            catchFreeze();
        } else if (cmd.type == UiAudioCommand::Type::StrumHarpString
                   && juce::isPositiveAndBelow(cmd.noteOrIndex, kNumSympatheticStrings)) {
            if (pendingCatch > 0 && unit(cmd.velocity) > 0.0f) beginCatch();
            harp.strings[static_cast<size_t>(cmd.noteOrIndex)].strum(cmd.velocity);
        }
    }

    Stereo frame(Stereo dry, bool mono) noexcept {
        controls.advance(p);
        const float gain = controls.level.getNextValue();
        inputDC.l += filter * (dry.l - inputDC.l);
        inputDC.r += filter * (dry.r - inputDC.r);
        const Stereo ac { dry.l - inputDC.l, dry.r - inputDC.r };
        // A little asymmetry keeps a wide, phase-inverted source trackable.
        tracker.push(0.55f * ac.l + 0.45f * ac.r);
        const float drive = 0.24f + 3.2f * p.sensitivity * p.sensitivity;
        const Stereo input { driven(ac.l, drive), driven(ac.r, drive) };
        activity = std::max({ std::abs(input.l), std::abs(input.r), activity * harp.fall });

        if (pendingCatch > 0) {
            --pendingCatch;
            if (p.sympathy > 0.0f && std::max(std::abs(dry.l), std::abs(dry.r)) > 1.0e-4f)
                beginCatch();
        }

        if (tick == 0) {
            auto live = p;
            // Even a 14 s string needs to build up in the short window.
            // The normalised resonant gain is independent of decay.
            if (catchFade.isSmoothing()) live.decay = std::min(live.decay, 1.6f);
            harp.update(live, keys.root(tracker.note));
            chamber.update(p.space, dt);
            tick = tickSamples;
        }
        --tick;

        const float send = 1.28f * p.sympathy;
        auto halo = harp.render({ send * input.l, send * input.r });
        if (catchFade.isSmoothing()) {
            const auto prior = outgoing.render({});
            const float x = catchFade.getNextValue();
            // Equal power for unrelated chords, with flat endpoints.
            const float fade = 0.25f * tau * x * x * (3.0f - 2.0f * x);
            const float oldGain = std::cos(fade), newGain = std::sin(fade);
            halo.l = oldGain * prior.l + newGain * halo.l;
            halo.r = oldGain * prior.r + newGain * halo.r;
            if (! catchFade.isSmoothing()) updateLatch();
        }
        const auto room = chamber.render(body.render(halo, p.body), p.space);
        const Stereo wet { warm(room.l, p.age, outputDC.l, filter),
                           warm(room.r, p.age, outputDC.r, filter) };
        const float angle = 0.25f * tau * p.mix;
        const float direct = p.mix >= 1.0f ? 0.0f : std::cos(angle);
        const float effect = std::sin(angle);
        Stereo output { gain * (dry.l * direct + wet.l * effect),
                        gain * (dry.r * direct + wet.r * effect) };
        if (mono) output.l = output.r = output.mid();
        return limiter.render(output);
    }

    Meters render(juce::AudioBuffer<float>& audio, int inputChannels, const juce::MidiBuffer& midi,
                  const Params& target, LockFreeCommandQueue<64>& commands, SkeinTelemetry& t) noexcept {
        if (rate <= 0.0f || audio.getNumChannels() == 0) {
            audio.clear();
            return {};
        }
        controls.target(target, rate, initial);
        initial = false;
        p.harpKey = std::clamp(target.harpKey, 0, 11);
        p.harpTuning = std::clamp(target.harpTuning, 0, 9);
        p.harpOctave = std::clamp(target.harpOctave, -1, 1);
        p.freeze = target.freeze;
        UiAudioCommand cmd;
        for (int i = 0; i < 64 && commands.pop(cmd); ++i) command(cmd);
        if (panic.exchange(false, std::memory_order_acquire)) silence();
        updateLatch();

        auto* left = audio.getWritePointer(0);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        for (int ch = 2; ch < audio.getNumChannels(); ++ch) audio.clear(ch, 0, audio.getNumSamples());
        Stereo inputPeak, outputPeak;
        auto event = midi.begin();
        const auto end = midi.end();
        const auto read = [](float x) { return std::clamp(clean(x), -16.0f, 16.0f); };
        for (int i = 0; i < audio.getNumSamples(); ++i) {
            while (event != end && (*event).samplePosition <= i) {
                midiEvent(*event);
                ++event;
            }
            const float l = inputChannels > 0 ? read(left[i]) : 0.0f;
            const Stereo input { l, inputChannels > 1 && right != nullptr ? read(right[i]) : l };
            inputPeak.meter(input);
            const auto output = frame(input, right == nullptr);
            left[i] = output.l;
            if (right != nullptr) right[i] = output.r;
            outputPeak.meter(output);
            if (--scopeCountdown <= 0) {
                scopeCountdown = scopePeriod;
                t.scope[scopePos].store(output.mid(), relaxed);
                scopePos = (scopePos + 1u) % SkeinTelemetry::kScopeSize;
            }
        }

        for (size_t i = 0; i < harp.strings.size(); ++i) {
            t.harpMidi[i].store(harp.notes[i], relaxed);
            t.harpEnergy[i].store(unit(4.0f * harp.strings[i].energy), relaxed);
        }
        t.scopeWritePos.store(scopePos, std::memory_order_release);
        t.droneActive.store(freezeActive(), relaxed);
        t.bowActivity.store(unit(activity), relaxed);
        t.outPeakL.store(outputPeak.l, relaxed);
        t.outPeakR.store(outputPeak.r, relaxed);
        return { inputPeak.l, inputPeak.r, tracker.note, unit(tracker.confidence) };
    }
};

ResonatorEngine::ResonatorEngine() : impl(std::make_unique<Impl>()) {}
ResonatorEngine::~ResonatorEngine() = default;

void ResonatorEngine::prepare(double sampleRate) {
    impl->rate = static_cast<float>(std::isfinite(sampleRate) && sampleRate >= 8000.0
                                 ? std::min(sampleRate, 768000.0) : 48000.0);
    impl->dt = 1.0f / impl->rate;
    impl->scopePeriod = std::max(1, static_cast<int>(impl->rate / 6000.0f));
    impl->filter = pole(12.0f, impl->dt);
    impl->limiter.recovery = std::exp(-impl->dt / 0.085f);
    impl->chamber.prepare(impl->rate);
    reset();
}

void ResonatorEngine::reset() noexcept { impl->reset(); }

void ResonatorEngine::enqueue(LockFreeCommandQueue<64>& commands, const UiAudioCommand& cmd) noexcept {
    if (! commands.push(cmd) && cmd.type == UiAudioCommand::Type::AllNotesOff)
        impl->panic.store(true, std::memory_order_release);
}

ResonatorEngine::Meters ResonatorEngine::processBlock(juce::AudioBuffer<float>& audio, int inputChannels,
                                                      const juce::MidiBuffer& midi, const Params& controls,
                                                      LockFreeCommandQueue<64>& commands,
                                                      SkeinTelemetry& telemetry) noexcept {
    const juce::ScopedNoDenormals noDenormals;
    return impl->render(audio, inputChannels, midi, controls, commands, telemetry);
}

} // namespace skein
