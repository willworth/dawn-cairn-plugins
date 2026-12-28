#pragma once

#include "Spyglass.h"
#include <numeric>

namespace spyglass::detail {

// A symmetric, zero-delay polyphase sinc. The transition occupies the last
// tenth of the smaller Nyquist band. On downsampling the kernel stretches
// in input samples, so sharpness and rejection stay the same even at 48:1.
class Converter {
    using Taps = std::vector<float>;
    Taps bank;
    size_t phases, radius, length;
    double step;
    bool exact;

    static double bessel(double x) noexcept {
        double term = 1, total = 1;
        for (int k = 1; k < 40; ++k) {
            term *= x/(4*k*k);
            total += term;
            if (term < total*1.e-16) break;
        }
        return total;
    }

    // Independent lanes also give the vectoriser a well-defined reduction
    // order without enabling fast-math on the rest of the plug-in.
    static float dot(const float* x, const float* h, size_t count) noexcept {
        std::array<float,16> lane {};
        for (size_t j = 0; j < count; j += lane.size())
            for (size_t k = 0; k < lane.size(); ++k)
                lane[k] += x[j+k]*h[j+k];
        for (size_t n = 8; n; n >>= 1)
            for (size_t k = 0; k < n; ++k) lane[k] += lane[k+n];
        return lane[0];
    }
public:
    Converter(double input, double output) : step(input/output) {
        const double scale = std::min(1.,output/input);
        const auto in = static_cast<size_t>(input), out = static_cast<size_t>(output);
        phases = out/std::gcd(in,out);
        exact = phases <= 2048 && input <= static_cast<double>(in) && output <= static_cast<double>(out);
        // A phase error shrinks in proportion to the reduced bandwidth.
        if (!exact) phases = static_cast<size_t>(std::ceil(2048*scale));
        radius = 8*static_cast<size_t>(std::ceil(11/scale));
        length = 2*radius;
        bank.resize(length*(phases+1));
        constexpr double beta2 = 12.8*12.8;
        const double norm = 1/bessel(beta2);
        for (size_t i = 0; i <= phases; ++i) {
            auto* h = bank.data()+length*i;
            const double offset = static_cast<double>(i)/static_cast<double>(phases);
            double sum = 0;
            for (size_t j = 0; j < length; ++j) {
                const double t = static_cast<double>(j+1)-static_cast<double>(radius)-offset;
                const double a = t/static_cast<double>(radius);
                const double w = .95*scale*std::numbers::pi*t;
                const double y = (std::abs(w) > 1.e-14 ? std::sin(w)/w : 1.)*norm*bessel(beta2*(1-a*a));
                h[j] = static_cast<float>(y);
                sum += y;
            }
            for (size_t j = 0; j < length; ++j) h[j] = static_cast<float>(h[j]/sum);
        }
    }

    void render(std::span<const float> l, std::span<const float> r, Spyglass::Clip& out) const {
        // Only pad at the ends. Even for a ten-minute master there is no
        // second, padded copy of the input.
        Taps edge(length);
        const bool mono = l.data() == r.data();
        for (size_t i = 0; i < out.size(); ++i) {
            const double t = static_cast<double>(i)*step;
            const auto at = static_cast<size_t>(t);
            const double f = (t-static_cast<double>(at))*static_cast<double>(phases);
            const auto phase = static_cast<size_t>(exact ? f+.5 : f);
            const auto* kernel = bank.data()+phase*length;
            const auto get = [&](std::span<const float> x) {
                const float* data;
                if (at+1 >= radius && at+radius < x.size()) {
                    data = x.data()+(at+1-radius);
                } else {
                    const auto first = std::max(radius,at+1)-radius;
                    const auto pad = first+radius-(at+1);
                    const auto n = std::min(length-pad,x.size()-first);
                    std::fill(edge.begin(),edge.end(),0.f);
                    std::copy_n(x.data()+first,n,edge.data()+pad);
                    data = edge.data();
                }
                const auto y = dot(data,kernel,length);
                if (exact) return y;
                return dawn::lerp(y,dot(data,kernel+length,length),static_cast<float>(f-static_cast<double>(phase)));
            };
            out.left[i] = get(l);
            out.right[i] = mono ? out.left[i] : get(r);
        }
    }
};
} // namespace spyglass::detail
