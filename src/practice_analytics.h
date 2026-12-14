#pragma once

#include "practice_engine.h"
#include "recorder.h"
#include "song_library.h"

#include <string>
#include <vector>

namespace piano {

struct MeasureHeatmapCell {
    int measureIdx = 0;             // 0-based measure index
    int expectedNotes = 0;          // total notes in this measure
    int hitNotes = 0;               // matched notes
    int wrongNotes = 0;             // mistakes / missed notes
    double errorRate = 0.0;         // [0.0..1.0]
    double meanAbsTimingMs = 0.0;   // average |offset| in ms
    double meanSignedTimingMs = 0.0;// negative = rushing (抢拍), positive = dragging (拖拍)
    float heat01 = 0.0f;            // combined severity [0.0 = clean .. 1.0 = critical weak measure]
};

struct WeakLoopRecommendation {
    bool valid = false;
    int startMeasure = 0;           // 0-based inclusive
    int endMeasure = 0;             // 0-based inclusive
    int suggestedStartSpeedPct = 75;
    float maxHeat01 = 0.0f;
    std::wstring summary;
};

// Compute per-measure weak-spot heatmap from live PracticeEngine mistakes + timing samples
std::vector<MeasureHeatmapCell> computeMeasureHeatmap(
    const SongData& song,
    const std::vector<int>& measureMistakes,
    const std::vector<NoteTimingSample>& timingSamples);

// Analyze a recorded MidiRecorder take directly against a SongData score (pitch + timing offset)
std::vector<MeasureHeatmapCell> analyzeRecordedMidiAgainstSong(
    const SongData& song,
    const std::vector<RecordedMidiEvent>& recEvents,
    int bpm,
    int transposeSemitones = 0);

// Pick the highest-priority contiguous weak measure window (1..maxBars bars) for targeted A-B ramp looping
WeakLoopRecommendation findWeakestLoopWindow(
    const std::vector<MeasureHeatmapCell>& cells,
    int maxBars = 4);

} // namespace piano
