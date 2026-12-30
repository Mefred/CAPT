#include "capt/live.hpp"
#include <iostream>
#include <sstream>
using namespace capt;
#define REQUIRE(x) check(bool(x), #x)
template <class F> void rejects(F fn) {
    bool threw = false;
    try {
        fn();
    } catch (const std::exception &) {
        threw = true;
    }
    REQUIRE(threw);
}
void wire() {
    for (int i = 0; i < 256; i++) {
        Packet p;
        p.put(i, 1, 1);
        for (int j = 0; j < 256; j++)
            REQUIRE(p.get(j, 1) == unsigned(i == j));
    }
    for (auto [b, step] : {std::pair(16, 4), {8, 2}, {6, 2}}) {
        int end = maximum(b), prev = -end, levels = 0;
        for (int v = -end; v <= end; v++) {
            auto reduce = [&](int x) { return shrink(shrink(x, b, b - step), b - step, b - 2 * step); };
            int k = reduce(v);
            REQUIRE(k >= prev && k == -reduce(-v));
            if (k != prev)
                levels++;
            prev = k;
        }
        REQUIRE(levels == 2 * maximum(b - 2 * step) + 1);
    }
    for (int i = 0; i < 120; i++)
        REQUIRE(abs(position(timing(i)) - i) <= 6);
    Control a;
    a.flags = Seal | Deferred;
    a.place = 4;
    a.q[6] = -.8f;
    a.e[2] = .9f;
    a.u = .5f;
    auto b = a;
    b.place = 9;
    b.q[6] = .85f;
    b.e[2] = 0;
    b.u = 0;
    REQUIRE(encode(a) == encode(b));
    auto p = encode(a);
    p.put(24, 8, 128);
    rejects([&] { decode(p, Fidelity); });
    p = encode({});
    p.put(226, 1, 1);
    rejects([&] { decode(p, Fidelity); });
    a.q[2] = NAN;
    rejects([&] { encode(a); });
    a = {};
    a.flags = Release | Voice;
    a.counter = 255;
    a.offset = 15;
    a.tag = Speech;
    a.regime = 1;
    a.e[5] = 1;
    a.pitch = -.001f;
    for (auto m : {Fidelity, Balanced, Strong}) {
        auto d = decode(project(encode(a), Fidelity, m), m);
        REQUIRE(d.e[5] == 1 && d.counter == 255 && d.offset == 15 && d.q == Q{});
        REQUIRE((d.u < 0) == (m == Strong));
    }
    auto full = encode(a);
    REQUIRE(project(full, Fidelity, Strong) ==
            project(project(full, Fidelity, Balanced), Balanced, Strong));
    rejects([&] { project(full, Strong, Fidelity); });
    Profile v;
    Renderer r(v);
    r.render(full, Fidelity);
    rejects([&] { r.render(full, Fidelity); });
    a.counter = 0;
    r.render(encode(a), Fidelity);
    REQUIRE(r.releases == 2);
    a.counter = 2;
    rejects([&] { r.render(encode(a), Fidelity); });
    Control reset;
    reset.flags = Unknown;
    reset.gap = true;
    r.render(encode(reset), Fidelity);
    r.render(encode(a), Fidelity);
}
void tube_controls() {
    for (unsigned f : {unsigned(Tube), unsigned(Tube | Seal), unsigned(Tube | Quiet),
                       unsigned(Tube | Unknown), unsigned(32768 | Vowel)}) {
        Control c;
        c.flags = f;
        rejects([&] { encode(c); });
    }
    Control all;
    all.flags = Tube | Air;
    all.q.fill(.8f);
    auto balanced = project(encode(all), Fidelity, Balanced);
    auto strong = project(balanced, Balanced, Strong);
    auto coarse = decode(strong, Strong);
    for (int i = 0; i < 16; ++i) {
        REQUIRE(decode(balanced, Balanced).q[i] > .7f);
        if ((i >= 6 && i <= 8) || i == 12 || i >= 14) {
            REQUIRE(coarse.q[i] == 0);
            auto invalid = strong;
            invalid.put(24 + i * 8, 8, 128);
            rejects([&] { decode(invalid, Strong); });
        } else {
            REQUIRE(coarse.q[i] > .7f);
        }
    }
    for (int n : {19, 23, 24, 30}) {
        Anatomy anatomy{n};
        Q q;
        for (float sign : {-1.f, 1.f}) {
            q.fill(sign);
            auto s = oral.shape(q, Nose | Side, anatomy);
            for (int i = 0; i < n; ++i)
                REQUIRE(s.area[i] >= .035f && s.area[i] <= 12);
        }
    }

    // The relative pitch control survives weak hops and recovers after
    // an octave error. The speaker's absolute Hz never enter this field.
    for (float hz : {90.f, 135.f, 220.f, 310.f}) {
        Articulation state;
        Observer source;
        for (int i = 0; i < 600; i++)
            source.low[i] = .2f * sinf(2 * pi * hz * i / 12000);
        auto end = source.low.data() + 600;
        REQUIRE(std::abs(state.period(end).f / hz - 1) < .015f);
        Control c;
        c.flags = Vowel;
        state.track(c, end, 0, -6, true);
        REQUIRE(c.tag == Speech && std::abs(c.pitch) < .001f);
        state.fundamental = 2 * hz;
        state.track(c, end, 0, -6, true);
        REQUIRE(std::abs(state.fundamental / hz - 1) < .015f);
        source.low = {};
        state.track(c, end, 0, -6, true);
        REQUIRE(c.tag == Speech);
        for (int i = 0; i < 4; i++)
            state.track(c, end, 0, -6, true);
        REQUIRE(c.tag == Unvoiced && !(c.flags & Voice));
    }
    // A full-scale reference must not pin softer syllables to maximum.
    Observer input;
    Articulation state;
    std::array<Observation, lag + 1> obs{};
    Control vowel;
    vowel.flags = Vowel;
    auto level = [&](float amplitude) {
        for (int k = 0; k < 16; k++) {
            Block x;
            for (int i = 0; i < H; ++i)
                x[i] = amplitude * sinf(2 * pi * 200 * (k * H + i) / rate);
            for (int i = lag; i; i--)
                obs[i] = obs[i - 1];
            obs[0] = input.push(x);
        }
        state.refine(vowel, input, obs, lag, false, true);
        REQUIRE((vowel.flags & Tube) && vowel.tag == Speech);
        return vowel.q[11];
    };
    float loud = level(.4f), soft = level(.04f);
    REQUIRE(loud - soft > .75f && loud - soft < .9f);
    Profile target;
    Renderer renderer(target);
    auto packet = encode(vowel);
    for (int i = 0; i < 20; ++i)
        renderer.render(packet, Fidelity);
    REQUIRE(renderer.energy() > 0);
    Control gap;
    gap.flags = Unknown;
    gap.gap = true;
    REQUIRE(renderer.render(encode(gap), Fidelity) == Block{});
    REQUIRE(renderer.energy() == 0);
    Control event;
    event.flags = Release | Tube;
    event.place = 4;
    event.offset = 4;
    rejects([&] { renderer.render(encode(event), Fidelity, 30); });
    renderer.render(encode(event), Fidelity, 31);
    REQUIRE(renderer.releases == 1);
    rejects([&] { renderer.render(encode(event), Fidelity); });
}
void drive_levels() {
    Articulation a;
    Observation o;
    o.pitch = {160, .94f};
    // A very quiet but correlated lead-in used to put the first
    // syllable at the peak even when it was more than 15 dB below it.
    for (int i = 0; i < 8; ++i)
        a.relativeLevel(-56, o);
    REQUIRE(a.relativeLevel(-32, o) < -17);
    REQUIRE(a.softHops == 0);
    for (int i = 0; i < 80; ++i) {
        float before = a.peak;
        a.relativeLevel(-48, o);
        REQUIRE(before - a.peak < .51f);
    }
    REQUIRE(a.peak >= -37 && a.peak < -35);
    float before = a.peak;
    o.clipped = true;
    REQUIRE(a.relativeLevel(-3, o) == 0);
    REQUIRE(a.peak == before);
    o.clipped = false;
    a.registerSample(st(160));
    for (int i = 0; i < 80; ++i)
        a.relativeLevel(-52, o);
    REQUIRE(before - a.peak < .25f);

    // Compare the ring against a direct average through wraps, changes
    // in period, unvoiced intervals and a one-sample final block.
    DrivePower meter;
    std::vector<float> history;
    float mean = .08f;
    for (int hop = 0; hop < 40; ++hop) {
        bool voiced = hop % 4 != 1;
        float freq = hop % 3 == 0 ? 50 : hop % 3 == 1 ? 175 : 1200;
        int n = hop == 39 ? 1 : H;
        Block x{};
        for (int i = 0; i < n; ++i) {
            x[i] = .3f * sinf(.04f * (hop * H + i));
            history.push_back(sq(x[i]));
        }
        auto recent = [&](int length) {
            length = std::min(length, int(history.size()));
            float power = 0;
            for (int i = 1; i <= length; ++i)
                power += history[history.size() - i];
            return power / length;
        };
        float power = recent(n);
        if (voiced)
            power = .5f * (power + recent(std::max(H, int(rate / freq))));
        mean += (power > mean ? .75f : .6f) * (power - mean);
        REQUIRE(std::abs(meter.update(x, n, freq, voiced) - mean) < 1e-6f);
    }
}
void target_phonation() {
    SpeechContour low, high;
    for (int i = 0; i < 1600; ++i) {
        float a = low.offset(.75f, 2), b = high.offset(.75f, 4);
        REQUIRE(a > 0 && b > a && b < 8);
    }
    REQUIRE(high.count == 560);
    Profile p;
    p.phonation.confidence = 1;
    p.phonation.span = 4;
    p.phonation.fundamental = .55f;
    p.phonation.pulse = analytical(.64f);
    Profile plain;
    Control c;
    c.flags = Tube | Vowel | Voice;
    c.regime = 1;
    c.tag = Speech;
    c.pitch = .5f;
    c.q[9] = c.q[11] = 1;
    c.q[10] = -1;
    Renderer a(p, 19), b(p, 19), fallback(plain, 19);
    auto packet = encode(c);
    bool different = false;
    for (int i = 0; i < 60; ++i) {
        auto x = a.render(packet, Fidelity);
        REQUIRE(x == b.render(packet, Fidelity));
        different |= x != fallback.render(packet, Fidelity);
    }
    REQUIRE(different);
    // Melody bypasses the spoken-register mapping. Changing only the
    // speech span must leave the whole sung output unchanged.
    Profile wide = p;
    wide.phonation.span = 7;
    Renderer normal(p, 54), other(wide, 54);
    c.tag = Melody;
    c.pitch = 7;
    for (int i = 0; i < 40; ++i)
        REQUIRE(normal.render(encode(c), Fidelity) == other.render(encode(c), Fidelity));
}
void timbre_controls() {
    Articulation a;
    for (int i = 0; i < 2; ++i)
        a.registerSample(st(320));
    // Check on actual eight-hop refresh boundaries. After a 5 ms
    // glitch, allow one semitone at 40 ms and 15 cents at 300 ms.
    for (int i = 2; i < 120; ++i) {
        a.registerSample(st(135));
        if (i + 1 == 16)
            REQUIRE(std::abs(a.center - st(135)) < 1);
    }
    REQUIRE(std::abs(a.center - st(135)) < .15f);
    for (int i = 0; i < 1200; ++i)
        a.registerSample(st(170));
    REQUIRE(a.learned == 480 && std::abs(a.center - st(170)) < .01f);
    Observation noise;
    noise.center = 2600;
    noise.spread = 900;
    noise.zcr = .11f;
    Control c;
    c.flags = Tube | Vowel | Air;
    a.refineFricative(c, noise, -14);
    a.refineFricative(c, noise, -14);
    REQUIRE(!(c.flags & Fric));
    a.refineFricative(c, noise, -14);
    REQUIRE((c.flags & Fric) && c.place == 7 && c.q[10] > 0);
    c.flags = Tube | Release;
    c.place = 6;
    c.offset = 9;
    c.counter = 14;
    auto before = encode(c);
    a.refineFricative(c, noise, -14);
    REQUIRE(before == encode(c));

    // Seven distinct activations survive both routes to Strong. Old
    // packets carrying intermediate values must still be playable.
    c = {};
    c.flags = Tube | Air;
    int levels = 0;
    float last = -2;
    for (int k = -127; k <= 127; ++k) {
        c.q[0] = k / 127.f;
        auto fine = encode(c);
        auto b = project(fine, Fidelity, Balanced);
        auto strong = project(fine, Fidelity, Strong);
        REQUIRE(strong == project(b, Balanced, Strong));
        auto value = decode(strong, Strong).q[0];
        REQUIRE(value >= last);
        levels += value != last;
        last = value;
        strong.put(24, 8, 8 << 4);
        REQUIRE(decode(strong, Strong).q[0] > 0);
    }
    REQUIRE(levels == 7);
}
void replay_properties(bool tube) {
    Profile p;
    Renderer r1(p, 42), r2(p, 42);
    Random rng{732};
    for (int j = 0; j < 800; j++) {
        Control c;
        c.flags = Vowel | Voice;
        if (tube)
            c.flags |= Tube;
        c.place = 2;
        c.regime = 1;
        c.tag = Melody;
        c.pitch = rng.noise() * 48;
        c.u = std::abs(rng.noise());
        for (float &v : c.q)
            v = rng.noise();
        for (float &v : c.e)
            v = rng.noise();
        if (j % 7 == 0) {
            c.flags = Deferred | Seal;
            c.place = 4;
            c.regime = 0;
            c.tag = 0;
        }
        auto fine = encode(c);
        auto intermediate = project(fine, Fidelity, Balanced);
        auto strong = project(fine, Fidelity, Strong);
        REQUIRE(strong == project(intermediate, Balanced, Strong));
        auto mode = Mode(j % 3);
        auto packet = project(fine, Fidelity, mode);
        if (c.flags & Deferred) {
            c.q = {};
            c.e = {};
            c.place = 9;
            c.u = 0;
        }
        auto out = r1.render(packet, mode);
        REQUIRE(out == r2.render(project(encode(c), Fidelity, mode), mode));
        for (float v : out)
            REQUIRE(std::isfinite(v) && std::abs(v) <= 1);
    }
    REQUIRE(r1.rangeClamps > 0);
    auto cycle = analytical(.64f);
    for (int band = 0; band < 9; band++) {
        auto spec = fastFFT.power(cycle.table[band].data(), 256);
        for (int k = harmonics[band] + 1; k <= 128; k++)
            REQUIRE(spec[k] < 1e-5f);
    }
}
void search() {
    std::array<Path, 17> pool{};
    for (int i = 0; i <= 16; i++) {
        pool[i].total = .001f * i;
        auto &s = pool[i].trace[0];
        s.flags = Seal;
        s.place = i == 16 ? 9 : 4;
    }
    Counters stats;
    select(pool.data(), 17, 16, true, stats);
    for (int i = 0; i < 16; i++)
        if (pool[i].trace[0].place == 4)
            pool[i].total++;
    select(pool.data(), 16, 16, true, stats);
    REQUIRE(pool[0].trace[0].place == 9);
    for (int age = 1; age <= lag; ++age) {
        pool = {};
        for (int i = 0; i <= 16; ++i) {
            pool[i].total = .001f * i;
            auto &s = pool[i].trace[age];
            s.flags = Release;
            s.place = i == 16 ? 9 : 4;
        }
        select(pool.data(), 17, 16, true, stats, age);
        REQUIRE(pool[15].trace[age].place == 9);
        select(pool.data(), 17, 16, true, stats, age - 1);
        REQUIRE(pool[15].trace[age].place == 4);
    }
    std::array<unsigned char, 11> age{};
    float d = 0;
    for (int i = 0; i < 10000; i++)
        d += duration(age, Fric);
    REQUIRE(d <= .101f && age[3] == 255);
    Atlas a;
    a.build(128);
    Bands observed{};
    REQUIRE(supportedBands(observed) == 32);
    std::fill(observed.begin() + 22, observed.end(), -52);
    REQUIRE(supportedBands(observed) == 22);
    Bands model{};
    std::fill(model.begin() + 22, model.end(), 18);
    for (float &v : observed)
        v += 12.f;
    REQUIRE(Nuisance::score(observed, a.nodes[1], 24, 0, &model, 22) == 0);
    REQUIRE(Nuisance::score(observed, a.nodes[1], 24, 0, &model, 32) > 0);
    ShortEnvelope missing{}, signal{};
    missing.power.back() = 25;
    REQUIRE(missing.compare(signal, 22) == 0 && missing.compare(signal, 32) > 0);
    // A lookup must agree with a fresh, long impulse at every supported length.
    for (int id : {1, 9, 10, 11, 23, 27}) {
        const auto &node = a.nodes[id];
        for (size_t j = 0; j < lengths.size(); ++j)
            REQUIRE(node.cache[j] == predict(node.q, node.flags, lengths[j]));
    }
    for (float location : {.28f, .61f, .8f, .86f, .93f, .98f}) {
        Jet filter(location);
        JetState z;
        float power = 0;
        for (int n = 0; n < 2 * Jet::taps; n++)
            power += sq(z.step(n == 0, filter));
        REQUIRE(std::abs(power - 1) < 1e-5f);
    }
    REQUIRE(a.nodes[10].center > a.nodes[11].center + 1500);
    REQUIRE(a.nodes[9].spread > a.nodes[10].spread);
    Config cfg;
    cfg.refine = false;
    Analyzer analyzer(a, cfg);
    Emission e;
    Block x{};
    x.fill(.3f);
    for (int j = 0; j < 4; j++)
        REQUIRE(analyzer.push(x, e) == (j == 3));
    REQUIRE(e.represented == 0 && e.required == 479 && e.output == 720);
    for (int i = 0; i < 99; i++) {
        REQUIRE(analyzer.push({}, e));
        REQUIRE(analyzer.stats.tried <= 192);
        if (i >= 3)
            REQUIRE(decode(e.packet, cfg.mode).flags & Deferred);
    }
    for (int i = 0; i < 120; i++)
        x[i] = (i & 1) ? .2f : -.2f;
    for (int i = 0; i < 4; i++)
        analyzer.push(x, e);
    auto c = decode(e.packet, cfg.mode);
    REQUIRE((c.flags & Release) && c.place == 6);
    auto gap = analyzer.discontinuity(16000);
    REQUIRE(decode(gap.packet, cfg.mode).gap && !analyzer.depth());
    x.fill(NAN);
    analyzer.push(x, e, H, true);
    REQUIRE(analyzer.flush(e));
    REQUIRE(decode(e.packet, cfg.mode).flags == Unknown);
    REQUIRE(!analyzer.flush(e));
    Profile p;
    Live live(a, p, cfg, 1);
    REQUIRE(!live.work() && !live.done());
    float data[720]{};
    live.capture(data, 39);
    REQUIRE(!live.work());
    live.capture(data, 441);
    while (live.work()) {
    }
    REQUIRE(!live.done());
    live.playback(data, 97);
    live.playback(data, 623);
    live.capture(data, 19);
    live.finish();
    while (!live.done())
        live.work();
    REQUIRE(live.processed == 5);
    Live overloaded(a, p, cfg, 1);
    for (int i = 0; i < 8; i++)
        overloaded.capture(data, 720);
    overloaded.finish();
    while (!overloaded.done())
        overloaded.work();
    REQUIRE(overloaded.overruns && overloaded.drops);
}
void callback_contract() {
    Atlas atlas;
    atlas.build(96);
    Profile p;
    Config cfg;
    Live live(atlas, p, cfg, 37);
    Analyzer direct(atlas, cfg);
    Renderer synth(p, 37);
    Emission e;
    std::vector<float> want(6 * H, 0);
    auto append = [&] {
        auto pcm = synth.render(e.packet, cfg.mode, e.valid);
        want.insert(want.end(), pcm.begin(), pcm.begin() + e.valid);
    };
    for (int hop = 0; hop < 13; hop++) {
        Block x;
        for (int j = 0; j < H; j++)
            x[j] = .17f * sinf(2 * pi * 160 * (H * hop + j) / rate);
        int n = hop == 12 ? 31 : H;
        if (direct.push(x, e, n))
            append();
        live.capture(x.data(), 13);
        live.capture(x.data() + 13, n - 13);
        while (live.work()) {
        }
        REQUIRE(!live.done());
    }
    live.finish();
    while (!live.done())
        live.work();
    while (direct.flush(e))
        append();
    std::vector<float> actual(want.size() + 500, 1);
    int offset = 0;
    for (int n : {39, 64, 120, 300, 512}) {
        live.playback(actual.data() + offset, n);
        offset += n;
    }
    live.playback(actual.data() + offset, int(actual.size()) - offset);
    REQUIRE(live.playbackComplete() && !live.underflows && !live.late);
    REQUIRE(std::equal(want.begin(), want.end(), actual.begin()));
    REQUIRE(std::all_of(actual.begin() + want.size(), actual.end(), [](float v) { return v == 0; }));
}
void clock_contract() {
    Atlas a;
    a.build(64);
    Profile p;
    Block zero{}, out{};
    Live l(a, p, {}, 1);
    auto feed = [&] {
        l.capture(zero.data(), H);
        REQUIRE(l.work());
    };
    for (int i = 0; i < 12; ++i) {
        feed();
        l.playback(out.data(), H);
    }
    // Six callbacks arrive in a batch after a short pause in playback.
    // None of the queued blocks has actually missed the device timeline.
    for (int i = 0; i < 7; ++i)
        feed();
    for (int i = 0; i < 7; ++i)
        l.playback(out.data(), H);
    REQUIRE(!l.late && !l.drops && !l.resyncs && !l.underflows);
    for (int i = 0; i < 10; ++i)
        feed();
    l.playback(out.data(), H);
    REQUIRE(l.resyncs == 1 && l.late > 0);
    l.finish();
    while (!l.done())
        l.work();
    for (int i = 0; i < 32 && !l.playbackComplete(); ++i)
        l.playback(out.data(), H);
    REQUIRE(l.playbackComplete());
}
void physical() {
    Junction j;
    j.set(1, 3);
    REQUIRE(std::abs(j.r + .5f) < 1e-6f && std::abs(j.r * j.r + j.t * j.t - 1) < 1e-6);
    Guide w;
    w.configure(geometry({}, 0, {}));
    REQUIRE(w.j[maxOral + 1].r == -1 && w.j[maxOral + 1].t == 0);
    for (int port : {maxOral, maxOral + nasal}) {
        w.right[port] = .8f;
        w.left[port] = -.7f;
        w.left[port + 1] = .4f;
        w.tick(0);
        REQUIRE(w.right[port] == 0 && w.left[port] == 0);
        REQUIRE(w.right[port + 1] == .4f * w.tract.damping);
        w.right[port + 1] = 0;
    }
    REQUIRE(w.energy() == 0);
    // The last oral section can hold a large wave as a stop closes.
    // Gate only that outlet, with no discontinuous step in radiation.
    w.right[23] = 1;
    w.tick(0);
    for (int i = 0; i < H; ++i)
        REQUIRE(std::abs(w.tick(0, 23)) < .026f);
    w.right[9] = .4f;
    w.left[10] = .5f;
    w.tick(0, 10);
    REQUIRE(w.right[10] == .5f * w.tract.damping && w.left[9] == .4f * w.tract.damping);
    Random rnd{1};
    for (int i = 0; i < 10000; i++) {
        Q q;
        for (float &v : q)
            v = clip(rnd.noise());
        w.configure(geometry(q, (i % 4) * Nose, {}));
        w.right[i % 24] += .1f;
        float prev = w.energy();
        w.tick(0, i % 24);
        REQUIRE(w.energy() < prev * .987f);
    }
    Pressure p;
    float prev = 0;
    for (int i = 0; i < 6000; i++) {
        p.update(.00018f, 0, 0);
        REQUIRE(p.flow == 0 && p.pa >= prev);
        prev = p.pa;
    }
    REQUIRE(p.pa == 900);
    p.update(0, 0, 1);
    REQUIRE(p.pa < 900 && p.pa > 0);
    REQUIRE(p.vent() > 0 && p.vent() == 0);
    Vec<1024> ir;
    impulse(ir.data(), 1024, anchor(17).q, Seal, {});
    REQUIRE(ir == Vec<1024>{});
    auto q = anchor(17).q;
    q[8] = 1;
    impulse(ir.data(), 1024, q, Seal | Nose, {});
    REQUIRE(ir != Vec<1024>{});
    // Independent complex transmission-line recursion including both branch outlets.
    for (unsigned flags : {0u, unsigned(Nose), unsigned(Side), unsigned(Nose | Side)}) {
        q[9] = .62f;
        q[13] = 0;
        auto shape = geometry(q, flags, {});
        impulse(ir.data(), 1024, q, flags, {});
        using C = std::complex<double>;
        for (double freq : {120., 500., 1300., 2200., 4700.}) {
            C z = std::polar(1., -2 * std::numbers::pi * freq / rate), delay = .993 * z;
            C actual = 0;
            for (int i = 1023; i >= 0; i--)
                actual = actual * z + double(ir[i]);
            // Admittance/pressure and radiated transmission at the input of a section.
            auto line = [&](auto &&self, int start, int end, double weight) -> std::pair<C, C> {
                C y = 0, t = 0;
                for (int i = end - 1; i >= start; i--) {
                    double area = shape.area[i];
                    C refl;
                    if (i == end - 1) {
                        refl = -.83;
                        t = weight * sqrt(area) / delay;
                    } else {
                        if (i == 11 && (flags & Nose)) {
                            auto b = self(self, 32, 48, .63);
                            y += b.first;
                            t += b.second;
                        }
                        if (i == 15 && (flags & Side)) {
                            auto b = self(self, 48, 55, .5);
                            y += b.first;
                            t += b.second;
                        }
                        refl = (area - y) / (area + y);
                        t *= 1. + refl;
                    }
                    refl *= delay * delay;
                    y = area * (1. - refl) / (1. + refl);
                    t *= delay / (1. + refl);
                }
                return {y, t};
            };
            auto [y, t] = line(line, 0, 24, 1.);
            double area = shape.area[0];
            C r = (area - y) / (area + y);
            C prediction = z * t * (1. + r) / (sqrt(area) * (1. - .96 * r)) * (1. - z);
            if (abs(actual - prediction) > .003)
                std::cerr << flags << " " << freq << " " << actual << " " << prediction << "\n";
            REQUIRE(abs(actual - prediction) < .003);
        }
    }
}
void observations() {
    for (float f : {52.f, 93.8f, 171.f, 378.f, 831.f, 1475.f}) {
        for (int k = 0; k < 16; k++) {
            Observer obs;
            Block x;
            for (int h = 0; h < 4; ++h) {
                for (int i = 0; i < H; i++) {
                    float phase = (i + (h - 2) * H) * (h < 2 ? 158.f : f) / rate + k / 16.f;
                    x[i] = roundf(32768 * .2f * sinf(2 * pi * phase)) / 32768;
                }
                auto v = obs.push(x);
                if (h == 3) {
                    REQUIRE(v.tonal && v.pitchTime.begin == 2 * H && v.pitchTime.required == 4 * H - 1);
                    REQUIRE(std::abs(v.pitch.f / f - 1) < .01f);
                }
            }
        }
    }
    // Low and high transitions outside the single-tone model. The
    // estimator must settle from causal data at several starting phases.
    for (auto [a, b] : {std::pair(120, 200), {160, 250}, {180, 90}, {100, 175}}) {
        for (int k = 0; k < 16; k++) {
            Observer obs;
            Observation v;
            for (int h = -24; h < (b < 100 ? 10 : 6); h++) {
                Block x;
                for (int j = 0; j < H; j++) {
                    float phase = 2 * pi * ((h * H + j) * (h < 0 ? a : b) / float(rate) + k / 16.f);
                    x[j] =
                        .2f * sinf(phase) + .11f * sinf(2 * phase + .7f) + .065f * sinf(3 * phase - .4f);
                }
                v = obs.push(x);
            }
            REQUIRE(!v.tonal && std::abs(v.pitch.f / b - 1) < .03f);
        }
    }
    Vec<240> signal{};
    signal.fill(.2f);
    REQUIRE(!pureTone(signal.data()).f);
    for (int i = 0; i < 240; ++i)
        signal[i] = .2f * sinf(2 * pi * 4200 * i / rate);
    REQUIRE(!pureTone(signal.data()).f);
    for (int i = 0; i < 240; ++i)
        signal[i] = .2f * sinf(2 * pi * 132 * i / rate) + .06f * sinf(2 * pi * 264 * i / rate);
    REQUIRE(!pureTone(signal.data()).f);
    for (float f : {90, 120, 175, 250, 600, 1500}) {
        Observer o;
        Observation v;
        for (int i = 0; i < 30; i++) {
            Block x;
            for (int j = 0; j < H; j++)
                x[j] = .2f * sinf(2 * pi * f * (i * H + j) / rate);
            v = o.push(x);
        }
        REQUIRE(std::abs(v.pitch.f / f - 1) < .025f && v.pitch.r > .9f);
        REQUIRE(v.spectral.fresh && v.spectral.required == 3599 && v.spectral.begin == 2400);
        v = o.push({});
        REQUIRE(!v.pitch.f && !v.active);
    }
    Observer o;
    Block x;
    x.fill(1);
    REQUIRE(o.push(x).clipped);
    for (int i = 0; i < 3; i++)
        REQUIRE(o.push({}).clipped);
    REQUIRE(!o.push({}).clipped);
}
int main() try {
    wire();
    tube_controls();
    drive_levels();
    target_phonation();
    timbre_controls();
    replay_properties(false);
    replay_properties(true);
    search();
    callback_contract();
    clock_contract();
    physical();
    observations();
    std::cout << "CAPT core tests passed\n";
} catch (std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
}
