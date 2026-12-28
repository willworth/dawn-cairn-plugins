#pragma once

#include "Spyglass.h"

namespace spyglass::detail {

// Bandglass's multirate analyser, packing *left and right* into a single
// complex transform. A side-only record must have a spectrum too.
class Spectrum {
    static constexpr size_t n = 512, points = Spyglass::points;
    static constexpr std::array<int,6> stages {0,2,4,6,7,8};
    struct Pair {
        float x = 0, y = 0;
        Pair operator+(Pair b) const noexcept { return {x+b.x,y+b.y}; }
        Pair operator-(Pair b) const noexcept { return {x-b.x,y-b.y}; }
        Pair operator*(float v) const noexcept { return {x*v,y*v}; }
        Pair times(Pair b) const noexcept { return {x*b.x-y*b.y,x*b.y+y*b.x}; }
        float power() const noexcept { return x*x+y*y; }
    };
    struct Half {
        Pair a, b, c, d, previous;
        bool odd = false;
        static Pair allpass(Pair x, Pair& state, float k) noexcept {
            const Pair y = state + x*k;
            state = x - y*k;
            if (std::abs(state.x) < 1.e-19f) state.x = 0;
            if (std::abs(state.y) < 1.e-19f) state.y = 0;
            return y;
        }
        bool decimate(Pair& x) noexcept {
            odd = !odd;
            if (odd) { previous = x; return false; }
            x = (allpass(allpass(x,a,.07986643f),b,.54535365f)
               + allpass(allpass(previous,c,.28382934f),d,.83441189f))*.5f;
            return true;
        }
    };
    struct Layer {
        std::array<Pair,n> ring {};
        size_t write = 0, filled = 0, first = points, last = 0;
        int clock = 0, hop = 0;
        float follow = 0;
        double weight = 0;
    };
    struct Bin { float from = 0, to = 0; };
    std::array<Half,12> halves {};
    std::array<Layer,stages.size()> layers {};
    std::array<Pair,n/2> roots {};
    std::array<float,n> hann {};
    std::array<float,n+1> fraction {};
    std::array<size_t,n> reversed {};
    std::array<Bin,points> bins {};
    std::array<float,points> recent {};
    std::array<double,points> total {};
    int start = 0, period = 0, elapsed = 0;
    bool sound = false;

    void transform(Layer& w, bool add) noexcept {
        std::array<Pair,n> data;
        const size_t gap = n-w.filled;
        for (size_t i = gap; i < n; ++i)
            data[reversed[i]] = w.ring[(w.write+i)&(n-1)]*hann[i];
        // One radix-2 pass and four radix-4 passes. Pairing stages
        // halves the traffic through this hot part of the analyser.
        for (size_t i = 0; i < n; i += 2) {
            const auto a = data[i], b = data[i+1];
            data[i] = a+b;
            data[i+1] = a-b;
        }
        for (size_t m = 2; m < n; m *= 4) {
            const size_t step = n/(4*m);
            for (size_t i = 0; i < n; i += 4*m)
                for (size_t j = 0; j < m; ++j) {
                    const size_t k = i+j;
                    const auto t = roots[j*step], u = roots[2*j*step];
                    const auto a = data[k], b = u.times(data[k+m]);
                    const auto c = data[k+2*m], d = u.times(data[k+3*m]);
                    const auto even = t.times(c+d), odd = Pair{t.y,-t.x}.times(c-d);
                    data[k] = a+b+even;
                    data[k+m] = a-b+odd;
                    data[k+2*m] = a+b-even;
                    data[k+3*m] = a-b-odd;
                }
        }
        // The two mirror bins sum to twice the two channels' combined
        // power. Hann mean square is 3/8. Count partial windows by the
        // fraction of their squared envelope actually over the signal.
        const float weight = fraction[w.filled];
        if (add) w.weight += weight;
        for (size_t i = w.first; i < w.last; ++i) {
            const auto [from,to] = bins[i];
            float sum = 0;
            for (size_t k = static_cast<size_t>(from); static_cast<float>(k) < to; ++k) {
                const auto edge = static_cast<float>(k);
                sum += (data[k].power()+data[n-k].power())*(std::min(to,edge+1)-std::max(from,edge));
            }
            const float p = sum*(8.f/(3.f*n*n));
            if (add) total[i] += p;
            auto& a = recent[i];
            a += (p-a*weight)*w.follow;
            if (p < 1.e-20f && weight > .99f) a = 0;
        }
    }
public:
    void prepare(double rate) noexcept {
        period = static_cast<int>(std::lround(.02*rate));
        start = 0;
        while (rate >= 88200.) { rate *= .5; ++start; }
        for (size_t i = 0; i < n; ++i) {
            const double a = 2*std::numbers::pi*static_cast<double>(i)/n;
            if (i < n/2) roots[i] = {static_cast<float>(std::cos(a)), -static_cast<float>(std::sin(a))};
            hann[i] = static_cast<float>(.5-.5*std::cos(a));
            size_t r = 0;
            for (size_t j = 1; j < n; j *= 2) r = 2*r + ((i & j) ? 1u : 0u);
            reversed[i] = r;
        }
        for (size_t i = 1; i <= n; ++i)
            fraction[i] = fraction[i-1]+hann[n-i]*hann[n-i]*(8.f/(3*n));
        for (size_t i = 0; i < layers.size(); ++i) {
            auto& w = layers[i];
            w.first = points;
            w.last = 0;
            const double hz = rate/(1 << stages[i]);
            // At the top, cover every transient with overlapping Hann
            // windows. In the bass a new transform every 20 ms suffices.
            w.hop = std::clamp(static_cast<int>(hz*.02),1,170);
            w.follow = static_cast<float>(-std::expm1(-w.hop/(hz*.15)));
        }
        for (size_t i = 0; i < points; ++i) {
            double f = Spyglass::frequency(i)/rate;
            if (f >= .5) continue;
            size_t layer = 0;
            while (layer+1 < stages.size()) {
                const double factor = 1 << (stages[layer+1]-stages[layer]);
                if (f*factor >= .4) break;
                ++layer;
                f *= factor;
            }
            auto& w = layers[layer];
            w.first = std::min(w.first,i);
            w.last = i+1;
            bins[i] = {static_cast<float>(.5+n*f*std::exp2(-1./24)),
                       static_cast<float>(std::min(n*0.5,.5+n*f*std::exp2(1./24)))};
        }
        clear();
    }

    // Do not splice a loop's last sample onto its first in the FFT.
    // The accumulator survives a lap, but no invented edge enters it.
    void restart() noexcept {
        halves = {};
        elapsed = 0;
        sound = false;
        for (auto& w : layers) { w.write = w.filled = 0; w.clock = 0; }
    }
    void clear() noexcept {
        restart();
        recent = {};
        total = {};
        for (auto& w : layers) w.weight = 0;
    }

    void feed(dawn::Frame in, bool add) noexcept {
        // Use the very same silence gate in a file and on the desk. A
        // tail in a long bass FFT cannot keep the clock running on its own.
        sound |= in.peak() > 0;
        add &= sound;
        if (++elapsed >= period) { elapsed = 0; sound = false; }
        Pair x {in.l,in.r};
        size_t stage = 0;
        for (size_t i = 0; i < layers.size(); ++i) {
            while (stage < static_cast<size_t>(start+stages[i]))
                if (!halves[stage++].decimate(x)) return;
            auto& w = layers[i];
            if (w.last == 0) continue;
            w.ring[w.write] = x;
            w.write = (w.write+1)&(n-1);
            w.filled = std::min(n,w.filled+1);
            if (++w.clock >= w.hop) {
                w.clock = 0;
                transform(w,add);
            }
        }
    }
    static float db(double v, float gain) noexcept {
        return v > 1.e-16 ? std::max(-120.f,static_cast<float>(10*std::log10(v))+gain) : -120.f;
    }
    template<class Array>
    void average(Array& out, float gain = 0) const noexcept {
        for (const auto& w : layers) {
            const double scale = w.weight > 0 ? 1/w.weight : 0;
            for (size_t i = w.first; i < w.last; ++i) {
                const auto value = db(total[i]*scale,gain);
                if constexpr (requires { out[i].store(value); }) out[i].store(value,std::memory_order_relaxed);
                else out[i] = value;
            }
        }
    }
    template<class Array>
    void snapshot(Array& out, float gain) const noexcept {
        for (size_t i = 0; i < points; ++i) out[i].store(db(recent[i],gain),std::memory_order_relaxed);
    }
};
} // namespace spyglass::detail
