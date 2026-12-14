#include <gtest/gtest.h>
#include "music_theory.h"

using namespace piano;

TEST(MusicTheoryTest, MiddleCProperties) {
    EXPECT_FALSE(MusicTheory::isBlackKey(60));
    EXPECT_TRUE(MusicTheory::isBlackKey(61));
    EXPECT_EQ(MusicTheory::getDiatonicStep(60, false), 28);
    EXPECT_EQ(MusicTheory::getAccidental(60, false), 0);
    EXPECT_EQ(MusicTheory::getAccidental(61, false), 1);
    EXPECT_EQ(MusicTheory::getAccidental(61, true), -1);

    NoteInfo ni = MusicTheory::getNoteInfo(60, false);
    EXPECT_EQ(ni.nameSharp, L"C4");
    EXPECT_EQ(ni.solfege, L"Do");
}

TEST(MusicTheoryTest, ChordDetectionMajorMinorSeventhAndInversion) {
    auto cMaj = MusicTheory::detectChord({60, 64, 67}, false);
    ASSERT_TRUE(cMaj.valid);
    EXPECT_EQ(cMaj.symbol, L"C");

    auto aMin = MusicTheory::detectChord({57, 60, 64}, false);
    ASSERT_TRUE(aMin.valid);
    EXPECT_EQ(aMin.symbol, L"Am");

    auto g7 = MusicTheory::detectChord({55, 59, 62, 65}, false);
    ASSERT_TRUE(g7.valid);
    EXPECT_EQ(g7.symbol, L"G7");

    auto cMajFirstInv = MusicTheory::detectChord({64, 67, 72}, false);
    ASSERT_TRUE(cMajFirstInv.valid);
    EXPECT_EQ(cMajFirstInv.symbol, L"C/E");

    auto empty = MusicTheory::detectChord({}, false);
    EXPECT_FALSE(empty.valid);
}

TEST(MusicTheoryTest, ScalePresetsConsistency) {
    const auto& presets = MusicTheory::getScalePresets();
    ASSERT_GE(presets.size(), 12u);

    // Index 0 = None (no scale highlight)
    EXPECT_FALSE(MusicTheory::isNoteInScale(60, 0));

    // Find C Major (all white keys in scale, black keys not in scale)
    int cMajIdx = -1;
    int gMajIdx = -1;
    int fMajIdx = -1;
    for (size_t i = 0; i < presets.size(); ++i) {
        if (presets[i].shortName == L"C大调") cMajIdx = static_cast<int>(i);
        if (presets[i].shortName == L"G大调") gMajIdx = static_cast<int>(i);
        if (presets[i].shortName == L"F大调") fMajIdx = static_cast<int>(i);
    }
    ASSERT_GT(cMajIdx, 0);
    ASSERT_GT(gMajIdx, 0);
    ASSERT_GT(fMajIdx, 0);

    for (int m = 21; m <= 108; ++m) {
        EXPECT_EQ(MusicTheory::isNoteInScale(m, cMajIdx), !MusicTheory::isBlackKey(m));
    }
    EXPECT_TRUE(MusicTheory::isNoteInScale(66, gMajIdx));  // F#4 in G Major
    EXPECT_FALSE(MusicTheory::isNoteInScale(65, gMajIdx)); // F4 not in G Major
    EXPECT_TRUE(MusicTheory::isNoteInScale(70, fMajIdx));  // Bb4 in F Major
    EXPECT_FALSE(MusicTheory::isNoteInScale(71, fMajIdx)); // B4 not in F Major
}
