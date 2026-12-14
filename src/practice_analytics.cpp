#include "practice_analytics.h"

#include <algorithm>
#include <cmath>

namespace piano {

namespace {

double computeBarBeats(const SongData& song) {
    double b = static_cast<double>(song.beatsPerBar) * (4.0 / std::max(1, song.beatUnit));
    return (b > 0.0) ? b : 4.0;
}

float computeHeatScore(double errorRate, double meanAbsTimingMs) {
    // Error rate carries 70% weight; timing drift above 45ms carries 30% weight (saturates at 220ms)
    double timingPenalty = std::clamp((meanAbsTimingMs - 45.0) / 175.0, 0.0, 1.0);
    double h = std::clamp(errorRate * 0.78 + timingPenalty * 0.35, 0.0, 1.0);
    return static_cast<float>(h);
}

} // namespace

std::vector<MeasureHeatmapCell> computeMeasureHeatmap(
    const SongData& song,
    const std::vector<int>& measureMistakes,
    const std::vector<NoteTimingSample>& timingSamples) {
    double bb = computeBarBeats(song);
    int totalBars = std::max(1, static_cast<int>(std::ceil(song.totalBeats / std::max(0.5, bb))));
    std::vector<MeasureHeatmapCell> cells(totalBars);
    for (int i = 0; i < totalBars; ++i) {
        cells[i].measureIdx = i;
        if (i < static_cast<int>(measureMistakes.size())) {
            cells[i].wrongNotes = std::max(0, measureMistakes[i]);
        }
    }

    for (const auto& n : song.notes) {
        int m = std::clamp(static_cast<int>(std::floor((n.startBeat + 1e-4) / bb)), 0, totalBars - 1);
        cells[m].expectedNotes++;
    }

    std::vector<double> absSum(totalBars, 0.0);
    std::vector<double> signedSum(totalBars, 0.0);
    std::vector<int> sampleCount(totalBars, 0);

    for (const auto& s : timingSamples) {
        if (s.measureIdx < 0 || s.measureIdx >= totalBars) continue;
        if (s.hit) {
            cells[s.measureIdx].hitNotes++;
            absSum[s.measureIdx] += std::fabs(s.timingOffsetMs);
            signedSum[s.measureIdx] += s.timingOffsetMs;
            sampleCount[s.measureIdx]++;
        }
    }

    for (int i = 0; i < totalBars; ++i) {
        auto& c = cells[i];
        int denom = std::max(1, c.expectedNotes + c.wrongNotes);
        c.errorRate = std::clamp(static_cast<double>(c.wrongNotes) / denom, 0.0, 1.0);
        if (sampleCount[i] > 0) {
            c.meanAbsTimingMs = absSum[i] / sampleCount[i];
            c.meanSignedTimingMs = signedSum[i] / sampleCount[i];
        }
        c.heat01 = computeHeatScore(c.errorRate, c.meanAbsTimingMs);
    }
    return cells;
}

std::vector<MeasureHeatmapCell> analyzeRecordedMidiAgainstSong(
    const SongData& song,
    const std::vector<RecordedMidiEvent>& recEvents,
    int bpm,
    int transposeSemitones) {
    double bb = computeBarBeats(song);
    int totalBars = std::max(1, static_cast<int>(std::ceil(song.totalBeats / std::max(0.5, bb))));
    std::vector<MeasureHeatmapCell> cells(totalBars);
    for (int i = 0; i < totalBars; ++i) cells[i].measureIdx = i;

    for (const auto& n : song.notes) {
        int m = std::clamp(static_cast<int>(std::floor((n.startBeat + 1e-4) / bb)), 0, totalBars - 1);
        cells[m].expectedNotes++;
    }

    struct RecNoteOn {
        double timeSec;
        int midi;
        bool matched = false;
    };
    std::vector<RecNoteOn> recOns;
    for (const auto& ev : recEvents) {
        uint8_t type = ev.status & 0xF0;
        if (type == 0x90 && ev.data2 > 0) {
            recOns.push_back({ ev.timeSec, static_cast<int>(ev.data1), false });
        }
    }
    if (recOns.empty() || song.notes.empty()) return cells;

    double effBpm = std::clamp(static_cast<double>(bpm > 0 ? bpm : song.defaultBpm), 20.0, 260.0);
    double secPerBeat = 60.0 / effBpm;
    // Align first recorded note with first score note to handle lead-in silence gracefully
    double firstRecSec = recOns.front().timeSec;
    double firstScoreSec = song.notes.front().startBeat * secPerBeat;
    double timeShiftSec = firstRecSec - firstScoreSec;

    std::vector<double> absSum(totalBars, 0.0);
    std::vector<double> signedSum(totalBars, 0.0);
    std::vector<int> matchedCount(totalBars, 0);

    constexpr double kMatchWindowSec = 0.35; // +-350ms matching tolerance

    for (const auto& sn : song.notes) {
        int m = std::clamp(static_cast<int>(std::floor((sn.startBeat + 1e-4) / bb)), 0, totalBars - 1);
        int expectedMidi = std::clamp(sn.midiNote + transposeSemitones, 21, 108);
        double expectedSec = sn.startBeat * secPerBeat;

        int bestIdx = -1;
        double bestAbsErr = 1e9;
        for (size_t j = 0; j < recOns.size(); ++j) {
            if (recOns[j].matched || recOns[j].midi != expectedMidi) continue;
            double recRelSec = recOns[j].timeSec - timeShiftSec;
            double absErr = std::fabs(recRelSec - expectedSec);
            if (absErr <= kMatchWindowSec && absErr < bestAbsErr) {
                bestAbsErr = absErr;
                bestIdx = static_cast<int>(j);
            }
        }
        if (bestIdx >= 0) {
            recOns[bestIdx].matched = true;
            double signedMs = ((recOns[bestIdx].timeSec - timeShiftSec) - expectedSec) * 1000.0;
            cells[m].hitNotes++;
            absSum[m] += std::fabs(signedMs);
            signedSum[m] += signedMs;
            matchedCount[m]++;
        } else {
            // Missed score note counts as error in this measure
            cells[m].wrongNotes++;
        }
    }

    // Extra unmatched wrong pitches pressed by player
    for (const auto& r : recOns) {
        if (r.matched) continue;
        double relBeat = std::max(0.0, (r.timeSec - timeShiftSec) / secPerBeat);
        int m = std::clamp(static_cast<int>(std::floor(relBeat / bb)), 0, totalBars - 1);
        cells[m].wrongNotes++;
    }

    for (int i = 0; i < totalBars; ++i) {
        auto& c = cells[i];
        int denom = std::max(1, c.expectedNotes + c.wrongNotes);
        c.errorRate = std::clamp(static_cast<double>(c.wrongNotes) / denom, 0.0, 1.0);
        if (matchedCount[i] > 0) {
            c.meanAbsTimingMs = absSum[i] / matchedCount[i];
            c.meanSignedTimingMs = signedSum[i] / matchedCount[i];
        }
        c.heat01 = computeHeatScore(c.errorRate, c.meanAbsTimingMs);
    }
    return cells;
}

WeakLoopRecommendation findWeakestLoopWindow(
    const std::vector<MeasureHeatmapCell>& cells,
    int maxBars) {
    WeakLoopRecommendation rec{};
    if (cells.empty()) return rec;
    maxBars = std::clamp(maxBars, 1, static_cast<int>(cells.size()));

    // Find hottest measure first
    int peakIdx = -1;
    float peakHeat = 0.0f;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (cells[i].heat01 > peakHeat) {
            peakHeat = cells[i].heat01;
            peakIdx = static_cast<int>(i);
        }
    }
    if (peakIdx < 0 || peakHeat < 0.12f) {
        return rec; // No significant weak measures detected
    }

    // Expand contiguous window around peakIdx up to maxBars while neighbors are warm (>= 0.20)
    int startM = peakIdx;
    int endM = peakIdx;
    while (endM - startM + 1 < maxBars) {
        float leftHeat = (startM > 0) ? cells[startM - 1].heat01 : 0.0f;
        float rightHeat = (endM + 1 < static_cast<int>(cells.size())) ? cells[endM + 1].heat01 : 0.0f;
        if (leftHeat < 0.18f && rightHeat < 0.18f) break;
        if (rightHeat >= leftHeat) endM++;
        else startM--;
    }

    rec.valid = true;
    rec.startMeasure = startM;
    rec.endMeasure = endM;
    rec.maxHeat01 = peakHeat;
    // Higher heat -> slower initial practice speed (60%..85%)
    rec.suggestedStartSpeedPct = (peakHeat >= 0.65f) ? 65 : (peakHeat >= 0.40f ? 75 : 85);

    std::wstring timingHint;
    if (std::fabs(cells[peakIdx].meanSignedTimingMs) >= 55.0) {
        timingHint = (cells[peakIdx].meanSignedTimingMs < 0.0)
            ? L"（偏抢拍）" : L"（偏拖拍）";
    }
    rec.summary = L"建议重点攻克第 " + std::to_wstring(startM + 1) +
                  (endM > startM ? (L"–" + std::to_wstring(endM + 1)) : L"") +
                  L" 小节" + timingHint + L"，从 " +
                  std::to_wstring(rec.suggestedStartSpeedPct) + L"% 渐进提速";
    return rec;
}

} // namespace piano
