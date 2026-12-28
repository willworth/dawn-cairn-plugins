#include "Roomglass.h"
#include "Check.h"
#include <chrono>
#include <ctime>
#include <iomanip>

using namespace check;
using FX = roomglass::Roomglass;
using Settings = FX::Settings;
using Clock = std::chrono::steady_clock;

namespace {
constexpr std::array names {"Room", "Plate", "Spring", "Hall"};
using Audio = std::span<const Frame>;

Settings patch(int type = FX::room, int listen = FX::all) {
    auto p = FX::presets[0].values;
    p[FX::kind] = float(type);
    p[FX::listen] = float(listen);
    return p;
}

Samples render(Settings p, Audio input, int n, int rate = sr, int block = 256) {
    FX fx;
    fx.prepare(float(rate));
    Samples sound(n);
    for (int i = 0; i < n; ++i) {
        if (i % block == 0) fx.update(p);
        sound[i] = fx.process(size_t(i) < input.size() ? input[i] : Frame {});
        if ((i + 1) % block == 0) fx.publish();
    }
    return sound;
}
Samples response(Settings p, int n, int rate = sr) {
    const Frame impulse = both(1);
    return render(p, {&impulse, 1}, n, rate);
}
double energy(Audio audio) {
    double sum = 0;
    for (auto v : audio) sum += .5 * (double(v.l) * v.l + double(v.r) * v.r);
    return sum;
}
double db(double gain) { return 20 * std::log10(std::max(1.e-15, gain)); }
double longest(const FX::Plan& plan) { return *std::max_element(plan.rt60.begin(), plan.rt60.end()); }

// Independent octave analyser. Sixth-order Butterworth at each edge, in
// double precision so the 63 Hz fit still works at high sample rates.
Samples octave(Audio audio, double hz, int rate = sr) {
    Samples result(audio.begin(), audio.end());
    for (bool high : {true, false}) {
        const double w = std::tan(std::numbers::pi * std::min(.48, hz * (high ? std::sqrt(.5) : std::sqrt(2.)) / rate));
        for (int j = 0; j < 3; ++j) {
            const double k = 2 * std::sin((2 * j + 1) * std::numbers::pi / 12.);
            const double a = 1 / (1 + w * (w + k));
            const double b = (high ? 1 : w * w) * a, c = high ? -2 * b : 2 * b;
            const double d = 2 * (w * w - 1) * a, e = (1 + w * (w - k)) * a;
            double l1 = 0, l2 = 0, r1 = 0, r2 = 0;
            const auto one = [&](double x, double& s, double& t) {
                const double y = b * x + s;
                s = c * x - d * y + t;
                t = b * x - e * y;
                return float(y);
            };
            for (auto& f : result) f = {one(f.l, l1, l2), one(f.r, r1, r2)};
        }
    }
    return result;
}

struct Fit {
    double x = 0, y = 0, xx = 0, xy = 0, n = 0;
    void add(double time, double level) {
        x += time; y += level; xx += time * time; xy += time * level; ++n;
    }
    double rt() const { return -60 * (n * xx - x * x) / (n * xy - x * y); }
};

double schroeder(Audio band, int rate) {
    const double total = energy(band);
    Fit fit;
    double sum = 0;
    for (size_t i = band.size(); i-- > 0;) {
        const Frame v = band[i];
        sum += .5 * (double(v.l) * v.l + double(v.r) * v.r);
        if (sum > total * .32) break;
        if (sum > total * .00032) fit.add(double(i) / rate, 10 * std::log10(sum / total));
    }
    return fit.rt();
}

void decayCheck(Settings p, const std::string& label, int rate = sr) {
    p[FX::listen] = FX::lateOnly;
    const auto model = FX::plan(p);
    const auto audio = response(p, int((longest(model) * 1.15 + .35) * rate), rate);
    const auto level = db(std::sqrt(energy(audio)) / model.lateGain);
    std::cout << std::fixed << std::setprecision(3) << std::setw(18) << label << " plan";
    for (auto rt : model.rt60) std::cout << std::setw(7) << rt;
    std::cout << '\n' << std::setw(23) << "measured";
    bool match = true;
    for (size_t i = 0; i < FX::bands; ++i) {
        const double measured = schroeder(octave(audio, FX::centres[i], rate), rate);
        const bool ok = std::abs(measured / model.rt60[i] - 1.) <= (model.walls ? .15 : .2);
        std::cout << std::setw(6) << measured << (ok ? ' ' : '*');
        match &= ok;
    }
    std::cout << " level " << level << " dB\n";
    test(match, label + " octave RT60");
    test(std::abs(level) < 1.5, label + " diffuse energy");
}

void timing() {
    FX fx;
    fx.prepare(sr);
    for (int type = 0; type < 4; ++type) {
        auto p = patch(type);
        Random random;
        fx.reset();
        float max = 0;
        // Median of five wall-clock runs, plus CPU time to distinguish
        // scheduling contention on the build machine from the DSP cost.
        const auto cpu = std::clock();
        std::array<double, 5> times;
        for (auto& time : times) {
            const auto start = Clock::now();
            for (int i = 0; i < sr * 2; ++i) {
                if (i % 256 == 0) fx.update(p);
                max = std::max(max, fx.process({random.bipolar(), random.bipolar()}).peak());
            }
            time = std::chrono::duration<double>(Clock::now() - start).count();
        }
        const double elapsed = double(std::clock() - cpu) / CLOCKS_PER_SEC;
        std::sort(times.begin(), times.end());
        const double speed = 2. / times[2];
        std::cout << names[type] << " " << speed << "x wall time, " << 10 / elapsed << "x CPU, peak " << max << '\n';
        test(speed > 40 && max > 0 && std::isfinite(max), std::string(names[type]) + " stereo at 48 kHz above 40x");
    }
}

double dist(FX::Point a, FX::Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool paths(const FX::Plan& p) {
    const auto inside = [&](FX::Point v) {
        return v.x >= .29999 && v.x < p.width - .29999 && v.y >= .29999 && v.y < p.depth - .29999;
    };
    if (p.count != 12 || !inside(p.source) || !inside(p.micLeft) || !inside(p.micRight)) return false;
    const FX::Point centre {.5f * (p.micLeft.x + p.micRight.x), .5f * (p.micLeft.y + p.micRight.y)};
    if (std::abs(dist(p.source, p.micLeft) - dist(p.source, p.micRight)) > 1.e-5 ||
        std::abs(dist(centre, p.source) - p.distance) > 1.e-5) return false;
    int singles = 0;
    for (const auto& b : p.bounces) {
        FX::Point prev = p.source, image = prev;
        singles += b.order == 1;
        double metres = 0;
        for (int j = 0; j < b.order; ++j) {
            const auto v = b.at[j];
            if (v.x < -1.e-5 || v.x > p.width + 1.e-5 || v.y < -1.e-5 || v.y > p.depth + 1.e-5) return false;
            const std::array offsets {p.depth - v.y, p.width - v.x, v.y, v.x};
            if (std::abs(offsets[b.wall[j]]) > .00001) return false;
            if (b.wall[j] % 2 == 0) image.y = 2 * v.y - image.y;
            else image.x = 2 * v.x - image.x;
            metres += dist(prev, v);
            prev = v;
        }
        metres += dist(prev, centre);
        const auto excess = [&](FX::Point mic) { return (dist(mic, image) - dist(mic, p.source)) * 1000. / 343.; };
        if (std::abs(metres - dist(centre, image)) > .00005 || std::abs(b.ms - excess(centre)) > .0001 ||
            std::abs(b.leftMs - excess(p.micLeft)) > .0001 || std::abs(b.rightMs - excess(p.micRight)) > .0001)
            return false;
    }
    return singles == 4;
}

void geometry() {
    Random random;
    bool ok = true;
    auto p = patch();
    for (int n = 0; n < 2000; ++n) {
        for (size_t i = FX::width; i <= FX::west; ++i)
            p[i] = lerp(FX::controls[i].low, FX::controls[i].high, .5f + .5f * random.bipolar());
        const auto a = FX::plan(p), b = FX::plan(p);
        ok &= paths(a) && a.rt60 == b.rt60 && a.lateGain == b.lateGain;
        for (int j = 0; j < 12; ++j) ok &= a.bounces[j].leftMs == b.bounces[j].leftMs;
    }
    test(ok, "2,000 plans repeat exactly, capsules inside, 4 + 8 folded rays agree with images");
    const auto start = Clock::now();
    double sum = 0;
    for (int n = 0; n < 100000; ++n) {
        p[FX::sourceX] = float(n) * .00001f;
        const auto a = FX::plan(p);
        sum += a.bounces[n % 12].left + a.lateGain;
    }
    const auto cost = std::chrono::duration<double, std::nano>(Clock::now() - start).count() / 100000;
    std::cout << "plan " << cost << " ns/call\n";
    test(cost < 100000 && sum > 0, "Plan fits the 60 fps drawing budget");

    p = patch();
    const auto before = FX::plan(p);
    p[FX::north] = FX::stone;
    const auto after = FX::plan(p);
    ok = true;
    for (size_t i = 0; i < 12; ++i) {
        const auto& a = before.bounces[i];
        const auto& b = after.bounces[i];
        const bool hit = a.wall[0] == FX::northWall || (a.order > 1 && a.wall[1] == FX::northWall);
        ok &= hit ? b.left > a.left && b.right > a.right && b.cutoff > a.cutoff :
                    b.left == a.left && b.right == a.right && b.cutoff == a.cutoff;
    }
    test(ok, "Hardening the far wall brightens and raises exactly the rays that hit it");
    double prior = 0;
    ok = true;
    for (const auto material : {FX::velvet, FX::cedar, FX::plaster, FX::stone}) {
        for (size_t i = FX::north; i <= FX::west; ++i) p[i] = material;
        const auto rt = FX::plan(p).rt60[4];
        ok &= rt > prior;
        prior = rt;
    }
    p = patch();
    p[FX::width] *= 1.5f;
    p[FX::depth] *= 1.5f;
    const auto big = FX::plan(p);
    p[FX::decay] = .5f;
    test(ok && big.rt60[4] > before.rt60[4] && FX::plan(p).rt60[4] == big.rt60[4] * .5f,
         "1 kHz decay rises from velvet through cedar, plaster and stone, scales with size and Decay");
}

int first(Audio audio) {
    return int(std::find_if(audio.begin(), audio.end(), [](auto v) { return v.peak() > 0; }) - audio.begin());
}

bool arrivals(Settings p, int rate) {
    const auto plan = FX::plan(p);
    p[FX::listen] = FX::earlyOnly;
    const auto early = response(p, rate / 2, rate);
    const int extra = int(std::lround(p[FX::predelay] * rate * .001));
    const auto sample = [&](float ms) { return int(std::lround(ms * rate * .001)) + extra; };
    // Remove the other eleven predicted impulses, including their filter
    // tails. This also handles two images arriving on the very same sample.
    for (bool left : {true, false}) {
        std::array<std::vector<double>, 12> references;
        std::vector<double> residual;
        for (auto v : early) residual.push_back(left ? v.l : v.r);
        for (size_t j = 0; j < 12; ++j) {
            const auto& b = plan.bounces[j];
            const int pos = sample(left ? b.leftMs : b.rightMs);
            const double a = 2 - std::cos(2 * std::numbers::pi * b.cutoff / rate);
            const double k = 1 / (a + std::sqrt(a * a - 1));
            const double gain = left ? b.left : b.right;
            double value = gain * std::sqrt(1 + k * k - 2 * k * std::cos(2000 * std::numbers::pi / rate));
            for (int i = 0; i < rate / 200; ++i) {
                references[j].push_back(value);
                residual[pos + i] -= value;
                value *= k;
            }
        }
        for (double v : residual) if (std::abs(v) > .00005) return false;
        for (size_t j = 0; j < 12; ++j) {
            const auto& b = plan.bounces[j];
            const int pos = sample(left ? b.leftMs : b.rightMs);
            double re = 0, im = 0;
            if (references[j][0] + residual[pos] <= 0.) return false;
            for (size_t i = 0; i < references[j].size(); ++i) {
                const double value = references[j][i] + residual[pos + i];
                re += value * std::cos(2000 * std::numbers::pi * i / rate);
                im += value * std::sin(2000 * std::numbers::pi * i / rate);
            }
            if (std::abs(db(std::hypot(re, im) / (left ? b.left : b.right))) > .5) return false;
        }
    }
    int start = rate;
    for (auto& b : plan.bounces) start = std::min(start, sample(std::min(b.leftMs, b.rightMs)));
    p[FX::listen] = FX::lateOnly;
    const auto late = response(p, rate / 2, rate);
    return first(early) == start && first(late) == sample(plan.lateMs);
}

void impulses() {
    for (int rate : {44100, sr, 96000}) {
        bool ok = true;
        for (auto type : {FX::room, FX::hall})
            for (int preset : {0, 3, 10}) {
                auto p = FX::presets[preset].values;
                p[FX::kind] = float(type);
                p[FX::early] = p[FX::late] = 0;
                p[FX::lowCut] = 20;
                p[FX::predelay] = 17;
                p[FX::micX] = .31f;
                ok &= arrivals(p, rate);
            }
        test(ok, "Room and Hall, every capsule arrival, 1 kHz gain and tail onset at " + std::to_string(rate));
    }
    for (int type = 0; type < 4; ++type) {
        bool ok = true;
        for (auto solo : {FX::earlyOnly, FX::lateOnly}) {
            auto p = patch(type, solo);
            const auto orig = response(p, sr);
            p[FX::predelay] = 60;
            constexpr int shift = sr * 60 / 1000;
            const auto delayed = response(p, sr + shift);
            ok &= peak(Audio(delayed).first(shift)) == 0 && difference(orig, Audio(delayed).subspan(shift)) == 0;
        }
        test(ok, std::string(names[type]) + " pre-delay shifts both wet layers by precisely 2,880 samples");
    }
    auto p = patch(FX::room, FX::lateOnly);
    p[FX::sourceY] = .9f;
    p[FX::micX] = p[FX::sourceX];
    double initial = 0;
    bool ok = true;
    for (float distance : {1.f, 6.f}) {
        p[FX::micY] = p[FX::sourceY] - distance / p[FX::depth];
        const auto plan = FX::plan(p);
        const auto gain = std::sqrt(energy(response(p, sr * 3)));
        ok &= std::abs(db(gain / plan.lateGain)) < 1.5 && (distance < plan.critical || gain > 1.);
        if (distance == 1) initial = gain;
        else ok &= std::abs(db(gain / initial / 6.)) < .1;
    }
    test(ok, "1 to 6 m adds 15.56 dB to the tail and crosses unity beyond critical distance");
}

void routing() {
    Random noise;
    Samples dry(sr / 2);
    for (auto& v : dry) v = {noise.bipolar(), noise.bipolar()};
    dry[0] = {-8, 8};
    dry[1] = {-0.f, 0.f};
    for (int type = 0; type < 4; ++type) {
        auto p = patch(type);
        const auto all = render(p, dry, sr, sr, 37);
        const auto other = render(p, dry, sr, sr, 1024);
        const auto label = std::string(names[type]);
        test(difference(all, other) == 0, label + " identical across 37 and 1,024 sample blocks");
        // Distinct start times catch a modulation clock accidentally keyed
        // to the first nonzero sample. The output must be free to exceed 0 dBFS.
        Samples a(sr / 4), b(sr / 4), together(sr / 4);
        a[0] = {2, -3};
        b[901] = {1, 2};
        together[0] = a[0];
        together[901] = b[901];
        const auto x = render(p, a, sr), y = render(p, b, sr), z = render(p, together, sr);
        double error = 0;
        for (size_t j = 0; j < z.size(); ++j)
            error = std::max({error, std::abs(double(x[j].l + y[j].l - z[j].l)), std::abs(double(x[j].r + y[j].r - z[j].r))});
        test(error < 2.e-5 && peak(z) >= 3, label + " linear superposition with staggered impulses and no output ceiling");
        Samples sum(sr);
        bool mute = true;
        for (int i = 1; i <= 3; ++i) {
            p[FX::listen] = float(i);
            const auto solo = render(p, dry, sr);
            p[FX::direct + i - 1] = -40;
            mute &= difference(solo, render(p, dry, sr)) == 0;
            for (size_t j = 0; j < sum.size(); ++j) {
                sum[j].l += solo[j].l;
                sum[j].r += solo[j].r;
            }
        }
        p[FX::listen] = FX::all;
        test(difference(all, sum) <= 1.e-6f && mute && peak(render(p, dry, sr)) == 0,
             label + " solos add to All, bottom stops mute and solo restores unity");
        p[FX::direct] = 0;
        p[FX::lowCut] = 600;
        p[FX::highCut] = 10000;
        auto wire = render(p, dry, int(dry.size()));
        bool equal = true;
        for (size_t j = 0; j < wire.size(); ++j)
            equal &= std::bit_cast<uint64_t>(dry[j]) == std::bit_cast<uint64_t>(wire[j]);
        test(equal, label + " bit-exact stereo wire through ±8 with filters engaged");
    }
    bool ok = true;
    for (auto layer : {FX::earlyOnly, FX::lateOnly}) {
        auto p = patch(FX::room, layer);
        const auto bypass = response(p, sr);
        p[FX::lowCut] = -100;
        p[FX::highCut] = 40000;
        ok &= difference(bypass, response(p, sr)) == 0;
        for (int frequency : {300, 20000}) {
            Samples tone(sr * 2);
            for (size_t i = 0; i < tone.size(); ++i) tone[i] = both(.1f * float(std::sin(2 * std::numbers::pi * frequency * i / sr)));
            auto filtered = p;
            filtered[FX::lowCut] = 600;
            filtered[FX::highCut] = 10000;
            const auto a = render(p, tone, sr * 2), b = render(filtered, tone, sr * 2);
            ok &= db(rms(region(b, 1, 2)) / rms(region(a, 1, 2))) < -10.;
        }
    }
    test(ok, "Both wet feeds bypass at stops and lose at least 10 dB at 300 Hz and 20 kHz with Abbey Road");
}



double centroid(Audio x) {
    double sum = 0;
    for (size_t i = 0; i < x.size(); ++i)
        sum += double(i) * .5 * (double(x[i].l) * x[i].l + double(x[i].r) * x[i].r);
    return 1000. * sum / (sr * energy(x));
}

// Normalised echo density approaches 1 for a Gaussian field.
double density(Audio audio) {
    const auto sigma = rms(audio);
    double crossings = 0;
    for (auto v : audio) crossings += (std::abs(v.l) > sigma) + (std::abs(v.r) > sigma);
    return crossings / (2 * audio.size() * .31731);
}

double correlation(Audio sound) {
    double dot = 0, l = 0, r = 0;
    for (auto v : sound) {
        dot += v.l * v.r;
        l += v.l * v.l;
        r += v.r * v.r;
    }
    return dot / std::sqrt(l * r);
}

// Compare every spectral peak with its local neighbourhood in a late,
// Hann-windowed slice. Catch a stray whistling mode, even in a bright tail.
double prominence(Audio sound) {
    constexpr size_t n = 8192;
    std::array<double, n> re {}, im {};
    for (size_t i = 0, j = 0; i < n; ++i) {
        re[j] = sound[i].l * (.5 - .5 * std::cos(2 * std::numbers::pi * i / n));
        size_t bit = n >> 1;
        while (bit && (j & bit)) { j ^= bit; bit >>= 1; }
        j ^= bit;
    }
    for (size_t width = 1; width < n; width *= 2)
        for (size_t j = 0; j < width; ++j) {
            const double a = -std::numbers::pi * j / width, c = std::cos(a), s = std::sin(a);
            for (size_t i = j; i < n; i += width * 2) {
                const double r = re[i + width] * c - im[i + width] * s;
                const double v = re[i + width] * s + im[i + width] * c;
                re[i + width] = re[i] - r; im[i + width] = im[i] - v;
                re[i] += r; im[i] += v;
            }
        }
    for (size_t i = 0; i < n / 2; ++i) re[i] = re[i] * re[i] + im[i] * im[i];
    double worst = 0;
    for (size_t i = 32; i < 2500; ++i) {
        double local = 0;
        for (size_t d = 3; d <= 32; ++d) local += re[i - d] + re[i + d];
        worst = std::max(worst, 60 * re[i] / local);
    }
    return 10 * std::log10(worst);
}

void acoustics() {
    std::array<Samples, 4> ir;
    for (int type = 0; type < 4; ++type) {
        auto p = patch(type, FX::lateOnly);
        p[FX::spread] = 0;
        const auto narrow = response(p, sr);
        bool mono = true;
        for (auto v : narrow) mono &= v.l == v.r;
        p[FX::spread] = 1;
        const auto& wide = ir[type] = response(p, 3 * sr);
        const double rho = correlation(wide);
        double loss = 0;
        for (auto fc : FX::centres) {
            auto band = octave(wide, fc);
            const auto before = rms(band);
            for (auto& f : band) f = both(.5f * (f.l + f.r));
            loss = std::max(loss, db(before / rms(band)));
        }
        const auto label = std::string(names[type]);
        std::cout << label << " correlation " << rho << ", worst mono loss " << loss << " dB\n";
        test(mono && std::abs(rho) < .6 && loss <= 3., label + " spread from perfect mono to compatible stereo");
        const std::array side {Frame {1, -1}};
        test(energy(render(p, side, sr)) > .01, label + " side-only input reaches the tail");
        if (type != FX::spring) {
            const auto dense = density(region(wide, .18, .2));
            const auto peakDb = prominence(region(wide, .4, .6));
            std::cout << label << " late density " << dense << ", tallest local peak " << peakDb << " dB\n";
            test(dense > .8 && peakDb < 18., label + " dense tail without isolated spectral peaks");
        }
        if (type == FX::spring || type == FX::plate) {
            const auto model = FX::plan(p);
            auto copy = p;
            copy[FX::north] = copy[FX::east] = copy[FX::south] = copy[FX::west] = FX::velvet;
            copy[FX::depth] = 37;
            const auto unchanged = response(copy, sr);
            copy[FX::micX] = .83f;
            p[FX::listen] = FX::earlyOnly;
            test(!model.walls && model.count == 0 && peak(response(p, sr)) == 0 &&
                 difference(unchanged, Audio(wide).first(sr)) == 0 && difference(unchanged, response(copy, sr)) > .0001f,
                 label + " has no walls or early taps, pickup position changes the sound");
        }
    }
    const double room = centroid(region(ir[FX::room], 0, .3)), hall = centroid(region(ir[FX::hall], 0, .3));
    const auto plate = density(region(ir[FX::plate], .01, .02));
    std::cout << "First 300 ms centroid Room " << room << ", Hall " << hall << " ms, Plate density " << plate << '\n';
    test(hall > room + 10., "Hall blooms later than Room in the same space");
    test(plate > .78, "Plate reaches diffuse density within 20 ms");
    const auto& spring = ir[FX::spring];
    const auto echo = Audio(spring).subspan(first(spring), int(.055 * sr));
    const double bass = centroid(octave(echo, 500)), treble = centroid(octave(echo, 4000));
    const auto power = [&](double hz) { return energy(octave(spring, hz)) / hz; };
    const auto low = 10 * std::log10(power(31.5) / power(1000));
    const auto high = 10 * std::log10(power(12000) / power(1000));
    std::cout << "Spring first chirp " << bass << " vs " << treble << " ms, band edges " << low << ", " << high << " dB\n";
    test(bass > treble + 9 && low < -12 && high < -12, "Spring disperses the first echo and confines the passband");
}

void telemetry() {
    FX fx;
    fx.prepare(sr);
    auto p = patch(FX::room, FX::directOnly);
    p[FX::early] = -4;
    p[FX::late] = -7;
    fx.update(p);
    for (int i = 0; i < sr; ++i) fx.process(i == 0 ? both(.5f) : Frame {});
    bool ok = fx.view.trace.written() == 200;
    for (int layer = 0; layer < 3; ++layer) {
        p[FX::listen] = float(layer + 1);
        const auto solo = response(p, sr);
        for (int j = 0; j < 200; ++j)
            ok &= std::abs(fx.view.trace.read(j)[layer] - .5f * peak(Audio(solo).subspan(j * 240, 240))) < .000001;
    }
    test(ok, "200 columns per second, all three peak lanes match solo audio even while listening to Direct");
    fx.reset();
    p = patch();
    p[FX::north] = FX::velvet;
    p[FX::west] = FX::cedar;
    const auto plan = FX::plan(p);
    fx.update(p);
    Random noise;
    std::array<Fit, FX::bands> fits;
    for (int i = -sr; i < sr * 2; ++i) {
        fx.process(i < 0 ? both(.3f * noise.bipolar()) : Frame {});
        if (i % 240 == 239)
            for (size_t j = 0; j < FX::bands; ++j) {
                const double t = double(i) / sr;
                if (t > .08 && t < plan.rt60[j] * .8) fits[j].add(t, fx.view.energy[j].load());
            }
    }
    ok = true;
    std::cout << "Meter RT60 ratios";
    for (size_t j = 0; j < FX::bands; ++j) {
        const double ratio = fits[j].rt() / plan.rt60[j];
        ok &= std::abs(ratio - 1) < .25;
        std::cout << ' ' << ratio;
    }
    std::cout << '\n';
    test(ok, "Eight meter slopes follow their octaves after a noise burst");
}



void stress() {
    FX fx;
    fx.prepare(sr);
    auto p = patch(FX::hall, FX::lateOnly);
    p[FX::width] = p[FX::depth] = 40;
    p[FX::decay] = 4;
    p[FX::micY] = .15f;
    p[FX::predelay] = 250;
    for (size_t j = FX::north; j <= FX::west; ++j) p[j] = FX::stone;
    fx.update(p);
    Random rng;
    double dcL = 0, dcR = 0, total = 0;
    float peakWet = 0, after = 0;
    bool sane = true;
    const auto plan = FX::plan(p);
    const int limit = int(sr * FX::tail);
    const int end = int(10 * longest(plan) * sr);
    int last = 0;
    for (int i = -sr * 60; i <= end; ++i) {
        const Frame v = fx.process(i < 0 ? Frame {2 * rng.bipolar(), 2 * rng.bipolar()} : Frame {});
        sane &= std::isfinite(v.l) && std::isfinite(v.r);
        if (i < 0) {
            dcL += v.l;
            dcR += v.r;
            total += double(v.l) * v.l + double(v.r) * v.r;
        }
        peakWet = std::max(peakWet, v.peak());
        if (i >= limit) after = std::max(after, v.peak());
        if (v.peak() > 0) last = i;
    }
    const double level = std::sqrt(total / (120 * sr));
    const double dc = std::max(std::abs(dcL), std::abs(dcR)) / (60 * sr * level);
    std::cout << "Hall RMS " << level << ", peak " << peakWet << ", DC " << db(dc)
              << " dBr, after host tail " << db(after) << " dBFS, last nonzero " << double(last) / sr << " s\n";
    test(sane && level > 1 && peakWet < 12 * plan.lateGain && dc < .005,
         "60 s of loud noise, 40 m stone Hall at maximum Decay, bounded without DC build-up");
    test(after < 1.e-6f && last < end - sr, "Below -120 dBFS by the declared tail and eventually bit-silent");

    constexpr auto inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    for (int rate : {8000, 22050, 44100, sr, 96000, 192000}) {
        fx.prepare(float(rate));
        const auto start = fx.view.trace.written();
        sane = true;
        for (int i = 0; i < rate * 2; ++i) {
            if (i % 173 == 0) {
                for (auto& f : p) f = rng.bipolar() * 1.e37f;
                p[FX::kind] = float((i / (rate / 5)) % 4);
                p[FX::listen] = FX::all;
                p[FX::late] = 6;
                p[(i / 173) % FX::count] = i % 2 == 0 ? nan : -inf;
                fx.update(p);
                fx.event({0xb0, 64, 127});
            }
            const auto v = fx.process({i % 3 == 0 ? inf : rng.bipolar() * 1.e37f, i % 5 == 0 ? nan : rng.bipolar() * 7});
            sane &= std::isfinite(v.l) && std::isfinite(v.r) && v.peak() < 5000;
        }
        sane &= fx.view.trace.written() - start == uint64_t(rate * 2 / glass::Trace<3>::hop(float(rate)));
        fx.update(patch());
        for (int i = 0; i < rate * 2; ++i)
            sane &= fx.process({}).peak() < 5000;
        fx.reset();
        fx.update(patch());
        for (int i = 0; i < rate; ++i) sane &= fx.process({}).peak() == 0;
        for (auto& v : fx.view.energy) sane &= v.load() == -120;
        sane &= fx.process({.25f, -.75f}).l == .25f;
        test(sane, "Wild automation, NaN, infinity, huge input, trace cadence, reset and recovery at " + std::to_string(rate));
    }
}

void moves() {
    constexpr double omega = 2 * std::numbers::pi * 179. / sr;
    FX fx;
    fx.prepare(sr);
    auto p = patch();
    fx.update(p);
    Samples sound;
    for (const auto param : {FX::sourceX, FX::sourceY, FX::micX, FX::micY, FX::spread, FX::north,
                             FX::east, FX::south, FX::west, FX::width, FX::depth, FX::predelay, FX::decay,
                             FX::lowCut, FX::highCut, FX::early, FX::late, FX::direct, FX::output, FX::kind, FX::listen}) {
        const auto& spec = FX::controls[param];
        const float orig = p[param];
        for (int i = 0; i < sr / 2; ++i) {
            if (i % 64 == 0) {
                if (param == FX::kind || param == FX::listen) p[param] = float((i / 4800) % 4);
                else p[param] = lerp(spec.low, spec.high, float(.5 - .5 * std::cos(i * 2 * std::numbers::pi / (sr / 2))));
                fx.update(p);
            }
            sound.push_back(fx.process(both(.18f * float(std::sin(omega * sound.size())))));
        }
        p[param] = orig;
    }
    fx.reset();
    p = patch(FX::room, FX::lateOnly);
    fx.update(p);
    Samples start(sr / 4);
    for (int i = 0; i < sr / 4; ++i) {
        if (i == sr / 20) {
            p[FX::predelay] = 250;
            fx.update(p);
        }
        start[i] = fx.process(i == 0 ? both(1) : Frame {});
    }
    test(rms(region(start, .08, .16)) > .00001, "Extending pre-delay at startup leaves the existing tail running");

    // A sine's largest possible step is 2 sin(w/2) times its amplitude.
    // Test against the local peak, and check second differences separately:
    // a single edited sample can hide inside a loud moving sinusoid.
    double step = 0, bend = 0;
    for (size_t i = 2; i < sound.size(); i += 512) {
        const size_t from = i > 512 ? i - 512 : 0;
        const double scale = std::max(.18, double(peak(Audio(sound).subspan(from, std::min(size_t(1536), sound.size() - from)))));
        for (size_t j = i; j < std::min(i + 512, sound.size()); ++j) {
            for (auto channel : {&Frame::l, &Frame::r}) {
                const auto a = sound[j].*channel, b = sound[j - 1].*channel, c = sound[j - 2].*channel;
                step = std::max(step, std::abs(a - b) / scale);
                bend = std::max(bend, std::abs(a - 2 * b + c) / scale);
            }
        }
    }
    std::cout << "Largest step " << step / omega << "x sine, curvature " << bend << " of local peak\n";
    test(step < 1.5 * omega && bend < .005, "No discontinuities sweeping every control and switching Type and Listen");
}



// The same dry performances drive every comparison. The formants move
// between vowels independently of the glottal pitch and consonant noise.
Samples singer() {
    struct Syllable { float start, duration, pitch, a, b, glide; };
    constexpr Syllable line[] {
        {.18f, .36f, 185.f, 445, 1780, 3}, {.58f, .27f, 208.f, 670, 1340, -2},
        {.89f, .41f, 246.f, 410, 2180, 5}, {1.49f, .64f, 220.f, 720, 1190, -8}
    };
    Samples audio(int(2.4 * sr));
    Random noise;
    float last = 0, prior = 0, phase = 0;
    for (size_t i = 0; i < audio.size(); ++i) {
        const float t = float(i) / sr, air = noise.bipolar();
        const float teeth = .25f * (air - 2 * last + prior);
        prior = last;
        last = air;
        float y = 0;
        for (auto v : line) {
            const float u = t - v.start;
            const bool hiss = v.start < .2f || v.start > 1.4f;
            const float attack = hiss ? .132f : .03f;
            y += smooth((u + attack) * 90.f) * smooth((.008f - u) * 65.f) * (hiss ? .14f * teeth : .075f * air);
            if (u < 0 || u >= v.duration) continue;
            const float f = v.pitch + v.glide * u / v.duration - 6.f * std::exp(-u * 54.f)
                            + 1.6f * std::sin(tau * 5.3f * t) + .24f * air;
            phase += f / sr;
            if (phase > 1) phase -= 1;
            const float shape = smooth(u * 30) * smooth((v.duration - u) * 16);
            float voice = 0;
            for (int h = 1; h <= 55; ++h) {
                const auto resonance = [=](float centre, float width) {
                    const float x = (f * h - centre) / width;
                    return 1.f / (1.f + x * x);
                };
                const float weight = 1.f / (h * std::sqrt(float(h))) + .69f * resonance(v.a + 80 * u, 95)
                                     + .24f * resonance(v.b - 160 * u, 145) + .073f * resonance(2950, 180);
                voice += weight * std::sin(tau * h * phase);
            }
            y += .128f * shape * (voice + .036f * air);
        }
        audio[i] = both(y);
    }
    return audio;
}

Samples guitar() {
    Samples audio(int(2.65 * sr));
    Random random;
    for (size_t i = 0; i < audio.size(); ++i) {
        const float t = float(i) / sr;
        float y = 0;
        for (auto [start, note] : {std::pair{.08f, 110.f}, {.39f, 164.81f}, {.66f, 277.18f},
                                   {.94f, 369.99f}, {1.27f, 329.63f}, {1.58f, 220.f}}) {
            const float u = t - start;
            if (u < 0) continue;
            y += .69f * pluck(u, note, 2.25f) + .05f * random.bipolar() * std::exp(-195 * u);
            for (int h = 10; h < 34; ++h)
                y += .13f / h * std::sin(tau * note * h * (1.f + .000037f * h * h) * u)
                     * std::exp(-u * (8.f + .83f * h)) * smooth(u * 1800);
        }
        audio[i] = both(y * smooth((2.64f - t) * 8));
    }
    return audio;
}

Samples hits() {
    Samples audio(int(1.7 * sr));
    Random random;
    float previous = 0;
    for (size_t i = 0; i < audio.size(); ++i) {
        float y = 0;
        const float t = float(i) / sr, white = random.bipolar(), bright = white - .66f * previous;
        previous = white;
        for (float start : {.09f, .99f}) {
            const float u = t - start;
            if (u >= 0)
                y += .3f * bright * std::exp(-u * 21) +
                     .24f * std::sin(tau * (172 * u - .72f * std::exp(-u * 85))) * std::exp(-u * 26);
        }
        for (float start : {.555f, .567f, .576f, 1.173f, 1.189f, 1.197f}) {
            const float u = t - start;
            if (u >= 0) y += .4f * bright * std::exp(-u * 131);
        }
        audio[i] = both(y);
    }
    return audio;
}

struct Clip { std::string name; Samples sound; };

void writeSet(std::vector<Clip> group) {
    float maximum = 0;
    for (const auto& clip : group) maximum = std::max(maximum, peak(clip.sound));
    if (!(maximum > 0 && std::isfinite(maximum))) { test(false, "Demo level"); return; }
    const float gain = .88f / maximum; // fixed across the set, including intentionally silent layers
    for (const auto& [title, audio] : group) {
        const auto path = destination / (title + ".wav");
        std::ofstream file(path, std::ios::binary);
        auto bytes = [&](uint32_t x, int n) {
            for (int i = 0; i < n; ++i) file.put(static_cast<char>((x >> (8 * i)) & 255));
        };
        const auto size = static_cast<uint32_t>(audio.size() * 6);
        file.write("RIFF", 4); bytes(size + 36, 4); file.write("WAVEfmt ", 8);
        bytes(16, 4); bytes(1, 2); bytes(2, 2); bytes(sr, 4); bytes(sr * 6, 4); bytes(6, 2); bytes(24, 2);
        file.write("data", 4); bytes(size, 4);
        for (auto v : audio)
            for (float x : {v.l, v.r}) bytes(static_cast<uint32_t>(std::lround(8388607.f * gain * x)), 3);
        file.close();
        const auto end = Audio(audio).last(sr / 20);
        test(file.good() && std::filesystem::file_size(path) == size + 44 && peak(end) * gain < .00015f, path.filename().string());
    }
}

Settings demo(int type) {
    constexpr std::array presets {0, 6, 8, 10};
    auto p = FX::presets[presets[type]].values;
    if (type == FX::room) {
        p[FX::early] = -2;
        p[FX::late] = -5;
        p[FX::decay] = .66f;
    } else if (type == FX::hall) {
        p[FX::decay] = .52f;
        p[FX::late] = -15;
    } else if (type == FX::plate) {
        p[FX::lowCut] = 100;
        p[FX::highCut] = 20000;
        p[FX::late] = -6;
    }
    return p;
}

int duration(Audio input, Settings p) {
    const auto plan = FX::plan(p);
    return int(input.size()) + int(sr * (1.32 * longest(plan) + .001 * (plan.lateMs + p[FX::predelay]) + .12));
}

void demos() {
    const auto voice = singer(), strings = guitar(), drums = hits();
    Samples sequence;
    std::vector<Clip> voices;
    for (int type = 0; type < 4; ++type) {
        const std::string name = std::string("Voice ") + names[type];
        auto p = demo(type);
        const auto n = duration(voice, p);
        auto dry = voice;
        dry.resize(n);
        voices.push_back({name + " 1 Dry", std::move(dry)});
        constexpr std::array layers {" 2 All", " 3 Direct", " 4 Early", " 5 Late"};
        for (int layer = FX::all; layer <= FX::lateOnly; ++layer) {
            p[FX::listen] = float(layer);
            voices.push_back({name + layers[layer], render(p, voice, n)});
        }
        p[FX::listen] = FX::all;
        const auto hit = render(p, drums, duration(drums, p));
        sequence.insert(sequence.end(), hit.begin(), hit.end());
    }
    writeSet(std::move(voices));
    writeSet({{"Hits Room Plate Spring Hall", std::move(sequence)}});
    const auto pair = [](Audio source, Settings a, Settings b, const std::string& firstName, const std::string& secondName) {
        const auto n = std::max(duration(source, a), duration(source, b));
        writeSet({{firstName, render(a, source, n)}, {secondName, render(b, source, n)}});
    };
    auto a = demo(FX::room);
    a[FX::sourceY] = .86f;
    a[FX::micX] = a[FX::sourceX];
    a[FX::micY] = .735f;
    a[FX::late] = -10;
    auto b = a;
    b[FX::micY] = .11f;
    pair(strings, a, b, "Guitar Distance 1 Near 1 m", "Guitar Distance 2 Far 6 m");
    a = b = demo(FX::room);
    for (size_t i = FX::north; i <= FX::west; ++i) {
        a[i] = FX::velvet;
        b[i] = FX::stone;
    }
    pair(strings, a, b, "Guitar Walls 1 Velvet", "Guitar Walls 2 Stone");
    a = b = demo(FX::room);
    b[FX::predelay] = 60;
    pair(voice, a, b, "Voice Delay 1 Zero", "Voice Delay 2 60 ms");
    a = b = demo(FX::plate);
    a[FX::listen] = b[FX::listen] = FX::lateOnly;
    a[FX::lowCut] = 20;
    b[FX::lowCut] = 600;
    b[FX::highCut] = 10000;
    pair(voice, a, b, "Voice Send 1 Open Plate", "Voice Send 2 Abbey Road Plate");
}

} // namespace

int main(int argc, char** argv) {
    if (!options(argc, argv)) return 2;
    std::cout << std::unitbuf;
    timing();
    for (int type : {FX::room, FX::hall}) {
        for (int preset : {0, 1, 2, 3, 4, 10, 11}) {
            auto p = FX::presets[preset].values;
            p[FX::kind] = float(type);
            p[FX::lowCut] = 20;
            p[FX::predelay] = 0;
            p[FX::late] = 0;
            decayCheck(p, std::string(names[type]) + " " + std::to_string(preset));
        }
    }
    for (int preset : {6, 8}) {
        auto p = FX::presets[preset].values;
        p[FX::lowCut] = 20;
        p[FX::highCut] = 20000;
        p[FX::late] = 0;
        decayCheck(p, names[int(p[FX::kind])]);
    }
    geometry();
    impulses();
    routing();
    for (int rate : {44100, 96000}) decayCheck(patch(FX::room), std::to_string(rate) + " Hz", rate);
    acoustics();
    telemetry();
    moves();
    stress();
    if (!destination.empty()) demos();
    return result();
}
