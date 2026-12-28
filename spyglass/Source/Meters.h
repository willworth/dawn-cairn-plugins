#pragma once

#include "Spyglass.h"

namespace spyglass::detail {
using std::numbers::pi;
using dawn::Frame;

struct Stereo {
    double l = 0, r = 0;
    Stereo operator+(Stereo b) const noexcept { return {l+b.l,r+b.r}; }
    Stereo operator-(Stereo b) const noexcept { return {l-b.l,r-b.r}; }
    Stereo operator*(double k) const noexcept { return {l*k,r*k}; }
    Frame frame() const noexcept {
        const auto audio = [](double x) { return std::abs(x) < 1.e-30 ? 0.f : static_cast<float>(x); };
        return {audio(l),audio(r)};
    }
    void flush() noexcept {
        if (std::abs(l) < 1.e-24) l = 0;
        if (std::abs(r) < 1.e-24) r = 0;
    }
};

inline double gain(double db) noexcept { return std::exp2(db/6.020599913279624); }
inline float level(double power) noexcept { return static_cast<float>(10*std::log10(std::max(1.e-12,power))); }
constexpr double gate = 1.1724653e-7; // -70 LUFS
inline float lufs(double power) noexcept { return std::max(-70.f,level(power)-.691f); }

struct Filter {
    double b0, b1, b2, a1, a2;
    Stereo z1 {}, z2 {};
    Stereo tick(Stereo x) noexcept {
        const auto y = x*b0+z1;
        z1 = x*b1-y*a1+z2;
        z2 = x*b2-y*a2;
        return y;
    }
    void flush() noexcept { z1.flush(); z2.flush(); }
};

struct Statistics {
    Filter shelf {}, cut {}, bass1 {}, bass2 {};
    double left = 0, right = 0, cross = 0, lowMid = 0, lowSide = 0;
    float peak = 0;

    void prepare(double rate) noexcept {
        *this = {};
        // BS.1770 K weighting. Prewarp each corner independently. The
        // RLB numerator is deliberately unnormalised. Sum both channels.
        const double g = std::tan(pi*1681.974450955533/rate);
        const double d = g/.7071752369554196, s = 1/(1+d+g*g);
        const double h = gain(3.999843853973347), m = std::pow(h,.4996667741545416);
        const double k = std::tan(pi*38.13547087602444/rate);
        const double q = k/.5003270373238773, t = 1/(1+q+k*k);
        shelf = {s*(h+m*d+g*g),2*s*(g*g-h),s*(h-m*d+g*g),2*s*(g*g-1),s*(1-d+g*g)};
        cut = {1,-2,1,2*t*(k*k-1),t*(1-q+k*k)};
        const auto low = [rate](double damping) {
            const double a = std::tan(pi*150/rate), b = damping*a, v = 1/(1+b+a*a);
            return Filter{v*a*a,2*v*a*a,v*a*a,2*v*(a*a-1),v*(1-b+a*a)};
        };
        bass1 = low(1.8477590650225735);
        bass2 = low(.7653668647301796);
    }
    void flush() noexcept {
        shelf.flush(); cut.flush(); bass1.flush(); bass2.flush();
    }
    double tick(Frame in) noexcept {
        const Stereo x {in.l,in.r};
        const auto y = cut.tick(shelf.tick(x));
        const auto low = bass2.tick(bass1.tick(x));
        left += x.l*x.l;
        right += x.r*x.r;
        cross += x.l*x.r;
        lowMid += (low.l+low.r)*(low.l+low.r);
        lowSide += (low.l-low.r)*(low.l-low.r);
        peak = std::max(peak,in.peak());
        return y.l*y.l+y.r*y.r;
    }
    template<class Output>
    void read(Output& out) const noexcept {
        const auto width = [](double middle, double sides) {
            if (sides <= 1.e-24) return -60.f;
            return std::clamp(level(sides/std::max(middle,1.e-24)),-60.f,60.f);
        };
        out.peak = level(static_cast<double>(peak)*peak);
        out.width = width(left+right+2*cross,left+right-2*cross);
        out.lowWidth = width(lowMid,lowSide);
        const double norm = std::sqrt(left*right);
        out.correlation = static_cast<float>(norm > 0 ? std::clamp(cross/norm,-1.,1.) : (left+right > 0 ? 0 : 1));
    }
};

struct Sum {
    double total = 0;
    uint64_t count = 0;
    void add(double v) noexcept { total += v; ++count; }
    double mean() const noexcept { return count ? total/static_cast<double>(count) : 0; }
};

// Revisit all surviving 400 ms windows for the relative gate. These are
// powers, not dB readings. A gate of -10 LU is one tenth of the power.
template<class Read>
double gated(size_t count, Read power) noexcept {
    const auto mean = [&](double threshold) {
        Sum sum;
        for (size_t j = 0; j < count; ++j) {
            const double v = power(j);
            if (v > threshold) sum.add(v);
        }
        return sum.mean();
    };
    return mean(std::max(gate,.1*mean(gate)));
}

// For the unlimited running meter, retain the actual sums and counts in
// 0.05 LU bins. Only the moving relative threshold is quantised.
struct Programme {
    std::array<Sum,2200> bins {};
    Sum all;
    void add(double power) noexcept {
        if (power <= gate) return;
        all.add(power);
        bins[std::min(bins.size()-1,static_cast<size_t>(200*std::log10(power/gate)))].add(power);
    }
    double read() const noexcept {
        const double relative = .1*all.mean();
        if (relative <= gate) return all.mean();
        Sum sum;
        for (size_t j = static_cast<size_t>(.5+200*std::log10(relative/gate)); j < bins.size(); ++j) {
            sum.total += bins[j].total;
            sum.count += bins[j].count;
        }
        return sum.mean();
    }
};

struct Meter {
    Statistics stats;
    Programme programme;
    std::array<double,30> history {};
    std::array<double,320> recent {}; // 32 seconds of overlapping blocks
    size_t cursor = 0, used = 0, next = 0, filled = 0;
    int clock = 0, hop = 0;
    double bucket = 0, shortTerm = 0, integrated = 0, last = 0;
    bool sound = false;

    void prepare(double rate, Spyglass::View::Meter& out) noexcept {
        stats.prepare(rate);
        stats.read(out);
        out.loudness = out.integrated = -70;
        programme = {};
        history = {};
        cursor = used = next = filled = 0;
        clock = 0;
        hop = static_cast<int>(std::lround(.1*rate));
        bucket = shortTerm = integrated = last = 0;
        sound = false;
    }
    bool tick(Frame in) noexcept {
        sound |= in.peak() > 0;
        bucket += stats.tick(in);
        if (++clock < hop) {
            if (!(clock & 255)) stats.flush();
            return false;
        }
        stats.flush();
        clock = 0;
        last = bucket/hop;
        bucket = 0;
        const bool active = sound;
        sound = false;
        history[cursor] = last;
        cursor = (cursor+1)%history.size();
        used = std::min(history.size(),used+1);
        double total = 0;
        for (size_t j = 0; j < used; ++j) {
            total += history[(cursor+history.size()-1-j)%history.size()];
            if (j != 3) continue;
            const double block = total*.25;
            // A silent hop can still complete a non-silent 400 ms
            // window. Keep it for the gate, holding the displayed value.
            programme.add(block);
            if (active) integrated = programme.read();
            recent[next] = block;
            next = (next+1)%recent.size();
            filled = std::min(recent.size(),filled+1);
        }
        if (active) shortTerm = total/static_cast<double>(used);
        return active;
    }
    double rolling() const noexcept {
        return gated(filled,[&](size_t i) { return recent[i]; });
    }
    void publish(Spyglass::View::Meter& out) const noexcept {
        stats.read(out);
        out.loudness = lufs(shortTerm);
        out.integrated = lufs(integrated);
    }
};

// The cache stores prefix sums in the original sample domain. Round only
// the interval ends, never the loop length or the actual playhead.
inline double loopPower(const Spyglass::Clip& clip, size_t from, size_t to) noexcept {
    const auto& prefix = clip.energy;
    if (prefix.size() < 2 || to <= from) return 0;
    const auto hop = static_cast<size_t>(std::lround(clip.rate*.1));
    const auto index = [&](size_t i) {
        return std::min(prefix.size()-1,(10*i+hop/2)/hop);
    };
    const size_t first = index(from), last = index(to);
    if (last <= first) return 0;
    const double scale = 10./static_cast<double>(hop);
    if (last-first < 40) return (prefix[last]-prefix[first])*scale/static_cast<double>(last-first);
    return gated((last-first-40)/10+1,[&](size_t j) {
        const auto at = first+10*j;
        return (prefix[at+40]-prefix[at])*(scale/40);
    });
}
} // namespace spyglass::detail
