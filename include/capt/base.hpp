#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace capt {
constexpr int rate = 48000, H = 120, lag = 3, beam = 16, cap = 192;
constexpr float pi = std::numbers::pi_v<float>;
template <int N> using Vec = std::array<float, N>;
using Q = Vec<16>;
using Bands = Vec<32>;
using Block = Vec<H>;
inline float clip(float x, float a = -1, float b = 1) {
    return std::clamp(x, a, b);
}
inline float sq(float x) {
    return x * x;
}
inline float db(float x) {
    return 10 * std::log10(1e-12f + x);
}
inline float st(float f) {
    return 12 * std::log2(f / 100);
}
inline float hz(float s) {
    return 100 * std::exp2(s / 12);
}
inline float huber(float x) {
    return std::abs(x) <= 2 ? .5f * x * x : 2 * (std::abs(x) - 1);
}
inline void check(bool ok, const char *msg) {
    if (!ok)
        throw std::runtime_error(msg);
}
inline float distance(const Q &a, const Q &b) {
    float d = 0;
    for (int i = 0; i < 16; i++)
        d += sq(a[i] - b[i]);
    return d / 64;
}
enum Event : unsigned {
    Narrow = 1,
    Seal = 2,
    Release = 4,
    Fric = 8,
    Air = 16,
    Voice = 32,
    Nose = 64,
    Side = 128,
    Rhotic = 256,
    Contact = 512,
    Vowel = 1024,
    Quiet = 2048,
    Unknown = 4096,
    Deferred = 8192,
    Tube = 16384
};
enum Tag { Unvoiced, Speech, Melody, Irregular };
enum Mode { Fidelity, Balanced, Strong };
struct Control {
    unsigned flags = Quiet, place = 0, regime = 0, tag = 0, counter = 0, offset = 0;
    bool phrase = false, gap = false, recovery = false, end = false;
    Q q{};
    Vec<6> e{};
    float pitch = 0, u = 0;
};
inline void write32(std::ostream &o, uint32_t n) {
    for (int i = 0; i < 4; i++)
        o.put(char(n >> (8 * i)));
}
inline uint32_t read32(std::istream &i) {
    uint32_t v = 0;
    for (int b = 0; b < 4; b++) {
        int c = i.get();
        check(c >= 0, "truncated data");
        v |= uint32_t(c) << (8 * b);
    }
    return v;
}
inline float readFloat(std::istream &i) {
    float v = std::bit_cast<float>(read32(i));
    check(std::isfinite(v), "nonfinite data");
    return v;
}
inline void writeFloat(std::ostream &o, float f) {
    write32(o, std::bit_cast<uint32_t>(f));
}
struct Random {
    uint32_t x;
    float noise() {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return (int32_t(x) / 2147483648.f) * 1.7320508f;
    }
};
} // namespace capt
