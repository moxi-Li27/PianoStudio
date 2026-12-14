#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace piano {

struct NoteInfo {
    int midiNote;          // 21..108
    int pitchClass;        // 0..11 (C=0)
    int octave;            // 0..8
    int diatonicStep;      // C0 = 0, D0 = 1, ..., C4 = 28
    bool isBlackKey;
    bool isSharp;
    std::wstring nameSharp;   // e.g. L"C4", L"F#4"
    std::wstring nameFlat;    // e.g. L"C4", L"Gb4"
    std::wstring solfege;     // e.g. L"Do", L"Fa#"
};

struct ChordResult {
    bool valid = false;
    std::wstring symbol;      // e.g. L"Cmaj7", L"Am/E"
    std::wstring chineseName; // e.g. L"C 大七和弦"
    std::wstring noteList;    // e.g. L"C · E · G · B"
    int rootPc = -1;
};

struct ScalePreset {
    std::wstring name;        // e.g. L"C 大调"
    std::wstring shortName;   // e.g. L"C大"
    int rootPc;               // 0..11, -1 for None
    bool isMinor;
    bool preferFlats;
    std::array<bool, 12> pitchClasses{};
};

class MusicTheory {
public:
    static bool isBlackKey(int midiNote);
    static NoteInfo getNoteInfo(int midiNote, bool preferFlats = false);
    static std::wstring pitchClassName(int pc, bool preferFlats = false);
    static std::wstring solfegeName(int pc);
    static ChordResult detectChord(const std::vector<int>& activeMidiNotes, bool preferFlats = false);
    static const std::vector<ScalePreset>& getScalePresets();
    static bool isNoteInScale(int midiNote, int scaleIndex);

    // Diatonic step for staff positioning:
    // Treble staff lines: E4(30), G4(32), B4(34), D5(36), F5(38)
    // Bass staff lines:   G2(18), B2(20), D3(22), F3(24), A3(26)
    // Middle C (C4) = 28
    static int getDiatonicStep(int midiNote, bool preferFlats = false);
    static int getAccidental(int midiNote, bool preferFlats = false); // 0=none, +1=sharp, -1=flat

    // Transpose key signature fifths (-7..+7) by semitones (-12..+12) along Circle of Fifths
    static int transposedKeyFifths(int origFifths, int semitones);
    static std::wstring keySignatureName(int fifths);
};

} // namespace piano
