#pragma once
#include "tract.hpp"
namespace capt {
using Cycle = Vec<256>;
constexpr int harmonics[] = {127, 96, 72, 54, 40, 30, 22, 16, 14};
inline void normalize(Cycle &x) {
    float avg = 0, p = 0;
    for (float v : x)
        avg += v / 256;
    for (float &v : x) {
        v -= avg;
        p += v * v / 256;
    }
    check(p > 1e-10f && std::isfinite(p), "invalid excitation power");
    for (float &v : x)
        v /= sqrtf(p);
}
inline float similarity(const Cycle &a, const Cycle &b) {
    float c = 0;
    for (int i = 0; i < 256; i++)
        c += a[i] * b[i];
    return clip(c);
}
struct Pulse {
    float freq = 150, effort = 0, quality = 0, aspiration = 0;
    std::array<Cycle, 9> table{};
    void build(Cycle x) {
        normalize(x);
        static const auto basis = []() {
            std::array<std::array<Complex, 256>, 128> w;
            for (int k = 1; k < 128; k++)
                for (int i = 0; i < 256; i++)
                    w[k][i] = std::polar(1.f, 2 * pi * ((i * k) % 256) / 256);
            return w;
        }();
        Cycle y{};
        for (int k = 1; k < 128; k++) {
            Complex c{};
            for (int i = 0; i < 256; i++)
                c += x[i] * std::conj(basis[k][i]) / 128.f;
            for (int i = 0; i < 256; i++)
                y[i] += std::real(c * basis[k][i]);
            for (int j = 0; j < 9; j++)
                if (k == harmonics[j]) {
                    table[j] = y;
                    normalize(table[j]);
                }
        }
    }
    float sample(float phase, int band) const {
        float a = phase * 256;
        int i = int(a);
        return std::lerp(table[band][i & 255], table[band][(i + 1) & 255], a - i);
    }
};
// Asymmetric raised-cosine glottal volume flow; closure at phase 0.
inline Pulse analytical(float oq) {
    Cycle x{};
    for (int i = 0; i < 256; i++) {
        float u = (i / 256.f - 1 + oq) / oq;
        if (u > 0)
            x[i] = .5f - .5f * cosf(pi * (u < .72f ? u / .72f : (1 - u) / .28f));
    }
    Pulse p;
    p.build(x);
    return p;
}
struct Entry {
    Q q{}, residual{};
    float freq = 150, effort = 0;
};
struct Burst {
    int size = 0;
    Vec<1920> samples{};
};
inline unsigned mechanism(unsigned flags) {
    return flags & (Fric | Nose | Side | Rhotic | Seal | Release | Vowel | Contact | Air);
}
struct Profile {
    Anatomy tract{};
    float ref = 6, spread = 3, low = 60, high = 1100, gain = .32f, oq = .62f, jitter = .002f,
          shimmer = .012f, tau = .012f, speed = 95, effort = .7f, breath = .005f;
    struct Timbre {
        float body = 0, tilt = 0, air = 0;
        Vec<4> center{8600, 7300, 7000, 3900}, width{3000, 2900, 1850, 1550};
    } timbre;
    // A single phase-aligned average across distinct target vowels.
    struct Phonation {
        float confidence = 0, span = 0, fundamental = 0;
        Pulse pulse;
    } phonation;
    struct Bucket {
        unsigned place, regime, flags;
        std::vector<Entry> entries;
    };
    std::vector<Bucket> groups;
    std::array<std::vector<Pulse>, 8> pulses;
    std::array<Burst, 17> bursts{};
    void load(std::istream &i) {
        std::string magic;
        i >> magic;
        check(magic == "CAPTVOICE3" || magic == "CAPTVOICE4" || magic == "CAPTVOICE5",
              "unsupported target");
        auto number = [&](float a, float b) {
            float x;
            check((i >> x) && std::isfinite(x) && x >= a && x <= b, "invalid target parameter");
            return x;
        };
        auto integer = [&](int a, int b) {
            int x;
            check((i >> x) && x >= a && x <= b, "invalid profile index");
            return x;
        };
        tract.n = integer(19, 30);
        tract.back = number(-.65, .65);
        tract.front = number(-.65, .65);
        tract.nasalScale = number(.3, 2);
        tract.damping = number(.98, .998);
        tract.reflection = number(-.98, -.3);
        ref = number(-12, 47);
        spread = number(1, 12);
        low = number(50, 1500);
        high = number(low, 1500);
        gain = number(.01, 2);
        oq = number(.3, .9);
        jitter = number(0, .05);
        shimmer = number(0, .2);
        tau = number(.002, .08);
        speed = number(8, 400);
        effort = number(.05, 2);
        breath = number(0, .3);
        timbre = {};
        if (magic != "CAPTVOICE3") {
            timbre.body = number(-2, 3);
            timbre.tilt = number(-5, 2);
            timbre.air = number(0, .018f);
            for (int k = 0; k < 4; ++k) {
                timbre.center[k] = number(2800, 11000);
                timbre.width[k] = number(850, 3400);
            }
        }
        phonation = {};
        if (magic == "CAPTVOICE5") {
            int support = integer(0, 65535);
            if (support) {
                check(support >= 4, "insufficient target vowel support");
                phonation.confidence = std::min(1.f, support / 10.f);
                phonation.span = number(1, 7);
                phonation.fundamental = number(0, .8f);
                Cycle x{};
                for (float &v : x)
                    v = number(-16, 16);
                phonation.pulse.build(x);
            }
        }
        int ng = integer(0, 256), np = integer(0, 64), nb = integer(0, 17);
        for (int j = 0; j < ng; j++) {
            Bucket b;
            b.place = integer(0, 16);
            b.regime = integer(0, 6);
            b.flags = integer(0, 2047);
            int count = integer(1, 16);
            for (int k = 0; k < count; k++) {
                Entry e;
                e.freq = number(0, 1500);
                e.effort = number(-1, 1);
                for (float &v : e.q)
                    v = number(-1, 1);
                for (float &v : e.residual)
                    v = number(-.35, .35);
                b.entries.push_back(e);
            }
            groups.push_back(std::move(b));
        }
        for (int j = 0; j < np; j++) {
            int m = integer(1, 6);
            check(m != 5 && pulses[m].size() < 8, "invalid primitive bucket");
            Pulse p;
            p.freq = number(50, 1500);
            p.effort = number(-1, 1);
            p.quality = number(0, 1);
            p.aspiration = number(0, 1);
            Cycle x;
            for (float &v : x)
                v = number(-16, 16);
            p.build(x);
            pulses[m].push_back(p);
        }
        for (int j = 0; j < nb; j++) {
            auto &b = bursts[integer(0, 16)];
            check(!b.size, "duplicate burst");
            b.size = integer(1, 1920);
            for (int k = 0; k < b.size; k++)
                b.samples[k] = number(-1, 1);
        }
        std::string extra;
        check(!(i >> extra), "unexpected profile data");
    }
    Q query(const Control &c, float f) const {
        Q q = c.q;
        for (auto &g : groups)
            if (g.place == c.place && g.regime == c.regime && g.flags == mechanism(c.flags)) {
                Q sum{};
                float mass = 0;
                for (auto &e : g.entries) {
                    float d = sqrtf(distance(q, e.q) + .02f * sq(c.e[3] - e.effort) +
                                    .005f * sq(log2f((f + 1) / (e.freq + 1))));
                    float w = std::max(0.f, 1 - d / .3f);
                    mass += w;
                    for (int j = 0; j < 16; j++)
                        sum[j] += w * e.residual[j];
                }
                if (mass > 1e-6f)
                    for (int j = 0; j < 16; j++)
                        q[j] = clip(q[j] + sum[j] / mass);
                break;
            }
        return q;
    }
};
} // namespace capt
