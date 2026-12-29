#pragma once
#include "articulation.hpp"
#include "atlas.hpp"
#include "observe.hpp"
namespace capt {
struct Config {
    Mode mode = Balanced;
    bool reference = false, singing = false, adapt = true, refine = true, defer = true, diverse = true,
         continuous = true;
    int width = beam, delay = lag;
    bool classic = false;
};
struct Step {
    unsigned id = 0, flags = Quiet, place = 0, regime = 0;
    float f = 0, cost = 0, support = 0, loss = 0;
    bool operator==(const Step &) const = default;
};
struct Path {
    std::array<Step, lag + 1> trace{};
    std::array<unsigned char, 11> age{};
    float total = 0, transition = 0;
    int parent = 0, ordinal = 0;
    auto key() const {
        auto &s = trace[0];
        return std::tuple(total, s.cost, transition, s.id, s.flags, s.regime, parent, ordinal);
    }
    bool operator<(const Path &other) const { return key() < other.key(); }
};
inline float duration(std::array<unsigned char, 11> &age, unsigned flags) {
    constexpr int lo[] = {1, 2, 1, 4, 1, 1, 1, 1, 1, 1, 2};
    constexpr int hi[] = {0, 100, 16, 200, 80, 0, 0, 0, 0, 16, 0};
    float d = 0;
    for (int i = 0; i < 11; i++) {
        int a = age[i];
        if (flags & (1 << i)) {
            auto cost = [&](int n) { return hi[i] ? sq(clip(float(n - hi[i]) / hi[i], 0, 1)) : 0; };
            age[i] = std::min(255, a + 1);
            d += cost(age[i]) - cost(a);
        } else {
            if (a && a < lo[i])
                d += sq(1 - float(a) / lo[i]);
            age[i] = 0;
        }
    }
    return d * .1f;
}
struct Counters {
    int tried = 0, accepted = 0, refined = 0, duplicates = 0, rejected = 0, lost = 0;
    unsigned proposed = 0, screened = 0, retained = 0;
    unsigned proposedEvents = 0, screenedEvents = 0, retainedEvents = 0;
};
// Reserve compatible closures before truncating the ranked candidates.
inline int select(Path *paths, int n, int limit, bool protect, Counters &stats, int pending = 0) {
    std::sort(paths, paths + n);
    int reserved = 0;
    if (protect) {
        unsigned mask = 0;
        for (int i = 0; i < n; i++) {
            // A released place remains undecided until its hop is committed.
            int age = 0;
            while (age <= pending && !(paths[i].trace[age].flags & (Seal | Release)))
                ++age;
            if (age > pending)
                continue;
            unsigned bit = 1u << paths[i].trace[age].place;
            if (mask & bit)
                continue;
            mask |= bit;
            if (reserved >= std::min(limit, 6)) {
                stats.lost++;
                continue;
            }
            std::rotate(paths + reserved, paths + i, paths + i + 1);
            reserved++;
        }
    }
    int keep = std::min(n, limit);
    std::sort(paths, paths + keep);
    return keep;
}
struct Reference {
    float mean = 0, scale = 1;
    unsigned count = 0;
    float value(float x, float floor, bool learn) {
        if (!count && learn)
            mean = x;
        float z = (x - mean) / std::max(scale, floor);
        if (learn) {
            float a = 1 / std::min(400u, ++count);
            scale += a * (std::min(std::abs(x - mean), 3 * std::max(scale, floor)) - scale);
            mean += a * clip(x - mean, -3 * std::max(scale, floor), 3 * std::max(scale, floor));
        }
        return clip(z, -8, 8);
    }
};
struct RobustPitch {
    Vec<256> observations{};
    unsigned count = 0, cursor = 0;
    float center = 0, scale = 3;
    float value(float f, bool learn) {
        if (learn) {
            observations[cursor++ % 256] = f;
            count = std::min(count + 1, 256u);
            if (count < 12 || cursor % 8 == 0) {
                auto x = observations;
                auto mid = x.begin() + count / 2;
                std::nth_element(x.begin(), mid, x.begin() + count);
                center = *mid;
                for (unsigned i = 0; i < count; i++)
                    x[i] = std::abs(x[i] - center);
                std::nth_element(x.begin(), mid, x.begin() + count);
                scale = count < 12 ? 3 : clip(1.4826f * (*mid), 1, 8);
            }
        }
        return count ? clip((f - center) / scale, -4, 4) : 0;
    }
};
struct Nuisance {
    float length = 24, tilt = 0;
    struct Context {
        unsigned id, place;
        Bands b;
        int used;
    };
    std::array<Context, 6> recent{};
    int count = 0;
    static float score(const Bands &measured, const Node &v, float len, float color, const Bands *exact,
                       int used) {
        int i = 0;
        while (i < int(lengths.size()) - 2 && lengths[i + 1] < len)
            ++i;
        float w = clip((len - lengths[i]) / (lengths[i + 1] - lengths[i]), 0, 1);
        // Center each residual over exactly the same observed frequencies.
        float bias = 0;
        Bands diff;
        for (int j = 0; j < used; j++) {
            float pred = exact ? (*exact)[j] : v.cache[i][j] + w * (v.cache[i + 1][j] - v.cache[i][j]);
            diff[j] = measured[j] - pred - bank.oct[j] * color;
            bias += diff[j];
        }
        bias /= used;
        float s = 0;
        for (int j = 0; j < used; j++)
            s += huber((diff[j] - bias) / 9);
        return s / used;
    }
    void update(const Atlas &a, const Step &s, const Observation &o, float u) {
        if (o.clipped || o.change || o.degraded || !o.spectral.fresh || o.weight < .9f || u > .45f ||
            !(s.flags & Voice))
            return;
        recent[count++] = {s.id, s.place, o.bands, o.bandsUsed};
        if (count < 6)
            return;
        count = 0;
        bool diverse = false;
        for (auto &c : recent)
            diverse |= c.place != recent[0].place;
        if (!diverse)
            return;
        auto objective = [&](float l, float t) {
            float d = 0;
            for (auto &c : recent)
                d += score(c.b, a.nodes[c.id], l, t, nullptr, c.used);
            return d / 6;
        };
        float dl = objective(length + .5f, tilt) - objective(length - .5f, tilt);
        float dt = objective(length, tilt + .5f) - objective(length, tilt - .5f);
        length = clip(length - 1.2f * dl, 19.2f, 30);
        tilt = clip(tilt - .6f * dt, -6, 6);
    }
};
enum class State {
    Warmup,
    Active,
    Uncertain,
    Unknown,
    Silence,
    Clipped,
    Degraded,
    Discontinuity,
    Recovery,
    Flush
};
struct Emission {
    Packet packet;
    uint64_t represented, required, output;
    int valid;
    bool degraded, clipped, warm, uncertain;
    State state = State::Active;
    Counters stats{};
};
class Analyzer {
    const Atlas &a;
    Config cfg;
    Observer observer;
    Articulation articulation;
    std::array<Path, beam> paths{};
    std::array<Path, cap> work{};
    std::array<Observation, lag + 1> obs{};
    std::array<Counters, lag + 1> accounting{};
    Vec<8> residuals{}, supports{};
    unsigned residualCursor = 0;
    float bodyLevel = -120;
    int muffled = 0;
    int size = 1, pending = 0, inactive = 101;
    bool uncertain = false, interrupted = false, hasPhrase = false;
    unsigned sequence = 0;
    float phrase = 0, lastPitch = 0;
    RobustPitch pitchStats;
    Reference energyStats{-32, 8};
    std::array<Reference, 6> expression{};
    uint64_t origin = 0;
    void expand(const Observation &o) {
        stats = {};
        bool weakVoice = o.active && o.energy < bodyLevel - 16 && o.pitch.r > .72f && o.hf < .035f;
        muffled = weakVoice ? std::min(3, muffled + 1) : 0;
        bool reduced = muffled == 3;
        bool closed = (!o.active && inactive <= 100 && !o.invalid) || reduced;
        if (o.active)
            bodyLevel = std::max(o.energy, bodyLevel - .65f);
        else
            bodyLevel = std::max(-120.f, bodyLevel - 1.5f);
        bool opening = o.active && !closed && (paths[0].trace[0].flags & Seal) && o.release > .25f;
        bool voiced = o.pitch.r >= .48f;
        unsigned regime = voiced ? (o.pitch.f > 370    ? 6
                                    : o.pitch.r < .58f ? 4
                                    : o.pitch.r < .72f ? 2
                                    : o.energy > -14   ? 3
                                                       : 1)
                                 : 0;
        if (!voiced && o.air > .7f)
            regime = 5;
        float high = 0, all = 1e-10f;
        auto x = observer.raw.data() + observer.raw.size() - H;
        for (int i = 1; i < o.valid; i++) {
            high += sq(x[i] - x[i - 1]);
            all += sq(x[i]);
        }
        float burst = clip(high / all, 0, 2);
        // The reference uses the same accumulation order as production.
        // Compute each unique response once, before ranking any paths.
        std::array<unsigned, cap> ids;
        Vec<cap> scores;
        auto spectralCost = [&](unsigned id, const Node &v) {
            int length = int(roundf(nuisance.length));
            auto loss = [&](const Bands *exact) {
                return .7f * o.weight *
                       Nuisance::score(o.bands, v, nuisance.length, nuisance.tilt, exact, o.bandsUsed);
            };
            if (!cfg.reference || o.degraded)
                return loss(cfg.refine ? &v.cache[length - lengths.front()] : nullptr);
            int k = 0;
            while (k < stats.refined && ids[k] != id)
                ++k;
            if (k == stats.refined) {
                auto exact = predict(v.q, v.flags, length);
                ids[k] = id;
                scores[k] = loss(&exact);
                ++stats.refined;
            }
            return scores[k];
        };
        auto propose = [&](int parent, unsigned id, unsigned mode, float f) {
            if (stats.tried >= cap)
                return;
            int index = stats.tried++;
            auto &before = paths[parent];
            auto &prev = before.trace[0];
            auto &v = a.nodes[id];
            unsigned flags = v.flags, place = v.place;
            if (o.invalid || (!o.active && !closed)) {
                flags = o.invalid ? Unknown : Quiet;
                mode = 0;
                place = 0;
                f = 0;
            } else if (closed) {
                if (!(flags & Seal) || ((prev.flags & Seal) && place != prev.place)) {
                    stats.rejected++;
                    return;
                }
                if (reduced) {
                    flags |= Voice;
                    mode = 1;
                    f = o.pitch.f;
                } else {
                    mode = 0;
                    f = 0;
                }
            } else {
                if (!flags || (flags & Seal) || bool(flags & Release) != opening ||
                    (opening && place != prev.place)) {
                    stats.rejected++;
                    return;
                }
                if (mode && mode != 5)
                    flags |= Voice;
                else
                    f = 0;
                if (mode == 2 || mode == 5)
                    flags |= Air;
                if (opening && burst > .4f)
                    flags |= Fric;
                if (!(flags & (Voice | Fric | Air | Release)))
                    flags |= Air;
            }
            for (int j = 0; j < stats.accepted; j++) {
                auto &w = work[j];
                auto &s = w.trace[0];
                if (w.parent == parent && s.id == id && s.regime == mode && s.f == f) {
                    stats.duplicates++;
                    return;
                }
            }
            Path p = before;
            p.parent = parent;
            p.ordinal = index;
            for (int j = lag; j > 0; j--)
                p.trace[j] = p.trace[j - 1];
            auto &q0 = a.nodes[prev.id].q;
            auto &q1 = a.nodes[before.trace[1].id].q;
            float acc = 0;
            for (int j = 0; j < 16; j++)
                acc += sq(v.q[j] - 2 * q0[j] + q1[j]) / 256;
            p.transition = .2f * distance(q0, v.q) + .1f * acc + .15f * (mode != prev.regime) +
                           duration(p.age, flags);
            if (prev.f && f && !o.change)
                p.transition += .18f * std::min(2.f, std::abs(log2f(f / prev.f)));
            float cost = 0, support = 0;
            if (o.active && !closed) {
                float fr = (flags & Fric) ? .9f : .04f, asp = (flags & Air) ? .8f : .08f;
                float per = (flags & Voice) ? (mode == 4 ? .53f : mode == 2 ? .68f : .94f) : .12f;
                float event = huber((o.fric - fr) / .32f) + huber((o.air - asp) / .43f);
                if (opening)
                    event += 4 * huber((burst - (place == 4 ? .03f : place == 9 ? .35f : 1.2f)) / .32f);
                cost += .25f * event / 2;
                if (o.fric > .45f && o.bandsUsed > 24) {
                    // A moving gesture can pass through the next place. Keep its
                    // instantaneous spectrum and the class landmark in agreement.
                    const Node &landmark = (v.flags & Fric) ? a.nodes[place + 4] : v;
                    const float c = (v.center + landmark.center) * 12 / nuisance.length;
                    const float bw = (v.spread + landmark.spread) * 12 / nuisance.length;
                    // Bound the influence of mixed transitions and unfamiliar microphone filters.
                    cost +=
                        ((v.flags & Fric) ? .06f * huber((v.q[13] - placeLocation(place)) / .05f) : 0) +
                        o.fric *
                            std::min(.6f, .18f * huber((o.center - c) / std::max(600.f, c * .18f)) +
                                              .15f * huber(log2f((o.spread + 200) / (bw + 200)) / .55f));
                }
                support = .4f;
                if (o.pitch.r > .45f) {
                    // Share support with the long envelope. A transient may
                    // span only one or two slow analysis updates.
                    float strength = .32f * o.pitch.r;
                    cost += strength * o.envelope.compare(v.envelope, o.bandsUsed);
                    support = std::min(1.f, support + strength * .35f);
                }
                // A coupled nasal cavity must explain a low resonance or enough spectral gain.
                if (flags & Nose)
                    cost += o.poles.freq[0] && o.poles.freq[0] < 360 ? 0.f : .018f;
                if (flags & (Side | Rhotic | Contact))
                    cost += .04f;
                if (flags & Contact && p.age[9] > 4)
                    cost += .35f;
                float rise = opening ? 15 : (prev.flags & (Quiet | Unknown)) ? 10 : 0;
                cost += .15f *
                        (huber((clip(o.delta, -20, 20) - rise) / 10) +
                         huber((o.release - (opening ? .9f : .15f)) / .55f)) /
                        2;
                if (o.pitchTime.fresh) {
                    float mult = o.pitchTime.required - o.pitchTime.begin >= 1200 ? 2 : 1;
                    cost += .20f * mult * huber((o.pitch.r - per) / .26f);
                    support += .2f;
                    if (f && o.pitch.f)
                        cost += .05f * std::abs(log2f(f / o.pitch.f));
                }
                if (o.harmTime.fresh) {
                    cost += .1f * huber((o.harm - per) / .3f);
                    support += .05f;
                }
                if (o.spectral.fresh) {
                    cost += spectralCost(id, v);
                    support += .35f * o.weight;
                    if (o.poles.freq[0]) {
                        float pole = (flags & Nose) ? 290 : 550 - 300 * v.q[1] + 120 * v.q[5];
                        cost += .03f * o.weight * huber((o.poles.freq[0] - pole) / 240);
                    }
                }
            } else if (!o.invalid)
                support = 1;
            p.trace[0] = {id, flags, place, mode, f, cost, std::min(1.f, support), 0};
            p.total += p.transition + cost;
            if (std::isfinite(p.total))
                work[stats.accepted++] = p;
            else
                stats.rejected++;
        };
        // Each survivor gets a legal continuation before alternatives.
        for (int i = 0; i < size; i++) {
            auto &prev = paths[i].trace[0];
            unsigned id = prev.id;
            if (!o.active || closed)
                id = closed ? ((prev.flags & Seal) ? prev.id : 17 + i % 3) : 0;
            else if (opening)
                id = prev.place == 4 ? 20 : prev.place == 6 ? 21 : 22;
            else if (!id || (prev.flags & (Seal | Release)))
                id = voiced ? 2 : o.fric > .5f ? 10 : 29;
            propose(i, id, regime, o.pitch.f);
        }
        if (closed) {
            for (unsigned id = 17; id <= 19; id++)
                for (int i = 0; i < size; i++)
                    propose(i, id, 0, 0);
        } else if (o.active && !opening) {
            for (int j = 0; j < 8; j++)
                for (int i = 0; i < size; i++)
                    propose(i, a.nodes[paths[i].trace[0].id].edge[j], regime, o.pitch.f);
            for (int i = 0; i < size; i++) {
                auto id = paths[i].trace[0].id;
                auto alt = o.candidates.top[1 + i % 3];
                if (voiced && alt.r > .75f && alt.f != o.pitch.f && alt.f < 400)
                    propose(i, id, regime, alt.f);
                else
                    propose(i, id, voiced ? 0 : ((o.pitch.f && o.pitch.r > .42f) ? 1 : 5), o.pitch.f);
            }
            constexpr int recovery[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                                        13, 14, 15, 16, 23, 24, 25, 26, 27, 28, 29, 30};
            for (int j = 0; j < 24; j++)
                propose(0, recovery[j], regime, o.pitch.f);
        }
        check(stats.accepted > 0, "no legal continuation");
        int n = stats.accepted;
        auto inventory = [&](int count, unsigned &places, unsigned &events) {
            for (int i = 0; i < count; i++) {
                auto &s = work[i].trace[0];
                places |= 1u << s.place;
                events |= s.flags;
            }
        };
        inventory(n, stats.proposed, stats.proposedEvents);
        inventory(n, stats.screened, stats.screenedEvents);
        // Merge only identical retained histories with identical future duration state.
        std::sort(work.begin(), work.begin() + n);
        int used = 0;
        for (int i = 0; i < n; i++) {
            bool same = false;
            for (int j = 0; j < used; j++)
                if (work[i].trace == work[j].trace && work[i].age == work[j].age) {
                    same = true;
                    break;
                }
            if (!same)
                work[used++] = work[i];
        }
        size = select(work.data(), used, cfg.width, cfg.diverse, stats, pending);
        inventory(size, stats.retained, stats.retainedEvents);
        float base = work[0].total;
        for (int i = 0; i < size; i++) {
            paths[i] = work[i];
            paths[i].total -= base;
            paths[i].trace[0].loss = stats.lost ? 1 : 0;
        }
    }
    Emission commit(bool flushing = false) {
        int t = --pending;
        auto &o = obs[t];
        auto s = paths[0].trace[t];
        Control c;
        c.flags = s.flags;
        c.place = s.place;
        c.regime = s.regime;
        unsigned slot = residualCursor++ % 8;
        residuals[slot] = s.cost;
        supports[slot] = s.support;
        float evidence = std::accumulate(supports.begin(), supports.end(), 0.f);
        float residual =
            std::accumulate(residuals.begin(), residuals.end(), 0.f) / std::max(.1f, evidence);
        float margin = .5f;
        for (int i = 1; i < size; i++) {
            auto &alt = paths[i].trace[t];
            if (s.flags != alt.flags || s.place != alt.place || s.regime != alt.regime) {
                margin = expf(-paths[i].total);
                break;
            }
        }
        bool deferred = cfg.defer && (s.flags & Seal);
        if (deferred)
            c.flags |= Deferred;
        int keep = 0;
        for (int i = 0; i < size; i++) {
            auto &alt = paths[i].trace[t];
            if (s.flags == alt.flags && s.regime == alt.regime && (deferred || s.id == alt.id) &&
                s.f == alt.f)
                paths[keep++] = paths[i];
        }
        size = keep;
        if (!s.support || o.invalid) {
            c = {};
            c.flags = Unknown;
            interrupted = true;
        } else if (c.flags & Quiet) {
            if (quietCount >= 7)
                hasPhrase = false;
        } else {
            c.u = clip(.3f * margin + .3f * clip(residual / 2, 0, 1) + .2f * (1 - s.support) +
                           .2f * s.loss + (o.clipped ? .35f : 0),
                       0, 1);
            uncertain = c.u >= (uncertain ? .45f : .65f);
            c.recovery = interrupted;
            interrupted = false;
            c.q = a.nodes[s.id].q;
            if (!cfg.continuous)
                for (float &v : c.q)
                    v = std::round(v);
            if (c.flags & Release) {
                c.counter = sequence = (sequence + 1) & 255;
                c.offset = timing(o.onset);
                while (position(c.offset) >= o.valid)
                    --c.offset;
            }
            bool learn = !o.clipped && !uncertain && !o.change && o.active && !deferred;
            if (cfg.adapt && learn)
                nuisance.update(a, s, o, c.u);
            float prominence = 0;
            if (s.f) {
                float f = st(s.f);
                prominence = std::abs(f - lastPitch);
                if (!lastPitch)
                    prominence = 0;
                if (c.regime == 4) {
                    c.tag = Irregular;
                    c.pitch = clip((f - 6) / 18);
                } else if (cfg.singing) {
                    if (!hasPhrase) {
                        phrase = f;
                        hasPhrase = true;
                        c.phrase = true;
                    }
                    c.tag = Melody;
                    c.pitch = f - phrase;
                } else {
                    c.tag = Speech;
                    c.pitch = pitchStats.value(
                        f, learn && o.pitch.r > .75f &&
                               (o.tonal || o.pitchTime.required - o.pitchTime.begin >= 700));
                }
                lastPitch = f;
            }
            if (o.active && !deferred) {
                float e = energyStats.value(o.energy, 5, learn);
                Vec<6> raw{e,
                           .5f * std::max(e, 0.f) + prominence / 4,
                           sqrtf(distance(c.q, previous)),
                           o.pitch.r + .1f * e,
                           o.air,
                           std::abs(o.pitch.r - o.harm)};
                constexpr float floors[] = {1, .6f, .08f, .35f, .4f, .35f};
                for (int j = 0; j < 6; j++)
                    c.e[j] = tanhf(expression[j].value(raw[j], floors[j], learn));
                previous = c.q;
            }
        }
        if (cfg.continuous && !cfg.classic)
            articulation.refine(c, observer, obs, t, cfg.singing, cfg.adapt);
        if (c.flags & Quiet)
            quietCount = std::min(8, quietCount + 1);
        else
            quietCount = 0;
        State state = flushing            ? State::Flush
                      : c.flags & Unknown ? State::Unknown
                      : quietCount >= 8   ? State::Silence
                      : o.degraded        ? State::Degraded
                      : o.clipped         ? State::Clipped
                      : o.warm            ? State::Warmup
                      : c.recovery        ? State::Recovery
                      : uncertain         ? State::Uncertain
                                          : State::Active;
        auto start = origin + o.fast.represented;
        return {project(encode(c), Fidelity, cfg.mode),
                start,
                origin + obs[0].fast.required,
                start + (cfg.delay + 3) * H,
                o.valid,
                o.degraded,
                o.clipped,
                o.warm,
                uncertain,
                state,
                accounting[t]};
    }
    Q previous{};
    int quietCount = 0;

  public:
    Nuisance nuisance;
    Counters stats;
    Analyzer(const Atlas &atlas, Config settings = {}) : a(atlas), cfg(settings) {
        check(cfg.width >= 1 && cfg.width <= beam && cfg.delay >= 0 && cfg.delay <= lag &&
                  a.nodes.size() >= 64,
              "invalid analyzer config");
    }
    int depth() const { return pending; }
    const Observation &latest() const { return obs[0]; }
    bool push(const Block &input, Emission &out, int valid = H, bool degraded = false) {
        check(valid >= 1 && valid <= H, "invalid hop");
        for (int i = lag; i; i--) {
            obs[i] = obs[i - 1];
            accounting[i] = accounting[i - 1];
        }
        auto &o = obs[0] = observer.push(input, valid, degraded);
        inactive = o.active ? 0 : std::min(101, inactive + 1);
        expand(o);
        accounting[0] = stats;
        pending++;
        if (pending <= cfg.delay)
            return false;
        out = commit();
        return true;
    }
    bool flush(Emission &out) {
        if (!pending)
            return false;
        out = commit(true);
        return true;
    }
    Emission discontinuity(uint64_t sample) {
        origin = sample + H;
        bodyLevel = -120;
        muffled = 0;
        supports = {};
        residuals = {};
        quietCount = 0;
        observer = {};
        articulation = {};
        paths = {};
        obs = {};
        pending = 0;
        size = 1;
        inactive = 101;
        sequence = 0;
        interrupted = true;
        hasPhrase = false;
        uncertain = false;
        lastPitch = 0;
        previous = {};
        nuisance = {};
        pitchStats = {};
        energyStats = {-32, 8};
        expression = {};
        Control c;
        c.flags = Unknown;
        c.gap = true;
        return {project(encode(c), Fidelity, cfg.mode),
                sample,
                sample + H - 1,
                sample + (cfg.delay + 3) * H,
                H,
                false,
                false,
                true,
                true,
                State::Discontinuity};
    }
};
} // namespace capt
