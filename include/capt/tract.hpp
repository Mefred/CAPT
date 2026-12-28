#pragma once
#include "spectrum.hpp"
#include "turbulence.hpp"
namespace capt {
constexpr int maxOral = 32, nasal = 16, lateral = 7, ports = maxOral + nasal + lateral;
struct Anatomy {
    int n = 24;
    float back = 0, front = 0, nasalScale = 1, damping = .993f, reflection = -.83f;
};
struct Shape {
    Vec<ports> area{};
    float constriction = 0;
};
inline float kernel(float x, float center, float width) {
    return expf(-.5f * sq((x - center) / width));
}
inline Shape geometry(const Q &q, unsigned flags, const Anatomy &t) {
    // Hand-set neutral cross sections in cm^2, glottis to lips.
    constexpr float a[] = {.5,  .7,  1.1, 1.5, 1.8, 1.9, 2.1, 2.3, 2.5, 2.7, 2.9,  3.2,
                           3.5, 3.7, 3.8, 3.6, 3.2, 2.9, 2.5, 2.1, 1.9, 1.8, 1.65, 1.5};
    Shape s;
    float l = .5f + .5f * q[13], l2 = .5f + .5f * q[11];
    s.constriction = clip(l * t.n, 1, t.n - 1);
    for (int i = 0; i < t.n; i++) {
        float x = (i + .5f) / t.n, u = clip(x * 24 - .5f, 0, 23);
        int j = int(u);
        float base = std::lerp(a[j], a[std::min(j + 1, 23)], u - j);
        float broad = t.back * (1 - x) + t.front * x + q[5] * x -
                      1.6f * q[1] * kernel(x, .62f + .16f * q[0], .15f) +
                      q[0] * (kernel(x, .36f, .15f) - kernel(x, .74f, .15f)) -
                      .65f * q[3] * kernel(x, .83f + .06f * q[2], .055f) -
                      .6f * q[4] * kernel(x, .58f, .09f) - q[10] * kernel(x, .25f, .1f) +
                      (1.6f * q[6] - .8f * q[7]) * kernel(x, .98f, .08f);
        float local = 4.4f * std::max(0.f, q[14] - .25f * q[15]) * kernel(x, l, .052f) +
                      2.5f * std::max(0.f, q[12]) * kernel(x, l2, .065f);
        s.area[i] = clip(base * expf(broad - local), .025f, 12);
    }
    for (int i = 0; i < nasal; i++)
        s.area[maxOral + i] = i ? 1 + 2 * sinf(pi * i / nasal)
                                : ((flags & Nose) ? t.nasalScale * clip(q[8] * 1.8f, .05f, 2) : 0);
    for (int i = 0; i < lateral; i++)
        s.area[maxOral + nasal + i] = i ? .52f : ((flags & Side) ? clip(q[9], .05f, 1) : 0);
    return s;
}
// Power-normalized pressure waves. A disconnected duct reflects with positive sign.
struct Junction {
    float r = 0, t = 1;
    void set(float a, float b) {
        r = (a - b) / (a + b);
        t = 2 * sqrtf(a * b) / (a + b);
    }
};
struct Guide {
    Anatomy tract;
    Vec<ports> right{}, left{};
    std::array<Junction, ports> j{};
    struct Split {
        float a, b, c;
    };
    std::array<Split, 2> split{};
    float last = 0, lip = 0;
    explicit Guide(Anatomy t = {}) : tract(t) {}
    void configure(const Shape &s) {
        auto &a = s.area;
        for (int i = 1; i < ports; i++)
            if ((i < tract.n || i > maxOral) && i != maxOral + nasal) {
                if (a[i - 1] > 0 && a[i] > 0)
                    j[i].set(a[i - 1], a[i]);
                else
                    // Preserve the limit as a branch inlet closes. Passing the
                    // trapped inlet wave into the duct creates a broadband click.
                    j[i] = {-1.f, 0.f};
            }
        for (int k = 0; k < 2; k++) {
            int i = k ? tract.n * 2 / 3 : tract.n / 2, p = maxOral + k * nasal;
            float z = 1 / (a[i - 1] + a[i] + a[p]);
            split[k] = {sqrtf(a[i - 1] * z), sqrtf(a[i] * z), sqrtf(a[p] * z)};
        }
    }
    float tick(float source, int seal = 0, float injection = 0, float location = 1) {
        Vec<ports> r{}, l{};
        int n = tract.n;
        float g = tract.damping;
        auto chain = [&](int start, int end) {
            for (int i = start + 1; i < end; i++) {
                float a = right[i - 1], b = left[i];
                l[i - 1] = g * (j[i].r * a + j[i].t * b);
                r[i] = g * (j[i].t * a - j[i].r * b);
            }
            l[end - 1] = g * tract.reflection * right[end - 1];
        };
        chain(0, n);
        chain(maxOral, maxOral + nasal);
        chain(maxOral + nasal, ports);
        r[0] = g * .96f * left[0] + source;
        for (int k = 0; k < 2; k++) {
            int i = k ? n * 2 / 3 : n / 2, p = maxOral + k * nasal;
            auto v = split[k];
            if (v.c == 0) {
                // The zero-area inlet no longer stores a propagating mode.
                // A trapped one-cell oscillation otherwise escapes as a
                // Nyquist burst when the aperture next opens. The duct
                // beyond it still reflects positively at its closed end.
                r[p] = l[p] = 0;
                continue;
            }
            if (i == seal) {
                float norm = 1 / sqrtf(sq(v.a) + sq(v.c));
                v.a *= norm;
                v.c *= norm;
                v.b = 0;
            }
            float d = 2 * (v.a * right[i - 1] + v.b * left[i] + v.c * left[p]);
            l[i - 1] = g * (v.a * d - right[i - 1]);
            r[i] = g * (v.b * d - left[i]);
            r[p] = g * (v.c * d - left[p]);
        }
        if (seal) {
            if (!((seal == n / 2 && split[0].c) || (seal == n * 2 / 3 && split[1].c)))
                l[seal - 1] = g * right[seal - 1];
            r[seal] = g * left[seal];
        } else if (injection) {
            int i = int(location);
            float w = location - i;
            r[i] += injection * sqrtf(1 - w);
            if (i + 1 < n)
                r[i + 1] += injection * sqrtf(w);
        }
        // A hard oral seal isolates the lip outlet. Decay its previous
        // flow before radiation while branch outlets remain independent.
        lip = seal ? .975f * lip : right[n - 1];
        float out = lip + .63f * right[maxOral + nasal - 1] + .5f * right[ports - 1];
        right = r;
        left = l;
        float y = out - last;
        last = out;
        return y;
    }
    float energy() const {
        float v = 0;
        for (int i = 0; i < ports; i++)
            v += sq(right[i]) + sq(left[i]);
        return v;
    }
};
inline void impulse(float *x, int count, const Q &q, unsigned flags, Anatomy t) {
    Shape s = geometry(q, flags, t);
    Guide w(t);
    w.configure(s);
    bool noise = flags & (Fric | Release);
    for (int i = 0; i < count; i++)
        x[i] = w.tick(!noise && !i, (flags & Seal) ? int(roundf(s.constriction)) : 0, noise && !i,
                      s.constriction);
}
inline Bands predict(const Q &q, unsigned flags, int n, int count = 768) {
    Vec<1024> x;
    impulse(x.data(), count, q, flags, Anatomy{n});
    if (flags & Fric)
        Jet(.5f + .5f * q[13]).filter(x.data(), count);
    else if (flags & Release) {
        float pole = .6f;
        for (int i = count - 1; i > 0; --i)
            x[i] = (x[i] - pole * x[i - 1]) / sqrtf(1 + pole * pole);
        x[0] /= sqrtf(1 + pole * pole);
    }
    return bank.bands(x.data(), count, !(flags & (Fric | Release)));
}
} // namespace capt
