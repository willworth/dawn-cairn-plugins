#include "SkeinEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace skein {
namespace {

constexpr float pi = std::numbers::pi_v<float>;
constexpr float tau = 2.0f * pi;
constexpr float log1000 = 6.90775528f;
constexpr size_t modeCount = 16;
constexpr int controlPeriod = 32;
constexpr size_t keyboard = 16, audition = 17, openDrone = 18;

float finite(float value) noexcept { return std::isfinite(value) ? value : 0.0f; }
float unit(float value) noexcept { return std::clamp(finite(value), 0.0f, 1.0f); }
float hz(float midi) noexcept { return 440.0f * std::exp2((midi - 69.0f) / 12.0f); }
float square(float a) noexcept { return a * a; }
float pole(float frequency, float dt) noexcept { return 1.0f - std::exp(-tau * frequency * dt); }

struct Stereo {
    float l = 0.0f, r = 0.0f;

    void add(Stereo pan, float level) noexcept {
        l += pan.l * level;
        r += pan.r * level;
    }

    float mid() const noexcept { return 0.5f * (l + r); }
};

Stereo panGains(float pan) noexcept {
    const auto p = std::clamp(pan, -1.0f, 1.0f);
    return { std::sqrt(0.5f - 0.5f * p), std::sqrt(0.5f + 0.5f * p) };
}

// Each string has its own deterministic source of microscopic surface irregularities.
struct Grain {
    uint32_t seed = 1;
    float next() noexcept {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float>(seed >> 8) * (1.0f / 8388608.0f) - 1.0f;
    }
};

struct Controls {
    using Ramp = juce::SmoothedValue<float>;
    Ramp bow, strike, pluck, position, attack, material, brightness, decay, body,
         sympathy, age, space, level;

    void target(const SkeinParamSnapshot& p, double rate, bool initial) noexcept {
        const auto set = [rate, initial](Ramp& ramp, float value, double seconds = 0.021) {
            if (initial) {
                ramp.reset(rate, seconds);
                ramp.setCurrentAndTargetValue(value);
            } else {
                ramp.setTargetValue(value);
            }
        };
        set(bow, unit(p.bow));
        set(strike, unit(p.strike));
        set(pluck, unit(p.pluck));
        set(position, unit(p.position), 0.038);
        set(attack, std::clamp(finite(p.attack), 0.002f, 2.5f));
        set(material, unit(p.material), 0.085);
        set(brightness, unit(p.brightness));
        set(decay, std::clamp(finite(p.decay), 0.15f, 12.0f));
        set(body, unit(p.body));
        set(sympathy, unit(p.sympathy), 0.035);
        set(age, unit(p.age));
        set(space, unit(p.space));
        set(level, juce::Decibels::decibelsToGain(std::clamp(finite(p.outputDb), -24.0f, 6.0f)));
    }

    void advance(SkeinParamSnapshot& p) noexcept {
        p.bow = bow.getNextValue();
        p.strike = strike.getNextValue();
        p.pluck = pluck.getNextValue();
        p.position = position.getNextValue();
        p.attack = attack.getNextValue();
        p.material = material.getNextValue();
        p.brightness = brightness.getNextValue();
        p.decay = decay.getNextValue();
        p.body = body.getNextValue();
        p.sympathy = sympathy.getNextValue();
        p.age = age.getNextValue();
        p.space = space.getNextValue();
    }
};

// A damped rotation in velocity / scaled-displacement coordinates. Retuning
// preserves both components, so a change of frequency never resets the phase.
struct Mode {
    float c = 0.0f, s = 0.0f, v = 0.0f, x = 0.0f;

    float tune(float frequency, float t60, float dt) noexcept {
        const auto cycles = frequency * dt;
        if (cycles >= 0.44f) {
            *this = {};
            return 0.0f;
        }
        const float radius = std::exp(-log1000 * dt / t60);
        c = radius * std::cos(tau * cycles);
        s = radius * std::sin(tau * cycles);
        return radius;
    }

    float step(float impulse) noexcept {
        const float previous = v;
        v = c * v - s * x + impulse;
        x = s * previous + c * x;
        return v;
    }
};

struct Material {
    std::array<float, modeCount> ratio, weight, time;
    float release = 1.0f;

    // Mode shapes are shared by all the voices. Compute the material law once
    // per control tick, leaving only tuning and the Nyquist taper per key.
    void update(const SkeinParamSnapshot& p) noexcept {
        static constexpr std::array<float, modeCount> wood {
            1.0f, 2.006f, 3.034f, 4.24f, 5.51f, 6.87f, 8.31f, 9.91f,
            11.6f, 13.42f, 15.35f, 17.45f, 19.65f, 22.0f, 24.44f, 27.01f
        };
        static constexpr std::array<float, modeCount> glass {
            1.0f, 2.32f, 3.85f, 5.43f, 7.12f, 8.92f, 10.77f, 12.69f,
            14.72f, 16.8f, 18.98f, 21.21f, 23.55f, 25.94f, 28.43f, 31.0f
        };
        static constexpr std::array<float, modeCount> stone {
            1.0f, 2.756f, 5.404f, 8.933f, 13.34f, 18.63f, 24.8f, 31.86f,
            39.8f, 48.62f, 58.32f, 68.9f, 80.37f, 92.72f, 105.95f, 120.06f
        };
        const float m = p.material;
        const auto morph = [m](float a, float b, float c, float d) {
            if (m < 0.33f) return std::lerp(a, b, m / 0.33f);
            if (m < 0.67f) return std::lerp(b, c, (m - 0.33f) / 0.34f);
            return std::lerp(c, d, (m - 0.67f) / 0.33f);
        };
        const float slope = morph(1.05f, 0.78f, 0.91f, 0.85f) + 0.72f * (0.54f - p.brightness);
        const float damping = morph(0.69f, 0.16f, 0.067f, 0.105f) * (1.48f - p.brightness);
        const float sustain = p.decay * morph(0.84f, 1.0f, 1.18f, 1.26f);
        const float location = 0.047f + 0.453f * p.position;
        release = morph(0.52f, 0.66f, 0.86f, 0.93f);
        for (size_t i = 0; i < modeCount; ++i) {
            const float n = static_cast<float>(i + 1);
            const float wire = n * std::sqrt((1.0f + 0.00035f * n * n) / 1.00035f);
            ratio[i] = morph(wood[i], wire, glass[i], stone[i]);
            const float node = std::sin(pi * n * location);
            const float shape = i == 0 ? (0.60f + 0.40f * node) : node;
            weight[i] = shape * std::pow(n, -slope);
            time[i] = sustain / (1.0f + damping * (n - 1.0f) * (1.0f + 0.055f * n));
        }
    }
};

struct Contact {
    float hammerPhase = 1.0f, hammerStep = 0.0f, pickPhase = 1.0f, pickStep = 0.0f;
    float notch = 0.0f, thump = 0.0f, scrape = 0.0f, transient = 0.0f;
    float speed = 0.0f, hardness = 0.0f;
    float hiss = 0.0f, dust = 0.0f;
    float catchPhase = 1.0f, catchStep = 0.0f;

    void start(float velocity, float frequency, float position, float dt) noexcept {
        speed = velocity;
        hardness = std::sqrt(velocity);
        const float duration = 0.00053f + 0.0038f * square(1.0f - 0.86f * velocity);
        hammerStep = dt / std::max(3.0f * dt, std::min(duration, 0.53f / frequency));
        pickStep = dt / std::max(2.0f * dt, 0.00019f - velocity * 0.00011f);
        notch = (0.18f + 0.22f * position) * pickStep / (frequency * dt);
        hammerPhase = pickPhase = 0.0f;
        catchPhase = 0.0f;
        catchStep = dt / (0.046f - 0.021f * velocity);
        transient = 1.0f;
    }

    static float pickPulse(float t) noexcept {
        return t > 0.0f && t < 1.0f ? 6.0f * t * (1.0f - t) : 0.0f;
    }

    float impulse(const SkeinParamSnapshot& p, float noise, float dt, float& sound) noexcept {
        float force = 0.0f;
        if (hammerPhase < 1.0f) {
            // Felt contact: compression^(3/2), with a velocity-dependent
            // dissipative term. Normalise the impulse area across sample rates.
            const float t = std::min(1.0f, hammerPhase + 0.5f * hammerStep);
            const float compression = 4.0f * t * (1.0f - t);
            const float contact = 1.69765f * compression * std::sqrt(compression)
                                * (1.0f + 0.42f * hardness * (1.0f - 2.0f * t));
            force = 1.32f * p.strike * speed * hardness * contact * hammerStep;
            hammerPhase += hammerStep;
        }
        if (pickPhase < notch + 1.0f) {
            const float t = pickPhase + 0.5f * pickStep;
            // Direct and reflected waves leave a moving comb of pick notches.
            force += 1.02f * p.pluck * speed * pickStep * (pickPulse(t) - 0.64f * pickPulse(t - notch));
            pickPhase += pickStep;
        }

        if (transient > 0.00001f) {
            thump += std::min(0.95f, dt * 2200.0f) * (noise - thump);
            scrape += std::min(0.97f, dt * 16500.0f) * (noise - scrape);
            sound += transient * speed * (0.39f * p.strike * hardness * thump
                                        + 0.075f * p.pluck * transient * (noise - scrape));
            transient *= 1.0f - 168.0f * dt;
        }
        return force;
    }

    float rosin(float noise, float fast, float slow) noexcept {
        hiss += fast * (noise - hiss);
        dust += slow * (hiss - dust);
        return hiss - dust;
    }

    // The hairs grip before the steady bow has built up pressure. Give the
    // contact a short rounded attack and let the string filter the scrape.
    float bite(float hair, const SkeinParamSnapshot& p, float dt, float& sound) noexcept {
        if (catchPhase >= 1.0f) return 0.0f;
        const float t = catchPhase;
        catchPhase += catchStep;
        if (p.bow <= 0.15f) return 0.0f;
        const float envelope = (1.0f - square(std::max(0.0f, 1.0f - 12.0f * t))) * square(1.0f - t);
        const float grain = hair * envelope * speed * hardness * p.bow * (1.0f - 0.5f * p.position);
        sound += 0.085f * grain;
        return 1.85f * std::sqrt(dt) * grain;
    }
};

struct Rates {
    float dt, fast, slow, meterFall, controller, dc, retune, steal;

    explicit Rates(float seconds = 1.0f / 48000.0f)
        : dt(seconds), fast(pole(7800.0f, dt)), slow(pole(1170.0f, dt)),
          meterFall(std::exp(-13.0f * dt)), controller(pole(21.0f, dt * controlPeriod)),
          dc(pole(12.0f, dt)), retune(55.0f * dt), steal(std::exp(-750.0f * dt)) {}
};

struct Channel {
    bool pedal = false;
    float bend = 0.0f, bendTarget = 0.0f, pressure = 0.0f, pressureTarget = 0.0f;

    void advance(float amount) noexcept {
        bend += amount * (bendTarget - bend);
        pressure += amount * (pressureTarget - pressure);
    }
};

struct Voice {
    struct Partial {
        Mode mode;
        float drive = 0.0f, pickup = 0.0f;
        float driveStep = 0.0f, pickupStep = 0.0f;
    };

    std::array<Partial, modeCount> modes {};
    Contact contact;
    Grain grain;
    Stereo pan;
    size_t channel = 0;
    uint64_t serial = 0;
    int note = 60;
    bool active = false, held = false, pedal = false, latched = false, fresh = false;
    float drift = 0.0f, flutter = 0.0f, driftRate = 0.0f, breath = 0.0f;
    float polyPressure = 0.0f, pressure = 0.0f, pitch = 60.0f, bowRate = 0.0f;
    float attack = 0.0f, touch = 0.0f, latchMix = 0.0f, contactVelocity = 0.0f, bowLevel = 0.0f;
    float released = 0.0f, releaseTime = 0.0f, energy = 0.0f, last = 0.0f;

    bool sounding() const noexcept { return held || pedal || latched; }

    void start(size_t source, int key, float velocity, uint64_t order, size_t index,
               const SkeinParamSnapshot& p, const Rates& rates) noexcept {
        *this = {};
        serial = order;
        channel = source;
        note = key;
        active = held = fresh = true;
        grain.seed = 0x7f4a7c15u ^ (static_cast<uint32_t>(order) * 0x9e3779b9u)
                   ^ (static_cast<uint32_t>(key + 1) << 18);
        grain.seed |= 1u;
        drift = pi * grain.next();
        flutter = pi * grain.next();
        driftRate = 0.19f + 0.11f * grain.next();
        pitch = static_cast<float>(note);
        const float spread = static_cast<float>((index * 7) % kMaxVoices) / 11.0f - 0.5f;
        pan = panGains(std::clamp((pitch - 60.0f) * 0.0105f, -0.34f, 0.34f) + 0.19f * spread);
        contact.start(velocity, hz(pitch), p.position, rates.dt);
    }

    void tune(const Material& shape, const SkeinParamSnapshot& p, const Channel& expression,
              float wheel, const Rates& rates) noexcept {
        const float tick = tau * rates.dt * controlPeriod;
        drift += tick * driftRate;
        flutter += tick * (4.72f + 2.4f * driftRate);
        if (drift > pi) drift -= tau;
        if (flutter > pi) flutter -= tau;
        breath = std::sin(drift);
        const float oscillation = std::sin(flutter);
        pitch = static_cast<float>(note) + expression.bend
              + p.age * (0.057f * breath + 0.014f * oscillation);
        pressure += rates.controller * (std::max(polyPressure, expression.pressure) - pressure);
        // Each bow already has its own ~5.2 Hz flutter. Keep the centre
        // pitch for the keyboard display and move all partials together.
        const float depth = unit((std::max(wheel, pressure) - 0.35f) / 0.65f)
                          * unit((p.bow - 0.2f) * 10.0f) * touch;
        const float fundamental = hz(pitch + 0.22f * depth * oscillation);
        bowRate = std::min(0.23f * fundamental, 115.0f) * rates.dt;
        releaseTime = std::min(3.4f, 0.13f + p.decay * 0.53f) * shape.release;
        for (size_t i = 0; i < modes.size(); ++i) {
            auto& m = modes[i];
            const float f = fundamental * shape.ratio[i];
            float seconds = shape.time[i] / (1.0f + 0.000055f * f);
            if (! sounding()) seconds = std::min(seconds, releaseTime);
            m.mode.tune(f, seconds, rates.dt);
            const float antiAlias = unit((0.44f - f * rates.dt) * 25.0f);
            const float g = shape.weight[i] * antiAlias;
            const float pickup = std::sqrt(std::abs(g));
            const float drive = std::copysign(pickup, g);
            if (fresh || antiAlias <= 0.0f) {
                m.drive = drive;
                m.pickup = pickup;
            }
            m.driveStep = (drive - m.drive) / controlPeriod;
            m.pickupStep = (pickup - m.pickup) / controlPeriod;
        }
        fresh = false;
    }

    // The bow's static grip supplies radial work to the first mode. This lets
    // the string set the period, even at low pitches. The dynamic friction
    // term sees the velocity of the whole contact point, including overtones.
    float friction(float wheel, float grainBand, const SkeinParamSnapshot& p,
                   const Rates& rates, float& sound) noexcept {
        const float dt = rates.dt;
        if (sounding()) {
            attack = std::min(1.0f, attack + dt / p.attack);
            touch = std::min(1.0f, touch + dt * 500.0f);
        } else {
            touch = std::max(0.0f, touch - dt * 75.0f);
        }
        latchMix = std::clamp(latchMix + (latched ? 65.0f : -65.0f) * dt, 0.0f, 1.0f);
        const float bow = std::max(0.35f * latchMix, p.bow);
        const float push = unit(0.5f * bow + 0.38f * wheel + 0.46f * pressure);
        bowLevel = bow * touch * attack * (0.28f + 0.66f * contact.speed)
                 * (1.0f + wheel * 0.38f + pressure * 0.31f)
                 * (1.0f + (0.024f + 0.07f * p.age + 0.055f * latchMix) * breath);
        if (bowLevel < 0.000001f) return 0.0f;

        auto& root = modes[0].mode;
        const float power = square(root.v) + square(root.x);
        const float desired = square(bowLevel);
        const float deficit = (desired - power) / (desired + power + 0.000001f);
        const float grip = std::min(1.0f, bow * 5.0f) * touch;
        const float work = deficit > 0.0f ? (185.0f + 220.0f * push) : (3.4f + 11.0f * bow);
        const float gain = 1.0f + dt * work * grip * deficit;
        root.v *= gain;
        root.x *= gain;

        const float speed = 1.68f + 1.58f * push;
        const float relative = speed * (1.0f - contactVelocity / (bowLevel + 0.0001f));
        const auto curve = [](float a) { return a / (1.0f + a * a); };
        const float slip = curve(relative) - curve(speed);
        const float grit = (0.024f + 0.047f * p.age + 0.063f * square(push)) * grainBand;
        sound += bowLevel * (grit + 0.032f * square(push) * slip);
        return bowLevel * (bowRate * (1.0f + 0.52f * push) * slip
                          + (1.4f + 1.8f * push) * std::sqrt(dt) * grainBand);
    }

    float render(const SkeinParamSnapshot& p, float wheel, const Rates& rates) noexcept {
        const float noise = grain.next();
        const float hair = contact.rosin(noise, rates.fast, rates.slow);
        float sound = 0.0f;
        const float impact = contact.impulse(p, noise, rates.dt, sound);
        const float catchForce = contact.bite(hair, p, rates.dt, sound);
        const float bow = friction(wheel, hair, p, rates, sound) + catchForce;
        float velocity = 0.0f;
        for (auto& m : modes) {
            auto& z = m.mode;
            m.drive += m.driveStep;
            m.pickup += m.pickupStep;
            const float value = z.step(m.drive * (impact + bow));
            // Passive loss above the normal range bounds prolonged coherent
            // excitation of a higher mode without clipping the waveform.
            const float excess = square(z.v) + square(z.x) - 2.56f;
            if (excess > 0.0f) {
                const float loss = 1.0f / (1.0f + 0.06f * excess);
                z.v *= loss;
                z.x *= loss;
            }
            velocity += m.drive * value;
            sound += m.pickup * value;
        }
        contactVelocity = 0.7f * modes[0].mode.v + 0.3f * velocity;
        energy = std::max(std::abs(sound), energy * rates.meterFall);
        if (! sounding()) {
            released += rates.dt;
            if (released > 0.04f && energy < 0.000015f)
                active = false;
        }
        last = finite(sound);
        return last;
    }
};

struct HarpString {
    struct Bank {
        std::array<Mode, 3> modes {};
        std::array<float, 3> coupling {};

        void tune(float root, const SkeinParamSnapshot& p, float dt) noexcept {
            const float ring = 1.55f + 0.28f * p.decay + 0.82f * p.sympathy;
            for (size_t i = 0; i < modes.size(); ++i) {
                const float n = static_cast<float>(i + 1);
                const float frequency = root * n * (1.0f + (0.000065f + 0.00035f * p.material)
                                                    * (n * n - 1.0f));
                const float r = modes[i].tune(frequency, ring / (1.0f + 0.34f * (n - 1.0f)), dt);
                // At a shared partial the resonant peak is unity, irrespective
                // of decay or sample rate. Unrelated notes transfer very little.
                coupling[i] = r > 0.0f ? 2.0f * (1.0f - r) : 0.0f;
            }
        }

        float run(float input, float pluck) noexcept {
            float result = 0.0f;
            static constexpr std::array<float, 3> levels { 1.0f, 0.52f, 0.28f };
            for (size_t i = 0; i < modes.size(); ++i) {
                const float force = coupling[i] > 0.0f ? coupling[i] * input + pluck : 0.0f;
                result += levels[i] * modes[i].step(force);
            }
            return result;
        }
    };

    Bank current, fading;
    Stereo pan;
    int note = -1;
    float energy = 0.0f, blend = 0.0f, residual = 0.0f, last = 0.0f;
    float strum = 0.0f, phase = 1.0f;

    void tune(int key, const SkeinParamSnapshot& p, float dt) noexcept {
        if (key != note) {
            // Let the old harp die at its old pitch. Even a second retune
            // during this short overlap has a continuous output.
            residual = last - (current.modes[0].v + 0.52f * current.modes[1].v
                                                   + 0.28f * current.modes[2].v);
            fading = current;
            current = {};
            blend = note < 0 ? 0.0f : 1.0f;
            note = key;
        }
        current.tune(hz(static_cast<float>(key)), p, dt);
    }

    void pluck(float velocity) noexcept {
        strum = 1.08f * velocity;
        phase = 0.0f;
    }

    float render(float input, const Rates& rates) noexcept {
        float impulse = 0.0f;
        if (phase < 1.0f) {
            const float step = std::min(0.5f, rates.dt * 3100.0f);
            impulse = strum * step * Contact::pickPulse(phase + 0.5f * step);
            phase += step;
        }
        last = current.run(input, impulse);
        if (blend > 0.0f) {
            last += blend * (fading.run(0.0f, 0.0f) + residual);
            blend = std::max(0.0f, blend - rates.retune);
            residual *= rates.steal;
        }
        energy = std::max(std::abs(last), energy * rates.meterFall);
        return last;
    }
};

struct Body {
    std::array<Mode, 3> modes {};
    std::array<float, 3> gain {};

    void prepare(float dt) noexcept {
        constexpr std::array<float, 3> frequencies { 185.0f, 460.0f, 960.0f };
        constexpr std::array<float, 3> lengths { 0.083f, 0.046f, 0.026f };
        for (size_t i = 0; i < modes.size(); ++i)
            gain[i] = 2.0f * (1.0f - modes[i].tune(frequencies[i], lengths[i], dt));
    }

    Stereo render(Stereo in, float amount) noexcept {
        const float mid = in.mid();
        const float a = modes[0].step(mid * gain[0]);
        const float b = modes[1].step(mid * gain[1]);
        const float c = modes[2].step(mid * gain[2]);
        const float dry = 1.0f - 0.16f * amount;
        return { dry * in.l + amount * (0.65f * a + 0.47f * b + 0.33f * c),
                 dry * in.r + amount * (0.58f * a + 0.54f * b + 0.30f * c) };
    }
};

struct Chamber {
    struct Line {
        std::vector<float> memory;
        int write = 0, valid = 0, delay = 0;
        float phase = 0.0f, offset = 0.0f, increment = 0.0f, damped = 0.0f;

        void clear() noexcept {
            // Invalidate the history in constant time, including on MIDI panic.
            write = valid = 0;
            offset = increment = damped = 0.0f;
        }

        void prepare(float seconds, float rate) {
            const auto prime = [](int length) {
                for (int d = 2; d * d <= length; ++d)
                    if (length % d == 0) return false;
                return true;
            };
            delay = static_cast<int>(std::round(seconds * rate));
            while (! prime(delay)) ++delay;
            memory.resize(static_cast<size_t>(delay + 4 + static_cast<int>(rate * 0.00015f)));
            clear();
        }

        float read() noexcept {
            offset += increment;
            const float length = static_cast<float>(delay) + offset;
            const int integral = static_cast<int>(length);
            if (valid <= integral) return 0.0f;
            int first = write - integral;
            if (first < 0) first += static_cast<int>(memory.size());
            const int second = first == 0 ? static_cast<int>(memory.size()) - 1 : first - 1;
            return std::lerp(memory[static_cast<size_t>(first)], memory[static_cast<size_t>(second)],
                             length - static_cast<float>(integral));
        }

        void feed(float input, float mix, float feedback, float dampCoeff) noexcept {
            damped += dampCoeff * (mix - damped);
            memory[static_cast<size_t>(write)] = finite(input + feedback * damped);
            const auto size = static_cast<int>(memory.size());
            if (++write == size) write = 0;
            if (valid < size) ++valid;
        }
    };

    std::array<Line, 4> lines;
    float damping = 0.0f;

    void prepare(float rate) {
        constexpr std::array<float, 4> delays { 0.0269f, 0.0331f, 0.0413f, 0.0527f };
        for (size_t i = 0; i < lines.size(); ++i)
            lines[i].prepare(delays[i], rate);
        clear();
    }

    void clear() noexcept {
        for (size_t i = 0; i < lines.size(); ++i) {
            lines[i].clear();
            lines[i].phase = 1.45f * static_cast<float>(i);
        }
    }

    void update(float space, float dt) noexcept {
        damping = pole(4850.0f + 3300.0f * space, dt);
        for (size_t i = 0; i < lines.size(); ++i) {
            auto& line = lines[i];
            line.phase += tau * dt * controlPeriod * (0.117f + 0.037f * static_cast<float>(i));
            if (line.phase > pi) line.phase -= tau;
            const float next = std::sin(line.phase) * (0.000033f + 0.000052f * space) / dt;
            line.increment = (next - line.offset) / controlPeriod;
        }
    }

    Stereo render(Stereo in, float space) noexcept {
        const float a = lines[0].read(), b = lines[1].read();
        const float c = lines[2].read(), d = lines[3].read();
        // Orthonormal Hadamard, convex delay interpolation and lossy one-poles.
        const float feedback = 0.29f + 0.598f * space;
        lines[0].feed( 0.65f * in.l, 0.5f * (a + b + c + d), feedback, damping);
        lines[1].feed( 0.65f * in.r, 0.5f * (a - b + c - d), feedback, damping);
        lines[2].feed(-0.65f * in.r, 0.5f * (a + b - c - d), feedback, damping);
        lines[3].feed( 0.65f * in.l, 0.5f * (a - b - c + d), feedback, damping);
        const float dry = 1.0f - 0.24f * space;
        const float wet = 0.29f * space;
        return { dry * in.l + wet * (a + b + c - d), dry * in.r + wet * (a - b - c - d) };
    }
};

float finish(float sample, float& dc, float age, float highPass) noexcept {
    const float x = finite(sample);
    const float warm = x + age * square(x) * (0.15f - 0.42f * x) / (1.0f + square(x));
    dc += highPass * (warm - dc);
    const float out = finite(warm - dc);
    const float magnitude = std::abs(out);
    if (magnitude <= 0.76f) return out;
    return std::copysign(0.76f + 0.175f * std::tanh((magnitude - 0.76f) / 0.175f), out);
}

} // namespace

struct SkeinEngine::Impl {
    using Notes = std::array<int, kNumSympatheticStrings>;
    std::array<Voice, kMaxVoices> voices {};
    std::array<HarpString, kNumSympatheticStrings> strings {};
    std::array<Channel, openDrone + 1> channels {};
    std::array<float, SkeinTelemetry::kScopeSize> scope {};
    Controls controls;
    SkeinParamSnapshot p;
    Rates rates;
    Material material;
    Body body;
    Chamber chamber;
    Stereo dc, stolen, peak;
    Grain floor;
    Notes notes {};
    float rate = 0.0f, wheel = 0.0f, wheelTarget = 0.0f;
    uint64_t serial = 0;
    int shadowRoot = 50, untilTick = 0, scopeCounter = 0, scopeStride = 8;
    uint32_t scopePos = 0;
    bool initial = true, latchSwitch = false, latchPending = false, tuningDirty = true;
    std::atomic<unsigned> missedReleases { 0 };

    struct Gesture { int sample, note; float velocity; };
    std::array<Gesture, 10> sequence {};
    size_t cursor = sequence.size();
    int elapsed = 0;

    void silence() noexcept {
        voices = {};
        strings = {};
        for (size_t i = 0; i < strings.size(); ++i)
            strings[i].pan = panGains(-0.78f + 1.56f * static_cast<float>(i) / 11.0f);
        channels = {};
        body = {};
        body.prepare(rates.dt);
        chamber.clear();
        stolen = dc = {};
        wheel = wheelTarget = 0.0f;
        shadowRoot = 50;
        tuningDirty = true;
        untilTick = 0;
        latchPending = false;
        cursor = sequence.size();
    }

    void reset() noexcept {
        silence();
        initial = true;
        latchSwitch = false;
        serial = 0;
        floor = {};
        scope.fill(0.0f);
        scopeCounter = 0;
        scopePos = 0;
    }

    void updateHarp() noexcept {
        if (tuningDirty) {
            int bass = 128;
            for (const auto& voice : voices)
                if (voice.active && voice.channel <= keyboard && voice.sounding() && voice.note <= 55)
                    bass = std::min(bass, voice.note);
            if (bass != 128) shadowRoot = std::max(36, bass);
            notes = getHarpMidiNotes(static_cast<HarpTuning>(p.harpTuning), p.harpKey, p.harpOctave, shadowRoot);
            tuningDirty = false;
        }
        for (size_t i = 0; i < strings.size(); ++i)
            strings[i].tune(notes[i], p, rates.dt);
    }

    void release(size_t source, int key) noexcept {
        for (auto& v : voices) {
            if (v.active && v.channel == source && v.note == key && v.held) {
                v.held = false;
                v.pedal = channels[source].pedal;
            }
        }
        tuningDirty = true;
    }

    void play(size_t source, int key, float velocity) noexcept {
        if (key < 0 || key > 127) return;
        if (unit(velocity) <= 0.0f) {
            release(source, key);
            return;
        }
        release(source, key);
        Voice* slot = nullptr;
        for (auto& v : voices) {
            if (! v.active) {
                slot = &v;
                break;
            }
            if (v.latched) continue;
            // Keep the drone and prefer the quietest released string. If
            // everyone is playing, steal the oldest key.
            if (slot == nullptr || (slot->sounding() && ! v.sounding())
                || (v.sounding() && slot->sounding() && v.serial < slot->serial)
                || (! v.sounding() && ! slot->sounding() && v.energy < slot->energy))
                slot = &v;
        }
        if (slot == nullptr) return;
        if (slot->active) stolen.add(slot->pan, slot->last);
        const size_t index = static_cast<size_t>(slot - voices.data());
        slot->start(source, key, unit(velocity), ++serial, index, p, rates);
        if (source == openDrone) {
            slot->held = false;
            slot->latched = true;
            slot->contact.transient = 0.0f;
            slot->contact.catchPhase = 1.0f;
            slot->contact.hammerPhase = 1.0f;
            slot->contact.pickPhase = slot->contact.notch + 1.0f;
        }
    }

    void latch() noexcept {
        latchPending = false;
        bool captured = false;
        for (auto& v : voices) {
            if (v.active && v.channel <= keyboard && (v.held || v.pedal)) {
                v.latched = true;
                captured = true;
            }
        }
        if (! captured) {
            updateHarp();
            play(openDrone, notes[0], 0.54f);
            play(openDrone, notes[1], 0.44f);
        }
    }

    void stopNotes() noexcept {
        for (auto& v : voices) v.held = v.pedal = v.latched = false;
        for (auto& channel : channels) channel.pedal = false;
        cursor = sequence.size();
        latchPending = false;
        tuningDirty = true;
    }

    void startAudition() noexcept {
        for (auto& v : voices)
            if (v.channel == audition) v.held = false;
        // A preset and its audition can arrive in the same block. Use the
        // new strings, including the third and seventh of each diatonic mode.
        updateHarp();
        const auto chord = p.harpTuning == static_cast<int>(HarpTuning::OpenChord)
                         ? std::array { notes[2], notes[4], notes[7], notes[6], notes[8] }
                         : std::array { notes[0], notes[1], notes[4], notes[3], notes[8] };
        constexpr std::array<float, 5> times { 0.0f, 0.173f, 0.417f, 0.702f, 1.107f };
        constexpr std::array<float, 5> speeds { 0.69f, 0.55f, 0.62f, 0.49f, 0.61f };
        for (size_t i = 0; i < chord.size(); ++i) {
            sequence[i] = { static_cast<int>(rate * times[i]), chord[i], speeds[i] };
            sequence[i + 5] = { static_cast<int>(rate * (2.31f + 0.174f * static_cast<float>(i))),
                                chord[4 - i], 0.0f };
        }
        cursor = 0;
        elapsed = 0;
    }

    void command(const UiAudioCommand& cmd) noexcept {
        const int n = cmd.noteOrIndex;
        switch (cmd.type) {
            case UiAudioCommand::Type::NoteOn: play(keyboard, n, cmd.velocity); break;
            case UiAudioCommand::Type::NoteOff: release(keyboard, n); break;
            case UiAudioCommand::Type::StrumHarpString:
                if (n >= 0 && n < kNumSympatheticStrings)
                    strings[static_cast<size_t>(n)].pluck(unit(cmd.velocity));
                break;
            case UiAudioCommand::Type::TriggerAudition: startAudition(); break;
            case UiAudioCommand::Type::AllNotesOff: stopNotes(); break;
            case UiAudioCommand::Type::CatchFreeze: break; // Resonator only
        }
    }

    void midiEvent(juce::MidiMessageMetadata event) noexcept {
        // Inspect short messages in place. Constructing a MidiMessage for
        // arbitrary SysEx would allocate on the audio thread.
        if (event.numBytes < 2) return;
        const auto* data = event.data;
        const size_t source = data[0] & 15u;
        auto& channel = channels[source];
        const int status = data[0] & 0xf0;
        const int key = data[1] & 127;
        if (status == 0xd0) {
            channel.pressureTarget = static_cast<float>(key) / 127.0f;
            return;
        }
        if (event.numBytes < 3) return;
        const int value = data[2] & 127;
        const float normal = static_cast<float>(value) / 127.0f;
        switch (status) {
            case 0x80: release(source, key); break;
            case 0x90: play(source, key, normal); break;
            case 0xa0:
                for (auto& v : voices)
                    if (v.channel == source && v.note == key) v.polyPressure = normal;
                break;
            case 0xb0:
                if (key == 1) wheelTarget = normal;
                if (key == 64) {
                    channel.pedal = value >= 64;
                    if (! channel.pedal) {
                        for (auto& v : voices)
                            if (v.channel == source) v.pedal = false;
                        tuningDirty = true;
                    }
                }
                if (key == 120) silence();
                if (key == 123) stopNotes();
                break;
            case 0xe0:
                channel.bendTarget = static_cast<float>(key + 128 * value - 8192) / 4096.0f;
                break;
            default: break;
        }
    }

    Stereo frame() noexcept {
        if (latchPending) latch();
        if (cursor < sequence.size()) {
            while (cursor < sequence.size() && elapsed >= sequence[cursor].sample) {
                const auto& event = sequence[cursor++];
                play(audition, event.note, event.velocity);
            }
            ++elapsed;
        }

        const bool tick = untilTick == 0;
        if (tick) {
            material.update(p);
            for (auto& channel : channels) channel.advance(rates.controller);
            wheel += rates.controller * (wheelTarget - wheel);
            chamber.update(p.space, rates.dt);
            untilTick = controlPeriod;
        }
        --untilTick;
        if (tick || tuningDirty) updateHarp();

        Stereo played = stolen;
        stolen.l *= rates.steal;
        stolen.r *= rates.steal;
        for (auto& v : voices) {
            if (! v.active) continue;
            if (tick || v.fresh) v.tune(material, p, channels[v.channel], wheel, rates);
            played.add(v.pan, v.render(p, wheel, rates));
        }

        const float bleed = played.mid() * p.sympathy * (0.87f + 0.39f * wheel);
        Stereo halo;
        for (auto& string : strings) halo.add(string.pan, string.render(bleed, rates));
        Stereo bus = body.render(played, p.body);
        bus.add(halo, 0.69f);
        const float texture = std::min(1.0f, std::abs(bus.l) + std::abs(bus.r)) * p.age * 0.0008f;
        bus.l += texture * floor.next();
        bus.r += texture * floor.next();
        const auto room = chamber.render(bus, p.space);
        const float gain = 0.255f * controls.level.getNextValue();
        return { finish(room.l * gain, dc.l, p.age, rates.dc),
                 finish(room.r * gain, dc.r, p.age, rates.dc) };
    }

    void publish(SkeinTelemetry& t) const noexcept {
        constexpr auto order = std::memory_order_relaxed;
        int count = 0;
        float activity = 0.0f;
        bool droning = false;
        for (size_t i = 0; i < strings.size(); ++i) {
            t.harpMidi[i].store(notes[i], order);
            t.harpEnergy[i].store(unit(strings[i].energy * 3.7f), order);
        }
        for (size_t i = 0; i < voices.size(); ++i) {
            const auto& v = voices[i];
            if (v.active) {
                ++count;
                activity = std::max(activity, v.bowLevel);
                droning |= v.latched;
            }
            t.voiceMidi[i].store(v.pitch, order);
            t.voiceEnergy[i].store(v.active ? unit(v.energy) : 0.0f, order);
        }
        t.activeVoices.store(count, order);
        t.bowActivity.store(unit(activity), order);
        t.modWheel.store(wheel, order);
        t.droneActive.store(droning, order);
        t.outPeakL.store(peak.l, order);
        t.outPeakR.store(peak.r, order);
        for (size_t i = 0; i < scope.size(); ++i) t.scope[i].store(scope[i], order);
        t.scopeWritePos.store(scopePos, std::memory_order_release);
    }

    void render(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi,
                const SkeinParamSnapshot& target, LockFreeCommandQueue<64>& commands,
                SkeinTelemetry& telemetry) noexcept {
        if (rate <= 0.0f || out.getNumChannels() == 0) {
            out.clear();
            return;
        }
        controls.target(target, rate, initial);
        if (initial) {
            controls.advance(p);
            initial = false;
        }
        const int key = std::clamp(target.harpKey, 0, 11);
        const int tuning = std::clamp(target.harpTuning, 0, 9);
        const int octave = std::clamp(target.harpOctave, -1, 1);
        if (key != p.harpKey || tuning != p.harpTuning || octave != p.harpOctave) {
            p.harpKey = key;
            p.harpTuning = tuning;
            p.harpOctave = octave;
            tuningDirty = true;
        }
        if (target.drone != latchSwitch) {
            latchSwitch = target.drone;
            latchPending = latchSwitch;
            if (! latchSwitch) {
                for (auto& v : voices) v.latched = false;
                tuningDirty = true;
            }
        }
        UiAudioCommand cmd;
        for (int i = 0; i < 64 && commands.pop(cmd); ++i) command(cmd);
        // A missing mouse-up must never leave a key sounding indefinitely.
        // Release only on-screen keys unless a global panic itself was lost.
        const auto missed = missedReleases.exchange(0u, std::memory_order_acquire);
        if ((missed & 2u) != 0u) {
            stopNotes();
        } else if ((missed & 1u) != 0u) {
            for (auto& v : voices)
                if (v.channel == keyboard) v.held = false;
            tuningDirty = true;
        }

        peak = {};
        float* left = out.getWritePointer(0);
        float* right = out.getNumChannels() >= 2 ? out.getWritePointer(1) : nullptr;
        for (int i = 2; i < out.getNumChannels(); ++i) out.clear(i, 0, out.getNumSamples());
        auto event = midi.begin();
        const auto end = midi.end();
        for (int i = 0; i < out.getNumSamples(); ++i) {
            controls.advance(p);
            while (event != end && (*event).samplePosition <= i) {
                midiEvent(*event);
                ++event;
            }
            const auto audio = frame();
            left[i] = right != nullptr ? audio.l : audio.mid();
            if (right != nullptr) right[i] = audio.r;
            peak.l = std::max(peak.l, std::abs(left[i]));
            peak.r = std::max(peak.r, std::abs(right != nullptr ? right[i] : left[i]));
            if (++scopeCounter >= scopeStride) {
                scopeCounter = 0;
                scope[scopePos] = audio.mid();
                scopePos = (scopePos + 1u) % SkeinTelemetry::kScopeSize;
            }
        }
        publish(telemetry);
    }
};

SkeinEngine::SkeinEngine() : impl(std::make_unique<Impl>()) {}
SkeinEngine::~SkeinEngine() = default;

void SkeinEngine::prepare(double sampleRate) {
    impl->rate = static_cast<float>(std::isfinite(sampleRate) && sampleRate >= 8000.0
                                  ? std::min(sampleRate, 768000.0) : 48000.0);
    impl->rates = Rates(1.0f / impl->rate);
    impl->scopeStride = std::max(1, static_cast<int>(impl->rate / 6000.0f));
    impl->chamber.prepare(impl->rate);
    reset();
}

void SkeinEngine::reset() noexcept { impl->reset(); }

void SkeinEngine::enqueue(LockFreeCommandQueue<64>& commands, const UiAudioCommand& command) noexcept {
    if (commands.push(command)) return;
    if (command.type == UiAudioCommand::Type::NoteOff)
        impl->missedReleases.fetch_or(1u, std::memory_order_release);
    if (command.type == UiAudioCommand::Type::AllNotesOff)
        impl->missedReleases.fetch_or(2u, std::memory_order_release);
}

void SkeinEngine::processBlock(juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi,
                               const SkeinParamSnapshot& controls, LockFreeCommandQueue<64>& commands,
                               SkeinTelemetry& telemetry) noexcept {
    const juce::ScopedNoDenormals noDenormals;
    impl->render(output, midi, controls, commands, telemetry);
}

} // namespace skein
