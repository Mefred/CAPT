#pragma once
#include "base.hpp"
namespace capt {
// Unit white-noise gain. The peaks model an obstacle jet and the effective
// front cavity, with broad diffuse jets for labial and posterior constrictions.
struct Jet {
    static constexpr int taps = 48;
    Vec<taps> coeff{};
    float center = 0;
    explicit Jet(float location = 0) {
        constexpr float x[] = {0, .28f, .49f, .61f, .73f, .80f, .86f, .93f, .98f, 1};
        constexpr float f[] = {1100, 1300, 1700, 2150, 2800, 3650, 6550, 5100, 2400, 2400};
        constexpr float width[] = {1150, 1200, 1350, 1450, 1400, 1050, 1550, 2400, 2200, 2200};
        int j = 0;
        while (j < 8 && location > x[j + 1])
            ++j;
        float t = clip((location - x[j]) / (x[j + 1] - x[j]), 0, 1);
        center = std::lerp(f[j], f[j + 1], t);
        float bw = std::lerp(width[j], width[j + 1], t);
        design(center, bw);
    }
    // Gaussian amplitude response. Its power width is bw / sqrt(2).
    void design(float frequency, float bw) {
        center = frequency;
        float sum = 0;
        for (int i = 0; i < taps; i++) {
            float time = (i - 23.5f) / rate;
            coeff[i] = cosf(2 * pi * center * time) * expf(-.5f * sq(2 * pi * bw * time));
            sum += sq(coeff[i]);
        }
        for (float &v : coeff)
            v /= sqrtf(sum);
    }
    void filter(float *x, int count) const {
        for (int i = count - 1; i >= 0; i--) {
            float v = 0;
            for (int j = 0; j <= std::min(i, taps - 1); j++)
                v += coeff[j] * x[i - j];
            x[i] = v;
        }
    }
};
struct JetState {
    Vec<Jet::taps> history{};
    float step(float sample, const Jet &filter) {
        std::memmove(history.data() + 1, history.data(), (Jet::taps - 1) * sizeof(float));
        history[0] = sample;
        return response(filter);
    }
    float response(const Jet &filter) const {
        float value = 0;
        for (int i = 0; i < Jet::taps; i++)
            value += history[i] * filter.coeff[i];
        return value;
    }
};
} // namespace capt
