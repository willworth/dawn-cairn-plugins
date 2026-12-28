#pragma once

#include "Sound.h"

namespace burnglass {

// Zoom into the bottom octaves by taking every fourth sample after filtering.
// That gives the bass the long window it needs without making a cymbal wait for it.
class Spectrum {
    static constexpr size_t n = 512, points = 120, levels = 5;
    static constexpr std::array<int,levels> stages {0,2,4,6,7};
    struct Pair {
        float x = 0, y = 0;
        Pair operator+(Pair b) const noexcept { return {x+b.x,y+b.y}; }
        Pair operator-(Pair b) const noexcept { return {x-b.x,y-b.y}; }
        Pair operator*(float v) const noexcept { return {x*v,y*v}; }
    };
    struct Bus {
        Pair left, right;
        Bus operator+(Bus b) const noexcept { return {left+b.left,right+b.right}; }
        Bus operator-(Bus b) const noexcept { return {left-b.left,right-b.right}; }
        Bus operator*(float v) const noexcept { return {left*v,right*v}; }
    };
    struct Half {
        Bus a, b, c, d, previous;
        bool odd = false;
        static Bus allpass(Bus x, Bus& state, float k) noexcept {
            const Bus y = state + x*k;
            state = x - y*k;
            const auto trim = [](float f) { return std::abs(f) < 1.e-20f ? 0.f : f; };
            state = {{trim(state.left.x),trim(state.left.y)},{trim(state.right.x),trim(state.right.y)}};
            return y;
        }
        bool decimate(Bus& x) noexcept {
            odd = !odd;
            if (odd) { previous = x; return false; }
            x = (allpass(allpass(x,a,.07986643f),b,.54535365f)
               + allpass(allpass(previous,c,.28382934f),d,.83441189f))*.5f;
            return true;
        }
    };
    struct Window {
        std::array<Bus,n> ring {};
        size_t write = 0, first = points, last = 0;
    };
    struct Span { float from = 0, to = 0; };
    std::array<Half, 11> halves {};
    std::array<Window,levels> windows {};
    std::array<Pair,n/2> roots {};
    std::array<float,n> hann {};
    std::array<size_t,n> reversed {};
    std::array<Span,points> bins {};
    std::array<Pair,points> power {}, average {};
    std::array<float,points> change {}, smoothed {};
    int firstStage = 0, clock = 0, hop = 0;
    size_t next = 0;

    // One complex transform holds two real waveforms, dry and processed.
    // Split conjugate pairs before summing power, including anti-phase stereo.
    void analyse(const Window& w, bool right) noexcept {
        std::array<Pair,n> data;
        for (size_t i = 0; i < n; ++i) {
            const auto v = w.ring[(w.write+i) & (n-1)];
            data[reversed[i]] = (right ? v.right : v.left)*hann[i];
        }
        for (size_t half = 1; half < n; half *= 2) {
            const size_t step = n/(2*half);
            for (size_t i = 0; i < n; i += 2*half)
                for (size_t j = 0; j < half; ++j) {
                    const Pair t = roots[j*step], a = data[i+j], b = data[i+j+half];
                    const Pair v {t.x*b.x-t.y*b.y,t.x*b.y+t.y*b.x};
                    data[i+j] = a+v;
                    data[i+j+half] = a-v;
                }
        }
        std::array<float,n/2> delta {};
        for (size_t i = 1; i < n/2; ++i) {
            const Pair a = data[i], b = data[n-i], sum = a+b, diff = a-b;
            // 4 for a peak-referenced sine, 1/4 to unpack, 1/2 for each
            // channel. The periodic Hann's mean square is 3/8.
            // Subtract complex amplitudes before taking power. A difference
            // of magnitudes would hide phase changes in Delta.
            const float dx = sum.y-sum.x, dy = -diff.x-diff.y;
            delta[i] = (dx*dx+dy*dy)*(4.f/(3.f*n*n));
            data[i] = Pair {sum.x*sum.x + diff.y*diff.y, sum.y*sum.y + diff.x*diff.x}
                      * (4.f/(3.f*n*n));
        }
        for (size_t i = w.first; i < w.last; ++i) {
            const auto [from,to] = bins[i];
            Pair energy;
            float diff = 0;
            for (size_t k = static_cast<size_t>(from); static_cast<float>(k) < to; ++k) {
                const auto edge = static_cast<float>(k);
                const auto weight = std::min(to,edge+1)-std::max(from,edge);
                energy = energy + data[k]*weight;
                diff += delta[k]*weight;
            }
            change[i] = right ? change[i]+diff : diff;
            power[i] = right ? power[i]+energy : energy;
        }
    }

    void feed(Bus x) noexcept {
        int stage = 0;
        for (size_t i = 0; i < levels; ++i) {
            while (stage < firstStage+stages[i])
                if (!halves[static_cast<size_t>(stage++)].decimate(x)) return;
            auto& w = windows[i];
            w.ring[w.write] = x;
            w.write = (w.write+1) & (n-1);
        }
    }

    static float db(float x) noexcept { return 10.f*std::log10(std::max(1.e-12f,x)); }

public:
    template<class View>
    void prepare(double rate, View& view) noexcept {
        static_assert(points == View::points);
        hop = static_cast<int>(rate / 43);
        firstStage = clock = 0;
        next = 0;
        halves = {};
        windows = {};
        power = average = {};
        change = smoothed = {};
        while (rate >= 88200.) { rate *= .5; ++firstStage; }
        for (size_t i = 0; i < n; ++i) {
            const double a = 2*std::numbers::pi*static_cast<double>(i)/n;
            if (i < n/2) roots[i] = {static_cast<float>(std::cos(a)), -static_cast<float>(std::sin(a))};
            hann[i] = static_cast<float>(.5-.5*std::cos(a));
            size_t r = 0;
            for (size_t j = 1; j < n; j *= 2) r = 2*r + ((i & j) ? 1u : 0u);
            reversed[i] = r;
        }
        for (size_t i = 0; i < points; ++i) {
            view.in[i].store(-120);
            view.out[i].store(-120);
            view.delta[i].store(-120);
            double f = View::frequency(i)/rate;
            if (f >= .5) continue;
            size_t layer = 0;
            while (layer+1 < levels) {
                const double factor = 1 << (stages[layer+1]-stages[layer]);
                if (f*factor >= .4) break;
                ++layer;
                f *= factor;
            }
            auto& w = windows[layer];
            w.first = std::min(w.first,i);
            w.last = i+1;
            bins[i] = {static_cast<float>(.5+n*f*std::exp2(-1./24)),
                       static_cast<float>(std::min(n*0.5,.5+n*f*std::exp2(1./24)))};
        }
        view.frames.store(0);
    }

    template<class View>
    void tick(dawn::Frame in, dawn::Frame out, View& view) noexcept {
        feed({{in.l,out.l},{in.r,out.r}});
        // Spread ten small transforms across the hop, at most one on a sample.
        if (next < 2*levels && clock >= static_cast<int>(next)*hop/10) {
            analyse(windows[next/2], (next&1) != 0);
            ++next;
        }
        if (++clock < hop) return;
        clock = 0;
        next = 0;
        for (size_t i = 0; i < points; ++i) {
            auto& a = average[i];
            a = a + (power[i]-a)*.135f;
            if (power[i].x < 1.e-20f) a.x = 0;
            if (power[i].y < 1.e-20f) a.y = 0;
            smoothed[i] = change[i] < 1.e-20f ? 0.f : smoothed[i]+(change[i]-smoothed[i])*.135f;
            view.delta[i].store(db(smoothed[i]),std::memory_order_relaxed);
            view.in[i].store(db(a.x),std::memory_order_relaxed);
            view.out[i].store(db(a.y),std::memory_order_relaxed);
        }
        view.frames.fetch_add(1,std::memory_order_release);
    }
};
} // namespace burnglass
