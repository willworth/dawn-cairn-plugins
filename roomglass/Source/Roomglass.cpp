#include "Roomglass.h"
#include <bit>

namespace roomglass {
using namespace dawn;

namespace {
using Point = Roomglass::Point;
using detail::Octaves;
constexpr float msPerMetre = 1000.f / 343.f;
constexpr float rootTwo = 1.41421356f;

float length(Point a, Point b) noexcept {
    const float x = a.x - b.x, y = a.y - b.y;
    return std::sqrt(x * x + y * y);
}

// Diffuse field absorption, 63 Hz to 8 kHz. Buildings 12 (2022), 1344,
// table 8 (heavy drape, plaster), Kroher 2011 appendix A (wood facing),
// Daikin AG 31-010 (marble, wood floor). Extend missing end bands flat.
constexpr std::array<Octaves, 4> absorption {{
    {.14f, .14f, .35f, .55f, .72f, .70f, .65f, .65f},
    {.25f, .25f, .15f, .10f, .09f, .08f, .08f, .07f},
    {.03f, .03f, .03f, .04f, .05f, .04f, .03f, .03f},
    {0, .01f, .01f, .01f, .01f, .02f, .02f, .02f}
}};
constexpr Octaves floorLoss {.10f, .15f, .11f, .10f, .07f, .06f, .07f, .07f};
constexpr Octaves air {0, 0, .0003f, .0006f, .001f, .0025f, .008f, .027f}; // 4m, per metre
constexpr float bounded(float seconds) noexcept { return std::clamp(seconds, .16f, 8.f); }

size_t samples(float rate, float ms) noexcept {
    return static_cast<size_t>(ms * (.001f * rate) + .5f);
}

float quiet(float x) noexcept { return std::abs(x) < 1.e-24f ? 0.f : x; }
} // namespace

Roomglass::Plan Roomglass::plan(const Settings& values) noexcept {
    Settings p;
    for (size_t i = 0; i < count; ++i) p[i] = controls[i].clamp(values[i], presets[0].values[i]);
    Plan result;
    const auto type = static_cast<Kind>(static_cast<int>(p[kind]));
    result.walls = type == room || type == hall;
    const float w = result.width = p[width], d = result.depth = result.walls ? p[depth] : w;
    const auto point = [w, d](float x, float y) {
        return Point {std::clamp(x * w, .3f, w - .3f), std::clamp(y * d, .3f, d - .3f)};
    };
    const Point src = result.source = point(p[sourceX], p[sourceY]);
    const Point mic = point(p[micX], p[micY]);
    const float r = result.distance = length(src, mic);
    const float nx = r > 1.e-5f ? (src.y - mic.y) / r : 1.f;
    const float ny = r > 1.e-5f ? (mic.x - src.x) / r : 0.f;
    const auto roomFor = [](float x, float extent, float normal) {
        if (std::abs(normal) < 1.e-7f) return 1.5f;
        return std::max(0.f, std::min(x - .3f, extent - .3f - x)) / std::abs(normal);
    };
    const float half = p[spread] * std::min({1.5f, roomFor(mic.x, w, nx), roomFor(mic.y, d, ny)});
    const Point left = result.micLeft = {mic.x - half * nx, mic.y - half * ny};
    const Point right = result.micRight = {mic.x + half * nx, mic.y + half * ny};
    if (!result.walls) {
        const bool coil = type == spring;
        const float size = std::sqrt(w * .5f);
        const float position = r / w;
        result.lateMs = (coil ? 9.f + 16.f * position : .32f + 1.4f * position) * size;
        result.pickupMs = (coil ? 3.2f : .65f) * size * (.5f + position);
        result.skewMs = p[spread] * (coil ? 1.3f : .85f) *
                        (.5f + p[micX] - p[sourceX] + .7f * (p[micY] - p[sourceY]));
        result.lateGain = 1.f;
        constexpr Octaves sheet {2.35f, 2.45f, 2.5f, 2.48f, 2.35f, 2.13f, 1.72f, 1.23f};
        constexpr Octaves springs {1.05f, 1.28f, 1.49f, 1.57f, 1.47f, 1.29f, 1.05f, .82f};
        for (size_t i = 0; i < bands; ++i)
            result.rt60[i] = bounded((coil ? springs : sheet)[i] * p[decay] * std::sqrt(size));
        return result;
    }

    result.directMs = r * msPerMetre;
    const float area = w * d;
    const float h = result.height = std::clamp(1.6f + .31f * std::sqrt(area), 2.4f, 14.f);
    const float volume = area * h, surface = 2.f * (area + (w + d) * h);
    Octaves loss {};
    for (size_t b = 0; b < bands; ++b) loss[b] = area * (floorLoss[b] + absorption[2][b]);
    Values<4> reflect {}, dull {};
    for (size_t i = 0; i < 4; ++i) {
        const float material = p[north + i] * 3.f;
        const auto j = std::min(size_t(2), static_cast<size_t>(material));
        const float fraction = material - static_cast<float>(j);
        for (size_t b = 0; b < bands; ++b) {
            const float a = lerp(absorption[j][b], absorption[j + 1][b], fraction);
            loss[b] += h * (i % 2 == 0 ? w : d) * a;
            if (b == 4) reflect[i] = std::sqrt(1.f - a);
        }
        // Separate from diffuse absorption: soft fibres scatter the specular
        // top end away from the geometrical ray. Add the squared time constants.
        constexpr Values<4> corners {2300, 8300, 14400, 20000};
        const float hz = lerp(corners[j], corners[j + 1], fraction);
        dull[i] = 1.f / (hz * hz);
    }
    for (size_t b = 0; b < bands; ++b) {
        const float equivalent = -surface * std::log1p(-loss[b] / surface) + air[b] * volume;
        result.rt60[b] = bounded(.161f * volume * p[decay] / equivalent);
    }
    // Omnidirectional critical distance at 1 kHz. The direct wire is our
    // reference, so only the diffuse field gets the reciprocal distance law.
    result.critical = .057f * std::sqrt(volume / result.rt60[4]);
    result.lateGain = r / result.critical;
    result.lateMs = (type == hall ? 2.55f : 1.24f) * msPerMetre * 4.f * volume / surface;

    // Unfold the rectangle. Trace from the receiver to each image, then fold
    // the intersections back into the room and reverse them into playing order.
    const float dl = length(src, left), dr = length(src, right);
    const auto ray = [&](Point image, int first, int second = -1) {
        auto& b = result.bounces[static_cast<size_t>(result.count++)];
        b.order = second < 0 ? 1 : 2;
        const auto crossing = [&](int wall, bool far) {
            if (wall == westWall || wall == eastWall) {
                const float x = wall == westWall ? 0.f : w;
                return ((far ? (wall == westWall ? 2.f * w : -w) : x) - mic.x) / (image.x - mic.x);
            }
            const float y = wall == southWall ? 0.f : d;
            return ((far ? (wall == southWall ? 2.f * d : -d) : y) - mic.y) / (image.y - mic.y);
        };
        const bool parallel = second >= 0 && (first % 2 == second % 2);
        float t = crossing(first, parallel), u = second < 0 ? 0.f : crossing(second, false);
        if (t < u) { std::swap(first, second); std::swap(t, u); }
        float gain = 1.f, slope = 0;
        for (size_t i = 0; i < static_cast<size_t>(b.order); ++i) {
            const int wall = b.wall[i] = i == 0 ? first : second;
            const auto fold = [](float v, float extent) { return std::min(std::abs(v), 2.f * extent - v); };
            const float v = i == 0 ? t : u;
            Point hit {fold(lerp(mic.x, image.x, v), w), fold(lerp(mic.y, image.y, v), d)};
            if (wall % 2 == 0) hit.y = wall == northWall ? d : 0.f;
            else hit.x = wall == eastWall ? w : 0.f;
            b.at[i] = hit;
            gain *= reflect[static_cast<size_t>(wall)];
            slope += dull[static_cast<size_t>(wall)];
        }
        b.ms = (length(mic, image) - r) * msPerMetre;
        const float l = length(left, image), rr = length(right, image);
        b.left = gain * dl / l;
        b.right = gain * dr / rr;
        b.leftMs = std::max(0.f, (l - dl) * msPerMetre);
        b.rightMs = std::max(0.f, (rr - dr) * msPerMetre);
        b.cutoff = 1.f / std::sqrt(slope);
    };
    ray({src.x, 2 * d - src.y}, northWall);
    ray({2 * w - src.x, src.y}, eastWall);
    ray({src.x, -src.y}, southWall);
    ray({-src.x, src.y}, westWall);
    ray({src.x, src.y - 2 * d}, northWall, southWall);
    ray({src.x - 2 * w, src.y}, eastWall, westWall);
    ray({src.x, src.y + 2 * d}, southWall, northWall);
    ray({src.x + 2 * w, src.y}, westWall, eastWall);
    for (int x : {westWall, eastWall})
        for (int y : {southWall, northWall})
            ray({x == eastWall ? 2 * w - src.x : -src.x, y == northWall ? 2 * d - src.y : -src.y}, x, y);
    return result;
}

namespace detail {
void Pole::tune(float rate, float frequency, float damping) noexcept {
    const float g = std::tan(.5f * tau * std::min(frequency / rate, .48f));
    a = 1.f / (1.f + g * (g + damping));
    b = g * a;
    c = g * b;
}
float Filter::band(float x, Pole p) noexcept {
    const float v = x - t;
    const float bp = p.a * s + p.b * v, lp = p.b * s + p.c * v;
    s = quiet(2.f * bp - s);
    t = quiet(t + 2.f * lp);
    return bp;
}
float Filter::split(float x, Pole p, bool high) noexcept {
    const float old = t;
    const float bp = band(x, p);
    const float low = .5f * (old + t);
    return high ? x - rootTwo * bp - low : low;
}

namespace {
constexpr Values<7> edges {88.74f, 176.78f, 353.55f, 707.1f, 1414.2f, 2828.4f, 5656.85f};
constexpr float lossPerSecond = 6.90775528f; // ln(1000)
constexpr float springHigh = 108, springLow = 4680;
constexpr Lines ratios {
    .709f, 1.313f, .877f, 1.147f, 1.391f, .797f, 1.067f, .607f,
    1.253f, .941f, 1.193f, .677f, .829f, 1.009f, .757f, 1.421f,
    1.359f, .907f, 1.103f, .649f, .977f, 1.227f, .737f, 1.039f,
    .563f, 1.277f, .863f, 1.457f, 1.173f, .773f, 1.373f, .691f
};
constexpr size_t offset(size_t i) noexcept { return (i * 13 + i * i * 6) % 32; }
float square(float x) noexcept { return x * x; }
float fourth(float x) noexcept { return square(square(x)); }
} // namespace

void Network::design(float rate, int architecture, float size, float stereo, const Octaves& rt,
                     float level, float spacing, float skew) noexcept {
    type = architecture;
    const bool spring = type == Roomglass::spring, plate = type == Roomglass::plate;
    const bool hall = type == Roomglass::hall;
    const size_t n = spring ? 3 : hall ? 32 : 16;
    side = (spring ? .51f : .577f) * stereo;
    mid = std::sqrt(1.f - side * side);
    const float ms = spring ? 33.f * size : plate ? 21.f * std::sqrt(size) :
                     (hall ? 21.f : 15.f) + (hall ? .61f : .44f) * size;
    const float poleHz = tau / rate;
    for (size_t i = 0; i < 3; ++i) {
        const float k = static_cast<float>(i);
        pickup[i] = samples(rate, i == 0 ? 0.f : spacing * k + (i == 1 ? .5f : -.5f) * skew);
        dispersion[i] = std::exp(-(560.f + 141.f * k) * poleHz);
    }

    // One shelf per octave boundary. A trapezoidal Butterworth section with
    // low gain G has power (G^2 + f^4)/(1 + f^4) at normalised frequency f.
    // Pre-emphasise the knots to undo the small overlap at adjacent centres.
    Octaves average {};
    for (size_t i = 0; i < n; ++i) {
        const float ratio = spring ? 1.f + .083f * static_cast<float>(i) : ratios[i];
        length[i] = samples(rate, ms * ratio);
        Octaves db {};
        for (size_t j = 0; j < db.size(); ++j) {
            float seconds = static_cast<float>(length[i]) / rate;
            if (spring) {
                // The slow end of the chirp spends much longer in the loop.
                // Include the allpass group delay in the loss per traversal.
                const float a = dispersion[i];
                seconds += coilSections * (1.f - a * a) / (rate * (1.f + a * a - 2.f * a * std::cos(poleHz * Roomglass::centres[j])));
            }
            db[j] = -lossPerSecond * seconds / rt[j];
            average[j] += db[j] / static_cast<float>(n);
        }
        Octaves knot {};
        for (size_t j = 0; j < db.size(); ++j) {
            const float l = db[j > 0 ? j - 1 : j], r = db[std::min(j + 1, db.size() - 1)];
            // When neighbouring slopes differ sharply, the slower one
            // dominates a measured octave. The upper neighbour contributes
            // more leakage because it has twice the bandwidth.
            const float bias = j + 1 == db.size() ? 0.f :
                std::min({0.f, .58f * (db[j] - 1.3f * l), 2.f * (db[j] - 1.3f * r)});
            knot[j] = std::min(.55f * db[j], db[j] + .30f * (2.f * db[j] - l - r) + bias);
        }
        // In very short rooms the sparse bottom mode needs a little less
        // damping to sustain the first few cycles.
        if (type == Roomglass::room) knot[0] *= 1.f - .26f * smooth((.5f - rt[0]) / .27f);
        // The slow side dominates an integrated octave when air loss rises
        // sharply. Compensate that bias at the open high-frequency end.
        knot.back() += .24f * std::min(0.f, db.back() - db[6]);
        gain[i] = std::exp(knot.back());
        for (size_t j = 0; j < low.size(); ++j) {
            const float g = std::exp(.5f * (knot[j] - knot[j + 1]));
            low[j][i] = g * g - 1.f;
            band[j][i] = rootTwo * (g - 1.f);
        }
    }

    // Energy of a unit impulse is the sum of its successive loop powers.
    // Average over linear frequency (white excitation), including the two
    // transducers' passband for Spring. Diffusers and scattering are lossless.
    float energy = 0;
    constexpr int bins = 96;
    const float hp = std::tan(.5f * poleHz * springHigh);
    const float lp = std::tan(.5f * poleHz * std::min(.48f * rate, springLow));
    for (int k = 0; k < bins; ++k) {
        const float f = (.5f + static_cast<float>(k)) * rate / (2 * bins);
        const float index = std::clamp(std::log2(f / 62.5f), 0.f, 7.f);
        const size_t j = std::min(size_t(6), static_cast<size_t>(index));
        const float g = lerp(average[j], average[j + 1], index - static_cast<float>(j));
        float pass = 1.f;
        if (spring) {
            const float w = std::tan(.5f * poleHz * f);
            pass = 1.f / ((1.f + fourth(hp / w)) * (1.f + fourth(w / lp)));
        }
        energy += pass / (1.f - std::exp(2.f * g));
    }
    scale = level * std::sqrt(bins / (static_cast<float>(n) * energy));
}

void Tank::prepare(float rate) {
    stride = std::bit_ceil(samples(rate, 190.f) + 2);
    mask = stride - 1;
    // Stagger the write heads across cache sets instead of mapping all
    // 52 lines to the same set on every sample.
    stride += 32;
    memory.resize(52 * stride);
    bass.tune(rate, springHigh);
    treble.tune(rate, springLow);
    for (size_t i = 0; i < poles.size(); ++i) poles[i].tune(rate, edges[i]);
    for (size_t i = 0; i < taps.size(); ++i)
        taps[i] = samples(rate, .2183f * static_cast<float>(offset(i)));
    constexpr Values<10> times {.113f, .223f, .359f, .557f, .883f, 1.397f, 2.101f, 3.331f, 4.697f, 6.791f};
    for (size_t i = 0; i < 20; ++i) {
        const float ms = times[i / 2] * (i % 2 == 0 ? 1.f : 1.173f);
        diffusion[0][i] = std::max(size_t(1), samples(rate, ms * .88f));
        diffusion[1][i] = std::max(size_t(1), samples(rate, ms * .39f));
        diffusion[2][i] = std::max(size_t(1), samples(rate, ms * 1.57f));
    }
    step = tau * .163f / rate;
    clear();
}
void Tank::clear() noexcept {
    clock = 0;
    s = t = {};
    coils = {};
    steel = {};
    hp = lp = {};
    sine = 0;
    cosine = 1;
}
float Tank::read(size_t line, size_t delay) const noexcept {
    return clock < delay ? 0.f : memory[line * stride + ((clock - delay) & mask)];
}
void Tank::write(size_t line, float x) noexcept {
    memory[line * stride + (clock & mask)] = quiet(x);
}

Frame Tank::scatter(Frame x, int type) noexcept {
    const auto& times = diffusion[type == Roomglass::room ? 0 : type == Roomglass::plate ? 1 : 2];
    const size_t end = type == Roomglass::room ? 14 : 20;
    for (size_t i = 0; i < end; i += 2) {
        const float k = i % 4 == 0 ? .625f : -.57f;
        const float l = read(32 + i, times[i]) - k * x.l;
        const float r = read(33 + i, times[i + 1]) + k * x.r;
        write(32 + i, x.l + k * l);
        write(33 + i, x.r - k * r);
        x = {l, r};
    }
    return x;
}

template<size_t N, bool moving>
void Tank::damp(Lines& line, const Network& a, const Network& b, float fade) noexcept {
    const auto blend = [fade](float x, float y) { return moving ? lerp(x, y, fade) : x; };
    for (size_t i = 0; i < N; ++i) line[i] *= blend(a.gain[i], b.gain[i]);
    for (size_t j = 0; j < poles.size(); ++j) {
        const Pole p = poles[j];
        for (size_t i = 0; i < N; ++i) {
            const float v = line[i] - t[j][i];
            const float bp = p.a * s[j][i] + p.b * v;
            const float lower = p.b * s[j][i] + p.c * v;
            s[j][i] = 2.f * bp - s[j][i];
            t[j][i] += 2.f * lower;
            line[i] += blend(a.low[j][i], b.low[j][i]) * (t[j][i] - lower)
                     + blend(a.band[j][i], b.band[j][i]) * bp;
        }
    }
    if ((clock & 31) == 0)
        for (size_t j = 0; j < poles.size(); ++j)
            for (size_t i = 0; i < N; ++i) {
                s[j][i] = quiet(s[j][i]);
                t[j][i] = quiet(t[j][i]);
            }
}

template<size_t N, bool moving>
Frame Tank::diffuse(Frame x, const Network& a, const Network& b, float fade) noexcept {
    x = scatter(x, a.type);
    Lines line;
    for (size_t i = 0; i < N; ++i) {
        const float old = read(i, a.length[i]);
        line[i] = moving ? lerp(old, read(i, b.length[i]), fade) : old;
    }
    damp<N, moving>(line, a, b, fade);
    // Normalised Walsh-Hadamard scattering, with a sign permutation to
    // prevent the two-pass symmetry of an unadorned Hadamard matrix.
    const auto butterfly = [&line](size_t strideN) {
        for (size_t i = 0; i < N; i += 2 * strideN)
            for (size_t j = i; j < i + strideN; ++j) {
                const float u = line[j], v = line[j + strideN];
                line[j] = u + v;
                line[j + strideN] = u - v;
            }
    };
    butterfly(1);
    butterfly(2);
    butterfly(4);
    butterfly(8);
    if constexpr (N == 32) butterfly(16);
    if (a.type == Roomglass::hall) {
        // A slow rotation moves the modes without interpolating (and thus
        // darkening) delay lines. The matrix remains orthogonal throughout.
        sine += step * cosine;
        cosine -= step * sine;
        if ((clock & 2047) == 0) {
            const float norm = 1.f / std::sqrt(square(sine) + square(cosine));
            sine *= norm;
            cosine *= norm;
        }
        for (size_t i = 0; i < N; i += 2) {
            const float u = line[i], v = line[i + 1];
            line[i] = cosine * u - sine * v;
            line[i + 1] = cosine * v + sine * u;
        }
    } else if (a.type == Roomglass::plate) {
        for (auto& stage : steel)
            for (size_t i = 0; i < N; ++i) {
                const float y = stage[i] - .68f * line[i];
                stage[i] = quiet(line[i] + .68f * y);
                line[i] = y;
            }
    }
    float m = 0, side = 0;
    constexpr float normal = N == 32 ? .176776695f : .25f;
    for (size_t i = 0; i < N; ++i) {
        const float sign = ((0x96a35c9bu >> i) & 1u) != 0 ? -normal : normal;
        const float drive = (i & 1) == 0 ? x.l : x.r;
        write(i, drive + sign * line[i]);
        const float tap = a.type == Roomglass::plate
            ? lerp(read(i, taps[i] + a.pickup[i % 3]), read(i, taps[i] + b.pickup[i % 3]), fade)
            : read(i, taps[i]);
        const float z = ((0x4ab79d25u >> i) & 1u) != 0 ? -tap : tap;
        m += z;
        side += (i & 2) == 0 ? z : -z;
    }
    return {m, side};
}

Frame Tank::drip(Frame x, const Network& a, const Network& b, float fade) noexcept {
    x.l = lp[0].split(hp[0].split(x.l, bass, true), treble, false);
    x.r = lp[1].split(hp[1].split(x.r, bass, true), treble, false);
    Lines line;
    for (size_t i = 0; i < 3; ++i)
        line[i] = lerp(read(i, a.length[i]), read(i, b.length[i]), fade);
    damp<3, true>(line, a, b, fade);
    line[0] += x.l;
    line[1] += .5f * (x.l + x.r);
    line[2] += x.r;
    for (auto& stage : coils)
        for (size_t i = 0; i < 3; ++i) {
            const float k = a.dispersion[i], y = stage[i] - k * line[i];
            stage[i] = quiet(line[i] + k * y);
            line[i] = y;
        }
    Values<3> y;
    for (size_t i = 0; i < 3; ++i) {
        write(i, line[i]);
        y[i] = lerp(read(i, a.pickup[i]), read(i, b.pickup[i]), fade);
    }
    return {y[0] - y[1] + y[2], 1.22474487f * (y[0] - y[2])};
}

Frame Tank::tick(Frame x, const Network& a, const Network& b, float fade) noexcept {
    Frame out;
    if (a.type == Roomglass::spring) out = drip(x, a, b, fade);
    else if (a.type == Roomglass::hall)
        out = fade > 0.f ? diffuse<32, true>(x, a, b, fade) : diffuse<32, false>(x, a, b, fade);
    else out = fade > 0.f ? diffuse<16, true>(x, a, b, fade) : diffuse<16, false>(x, a, b, fade);
    ++clock;
    const float m = out.l * lerp(a.mid, b.mid, fade), side = out.r * lerp(a.side, b.side, fade);
    const float scale = lerp(a.scale, b.scale, fade);
    return {(m + side) * scale, (m - side) * scale};
}
} // namespace detail

void Roomglass::Scene::build(const Settings& p, float fs) noexcept {
    settings = p;
    const auto model = plan(p);
    const auto extra = samples(fs, p[predelay]);
    delay = extra + samples(fs, model.lateMs);
    const float ref = 2.f * (1.f - std::cos(tau * 1000.f / fs));
    for (size_t i = 0; i < maxBounces; ++i) {
        const auto& b = model.bounces[i];
        // Solve |H(fc)|^2 = .5 for one real pole, then normalise at 1 kHz.
        const float h = 2.f - std::cos(tau * std::min(.5f, b.cutoff / fs));
        const float pole = h - std::sqrt(h * h - 1.f);
        const float norm = std::sqrt((1.f - pole) * (1.f - pole) + pole * ref);
        taps[i] = {extra + samples(fs, b.leftMs), extra + samples(fs, b.rightMs),
                   pole, b.left * norm, b.right * norm};
    }
    const float size = model.walls ? std::sqrt(model.width * model.depth) : std::sqrt(model.width * .5f);
    network.design(fs, static_cast<int>(p[kind]), size, p[spread], model.rt60, model.lateGain,
                   model.pickupMs, model.skewMs);
    hp.tune(fs, p[lowCut]);
    lp.tune(fs, p[highCut]);
    highPass = p[lowCut] > 20.f ? 1.f : 0.f;
    lowPass = p[highCut] < 20000.f ? 1.f : 0.f;
}

void Roomglass::prepare(float sampleRate) {
    rate = std::clamp(clean(sampleRate, 48000.f), 8000.f, 192000.f);
    // Up to 250 ms of pre-delay plus two traversals of a 40 m wall.
    history.resize(std::bit_ceil(samples(rate, 550.f) + 2));
    mask = history.size() - 1;
    for (auto& t : tanks) t.prepare(rate);
    mixStep = coefficient(rate, .007f);
    hop = glass::Trace<View::lanes>::hop(rate);
    for (size_t i = 0; i < bands; ++i) meterPole[i].tune(rate, centres[i], 1.f);
    reset();
}

void Roomglass::reset() noexcept {
    params.prepare(rate);
    current = tank = clock = 0;
    for (auto& t : tanks) t.clear();
    change = column = 0;
    pending = mixing = false;
    hp = lp = {};
    reflection = {};
    meterFilter = {};
    power = envelope = {};
    peaks = {};
    for (auto& e : view.energy) e.store(-120.f, std::memory_order_relaxed);
}

void Roomglass::update(const Settings& values, Transport) noexcept {
    const bool first = params.initial;
    params.set(values, controls, presets.front().values);
    const auto& p = params.goal;
    for (size_t i = 0; i < 3; ++i) {
        const bool solo = static_cast<size_t>(p[listen]) == i + 1;
        const float gain = p[direct + i] <= -40.f ? 0.f : dbGain(p[direct + i]);
        target[i] = solo && gain <= 0.f ? 1.f : gain;
        target[i + 3] = solo || p[listen] < .5f ? target[i] : 0.f;
    }
    target[6] = dbGain(p[output]);
    if (first) {
        mix = target;
        scene[current].build(p, rate);
    }
    mixing = mix != target;
    const auto& last = scene[change > 0 ? 1 - current : current].settings;
    pending = !std::equal(p.begin(), p.begin() + direct, last.begin());
    if (pending && change == 0) transition();
}

void Roomglass::transition() noexcept {
    auto& next = scene[1 - current];
    next.build(params.goal, rate);
    const bool switching = next.network.type != scene[current].network.type;
    if (switching) tanks[1 - tank].clear();
    span = static_cast<int>(rate * (switching ? .055f : .015f));
    change = span;
    pending = false;
}

Frame Roomglass::read(size_t delay) const noexcept {
    return delay > clock ? Frame {} : history[(clock - delay) & mask];
}

void Roomglass::measure(Frame sound) noexcept {
    peaks[2] = std::max(peaks[2], sound.peak());
    for (size_t i = 0; i < bands; ++i) {
        auto& f = meterFilter[i];
        const float l = f[1].band(f[0].band(sound.l, meterPole[i]), meterPole[i]);
        const float r = f[3].band(f[2].band(sound.r, meterPole[i]), meterPole[i]);
        // Avoid squaring a disappearing signal into the subnormal range.
        if (std::abs(l) > 1.e-18f) power[i] += .5f * l * l;
        if (std::abs(r) > 1.e-18f) power[i] += .5f * r * r;
    }
    if (++column < hop) return;
    view.trace.push(peaks);
    for (size_t i = 0; i < bands; ++i) {
        const float next = power[i] / static_cast<float>(hop);
        envelope[i] = quiet(.66f * envelope[i] + .34f * next);
        view.energy[i].store(10.f * std::log10(std::max(1.e-12f, envelope[i])), std::memory_order_relaxed);
    }
    column = 0;
    peaks = {};
    power = {};
}

Frame Roomglass::process(Frame input) noexcept {
    input = input.checked();
    if (mixing) {
        for (size_t i = 0; i < mix.size(); ++i) glide(mix[i], target[i], mixStep);
        mixing = mix != target;
    }
    const auto& a = scene[current];
    const auto& b = change > 0 ? scene[1 - current] : a;
    const float f = change > 0 ? smooth(1.f - static_cast<float>(change) / static_cast<float>(span)) : 0.f;
    const auto interp = [f](float x, float y) { return lerp(x, y, f); };
    const auto filter = [&](detail::Pole x, detail::Pole y) {
        return detail::Pole {interp(x.a, y.a), interp(x.b, y.b), interp(x.c, y.c)};
    };
    const auto send = [&](float x, size_t i) {
        const float hi = hp[i].split(x, filter(a.hp, b.hp), true);
        x = lerp(x, hi, interp(a.highPass, b.highPass));
        const float lo = lp[i].split(x, filter(a.lp, b.lp), false);
        return quiet(lerp(x, lo, interp(a.lowPass, b.lowPass)));
    };
    history[clock & mask] = {send(input.l, 0), send(input.r, 1)};
    Frame earlySound;
    if (a.network.type == room || a.network.type == hall || change > 0) {
        for (size_t i = 0; i < maxBounces; ++i) {
            const auto& u = a.taps[i];
            const auto& v = b.taps[i];
            auto& z = reflection[i];
            float l = read(u.l).l * u.left, r = read(u.r).r * u.right;
            if (change > 0) {
                l = interp(l, read(v.l).l * v.left);
                r = interp(r, read(v.r).r * v.right);
            }
            const float k = interp(u.pole, v.pole);
            z.l = quiet(l + k * z.l);
            z.r = quiet(r + k * z.r);
            earlySound.l += z.l;
            earlySound.r += z.r;
        }
    }

    Frame tailSound;
    const Frame u = read(a.delay), v = read(b.delay);
    if (change == 0 && clock < a.delay && !tanks[tank].started()) {
        // Start the modulation clock at the planned onset independently of
        // signal level. A pre-delay then shifts the entire impulse response.
        tailSound = {};
    } else if (a.network.type == b.network.type) {
        tailSound = tanks[tank].tick({interp(u.l, v.l), interp(u.r, v.r)}, a.network, b.network, f);
    } else {
        const auto old = tanks[tank].tick(u, a.network, a.network, 0);
        // Starting a fresh diffuser on an arbitrary sample edge would send
        // a step around the tank long after the output crossfade was over.
        const float ramp = smooth(6.f * (1.f - static_cast<float>(change) / static_cast<float>(span)));
        const auto fresh = tanks[1 - tank].tick({v.l * ramp, v.r * ramp}, b.network, b.network, 0);
        tailSound = {interp(old.l, fresh.l), interp(old.r, fresh.r)};
    }
    ++clock;
    if (change > 0 && --change == 0) {
        if (a.network.type != b.network.type) {
            tank = 1 - tank;
            if (b.network.type == plate || b.network.type == spring) reflection = {};
        }
        current = 1 - current;
        if (pending) transition();
    }
    peaks[0] = std::max(peaks[0], input.peak() * mix[0]);
    peaks[1] = std::max(peaks[1], earlySound.peak() * mix[1]);
    measure({tailSound.l * mix[2], tailSound.r * mix[2]});
    // Avoid even adding a positive zero to a negative zero on the wire.
    if (mix[4] <= 0.f && mix[5] <= 0.f)
        return {input.l * mix[3] * mix[6], input.r * mix[3] * mix[6]};
    const auto sum = [this](float x, float y, float z) {
        return (mix[3] * x + mix[4] * y + mix[5] * z) * mix[6];
    };
    return {sum(input.l, earlySound.l, tailSound.l), sum(input.r, earlySound.r, tailSound.r)};
}
} // namespace roomglass
