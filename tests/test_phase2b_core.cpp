#include "music_theory.h"
#include "practice_analytics.h"
#include "practice_bookmarks.h"
#include "practice_engine.h"
#include "sight_reading_mastery.h"
#include "song_library.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

piano::SongData makeSampleEightBarSong() {
    piano::SongData s{};
    s.id = "sample_8bar";
    s.title = L"Sample 8-Bar";
    s.defaultBpm = 120; // 0.5 sec per beat
    s.beatsPerBar = 4;
    s.beatUnit = 4;
    s.keyFifths = 0;
    s.totalBeats = 16.0; // 4 bars

    // Bar 0..3: 4 quarter notes per bar (RH track 0, LH track 1)
    for (int bar = 0; bar < 4; ++bar) {
        for (int b = 0; b < 4; ++b) {
            piano::SongNote rh{};
            rh.midiNote = 60 + ((bar + b) % 5);
            rh.velocity = 90;
            rh.startBeat = bar * 4.0 + b;
            rh.durationBeat = 0.9;
            rh.hand = 0;
            rh.trackIndex = 0;
            s.notes.push_back(rh);
        }
        piano::SongNote lh{};
        lh.midiNote = 48;
        lh.velocity = 76;
        lh.startBeat = bar * 4.0;
        lh.durationBeat = 3.8;
        lh.hand = 1;
        lh.trackIndex = 1;
        s.notes.push_back(lh);
    }
    return s;
}

} // namespace

TEST(Phase2BCoreTest, TransposeKeySignatureSyncMatchesCircleOfFifths) {
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(0, 0), 0);   // C -> C
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(0, 7), 1);   // C +7 -> G (1#)
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(0, 5), -1);  // C +5 -> F (1b)
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(0, 2), 2);   // C +2 -> D (2#)
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(0, -2), -2); // C -2 -> Bb (2b)
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(-1, 2), 1);  // F +2 -> G (1#)
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(-3, 3), -6); // Eb +3 -> Gb (flat preference)
    EXPECT_EQ(piano::MusicTheory::transposedKeyFifths(1, -1), 6);  // G -1 -> F# (sharp preference)
    EXPECT_FALSE(piano::MusicTheory::keySignatureName(2).empty());
}

TEST(Phase2BCoreTest, TrackHandReassignmentAndSwapAreReversible) {
    auto song = makeSampleEightBarSong();
    // Mute track 1 (LH), force track 0 to LeftHand
    auto reassigned = piano::applyTrackHandReassignment(
        song,
        { piano::TrackHandAssignment::LeftHand, piano::TrackHandAssignment::Mute },
        false);
    ASSERT_EQ(reassigned.notes.size(), 16u);
    for (const auto& n : reassigned.notes) {
        EXPECT_EQ(n.hand, 1);
        EXPECT_EQ(n.trackIndex, 0);
    }

    // Swap hands without muting
    auto swapped = piano::applyTrackHandReassignment(song, {}, true);
    ASSERT_EQ(swapped.notes.size(), song.notes.size());
    for (size_t i = 0; i < song.notes.size(); ++i) {
        EXPECT_NE(swapped.notes[i].hand, song.notes[i].hand);
    }
}

TEST(Phase2BCoreTest, MusicXmlMultiPartLyricsAndSectionsParseCleanly) {
    std::filesystem::path tmpXml = std::filesystem::temp_directory_path() / "pianostudio_phase2b_test.musicxml";
    {
        std::ofstream ofs(tmpXml, std::ios::binary | std::ios::trunc);
        ofs << R"(<?xml version="1.0" encoding="UTF-8"?>
<score-partwise version="3.1">
  <part id="P1">
    <measure number="1">
      <attributes>
        <divisions>2</divisions>
        <key><fifths>1</fifths></key>
        <time><beats>4</beats><beat-type>4</beat-type></time>
      </attributes>
      <direction><direction-type><rehearsal>A</rehearsal></direction-type></direction>
      <note>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration>
        <tie type="start"/>
        <lyric><text>星</text></lyric>
      </note>
      <note>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration>
        <tie type="stop"/>
      </note>
    </measure>
  </part>
  <part id="P2">
    <measure number="1">
      <attributes><divisions>2</divisions></attributes>
      <note>
        <pitch><step>G</step><octave>3</octave></pitch>
        <duration>8</duration>
      </note>
    </measure>
  </part>
</score-partwise>)";
    }

    piano::SongLibrary lib;
    piano::SongData parsed{};
    std::wstring err;
    ASSERT_TRUE(lib.loadExternalMusicXml(tmpXml.wstring(), parsed, err)) << "Parse failed";
    std::error_code ec;
    std::filesystem::remove(tmpXml, ec);

    EXPECT_EQ(parsed.keyFifths, 1);
    ASSERT_EQ(parsed.notes.size(), 2u); // Tied G4 merged into 1 note + G3 from Part 2
    EXPECT_NEAR(parsed.notes[0].durationBeat + parsed.notes[1].durationBeat, 7.6, 0.5);
    ASSERT_EQ(parsed.lyrics.size(), 1u);
    EXPECT_EQ(parsed.lyrics[0].text, L"星");
    ASSERT_EQ(parsed.sections.size(), 1u);
    EXPECT_EQ(parsed.sections[0].label, L"A");
}

TEST(Phase2BCoreTest, MeasureHeatmapAndWeakLoopGeneratorWorkForLiveAndRecordedTakes) {
    auto song = makeSampleEightBarSong();

    // Simulate live mistakes concentrated in bars 2 and 3, plus dragging +120ms in bar 2
    std::vector<int> mistakes = { 0, 0, 5, 3 };
    std::vector<piano::NoteTimingSample> samples = {
        { 0, 60,  10.0, true },
        { 1, 61, -15.0, true },
        { 2, 62, 130.0, true },
        { 2, 63, 110.0, true },
        { 3, 64,  20.0, true }
    };
    auto liveCells = piano::computeMeasureHeatmap(song, mistakes, samples);
    ASSERT_EQ(liveCells.size(), 4u);
    EXPECT_LT(liveCells[0].heat01, 0.1f);
    EXPECT_GT(liveCells[2].heat01, 0.5f);
    EXPECT_GT(liveCells[2].meanSignedTimingMs, 100.0);

    auto rec = piano::findWeakestLoopWindow(liveCells, 2);
    ASSERT_TRUE(rec.valid);
    EXPECT_EQ(rec.startMeasure, 2);
    EXPECT_EQ(rec.endMeasure, 3);
    EXPECT_LE(rec.suggestedStartSpeedPct, 75);

    // Now test MidiRecorder offline take analysis: perfect bar 0, messy bar 1
    std::vector<piano::RecordedMidiEvent> recEvents;
    for (const auto& n : song.notes) {
        int bar = static_cast<int>(std::floor(n.startBeat / 4.0));
        double tSec = n.startBeat * 0.5; // 120 BPM -> 0.5s/beat
        if (bar == 0) {
            recEvents.push_back({ tSec + 0.01, 0x90, static_cast<uint8_t>(n.midiNote), 85 });
        } else if (bar == 1) {
            // Play wrong pitch + dragging late
            recEvents.push_back({ tSec + 0.18, 0x90, static_cast<uint8_t>(n.midiNote + 1), 85 });
        } else {
            recEvents.push_back({ tSec, 0x90, static_cast<uint8_t>(n.midiNote), 85 });
        }
    }
    auto recCells = piano::analyzeRecordedMidiAgainstSong(song, recEvents, 120);
    ASSERT_EQ(recCells.size(), 4u);
    EXPECT_LT(recCells[0].heat01, 0.1f);
    EXPECT_GT(recCells[1].heat01, 0.5f);
}

TEST(Phase2BCoreTest, PracticeEngineMixerGainsScaleAndMuteAccompaniment) {
    auto song = makeSampleEightBarSong();
    piano::PracticeEngine eng;
    eng.loadSong(song, 0.0);
    eng.setHandMode(piano::PracticeHandMode::RightOnly); // LH auto-played
    eng.setWaitMode(false);
    eng.setCountInEnabled(false);
    eng.setLeftHandGain(0.5f);
    eng.setAccompanimentGain(0.8f);
    eng.setPlaying(true);

    auto res = eng.tick({}, 0.02);
    ASSERT_FALSE(res.autoNoteOns.empty());
    // Original LH velocity = 76; 76 * 0.5 * 0.8 = 30.4 -> ~30
    EXPECT_LE(res.autoNoteOns[0].second, 35);
    EXPECT_GE(res.autoNoteOns[0].second, 25);

    // Muting accompaniment suppresses auto notes completely
    eng.restart(0.0);
    eng.setAccompanimentGain(0.0f);
    eng.setPlaying(true);
    auto mutedRes = eng.tick({}, 0.02);
    EXPECT_TRUE(mutedRes.autoNoteOns.empty());
}

TEST(Phase2BCoreTest, PracticeBookmarkStoreRoundTripPersistence) {
    std::filesystem::path tmpFile = std::filesystem::temp_directory_path() / "pianostudio_bookmarks_test.txt";
    piano::PracticeBookmarkStore store;
    std::string clipId = store.addClip("song_canon", L"卡农左手分解难点", 4, 7, 75);
    store.setMeasureNote("song_canon", 5, L"第6小节注意手腕放松，4指跨指");
    ASSERT_TRUE(store.saveToFile(tmpFile.wstring()));

    piano::PracticeBookmarkStore reloaded;
    ASSERT_TRUE(reloaded.loadFromFile(tmpFile.wstring()));
    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);

    auto clips = reloaded.clipsForSong("song_canon");
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_EQ(clips[0].id, clipId);
    EXPECT_EQ(clips[0].name, L"卡农左手分解难点");
    EXPECT_EQ(clips[0].startMeasure, 4);
    EXPECT_EQ(clips[0].endMeasure, 7);
    EXPECT_EQ(clips[0].targetSpeedPct, 75);
    EXPECT_EQ(reloaded.measureNote("song_canon", 5), L"第6小节注意手腕放松，4指跨指");

    EXPECT_TRUE(reloaded.removeClip("song_canon", clipId));
    EXPECT_TRUE(reloaded.clipsForSong("song_canon").empty());
}

TEST(Phase2BCoreTest, SightReadingMasteryUnlocksCircleOfFifthsAndStepsSpeed) {
    piano::SightReadingMasteryEngine eng;
    EXPECT_EQ(eng.tierCount(), 12);
    EXPECT_EQ(eng.unlockedTier(), 0);
    EXPECT_EQ(eng.activeTier().keyFifths, 0); // C major

    int initBpm = eng.currentTargetBpm();
    auto o1 = eng.recordRoundResult(9, 10, 1200.0);
    EXPECT_TRUE(o1.passedRound);
    EXPECT_FALSE(o1.unlockedNextTier);
    EXPECT_GT(eng.currentTargetBpm(), initBpm);

    auto o2 = eng.recordRoundResult(10, 10, 1100.0);
    EXPECT_TRUE(o2.passedRound);
    EXPECT_FALSE(o2.unlockedNextTier);

    // 3rd consecutive pass unlocks Tier 1 (G Major, +1 fifth)
    auto o3 = eng.recordRoundResult(9, 10, 1150.0);
    EXPECT_TRUE(o3.passedRound);
    EXPECT_TRUE(o3.unlockedNextTier);
    EXPECT_EQ(eng.unlockedTier(), 1);
    EXPECT_EQ(eng.activeTierIndex(), 1);
    EXPECT_EQ(eng.activeTier().keyFifths, 1); // G major (F#)

    // Verify G major scale notes contain F#4 (66) and NOT F4 (65)
    auto gNotes = eng.activeTierScaleMidiNotes(60, 72);
    EXPECT_NE(std::find(gNotes.begin(), gNotes.end(), 66), gNotes.end());
    EXPECT_EQ(std::find(gNotes.begin(), gNotes.end(), 65), gNotes.end());

    // Persistence round-trip
    std::filesystem::path tmpFile = std::filesystem::temp_directory_path() / "pianostudio_sight_mastery_test.txt";
    ASSERT_TRUE(eng.saveToFile(tmpFile.wstring()));
    piano::SightReadingMasteryEngine loaded;
    ASSERT_TRUE(loaded.loadFromFile(tmpFile.wstring()));
    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);
    EXPECT_EQ(loaded.unlockedTier(), 1);
    EXPECT_EQ(loaded.activeTierIndex(), 1);
}
