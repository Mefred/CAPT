#pragma once
#include "articulation.hpp"
#include "packet.hpp"
#include "profile.hpp"
namespace capt {
struct RenderOptions {
    bool pure = false, primitives = true, dynamics = true, micro = true, distributed = true,
         residuals = true, scattering = true;
};
struct Pressure {
    float pa = 0, flow = 0;
    void update(float mean, float area, float bypass) {
        // Flow m^3/s, area cm^2, effective compliance m^3/Pa.
        float factor = .65e-4f * sqrtf(2 * pa / 1.204f);
        flow = std::min(area * factor, mean + pa * 2e-8f * rate);
        float out = flow + bypass * factor;
        pa = clip(pa + (mean - out) / (rate * 2e-8f), 0, 900);
    }
    float vent() {
        float v = pa;
        pa = 0;
        return v;
    }
};
// Parallel fixed-bandwidth resonators for the controlled filter ablation.
class FormantFilter {
    Vec<3> a{}, b{}, r{}, k{};
    float last = 0;

  public:
    void configure(const Q &q) {
        Vec<3> f{550 - 310 * q[1] + 140 * q[5], 1550 + 660 * q[0] - 220 * q[7],
                 2600 - 400 * q[7] - 280 * q[3]};
        for (int i = 0; i < 3; i++) {
            r[i] = expf(-pi * (95 + 35 * i) / rate);
            k[i] = 2 * r[i] * cosf(2 * pi * f[i] / rate);
        }
    }
    float tick(float x) {
        float out = 0;
        for (int i = 0; i < 3; i++) {
            float v = clip((1 - r[i]) * x + k[i] * a[i] - sq(r[i]) * b[i], -4, 4);
            b[i] = a[i];
            a[i] = v;
            out += v;
        }
        float y = out - last;
        last = out;
        return y;
    }
};
// Measure the radiated drive before gain. A single 2.5 ms block may
// contain only the closed part of a glottal cycle. On voiced segments
// include a full period of the target, bounded by 50 Hz and available
// history. No lookahead, source phase or dynamic allocation is needed.
struct DrivePower {
    Vec<1024> history{};
    unsigned cursor = 0, count = 0;
    float mean = .08f;
    float update(const Block &samples, int valid, float frequency, bool voiced) {
        float sum = 0;
        for (int i = 0; i < valid; ++i) {
            history[cursor] = sq(samples[i]);
            sum += history[cursor];
            cursor = (cursor + 1) % history.size();
        }
        count = std::min(unsigned(history.size()), count + valid);
        float power = sum / valid;
        if (voiced) {
            unsigned period = unsigned(clip(rate / frequency, H, rate / 50));
            unsigned window = std::min(count, period);
            for (unsigned i = valid; i < window; ++i)
                sum += history[(cursor + history.size() - 1 - i) % history.size()];
            power = .5f * (power + sum / window);
        }
        // Track attacks faster than decay to avoid amplifying the first
        // cycle after quiet or a large change in the tract response.
        mean += (power > mean ? .75f : .6f) * (power - mean);
        return mean;
    }
};
// Recenter normalized speech controls before mapping them to the
// target's robust pitch span. The initial prior prevents amplification
// of tiny changes in the first vowel. No input frequencies are needed.
struct SpeechContour {
    float center = 0, variance = 0;
    unsigned count = 0;
    float offset(float value, float span) {
        float weight = 1.f / (count + 81);
        float sample = clip(value, -1.5f, 1.5f);
        center += weight * (sample - center);
        variance += weight * (sq(sample - center) - variance);
        float spread = sqrtf(variance + .36f * 80 / (80 + count));
        count = std::min(count + 1, 560u);
        float deviation = (value - .8f * center) * .67f / std::lerp(.67f, clip(spread, .48f, .95f), .8f);
        float delta = span * deviation;
        // Keep a little of each excursion outside the ordinary register.
        return std::lerp(delta, 5.5f * tanhf(delta / 5.5f), .75f);
    }
};
class Renderer {
    const Profile &p;
    RenderOptions opt;
    Guide guide;
    Random rng;
    FormantFilter filter;
    int unknownSamples = 0;
    std::array<Pulse, 3> bases;
    int baseId = 0, oldBase = 0, nextBase = 0;
    float voicedGain = 0, previousFlow = 0;
    const Pulse *current = nullptr, *pending = nullptr, *old = nullptr;
    float phase = 0, cross = 1, jitter = 0, shimmer = 0, freq = 0, amplitude = 0, recover = 1;
    float breath1 = 0, breath2 = 0;
    JetState turbulence;
    float burstGain = 0, burstNoise = 0;
    int remaining = 0, burstIndex = 0, sealed = 0;
    unsigned sequence = 0;
    bool have = false, voicing = false;
    const Burst *burst = nullptr;
    Q posture{};
    Shape shape;
    Pressure pressure;
    SpeechContour contour;
    const Pulse *choose(const Control &c, float f, const Pulse &base) {
        const Pulse *best = nullptr;
        float min = 1e6;
        if (opt.primitives)
            for (auto &v : p.pulses[c.regime]) {
                float corr = similarity(v.table[0], base.table[0]);
                if (corr < -.45f)
                    continue;
                float join = current ? 2 - 2 * similarity(v.table[0], current->table[0]) : 0;
                float d = sq(log2f(f / v.freq)) + .2f * sq(c.e[3] - v.effort) + .15f * join +
                          .4f * (1 - v.quality);
                if (d < min) {
                    min = d;
                    best = &v;
                }
            }
        return best;
    }
    struct Mix {
        float beta = 0, gain = 1, asp = 0;
    };
    Mix blend(const Pulse *v, const Pulse &base, float f) const {
        if (!v)
            return {};
        float corr = similarity(v->table[0], base.table[0]);
        if (corr < -.45f)
            return {};
        float b = opt.pure ? 1 : v->quality * expf(-1.5f * sq(log2f(f / v->freq)));
        return {b, clip(1 / sqrtf(std::max(.01f, sq(b) + sq(1 - b) + 2 * b * (1 - b) * corr)), .5f, 2),
                b * v->aspiration};
    }
    void wrap(bool irregular, float support = 0) {
        if (opt.micro) {
            jitter = clip(.65f * jitter +
                              (p.jitter * (1 - .35f * support) + (irregular ? .04f : 0)) * rng.noise(),
                          -.12f, .12f);
            shimmer = clip(.6f * shimmer + p.shimmer * (1 - .35f * support) * rng.noise(), -.25f, .25f);
        }
        if (cross >= 1 && (pending != current || baseId != nextBase)) {
            oldBase = baseId;
            baseId = nextBase;
            old = current;
            current = pending;
            cross = 0;
        }
    }

    // Radiated glottal source. Integrate the closure impulse with a
    // fractional delay, so the return phase need not coincide with a sample.
    struct Carrier {
        float returnFlow = 0, remainder = 0, air = 0, periodic = 0, jet = 0;
        float dc = 0, a = 0, b = 0, c = 0, d = 0;
        DrivePower drive;
        float scale = 0, low = 0;
        float body = 0, mid = 0, level = 0, amount = 0;
        unsigned jetIndex = 0;
        JetState lip;
        float balance(float x, float warmth, float tilt) {
            body += .040f * (x - body);
            mid += .115f * (x - mid);
            return x + periodic * (warmth * body + tilt * (x - mid));
        }
        float tick(float step, float phase, float noise, float pulse, float breath, bool pure,
                   const Profile::Phonation &voice, int band, float support) {
            float impulse = remainder;
            remainder = 0;
            if (phase + step >= 1) {
                float fraction = (1 - phase) / step;
                impulse += (1 - fraction) / step;
                remainder = fraction / step;
            }
            returnFlow += .021f * (1 - impulse - returnFlow);
            air += .065f * (noise - air);
            float cycle = pure ? pulse : .78f * returnFlow + .26f * pulse;
            float aspiration = (1 - periodic + breath * .8f) * 5 * air;
            if (support > 0 && !pure) {
                // A target-only inverse-filtered cycle supplies the voiced
                // body. Keep the fractional closure for the upper harmonics.
                float amount = support * periodic;
                cycle = std::lerp(cycle, voice.pulse.sample(phase, band), .4f * amount * periodic);
                cycle -= amount * voice.fundamental * cosf(2 * pi * phase);
                // Modulate breath with glottal opening, peaking before closure.
                aspiration *= (1 - .2f * amount) * (1 - .5f * amount * sinf(2 * pi * phase));
            }
            return periodic * cycle + aspiration;
        }
        float outlet(float v) {
            dc += .008f * (v - dc);
            // Fourth-order low-pass at 5.7 kHz, unity gain at DC.
            float x = .0086087f * (v - dc);
            float y = x + a;
            a = 2 * x + .90259839f * y + b;
            b = x - .229158f * y;
            float z = y + c;
            c = 2 * y + 1.16580798f * z + d;
            d = y - .58759668f * z;
            return z;
        }
    } carrier;
    // A radiated noise component models turbulence at the teeth and
    // lips, outside the bandwidth of the oral inversion. Only the
    // target's calibrated jet and seeded noise generate this component.
    std::array<Jet, 5> outlets;
    float warmth = 0, tilt = 0, support = 0;
    bool tube = false;
    int silent = 0;
    // Local calibration entries use atlas coordinates. Convert only the
    // area's relative change within each place to the new shape basis.
    std::array<Vec<maxOral>, 17> adjustments{};
    void calibrate() {
        Vec<17> count{};
        for (auto &group : p.groups) {
            for (auto &e : group.entries) {
                Q adjusted{};
                for (int i = 0; i < 16; i++)
                    adjusted[i] = clip(e.q[i] + e.residual[i]);
                auto a = geometry(e.q, group.flags, p.tract);
                auto b = geometry(adjusted, group.flags, p.tract);
                for (int i = 0; i < p.tract.n; i++)
                    adjustments[group.place][i] += clip(logf(b.area[i] / a.area[i]), -.35f, .35f);
                count[group.place]++;
            }
        }
        for (int i = 0; i < 17; i++)
            for (float &v : adjustments[i])
                v = expf(.32f * v / std::max(1.f, count[i]));
    }

    Block articulate(const Control &control, float f, int valid) {
        Block out{}, direct{};
        bool active = control.flags & Tube, sounding = active && (control.flags & Voice);
        silent = active ? 0 : std::min(10, silent + 1);
        if (control.gap || silent == 10) {
            carrier = {};
            guide = Guide(p.tract);
            filter = {};
            turbulence = {};
            if (!control.gap && (control.flags & Seal)) {
                for (int i = 0; i < valid; i++)
                    pressure.update(.00018f, 0, 0);
            } else {
                pressure = {};
                sealed = 0;
            }
            remaining = 0;
            phase = freq = 0;
            cross = 1;
            current = old = pending = nullptr;
            return out;
        }
        if (!freq || (sounding && carrier.periodic < .01f))
            freq = f;
        if (!sounding)
            f = freq;
        pending = sounding ? choose(control, f, bases[0]) : nullptr;
        if (sounding && !pending && control.regime != 1) {
            auto modal = control;
            modal.regime = 1;
            pending = choose(modal, f, bases[0]);
        }
        nextBase = 0;
        if (!current && sounding && carrier.periodic < .01f)
            current = pending;
        float periodic = sounding ? .82f + .18f * control.q[9] : 0;
        float turbulenceGain = active ? .5f * (1 + control.q[10]) : 0;
        bool front = active && opt.distributed && (control.flags & Fric) && control.place >= 4 &&
                     control.place <= 7;
        unsigned index = front ? control.place - 3 : 0;
        float amount = front      ? .83f * turbulenceGain
                       : sounding ? p.timbre.air * (1 + .75f * support)
                                  : 0;
        float retained = sqrtf(1 - amount * amount);
        float emphasis = .15f * (p.effort - .7f) * control.e[0];
        float gain = active ? .65f * p.gain * expf(2.76f * (control.q[11] - 1) + emphasis) : 0;
        // The direct jet restores energy above the oral low-pass cutoff.
        // Limit the lift to front frication and ramp it with jet strength.
        if (front)
            gain *= 1 + .4f * turbulenceGain;
        float alpha = opt.dynamics ? clip(.010f / p.tau, .35f, 1) : 1;
        if (active)
            for (int j = 0; j < 16; j++)
                posture[j] += alpha * (control.q[j] - posture[j]);
        Shape target = oral.shape(posture, control.flags, p.tract), intermediate = shape;
        if (active && opt.residuals)
            for (int i = 0; i < p.tract.n; i++)
                target.area[i] = clip(target.area[i] * adjustments[control.place][i], .035f, 12);
        if (!opt.scattering)
            filter.configure(posture);
        if (control.flags & Seal)
            sealed = (control.flags & Deferred)
                         ? p.tract.n - 1
                         : int(roundf(clip((1 + control.q[13]) * .5f * p.tract.n, 1, p.tract.n - 1)));
        else if (!(control.flags & Release))
            sealed = 0;
        int releaseAt = (control.flags & Release) ? position(control.offset) : -1;
        Jet jetFilter(clip(.835f + .04f * (posture[13] - .6f), .78f, .87f));
        for (int i = 0; i < valid; i++) {
            float t = (i + 1.f) / valid;
            float w = t * t * (3 - 2 * t);
            for (int j = 0; j < ports; j++)
                intermediate.area[j] = std::lerp(shape.area[j], target.area[j], w);
            guide.configure(intermediate);
            if (i == releaseAt) {
                sealed = 0;
                releases++;
                burst =
                    opt.primitives && p.bursts[control.place].size ? &p.bursts[control.place] : nullptr;
                remaining = burst ? burst->size : 192;
                burstIndex = 0;
                burstGain = .05f + .2f * sqrtf(pressure.vent() / 900);
            }
            float loc = std::lerp(shape.constriction, target.constriction, w);
            if (releaseAt >= 0 && i >= releaseAt)
                loc = clip((1 + control.q[13]) * .5f * p.tract.n, 1, p.tract.n - 1);
            pressure.update(active || sealed ? .00018f : 0, sealed ? 0 : intermediate.area[int(loc)],
                            intermediate.area[maxOral] + intermediate.area[maxOral + nasal]);
            float fundamental = clip(std::lerp(freq, f, t) * (1 + jitter), p.low, p.high);
            int band = 0;
            while (band < 8 && harmonics[band] * fundamental > 21600)
                band++;
            auto sample = [&](const Pulse *v) { return (v ? v : &bases[0])->sample(phase, band); };
            float cycle = std::lerp(sample(old), sample(current), cross);
            float step = fundamental / rate;
            carrier.periodic += .009f * (periodic - carrier.periodic);
            carrier.jet += .018f * (turbulenceGain - carrier.jet);
            float source = carrier.tick(step, phase, rng.noise(), cycle, p.breath * 1.25f,
                                        opt.pure && current, p.phonation, band, support);
            cross = std::min(1.f, cross + step);
            phase += step;
            if (phase >= 1) {
                phase -= 1;
                wrap(control.tag == Irregular, support);
            }
            float white = rng.noise();
            float jet = 1.6f * carrier.jet * turbulence.step(white, jetFilter);
            auto &lip = carrier.lip;
            float radiated = lip.step(white, outlets[index]);
            float from = index == carrier.jetIndex ? radiated : lip.response(outlets[carrier.jetIndex]);
            direct[i] = std::lerp(carrier.amount * from, amount * radiated, w);
            if (!active)
                jet = 0;
            float external = 0;
            if (remaining > 0) {
                if (burst)
                    external = burstGain * burst->samples[burstIndex];
                else
                    jet += burstGain * expf(-burstIndex / 70.f) * rng.noise();
                burstIndex++;
                remaining--;
            }
            carrier.low += .4f * (source - carrier.low);
            source = active ? (.22f * source + .78f * carrier.low) * (1 + shimmer) : 0;
            if (opt.scattering) {
                guide.tick(source, sealed, jet, opt.distributed ? loc : 1);
                out[i] = carrier.balance(carrier.outlet(guide.last + external), warmth, tilt);
            } else
                out[i] = filter.tick(sealed ? 0 : source + jet) + external;
        }
        float power = carrier.drive.update(out, valid, f, sounding);
        // A floor prevents a silent tract from causing unbounded attack gain.
        float scale = gain * retained / sqrtf(.002f + power);
        for (int i = 0; i < valid; i++) {
            recover = std::min(1.f, recover + 1.f / (2 * H));
            float amp = std::lerp(carrier.scale, scale, (i + 1.f) / valid);
            float level = std::lerp(carrier.level, gain, (i + 1.f) / valid);
            out[i] = tanhf((out[i] * amp + level * direct[i]) * recover);
            check(std::isfinite(out[i]), "nonfinite acoustic output");
        }
        carrier.amount = amount;
        carrier.level = gain;
        carrier.jetIndex = index;
        carrier.scale = scale;
        shape = target;
        freq = f;
        return out;
    }

  public:
    unsigned releases = 0, rangeClamps = 0;
    Renderer(const Profile &target, unsigned seed = 1, RenderOptions options = {})
        : p(target), opt(options), guide(p.tract), rng{seed},
          bases{analytical(p.oq), analytical(p.oq - .11f), analytical(std::min(.95f, p.oq + .14f))},
          shape(geometry({}, 0, p.tract)) {
        check(seed, "zero seed");
        support = opt.primitives && !opt.pure ? p.phonation.confidence : 0;
        warmth = powf(10, p.timbre.body / 10) - 1;
        // The source filter already supplies part of the vowel roll-off.
        tilt = powf(10, .75f * (1 - .25f * support) * p.timbre.tilt / 20) - 1;
        outlets[0].design(9900, 3800);
        for (int i = 0; i < 4; ++i)
            outlets[i + 1].design(p.timbre.center[i], 1.414214f * p.timbre.width[i]);
        if (opt.residuals)
            calibrate();
        guide.configure(shape);
    }
    float energy() const { return guide.energy(); }
    Block render(const Packet &packet, Mode mode, int valid = H) {
        auto c = decode(packet, mode);
        Block out{};
        check(valid > 0 && valid <= H, "bad render length");
        bool inactive = c.flags & (Quiet | Unknown), voiced = c.flags & Voice;
        if (c.flags & Unknown)
            remaining = 0;
        else
            unknownSamples = 0;
        if (c.gap) {
            unknownSamples = 4 * H;
            have = false;
            remaining = 0;
            pressure = {};
            sealed = 0;
            posture = {};
            contour = {};
            jitter = shimmer = 0;
            amplitude = 0;
        }
        if (c.recovery)
            recover = 0;
        if (c.flags & Release) {
            check(!have || c.counter == ((sequence + 1) & 255), "duplicate or late release");
            check(position(c.offset) < valid, "release outside hop");
            sequence = c.counter;
            have = true;
        }
        float pitch = p.ref;
        if (c.tag == Speech) {
            float offset = p.spread * c.pitch;
            if ((c.flags & Tube) && p.phonation.confidence > 0)
                offset =
                    std::lerp(offset, contour.offset(c.pitch, p.phonation.span), p.phonation.confidence);
            pitch += offset;
        }
        if (c.tag == Melody)
            pitch += c.pitch;
        if (c.tag == Irregular)
            pitch += 4 * c.pitch - 4;
        float f = clip(hz(pitch), p.low, p.high);
        if (voiced && f != hz(pitch))
            rangeClamps++;
        if (!(inactive || (c.flags & Seal)))
            tube = c.flags & Tube;
        if (tube)
            return articulate(c, f, valid);
        if (!freq)
            freq = f;
        float conservative = c.u >= .65f ? .68f : 1;
        float gain =
            inactive
                ? 0
                : clip(p.gain * expf(p.effort * c.e[0] + .18f * c.e[1] + .1f * c.e[3]) * conservative, 0,
                       2);
        nextBase = c.regime == 2 || c.e[4] > .65f ? 2 : c.regime == 3 || c.e[3] > .6f ? 1 : 0;
        pending = voiced ? choose(c, f, bases[nextBase]) : nullptr;
        // Radiation differentiates the flow. Compensate low registers with
        // bounded target-side gain, smoothing control-rate amplitude jumps.
        float drive = gain * clip(3.f * sqrtf(145.f / f), 1.f, 4.5f);
        float nextGain = voicing ? std::lerp(voicedGain, drive, .38f) : drive;
        if (voiced && !voicing) {
            phase = 0;
            current = pending;
            old = nullptr;
            baseId = oldBase = nextBase;
            voicedGain = 0;
            cross = 1;
            freq = f;
            amplitude = 0;
        }
        float residualFlow = voicing && !voiced && !c.gap ? previousFlow : 0;
        voicing = voiced;
        Mix mix = blend(current, bases[baseId], f), before = blend(old, bases[oldBase], f);
        Q desired = (opt.residuals ? p.query(c, voiced ? f : 0) : c.q);
        if (c.flags & Deferred)
            desired = posture;
        float alpha = opt.dynamics ? std::min(1.f, .0025f * (1 + .4f * c.e[2]) / p.tau) : 1;
        for (int i = 0; i < 16; i++)
            posture[i] = clip(posture[i] + clip((desired[i] - posture[i]) * alpha, -p.speed * .0025f,
                                                p.speed * .0025f));
        Shape target = geometry(posture, c.flags, p.tract), intermediate = shape;
        if (!opt.scattering)
            filter.configure(posture);
        if (c.flags & Seal)
            sealed = (c.flags & Deferred)
                         ? p.tract.n - 1
                         : int(roundf(clip((1 + c.q[13]) * .5f * p.tract.n, 1, p.tract.n - 1)));
        else if (!(c.flags & Release))
            sealed = 0;
        int releaseAt = (c.flags & Release) ? position(c.offset) : -1;
        Jet jetFilter(.5f + .5f * c.q[13]);
        if (!(c.flags & Fric))
            turbulence = {};
        float location = target.constriction;
        if (c.flags & Release)
            location = clip(.5f * (1 + c.q[13]) * p.tract.n, 1, p.tract.n - 1);
        for (int n = 0; n < valid; n++) {
            float t = (n + 1.f) / valid;
            // A coefficient staircase modulates the glottal carrier. Move
            // each port continuously with zero slope at the hop boundaries.
            float w = t * t * (3 - 2 * t);
            for (int j = 0; j < ports; j++)
                intermediate.area[j] = std::lerp(shape.area[j], target.area[j], w);
            guide.configure(intermediate);
            if (n == releaseAt) {
                sealed = 0;
                float stored = pressure.vent();
                releases++;
                burst = opt.primitives && p.bursts[c.place].size ? &p.bursts[c.place] : nullptr;
                burstIndex = 0;
                remaining = burst ? burst->size : 480;
                burstGain = gain * (.06f + .2f * sqrtf(stored / 900));
                burstNoise = 0;
            }
            float amp = std::lerp(amplitude, gain, t);
            float fundamental = clip(std::lerp(freq, f, t) * (1 + jitter), p.low, p.high);
            int band = 0;
            while (band < 8 && harmonics[band] * fundamental > 21600)
                band++;
            float glottal = 0, retained = 0;
            if (voiced) {
                auto sample = [&](const Pulse *v, Mix m, int id) {
                    float analytic = bases[id].sample(phase, band);
                    return v ? m.gain * std::lerp(analytic, v->sample(phase, band), m.beta) : analytic;
                };
                float fade = cross >= 1 ? 1 : .5f - .5f * cosf(pi * cross);
                glottal = std::lerp(voicedGain, nextGain, t) * (1 + shimmer) *
                          std::lerp(sample(old, before, oldBase), sample(current, mix, baseId), fade);
                retained = std::lerp(before.asp, mix.asp, fade);
                cross = std::min(1.f, cross + std::max(fundamental, 50.f) / rate);
                phase += fundamental / rate;
                if (phase >= 1) {
                    phase -= 1;
                    wrap(c.tag == Irregular);
                    mix = blend(current, bases[baseId], f);
                    before = blend(old, bases[oldBase], f);
                }
            }
            // Close the previous flow over 1.5 ms. A step here would
            // become an isolated impulse after radiation.
            if (!voiced && n < 72)
                glottal = residualFlow * (.5f + .5f * cosf(pi * (n + 1) / 72));
            previousFlow = glottal;
            float air = (c.flags & Air) ? (voiced ? .025f : .12f) : voiced ? p.breath * (1 + c.e[4]) : 0;
            // Before radiation, aspiration is a low-pass volume-flow fluctuation.
            // White glottal noise would dominate the upper bands of quiet vowels.
            float white = (!inactive && !sealed) ? rng.noise() : 0;
            breath1 += .18f * (white - breath1);
            breath2 += .18f * (breath1 - breath2);
            if (!inactive && !sealed)
                glottal += amp * air * (1 - retained) * (voiced ? breath2 : breath1);
            float loc = (releaseAt >= 0 && n >= releaseAt) ? location
                                                           : std::lerp(shape.constriction, location, t);
            float area = sealed ? 0 : intermediate.area[int(loc)];
            float bypass = intermediate.area[maxOral] + intermediate.area[maxOral + nasal];
            pressure.update(inactive ? 0 : .00018f * (1 + .45f * c.e[3]), area, bypass);
            float noise = rng.noise(), jet = 0;
            if ((c.flags & Fric) && !sealed) {
                float shaped = turbulence.step(noise, jetFilter);
                jet = std::min(.17f, sqrtf(.18f * pressure.pa * pressure.flow)) * shaped * amp;
            }

            float external = 0;
            if (remaining > 0) {
                if (burst)
                    external = burstGain * burst->samples[burstIndex];
                else {
                    float v = rng.noise();
                    jet += burstGain * expf(-burstIndex / 95.f) * (v - .6f * burstNoise) / 1.166f;
                    burstNoise = v;
                }
                burstIndex++;
                remaining--;
            }
            float y = (opt.scattering ? guide.tick(glottal, sealed, jet, opt.distributed ? loc : 1)
                                      : filter.tick(sealed ? 0 : glottal + jet)) +
                      external;
            if (c.flags & Unknown) {
                unknownSamples = std::min(6 * H, unknownSamples + 1);
                y *= clip((6 * H - unknownSamples) / (2.f * H), 0, 1);
            }
            recover = std::min(1.f, recover + 1.f / (2 * H));
            out[n] = tanhf(1.6f * y * recover);
            check(std::isfinite(out[n]), "nonfinite acoustic output");
        }
        // Keep the filter states away from subnormal arithmetic in long
        // closures and pauses, well below the useful range of PCM.
        auto quiet = [](float &v) {
            if (std::abs(v) < 1e-20f)
                v = 0;
        };
        quiet(breath1);
        quiet(breath2);
        quiet(guide.last);
        quiet(guide.lip);
        for (auto &v : guide.right)
            quiet(v);
        for (auto &v : guide.left)
            quiet(v);
        freq = f;
        voicedGain = voiced ? nextGain : 0;
        amplitude = gain;
        shape = target;
        shape.constriction = location;
        return out;
    }
};
} // namespace capt
