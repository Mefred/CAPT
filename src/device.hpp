#pragma once
#include "capt/live.hpp"
#include <dlfcn.h>
#include <iostream>
#include <thread>
namespace capt {
// SDL2 public audio ABI, loaded only by the optional Linux device command.
struct DeviceSpec {
    int freq = rate;
    uint16_t format = 0x8120;
    uint8_t channels = 1, silence = 0;
    uint16_t samples = 128, pad = 0;
    uint32_t size = 0;
    void (*callback)(void *, uint8_t *, int) = nullptr;
    void *user = nullptr;
};
inline void devices(Live &engine, int seconds) {
    void *lib = dlopen("libSDL2-2.0.so.0", RTLD_NOW);
    check(lib, "live requires SDL2");
    auto symbol = [&](const char *s) {
        void *f = dlsym(lib, s);
        check(f, "missing SDL2 symbol");
        return f;
    };
    auto init = (int (*)(unsigned))symbol("SDL_Init");
    auto open = (unsigned (*)(const char *, int, const DeviceSpec *, DeviceSpec *, int))symbol(
        "SDL_OpenAudioDevice");
    auto pause = (void (*)(unsigned, int))symbol("SDL_PauseAudioDevice");
    auto close = (void (*)(unsigned))symbol("SDL_CloseAudioDevice");
    auto error = (const char *(*)())symbol("SDL_GetError");
    auto quit = (void (*)())symbol("SDL_Quit");
    // Stop callbacks on every exit, including validation or device failures.
    struct Session {
        void *lib;
        void (*closeDevice)(unsigned);
        void (*quitAudio)();
        unsigned in = 0, out = 0;
        ~Session() {
            if (in)
                closeDevice(in);
            if (out)
                closeDevice(out);
            quitAudio();
            dlclose(lib);
        }
    } session{lib, close, quit};
    if (init(16))
        throw std::runtime_error(error());
    DeviceSpec spec;
    spec.user = &engine;
    spec.callback = [](void *v, uint8_t *x, int n) {
        static_cast<Live *>(v)->capture(reinterpret_cast<float *>(x), n / 4);
    };
    unsigned in = session.in = open(nullptr, 1, &spec, nullptr, 0);
    if (!in)
        throw std::runtime_error(error());
    spec.callback = [](void *v, uint8_t *x, int n) {
        static_cast<Live *>(v)->playback(reinterpret_cast<float *>(x), n / 4);
    };
    unsigned out = session.out = open(nullptr, 0, &spec, nullptr, 0);
    if (!out)
        throw std::runtime_error(error());
    auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    pause(out, 0);
    pause(in, 0);
    while (std::chrono::steady_clock::now() < until)
        if (!engine.work())
            std::this_thread::sleep_for(std::chrono::microseconds(80));
    pause(in, 1);
    engine.finish();
    while (!engine.done())
        engine.work();
    auto limit = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    while (!engine.playbackComplete() && std::chrono::steady_clock::now() < limit)
        std::this_thread::sleep_for(std::chrono::microseconds(250));
    pause(out, 1);
    check(engine.playbackComplete(), "playback device stalled while draining");
    std::cerr << "hops " << engine.processed << " underflow_samples " << engine.underflows
              << " input_overruns " << engine.overruns << " late_blocks " << engine.late << " degraded "
              << engine.degraded << " drops " << engine.drops << " predicted_misses " << engine.misses
              << " max_age_samples " << engine.maxAge << " clock_corrections " << engine.corrections
              << " resyncs " << engine.resyncs << "\n";
}
} // namespace capt
