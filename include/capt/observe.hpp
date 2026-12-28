#pragma once
#include "spectrum.hpp"
namespace capt {
struct Peak {
    float f = 0, r = 0;
};
struct Peaks {
    std::array<Peak, 4> top{};
    float score(int i, float previous) const {
        auto p = top[i];
        if (!p.f)
            return -1;
        return p.r + .018f * log2f(p.f / 100) -
               .035f * (previous ? std::min(2.f, std::abs(log2f(p.f / previous))) : 0);
    }
    Peak best(float previous = 0) const {
        int k = 0;
        for (int i = 1; i < 4; i++)
            if (score(i, previous) > score(k, previous))
                k = i;
        return top[k];
    }
};
inline Peaks correlation(const float *x, int n) {
    Peaks p;
    if (n < 30)
        return p;
    Vec<600> z{};
    float mu = 0;
    for (int i = 0; i < n; i++)
        mu += x[i] / n;
    for (int i = 0; i < n; i++)
        z[i] = x[i] - mu;
    Vec<242> r{};
    // Permit 1.5 periods on onset, with at least 40 overlapping
    // samples. Longer lags below ~67 Hz still need two periods.
    int limit = std::min(240, std::max(n / 2, std::min({180, 2 * n / 3, n - 40})));
    for (int d = 7; d <= limit + 1; d++) {
        float a = 0, b = 0, c = 0;
        for (int j = d; j < n; j++) {
            a += sq(z[j]);
            b += sq(z[j - d]);
            c += z[j] * z[j - d];
        }
        if (std::min(a, b) > (n - d) * 1e-10f)
            r[d] = c / sqrtf(a * b);
    }
    for (int d = 8; d <= limit; d++)
        if (r[d] > r[d - 1] && r[d] >= r[d + 1] && r[d] > .08f) {
            float dx = clip(.5f * (r[d + 1] - r[d - 1]) / (2 * r[d] - r[d - 1] - r[d + 1]), -.5f, .5f);
            Peak c{clip(12000 / (d + dx), 50, 1500), clip(r[d] + .25f * dx * (r[d + 1] - r[d - 1]))};
            for (auto &v : p.top)
                if (c.r > v.r + .00001f)
                    std::swap(v, c);
        }
    return p;
}
// A single stationary sinusoid satisfies x[n-d]+x[n+d]=2cos(wd)x[n].
// Fit it only when residuals at two coprime spacings agree. A second
// spacing rejects high-frequency aliases, DC and multi-harmonic speech
// fall back to the ordinary lag estimator.
inline Peak pureTone(const float *x) {
    constexpr int d = 12, n = 240;
    double xx = 0, xy = 0;
    for (int i = d; i < n - d; ++i) {
        xx += double(x[i]) * x[i];
        xy += double(x[i]) * (x[i - d] + x[i + d]);
    }
    if (xx < n * 1e-8)
        return {};
    double c = xy / (2 * xx);
    if (c >= 1 || c <= -1)
        return {};
    double w = std::acos(c) / d;
    float f = float(w * (rate / (2 * std::numbers::pi)));
    if (f < 49.5f || f > 1501.f)
        return {};
    for (int lag : {d, 7}) {
        float factor = 2 * std::cos(lag * w);
        float err = 0;
        for (int i = lag; i < n - lag; ++i)
            err += sq(x[i - lag] + x[i + lag] - factor * x[i]);
        if (err > xx * 2e-6)
            return {};
    }
    return {clip(f, 50, 1500), 1};
}
template <int D> struct Decimator {
    Vec<33> fir{};
    Decimator() {
        float sum = 0;
        for (int i = -16; i <= 16; i++) {
            float f = .88f / D;
            fir[i + 16] = (i ? sinf(pi * i * f) / (pi * i) : f) * (.5f + .5f * cosf(pi * i / 16));
            sum += fir[i + 16];
        }
        for (float &v : fir)
            v /= sum;
    }
    void run(const float *end, float *out) const {
        for (int i = 0; i < H / D; i++) {
            float v = 0;
            for (int k = 0; k < 33; k++)
                v += end[-H + i * D + D - 1 - k] * fir[k];
            out[i] = v;
        }
    }
};
struct Resonances {
    Vec<5> freq{}, bw{};
};
inline Resonances lpc(const float *x) {
    Vec<400> z;
    for (int i = 0; i < 400; i++)
        z[i] = (x[i] - .97f * x[i - 1]) * (.5f - .5f * cosf(2 * pi * i / 399));
    Vec<19> r{}, a{};
    a[0] = 1;
    for (int d = 0; d <= 18; d++)
        for (int i = d; i < 400; i++)
            r[d] += z[i] * z[i - d];
    float err = r[0] * 1.0001f;
    for (int d = 1; d <= 18; d++) {
        if (err < 1e-10f)
            return {};
        float k = r[d];
        for (int j = 1; j < d; j++)
            k += a[j] * r[d - j];
        k /= -err;
        if (std::abs(k) >= 1)
            return {};
        auto prev = a;
        for (int j = 1; j <= d; j++)
            a[j] += k * prev[d - j];
        err *= 1 - sq(k);
    }
    // Simultaneous polynomial roots, bounded iterations. Failed fits are optional evidence.
    using C = std::complex<double>;
    std::array<C, 18> root;
    for (int i = 0; i < 18; i++)
        root[i] = std::polar(.96, 2 * std::numbers::pi * (i + .37) / 18);
    for (int it = 0; it < 32; it++) {
        double worst = 0;
        for (int i = 0; i < 18; i++) {
            C z = root[i], p = 1, d = 1;
            for (int j = 1; j <= 18; j++)
                p = p * z + double(a[j]);
            for (int j = 0; j < 18; j++)
                if (i != j)
                    d *= z - root[j];
            if (!(std::norm(d) > 1e-24))
                return {};
            C delta = p / d;
            root[i] -= delta;
            worst = std::max(worst, std::norm(delta));
        }
        if (worst < 1e-13) {
            Resonances res;
            for (auto v : root) {
                float f = std::arg(v) * 8000 / pi, b = -16000 * log(std::abs(v)) / pi;
                if (f > 130 && f < 6000 && b > 10 && b < 700)
                    for (int k = 0; k < 5; k++)
                        if (!res.freq[k] || f < res.freq[k]) {
                            std::swap(f, res.freq[k]);
                            std::swap(b, res.bw[k]);
                            if (!f)
                                break;
                        }
            }
            return res;
        }
    }
    return {};
}
struct Support {
    uint64_t begin = 0, represented = 0, required = 0;
    bool fresh = false;
};
// After sample-rate conversion, a spectrally empty upper band describes
// the recording channel. Never charge a candidate for that missing region.
inline int supportedBands(const Bands &b) {
    float peak = *std::max_element(b.begin(), b.end());
    float upper = -1e9f;
    int count = 32;
    for (int i = 31; i >= 19; --i) {
        upper = std::max(upper, b[i]);
        if (upper > peak - 36)
            break;
        if (upper < std::max(b[i - 2], b[i - 1]) - 15)
            count = i;
    }
    return count;
}
struct Observation {
    Support fast, hfTime, spectral, pitchTime, harmTime;
    float center = 0, spread = 0;
    float energy = -120, delta = 0, hf = 0, zcr = 0, flux = 0, harm = 0, fric = 0, air = 0, release = 0,
          weight = 0;
    bool tonal = false, clipped = false, active = false, invalid = false, change = false, warm = false,
         degraded = false;
    int onset = 0, valid = H, bandsUsed = 32;
    Bands bands{};
    ShortEnvelope envelope;
    Resonances poles{};
    Peak pitch{};
    Peaks candidates{};
};
inline const Spectrum<256> fastFFT(240);
inline const Spectrum<512> hfFFT(480);
inline const Decimator<4> dec12{};
inline const Decimator<3> dec16{};
struct Observer {
    Vec<2400> raw{};
    Vec<600> low{};
    Vec<401> mid{};
    Vec<129> magnitude{};
    float energy = -120, floor = -78, harm = 0;
    int effectiveBands = 32;
    Peak prior{};
    int clean = 4, stable = 0, disagreement = 0;
    uint64_t samples = 0, hops = 0;
    bool wasActive = false;
    template <size_t N> static void slide(std::array<float, N> &x, int n) {
        std::memmove(x.data(), x.data() + n, (N - n) * sizeof(float));
    }
    Observation push(const Block &in, int valid = H, bool degraded = false) {
        Observation o;
        o.valid = valid;
        o.degraded = degraded;
        slide(raw, H);
        slide(low, 30);
        slide(mid, 40);
        int saturated = 0;
        float peak = 0, instant = 0;
        float *end = raw.data() + raw.size();
        for (int i = 0; i < H; i++) {
            float v = i < valid ? in[i] : 0;
            if (!std::isfinite(v)) {
                o.invalid = true;
                v = 0;
            }
            if (std::abs(v) >= .999f)
                saturated++;
            v = clip(v);
            end[i - H] = v;
            instant += v * v;
            peak = std::max(peak, std::abs(v));
        }
        for (int i = 0; i < valid; i++)
            if (std::abs(end[i - H]) >= peak * .3f) {
                o.onset = i;
                break;
            }
        clean = saturated * 20 >= valid ? 0 : std::min(4, clean + 1);
        o.clipped = clean < 4;
        samples += valid;
        ++hops;
        auto window = [&](int n, bool fresh = true) {
            return Support{samples > unsigned(n) ? samples - n : 0, samples - valid, samples - 1, fresh};
        };
        o.fast = window(240);
        o.hfTime = window(480);
        o.warm = samples < 2400;
        float power = 0;
        for (int i = -240; i < 0; i++)
            power += sq(end[i]);
        o.energy = db(power / 240);
        o.delta = o.energy - energy;
        auto mag = fastFFT.power(end - 240);
        float total = 1e-12f;
        for (float x : mag)
            total += x;
        for (size_t i = 0; i < mag.size(); i++) {
            float m = sqrtf(mag[i] / total);
            o.flux += sq(std::max(0.f, m - magnitude[i]));
            magnitude[i] = m;
        }
        auto spec = hfFFT.power(end - 480);
        total = 1e-12f;
        for (int i = 0; i <= 256; i++) {
            total += spec[i];
            if (i >= 32)
                o.hf += spec[i];
        }
        o.hf /= total;
        float sum = 1e-18f;
        for (int k = 1; k <= 213; k++) {
            sum += spec[k];
            o.envelope.add(k * (rate / 512.f), spec[k]);
            o.center += k * spec[k];
            o.spread += k * k * spec[k];
        }
        o.envelope.finish();
        o.center /= sum;
        o.spread = sqrtf(std::max(0.f, o.spread / sum - sq(o.center))) * (rate / 512.f);
        o.center *= rate / 512.f;
        for (int i = -479; i < 0; i++)
            o.zcr += end[i - 1] * end[i] < 0 ? 1 / 479.f : 0;
        if (o.energy < floor + 6 && !o.clipped)
            floor = clip(floor + .025f * (o.energy - floor), -90, -46);
        o.active = db(instant / valid) > std::max(-69.f, floor + 6) && !o.invalid;
        o.change = o.active != wasActive || (std::abs(o.delta) > 18 && o.flux > .38f) || o.flux > .85f;
        dec12.run(end, low.data() + 570);
        dec16.run(end, mid.data() + 361);
        if (prior.r > .7f && stable >= 6 && o.active) {
            int d = int(std::round(12000 / prior.f));
            float err = 0, p = 1e-10f;
            for (int j = 570; j < 600; j++) {
                err += sq(low[j] - low[j - d]);
                p += sq(low[j]) + sq(low[j - d]);
            }
            disagreement = err / p > .72f ? disagreement + 1 : 0;
            if (disagreement >= 2)
                o.change = true;
        }
        if (o.change) {
            // Two mismatched hops confirm a period change. Keep both
            // observations, excluding samples before the first mismatch.
            stable = disagreement >= 2 && o.active && wasActive ? 1 : 0;
            disagreement = 0;
            prior = {};
            harm = 0;
        }
        stable = std::min(stable + 1, 20);
        bool slow = hops % 2 == 0;
        int span = std::min(int(std::min<uint64_t>(samples, 2400) / 4), stable * 30);
        bool update = o.active && (slow || stable <= 10);
        o.pitchTime = window(span * 4 + 32, update);
        Peak tone =
            o.active && valid == H && samples >= 240 && !o.clipped ? pureTone(end - 240) : Peak{};
        if (tone.f) {
            o.tonal = true;
            o.candidates.top[0] = tone;
            o.pitchTime = window(240);
            prior = tone;
        } else if (update) {
            o.candidates = correlation(low.data() + 600 - span, span);
            auto next = o.candidates.best(prior.f);
            // High-lag ambiguity in less than two speech periods often promotes a formant.
            if (next.f > 400 && next.r < .86f)
                next.r *= .45f;
            prior = next;
        }
        if (!o.active)
            prior = {};
        o.pitch = prior;
        o.harmTime = window(1440 + 32, slow && stable >= 12 && o.active);
        if (o.harmTime.fresh)
            harm = correlation(low.data() + 240, 360).best().r;
        o.harm = harm;
        o.spectral = window(1200, slow && samples >= 1200 && o.active && stable >= 3);
        if (o.spectral.fresh) {
            o.bands = bank.bands(end - 1200);
            effectiveBands = supportedBands(o.bands);
            o.weight = std::min(1.f, stable / 10.f);
            if (!degraded)
                o.poles = lpc(mid.data() + 1);
        }
        o.bandsUsed = effectiveBands;
        o.fric = clip((o.hf * 1.4f + o.zcr * 1.1f) * (1 - .8f * prior.r), 0, 1);
        if (o.bandsUsed <= 22 && o.pitch.r < .5f)
            o.fric = std::max(o.fric, clip((o.center - 900) / 1650, 0, 1) * (1 - .5f * o.pitch.r));
        o.air = clip((1 - prior.r) * (1 - o.fric), 0, 1);
        o.release = clip(o.flux * .65f + o.delta / 20, 0, 1);
        energy = o.energy;
        wasActive = o.active;
        return o;
    }
};
} // namespace capt
