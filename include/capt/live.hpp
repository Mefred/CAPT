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
    static constexpr int clockOffset = 4 * H;
    int delay;
    bool playing = false, loaded = false, drained = false;
    std::atomic<bool> ended{false};
    std::atomic<uint64_t> captured{0}, played{0};
    float last = 0, priorEnd = 0, fraction = 0, filteredError = 0;
    double estimate = 900;
    void enqueue(const Emission &e) {
        uint64_t deadline = e.output;
        if ((e.packet.get(0, 16) & Release) &&
            deadline + position(e.packet.get(214, 4)) < played.load()) {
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
    std::atomic<uint64_t> overruns{0}, underflows{0}, late{0}, corrections{0}, resyncs{0};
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
    // Call from the worker after finish. Avoid a guessed timer at stream end.
    bool playbackComplete() const { return drained && played.load() >= captured.load() + delay; }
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
        const bool ending = ended.load();
        const uint64_t head = captured.load();
        if (!playing) {
            // Keep four extra hops in reserve at the device boundary, separate
            // from algorithmic lookahead. A short file can drain immediately.
            if (head < unsigned(n + clockOffset) && !ending) {
                std::fill_n(dst, n, 0);
                return;
            }
        }
        playing = true;
        // A stalled device is a clock discontinuity, not oscillator drift.
        // Hold playback without consuming audio when it has overtaken capture.
        if (!ending && playTime > head + H) {
            for (int i = 0; i < n; i++) {
                last *= .96f;
                dst[i] = last;
            }
            underflows += n;
            return;
        }
        // A temporary callback gap can be followed by multiple callbacks
        // at once. Only jump for a sustained backlog or a very long stall.
        auto nominal = playTime + unsigned(n) + clockOffset;
        if (!ending && (head > nominal + 8 * H || (head > nominal + 5 * H && filteredError > 3 * H))) {
            playTime = head - unsigned(n) - clockOffset;
            resyncs++;
            filteredError = fraction = 0;
        }
        // Clock feedback uses an average over callbacks, not individual sample
        // arrival times. Deadband absorbs ordinary device phase and jitter.
        const float error = float(double(head) - double(playTime) - clockOffset - n);
        filteredError += std::min(1.f, n / 2400.f) * (error - filteredError);
        float excess = filteredError - clip(filteredError, -H * .65f, H * .65f);
        float normal = clip(excess / 96000.f, -.0005f, .0005f);
        float rescue = clip((excess - clip(excess, -H, H)) / 10000.f, -.015f, .015f);
        const float step = ending ? 0 : normal + rescue;
        for (int i = 0; i < n; i++) {
            if (ending && playTime >= head + delay) {
                // Post-roll requested by the audio driver is not a deadline miss.
                std::fill(dst + i, dst + n, 0);
                break;
            }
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
                if (ending && playTime + 1 == head + delay)
                    fraction = 0;
                float prev = reading ? playBlock.pcm[reading - 1] : priorEnd;
                last = std::lerp(playBlock.pcm[reading], prev, fraction);
                // A negative clock correction repeats a sample. Keep its
                // block alive until the logical read cursor actually advances.
            } else {
                if (playTime >= uint64_t(delay))
                    underflows++;
                last *= .96f;
            }
            dst[i] = last;
            fraction -= step;
            playTime++;
            if (fraction < 0) {
                fraction += 1;
                playTime++;
                corrections++;
            } else if (fraction >= 1) {
                fraction -= 1;
                playTime--;
                corrections++;
            }
            if (loaded && playTime >= playBlock.start + playBlock.valid) {
                priorEnd = playBlock.pcm[playBlock.valid - 1];
                loaded = false;
            }
        }
        played.store(playTime);
    }
};
} // namespace capt
