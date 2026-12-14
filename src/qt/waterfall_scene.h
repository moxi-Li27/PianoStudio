#pragma once

#include "music_theory.h"
#include "practice_engine.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QColor>
#include <QRectF>
#include <QString>
#include <array>
#include <vector>

namespace piano::qtui {

struct WaterfallHitBurst {
    int midi = 60;
    bool isLeft = false;
    float age = 0.0f;
};

struct WaterfallSceneSnapshot {
    const SongData* song = nullptr;
    std::vector<RuntimeNoteState> states;
    double currentBeat = -1.5;
    PracticeHandMode handMode = PracticeHandMode::BothHands;
    int transposeSemitones = 0;
    double loopA = -1.0;
    double loopB = -1.0;
    bool isWaiting = false;
    int countInBeatLeft = 0;
    QString timingText;
    int timingState = 0;
    bool finished = false;
    int accuracyPct = 0;
    int starsEarned = 0;
    int worstMeasureIdx = -1;
    int worstMeasureMistakes = 0;
};

inline QString waterfallFingerCircled(int f) {
    static const QString kF[6] = { "", QStringLiteral("①"), QStringLiteral("②"),
                                   QStringLiteral("③"), QStringLiteral("④"), QStringLiteral("⑤") };
    return (f >= 1 && f <= 5) ? kF[f] : QString();
}

inline QString waterfallStarsText(int stars) {
    QString s;
    for (int i = 0; i < 3; ++i) s += (i < stars) ? QStringLiteral("★") : QStringLiteral("☆");
    return s;
}

// Fast zero-allocation lookup table for MIDI 21..108 note labels (avoids per-frame wstring->QString churn)
inline const QString& cachedWaterfallNoteLabel(int midiNote, bool showSolfege, bool preferFlats) {
    static const auto kTable = []() {
        // [mode: 0=sharp, 1=flat, 2=solfege][midi: 0..127]
        std::array<std::array<QString, 128>, 3> tbl{};
        for (int m = 21; m <= 108; ++m) {
            NoteInfo ns = MusicTheory::getNoteInfo(m, false);
            NoteInfo nf = MusicTheory::getNoteInfo(m, true);
            tbl[0][m] = QString::fromStdWString(ns.nameSharp);
            tbl[1][m] = QString::fromStdWString(nf.nameFlat);
            tbl[2][m] = QString::fromStdWString(ns.solfege);
        }
        return tbl;
    }();
    static const QString kEmpty;
    if (midiNote < 21 || midiNote > 108) return kEmpty;
    int mode = showSolfege ? 2 : (preferFlats ? 1 : 0);
    return kTable[mode][midiNote];
}

} // namespace piano::qtui
