#pragma once

#include "song_library.h"

#include <QColor>
#include <QPainter>
#include <QPointF>
#include <QString>
#include <vector>

namespace piano::qtui {

// Pure score engraving / music-notation layout helpers (decoupled from widget rendering).
QString starsGlyph(int stars);
int keyAccidentalForDiatonic(int diatonicPc /*0=C..6=B*/, int fifths);
int displayedAccidental(int midiNote, int fifths);
QString keySignatureLabel(int fifths);
void drawTaperedTieArc(QPainter& p, float x1, float x2, float y, bool curveUp, float stepH, const QColor& col);

struct SheetSysPlacement {
    int pageIdx = 0;
    int slotInPage = 0;
};

struct FullScoreLayout {
    double barBeats = 4.0;
    int totalBars = 1;

    float outerPadX = 18.0f;
    float outerPadY = 12.0f;
    float spreadGapX = 20.0f;
    float spreadGapY = 22.0f;
    float titleHeaderH = 66.0f;
    float footerH = 26.0f;
    float pageTopInner = 16.0f;
    float pageH = 360.0f;

    bool useTwoPage = false;
    float pageW = 600.0f;
    float stepH = 6.5f;
    float lineGap = 13.0f;
    float systemH = 222.0f;
    int barsPerSys = 2;
    float pageMarginX = 34.0f;

    int numSystems = 1;
    int sysOnPage0 = 1;
    int sysPerPage = 1;
    int totalPages = 1;
    int numSpreads = 1;
    float totalContentH = 400.0f;
    float maxScrollY = 0.0f;

    std::vector<SheetSysPlacement> sysPlace;

    QPointF pageOrigin(int pageIdx, float viewportW, float scrollY) const;
};

FullScoreLayout computeFullScoreLayout(const SongData& song,
                                       float viewportW,
                                       float viewportH,
                                       float zoomScale,
                                       bool twoPageSpread);

} // namespace piano::qtui
