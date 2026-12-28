#include "capt/live.hpp"
#include "capt/wav.hpp"
#include <iostream>
#include <sys/resource.h>
using namespace capt;
int main(int argc, char **argv) try {
    check(argc >= 4, "usage: stress ATLAS WAV SECONDS [PROFILE]");
    std::ifstream file(argv[1], std::ios::binary);
    Atlas a;
    a.load(file);
    Profile p;
    if (argc > 4) {
        std::ifstream v(argv[4]);
        p.load(v);
    }
    Wav wav(argv[2]);
    std::vector<Block> data;
    for (uint64_t i = 0; i < wav.count; i += H)
        data.push_back(wav.read(std::min<uint64_t>(H, wav.count - i)));
    using Clock = std::chrono::steady_clock;
    int seconds = std::stoi(argv[3]);
    check(seconds > 0 && seconds <= 86400, "invalid duration");
    size_t total = 400 * seconds;
    std::vector<double> stats(total);
    Live worker(a, p, {}, 137);
    float out[H];
    int sizes[] = {39, 79, 67, 120, 41, 111, 3, 58};
    double sum = 0;
    // Logical device clock. No sleeps, audio driver or scheduling guarantees.
    for (size_t i = 0; i < total; i++) {
        auto start = Clock::now();
        int n = sizes[i % 8];
        auto &b = data[i % data.size()];
        worker.capture(b.data(), n);
        worker.capture(b.data() + n, H - n);
        worker.work();
        worker.playback(out, H - n);
        worker.playback(out + H - n, n);
        for (float x : out)
            sum += x * x;
        stats[i] = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    }
    worker.finish();
    while (!worker.done())
        worker.work();
    for (int i = 0; i < 32 && !worker.playbackComplete(); i++)
        worker.playback(out, H);
    check(worker.playbackComplete(), "incomplete playback");
    std::sort(stats.begin(), stats.end());
    double mean = std::accumulate(stats.begin(), stats.end(), 0.) / total;
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    std::cout << "hops " << total << " mean_us " << mean << " median_us " << stats[total / 2]
              << " p99_us " << stats[total * 99 / 100] << " p999_us " << stats[total * 999 / 1000]
              << " max_us " << stats.back() << " RTF " << mean / 2500 << " over_2500us "
              << stats.end() - std::upper_bound(stats.begin(), stats.end(), 2500.) << " peak_KiB "
              << usage.ru_maxrss << " output_rms " << std::sqrt(sum / (total * H))
              << " underflow_samples " << worker.underflows << " late_blocks " << worker.late
              << " drops " << worker.drops << " degraded " << worker.degraded << " clock_corrections "
              << worker.corrections << " resyncs " << worker.resyncs << "\n";
} catch (std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
}
