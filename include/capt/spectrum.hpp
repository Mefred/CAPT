#pragma once
#include "base.hpp"
namespace capt {
using Complex = std::complex<float>;
template <int N> struct Spectrum {
    Vec<N> window{};
    std::array<Complex, N / 2> roots{};
    std::array<int, N> reverse{};
    int length;
    Spectrum(int len) : length(len) {
        float norm = 0;
        for (int i = 0; i < len; i++) {
            window[i] = .5f - .5f * cosf(2 * pi * i / (len - 1));
            norm += sq(window[i]);
        }
        for (auto &w : window)
            w /= sqrtf(norm * N * .5f);
        for (int i = 0; i < N / 2; i++)
            roots[i] = std::polar(1.f, -2 * pi * i / N);
        for (int i = 1; i < N; i++)
            reverse[i] = (reverse[i / 2] >> 1) | ((i & 1) * N / 2);
    }
    Vec<N / 2 + 1> power(const float *x, int impulse = 0) const {
        std::array<Complex, N> a{};
        for (int i = 0; i < (impulse ? impulse : length); i++)
            a[reverse[i]] = x[i] * (impulse ? 1 : window[i]);
        for (int d = 1; d < N; d *= 2)
            for (int i = 0; i < N; i += 2 * d)
                for (int j = 0; j < d; j++) {
                    Complex u = a[i + j], v = roots[j * (N / (2 * d))] * a[i + j + d];
                    a[i + j] = u + v;
                    a[i + j + d] = u - v;
                }
        Vec<N / 2 + 1> p;
        for (int k = 0; k <= N / 2; k++)
            p[k] = std::norm(a[k]);
        return p;
    }
};
struct Filterbank {
    Spectrum<2048> spec{1200};
    Vec<34> f{};
    Bands oct{};
    struct Weight {
        int b;
        float w;
    };
    std::array<std::array<Weight, 2>, 855> bin{};
    Filterbank() {
        float l = logf(1 + .00437f * 80), h = logf(1 + .00437f * 20000);
        for (int i = 0; i < 34; i++)
            f[i] = expm1f(l + i * (h - l) / 33) / .00437f;
        Bands sums{};
        float avg = 0;
        for (int i = 0; i < 32; i++) {
            oct[i] = log2f(f[i + 1] / 1000);
            avg += oct[i] / 32;
        }
        for (float &v : oct)
            v -= avg;
        for (int k = 0; k < 855; k++) {
            float x = k * (rate / 2048.f);
            int n = 0;
            for (int j = 0; j < 32; j++)
                if (x >= f[j] && x < f[j + 2]) {
                    float w =
                        std::min((x - f[j]) / (f[j + 1] - f[j]), (f[j + 2] - x) / (f[j + 2] - f[j + 1]));
                    bin[k][n++] = {j, w};
                    sums[j] += w;
                }
        }
        for (auto &pair : bin)
            for (auto &e : pair)
                e.w /= sums[e.b];
    }
    Bands bands(const float *x, int impulse = 0, bool flow = false) const {
        auto p = spec.power(x, impulse);
        Bands b{};
        for (int k = 0; k < 855; k++) {
            // The smooth, closed flow pulse rolls off cubically in amplitude.
            float v = flow ? p[k] / (sq(1 + sq(k * (rate / 2048.f / 180))) *
                                     (1 + sq(k * (rate / 2048.f / 400))))
                           : p[k];
            for (auto e : bin[k])
                b[e.b] += v * e.w;
        }
        float mean = 0;
        for (float &v : b) {
            v = db(v);
            mean += v / 32;
        }
        for (float &v : b)
            v -= mean;
        return b;
    }
};
inline const Filterbank bank{};
} // namespace capt
