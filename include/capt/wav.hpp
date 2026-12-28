#pragma once
#include "base.hpp"
namespace capt {
inline unsigned read16(std::istream &i) {
    int a = i.get(), b = i.get();
    check(b >= 0, "truncated WAV");
    return a + 256 * b;
}
inline void write16(std::ostream &o, int n) {
    o.put(char(n & 255));
    o.put(char((n >> 8) & 255));
}
class Wav {
    std::ifstream in;
    unsigned bits = 0, type = 0;

  public:
    uint32_t count = 0;
    Wav(const std::string &file) : in(file, std::ios::binary) {
        char name[4];
        auto label = [&](const char *s) { return !memcmp(name, s, 4); };
        check(in.read(name, 4) && label("RIFF"), "expected WAV input");
        read32(in);
        check(in.read(name, 4) && label("WAVE"), "not WAV");
        while (in.read(name, 4)) {
            auto bytes = read32(in);
            if (label("fmt ")) {
                check(bytes >= 16, "truncated fmt");
                type = read16(in);
                check(read16(in) == 1 && read32(in) == rate, "expected 48 kHz mono WAV");
                read32(in);
                read16(in);
                bits = read16(in);
                bytes -= 16;
                check((type == 1 && (bits == 16 || bits == 24 || bits == 32)) ||
                          (type == 3 && bits == 32),
                      "expected PCM16/24/32 or float32");
            } else if (label("data")) {
                check(bits && bytes && bytes % (bits / 8) == 0, "bad WAV length");
                count = bytes / (bits / 8);
                return;
            }
            in.seekg(uint64_t(bytes) + (bytes % 2), std::ios::cur);
        }
        throw std::runtime_error("missing WAV data");
    }
    Block read(int n) {
        Block b{};
        for (int j = 0; j < n; j++) {
            if (type == 3)
                b[j] = readFloat(in);
            else {
                unsigned v = 0;
                for (unsigned k = 0; k < bits; k += 8) {
                    int x = in.get();
                    check(x >= 0, "truncated PCM");
                    v |= unsigned(x) << k;
                }
                b[j] = int32_t(v << (32 - bits)) / 2147483648.f;
            }
        }
        return b;
    }
};
struct Writer {
    std::ofstream out;
    Writer(const std::string &file, uint64_t count) : out(file, std::ios::binary) {
        check(count <= (UINT32_MAX - 36) / 2, "WAV too long");
        out.write("RIFF", 4);
        write32(out, 36 + count * 2);
        out.write("WAVEfmt ", 8);
        write32(out, 16);
        write16(out, 1);
        write16(out, 1);
        write32(out, rate);
        write32(out, rate * 2);
        write16(out, 2);
        write16(out, 16);
        out.write("data", 4);
        write32(out, count * 2);
        check(bool(out), "cannot open output WAV");
    }
    void write(const Block &b, int n) {
        for (int j = 0; j < n; j++)
            write16(out, int(std::round(32767 * clip(b[j]))));
        check(bool(out), "WAV write failed");
    }
};
} // namespace capt
