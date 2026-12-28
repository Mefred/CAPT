#pragma once
#include "packet.hpp"
#include "tract.hpp"
#include <numeric>
namespace capt {
constexpr std::array<int, 12> lengths{19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30};
constexpr int anchors = 32;
struct Node {
    Q q{};
    unsigned flags = 0, place = 0;
    std::array<unsigned, 8> edge{};
    std::array<Bands, lengths.size()> cache{};
    float center = 0, spread = 0;
    // Integrate the power density over the linear bandwidth of each ERB channel.
    ShortEnvelope envelope;
    void indexResponse() {
        envelope = {};
        const auto &b = cache[5];
        float peak = *std::max_element(b.begin(), b.end());
        float sum = 0, first = 0, second = 0;
        for (int i = 0; i < 32; i++) {
            float power = powf(10, (b[i] - peak) * .1f) * (bank.f[i + 2] - bank.f[i]);
            envelope.add(bank.f[i + 1], power);
            sum += power;
            first += power * bank.f[i + 1];
            second += power * sq(bank.f[i + 1]);
        }
        envelope.finish();
        center = first / sum;
        spread = sqrtf(std::max(0.f, second / sum - sq(center)));
    }
};
inline float placeLocation(unsigned p) {
    constexpr float location[] = {.6, .55, .6, .65, .98, .93, .86, .8, .73, .61, .49, .28, .08};
    return 2 * location[std::min(p, 12u)] - 1;
}
inline Node anchor(unsigned id) {
    Node v;
    Q &q = v.q;
    if (id == 0)
        return v;
    if (id < 8) {
        constexpr float shape[][4] = {{},
                                      {-.4, -.8, .9, .5},
                                      {0, 0, .3, .3},
                                      {1, .9, -.45, .2},
                                      {-.85, .85, -.42, -.75},
                                      {.75, .35, .15, .15},
                                      {-.7, .05, .2, -.65},
                                      {.1, -.4, .6, .2}};
        v.flags = Vowel;
        v.place = id == 1 || id == 7 ? 1 : id == 3 || id == 4 ? 3 : 2;
        q[0] = shape[id][0];
        q[1] = shape[id][1];
        q[5] = shape[id][2];
        q[6] = shape[id][3];
        q[7] = -q[6] * .8f;
    } else if (id <= 16) {
        v.place = id - 4;
        v.flags = Narrow | Fric;
        q[13] = placeLocation(v.place);
        q[14] = .91f;
        q[3] = v.place >= 5 && v.place <= 7 ? .65f : 0;
        q[6] = v.place == 4 ? -.8f : 0;
    } else if (id <= 22) {
        constexpr unsigned p[] = {4, 6, 9, 4, 6, 9};
        v.place = p[id - 17];
        v.flags = Narrow | (id < 20 ? Seal : Release);
        q[13] = placeLocation(v.place);
        q[14] = id < 20 ? 1 : .65f;
        q[15] = id < 20 ? 0 : 1;
    } else if (id <= 25) {
        v.flags = Nose;
        v.place = 13;
        q[8] = .85f;
        q[13] = placeLocation(id == 23 ? 4 : id == 24 ? 6 : 9);
        q[14] = .91f;
    } else if (id == 26) {
        v.flags = Side;
        v.place = 14;
        q[9] = .8f;
        q[3] = 1;
        q[14] = .75f;
        q[13] = .7f;
    } else if (id == 27 || id == 28) {
        v.flags = Rhotic;
        v.place = id == 27 ? 15 : 16;
        q[13] = .55f;
        q[14] = .65f;
        q[11] = -.35f;
        q[12] = .65f;
    } else if (id == 29) {
        v.flags = Air;
        v.place = 12;
    } else if (id == 30) {
        v.flags = Contact | Narrow;
        v.place = 6;
        q[13] = .7f;
        q[14] = .98f;
    } else {
        v.flags = Vowel;
        v.place = 2;
    }
    return v;
}
inline float halton(unsigned i, unsigned b) {
    float f = 1, v = 0;
    while (i) {
        f /= b;
        v += f * (i % b);
        i /= b;
    }
    return v;
}
inline float coverage(const Node &a, const Node &b, bool acoustic) {
    float d = 0;
    for (int i = 0; i < 32; i++)
        d += std::min(1.f, sq((a.cache[5][i] - b.cache[5][i]) / 6));
    return .35f * distance(a.q, b.q) + .15f * std::popcount((a.flags ^ b.flags) & 2047u) / 16 +
           (acoustic ? .5f * d / 32 : 0);
}
struct Atlas {
    static constexpr unsigned cacheVersion = 0x2104;
    std::vector<Node> nodes;
    void build(int count, bool acoustic = true) {
        check(count >= 64 && count <= 32768 && count % 16 == 0,
              "atlas size must be a multiple of 16 in [64,32768]");
        nodes.resize(count);
        constexpr int bases[] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53};
        // Keep the 32 manually defined landmarks; stratify the rest 4:2:2:1:1:5:1.
        for (int i = 0; i < count; i++) {
            unsigned slot = i % 16;
            unsigned id = slot < 4    ? 1 + i / 16 % 7
                          : slot < 6  ? 8 + (i / 16 * 2 + slot) % 9
                          : slot < 8  ? 17 + (i / 16 * 2 + slot) % 6
                          : slot == 8 ? 23 + i / 16 % 3
                          : slot == 9 ? 26 + i / 16 % 3
                          : slot < 15 ? 1 + (i / 16 * 5 + slot) % 7
                                      : 31;
            if (i < anchors)
                id = i;
            Node best;
            float far = -1;
            for (int k = 0; k < (i < anchors ? 1 : 2); k++) {
                Node v = anchor(id);
                unsigned sample = 1 + i * 2 + k;
                if (i >= anchors) {
                    if (slot >= 10 && slot <= 14) {
                        Node to = anchor(1 + int(halton(sample, 59) * 15));
                        float f = halton(sample, 61);
                        for (int j = 0; j < 16; j++)
                            v.q[j] = std::lerp(v.q[j], to.q[j], f);
                        if (f > .75f) {
                            v.flags = to.flags;
                            v.place = to.place;
                        }
                    }
                    for (int j = 0; j < 16; j++) {
                        if ((j == 8 && !(v.flags & Nose)) || (j == 9 && !(v.flags & Side)) ||
                            (j == 15 && !(v.flags & Release)))
                            continue;
                        float scale = (j == 13 || j == 14) && (v.flags & Narrow) ? .08f
                                      : slot == 15                               ? .18f
                                                                                 : .39f;
                        v.q[j] = clip(v.q[j] + scale * (2 * halton(sample, bases[j]) - 1));
                    }
                    if (v.flags & Seal)
                        v.q[14] = 1;
                    if (v.q[12] > .7f && std::abs(v.q[11] - v.q[13]) < .12f)
                        v.q[12] = 0;
                }
                v.cache[5] = predict(v.q, v.flags, 24);
                float near = 1e6;
                for (int j = 0; j < std::min(i, anchors); j++)
                    near = std::min(near, coverage(v, nodes[j], acoustic));
                for (int j = 16; j <= 128 && j <= i; j += 16)
                    near = std::min(near, coverage(v, nodes[i - j], acoustic));
                if (near > far) {
                    far = near;
                    best = v;
                }
            }
            nodes[i] = best;
        }
        // Recursive spatial partitions. Adjacent leaves form a bidirectional spanning tour.
        std::vector<int> order(count);
        std::iota(order.begin(), order.end(), 0);
        auto partition = [&](auto &&self, int lo, int hi, int axis) -> void {
            if (hi - lo <= 1)
                return;
            int mid = (lo + hi) / 2;
            std::sort(order.begin() + lo, order.begin() + hi, [&](int a, int b) {
                auto key = [&](int i) {
                    auto &v = nodes[i];
                    return std::make_tuple(v.place, v.flags, v.q[axis], i);
                };
                return key(a) < key(b);
            });
            self(self, lo, mid, (axis + 5) % 16);
            self(self, mid, hi, (axis + 5) % 16);
        };
        partition(partition, 0, count, 0);
        for (int k = 0; k < count; k++) {
            auto &v = nodes[order[k]];
            v.edge[0] = order[(k + 1) % count];
            v.edge[1] = order[(k + count - 1) % count];
            std::vector<std::pair<float, int>> local;
            for (int d = -30; d <= 30; d++)
                if (abs(d) > 1) {
                    int j = order[(k + count + d) % count];
                    local.emplace_back(coverage(v, nodes[j], acoustic), j);
                }
            std::partial_sort(local.begin(), local.begin() + 6, local.end());
            for (int j = 0; j < 6; j++)
                v.edge[j + 2] = local[j].second;
            for (int j = 0; j < int(lengths.size()); j++)
                if (j != 5)
                    v.cache[j] = predict(v.q, v.flags, lengths[j]);
            v.indexResponse();
        }
        validate();
    }
    void validate() const {
        unsigned id = 0;
        std::vector<bool> seen(nodes.size());
        for (size_t i = 0; i < nodes.size(); i++) {
            check(!seen[id], "disconnected atlas");
            seen[id] = true;
            auto &v = nodes[id];
            check(v.place <= 16 && v.flags < 2048, "bad atlas node");
            check(!(v.flags & Fric) || (v.place >= 4 && v.place <= 12), "invalid fricative place");
            for (float q : v.q)
                check(std::isfinite(q) && std::abs(q) <= 1, "invalid geometry");
            for (auto &b : v.cache)
                for (float x : b)
                    check(std::isfinite(x) && std::abs(x) < 300, "invalid descriptor");
            for (unsigned e : v.edge)
                check(e < nodes.size(), "invalid edge");
            id = v.edge[0];
        }
        check(!id, "open atlas tour");
        for (int i = 0; i < anchors; i++)
            check(nodes[i].q == anchor(i).q && nodes[i].flags == anchor(i).flags &&
                      nodes[i].place == anchor(i).place,
                  "missing landmark");
    }
    void save(std::ostream &o) const {
        write32(o, cacheVersion);
        write32(o, nodes.size());
        for (auto &v : nodes) {
            for (float q : v.q)
                writeFloat(o, q);
            write32(o, v.flags);
            write32(o, v.place);
            for (auto e : v.edge)
                write32(o, e);
            for (auto &b : v.cache)
                for (float x : b)
                    writeFloat(o, x);
        }
    }
    void load(std::istream &i) {
        check(read32(i) == cacheVersion, "incompatible atlas");
        auto n = read32(i);
        check(n >= 64 && n <= 32768, "invalid node count");
        nodes.resize(n);
        for (auto &v : nodes) {
            for (float &q : v.q)
                q = readFloat(i);
            v.flags = read32(i);
            v.place = read32(i);
            for (auto &e : v.edge)
                e = read32(i);
            for (auto &b : v.cache)
                for (float &x : b)
                    x = readFloat(i);
            v.indexResponse();
        }
        validate();
        check(i.peek() == EOF, "trailing atlas data");
    }
};
} // namespace capt
