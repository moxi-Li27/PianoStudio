#include "hardware_expression.h"

#include <algorithm>
#include <cmath>

namespace piano {

float PedalState::damperLevel01() const {
    if (damperCc <= 15) return 0.0f;
    if (damperCc >= 96) return 1.0f;
    return static_cast<float>(damperCc - 15) / static_cast<float>(96 - 15);
}

float PedalState::halfPedalReleaseSec(float dryReleaseSec, float damper01) {
    float dry = std::clamp(dryReleaseSec, 0.06f, 2.5f);
    float d = std::clamp(damper01, 0.0f, 1.0f);
    if (d <= 0.01f) return dry;
    // Smooth exponential bloom from dry release (~0.28s) up to resonant half-pedal (~4.8s)
    constexpr float kMaxHalfPedalSec = 4.8f;
    float target = std::max(dry, kMaxHalfPedalSec);
    return dry * std::pow(target / dry, d);
}

VelocityCurveProfile VelocityCurveProfile::fromPreset(VelocityPreset preset) {
    VelocityCurveProfile prof{};
    prof.preset = preset;
    switch (preset) {
        case VelocityPreset::Light:
            prof.p1x = 0.30f; prof.p1y = 0.46f;
            prof.p2x = 0.65f; prof.p2y = 0.78f;
            break;
        case VelocityPreset::Heavy:
            prof.p1x = 0.35f; prof.p1y = 0.19f;
            prof.p2x = 0.70f; prof.p2y = 0.54f;
            break;
        case VelocityPreset::Linear:
            prof.p1x = 0.33f; prof.p1y = 0.33f;
            prof.p2x = 0.67f; prof.p2y = 0.67f;
            break;
        case VelocityPreset::Normal:
        case VelocityPreset::Custom:
        default:
            prof.p1x = 0.33f; prof.p1y = 0.31f;
            prof.p2x = 0.67f; prof.p2y = 0.66f;
            break;
    }
    prof.clampControlPoints();
    return prof;
}

void VelocityCurveProfile::clampControlPoints() {
    p1x = std::clamp(p1x, 0.08f, 0.85f);
    p2x = std::clamp(p2x, p1x + 0.06f, 0.94f);
    p1y = std::clamp(p1y, 0.02f, 0.96f);
    p2y = std::clamp(p2y, p1y, 0.99f);
}

float VelocityCurveProfile::evaluateNormalized(float x01) const {
    float x = std::clamp(x01, 0.0f, 1.0f);
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;

    // Fritsch-Carlson monotone cubic Hermite spline across 4 knots:
    // (0,0), (p1x,p1y), (p2x,p2y), (1,1)
    const float xs[4] = { 0.0f, std::clamp(p1x, 0.08f, 0.85f),
                          std::clamp(p2x, std::clamp(p1x, 0.08f, 0.85f) + 0.06f, 0.94f), 1.0f };
    const float ys[4] = { 0.0f, std::clamp(p1y, 0.02f, 0.96f),
                          std::clamp(p2y, std::clamp(p1y, 0.02f, 0.96f), 0.99f), 1.0f };

    float d[3]{};
    for (int i = 0; i < 3; ++i) {
        d[i] = (ys[i + 1] - ys[i]) / std::max(1e-4f, xs[i + 1] - xs[i]);
    }

    float m[4]{};
    m[0] = d[0];
    m[3] = d[2];
    for (int i = 1; i <= 2; ++i) {
        if (d[i - 1] <= 0.0f || d[i] <= 0.0f) {
            m[i] = 0.0f;
        } else {
            m[i] = 2.0f / (1.0f / d[i - 1] + 1.0f / d[i]); // harmonic mean guarantees monotonicity
        }
    }

    int seg = 0;
    if (x >= xs[2]) seg = 2;
    else if (x >= xs[1]) seg = 1;

    float h = std::max(1e-4f, xs[seg + 1] - xs[seg]);
    float t = (x - xs[seg]) / h;
    float t2 = t * t;
    float t3 = t2 * t;

    float h00 =  2.0f * t3 - 3.0f * t2 + 1.0f;
    float h10 =         t3 - 2.0f * t2 + t;
    float h01 = -2.0f * t3 + 3.0f * t2;
    float h11 =         t3 -        t2;

    float y = h00 * ys[seg] + h10 * h * m[seg] + h01 * ys[seg + 1] + h11 * h * m[seg + 1];
    return std::clamp(y, 0.0f, 1.0f);
}

uint8_t VelocityCurveProfile::mapVelocity(uint8_t rawVelocity) const {
    if (rawVelocity == 0) return 0;
    float x = static_cast<float>(rawVelocity) / 127.0f;
    float y = evaluateNormalized(x);
    int out = static_cast<int>(std::round(y * 127.0f));
    return static_cast<uint8_t>(std::clamp(out, 1, 127));
}

std::array<uint8_t, 128> VelocityCurveProfile::buildLut() const {
    std::array<uint8_t, 128> lut{};
    lut[0] = 0;
    for (int v = 1; v < 128; ++v) {
        lut[static_cast<size_t>(v)] = mapVelocity(static_cast<uint8_t>(v));
    }
    return lut;
}

} // namespace piano
