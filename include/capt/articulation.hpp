#pragma once
#include "atlas.hpp"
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
        // Lean the aperture toward the newest samples to compensate
        // decimator delay and target posture smoothing.
        for (int i = 0; i < 240; i++) {
            float t = i < 180 ? i / 180.f : (239 - i) / 59.f;
            window[i] = .5f - .5f * cosf(pi * t);
        }
    }
    // Estimate longitudinal movements from impedance discontinuities.
    // The lattice fit and all of its coefficients stay in the analyzer.
    Vec<modes> fit(const float *x) const {
        Vec<240> signal;
        for (int i = 0; i < 240; i++)
            signal[i] = (x[i] - .87f * x[i - 1]) * window[i];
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
    float peak = -14, fundamental = 0, center = 0, pitch = 0;
    int missing = 0, learned = 0, support = 0, softHops = 0;
    Vec<OralBasis::modes> bias{};
    bool voiced = false;
    Vec<480> history{};
    int cursor = 0;
    float scale = 3.3f;
    // An isolated octave peak must not set the register for an entire
    // phrase. Use a rolling median and a bounded robust spread in semitones.
    void registerSample(float value) {
        history[cursor] = value;
        cursor = (cursor + 1) % int(history.size());
        learned = std::min(learned + 1, int(history.size()));
        if (learned > 12 && cursor % 8)
            return;
        auto tmp = history;
        auto middle = tmp.begin() + learned / 2;
        std::nth_element(tmp.begin(), middle, tmp.begin() + learned);
        float next = *middle;
        float offset = 0;
        for (int i = 0; i < learned; ++i) {
            offset += clip(tmp[i] - next, -5, 5);
            tmp[i] = std::abs(tmp[i] - next);
        }
        next += offset / learned;
        std::nth_element(tmp.begin(), middle, tmp.begin() + learned);
        float spread = clip(1.4826f * *middle, 2.8f, 3.9f);
        spread = std::lerp(3.3f, spread, std::min(1.f, learned / 140.f));
        center = learned <= 12 ? next : center + .22f * (next - center);
        scale += .2f * (spread - scale);
    }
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
            if (p.r > .71f && level > -23 && reliable && learn)
                registerSample(value);
            float delta = learned && std::abs(value - center) < 9
                              ? clip((value - center) / scale, -1.55f, 1.9f)
                              : pitch * .96f;
            if (p.r > .46f)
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
    // A concentrated front-cavity noise peak can sit below the old
    // 3 kHz cutoff. Require persistent aperiodic evidence before taking
    // over from the beam, and preserve the exact release decision.
    int narrow = 0;
    unsigned frication = 0;
    void refineFricative(Control &c, const Observation &o, float level) {
        bool eligible = !(c.flags & Release) && !o.tonal && level > -26 && o.zcr > .065f &&
                        o.center > 2100 && o.spread < .54f * o.center;
        narrow = eligible ? std::min(3, narrow + 1) : 0;
        if (!narrow)
            frication = 0;
        if (narrow < 3)
            return;
        // Postalveolar, alveolar or diffuse anterior turbulence.
        if (!frication)
            frication = o.center < 3900 ? 7 : o.spread < 1750 ? 6 : 5;
        c.flags = Tube | Narrow | Fric;
        c.place = frication;
        c.tag = Unvoiced;
        c.regime = 0;
        c.pitch = 0;
        c.q[9] = -1;
        c.q[10] = std::max(c.q[10], frication == 7 ? .35f : .7f);
        c.q[13] = placeLocation(frication);
        voiced = false;
    }
    // An isolated correlation peak in the noise before a word must not
    // turn that word up to full scale. Let sustained soft voicing lower
    // the initial reference gradually until pitch tracking can take over.
    float relativeLevel(float level, const Observation &o) {
        bool soft = !learned && !o.clipped && o.pitch.r > .72f && level > -64 && level < -37;
        softHops = soft ? std::min(softHops + 1, 9) : 0;
        if (softHops > 8)
            peak = std::min(peak, std::max(peak - .5f, level + 12));
        if (!o.clipped)
            peak = std::max({level, peak - .003f, -48.f});
        return clip(level - peak, -48, 0);
    }
    void refine(Control &c, const Observer &input, const std::array<Observation, lag + 1> &obs, int t,
                bool singing, bool adapt) {
        if (c.flags & (Unknown | Quiet | Seal)) {
            voiced = false;
            fundamental = pitch = 0;
            missing = narrow = softHops = 0;
            frication = 0;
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
        level = relativeLevel(level, o);
        const auto &noise = obs[std::max(0, t - 2)];
        float hf = noise.hf;
        c.flags |= Tube;
        c.q[9] = c.tag ? 1 : -1;
        c.q[10] = 2 * clip((hf - .04f) / .8f, 0, 1) - 1;
        if (!singing) {
            track(c, end, hf, level, !o.clipped);
            refineFricative(c, noise, level);
        }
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
        c.q[11] = clip(1 + (level + std::min(0.f, level + 26)) / 24);
        c.e[0] = clip(1 + level / 18);
    }
};
} // namespace capt
