#include "capt/wav.hpp"
#include "device.hpp"
#include <filesystem>
#include <memory>
#include <sys/resource.h>

using namespace capt;
namespace {
constexpr auto help = R"(CAPT DSP 2.1
  capt atlas FILE [SIZE] [--geometry-only]
  capt analyze INPUT.wav OUT.capt [options]
  capt render INPUT.capt OUT.wav [--profile FILE]
  capt convert INPUT.wav OUT.wav [options]
  capt project INPUT.capt OUT.capt --mode balanced|strong
  capt inspect INPUT.capt
  capt live SECONDS [options]

Options:
  --atlas FILE   --profile FILE   --mode fidelity|balanced|strong
  --seed N       --sing           --tail-ms 0..1000    --trace PRIVATE.csv
  --decoder greedy|fixed|partial|diverse  --lag 0..3
  --classic --no-adapt --no-refine --reference --discrete --no-primitives --no-dynamics
  --no-micro --no-residuals --glottal-noise --formants --pure-primitives
)";
struct Options {
    Config cfg;
    RenderOptions render;
    Header header;
    std::string atlas, profile, trace;
    bool metric = true;
    std::vector<std::string> args;
    Options(int argc, char **argv) {
        for (int i = 2; i < argc; i++) {
            std::string s = argv[i];
            auto next = [&]() {
                check(i + 1 < argc, "missing argument");
                return std::string(argv[++i]);
            };
            if (s == "--atlas")
                atlas = next();
            else if (s == "--profile")
                profile = next();
            else if (s == "--trace")
                trace = next();
            else if (s == "--mode") {
                auto m = next();
                cfg.mode = m == "fidelity"   ? Fidelity
                           : m == "balanced" ? Balanced
                           : m == "strong"   ? Strong
                                             : throw std::runtime_error("unknown privacy mode");
            } else if (s == "--decoder") {
                auto d = next();
                check(d == "greedy" || d == "fixed" || d == "partial" || d == "diverse",
                      "invalid decoder");
                cfg.width = d == "greedy" ? 1 : beam;
                cfg.defer = d == "partial" || d == "diverse";
                cfg.diverse = d == "diverse";
            } else if (s == "--seed") {
                auto n = std::stoull(next());
                check(n && n <= UINT32_MAX, "invalid seed");
                header.seed = n;
            } else if (s == "--tail-ms") {
                int n = std::stoi(next());
                check(n >= 0 && n <= 1000, "invalid tail");
                header.tail = n * 48;
            } else if (s == "--lag")
                cfg.delay = std::stoi(next());
            else if (s == "--sing")
                cfg.singing = true;
            else if (s == "--classic")
                cfg.classic = true;
            else if (s == "--no-adapt")
                cfg.adapt = false;
            else if (s == "--reference")
                cfg.reference = true;
            else if (s == "--pure-primitives")
                render.pure = true;
            else if (s == "--no-refine")
                cfg.refine = false;
            else if (s == "--discrete")
                cfg.continuous = false;
            else if (s == "--geometry-only")
                metric = false;
            else if (s == "--no-primitives")
                render.primitives = false;
            else if (s == "--no-dynamics")
                render.dynamics = false;
            else if (s == "--formants")
                render.scattering = false;
            else if (s == "--no-micro")
                render.micro = false;
            else if (s == "--no-residuals")
                render.residuals = false;
            else if (s == "--glottal-noise")
                render.distributed = false;
            else if (s.starts_with("--"))
                throw std::runtime_error("unknown option " + s);
            else
                args.push_back(s);
        }
        check(!cfg.reference || cfg.refine, "conflicting refinement options");
        check(!render.pure || render.primitives, "conflicting excitation options");
        header.mode = cfg.mode;
    }
};
void different(const std::string &a, const std::string &b) {
    if (a.empty() || b.empty())
        return;
    namespace fs = std::filesystem;
    check(fs::weakly_canonical(a) != fs::weakly_canonical(b) &&
              !(fs::exists(a) && fs::exists(b) && fs::equivalent(a, b)),
          "conflicting input/output paths");
}
void decay(Renderer &r, Writer &w, Header h) {
    auto silence = project(encode({}), Fidelity, h.mode);
    for (int n = h.tail; n > 0; n -= H)
        w.write(r.render(silence, h.mode, std::min(n, H)), std::min(n, H));
    w.out.close();
    check(bool(w.out), "cannot finish output WAV");
    std::cerr << "releases " << r.releases << " pitch_range_clamps " << r.rangeClamps << "\n";
}
void inspect(Control c, unsigned t) {
    std::cout << t << ',' << c.flags << ',' << c.place << ',' << c.regime << ',' << c.tag << ','
              << c.pitch << ',' << c.counter << ',' << c.offset << ',' << c.u;
    for (float v : c.q)
        std::cout << ',' << v;
    for (float v : c.e)
        std::cout << ',' << v;
    std::cout << ',' << c.phrase << ',' << c.gap << ',' << c.recovery << ',' << c.end << '\n';
}
struct Timings {
    std::vector<double> times;
    void report() {
        std::sort(times.begin(), times.end());
        auto n = times.size();
        double mean = std::accumulate(times.begin(), times.end(), 0.) / n;
        rusage mem{};
        getrusage(RUSAGE_SELF, &mem);
        std::cerr << "hops " << n << " mean_us " << mean << " median_us " << times[n / 2] << " p99_us "
                  << times[n * 99 / 100] << " p999_us " << times[n * 999 / 1000] << " max_us "
                  << times.back() << " RTF " << mean / 2500 << " over_2500us "
                  << times.end() - std::upper_bound(times.begin(), times.end(), 2500.) << " peak_KiB "
                  << mem.ru_maxrss << "\n";
    }
};
} // namespace
int main(int argc, char **argv) try {
    if (argc < 2 || std::string(argv[1]) == "--help") {
        std::cout << help;
        return 0;
    }
    std::string cmd = argv[1];
    Options opt(argc, argv);
    auto &arg = opt.args;
    Atlas a;
    if (cmd == "atlas") {
        check(arg.size() == 1 || arg.size() == 2, help);
        a.build(arg.size() == 1 ? 32768 : std::stoi(arg[1]), opt.metric);
        std::ofstream file(arg[0], std::ios::binary);
        a.save(file);
        file.close();
        check(bool(file), "cannot write atlas");
        return 0;
    }
    check(arg.size() == size_t(cmd == "live" || cmd == "inspect" ? 1 : 2), help);
    if (arg.size() == 2) {
        for (auto &v : {arg[0], opt.profile, opt.atlas, opt.trace})
            different(v, arg[1]);
        for (auto &v : {arg[0], opt.profile, opt.atlas})
            different(v, opt.trace);
    }
    Profile p;
    if (!opt.profile.empty()) {
        std::ifstream profile(opt.profile);
        p.load(profile);
    }
    if (cmd == "render" || cmd == "project" || cmd == "inspect") {
        std::ifstream file(arg[0], std::ios::binary);
        Reader in(file);
        Header h = in.header;
        if (cmd == "project") {
            check(opt.cfg.mode >= h.mode, "cannot restore discarded bits");
            std::ofstream out(arg[1], std::ios::binary);
            h.mode = opt.cfg.mode;
            h.write(out);
            for (unsigned i = 0; i < h.frames; i++)
                record(out, i, project(in.read(), in.header.mode, h.mode));
            out.close();
            check(bool(out), "projection write failed");
        } else if (cmd == "inspect") {
            std::cout << "hop,flags,place,regime,tag,pitch,counter,offset,u";
            for (int i = 0; i < 16; i++)
                std::cout << ",q" << i;
            for (int i = 0; i < 6; i++)
                std::cout << ",e" << i;
            std::cout << ",phrase,gap,recovery,end\n";
            for (unsigned i = 0; i < h.frames; i++)
                inspect(decode(in.read(), h.mode), i);
        } else {
            Renderer r(p, h.seed, opt.render);
            Writer w(arg[1], uint64_t(h.frames - 1) * H + h.last + h.tail);
            for (unsigned i = 0; i < h.frames; i++) {
                int n = i + 1 == h.frames ? h.last : H;
                w.write(r.render(in.read(), h.mode, n), n);
            }
            decay(r, w, h);
        }
        return 0;
    }
    check(cmd == "analyze" || cmd == "convert" || cmd == "live", help);
    if (opt.atlas.empty())
        a.build(512, opt.metric);
    else {
        std::ifstream atlas(opt.atlas, std::ios::binary);
        a.load(atlas);
    }
    Header h = opt.header;
    if (cmd == "live") {
        check(!opt.cfg.reference, "dense reference is offline only");
        auto engine = std::make_unique<Live>(a, p, opt.cfg, h.seed, opt.render);
        int duration = std::stoi(arg[0]);
        check(duration > 0, "expected duration in seconds");
        devices(*engine, duration);
        return 0;
    }
    Wav source(arg[0]);
    h.frames = (source.count - 1) / H + 1;
    h.last = (source.count - 1) % H + 1;
    Analyzer analyzer(a, opt.cfg);
    std::ofstream packets, log;
    std::unique_ptr<Writer> w;
    std::unique_ptr<Renderer> renderer;
    if (cmd == "convert") {
        renderer = std::make_unique<Renderer>(p, h.seed, opt.render);
        w = std::make_unique<Writer>(arg[1], uint64_t(source.count) + h.tail);
    } else {
        packets.open(arg[1], std::ios::binary);
        h.write(packets);
        check(bool(packets), "cannot open output");
    }
    if (!opt.trace.empty()) {
        log.open(opt.trace);
        check(bool(log), "cannot open trace");
        log << "represented,required,output,warm,clipped,degraded,uncertain,attempts,accepted,rejected,"
               "duplicates,refined,quota_losses,length,tilt,state,proposed,screened,retained,proposed_"
               "events,screened_events,retained_events\n";
    }
    unsigned emitted = 0;
    auto send = [&](Emission e) {
        if (++emitted == h.frames)
            e.packet.put(221, 1, 1);
        if (renderer)
            w->write(renderer->render(e.packet, h.mode, e.valid), e.valid);
        else
            record(packets, emitted - 1, e.packet);
        if (log.is_open()) {
            auto &d = e.stats;
            log << e.represented << ',' << e.required << ',' << e.output << ',' << e.warm << ','
                << e.clipped << ',' << e.degraded << ',' << e.uncertain << ',' << d.tried << ','
                << d.accepted << ',' << d.rejected << ',' << d.duplicates << ',' << d.refined << ','
                << d.lost << ',' << analyzer.nuisance.length << ',' << analyzer.nuisance.tilt << ','
                << int(e.state) << ',' << d.proposed << ',' << d.screened << ',' << d.retained << ','
                << d.proposedEvents << ',' << d.screenedEvents << ',' << d.retainedEvents << '\n';
        }
    };
    using Clock = std::chrono::steady_clock;
    Timings timing;
    timing.times.reserve(h.frames);
    Emission e;
    for (unsigned i = 0; i < h.frames; i++) {
        int n = i + 1 == h.frames ? h.last : H;
        auto start = Clock::now();
        if (analyzer.push(source.read(n), e, n))
            send(e);
        if (i + 1 == h.frames)
            while (analyzer.flush(e))
                send(e);
        timing.times.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
    }
    check(emitted == h.frames, "incomplete stream");
    if (renderer)
        decay(*renderer, *w, h);
    else {
        packets.close();
        check(bool(packets), "packet write failed");
    }
    if (log.is_open()) {
        log.close();
        check(bool(log), "trace write failed");
    }
    timing.report();
    return 0;
} catch (const std::exception &e) {
    std::cerr << "capt: " << e.what() << "\n";
    return 1;
}
