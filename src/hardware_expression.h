#pragma once

#include <array>
#include <cstdint>

namespace piano {

// Standard 3-pedal digital piano state with continuous half-pedal CC64 support.
struct PedalState {
    uint8_t damperCc = 0;    // CC64: 0..127 (continuous half-pedal)
    uint8_t sostenutoCc = 0; // CC66: >=64 latches currently held notes
    uint8_t softCc = 0;      // CC67: Una Corda (0..127 continuous softening)

    // Continuous damper factor in [0.0, 1.0]:
    //  0..15  -> 0.0 (fully dry dampers)
    // 16..95  -> smooth continuous half-pedal zone
    // 96..127 -> 1.0 (full sustain)
    float damperLevel01() const;

    bool isFullSustain() const { return damperLevel01() >= 0.90f; }
    bool isHalfPedalZone() const {
        float d = damperLevel01();
        return d > 0.01f && d < 0.90f;
    }
    bool isSostenutoDown() const { return sostenutoCc >= 64; }
    float softLevel01() const { return static_cast<float>(softCc) / 127.0f; }

    // Una Corda gain & brightness attenuation factors (~-3.7 dB at full press)
    float softGainFactor() const { return 1.0f - 0.35f * softLevel01(); }
    float softBrightnessFactor() const { return 1.0f - 0.40f * softLevel01(); }

    // Effective release time (seconds) under continuous half-pedal damping
    static float halfPedalReleaseSec(float dryReleaseSec, float damper01);
};

enum class VelocityPreset {
    Light  = 0, // 轻柔（易弹响）
    Normal = 1, // 标准均衡
    Heavy  = 2, // 偏重（大动态）
    Linear = 3, // 线性直通
    Custom = 4  // 自定义曲线
};

struct CurvePoint {
    float x = 0.0f; // normalized input velocity [0..1]
    float y = 0.0f; // normalized output velocity [0..1]
};

// 4-point monotone piecewise velocity curve (0 -> P1 -> P2 -> 1)
// Used both by the interactive UI calibrator and to precompute a lock-free 128-byte synth LUT.
struct VelocityCurveProfile {
    VelocityPreset preset = VelocityPreset::Normal;
    float p1x = 0.33f;
    float p1y = 0.31f;
    float p2x = 0.67f;
    float p2y = 0.66f;

    static VelocityCurveProfile fromPreset(VelocityPreset preset);
    void clampControlPoints();

    // Evaluate normalized [0..1] -> [0..1]
    float evaluateNormalized(float x01) const;

    // Map MIDI velocity [0..127] -> [0..127] (0 stays 0; >=1 stays in [1..127])
    uint8_t mapVelocity(uint8_t rawVelocity) const;

    // Build lock-free 128-byte lookup table for O(1) real-time audio-thread use
    std::array<uint8_t, 128> buildLut() const;
};

} // namespace piano
