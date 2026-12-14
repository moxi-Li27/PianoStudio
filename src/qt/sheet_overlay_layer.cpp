#include "sheet_overlay_layer.h"
#include "music_theory.h"

#include <algorithm>
#include <cmath>

namespace piano::qtui {

QColor SheetOverlayLayer::heatColorForSeverity(float heat01, const DesignPalette& pal) {
    float h = std::clamp(heat01, 0.0f, 1.0f);
    if (h < 0.12f) return QColor(0, 0, 0, 0);
    if (h < 0.42f) {
        // Warm amber for mild drift / occasional slip
        QColor c(228, 168, 52);
        c.setAlphaF(0.08f + 0.14f * ((h - 0.12f) / 0.30f));
        return c;
    }
    // Soft crimson/coral wash for critical weak measures
    QColor c = pal.statusRecord;
    c.setAlphaF(0.14f + 0.18f * ((h - 0.42f) / 0.58f));
    return c;
}

void SheetOverlayLayer::paintMeasureBackdrop(QPainter& p,
                                             const SongData& song,
                                             const SheetOverlayConfig& cfg,
                                             const DesignPalette& pal,
                                             int measureIdx,
                                             float bx0,
                                             float bx1,
                                             float topLineY,
                                             float botLineY) {
    const float barW = bx1 - bx0;

    // 1. Weak-measure heatmap background tint + top heat strip
    if (cfg.showHeatmap && measureIdx >= 0 && measureIdx < static_cast<int>(cfg.heatmap.size())) {
        const auto& cell = cfg.heatmap[measureIdx];
        if (cell.heat01 >= 0.12f) {
            QColor wash = heatColorForSeverity(cell.heat01, pal);
            p.fillRect(QRectF(bx0, topLineY - 8.0f, barW, (botLineY - topLineY) + 16.0f), wash);

            // Crisp top severity indicator bar (never touches staff lines)
            QColor barC = (cell.heat01 >= 0.42f) ? pal.statusRecord : QColor(228, 168, 52);
            barC.setAlphaF(0.85f);
            p.fillRect(QRectF(bx0 + 1.0f, topLineY - 9.0f, std::max(4.0f, barW - 2.0f), 2.5f), barC);

            // Compact timing tendency micro-tag cleanly below bass staff left edge (zero collision with top beat/note labels)
            if (std::fabs(cell.meanSignedTimingMs) >= 55.0 && barW >= 100.0f) {
                QString drift = (cell.meanSignedTimingMs < 0.0) ? QStringLiteral("← 抢拍") : QStringLiteral("拖拍 →");
                p.setFont(QFont("Microsoft YaHei UI", 7, QFont::DemiBold));
                p.setPen(barC);
                p.drawText(QRectF(bx0 + 4.0f, botLineY + 6.0f, 48.0f, 14.0f),
                           Qt::AlignLeft | Qt::AlignVCenter, drift);
            }
        }
    }

    // 2. Section markers ([A], [主歌], etc.)
    if (cfg.showLyricsAndSections) {
        for (const auto& sec : song.sections) {
            if (sec.measureIdx != measureIdx || sec.label.empty()) continue;
            QString txt = QString::fromStdWString(sec.label);
            p.setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
            float pillW = std::clamp(static_cast<float>(txt.size()) * 11.0f + 12.0f, 22.0f, std::max(28.0f, barW * 0.55f));
            QRectF pill(bx0 + 24.0f, topLineY - 24.0f, pillW, 15.0f);
            QColor bg = pal.accentBrass;
            bg.setAlphaF(0.18f);
            p.setPen(QPen(pal.accentBrass, 0.9));
            p.setBrush(bg);
            p.drawRoundedRect(pill, 4.0, 4.0);
            p.setPen(pal.accentBrass);
            p.drawText(pill, Qt::AlignCenter, txt);
            break;
        }
    }

    // 3. Clip bookmark & Measure note badges (subtle corner pills)
    bool hasClipStart = false;
    for (const auto& cl : cfg.clips) {
        if (cl.startMeasure == measureIdx) { hasClipStart = true; break; }
    }
    QString noteText;
    for (const auto& mn : cfg.measureNotes) {
        if (mn.measureIdx == measureIdx && !mn.text.empty()) {
            noteText = QString::fromStdWString(mn.text);
            break;
        }
    }

    float badgeX = bx1 - 18.0f;
    if (!noteText.isEmpty()) {
        p.setFont(QFont("Microsoft YaHei UI", 8));
        p.setPen(pal.accentBrass);
        p.drawText(QRectF(badgeX - 18.0f, botLineY + 6.0f, 34.0f, 14.0f), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("📝"));
        badgeX -= 18.0f;
    }
    if (hasClipStart) {
        p.setFont(QFont("Microsoft YaHei UI", 8));
        p.setPen(pal.handLeft);
        p.drawText(QRectF(badgeX - 18.0f, botLineY + 6.0f, 34.0f, 14.0f), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("🔖"));
    }
}

void SheetOverlayLayer::paintBeatCountRuler(QPainter& p,
                                            const SongData& song,
                                            const DesignPalette& pal,
                                            float xStart,
                                            float usableW,
                                            float yTop) {
    int bpb = std::clamp(song.beatsPerBar, 1, 12);
    int slotCount = (usableW >= bpb * 28.0f) ? (bpb * 2) : bpb;
    p.setFont(QFont("Consolas", 7, QFont::Bold));
    for (int i = 0; i < slotCount; ++i) {
        float x = xStart + (static_cast<float>(i) / static_cast<float>(slotCount)) * usableW;
        bool isMainBeat = (slotCount == bpb) || ((i % 2) == 0);
        int beatNum = (slotCount == bpb) ? (i + 1) : ((i / 2) + 1);
        QString label = isMainBeat ? QString::number(beatNum) : QStringLiteral("&");
        QColor c = isMainBeat ? pal.textSecondary : pal.textMuted;
        c.setAlphaF(isMainBeat ? 0.85f : 0.60f);
        p.setPen(c);
        p.drawText(QRectF(x - 8.0f, yTop, 16.0f, 12.0f), Qt::AlignCenter, label);
    }
}

void SheetOverlayLayer::paintMeasureForeground(QPainter& p,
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
                                               float botLineY) {
    (void)measureIdx;
    const float xStart = bx0 + notePadL;

    // 1. Beat counting ruler (1 & 2 & ...) cleanly above measure top bar
    if (cfg.showBeatCounts && barBeats > 0.0) {
        paintBeatCountRuler(p, song, pal, xStart, usableW, topLineY - 24.0f);
    }

    // 2. Note names (C–B / Solfege) cleanly above notes (deduplicated per beat+hand so chords stay legible!)
    if (cfg.showNoteNames && barBeats > 0.0) {
        const bool preferFlats = (song.keyFifths < 0);
        p.setFont(QFont("Microsoft YaHei UI", 7, QFont::DemiBold));

        double lastBeatHand[2] = { -99.0, -99.0 };
        float lastMinYHand[2]  = { 1e9f, 1e9f };
        int lastMidiHand[2]    = { -1, -1 };

        auto flushLabel = [&](int hand) {
            if (lastMidiHand[hand] < 0) return;
            double frac = std::clamp((lastBeatHand[hand] - mStart) / barBeats, 0.0, 0.98);
            float nx = xStart + static_cast<float>(frac) * usableW;
            NoteInfo ni = MusicTheory::getNoteInfo(lastMidiHand[hand], preferFlats);
            QString txt = cfg.showSolfege
                ? QString::fromStdWString(ni.solfege)
                : QString::fromStdWString(MusicTheory::pitchClassName(ni.pitchClass, preferFlats));
            float ly = (hand == 0)
                ? std::max(topLineY - 12.0f, lastMinYHand[0] - stepH * 2.2f)
                : (lastMinYHand[1] - stepH * 2.3f);
            p.setPen(hand == 0 ? pal.handRight : pal.handLeft);
            p.drawText(QRectF(nx - 14.0f, ly - 5.0f, 28.0f, 11.0f), Qt::AlignCenter, txt);
        };

        for (const auto& n : song.notes) {
            if (n.startBeat < mStart - 1e-4 || n.startBeat >= mEnd - 1e-4) continue;
            int h = (n.hand == 1) ? 1 : 0;
            int step = MusicTheory::getDiatonicStep(n.midiNote, preferFlats);
            float ny = (h == 1)
                ? ((step == 28) ? midY : (bassA3Y + (26 - step) * stepH))
                : ((step == 28) ? midY : (trebleE4Y - (step - 30) * stepH));

            if (lastMidiHand[h] >= 0 && std::fabs(n.startBeat - lastBeatHand[h]) <= 0.04) {
                if (ny < lastMinYHand[h]) {
                    lastMinYHand[h] = ny;
                    lastMidiHand[h] = n.midiNote;
                }
            } else {
                flushLabel(h);
                lastBeatHand[h] = n.startBeat;
                lastMinYHand[h] = ny;
                lastMidiHand[h] = n.midiNote;
            }
        }
        flushLabel(0);
        flushLabel(1);
    }

    // 3. Lyrics cleanly below bass staff
    if (cfg.showLyricsAndSections && !song.lyrics.empty() && barBeats > 0.0) {
        p.setFont(QFont("Microsoft YaHei UI", 8));
        p.setPen(pal.textSecondary);
        for (const auto& lyr : song.lyrics) {
            if (lyr.beat < mStart - 1e-4 || lyr.beat >= mEnd - 1e-4) continue;
            double frac = std::clamp((lyr.beat - mStart) / barBeats, 0.0, 0.96);
            float lx = xStart + static_cast<float>(frac) * usableW;
            p.drawText(QRectF(lx - 24.0f, botLineY + 14.0f, 48.0f, 15.0f),
                       Qt::AlignCenter, QString::fromStdWString(lyr.text));
        }
    }
}

} // namespace piano::qtui
