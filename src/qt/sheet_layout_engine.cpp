#include "sheet_layout_engine.h"
#include "music_theory.h"

#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

QString starsGlyph(int stars) {
    QString s;
    for (int i = 0; i < 3; ++i) s += (i < stars) ? QStringLiteral("★") : QStringLiteral("☆");
    return s;
}

int keyAccidentalForDiatonic(int diatonicPc /*0=C..6=B*/, int fifths) {
    static const int kSharpOrder[7] = { 3, 0, 4, 1, 5, 2, 6 }; // F C G D A E B
    static const int kFlatOrder[7]  = { 6, 2, 5, 1, 4, 0, 3 }; // B E A D G C F
    if (fifths > 0) {
        int n = std::min(7, fifths);
        for (int i = 0; i < n; ++i) if (kSharpOrder[i] == diatonicPc) return +1;
    } else if (fifths < 0) {
        int n = std::min(7, -fifths);
        for (int i = 0; i < n; ++i) if (kFlatOrder[i] == diatonicPc) return -1;
    }
    return 0;
}

int displayedAccidental(int midiNote, int fifths) {
    bool preferFlats = (fifths < 0);
    int step = MusicTheory::getDiatonicStep(midiNote, preferFlats);
    int pc = ((step % 7) + 7) % 7;
    int noteAcc = MusicTheory::getAccidental(midiNote, preferFlats);
    int keyAcc = keyAccidentalForDiatonic(pc, fifths);
    if (noteAcc == keyAcc) return 0;
    if (noteAcc == 0) return 2;
    return noteAcc;
}

QString keySignatureLabel(int fifths) {
    static const char* kNames[15] = {
        "C♭", "G♭", "D♭", "A♭", "E♭", "B♭", "F",
        "C",
        "G", "D", "A", "E", "B", "F♯", "C♯"
    };
    int idx = std::clamp(fifths + 7, 0, 14);
    if (fifths == 0) return QStringLiteral("C 大调");
    return QStringLiteral("%1 大调 (%2%3)")
        .arg(QString::fromUtf8(kNames[idx]))
        .arg(std::abs(fifths))
        .arg(fifths > 0 ? QStringLiteral("♯") : QStringLiteral("♭"));
}

void drawTaperedTieArc(QPainter& p, float x1, float x2, float y, bool curveUp, float stepH, const QColor& col) {
    float span = std::max(8.0f, x2 - x1);
    float dir = curveUp ? -1.0f : 1.0f;
    float archH = std::clamp(span * 0.17f, stepH * 1.15f, stepH * 2.5f);
    float midThick = std::clamp(stepH * 0.36f, 1.8f, 2.8f);
    float yStart = y + dir * (stepH * 0.85f);
    float cx1 = x1 + span * 0.28f;
    float cx2 = x2 - span * 0.28f;

    QPainterPath path;
    path.moveTo(x1, yStart);
    path.cubicTo(cx1, yStart + dir * (archH + midThick * 0.5f),
                 cx2, yStart + dir * (archH + midThick * 0.5f),
                 x2, yStart);
    path.cubicTo(cx2, yStart + dir * (archH - midThick * 0.5f),
                 cx1, yStart + dir * (archH - midThick * 0.5f),
                 x1, yStart);
    path.closeSubpath();

    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawPath(path);
    p.restore();
}

QPointF FullScoreLayout::pageOrigin(int pageIdx, float viewportW, float scrollY) const {
    if (useTwoPage) {
        int sp = pageIdx / 2;
        int col = pageIdx % 2;
        float spreadW = pageW * 2.0f + spreadGapX;
        float spreadLeft = (viewportW - spreadW) * 0.5f;
        float px = spreadLeft + col * (pageW + spreadGapX);
        float py = outerPadY + sp * (pageH + spreadGapY) - scrollY;
        return QPointF(px, py);
    }
    return QPointF((viewportW - pageW) * 0.5f, outerPadY - scrollY);
}

FullScoreLayout computeFullScoreLayout(const SongData& song,
                                       float W,
                                       float H,
                                       float zoomScale,
                                       bool twoPageSpread) {
    FullScoreLayout L{};
    L.barBeats = static_cast<double>(song.beatsPerBar) * (4.0 / std::max(1, song.beatUnit));
    if (L.barBeats <= 0.0) L.barBeats = 4.0;
    L.totalBars = std::max(1, static_cast<int>(std::ceil(song.totalBeats / L.barBeats)));
    L.pageH = std::max(360.0f, H - L.outerPadY * 2.0f);

    const bool canTwoPage = twoPageSpread && (W >= 920.0f);

    const float singleStepH = 6.5f * zoomScale;
    const float singleSysH  = 222.0f * zoomScale;
    const float singlePageW = std::clamp(W - 36.0f, std::min(W - 12.0f, 520.0f), 940.0f);
    int singleBarsPerSys = (singlePageW >= 800.0f && zoomScale <= 1.12f) ? 3 : 2;
    if (L.totalBars <= 4 && singlePageW >= 720.0f && zoomScale <= 1.05f) {
        singleBarsPerSys = std::min(L.totalBars, 3);
    }
    int singleNumSystems = (L.totalBars + singleBarsPerSys - 1) / singleBarsPerSys;
    int singleSysOnPage0 = std::max(1, static_cast<int>(std::floor((L.pageH - L.pageTopInner - L.titleHeaderH - L.footerH) / singleSysH)));

    L.useTwoPage = canTwoPage && (singleNumSystems > singleSysOnPage0);
    L.pageW = singlePageW;
    L.stepH = singleStepH;
    L.systemH = singleSysH;
    L.barsPerSys = singleBarsPerSys;
    L.pageMarginX = 34.0f;

    if (L.useTwoPage) {
        L.pageW = std::min((W - L.outerPadX * 2.0f - L.spreadGapX) * 0.5f, 680.0f);
        L.stepH = 5.9f * zoomScale;
        L.systemH = 198.0f * zoomScale;
        L.barsPerSys = (L.pageW >= 610.0f && zoomScale <= 1.05f) ? 3 : 2;
        L.pageMarginX = 28.0f;
    }

    L.lineGap = L.stepH * 2.0f;
    L.numSystems = (L.totalBars + L.barsPerSys - 1) / L.barsPerSys;
    L.sysOnPage0 = std::max(1, static_cast<int>(std::floor((L.pageH - L.pageTopInner - L.titleHeaderH - L.footerH) / L.systemH)));
    L.sysPerPage = std::max(1, static_cast<int>(std::floor((L.pageH - L.pageTopInner - L.footerH) / L.systemH)));

    L.sysPlace.resize(L.numSystems);
    L.totalPages = 1;
    int pIdx = 0, slot = 0;
    for (int s = 0; s < L.numSystems; ++s) {
        int cap = (pIdx == 0) ? L.sysOnPage0 : L.sysPerPage;
        if (slot >= cap) {
            pIdx++;
            slot = 0;
        }
        L.sysPlace[s] = { pIdx, slot };
        slot++;
        L.totalPages = pIdx + 1;
    }

    const int pagesPerSpread = L.useTwoPage ? 2 : 1;
    L.numSpreads = (L.totalPages + pagesPerSpread - 1) / pagesPerSpread;

    const float singleTotalH = L.outerPadY + L.titleHeaderH + L.numSystems * L.systemH + L.footerH + 24.0f;
    const float spreadTotalH = L.outerPadY * 2.0f + L.numSpreads * L.pageH + std::max(0, L.numSpreads - 1) * L.spreadGapY;
    L.totalContentH = L.useTwoPage ? spreadTotalH : std::max(L.pageH + L.outerPadY * 2.0f, singleTotalH);
    L.maxScrollY = std::max(0.0f, L.totalContentH - H);
    return L;
}

} // namespace piano::qtui
