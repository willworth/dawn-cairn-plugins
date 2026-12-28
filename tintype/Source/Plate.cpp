#include "Plate.h"

#include <complex>
#include <numeric>
#include <vector>

namespace tintype {
using namespace dawn;

bool Plate::valid() const noexcept {
    if (!(root >= 30 && root <= 10800 && seconds >= .01f && seconds <= 4.1f && ratio[0] == 1.f)) return false;
    float sum = 0;
    for (const auto r : ratio) if (!(r >= 1 && r <= 96)) return false;
    for (const auto& spectrum : amplitude) {
        float energy = 0;
        for (const auto a : spectrum) {
            if (!(a >= 0 && a <= 1.01f)) return false;
            energy += a * a;
        }
        if (energy > 1.05f) return false;
        sum += energy;
    }
    for (const auto n : noise) if (!(n >= 0 && n <= 1)) return false;
    return sum > .01f;
}

// Compress large changes across the print while keeping its attack and movement.
// The held part of a photographed pluck should never fall into digital silence.
void Plate::balance() noexcept {
    std::array<float, frames> rms {};
    float peak = 0;
    size_t loudest = 0;
    for (size_t t = 0; t < frames; ++t) {
        const auto& row = amplitude[t];
        rms[t] = std::sqrt(std::inner_product(row.begin(), row.end(), row.begin(), 0.f));
        if (rms[t] > peak) { peak = rms[t]; loudest = t; }
    }
    if (peak < 1.e-10f) return;
    for (size_t t = 0; t < frames; ++t) {
        auto& row = amplitude[t];
        if (rms[t] < .01f * peak) {
            if (t > 0) { row = amplitude[t - 1]; continue; }
            row = amplitude[loudest];
            rms[t] = peak;
        }
        const float k = (.55f + .45f * std::sqrt(rms[t] / peak)) / rms[t];
        for (auto& a : row) a *= k;
    }
}

namespace {
float hump(float value, float centre, float width) {
    const float d = (value - centre) / width;
    return std::exp(-d * d);
}

// These negatives are drawn by hand in frequency space, not sampled instruments.
// Each is a moving timbre in its own right so the first note needs no file.
Plate draw(Subject subject) {
    Plate p;
    p.root = 220;
    p.seconds = 1.5f;
    constexpr std::array<float, 8> china {1, 2.71f, 4.16f, 5.37f, 7.24f, 9.58f, 11.79f, 15.11f};
    for (size_t j = 0; j < Plate::partials; ++j) {
        const auto n = static_cast<float>(j + 1);
        p.ratio[j] = n;
        for (size_t i = 0; i < Plate::frames; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(Plate::frames - 1);
            const auto odd = (j & 1u) == 0;
            auto& a = p.amplitude[i][j];
            auto& air = p.noise[i];
            switch (subject) {
                case Subject::porcelain:
                    p.ratio[j] = j < china.size() ? china[j] : n + 7.f;
                    a = j < china.size() ? std::exp(-n * (.105f + .72f * t)) / std::sqrt(n) : 0;
                    air = .78f * std::exp(-11.f * t) + .015f;
                    break;
                case Subject::ember:
                    a = (odd ? 1.f : .53f) * std::exp(-n * (.065f + .46f * t)) / std::pow(n, .66f);
                    if (j != 0) p.ratio[j] = n * (1.f + .0007f * n);
                    air = .35f * std::exp(-15.f * t);
                    break;
                case Subject::choir:
                    a = .42f / n + .84f * hump(n, 2.f + 1.4f * t, 1.06f)
                        + .31f * hump(n, 4.5f + 4.f * t, 1.2f) + .13f * hump(n, 11.f + 2.f * t, 1.1f);
                    air = .35f + .18f * t;
                    break;
                case Subject::paper:
                    a = (odd ? 1.f : .09f) * std::exp(-n * (.19f - .11f * t)) / n;
                    air = .85f - .31f * t;
                    break;
                case Subject::motor:
                    a = (.8f + .56f * std::cos(n * 2.1f + t * 9.f)) / std::pow(n, .91f);
                    air = .11f;
                    break;
                case Subject::harbour:
                    if (j != 0) p.ratio[j] = n * (1.f + .017f * std::sin(n * 8.19f));
                    a = (.8f + .64f * std::sin(t * 4.2f + n * 1.8f)) * std::exp(-.19f * n) / std::sqrt(n);
                    air = .43f;
                    break;
                case Subject::pollen:
                    if (j != 0) p.ratio[j] = n + .3f * std::sin(n * 4.4f);
                    a = .67f / n + .51f * hump(n, 1.8f + 12.f * t, 1.5f);
                    air = .17f;
                    break;
                case Subject::wire:
                    if (j != 0) p.ratio[j] = n * std::sqrt(1.f + .0021f * n * n);
                    a = (odd ? .74f : 1.f) * std::exp(-n * t * .37f) / std::pow(n, .72f);
                    air = .64f * std::exp(-7.f * t);
                    break;
                case Subject::total: break;
            }
        }
    }
    p.balance();
    return p;
}

constexpr size_t nfft = 4096;
constexpr float analysisRate = 24000;
constexpr float binHz = analysisRate / static_cast<float>(nfft);
using Bins = std::array<float, nfft / 2>;
using Complex = std::complex<float>;

// Offline radix-2 transform. The FFT and file I/O never run on the audio thread.
void transform(std::array<Complex, nfft>& x) {
    for (size_t i = 1, j = 0; i < nfft; ++i) {
        size_t bit = nfft / 2;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (size_t length = 2; length <= nfft; length *= 2) {
        const auto rotation = std::polar(1.f, -tau / static_cast<float>(length));
        for (size_t offset = 0; offset < nfft; offset += length) {
            Complex w {1, 0};
            for (size_t j = 0; j < length / 2; ++j) {
                const auto a = x[offset + j];
                const auto b = w * x[offset + j + length / 2];
                x[offset + j] = a + b;
                x[offset + j + length / 2] = a - b;
                w *= rotation;
            }
        }
    }
}

struct Peak { float frequency, magnitude; };

float fundamental(const std::vector<Peak>& peaks) {
    // Prefer a strong partial unless several others actually support a lower
    // fundamental. A single ringing cup must not end up two octaves too low.
    float best = -1, root = peaks.front().frequency;
    for (size_t i = 0; i < std::min<size_t>(peaks.size(), 12); ++i) {
        for (int divisor = 1; divisor <= 5; ++divisor) {
            const float candidate = peaks[i].frequency / static_cast<float>(divisor);
            if (candidate < 38) break;
            float score = 0;
            int votes = 0;
            for (const auto& peak : peaks) {
                const float harmonic = std::round(peak.frequency / candidate);
                if (harmonic < 1 || harmonic > 20) continue;
                const float distance = std::abs(peak.frequency - harmonic * candidate);
                if (distance > std::max(5.f, .015f * peak.frequency)) continue;
                score += peak.magnitude / std::sqrt(harmonic);
                if (peak.magnitude > .12f * peaks.front().magnitude) ++votes;
            }
            if (divisor > 1 && votes < 3) continue;
            if (score > best) { best = score; root = candidate; }
        }
    }
    return root;
}
} // namespace

const std::array<Plate, subjectCount>& stock() {
    static const auto bank = [] {
        std::array<Plate, subjectCount> result;
        for (size_t i = 0; i < result.size(); ++i) result[i] = draw(static_cast<Subject>(i));
        return result;
    }();
    return bank;
}

bool expose(std::span<const float> mono, double sampleRate, Plate& destination) {
    if (!(sampleRate >= 8000 && sampleRate <= 384000) || mono.size() < static_cast<size_t>(.018 * sampleRate))
        return false;
    // Low-pass before going down to a common analysis rate. Remove DC at source rate.
    const auto srcSize = std::min(mono.size(), static_cast<size_t>(sampleRate * 12.));
    const auto size = static_cast<size_t>(static_cast<double>(srcSize) * analysisRate / sampleRate);
    std::vector<float> signal(size);
    float dc = safeInput(mono.front()), maximum = 0;
    const auto highpass = cutoff(static_cast<float>(sampleRate), 27);
    const auto lowpass = cutoff(static_cast<float>(sampleRate), 9700);
    std::array<float, 4> lp {};
    size_t k = 0;
    float previous = 0;
    for (size_t i = 0; i < size; ++i) {
        const double time = static_cast<double>(i) * sampleRate / analysisRate;
        const auto at = static_cast<size_t>(time);
        while (k <= at + 1 && k < srcSize) {
            previous = lp.back();
            const auto x = safeInput(mono[k++]);
            float v = x - follow(dc, x, highpass);
            for (auto& y : lp) v = follow(y, v, lowpass);
        }
        signal[i] = at + 1 >= srcSize ? lp.back() : lerp(previous, lp.back(), static_cast<float>(time - static_cast<double>(at)));
        maximum = std::max(maximum, std::abs(signal[i]));
    }
    if (maximum < .00004f) return false;
    size_t begin = 0, end = size;
    while (begin < end && std::abs(signal[begin]) < maximum * .025f) ++begin;
    end = std::min(end, begin + static_cast<size_t>(4.f * analysisRate));
    while (end > begin && std::abs(signal[end - 1]) < maximum * .024f) --end;
    if (end < begin + 240) return false;

    Plate plate;
    plate.seconds = static_cast<float>(end - begin) / analysisRate;
    std::array<Bins, Plate::frames> frames {};
    Bins sum {};
    for (size_t t = 0; t < Plate::frames; ++t) {
        const auto progress = static_cast<float>(t) / static_cast<float>(Plate::frames - 1);
        const auto window = static_cast<int>(std::min<size_t>(end - begin, 2880));
        const int centre = static_cast<int>(begin) + static_cast<int>(.9f * progress * progress * static_cast<float>(end - begin));
        std::array<Complex, nfft> data {};
        for (int j = 0; j < window; ++j) {
            const int index = centre + j - window / 2;
            if (index >= static_cast<int>(begin) && index < static_cast<int>(end)) {
                const float w = .5f - .5f * std::cos(tau * static_cast<float>(j) / static_cast<float>(window));
                data[static_cast<size_t>(j)] = w * signal[static_cast<size_t>(index)];
            }
        }
        transform(data);
        for (size_t j = 6; j < sum.size() - 1; ++j) {
            const auto mag = std::abs(data[j]);
            frames[t][j] = mag;
            sum[j] += mag;
        }
    }

    std::vector<Peak> peaks;
    for (size_t j = 7; static_cast<float>(j) * binHz < 10600; ++j) {
        if (sum[j] <= sum[j - 1] || sum[j] <= sum[j + 1]) continue;
        // A Hann peak is much closer to a parabola in log magnitude. This
        // particularly matters for the bottom octave of bass and guitar.
        const auto left = std::log(std::max(1.e-20f, sum[j - 1]) / sum[j]);
        const auto right = std::log(std::max(1.e-20f, sum[j + 1]) / sum[j]);
        const auto shift = left + right < -1.e-7f ? .5f * (left - right) / (left + right) : 0.f;
        peaks.push_back({(static_cast<float>(j) + shift) * binHz, sum[j]});
    }
    if (peaks.empty()) return false;
    std::sort(peaks.begin(), peaks.end(), [](auto a, auto b) { return a.magnitude > b.magnitude; });
    if (peaks.size() > 96) peaks.resize(96);
    plate.root = fundamental(peaks);
    if (!std::isfinite(plate.root)) return false;
    plate.ratio.fill(1);
    size_t used = 1;
    for (const auto& peak : peaks) {
        const float ratio = peak.frequency / plate.root;
        if (ratio < 1.04f || ratio > 96 || peak.magnitude < .008f * peaks.front().magnitude) continue;
        bool near = false;
        for (size_t j = 0; j < used; ++j)
            if (std::abs(plate.ratio[j] - ratio) < std::max(.023f * ratio, 18.f / plate.root)) near = true;
        if (!near) plate.ratio[used++] = ratio;
        if (used == plate.partials) break;
    }
    std::sort(plate.ratio.begin(), plate.ratio.begin() + static_cast<std::ptrdiff_t>(used));
    for (size_t t = 0; t < Plate::frames; ++t) {
        const auto& frame = frames[t];
        const float total = std::inner_product(frame.begin(), frame.end(), frame.begin(), 0.f);
        float explained = 0, strongest = 0;
        for (size_t j = 0; j < used; ++j) {
            const auto at = static_cast<size_t>(std::lround(plate.ratio[j] * plate.root / binHz));
            auto& a = plate.amplitude[t][j];
            for (size_t bin = at - 2; bin <= at + 2 && bin < frame.size(); ++bin) {
                a = std::max(a, frame[bin]);
                explained += frame[bin] * frame[bin];
            }
            strongest = std::max(strongest, a);
        }
        plate.noise[t] = std::sqrt(unit(1.f - explained / std::max(1.e-14f, total)));
        // A little root under clatter makes a non-pitched object playable.
        auto& anchor = plate.amplitude[t][0];
        anchor = std::max(anchor, strongest * (.24f + .46f * plate.noise[t]));
    }
    plate.balance();
    if (!plate.valid()) return false;
    destination = plate;
    return true;
}
} // namespace tintype
