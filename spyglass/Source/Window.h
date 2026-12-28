#pragma once

#include "Meters.h"
#include <complex>

namespace spyglass::detail {
struct Ramp {
    double value = 0, target = 0, step = 0;
    int left = 0;
    void set(double v, int samples) noexcept {
        if (samples && std::abs(v-target) <= 0) return;
        target = v;
        left = samples;
        if (samples) step = (v-value)/samples;
        else value = v;
    }
    double tick() noexcept {
        if (left) value = --left ? value+step : target;
        return value;
    }
    bool active() const noexcept { return value > 0 || target > 0; }
};

// Bandglass's dewarped Butterworth cuts, specialised to two fixed pole
// pairs. Use the same analogue corner and 24 dB/octave law in both tools.
namespace window {
inline double square(double x) noexcept { return x*x; }
// In the ordinary bilinear filter the frequency variable is tan(w), w = pi*f/fs.
// Replace its square x by R(x) ~= atan(sqrt(x))^2. Rational interpolation of
// R(x)/x at zero and five Chebyshev points in log(1+x), from 0 to log(47).
// The frequency error is under 0.020% through 20 kHz at 44.1 kHz. Factoring
// the squared magnitude gives a minimum-phase cascade, with no audio delay.
constexpr double a = .4952320318899872, b = .02263880596918584;
constexpr double c = 1.1616348434991013, d = .28934325583567255, e = .009851542617160614;

inline double warped(double f) noexcept {
    // On low-rate sessions, keep an out-of-band centre beyond the
    // audible range. Only the skirt of that band should reach the audio.
    if (f >= .455) return pi*f;
    const double x = square(std::tan(pi*f));
    return std::sqrt(x*(1+x*(a+x*b))/(1+x*(c+x*(d+x*e))));
}

using Complex = std::complex<double>;
using Roots = std::array<Complex,3>;

// Solve R(x) = z for one analogue root. Cardano's larger cube root avoids
// cancellation. One Newton correction recovers the small bass root accurately.
inline Roots roots(Complex z) noexcept {
    const Complex scale = 1./(b-e*z);
    const Complex p = (a-d*z)*scale, q = (1.-c*z)*scale, r = -z*scale;
    const Complex h = (p*p-3.*q)/9., k = p*q/6.-p*p*p/27.-.5*r;
    const Complex t = std::sqrt(k*k-h*h*h);
    const Complex v = std::pow(std::norm(k+t) > std::norm(k-t) ? k+t : k-t,1./3.);
    Roots out;
    constexpr Complex u {-.5,.866025403784438647};
    size_t i = 0;
    for (Complex w : {v,v*u,v*std::conj(u)}) {
        auto x = w+h/w-p/3.;
        const Complex derivative = (3.*x+2.*p)*x+q;
        if (std::norm(derivative) > 1.e-16) x -= (((x+p)*x+q)*x+r)/derivative;
        out[i++] = x;
    }
    std::sort(out.begin(),out.end(),[](Complex l, Complex right) { return l.real() > right.real(); });
    return out;
}

// Stable spectral factors, written 1 + linear*s + quadratic*s^2. The
// three factors of the numerator and denominator of R are fixed.
using Factor = std::array<double,2>;
using Factors = std::array<Factor,3>;
inline Factor pair(double left, double right) noexcept { return {1/left+1/right,1/(left*right)}; }
constexpr double z1 = 1.5002854639015186, z2 = 4.429955257806606;
constexpr double p0 = 1.1005375887996438, p1 = 1.8391704300751701, p2 = 4.977611802808007;

// The real parts of two roots can cross high in the treble. Sorting by
// frequency alone would swap their states mid-drag. Continue each factor
// along the shortest path from its previous position instead.
inline void align(Factors& next, const Factors& previous) noexcept {
    double cost[3][3];
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j) {
            const auto [l,q] = previous[i];
            const auto [m,r] = next[j];
            cost[i][j] = square((l-m)/(l+m))+square((q-r)/(q+r));
        }
    Factors closest = next;
    double best = cost[0][0]+cost[1][1]+cost[2][2];
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j) {
            if (i == j) continue;
            const size_t k = 3-i-j;
            const double move = cost[0][i]+cost[1][j]+cost[2][k];
            if (move < best) { closest = {next[i],next[j],next[k]}; best = move; }
        }
    next = closest;
}

struct Section {
    struct Matrix { double r, t, u, direct, bandpass, lowpass; };
    Matrix m {}, step {}, end {};
    Stereo band {}, low {};

    void tune(Factor poles, Factor zeros, double dc, int span) noexcept {
        const auto [l,q] = poles;
        const double g = 1/std::sqrt(q), damp = l*g, norm = 1/(1+g*(damp+g));
        const auto [n1,n2] = zeros;
        const double bp = g*norm*(dc+n1-g*(damp+g)*n2);
        const double direct = n2*g*g+g*bp;
        end = {2*norm-1,2*g*norm,1-2*g*g*norm,direct,bp,dc-direct};
        if (!span) { m = end; return; }
        const double delta = 1./span;
        step = {(end.r-m.r)*delta,(end.t-m.t)*delta,(end.u-m.u)*delta,
                (end.direct-m.direct)*delta,(end.bandpass-m.bandpass)*delta,(end.lowpass-m.lowpass)*delta};
    }
    void advance() noexcept {
        m.r += step.r; m.t += step.t; m.u += step.u;
        m.direct += step.direct; m.bandpass += step.bandpass; m.lowpass += step.lowpass;
    }
    Stereo tick(Stereo x) noexcept {
        const Stereo y = x*m.direct + band*m.bandpass + low*m.lowpass;
        const Stereo move = x-low, v = band;
        band = v*m.r + move*m.t;
        low = x - move*m.u + v*m.t;
        return y;
    }
};

struct Edge {
    std::array<Section,6> filters {};
    std::array<Factors,2> previous {};
    Ramp wet;
    double goal = 0, current = 0;
    int moving = 0;
    bool highpass = false;

    void request(double corner, bool high, bool active, int fade) noexcept {
        if (active) {
            if (!wet.active()) {
                filters = {};
                moving = 0;
                current = 0;
            }
            highpass = high;
            goal = corner;
        }
        wet.set(active ? 1 : 0,fade);
    }

    // Interpolate the contractive trapezoidal state transitions. Direct
    // form coefficients would change the meaning of the stored samples.
    void tune(double rate, int stride) noexcept {
        const bool start = current <= 0;
        if (start || std::abs(goal-current) < 1.e-6*goal) current = goal;
        else current *= std::pow(goal/current,-std::expm1(-stride/(.006*rate)));
        const double f = warped(current/rate);
        const Factors zeros = highpass ? Factors {Factor{0,1/(f*f)},pair(z1,z1),pair(z2,z2)}
                                      : Factors {pair(p0,p0),pair(p1,p1),pair(p2,p2)};
        moving = start ? 0 : stride;
        for (size_t group = 0; group < 2; ++group) {
            const double h = group ? .3826834323650898 : .9238795325112867;
            const Complex pole = f*Complex{h,std::sqrt(1-h*h)};
            const auto x = roots(-pole*pole);
            Factors poles;
            for (size_t i = 0; i < 3; ++i) {
                const Complex inverse = 1./std::sqrt(-x[i]);
                poles[i] = {2*std::abs(inverse.real()), std::norm(inverse)};
            }
            if (!start) align(poles,previous[group]);
            previous[group] = poles;
            for (size_t i = 0; i < 3; ++i)
                filters[3*group+i].tune(poles[i],zeros[i],(highpass && !i) ? 0 : 1,moving);
        }
    }

    Stereo tick(Stereo x, double rate, int stride) noexcept {
        if (!wet.active()) return x;
        if (!moving && std::abs(goal-current) > 0) tune(rate,stride);
        if (moving) {
            if (--moving) for (auto& s : filters) s.advance();
            else for (auto& s : filters) s.m = s.end;
        }
        Stereo y = x;
        for (auto& s : filters) y = s.tick(y);
        const double amount = wet.tick();
        return amount >= 1 ? y : x+(y-x)*amount;
    }
    void flush() noexcept {
        for (auto& s : filters) { s.band.flush(); s.low.flush(); }
    }
};
} // namespace window
} // namespace spyglass::detail
