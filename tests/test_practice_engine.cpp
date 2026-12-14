#include <gtest/gtest.h>

#include "practice_engine.h"

#include <cmath>

namespace {

piano::SongData makeTwoHandChordSong() {
    piano::SongData s{};
    s.id = "test_two_hand";
    s.title = L"Test Two Hand";
    s.defaultBpm = 120; // 2 beats per second
    s.beatsPerBar = 4;
    s.beatUnit = 4;
    s.totalBeats = 8.0;
    // Beat 0: C4 (RH) + C3 (LH) chord
    s.notes.push_back({ 60, 90, 0.0, 1.0, 0, 1 });
    s.notes.push_back({ 48, 80, 0.0, 1.0, 1, 5 });
    // Beat 2: E4 (RH)
    s.notes.push_back({ 64, 90, 2.0, 1.0, 0, 3 });
    // Beat 4: G4 (RH) + G3 (LH)
    s.notes.push_back({ 67, 90, 4.0, 1.0, 0, 5 });
    s.notes.push_back({ 55, 80, 4.0, 1.0, 1, 1 });
    return s;
}

piano::SongData makeVoltaRepeatSong() {
    piano::SongData s{};
    s.id = "test_volta";
    s.title = L"Test Repeat Volta";
    s.defaultBpm = 120;
    s.beatsPerBar = 4;
    s.beatUnit = 4;
    s.totalBeats = 12.0; // 3 measures: M0 (main), M1 (Volta 1.), M2 (Volta 2.)
    s.notes.push_back({ 60, 90, 0.0, 1.0, 0, 1 }); // M0
    s.notes.push_back({ 62, 90, 4.0, 1.0, 0, 2 }); // M1 (Volta 1.)
    s.notes.push_back({ 64, 90, 8.0, 1.0, 0, 3 }); // M2 (Volta 2.)
    s.repeats.push_back({ 0, 1, 1, 2 });
    return s;
}

} // namespace

TEST(PracticeEngineTest, WaitModeHoldsAtChordUntilAllRequiredNotesHit) {
    piano::PracticeEngine eng;
    eng.setCountInEnabled(false);
    eng.setWaitMode(true);
    eng.loadSong(makeTwoHandChordSong(), 0.0);
    eng.setPlaying(true);

    // Tick with no keys pressed: must hold at beat 0 and hint both C4 (60) and C3 (48)
    auto r1 = eng.tick({}, 0.1);
    EXPECT_TRUE(r1.isWaitingNow);
    EXPECT_EQ(r1.waitingHints.size(), 2u);
    EXPECT_NEAR(eng.currentBeat(), 0.0, 1e-4);

    // Press wrong note D4 (62): must record mistake and keep waiting
    auto rWrong = eng.tick({ 62 }, 0.1);
    EXPECT_TRUE(rWrong.isWaitingNow);
    EXPECT_EQ(rWrong.mistakeMidiNotes.size(), 1u);
    EXPECT_EQ(eng.wrongPressCount(), 1);

    // Press only C4 (60): still waiting for C3 (48)
    auto rHalf = eng.tick({ 60 }, 0.1);
    EXPECT_TRUE(rHalf.isWaitingNow);
    ASSERT_EQ(rHalf.waitingHints.size(), 1u);
    EXPECT_EQ(rHalf.waitingHints[0], 48);

    // Press C3 (48): chord satisfied, beat advances!
    auto rDone = eng.tick({ 48 }, 0.1);
    EXPECT_FALSE(rDone.isWaitingNow);
    EXPECT_GT(eng.currentBeat(), 0.15);
    EXPECT_EQ(eng.hitCount(), 2);
}

TEST(PracticeEngineTest, HandSplitAutoAccompanimentAndDemoExclusion) {
    piano::PracticeEngine eng;
    eng.setCountInEnabled(false);
    eng.setWaitMode(true);
    eng.loadSong(makeTwoHandChordSong(), 0.0);
    eng.setHandMode(piano::PracticeHandMode::RightOnly);
    eng.setPlaying(true);

    // Wait mode should only require RH C4 (60), while LH C3 (48) auto-plays!
    auto r1 = eng.tick({}, 0.05);
    EXPECT_TRUE(r1.isWaitingNow);
    ASSERT_EQ(r1.waitingHints.size(), 1u);
    EXPECT_EQ(r1.waitingHints[0], 60);
    ASSERT_EQ(r1.autoNoteOns.size(), 1u);
    EXPECT_EQ(r1.autoNoteOns[0].first, 48);

    // Switch to DemoAuto: plays through to completion and is NEVER eligible for mastery record
    eng.setHandMode(piano::PracticeHandMode::DemoAuto);
    eng.restart(0.0);
    eng.setPlaying(true);

    bool completed = false;
    bool eligible = false;
    int autoOnCount = 0;
    for (int step = 0; step < 300 && !completed; ++step) {
        auto r = eng.tick({}, 0.05);
        autoOnCount += static_cast<int>(r.autoNoteOns.size());
        if (r.completedThisTick) {
            completed = true;
            eligible = r.recordCompletionEligible;
        }
    }
    EXPECT_TRUE(completed);
    EXPECT_FALSE(eligible);
    EXPECT_EQ(autoOnCount, 5);
}

TEST(PracticeEngineTest, ABLoopWrapsAndBoostsSpeedWhenAutoSpeedTrainEnabled) {
    piano::PracticeEngine eng;
    eng.setCountInEnabled(false);
    eng.setWaitMode(false);
    eng.setAutoSpeedTrain(true);
    eng.setSpeedPercent(80);
    eng.loadSong(makeTwoHandChordSong(), 0.0);
    eng.setLoopRange(0.0, 4.0);
    eng.restart(0.0);
    eng.setPlaying(true);

    // Hit beat-0 chord (60, 48), advance to beat 2 and hit E4 (64) once, then wrap past beat 4
    bool boosted = false;
    bool hitE4 = false;
    for (int step = 0; step < 120; ++step) {
        std::vector<int> press;
        if (step == 0) press = { 60, 48 };
        if (!hitE4 && eng.currentBeat() >= 1.95) {
            press = { 64 };
            hitE4 = true;
        }
        auto r = eng.tick(press, 0.05);
        if (r.speedChangedThisTick) {
            boosted = true;
            break;
        }
    }
    EXPECT_TRUE(boosted);
    EXPECT_EQ(eng.speedPercent(), 85);
    EXPECT_LT(eng.currentBeat(), 1.0); // Wrapped back to loopA = 0.0
}

TEST(PracticeEngineTest, AuthenticRepeatAndVoltaSkippingWorks) {
    piano::PracticeEngine eng;
    eng.setCountInEnabled(false);
    eng.setHandMode(piano::PracticeHandMode::DemoAuto);
    eng.loadSong(makeVoltaRepeatSong(), 0.0);
    eng.setPlaying(true);

    std::vector<int> playedNotes;
    bool completed = false;
    for (int step = 0; step < 400 && !completed; ++step) {
        auto r = eng.tick({}, 0.05);
        for (const auto& [midi, vel] : r.autoNoteOns) {
            playedNotes.push_back(midi);
        }
        if (r.completedThisTick) completed = true;
    }

    EXPECT_TRUE(completed);
    // Expected playback order: M0(60) -> M1 Volta1(62) -> :|| repeat -> M0(60) -> skip Volta1 -> M2 Volta2(64)
    ASSERT_EQ(playedNotes.size(), 4u);
    EXPECT_EQ(playedNotes[0], 60);
    EXPECT_EQ(playedNotes[1], 62);
    EXPECT_EQ(playedNotes[2], 60);
    EXPECT_EQ(playedNotes[3], 64);
}

TEST(PracticeEngineTest, TransposeShiftsExpectedAndAutoNotesCleanly) {
    piano::PracticeEngine eng;
    eng.setCountInEnabled(false);
    eng.setWaitMode(true);
    eng.loadSong(makeTwoHandChordSong(), 0.0);
    eng.setHandMode(piano::PracticeHandMode::RightOnly);
    eng.setTransposeSemitones(+2); // C4 -> D4 (62), C3 -> D3 (50)
    eng.setPlaying(true);

    auto r1 = eng.tick({}, 0.05);
    EXPECT_TRUE(r1.isWaitingNow);
    ASSERT_EQ(r1.waitingHints.size(), 1u);
    EXPECT_EQ(r1.waitingHints[0], 62); // D4!
    ASSERT_EQ(r1.autoNoteOns.size(), 1u);
    EXPECT_EQ(r1.autoNoteOns[0].first, 50); // D3!

    // Pressing D4 satisfies wait mode
    auto r2 = eng.tick({ 62 }, 0.05);
    EXPECT_FALSE(r2.isWaitingNow);
    EXPECT_EQ(eng.hitCount(), 1);
}

TEST(PracticeEngineTest, CountInEmitsRemainingClicksBeforePlaybackAdvances) {
    piano::PracticeEngine eng;
    eng.setCountInEnabled(true);
    eng.setWaitMode(false);
    eng.loadSong(makeTwoHandChordSong(), 0.0);
    EXPECT_TRUE(eng.startCountInIfEnabled()); // 4 beats at 120 BPM = 0.5s/beat
    eng.setPlaying(true);

    int clicks = 0;
    for (int i = 0; i < 42; ++i) {
        auto r = eng.tick({}, 0.05); // slightly over 2.0s to clear float rounding
        if (r.countInClick) clicks++;
    }
    EXPECT_EQ(clicks, 3); // Beat 1 click happens on startCountInIfEnabled(), beats 2/3/4 on ticks
    EXPECT_EQ(eng.countInBeatsRemaining(), 0);
}
