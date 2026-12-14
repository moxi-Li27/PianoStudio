#pragma once

#include "practice_analytics.h"
#include "practice_bookmarks.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QPainter>
#include <QRectF>
#include <vector>

namespace piano::qtui {

struct SheetOverlayConfig {
    bool showNoteNames = false;         // 音符上方显示音名 (C–B)
    bool showBeatCounts = false;        // 显示拍子计数 (1 & 2 &)
    bool showHeatmap = true;            // 薄弱小节热力图色带
    bool showLyricsAndSections = true;  // 歌词与段落标记
    bool showSolfege = false;           // 唱名辅助 (Do/Re/Mi)
    std::vector<MeasureHeatmapCell> heatmap;
    std::vector<PracticeClip> clips;
    std::vector<MeasureNote> measureNotes;
};

// Independent score-overlay renderer (keeps sheet_music_widget.cpp strictly slim!)
class SheetOverlayLayer {
public:
    // Paint per-measure backdrop: weak-measure heatmap wash, section pill, bookmark & note badges
    static void paintMeasureBackdrop(QPainter& p,
                                     const SongData& song,
                                     const SheetOverlayConfig& cfg,
                                     const DesignPalette& pal,
                                     int measureIdx,
                                     float bx0,
                                     float bx1,
                                     float topLineY,
                                     float botLineY);

    // Paint per-measure foreground: beat counts (1 & 2 &), note names (C-B), and lyrics
    static void paintMeasureForeground(QPainter& p,
                                       const SongData& song,
                                       const SheetOverlayConfig& cfg,
                                       const DesignPalette& pal,
                                       int measureIdx,
                                       double mStart,
                                       double mEnd,
                                       double barBeats,
                                       float bx0,
                                       float notePadL,
                                       float usableW,
                                       float stepH,
                                       float topLineY,
                                       float trebleE4Y,
                                       float midY,
                                       float bassA3Y,
                                       float botLineY);

    // Paint a single beat-count ruler across [bx0 + notePadL, bx0 + notePadL + usableW]
    static void paintBeatCountRuler(QPainter& p,
                                    const SongData& song,
                                    const DesignPalette& pal,
                                    float xStart,
                                    float usableW,
                                    float yTop);

    // Convert heat01 [0..1] into subtle high-contrast score-friendly wash color
    static QColor heatColorForSeverity(float heat01, const DesignPalette& pal);
};

} // namespace piano::qtui
