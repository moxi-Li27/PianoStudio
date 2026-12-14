#include <gtest/gtest.h>

#include "hardware_expression.h"
#include "synth_engine.h"

#include <cmath>
#include <vector>

namespace {

double computeRms(const std::vector<float>& interleaved) {
    if (interleaved.empty()) return 0.0;
    double sumSq = 0.0;
    for (float s : interleaved) sumSq += static_cast<double>(s) * s;
    return std::sqrt(sumSq / static_cast<double>(interleaved.size()));
}

} // namespace

TEST(HardwareExpressionTest, ContinuousHalfPedalSmoothlyScalesReleaseTime) {
    piano::PedalState dry{ 0, 0, 0 };
    piano::PedalState lowHalf{ 40, 0, 0 };
    piano::PedalState highHalf{ 75, 0, 0 };
    piano::PedalState full{ 127, 0, 0 };

    EXPECT_FLOAT_EQ(dry.damperLevel01(), 0.0f);
    EXPECT_TRUE(lowHalf.isHalfPedalZone());
    EXPECT_TRUE(highHalf.isHalfPedalZone());
    EXPECT_LT(lowHalf.damperLevel01(), highHalf.damperLevel01());
    EXPECT_TRUE(full.isFullSustain());

    float tDry  = piano::PedalState::halfPedalReleaseSec(0.28f, dry.damperLevel01());
    float tLow  = piano::PedalState::halfPedalReleaseSec(0.28f, lowHalf.damperLevel01());
    float tHigh = piano::PedalState::halfPedalReleaseSec(0.28f, highHalf.damperLevel01());
    EXPECT_LT(tDry, tLow);
    EXPECT_LT(tLow, tHigh);
    EXPECT_GT(tHigh, 1.5f);
}

TEST(HardwareExpressionTest, SynthHalfPedalSostenutoAndUnaCordaBehaveAuthentically) {
    // 1. Half-pedal (CC64=60) sustains noticeably longer than dry release (CC64=0)
    auto measureTailRms = [](uint8_t damperCc) {
        piano::PianoSynthEngine s;
        s.setSampleRate(48000);
        s.setReverbAmount(0.0f);
        s.controlChange(64, damperCc);
        s.noteOn(60, 100);
        std::vector<float> buf(480 * 2, 0.0f);
        for (int b = 0; b < 5; ++b) s.render(buf.data(), 480); // 50ms attack
        s.noteOff(60);
        for (int b = 0; b < 35; ++b) s.render(buf.data(), 480); // 350ms after release
        return computeRms(buf);
    };
    double rmsDry  = measureTailRms(0);
    double rmsHalf = measureTailRms(60);
    double rmsFull = measureTailRms(127);
    EXPECT_GT(rmsHalf, rmsDry * 2.0);
    EXPECT_GE(rmsFull, rmsHalf);

    // 2. Sostenuto (CC66=127) latches ONLY notes already held when pedal engages
    {
        piano::PianoSynthEngine s;
        s.setSampleRate(48000);
        s.setReverbAmount(0.0f);
        std::vector<float> buf(480 * 2, 0.0f);
        s.noteOn(48, 100); // C3 held BEFORE sostenuto
        s.render(buf.data(), 480);
        s.controlChange(66, 127);
        s.render(buf.data(), 480);
        s.noteOff(48);     // Released while sostenuto is down -> MUST keep ringing!
        s.noteOn(72, 100); // C5 played AFTER sostenuto -> must NOT latch!
        s.render(buf.data(), 480);
        s.noteOff(72);
        for (int b = 0; b < 45; ++b) s.render(buf.data(), 480);
        EXPECT_GE(s.activeVoiceCount(), 1); // C3 still ringing via sostenuto
        // Release sostenuto -> C3 decays to silence
        s.controlChange(66, 0);
        for (int b = 0; b < 60; ++b) s.render(buf.data(), 480);
        EXPECT_EQ(s.activeVoiceCount(), 0);
    }

    // 3. Una Corda Soft Pedal (CC67=127) softens output gain
    auto measureStrikeRms = [](uint8_t softCc) {
        piano::PianoSynthEngine s;
        s.setSampleRate(48000);
        s.setReverbAmount(0.0f);
        s.controlChange(67, softCc);
        s.noteOn(64, 100);
        std::vector<float> buf(480 * 2, 0.0f);
        s.render(buf.data(), 480);
        s.render(buf.data(), 480);
        return computeRms(buf);
    };
    EXPECT_LT(measureStrikeRms(127), measureStrikeRms(0) * 0.85);
}

TEST(HardwareExpressionTest, VelocityCurvePresetsAndCustomSplineAreMonotone) {
    auto light  = piano::VelocityCurveProfile::fromPreset(piano::VelocityPreset::Light);
    auto normal = piano::VelocityCurveProfile::fromPreset(piano::VelocityPreset::Normal);
    auto heavy  = piano::VelocityCurveProfile::fromPreset(piano::VelocityPreset::Heavy);

    // Light yields higher output than Normal, Heavy yields lower output at mid-velocity (64)
    EXPECT_GT(light.mapVelocity(64), normal.mapVelocity(64));
    EXPECT_LT(heavy.mapVelocity(64), normal.mapVelocity(64));
    EXPECT_EQ(normal.mapVelocity(0), 0);
    EXPECT_EQ(normal.mapVelocity(127), 127);

    // Custom curve monotonicity check across all 128 entries
    piano::VelocityCurveProfile custom{};
    custom.preset = piano::VelocityPreset::Custom;
    custom.p1x = 0.25f; custom.p1y = 0.42f;
    custom.p2x = 0.72f; custom.p2y = 0.80f;
    auto lut = custom.buildLut();
    EXPECT_EQ(lut[0], 0);
    for (int v = 1; v < 128; ++v) {
        EXPECT_GE(lut[v], lut[v - 1]);
        EXPECT_LE(lut[v], 127);
    }
}
