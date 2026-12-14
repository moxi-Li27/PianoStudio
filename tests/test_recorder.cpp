#include <gtest/gtest.h>
#include "midi_input.h"
#include "recorder.h"
#include "song_library.h"

#include <filesystem>
#include <vector>

using namespace piano;

TEST(RecorderTest, LoadPlayAndExportRoundTripMidi) {
    MidiRecorder rec;
    std::vector<RecordedMidiEvent> evs = {
        { 0.00, 0x90, 60, 96 },
        { 0.50, 0x80, 60, 0  },
        { 0.50, 0x90, 64, 92 },
        { 1.00, 0x80, 64, 0  },
        { 1.00, 0x90, 67, 88 },
        { 1.50, 0x80, 67, 0  }
    };
    rec.loadEvents(evs);
    EXPECT_TRUE(rec.hasRecording());
    EXPECT_EQ(rec.getEventsCopy().size(), evs.size());

    // Simulate playback advancement at 48kHz (allow up to 5s including tail padding)
    ASSERT_TRUE(rec.startPlayback());
    int noteEventCount = 0;
    int cleanupCcCount = 0;
    for (int blk = 0; blk < 500 && rec.isPlaying(); ++blk) {
        rec.advancePlayback(480, 48000, [&](uint8_t status, uint8_t, uint8_t) {
            uint8_t type = status & 0xF0;
            if (type == 0x90 || type == 0x80) noteEventCount++;
            else if (type == 0xB0) cleanupCcCount++;
        });
    }
    EXPECT_EQ(noteEventCount, static_cast<int>(evs.size()));
    EXPECT_GE(cleanupCcCount, 1);
    EXPECT_FALSE(rec.isPlaying());

    // Save to standard .mid and verify SongLibrary parses it back identically
    auto dir = std::filesystem::temp_directory_path() / "pianostudio_tests_rec";
    std::filesystem::create_directories(dir);
    auto outMid = dir / "roundtrip.mid";
    std::wstring err;
    ASSERT_TRUE(rec.saveToMidiFile(outMid.wstring(), err));

    SongLibrary lib;
    SongData parsed{};
    ASSERT_TRUE(lib.loadExternalMidi(outMid.wstring(), parsed, err));
    ASSERT_EQ(parsed.notes.size(), 3u);
    EXPECT_EQ(parsed.notes[0].midiNote, 60);
    EXPECT_EQ(parsed.notes[1].midiNote, 64);
    EXPECT_EQ(parsed.notes[2].midiNote, 67);
}

TEST(MidiInputTest, VirtualNoteSustainAndHotplugSafety) {
    MidiInputManager midi;
    midi.injectNote(60, 90, false);

    std::array<KeyVisualState, 128> states{};
    bool sustain = false;
    float lAvg = 0.0f, rAvg = 0.0f;
    midi.getKeyStates(states, sustain, lAvg, rAvg);
    EXPECT_TRUE(states[60].pressed);
    EXPECT_FALSE(sustain);

    // Hold sustain pedal (CC64=127), release key -> stays sustained
    midi.injectControlChange(64, 127, false);
    midi.injectNote(60, 0, false);
    midi.getKeyStates(states, sustain, lAvg, rAvg);
    EXPECT_FALSE(states[60].pressed);
    EXPECT_TRUE(states[60].sustained);
    EXPECT_TRUE(sustain);

    // Release sustain pedal -> note clears cleanly
    midi.injectControlChange(64, 0, false);
    midi.getKeyStates(states, sustain, lAvg, rAvg);
    EXPECT_FALSE(states[60].sustained);
    EXPECT_FALSE(sustain);

    // Device enumeration & clean release must be crash-free
    auto devs = midi.enumerateDevices();
    (void)devs;
    midi.releaseAllNotes();
    midi.closeDevice();
    midi.closeOutput();
}
