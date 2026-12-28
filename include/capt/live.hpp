#pragma once
#include "analyzer.hpp"
#include "render.hpp"
#include <atomic>
#include <chrono>
namespace capt {
template <class T, unsigned N> class Queue {
    std::array<T, N> ring{};
    alignas(64) std::atomic<unsigned> head{0};
    alignas(64) std::atomic<unsigned> tail{0};

  public:
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    unsigned size() const {
        return head.load(std::memory_order_acquire) - tail.load(std::memory_order_acquire);
    }
    bool push(const T &v) {
        unsigned h = head.load(std::memory_order_relaxed);
        if (h - tail.load(std::memory_order_acquire) >= N)
            return false;
        ring[h % N] = v;
        head.store(h + 1, std::memory_order_release);
        return true;
    }
    bool pop(T &v) {
        unsigned t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire))
            return false;
        v = ring[t % N];
        tail.store(t + 1, std::memory_order_release);
        return true;
    }
};
struct TimedBlock {
    uint64_t start = 0;
    Block pcm{};
    int valid = H;
};
class Live {
    using Clock = std::chrono::steady_clock;
    Analyzer analyzer;
    Renderer renderer;
    Mode mode;
    Queue<TimedBlock, 24> input, output;
    TimedBlock captureBlock{}, playBlock{};
    int filling = 0, reading = 0;
    uint64_t expected = 0, playTime = 0;
    int64_t clockOffset = 0;
    int delay;
    bool playing = false, loaded = false, drained = false;
    std::atomic<bool> ended{false};
    std::atomic<uint64_t> captured{0}, played{0};
    float last = 0, drift = 0;
    double estimate = 900;
    void enqueue(const Emission &e) {
        uint64_t deadline = e.output;
        if (deadline <= played.load() && (e.packet.get(0, 16) & Release)) {
            // Do not start or re-trigger a burst whose onset deadline has expired.
            auto silence = Control{};
            silence.flags = Unknown;
            silence.gap = true;
            renderer.render(project(encode(silence), Fidelity, mode), mode);
            drops++;
            return;
        }
        if (deadline < played.load() + H)
            misses++;
        auto y = renderer.render(e.packet, mode, e.valid);
        if (!output.push({deadline, y, e.valid}))
            drops++;
    }

  public:
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::atomic<uint64_t> overruns{0}, underflows{0}, late{0}, corrections{0};
    uint64_t degraded = 0, misses = 0, drops = 0, maxAge = 0, processed = 0;
    Live(const Atlas &a, const Profile &p, Config cfg, unsigned seed, RenderOptions render = {})
        : analyzer(a, cfg), renderer(p, seed, render), mode(cfg.mode), delay((cfg.delay + 3) * H) {}
    // One producer. Call finish only after the capture device has stopped.
    void capture(const float *src, int n) {
        for (int i = 0; i < n; i++) {
            captureBlock.pcm[filling++] = src[i];
            if (filling == H) {
                if (!input.push(captureBlock))
                    overruns++;
                filling = 0;
                captureBlock.start += H;
            }
        }
        captured.store(captureBlock.start + filling);
    }
    void finish() {
        if (filling) {
            captureBlock.valid = filling;
            if (!input.push(captureBlock))
                overruns++;
        }
        ended.store(true);
    }
    bool done() const { return drained; }
    bool work() {
        TimedBlock b;
        Emission e;
        bool ending = ended.load();
        if (!input.pop(b)) {
            if (!ending)
                return false;
            if (analyzer.flush(e)) {
                enqueue(e);
                return true;
            }
            drained = true;
            return false;
        }
        auto start = Clock::now();
        uint64_t now = played.load(), head = captured.load(),
                 age = head > b.start + b.valid ? head - b.start - b.valid : 0;
        maxAge = std::max(age, maxAge);
        // Drop stale samples before they can create a delayed burst.
        bool stale = age > 4 * H || now > b.start + 3 * H;
        bool emergency = double(now) + estimate * rate / 1e6 + H >= b.start + 3 * H || age >= 2 * H;
        if (b.start != expected || stale) {
            enqueue(analyzer.discontinuity(b.start));
            drops++;
        } else {
            if (emergency)
                degraded++;
            if (analyzer.push(b.pcm, e, b.valid, emergency))
                enqueue(e);
        }
        expected = b.start + b.valid;
        processed++;
        double elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        estimate = std::clamp(.95 * estimate + .05 * elapsed, 100., 2200.);
        return true;
    }
    // One consumer. Deadlines are on the capture sample clock; discard expired prefixes.
    void playback(float *dst, int n) {
        uint64_t head = captured.load();
        if (!playing) {
            // Arm on a real capture callback. One callback of extra protection
            // accommodates devices that invoke capture and playback out of phase.
            if (head < unsigned(n + H) && !ended.load()) {
                std::fill_n(dst, n, 0);
                return;
            }
            clockOffset = std::max<int64_t>(0, int64_t(head) - n);
        }
        playing = true;
        // A stalled device is a clock discontinuity, not oscillator drift.
        // Hold playback without consuming audio when it has overtaken capture.
        if (!ended.load() && playTime > head + H) {
            for (int i = 0; i < n; i++) {
                last *= .96f;
                dst[i] = last;
            }
            underflows += n;
            return;
        }
        if (!ended.load() && head > playTime + unsigned(n) + clockOffset + 3 * H) {
            playTime = head - unsigned(n) - clockOffset;
            corrections++;
            drift = 0;
        }
        for (int i = 0; i < n; i++) {
            if (!loaded) {
                loaded = output.pop(playBlock);
                reading = 0;
            }
            while (loaded && playBlock.start + playBlock.valid <= playTime) {
                late++;
                loaded = output.pop(playBlock);
                reading = 0;
            }
            if (loaded && playTime >= playBlock.start) {
                reading = int(playTime - playBlock.start);
                last = playBlock.pcm[reading];
                if (reading + 1 >= playBlock.valid)
                    loaded = false;
            } else {
                if (playTime >= uint64_t(delay))
                    underflows++;
                last *= .96f;
            }
            dst[i] = last;
            // Limit independent clock correction to one sample per 2000 output samples.
            if (!ended.load() && playTime > rate / 2) {
                float error = float(double(head) - double(playTime) - (n - i) - clockOffset);
                drift += clip(error / 480000.f, -.0005f, .0005f);
            }
            if (drift >= 1) {
                playTime++;
                drift--;
                corrections++;
            }
            if (drift <= -1) {
                drift++;
                corrections++;
            } else
                playTime++;
        }
        played.store(playTime);
    }
};
} // namespace capt
