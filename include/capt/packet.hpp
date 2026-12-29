#pragma once
#include "base.hpp"
namespace capt {
struct Packet {
    std::array<uint8_t, 32> bytes{};
    unsigned get(int start, int width) const {
        unsigned v = 0;
        for (int i = 0; i < width; i++)
            v |= unsigned((bytes[(start + i) / 8] >> ((start + i) % 8)) & 1) << i;
        return v;
    }
    void put(int start, int width, unsigned v) {
        check(width <= 30 && v < (1u << width), "field overflow");
        for (int i = 0; i < width; i++) {
            auto &b = bytes[(start + i) / 8];
            unsigned m = 1u << ((start + i) % 8);
            b = (b & ~m) | ((v >> i & 1) ? m : 0);
        }
    }
    bool operator==(const Packet &) const = default;
};
static_assert(sizeof(Packet) == 32);
inline int maximum(int b) {
    return (1 << (b - 1)) - 1;
}
inline int shrink(int k, int from, int to) {
    int m = maximum(from);
    int a = (std::abs(k) * maximum(to) + m / 2) / m;
    return k < 0 ? -a : a;
}
inline float pitchRange(unsigned tag) {
    return tag == Speech ? 8 : tag == Melody ? 48 : 1;
}
inline unsigned timing(int n) {
    return std::min(15, (n * 16 + 60) / 120);
}
inline int position(unsigned k) {
    return (k * 120 + 8) / 16;
}
inline void validate(const Control &c) {
    unsigned f = c.flags;
    check((f & ~Tube) && f < 32768 && (c.place <= 16 || c.place == 31) && c.regime < 8 && c.tag < 4,
          "invalid production");
    check(!(f & Tube) || !(f & Seal), "seal has no tube controls");
    check(!(f & (Unknown | Quiet)) || ((f == Unknown || f == Quiet) && c.place == 0 && c.regime == 0),
          "invalid inactive state");
    check(!(f & Seal) || !(f & (Release | Fric)), "sealed release or turbulence");
    check(!(f & Deferred) || ((f & Seal) && c.place == 31), "invalid deferral");
    check(c.place != 31 || (f & Deferred), "unknown place without deferral");
    check(bool(f & Voice) == bool(c.tag) &&
              bool(f & Voice) == (c.regime >= 1 && c.regime <= 6 && c.regime != 5),
          "inconsistent phonation");
    check((c.tag == Irregular) == (c.regime == 4) && (!c.phrase || c.tag == Melody),
          "invalid pitch tag");
    check(!c.gap || f == Unknown, "gap must be inactive");
    check(!c.recovery || !(f & (Unknown | Quiet)), "invalid recovery");
    check((f & Release) || (!c.counter && !c.offset), "unused release data");
}
inline Packet encode(Control c) {
    for (float v : c.q)
        check(std::isfinite(v), "invalid q");
    for (float v : c.e)
        check(std::isfinite(v), "invalid expression");
    check(std::isfinite(c.pitch) && std::isfinite(c.u), "invalid scalar");
    if (c.flags & Deferred) {
        c.place = 31;
        c.q = {};
        c.e = {};
        c.u = 0;
    }
    if (c.flags & (Unknown | Quiet)) {
        c.q = {};
        c.e = {};
        c.u = 0;
    }
    validate(c);
    Packet p;
    p.put(0, 16, c.flags);
    p.put(16, 5, c.place);
    p.put(21, 3, c.regime);
    auto signedField = [&](int pos, int w, float v) {
        int m = maximum(w);
        p.put(pos, w, m + int(std::round(clip(v) * m)));
    };
    for (int i = 0; i < 16; i++)
        signedField(24 + 8 * i, 8, c.q[i]);
    if (c.tag)
        signedField(152, 16, c.pitch / pitchRange(c.tag));
    p.put(168, 2, c.tag);
    for (int i = 0; i < 6; i++)
        signedField(170 + 6 * i, 6, c.e[i]);
    p.put(206, 8, c.counter);
    p.put(214, 4, c.offset);
    p.put(218, 1, c.phrase);
    p.put(219, 1, c.gap);
    p.put(220, 1, c.recovery);
    p.put(221, 1, c.end);
    p.put(222, 4, unsigned(std::round(clip(c.u, 0, 1) * 15)));
    return p;
}
constexpr int strongOmissions[] = {6, 7, 8, 12, 14, 15};
inline Packet project(Packet p, Mode from, Mode to) {
    check(from >= Fidelity && from <= to && to <= Strong, "privacy downgrade");
    for (int level = from; level < to; level++) {
        auto reduce = [&](int pos, int width, int step) {
            int b = width - level * step;
            int k = int(p.get(pos, width) >> (width - b)) - maximum(b);
            check(k <= maximum(b), "reserved level");
            p.put(pos, width, (shrink(k, b, b - step) + maximum(b - step)) << (width - b + step));
        };
        for (int i = 0; i < 16; i++)
            reduce(24 + 8 * i, 8, 2);
        for (int i = 0; i < 6; i++)
            reduce(170 + 6 * i, 6, 2);
        if (p.get(168, 2))
            reduce(152, 16, 4);
        p.put(222, 4, level ? 0 : p.get(222, 4) & 12);
        // Strong retains broad movement, suppressing fine longitudinal
        // variation and unused atlas details before the stream is stored.
        if (level == Balanced && (p.get(0, 16) & Tube)) {
            // Use seven symmetric levels in the existing four-bit
            // container. Readers still accept earlier 15-level streams.
            for (int i = 0; i < 6; ++i) {
                int pos = 24 + 8 * i;
                int v = int(p.get(pos, 8) >> 4) - maximum(4);
                int coarse = shrink(shrink(v, 4, 3), 3, 4);
                p.put(pos, 8, (coarse + maximum(4)) << 4);
            }
            for (int i : strongOmissions)
                p.put(24 + 8 * i, 8, maximum(4) << 4);
        }
    }
    return p;
}
inline Control decode(const Packet &p, Mode mode) {
    check(mode >= Fidelity && mode <= Strong && !p.get(226, 30), "invalid mode or reserved bits");
    Control c;
    c.flags = p.get(0, 16);
    c.place = p.get(16, 5);
    c.regime = p.get(21, 3);
    c.tag = p.get(168, 2);
    auto field = [&](int pos, int w, int step) {
        int shift = step * mode, v = p.get(pos, w), m = maximum(w - shift);
        check(!(v & ((1 << shift) - 1)) && (v >> shift) <= 2 * m, "noncanonical field");
        return float((v >> shift) - m) / m;
    };
    for (int i = 0; i < 16; i++)
        c.q[i] = field(24 + 8 * i, 8, 2);
    for (int i = 0; i < 6; i++)
        c.e[i] = field(170 + 6 * i, 6, 2);
    if (c.tag)
        c.pitch = field(152, 16, 4) * pitchRange(c.tag);
    else
        check(!p.get(152, 16), "unused pitch");
    c.counter = p.get(206, 8);
    c.offset = p.get(214, 4);
    c.phrase = p.get(218, 1);
    c.gap = p.get(219, 1);
    c.recovery = p.get(220, 1);
    c.end = p.get(221, 1);
    int u = p.get(222, 4);
    check(!(u & ((1 << (2 * mode)) - 1)), "unused uncertainty bits");
    c.u = mode == Strong ? -1 : mode == Balanced ? float(u >> 2) / 3 : u / 15.f;
    validate(c);
    if (mode == Strong && (c.flags & Tube))
        for (int i : strongOmissions)
            check(c.q[i] == 0, "noncanonical strong posture");
    if (c.flags & (Quiet | Unknown | Deferred))
        check(c.q == Q{} && c.e == Vec<6>{} && !u, "hidden inactive data");
    return c;
}
constexpr unsigned atlasVersion = 0x2103, profileVersion = 3;
struct Header {
    Mode mode = Balanced;
    unsigned seed = 1, epoch = 1, frames = 0, last = 0, tail = 0;
    void write(std::ostream &o) const {
        o.write("CAPTDSP3", 8);
        for (unsigned n : std::array<unsigned, 10>{unsigned(mode), rate, H, atlasVersion, profileVersion,
                                                   seed, epoch, frames, last, tail})
            write32(o, n);
    }
    static Header read(std::istream &i) {
        char id[8];
        check(i.read(id, 8) && !memcmp(id, "CAPTDSP3", 8), "invalid CAPT stream");
        Header h;
        auto m = read32(i);
        check(m <= Strong && read32(i) == rate && read32(i) == H && read32(i) == atlasVersion &&
                  read32(i) == profileVersion,
              "unsupported stream version");
        h.mode = Mode(m);
        h.seed = read32(i);
        h.epoch = read32(i);
        h.frames = read32(i);
        h.last = read32(i);
        h.tail = read32(i);
        check(h.seed && h.frames && h.last && h.last <= H && h.tail <= rate,
              "invalid stream dimensions");
        return h;
    }
};
struct Reader {
    std::istream &input;
    Header header;
    unsigned next = 0, seq = 0;
    bool have = false;
    Reader(std::istream &i) : input(i), header(Header::read(i)) {}
    Packet read() {
        check(next < header.frames && read32(input) == next, "missing, duplicate or late packet");
        Packet p;
        check(bool(input.read((char *)p.bytes.data(), 32)), "truncated packet");
        auto c = decode(p, header.mode);
        ++next;
        check(c.end == (next == header.frames), "invalid EOS");
        if (c.gap)
            have = false;
        if (c.flags & Release) {
            check(!have || c.counter == ((seq + 1) & 255), "out of sequence release");
            have = true;
            seq = c.counter;
            check(!c.end || position(c.offset) < int(header.last), "release beyond EOF");
        }
        if (c.end)
            check(input.peek() == EOF, "trailing packet data");
        return p;
    }
};
inline void record(std::ostream &o, unsigned hop, const Packet &p) {
    write32(o, hop);
    o.write((const char *)p.bytes.data(), 32);
}
} // namespace capt
