#include "capt/articulation.hpp"
#include "capt/atlas.hpp"
#include "capt/observe.hpp"
#include "capt/profile.hpp"
// Offline ABI for guided annotation and independent measurement. No source decoder.
using namespace capt;
extern "C" {
void capt_anchor(int id, float *q, int *meta) {
    auto v = anchor(id);
    std::copy(v.q.begin(), v.q.end(), q);
    meta[0] = v.place;
    meta[1] = v.flags;
}
void capt_ir(float *q, int flags, float *params, float *y) {
    Q v;
    std::copy_n(q, 16, v.begin());
    Anatomy t{int(params[0]), params[1], params[2], params[3], params[4], params[5]};
    impulse(y, 1536, v, flags, t);
    if (flags & Fric)
        Jet(.5f + .5f * v[13]).filter(y, 1536);
}
// Quasi-stationary target vowel. Evaluate the actual continuous guide
// before radiation shaping, using the annotated segment's own posture.
void capt_vowel_response(const float *pcm, const float *params, float *out) {
    Observer observer;
    for (int i = 0; i < 12; ++i) {
        Block x;
        std::copy_n(pcm + i * H, H, x.begin());
        observer.push(x);
    }
    auto modes = oral.fit(observer.low.data() + observer.low.size() - 240);
    Q posture{};
    for (int i = 0; i < OralBasis::modes; ++i)
        posture[i] = clip(modes[i]);
    Anatomy tract{int(params[0]), params[1], params[2], params[3], params[4], params[5]};
    Guide guide(tract);
    guide.configure(oral.shape(posture, Tube | Vowel | Voice, tract));
    for (int i = 0; i < 1536; ++i) {
        guide.tick(i == 0);
        out[i] = guide.last;
    }
}
void capt_measure(float *pcm, int n, float *results) {
    Observer o;
    for (int i = 0; i < n; i += H) {
        Block x{};
        int len = std::min(H, n - i);
        std::copy_n(pcm + i, len, x.begin());
        auto b = o.push(x, len);
        float *row = results + (i / H) * 48;
        row[0] = b.energy;
        row[1] = b.pitch.f;
        row[2] = b.pitch.r;
        row[3] = b.hf;
        row[4] = b.flux;
        row[5] = b.zcr;
        std::copy(b.poles.freq.begin(), b.poles.freq.end(), row + 6);
        std::copy(b.poles.bw.begin(), b.poles.bw.end(), row + 11);
        if (i >= 9 * H && i % (2 * H) == H) {
            auto bands = bank.bands(o.raw.data() + 1200);
            std::copy(bands.begin(), bands.end(), row + 16);
        }
    }
}
}
extern "C" int capt_packet(int *meta, float *values, unsigned char *out) try {
    Control c;
    c.flags = meta[0];
    c.place = meta[1];
    c.regime = meta[2];
    c.tag = meta[3];
    c.counter = meta[4];
    c.offset = meta[5];
    c.phrase = meta[6];
    c.end = meta[7];
    std::copy_n(values, 16, c.q.begin());
    std::copy_n(values + 16, 6, c.e.begin());
    c.pitch = values[22];
    auto p = encode(c);
    std::copy_n(p.bytes.begin(), 32, out);
    return 0;
} catch (...) {
    return -1;
}

// Reopen the serialized target and use the production interpolation
// path for offline predictions. Each row has 16 coordinates, effort, Hz.
extern "C" int capt_profile_query(const char *file, int count, const int *meta, const float *input,
                                  float *out) try {
    std::ifstream stream(file);
    Profile profile;
    profile.load(stream);
    for (int i = 0; i < count; ++i) {
        Control c;
        c.flags = meta[3 * i];
        c.place = meta[3 * i + 1];
        c.regime = meta[3 * i + 2];
        std::copy_n(input + 18 * i, 16, c.q.begin());
        c.e[3] = input[18 * i + 16];
        auto q = profile.query(c, input[18 * i + 17]);
        std::copy(q.begin(), q.end(), out + 16 * i);
    }
    return 0;
} catch (...) {
    return -1;
}
