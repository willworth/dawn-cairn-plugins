#include "FootboardEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <vector>

namespace footboard {

std::optional<float> tapTempoMs(double nowMs, double& lastMs,
                                std::array<double, 4>& intervals, int& count) noexcept {
    if (!std::isfinite(nowMs))
        return {};

    const auto gap = nowMs - lastMs;
    lastMs = nowMs;
    if (count == 0 || gap <= 0.0 || gap > 2200.0) {
        count = 1; // also handles a first tap at time zero
        return {};
    }
    if (count == 5)
        std::move(intervals.begin() + 1, intervals.end(), intervals.begin());
    else
        ++count;

    intervals[static_cast<size_t>(count - 2)] = gap;
    const auto sum = std::accumulate(intervals.begin(), intervals.begin() + count - 1, 0.0);
    return static_cast<float>(std::clamp(60000.0 * (count - 1) / sum, 45.0, 180.0));
}

namespace {

constexpr float tau = 2.0f * std::numbers::pi_v<float>;
constexpr auto relaxed = std::memory_order_relaxed;

float bounded(float x, float lo = 0.0f, float hi = 1.0f) noexcept {
    return std::isfinite(x) ? std::clamp(x, lo, hi) : 0.0f;
}

FootboardParamSnapshot sanitise(FootboardParamSnapshot p) noexcept {
    p.tempo = std::isfinite(p.tempo) ? std::clamp(p.tempo, 45.0f, 180.0f) : 92.0f;
    p.meter = std::clamp(p.meter, 0, 5);
    p.swing = bounded(p.swing);
    p.humanize = bounded(p.humanize);
    p.pocket = bounded(p.pocket, -1.0f);
    p.density = bounded(p.density);
    for (auto& level : p.levels)
        level = bounded(level);
    p.room = bounded(p.room);
    p.wear = bounded(p.wear);
    p.tone = bounded(p.tone);
    p.outputDb = bounded(p.outputDb, -24.0f, 6.0f);
    return p;
}

struct Random {
    uint32_t state = 1;

    uint32_t next() noexcept {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float unit() noexcept { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    float bipolar() noexcept { return unit() * 2.0f - 1.0f; }
};

int voiceForNote(int note) noexcept {
    switch (note) {
        case 35: case 36: case 48: return 0;
        case 38: case 50: return 1;
        case 40: case 41: case 43: case 45: return 2; // E1 is the Box primary
        case 37: case 39: case 76: case 77: return 3;
        case 42: case 54: return 4;
        case 44: case 46: case 70: case 82: return 5;
        default: return -1;
    }
}

float decay(float seconds, float rate) noexcept {
    return std::exp(-1.0f / (seconds * rate));
}

// A rotating pair of displacement and velocity states. Subsequent contacts
// add momentum to a still-moving body, as in the rattling brass discs.
struct Mode {
    float c = 0, s = 0, x = 0, y = 0;

    void tune(float hz, float seconds, float rate) noexcept {
        const float angle = tau * std::min(hz / rate, 0.46f);
        const float r = decay(seconds, rate);
        c = r * std::cos(angle);
        s = r * std::sin(angle);
    }
    float tick() noexcept {
        const float nx = c * x - s * y;
        y = s * x + c * y;
        x = nx;
        return y;
    }
};

// Unit peak bandpass, with bandwidth set by the two half-power frequencies.
struct Band {
    float b = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void tune(float lo, float hi, float rate) noexcept {
        const float centre = std::sqrt(lo * hi);
        const float angle = tau * std::min(centre / rate, 0.445f);
        const float alpha = std::sin(angle) * (hi - lo) / (2.0f * centre);
        b = alpha / (1.0f + alpha);
        a1 = 2.0f * std::cos(angle) / (1.0f + alpha);
        a2 = (alpha - 1.0f) / (1.0f + alpha);
    }
    float tick(float excitation) noexcept {
        const float out = b * excitation + z1;
        z1 = a1 * out + z2;
        z2 = a2 * out - b * excitation;
        return out;
    }
};

struct Stereo {
    float l = 0, r = 0;
    void add(Stereo other) noexcept { l += other.l; r += other.r; }
};

struct Strike {
    VoiceId id = VoiceId::Stomp;
    Random rng;
    std::array<Mode, 6> modes {};
    Band contact, wires;
    int age = 0, length = 0, burst = 0, burstCount = 0;
    std::array<int, 18> times {};
    float left = 0, right = 0, fade = 0;
    float env = 0, fall = 0, detail = 0, detailFall = 0;
    float speed = 0, bend = 0, coupling = 0;
    float accent = 0, brightness = 0, invDuration = 0, noiseGain = 0;
    Stereo last;

    bool active() const noexcept { return age < length; }

    void excite(VoiceId kind, float velocity, float human, bool heavy,
                float rate, uint32_t seed) noexcept {
        *this = {};
        id = kind;
        // Decorrelate successive xorshift seeds. Coincident hands must not
        // excite their filters with the same noise offset by one sample.
        rng.state = seed * 0x9e3779b9u;
        const float pitch = 1.0f + human * 0.024f * rng.bipolar();
        const float sustain = 1.0f + human * 0.095f * rng.bipolar();
        brightness = 1.0f + human * 0.16f * rng.bipolar();
        accent = bounded((velocity - 0.38f) * 1.75f);
        noiseGain = std::sqrt(rate / 48000.0f);
        fade = 1.0f / (0.005f * rate);

        constexpr std::array<float, kNumVoices> pans { 0, -0.16f, 0, 0.19f, -0.34f, 0.32f };
        const float pan = pans[static_cast<size_t>(id)] * (1.0f + 0.14f * human * rng.bipolar());
        left = velocity * std::sqrt(1.0f - pan);
        right = velocity * std::sqrt(1.0f + pan);

        const auto mode = [&](size_t i, float hz, float seconds, float impulse) {
            modes[i].tune(hz * pitch * (1.0f + human * 0.008f * rng.bipolar()),
                          seconds * sustain, rate);
            modes[i].x = impulse;
        };
        const auto duration = [&](float seconds) {
            length = static_cast<int>(seconds * sustain * rate);
        };
        const auto bursts = [&](int count, float seconds) {
            burstCount = count;
            invDuration = 1.0f / (seconds * rate);
            for (int i = 0; i < count; ++i) {
                const float offset = i == 0 ? 0.0f : rng.bipolar() * 0.39f;
                times[static_cast<size_t>(i)] = static_cast<int>(
                    (static_cast<float>(i) + offset) / (static_cast<float>(count - 1) * invDuration));
            }
        };

        switch (id) {
            case VoiceId::Stomp:
                // The flexing stage and the planks share the heel impulse.
                speed = tau * 56.0f * pitch / rate;
                bend = tau * 42.0f * pitch / rate;
                detailFall = decay(0.0145f, rate);
                coupling = tau * 2.8f / rate;
                modes[3].x = 0.61f;
                fall = decay(0.092f * sustain, rate);
                mode(0, 135, 0.060f, 0.240f);
                mode(1, 245, 0.037f, 0.132f);
                mode(2, 390, 0.022f, 0.082f * brightness);
                contact.tune(170, 1250 * brightness, rate);
                detail = 0.27f + 0.13f * accent;
                duration(0.79f);
                break;
            case VoiceId::Brush:
                mode(0, 185, 0.055f, 0.055f + 0.103f * accent);
                mode(1, 332, 0.033f, 0.063f * accent);
                mode(2, 471, 0.030f, -0.032f * accent);
                contact.tune(1350, 5400 * brightness, rate);
                wires.tune(3800, 9500, rate);
                // Bristles take longer to fan out on a soft stroke.
                invDuration = 1.0f / ((0.09f - 0.045f * accent) * sustain * rate);
                env = accent;
                fall = decay(0.058f * sustain, rate);
                detail = 0.91f * accent;
                detailFall = decay(0.007f, rate);
                duration(0.49f);
                break;
            case VoiceId::Box:
                mode(0, 118, 0.061f, 0.417f);
                mode(1, 215, 0.041f, 0.264f);
                mode(2, 437, 0.019f, -0.086f);
                mode(3, 780, 0.009f, 0.052f * brightness);
                contact.tune(690, 1830 * brightness, rate);
                env = 0.47f + 0.21f * accent;
                fall = decay(0.009f * sustain, rate);
                duration(0.53f);
                break;
            case VoiceId::Block:
                mode(0, 680, 0.025f, 0.45f);
                mode(1, 1180, 0.016f, 0.28f);
                mode(2, 1920, 0.011f, -0.174f * brightness);
                mode(3, 2850, 0.007f, 0.118f * brightness);
                contact.tune(1300, 6350, rate);
                env = 0.59f;
                fall = decay(0.0015f, rate);
                duration(0.22f);
                break;
            case VoiceId::Jingle: {
                constexpr std::array<float, 6> brass { 3610, 4590, 5870, 7330, 9460, 11180 };
                for (size_t i = 0; i < brass.size(); ++i)
                    mode(i, brass[i], (0.011f + 0.019f * velocity) * (1.12f - 0.09f * static_cast<float>(i)), 0);
                bursts(3 + static_cast<int>(velocity * 2.9f), (0.025f + 0.040f * velocity) * sustain);
                contact.tune(4200, 11900, rate);
                detailFall = decay(0.003f, rate);
                duration(0.36f);
                break;
            }
            case VoiceId::Shaker: {
                const float colour = pitch * (heavy ? 0.91f : 1.0f);
                contact.tune(2010 * colour, 3900 * colour, rate);
                wires.tune(4750 * colour, 8130 * colour, rate);
                brightness *= heavy ? 0.63f : 1.0f;
                bursts(10 + static_cast<int>(8.9f * velocity), (0.040f + 0.070f * velocity) * sustain);
                fall = decay(0.0026f * sustain, rate);
                duration(0.16f);
                break;
            }
        }
    }

    float body() noexcept {
        const float noise = rng.bipolar() * noiseGain;
        switch (id) {
            case VoiceId::Stomp: {
                // Bilinear rotation keeps the cavity stable as the boot
                // loads the floor. Exchange velocity with the lowest plank.
                auto& cavity = modes[3];
                const float w = 0.5f * (speed + bend);
                const float scale = fall / (1.0f + w * w);
                cavity.c = (1.0f - w * w) * scale;
                cavity.s = 2.0f * w * scale;
                modes[0].x -= coupling * cavity.x;
                cavity.x += coupling * modes[0].x;
                bend *= detailFall;
                detail *= detailFall * detailFall;
                const float heel = contact.tick(noise + (age == 0 ? 4.0f : 0.0f)) * detail;
                // A little of the contact force also drives the upper plank.
                modes[2].x += heel * 0.012f;
                return cavity.tick() + modes[0].tick() + modes[1].tick() + modes[2].tick() + heel;
            }
            case VoiceId::Brush: {
                const float u = bounded(static_cast<float>(age) * invDuration);
                const float fan = 4.0f * u * (1.0f - u);
                const float head = modes[0].tick() + modes[1].tick() + modes[2].tick();
                env *= fall;
                detail *= detailFall;
                const float swish = contact.tick(noise) * (0.50f * fan + detail);
                const float snare = wires.tick(rng.bipolar() * noiseGain)
                                  * (0.145f * env + 0.55f * std::abs(head) * accent);
                return head + swish + snare;
            }
            case VoiceId::Box:
            case VoiceId::Block: {
                env *= fall;
                const float impact = contact.tick(noise + (age == 0 ? 1.25f : 0.0f));
                return modes[0].tick() + modes[1].tick() + modes[2].tick() + modes[3].tick() + env * impact;
            }
            case VoiceId::Jingle: {
                if (burst < burstCount && age >= times[static_cast<size_t>(burst)]) {
                    const float force = (0.115f - 0.012f * static_cast<float>(burst)) * brightness;
                    for (auto& disc : modes) {
                        disc.x += force * rng.bipolar();
                        disc.y += force * rng.bipolar();
                    }
                    detail = 0.31f;
                    ++burst;
                }
                detail *= detailFall;
                float ring = contact.tick(noise) * detail;
                for (auto& disc : modes)
                    ring += disc.tick();
                return ring;
            }
            case VoiceId::Shaker: {
                float grit = 0;
                if (burst < burstCount && age >= times[static_cast<size_t>(burst)]) {
                    const float u = bounded(static_cast<float>(age) * invDuration);
                    const float strength = (0.055f + 1.84f * u * (1.0f - u)) * (0.82f + 0.36f * rng.unit());
                    grit = strength * rng.bipolar() * 2.1f;
                    env += strength;
                    ++burst;
                }
                env *= fall;
                const float seeds = grit + env * noise;
                return contact.tick(seeds) + 0.84f * brightness * wires.tick(seeds);
            }
        }
        return 0;
    }

    Stereo tick() noexcept {
        const float out = body() * std::min(1.0f, static_cast<float>(length - age) * fade);
        ++age;
        last = { out * left, out * right };
        return last;
    }
};

// A separate bank per instrument keeps a fast roll from stealing the floor.
// In overload, let the stolen sample relax over ~1 ms to avoid a hard edge.
struct Bank {
    std::array<Strike, 8> hits {};
    size_t cursor = 0;
    Stereo residual;
    float energy = 0;

    void strike(VoiceId id, float velocity, float human, bool heavy, float rate, uint32_t seed) noexcept {
        auto& next = hits[cursor];
        cursor = (cursor + 1) % hits.size();
        if (next.active())
            residual.add(next.last);
        next.excite(id, velocity, human, heavy, rate, seed);
        energy = std::max(energy, velocity);
    }

    Stereo tick(float release) noexcept {
        Stereo out = residual;
        residual.l *= release;
        residual.r *= release;
        for (auto& hit : hits)
            if (hit.active())
                out.add(hit.tick());
        return out;
    }
};

struct Delay {
    std::vector<float> data;
    size_t head = 0;

    void prepare(float seconds, float rate) {
        data.resize(static_cast<size_t>(std::lround(seconds * rate)));
        clear();
    }
    void clear() noexcept {
        std::fill(data.begin(), data.end(), 0.0f);
        head = 0;
    }
    float read() const noexcept { return data[head]; }
    void push(float sample) noexcept {
        data[head] = sample;
        if (++head == data.size())
            head = 0;
    }
    float diffuse(float x) noexcept {
        const float y = read() - 0.61f * x;
        push(x + 0.61f * y);
        return y;
    }
};

float follow(float& value, float target, float coeff) noexcept {
    value += coeff * (target - value);
    return value;
}

struct WoodenRoom {
    static constexpr std::array<float, 4> seconds { 0.0271f, 0.0337f, 0.0413f, 0.0487f };
    std::array<Delay, 4> lines;
    std::array<Delay, 2> diffusers;
    std::array<float, 4> filtered {}, feedback {}, target {};
    Delay early;
    std::array<size_t, 6> taps {};
    float bass = 0, damping = 0, highPass = 0;

    void prepare(float rate) {
        for (size_t i = 0; i < lines.size(); ++i)
            lines[i].prepare(seconds[i], rate);
        diffusers[0].prepare(0.00231f, rate);
        diffusers[1].prepare(0.00473f, rate);
        early.prepare(0.029f, rate);
        constexpr std::array<float, 6> walls { 0.0053f, 0.0089f, 0.0117f, 0.0149f, 0.0193f, 0.0257f };
        for (size_t i = 0; i < walls.size(); ++i)
            taps[i] = static_cast<size_t>(std::lround(rate * walls[i]));
        damping = 1.0f - std::exp(-tau * 4700.0f / rate);
        highPass = 1.0f - std::exp(-tau * 95.0f / rate);
    }
    void clear() noexcept {
        for (auto& line : lines) line.clear();
        for (auto& delay : diffusers) delay.clear();
        early.clear();
        filtered.fill(0);
        bass = 0;
    }
    void setDecay(float amount, bool initial) noexcept {
        const float t60 = 0.25f + 0.85f * amount;
        for (size_t i = 0; i < lines.size(); ++i)
            target[i] = std::exp(-6.907755f * seconds[i] / t60);
        if (initial)
            feedback = target;
    }
    float reflection(size_t i) const noexcept {
        const auto delay = taps[i];
        return early.data[early.head >= delay ? early.head - delay : early.head + early.data.size() - delay];
    }
    Stereo tick(Stereo in, float smooth) noexcept {
        const float mono = (in.l + in.r) * 0.5f;
        const float x = mono - follow(bass, mono, highPass);
        const float a = 0.31f * reflection(0) - 0.20f * reflection(3) + 0.16f * reflection(4);
        const float b = 0.29f * reflection(1) + 0.23f * reflection(2) - 0.15f * reflection(5);
        early.push(x);
        const float diffuse = diffusers[1].diffuse(diffusers[0].diffuse(x + 0.51f * (a + b)));

        // Four independent lossy paths with an orthonormal Hadamard junction.
        const float p = lines[0].read() + lines[1].read();
        const float q = lines[0].read() - lines[1].read();
        const float r = lines[2].read() + lines[3].read();
        const float s = lines[2].read() - lines[3].read();
        const std::array<float, 4> mix { p + r, q + s, p - r, q - s };
        const std::array<float, 4> send { diffuse + a, -diffuse + b, diffuse - b, diffuse - a };
        for (size_t i = 0; i < lines.size(); ++i) {
            const float g = follow(feedback[i], target[i], smooth);
            lines[i].push(0.31f * send[i] + 0.5f * g * follow(filtered[i], mix[i], damping));
        }
        return { a + 0.39f * (p - s), b + 0.39f * (q + r) };
    }
};

struct Channel {
    float low = 0, soft = 0, dc = 0;

    float process(float x, float tilt, float wear, float split, float rollOff, float dcCoeff) noexcept {
        const float bottom = follow(low, x, split);
        x += tilt * (0.54f * (x - bottom) - 0.32f * bottom);
        x += wear * 0.67f * (follow(soft, x, rollOff) - x);
        // Biased, smooth transfer with unity small-signal gain near the origin.
        const float driven = x * (1.0f + 1.4f * wear) + 0.10f;
        const float tape = driven / std::sqrt(1.0f + driven * driven) - 0.10f / std::sqrt(1.01f);
        x += wear * (tape * (1.0f - 0.33f * wear) - x);
        return x - follow(dc, x, dcCoeff);
    }
};

struct Bus {
    WoodenRoom room;
    Channel l, r;
    float smooth = 0, split = 0, rollOff = 0, dcCoeff = 0;
    float attack = 0, release = 0, recovery = 0, envelope = 0, limit = 1;
    float tone = 0, wear = 0, amount = 0, gain = 0, gainTarget = 0;
    bool initial = true;

    void prepare(float rate) {
        room.prepare(rate);
        smooth = 1.0f - decay(0.010f, rate);
        split = 1.0f - std::exp(-tau * 960.0f / rate);
        rollOff = 1.0f - std::exp(-tau * 5200.0f / rate);
        dcCoeff = 1.0f - std::exp(-tau * 12.0f / rate);
        attack = 1.0f - decay(0.006f, rate);
        release = 1.0f - decay(0.115f, rate);
        recovery = 1.0f - decay(0.061f, rate);
    }
    void clear() noexcept {
        room.clear();
        l = {};
        r = {};
        envelope = 0;
        limit = 1;
        initial = true;
    }
    void set(const FootboardParamSnapshot& p) noexcept {
        room.setDecay(p.room, initial);
        gainTarget = std::pow(10.0f, p.outputDb * 0.05f);
        if (initial) {
            tone = p.tone;
            wear = p.wear;
            amount = p.room;
            gain = gainTarget;
            initial = false;
        }
    }
    Stereo tick(Stereo in, const FootboardParamSnapshot& p) noexcept {
        follow(amount, p.room, smooth);
        follow(wear, p.wear, smooth);
        follow(tone, p.tone, smooth);
        follow(gain, gainTarget, smooth);
        const auto wet = room.tick(in, smooth);
        const float tilt = 2.0f * tone - 1.0f;
        float a = l.process(in.l + amount * wet.l, tilt, wear, split, rollOff, dcCoeff);
        float b = r.process(in.r + amount * wet.r, tilt, wear, split, rollOff, dcCoeff);
        const float peak = std::max(std::abs(a), std::abs(b));
        follow(envelope, peak, peak > envelope ? attack : release);
        const float drive = gain / (1.0f + wear * 1.8f * std::max(0.0f, envelope - 0.16f));
        a *= drive;
        b *= drive;
        const float level = peak * drive;

        // Instantaneous stereo-linked knee, then slow recovery. No lookahead.
        constexpr float ceiling = 0.9349f;
        constexpr float knee = 0.78f;
        follow(limit, 1.0f, recovery);
        if (level > knee) {
            const float d = level - knee;
            const float allowed = knee + d * (ceiling - knee) / (ceiling - knee + d);
            limit = std::min(limit, allowed / level);
        }
        return { bounded(a * limit, -ceiling, ceiling), bounded(b * limit, -ceiling, ceiling) };
    }
};

// Timing is measured in fractional grid steps. Each lane holds the next
// unconsumed cell, including one that lands before its nominal grid line.
// This avoids delaying the dry MIDI path or needing a previous audio block.
struct Groove {
    struct Cursor {
        int64_t index = 0;
        double due = 0;
    };
    std::array<Cursor, kNumVoices> lanes {};
    MeterSpec spec;
    int meter = -1;
    double bpm = 92, position = 0, increment = 0;
    double expectedPpq = 0;
    bool running = false, host = false, trackingPpq = false;

    int column(int64_t index) const noexcept {
        const int c = static_cast<int>(index % spec.stepsPerBar);
        return c < 0 ? c + spec.stepsPerBar : c;
    }
    double lilt(int step, float swing) const noexcept {
        if (spec.usesTriplets)
            return step % 3 == 2 ? 0.21 * swing : 0.0;
        return step % 2 == 1 ? (2.0 / 3.0) * swing : 0.0;
    }
    // Time variation depends on the musical address, never the number of
    // audio callbacks, rests or manual hits.
    static Random variation(int64_t index, size_t v) noexcept {
        uint32_t x = static_cast<uint32_t>(index) * 0x9e3779b9u + static_cast<uint32_t>(v + 1) * 0x85ebca6bu;
        x = (x ^ (x >> 16)) * 0x7feb352du;
        return { (x ^ (x >> 15)) | 1u };
    }
    double when(int64_t index, size_t v, const FootboardParamSnapshot& p) const noexcept {
        const int step = column(index);
        const double drift = step == 0 ? 0.0 : 0.012 * p.humanize * variation(index, v).bipolar();
        const double pocket = v >= 1 && v <= 3 ? -0.018 * p.pocket : 0.0;
        return static_cast<double>(index) + lilt(step, p.swing)
             + (drift + pocket) * bpm * spec.stepsPerBar / (60.0 * spec.beatsPerBar);
    }

    void begin(const FootboardParamSnapshot& p, const juce::AudioPlayHead::PositionInfo& transport,
               double rate, int samples, bool restart) noexcept {
        const auto tempo = transport.getBpm();
        const auto ppq = transport.getPpqPosition();
        const bool sync = p.hostSync && transport.getIsPlaying() && tempo && *tempo > 0.0 && *tempo <= 1000.0;
        const bool validPpq = sync && ppq && std::abs(*ppq) < 1.0e9;
        const bool start = !running || host != sync;
        const bool changed = meter != p.meter;
        const double oldBeat = position * spec.beatsPerBar / spec.stepsPerBar;
        host = sync;
        running = sync || p.playing;
        bpm = sync ? *tempo : static_cast<double>(p.tempo);
        meter = p.meter;
        spec = getMeterSpec(static_cast<MeterId>(meter));
        const double stepsPerBeat = spec.stepsPerBar / static_cast<double>(spec.beatsPerBar);
        increment = bpm * stepsPerBeat / (60.0 * rate);

        const bool seek = validPpq && (!trackingPpq || std::abs(*ppq - expectedPpq) > 1.5 * bpm / (60.0 * rate));
        trackingPpq = validPpq;
        if (validPpq)
            expectedPpq = *ppq + samples * bpm / (60.0 * rate);

        if (!running || restart)
            position = 0;
        else if (seek || start)
            position = validPpq ? *ppq * stepsPerBeat : 0.0;
        else if (changed)
            position = oldBeat * stepsPerBeat;

        if (!running)
            return;
        for (size_t v = 0; v < lanes.size(); ++v) {
            auto& lane = lanes[v];
            if (start || changed || restart || seek) {
                lane.index = static_cast<int64_t>(std::floor(position + increment * 0.5));
                // A pushed strike on the very first grid line can't be
                // played before start. Fire it now, but skip past seek events.
                if (position - static_cast<double>(lane.index) > increment * 0.5
                    && when(lane.index, v, p) < position - increment * 0.5)
                    ++lane.index;
            }
            lane.due = when(lane.index, v, p);
        }
    }

    template <class Trigger>
    void tick(const FootboardParamSnapshot& p, const AtomicPattern& pattern, Trigger&& trigger) noexcept {
        for (size_t v = 0; v < lanes.size(); ++v) {
            auto& lane = lanes[v];
            while (lane.due <= position + increment * 0.5) {
                const auto index = lane.index++;
                lane.due = when(lane.index, v, p);
                const int step = column(index);
                const auto strength = pattern.get(static_cast<int>(v), step);
                if (strength == 0 || (strength == 1 && p.density <= 0))
                    continue;

                const auto bar = (index - step) / spec.stepsPerBar;
                const bool down = step == 0;
                const bool heavy = down || (meter == static_cast<int>(MeterId::FiveFour) && step == 6)
                                        || (meter == static_cast<int>(MeterId::SixEight) && step == 6);
                float velocity = strength == 1 ? 0.49f * p.density : (strength == 2 ? 0.69f : 0.95f);
                if (strength == 2 && heavy)
                    velocity += down ? 0.052f : 0.031f;
                if (bar % 4 == 3 && step >= spec.stepsPerBar - spec.groupSize)
                    velocity *= 1.0f + 0.17f * bounded((p.density - 0.72f) / 0.28f);
                auto rng = variation(index, v);
                rng.next();
                velocity *= 1.0f + 0.15f * p.humanize * rng.bipolar();
                trigger(static_cast<int>(v), velocity, heavy);
            }
        }
        position += increment;
    }

    void publish(FootboardTelemetry& t, float swing) const noexcept {
        const double grid = position + 1.0e-8;
        const double bar = std::floor(grid / spec.stepsPerBar);
        const double local = grid - bar * spec.stepsPerBar;
        const double phase = local / spec.stepsPerBar;
        int step = std::clamp(static_cast<int>(local), 0, spec.stepsPerBar - 1);
        if (local < step + lilt(step, swing))
            --step;
        // An odd number of pulses leaves the weight at the opposite end
        // of the arc. Carry that parity into the following bar.
        const double pulse = phase * spec.pulsesPerBar;
        const double parity = std::fmod(bar * spec.pulsesPerBar, 2.0);
        const auto angle = static_cast<float>(std::cos(std::numbers::pi * (pulse + parity)));
        t.currentStep.store(running ? step : -1, relaxed);
        t.currentPulse.store(running ? static_cast<int>(pulse) : 0, relaxed);
        t.barPhase.store(running ? static_cast<float>(phase) : 0.0f, relaxed);
        // JUCE's clockwise screen coordinates put negative angles to the
        // left. In 6/8 the weight is left on ONE, right on FOUR.
        t.pendulumAngle.store(running ? -angle : 0.0f, relaxed);
        t.effectiveBpm.store(static_cast<float>(bpm), relaxed);
        t.isRunning.store(running, relaxed);
        t.usingHostClock.store(host, relaxed);
    }
};

} // namespace

struct FootboardEngine::Impl {
    double rate = 0;
    float release = 0, energyFall = 0;
    Bus bus;
    Groove groove;
    Random random;
    std::array<Bank, kNumVoices> banks {};
    std::array<float, kNumVoices> levels {};
    std::array<float, FootboardTelemetry::kScopeSize> scope {};
    uint32_t writePos = 0;
    int stride = 1, countdown = 0;
    float scopePeak = 0;

    void silence() noexcept {
        for (auto& bank : banks)
            bank = {};
        bus.clear();
        scope.fill(0);
        writePos = 0;
        countdown = stride;
        scopePeak = 0;
    }
    void reset() noexcept {
        silence();
        groove = {};
        random.state = 0x744ec17bu;
    }
    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
        stride = static_cast<int>(std::lround(0.001 * rate));
        const float fs = static_cast<float>(rate);
        release = decay(0.001f, fs);
        energyFall = decay(0.108f, fs);
        bus.prepare(fs);
        reset();
    }

    void render(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi,
                const FootboardParamSnapshot& p, const AtomicPattern& pattern, FootboardTelemetry& t,
                LockFreeCommandQueue<64>& commands, const juce::AudioPlayHead::PositionInfo& transport) noexcept {
        const int samples = out.getNumSamples();
        if (rate <= 0 || out.getNumChannels() == 0 || samples == 0) {
            out.clear();
            return;
        }
        auto* l = out.getWritePointer(0);
        auto* r = out.getNumChannels() >= 2 ? out.getWritePointer(1) : nullptr;
        for (int ch = 2; ch < out.getNumChannels(); ++ch)
            out.clear(ch, 0, samples);

        const auto trigger = [&](int v, float velocity, bool heavy) {
            const float amplitude = bounded(velocity);
            if (v >= 0 && v < kNumVoices && amplitude > 0)
                banks[static_cast<size_t>(v)].strike(static_cast<VoiceId>(v), amplitude, p.humanize, heavy,
                                                       static_cast<float>(rate), random.next());
        };
        bool restart = false;
        UiAudioCommand cmd;
        for (int n = 0; n < 64 && commands.pop(cmd); ++n) {
            switch (cmd.type) {
                case UiAudioCommand::Type::TriggerVoice: trigger(cmd.voiceIndex, cmd.velocity, false); break;
                case UiAudioCommand::Type::ResetBar: restart = true; break;
                case UiAudioCommand::Type::AllSoundOff: silence(); break;
            }
        }
        if (bus.initial)
            levels = p.levels;
        bus.set(p);
        groove.begin(p, transport, rate, samples, restart);

        auto next = midi.begin();
        const auto end = midi.end();
        float peakL = 0, peakR = 0;
        for (int i = 0; i < samples; ++i) {
            while (next != end && (*next).samplePosition <= i) {
                const auto event = *next++;
                // Access the short message in-place. Even ignoring a long
                // SysEx mustn't allocate a temporary owning MidiMessage.
                if (event.numBytes == 3) {
                    const auto status = event.data[0] & 0xf0;
                    if (status == 0x90 && event.data[2] != 0)
                        trigger(voiceForNote(event.data[1]), static_cast<float>(event.data[2]) / 127.0f, false);
                    else if (status == 0xb0 && event.data[1] == 120)
                        silence();
                }
            }
            if (groove.running)
                groove.tick(p, pattern, trigger);

            Stereo sum;
            for (size_t v = 0; v < banks.size(); ++v) {
                const auto hit = banks[v].tick(release);
                const float fader = follow(levels[v], p.levels[v], bus.smooth);
                sum.l += hit.l * fader;
                sum.r += hit.r * fader;
                banks[v].energy *= energyFall;
            }
            const Stereo y = bus.tick(sum, p);
            const float mono = (y.l + y.r) * 0.5f;
            l[i] = r != nullptr ? y.l : mono;
            if (r != nullptr)
                r[i] = y.r;
            peakL = std::max(peakL, std::abs(l[i]));
            peakR = std::max(peakR, std::abs(r != nullptr ? y.r : mono));
            if (std::abs(mono) > std::abs(scopePeak))
                scopePeak = mono;
            if (--countdown == 0) {
                scope[writePos] = scopePeak;
                writePos = (writePos + 1) % FootboardTelemetry::kScopeSize;
                scopePeak = 0;
                countdown = stride;
            }
        }
        groove.publish(t, p.swing);
        for (size_t v = 0; v < banks.size(); ++v)
            t.voiceEnergy[v].store(banks[v].energy * levels[v], relaxed);
        t.outPeakL.store(peakL, relaxed);
        t.outPeakR.store(peakR, relaxed);
        for (size_t i = 0; i < scope.size(); ++i)
            t.scope[i].store(scope[i], relaxed);
        t.scopeWritePos.store(writePos, std::memory_order_release);
    }
};

FootboardEngine::FootboardEngine() : impl(std::make_unique<Impl>()) {}
FootboardEngine::~FootboardEngine() = default;
void FootboardEngine::prepare(double sampleRate) { impl->prepare(sampleRate); }
void FootboardEngine::reset() noexcept { impl->reset(); }

void FootboardEngine::processBlock(juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi,
                                   const FootboardParamSnapshot& controls, const AtomicPattern& pattern,
                                   FootboardTelemetry& telemetry, LockFreeCommandQueue<64>& commands,
                                   const juce::AudioPlayHead::PositionInfo& position) noexcept {
    const juce::ScopedNoDenormals noDenormals;
    impl->render(output, midi, sanitise(controls), pattern, telemetry, commands, position);
}

} // namespace footboard
