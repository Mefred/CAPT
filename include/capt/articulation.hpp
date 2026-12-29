#pragma once
#include "observe.hpp"
#include "tract.hpp"

namespace capt {
// Equal-length sections at the inversion rate. Discard absolute area,
// the two highest spatial frequencies and the radiation boundary.
struct OralBasis {
    static constexpr int cells = 12, modes = 9;
    Vec<cells> neutral{.8f, -1.1f, 0, -1, -.25f, -.6f, -.1f, 0, 0, .3f, .9f, 1.1f};
    Vec<modes> limits{1.9f, 1.6f, 1.4f, 1.2f, 1, .9f, .85f, .8f, .75f};
    std::array<Vec<cells>, modes> basis{};
    Vec<240> window{};
    OralBasis() {
        for (int m = 0; m < modes; m++)
            for (int j = 0; j < cells; j++)
                basis[m][j] = cosf(pi * (j + .5f) * (m + 1) / cells);
        for (int i = 0; i < 240; i++)
            window[i] = .5f - .5f * cosf(2 * pi * i / 239);
    }
    // Estimate longitudinal movements from impedance discontinuities.
    // The lattice fit and all of its coefficients stay in the analyzer.
    Vec<modes> fit(const float *x) const {
        Vec<240> signal;
        for (int i = 0; i < 240; i++)
            signal[i] = (x[i] - .96f * x[i - 1]) * window[i];
        std::array<double, cells> r{}, a{};
        for (int d = 0; d < cells; d++)
            for (int i = d; i < 240; i++)
                r[d] += double(signal[i]) * signal[i - d];
        double power = 1.0002 * r[0] + 1e-10;
        a[0] = 1;
        Vec<cells> area{};
        for (int d = 1; d < cells; d++) {
            double v = r[d];
            for (int j = 1; j < d; j++)
                v += a[j] * r[d - j];
            double k = std::clamp(-v / power, -.98, .98);
            auto prev = a;
            for (int j = 1; j <= d; j++)
                a[j] += k * prev[d - j];
            power *= 1 - k * k;
            area[d] = area[d - 1] + 2 * atanhf(float(k));
        }
        Vec<modes> gesture{};
        for (int m = 0; m < modes; m++) {
            for (int j = 0; j < cells; j++)
                gesture[m] += basis[m][j] * (area[j] - neutral[j]);
            gesture[m] *= 2.f / (cells * limits[m]);
        }
        return gesture;
    }
    Shape shape(const Q &q, unsigned flags, const Anatomy &t) const {
        Vec<cells> area = neutral;
        for (int m = 0; m < modes; m++)
            for (int j = 0; j < cells; j++)
                area[j] += basis[m][j] * limits[m] * q[m];
        Q branch{};
        branch[8] = .12f;
        branch[9] = .15f;
        branch[13] = q[13];
        Shape s = geometry(branch, flags, t);
        for (int i = 0; i < t.n; i++) {
            float x = (i + .5f) / t.n;
            s.area[i] = clip(expf(area[int(cells * x)] + std::lerp(t.back, t.front, x)), .035f, 12);
        }
        return s;
    }
};
inline const OralBasis oral;

struct Articulation {
    float peak = -18, fundamental = 0, center = 0, pitch = 0;
    int missing = 0, learned = 0, support = 0;
    Vec<OralBasis::modes> bias{};
    bool voiced = false;
    Peak period(const float *end) const {
        // Compare the same recent window at each lag, discounting pairs
        // with different amplitudes. A clipped prior allows a new pitch
        // to win even after an octave error.
        constexpr int n = 400, length = 190;
        Vec<n> low;
        float a = 0, b = 0, mean = 0;
        for (int i = 0; i < n; i++) {
            a += .4f * (end[i - n] - a);
            b += .4f * (a - b);
            low[i] = b;
            mean += b / n;
        }
        for (auto &v : low)
            v -= mean;
        Vec<194> r{};
        for (int d = 27; d <= 193; d++) {
            float cross = 0, power = 1e-9f;
            for (int i = n - length; i < n; i++) {
                cross += low[i] * low[i - d];
                power += sq(low[i]) + sq(low[i - d]);
            }
            r[d] = 2 * cross / power;
        }
        Peak best{};
        float score = 0;
        for (int d = 28; d <= 192; d++) {
            if (r[d] <= r[d - 1] || r[d] < r[d + 1] || r[d] < .2f)
                continue;
            float dx = .5f * (r[d + 1] - r[d - 1]) / (2 * r[d] - r[d - 1] - r[d + 1]);
            float f = 12000 / (d + dx);
            // A nearly exact repetition is also a match at multiples
            // of this lag. Prefer its first peak over an octave prior.
            if (r[d] > .985f)
                return {f, r[d]};
            float semis = st(f);
            float rank = r[d] + .004f * semis - .012f * std::abs(semis - (learned ? center : 6));
            if (fundamental)
                rank -= .012f * std::min(8.f, std::abs(semis - st(fundamental)));
            if (rank > score) {
                score = rank;
                best = {f, r[d]};
            }
        }
        return best;
    }
    void track(Control &c, const float *end, float hf, float level, bool learn) {
        auto p = period(end);
        bool reliable = p.r > .61f && hf < .38f && level > -27;
        bool keep = voiced && p.r > .32f && hf < .52f && level > -31;
        if (reliable || keep) {
            missing = 0;
            fundamental = p.f;
            float value = st(fundamental);
            if (p.r > .76f && reliable && learn) {
                if (!learned)
                    center = value;
                learned = std::min(480, learned + 1);
                center += clip(value - center, -6, 6) / learned;
            }
            float delta = learned && std::abs(value - center) < 9
                              ? clip((value - center) / 3.3f, -1.9f, 1.9f)
                              : pitch * .96f;
            pitch += .18f * clip(delta - pitch, -.64f, .64f);
            voiced = true;
        } else {
            missing = std::min(25, missing + 1);
            if (missing >= 4 || hf > .55f || level < -34)
                voiced = false;
            if (missing >= 24) {
                fundamental = 0;
                pitch *= .94f;
            }
        }
        c.flags &= ~Voice;
        if (voiced)
            c.flags |= Voice;
        else if (!(c.flags & Fric))
            c.flags |= Air;
        // Keep breathy, pressed and high-register choices when supported.
        // Weak irregular detections use continuous aspiration instead of
        // changing the pitch interpretation mid-vowel.
        if (!voiced)
            c.regime = (c.flags & Fric) ? 0 : 5;
        else if (c.regime != 2 && c.regime != 3 && c.regime != 6)
            c.regime = 1;
        c.tag = voiced ? Speech : Unvoiced;
        c.pitch = voiced ? pitch : 0;
        c.q[9] = voiced ? clip((p.r - .25f) * 3 - 1) : -1;
    }
    void refine(Control &c, const Observer &input, const std::array<Observation, lag + 1> &obs, int t,
                bool singing, bool adapt) {
        if (c.flags & (Unknown | Quiet | Seal)) {
            voiced = false;
            fundamental = pitch = 0;
            missing = 0;
            return;
        }
        auto &o = obs[t];
        auto end = input.low.data() + input.low.size();
        // 12.5 ms level support avoids copying the source's cycle-rate
        // modulation onto a target with different glottal timing.
        auto middle = input.raw.data() + input.raw.size() - t * H - H / 2;
        float power = 0;
        int right = std::min(300, t * H + H / 2);
        for (int i = -300; i < right; i++)
            power += sq(middle[i]);
        float level = db(power / (300 + right));
        // A quiet, periodic input can establish its own reference. Avoid
        // setting the reference from unvoiced leading noise.
        if (!learned && o.pitch.r > .8f && !o.clipped && level < -38)
            peak = std::min(peak, level + 14);
        if (!o.clipped)
            peak = std::max({level, peak - .0075f, -48.f});
        level = clip(level - peak, -48, 0);
        float hf = obs[std::max(0, t - 2)].hf;
        c.flags |= Tube;
        c.q[9] = c.tag ? 1 : -1;
        if (!singing)
            track(c, end, hf, level, !o.clipped);
        auto gesture = oral.fit(end - 240);
        // Estimate the session's persistent posture from prominent voiced
        // frames with a neutral prior. Preserve movement about that mean.
        bool update = adapt && (c.flags & Voice) && level > -20 && !o.clipped;
        if (update)
            support = std::min(1200, support + 1);
        for (int m = 0; m < OralBasis::modes; m++) {
            if (update)
                bias[m] += clip(gesture[m] - bias[m]) / (support + 160);
            c.q[m] = clip(gesture[m] - bias[m]);
        }
        c.q[10] = 2 * clip((hf - .04f) / .8f, 0, 1) - 1;
        c.q[11] = clip(1 + (level + std::min(0.f, level + 26)) / 24);
        c.e[0] = clip(1 + level / 18);
    }
};
} // namespace capt
