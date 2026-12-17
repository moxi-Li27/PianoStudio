#include "sheet_music_widget.h"
#include "sheet_layout_engine.h"
#include "music_font.h"
#include "music_theory.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

void SheetMusicWidget::drawGrandBrace(QPainter& p, float x, float topY, float botY, const QColor& col) const {
    float midY = (topY + botY) * 0.5f;
    float h = (botY - topY) * 0.5f;
    float w = 9.0f;

    QPainterPath brace;
    brace.moveTo(x, topY);
    brace.cubicTo(x - w * 1.1f, topY + h * 0.20f, x - w * 0.1f, midY - h * 0.18f, x - w * 1.25f, midY);
    brace.cubicTo(x - w * 0.1f, midY + h * 0.18f, x - w * 1.1f, botY - h * 0.20f, x, botY);

    p.setPen(QPen(col, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(brace);
}

void SheetMusicWidget::drawTrebleClef(QPainter& p, float x, float gLineY, float s, const QColor& col) const {
    if (MusicFont::isLoaded()) {
        p.setFont(MusicFont::fontForStaff(s));
        p.setPen(col);
        p.drawText(QPointF(x - s * 1.9f, gLineY), MusicFont::gClef());
        return;
    }
    QPainterPath path;
    path.moveTo(x + s * 0.4f, gLineY + s * 0.2f);
    path.cubicTo(x - s * 1.4f, gLineY - s * 1.8f, x + s * 2.2f, gLineY - s * 2.2f, x + s * 1.8f, gLineY + s * 0.5f);
    path.cubicTo(x + s * 1.5f, gLineY + s * 2.4f, x - s * 2.3f, gLineY + s * 2.3f, x - s * 2.0f, gLineY - s * 0.8f);
    path.cubicTo(x - s * 1.7f, gLineY - s * 3.8f, x + s * 1.8f, gLineY - s * 6.5f, x + s * 0.6f, gLineY - s * 8.6f);
    path.cubicTo(x - s * 0.6f, gLineY - s * 9.8f, x - s * 1.3f, gLineY - s * 6.5f, x + s * 0.2f, gLineY + s * 3.8f);
    path.cubicTo(x + s * 0.4f, gLineY + s * 5.2f, x - s * 1.4f, gLineY + s * 5.5f, x - s * 1.3f, gLineY + s * 4.1f);
    p.setPen(QPen(col, std::max(1.5f, s * 0.26f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawEllipse(QPointF(x - s * 1.1f, gLineY + s * 4.1f), s * 0.42f, s * 0.42f);
}

void SheetMusicWidget::drawBassClef(QPainter& p, float x, float fLineY, float s, const QColor& col) const {
    if (MusicFont::isLoaded()) {
        p.setFont(MusicFont::fontForStaff(s));
        p.setPen(col);
        p.drawText(QPointF(x - s * 1.9f, fLineY), MusicFont::fClef());
        return;
    }
    QPainterPath path;
    path.moveTo(x - s * 1.1f, fLineY + s * 0.2f);
    path.cubicTo(x - s * 1.6f, fLineY - s * 2.6f, x + s * 2.2f, fLineY - s * 2.6f, x + s * 1.9f, fLineY + s * 0.6f);
    path.cubicTo(x + s * 1.6f, fLineY + s * 3.4f, x - s * 0.4f, fLineY + s * 4.8f, x - s * 1.8f, fLineY + s * 5.6f);
    p.setPen(QPen(col, std::max(1.7f, s * 0.30f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawEllipse(QPointF(x - s * 0.9f, fLineY + s * 0.1f), s * 0.58f, s * 0.58f);
    p.drawEllipse(QPointF(x + s * 2.7f, fLineY - s * 0.95f), s * 0.36f, s * 0.36f);
    p.drawEllipse(QPointF(x + s * 2.7f, fLineY + s * 0.95f), s * 0.36f, s * 0.36f);
}

void SheetMusicWidget::drawKeySignature(QPainter& p, float x, float trebleE4Y, float bassA3Y,
                                        float stepH, int fifths, const QColor& col) const {
    if (fifths == 0) return;
    static const int kTrebleSharps[7] = { 38, 35, 39, 36, 33, 37, 34 }; // F5,C5,G5,D5,A4,E5,B4
    static const int kBassSharps[7]   = { 24, 21, 25, 22, 19, 23, 20 }; // F3,C3,G3,D3,A2,E3,B2
    static const int kTrebleFlats[7]  = { 34, 37, 33, 36, 32, 35, 31 }; // B4,E5,A4,D5,G4,C5,F4
    static const int kBassFlats[7]    = { 20, 23, 19, 22, 18, 21, 17 }; // B2,E3,A2,D3,G2,C3,F2

    int n = std::min(7, std::abs(fifths));
    p.setPen(col);
    if (MusicFont::isLoaded()) {
        p.setFont(MusicFont::fontForStaff(stepH));
        QString sym = (fifths > 0) ? MusicFont::accSharp() : MusicFont::accFlat();
        for (int i = 0; i < n; ++i) {
            int ts = (fifths > 0) ? kTrebleSharps[i] : kTrebleFlats[i];
            int bs = (fifths > 0) ? kBassSharps[i]   : kBassFlats[i];
            float ty = trebleE4Y - (ts - 30) * stepH;
            float by = bassA3Y + (26 - bs) * stepH;
            float sx = x + i * (stepH * 1.95f);
            p.drawText(QPointF(sx, ty), sym);
            p.drawText(QPointF(sx, by), sym);
        }
        return;
    }
    QString sym = (fifths > 0) ? QStringLiteral("♯") : QStringLiteral("♭");
    p.setFont(QFont("Segoe UI Symbol", std::max(9, static_cast<int>(stepH * 2.0f)), QFont::Bold));
    p.setPen(col);

    for (int i = 0; i < n; ++i) {
        int ts = (fifths > 0) ? kTrebleSharps[i] : kTrebleFlats[i];
        int bs = (fifths > 0) ? kBassSharps[i]   : kBassFlats[i];
        float ty = trebleE4Y - (ts - 30) * stepH;
        float by = bassA3Y + (26 - bs) * stepH;
        float sx = x + i * (stepH * 1.9f);
        p.drawText(QRectF(sx - 6, ty - 12, 14, 24), Qt::AlignCenter, sym);
        p.drawText(QRectF(sx - 6, by - 12, 14, 24), Qt::AlignCenter, sym);
    }
}

void SheetMusicWidget::drawEngravedNote(QPainter& p, float nx, float ny, int step, int acc, double durBeat,
                                        bool isBass, int finger, int midiNote, bool preferFlats,
                                        float stepH, float midY, float trebleE4Y, float bassA3Y,
                                        const ThemeSpec& pal, const QColor& col, bool glowRing) const {
    float rx = stepH * 1.24f;
    float ry = stepH * 0.88f;

    // 1. Ledger lines
    p.setPen(QPen(pal.staffLine, 1.1));
    if (!isBass) {
        if (step <= 28) {
            for (int s = 28; s >= step; s -= 2) {
                float ly = (s == 28) ? midY : (trebleE4Y - (s - 30) * stepH);
                p.drawLine(QPointF(nx - rx * 1.6f, ly), QPointF(nx + rx * 1.6f, ly));
            }
        } else if (step >= 40) {
            for (int s = 40; s <= step; s += 2) {
                float ly = trebleE4Y - (s - 30) * stepH;
                p.drawLine(QPointF(nx - rx * 1.6f, ly), QPointF(nx + rx * 1.6f, ly));
            }
        }
    } else {
        if (step >= 28) {
            for (int s = 28; s <= step; s += 2) {
                float ly = (s == 28) ? midY : (bassA3Y + (26 - s) * stepH);
                p.drawLine(QPointF(nx - rx * 1.6f, ly), QPointF(nx + rx * 1.6f, ly));
            }
        } else if (step <= 16) {
            for (int s = 16; s >= step; s -= 2) {
                float ly = bassA3Y + (26 - s) * stepH;
                p.drawLine(QPointF(nx - rx * 1.6f, ly), QPointF(nx + rx * 1.6f, ly));
            }
        }
    }

    // 2. Waiting glow halo
    if (glowRing) {
        QColor rc = pal.accentBg;
        rc.setAlphaF(0.42);
        p.setPen(QPen(rc, 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(nx, ny), rx * 1.75f, ry * 1.85f);
    }

    // 3. Accidental symbol
    if (acc != 0) {
        p.setPen(col);
        if (MusicFont::isLoaded()) {
            p.setFont(MusicFont::fontForStaff(stepH));
            QString aSym = (acc == 1) ? MusicFont::accSharp() : (acc == -1 ? MusicFont::accFlat() : MusicFont::accNatural());
            p.drawText(QPointF(nx - rx * 2.4f, ny), aSym);
        } else {
            QString aSym = (acc == 1) ? QStringLiteral("♯") : (acc == -1 ? QStringLiteral("♭") : QStringLiteral("♮"));
            p.setFont(QFont("Segoe UI Symbol", std::max(9, static_cast<int>(stepH * 2.0f)), QFont::Bold));
            p.drawText(QRectF(nx - rx * 3.0f, ny - 12.0f, rx * 2.0f, 24.0f), Qt::AlignCenter, aSym);
        }
    }

    // 4. Rhythmic classification (whole / half / quarter / eighth / 16th + dotted)
    bool isWhole = (durBeat >= 3.35);
    bool isHalf  = (!isWhole && durBeat >= 1.60);
    bool isEighth = (durBeat < 0.72 && durBeat >= 0.34);
    bool isSixteenth = (durBeat < 0.34);
    bool isDotted = (durBeat >= 2.65 && durBeat <= 3.25) ||
                    (durBeat >= 1.32 && durBeat <= 1.59) ||
                    (durBeat >= 0.65 && durBeat <= 0.78);

    // Notehead
    p.save();
    p.translate(nx, ny);
    p.rotate(-18.0);
    if (isWhole || isHalf) {
        p.setPen(QPen(col, std::max(1.5f, stepH * 0.32f)));
        p.setBrush(pal.staffBg);
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(col);
    }
    p.drawEllipse(QPointF(0, 0), rx, ry);
    p.restore();

    // Augmentation dot
    if (isDotted) {
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(QPointF(nx + rx + 3.2f, ny - stepH * 0.25f), 1.9f, 1.9f);
    }

    // Stem & Flags
    if (!isWhole) {
        int midStep = isBass ? 22 : 34;
        bool stemDown = (step >= midStep);
        float sx = stemDown ? (nx - rx * 0.85f) : (nx + rx * 0.85f);
        float stemLen = stepH * 5.8f;
        float ey = stemDown ? (ny + stemLen) : (ny - stemLen);
        p.setPen(QPen(col, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(sx, ny), QPointF(sx, ey));

        if (isEighth || isSixteenth) {
            auto drawFlag = [&](float fy) {
                QPainterPath fp;
                fp.moveTo(sx, fy);
                if (stemDown) {
                    fp.cubicTo(sx + stepH * 1.4f, fy - stepH * 0.8f,
                               sx + stepH * 1.9f, fy - stepH * 2.2f,
                               sx + stepH * 0.7f, fy - stepH * 3.1f);
                } else {
                    fp.cubicTo(sx + stepH * 1.4f, fy + stepH * 0.8f,
                               sx + stepH * 1.9f, fy + stepH * 2.2f,
                               sx + stepH * 0.7f, fy + stepH * 3.1f);
                }
                p.setPen(QPen(col, 1.6, Qt::SolidLine, Qt::RoundCap));
                p.setBrush(Qt::NoBrush);
                p.drawPath(fp);
            };
            drawFlag(ey);
            if (isSixteenth) {
                drawFlag(stemDown ? (ey - stepH * 1.2f) : (ey + stepH * 1.2f));
            }
        }
    }

    // Fingering or mini note label
    if (showLabels_) {
        if (finger >= 1 && finger <= 5) {
            p.setFont(QFont("Microsoft YaHei UI", 7, QFont::Bold));
            p.setPen(pal.accentBg);
            float fy = isBass ? (ny + stepH * 2.0f) : (ny - stepH * 3.2f);
            p.drawText(QRectF(nx - 8, fy, 16, 12), Qt::AlignCenter, QString::number(finger));
        } else if (showSolfege_) {
            NoteInfo ni = MusicTheory::getNoteInfo(midiNote, preferFlats);
            p.setFont(QFont("Microsoft YaHei UI", 7));
            p.setPen(pal.textMuted);
            float fy = isBass ? (ny + stepH * 1.8f) : (ny - stepH * 3.1f);
            p.drawText(QRectF(nx - 14, fy, 28, 12), Qt::AlignCenter, QString::fromStdWString(ni.solfege));
        }
    }
}


void SheetMusicWidget::paintScrollingStrip(QPainter& p, const ThemeSpec& pal) {
    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());

    // Bottom hairline separating strip from waterfall canvas
    p.setPen(QPen(pal.borderHairline, 1.0));
    p.drawLine(QPointF(0, H - 1), QPointF(W, H - 1));

    const float stepH = std::clamp(H / 33.0f, 3.8f, 5.2f);
    const float lineGap = stepH * 2.0f;
    const float midY = H * 0.50f;
    const float trebleE4Y = midY - stepH * 2.7f;
    const float bassA3Y   = midY + stepH * 2.7f;
    const float topLineY  = trebleE4Y - 4.0f * lineGap;
    const float botLineY  = bassA3Y + 4.0f * lineGap;

    const float staffLeft = 18.0f;
    const float staffRight = W - 18.0f;
    const float keySigW = std::abs(song_->keyFifths) * (stepH * 1.95f);
    const float playheadX = staffLeft + 88.0f + keySigW;
    const double pxPerBeat = 86.0;
    const bool preferFlats = (song_->keyFifths < 0);

    // 5 Treble + 5 Bass lines
    p.setPen(QPen(pal.staffLine, 1.0));
    for (int i = 0; i < 5; ++i) {
        p.drawLine(QPointF(staffLeft, trebleE4Y - i * lineGap), QPointF(staffRight, trebleE4Y - i * lineGap));
        p.drawLine(QPointF(staffLeft, bassA3Y + i * lineGap), QPointF(staffRight, bassA3Y + i * lineGap));
    }
    p.setPen(QPen(pal.staffLine, 2.0));
    p.drawLine(QPointF(staffLeft, topLineY), QPointF(staffLeft, botLineY));

    drawTrebleClef(p, staffLeft + 18.0f, trebleE4Y - lineGap, stepH, pal.staffClef);
    drawBassClef(p, staffLeft + 18.0f, bassA3Y + lineGap, stepH, pal.staffClef);
    drawKeySignature(p, staffLeft + 36.0f, trebleE4Y, bassA3Y, stepH, song_->keyFifths, pal.staffClef);

    // Clip scrolling notes to the right of clefs
    p.save();
    p.setClipRect(QRectF(playheadX - 28.0f, 0, staffRight - (playheadX - 28.0f), H));

    double barBeats = static_cast<double>(song_->beatsPerBar) * (4.0 / std::max(1, song_->beatUnit));
    if (barBeats <= 0.0) barBeats = 4.0;
    double visAhead = (staffRight - playheadX) / pxPerBeat + 1.0;

    // Scrolling Measure barlines
    int firstBar = std::max(0, static_cast<int>(std::floor((currentBeat_ - 1.0) / barBeats)));
    int lastBar  = static_cast<int>(std::ceil((currentBeat_ + visAhead) / barBeats));
    p.setFont(QFont("Microsoft YaHei UI", 7, QFont::DemiBold));
    for (int b = firstBar; b <= lastBar; ++b) {
        float bx = playheadX + static_cast<float>((b * barBeats - currentBeat_) * pxPerBeat);
        p.setPen(QPen(pal.staffLine, 1.0));
        p.drawLine(QPointF(bx, topLineY), QPointF(bx, botLineY));
        p.setPen(pal.textMuted);
        p.drawText(QRectF(bx + 3.0f, topLineY - 15.0f, 40.0f, 13.0f),
                   Qt::AlignLeft | Qt::AlignVCenter, QString::number(b + 1));
    }

    // Scrolling Notes
    for (size_t i = 0; i < song_->notes.size(); ++i) {
        const auto& n = song_->notes[i];
        if (n.startBeat < currentBeat_ - 0.6 || n.startBeat > currentBeat_ + visAhead) continue;

        float nx = playheadX + static_cast<float>((n.startBeat - currentBeat_) * pxPerBeat);
        bool isBass = (n.hand == 1);
        int step = MusicTheory::getDiatonicStep(n.midiNote, preferFlats);
        int acc  = displayedAccidental(n.midiNote, song_->keyFifths);
        float ny = isBass
            ? ((step == 28) ? midY : (bassA3Y + (26 - step) * stepH))
            : ((step == 28) ? midY : (trebleE4Y - (step - 30) * stepH));

        const auto& st = (i < states_.size()) ? states_[i] : SheetNoteRenderState{};
        QColor col;
        if (st.isAuto)         col = pal.notePlayback;
        else if (st.hit)       col = pal.accentBg;
        else if (st.isWaiting) col = pal.handRight;
        else                   col = isBass ? pal.handLeft : pal.handRight;

        drawEngravedNote(p, nx, ny, step, acc, n.durationBeat, isBass, n.finger, n.midiNote,
                         preferFlats, stepH, midY, trebleE4Y, bassA3Y, pal, col, st.isWaiting);
    }

    // Wrong pressed notes at playhead
    for (int wm : wrongNotes_) {
        bool isBassW = (wm < 60);
        int wStep = MusicTheory::getDiatonicStep(wm, preferFlats);
        int wAcc  = displayedAccidental(wm, song_->keyFifths);
        float wy = isBassW
            ? ((wStep == 28) ? midY : (bassA3Y + (26 - wStep) * stepH))
            : ((wStep == 28) ? midY : (trebleE4Y - (wStep - 30) * stepH));
        drawEngravedNote(p, playheadX, wy, wStep, wAcc, 1.0, isBassW, 0, wm,
                         preferFlats, stepH, midY, trebleE4Y, bassA3Y, pal, pal.danger, false);
    }

    // Playhead Vertical Bar
    QColor pc = pal.accentBg;
    pc.setAlphaF(0.75);
    p.setPen(QPen(pc, 2.2));
    p.drawLine(QPointF(playheadX, topLineY - 8.0f), QPointF(playheadX, botLineY + 8.0f));

    p.restore();
}

void SheetMusicWidget::paintStatusOverlays(QPainter& p, const ThemeSpec& pal) {
    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());

    // Active Repeat Pass Badge tucked neatly at bottom-left (never overlaps Page 1 title!)
    if (!repeatPassText_.isEmpty() && mode_ == SheetDisplayMode::FullScore) {
        QRectF rpill(26.0f, H - 38.0f, 164.0f, 24.0f);
        QColor bg = pal.bgElevated;
        bg.setAlphaF(0.92);
        p.setPen(QPen(pal.accentBg, 1.1));
        p.setBrush(bg);
        p.drawRoundedRect(rpill, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(pal.accentBg);
        p.drawText(rpill, Qt::AlignCenter, repeatPassText_);
    }

    // Live Timing Offset Badge (Early / On-Time / Late) in top-right corner
    if (!timingText_.isEmpty()) {
        QRectF pill(W - 156.0f, 10.0f, 138.0f, 24.0f);
        QColor tc = (timingState_ == 0) ? pal.accentBg : ((timingState_ < 0) ? pal.handLeft : pal.accentBg);
        QColor bg = pal.bgElevated;
        bg.setAlphaF(0.92);
        p.setPen(QPen(tc, 1.1));
        p.setBrush(bg);
        p.drawRoundedRect(pill, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(tc);
        p.drawText(pill, Qt::AlignCenter, timingText_);
    }

    // 1-Bar Audible Count-in Big Badge
    if (countInBeatLeft_ > 0 && mode_ == SheetDisplayMode::FullScore) {
        QRectF badge(W * 0.5f - 68.0f, H * 0.5f - 46.0f, 136.0f, 92.0f);
        QColor bg = pal.bgElevated;
        bg.setAlphaF(0.94);
        p.setPen(QPen(pal.accentBg, 2.0));
        p.setBrush(bg);
        p.drawRoundedRect(badge, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(badge.left(), badge.top() + 8, badge.width(), 20),
                   Qt::AlignCenter, QStringLiteral("预备拍"));
        p.setFont(QFont("Georgia", 32, QFont::Bold));
        p.setPen(pal.accentBg);
        p.drawText(QRectF(badge.left(), badge.top() + 26, badge.width(), 56),
                   Qt::AlignCenter, QString::number(countInBeatLeft_));
    }

    // Full-Score Completion Overlay (with Weak-Measure One-Click Loop Review!)
    if (finished_ && mode_ == SheetDisplayMode::FullScore) {
        bool hasWorst = (!isDemoMode_ && worstMeasureIdx_ >= 0 && worstMeasureMistakes_ > 0);
        float boxH = hasWorst ? 196.0f : 164.0f;
        QRectF box(W * 0.5f - 205.0f, H * 0.5f - boxH * 0.5f, 410.0f, boxH);
        QColor ov = pal.bgElevated;
        ov.setAlphaF(0.96);
        p.setPen(QPen(pal.accentBg, 1.6));
        p.setBrush(ov);
        p.drawRoundedRect(box, pal.radiusControl, pal.radiusControl);

        QString headline, subline, leftBtn, rightBtn;
        if (isDemoMode_) {
            headline = QStringLiteral("全曲示范播放完毕");
            subline  = QStringLiteral("示范模式仅供试听参考，不计入通关成绩与星级");
            leftBtn  = QStringLiteral("↺ 重听示范");
            rightBtn = QStringLiteral("开始双手跟弹 →");
        } else if (starsEarned_ <= 0) {
            headline = QStringLiteral("本轮未达通关线（需 ≥ 60%）");
            subline  = QStringLiteral("本轮准确度 %1% · 建议开启等待模式或放慢倍速再练").arg(accuracyPct_);
            leftBtn  = QStringLiteral("↺ 再练一遍");
            rightBtn = QStringLiteral("下一课 →");
        } else {
            headline = QStringLiteral("本课五线谱跟弹完成！ ") + starsGlyph(starsEarned_);
            subline  = QStringLiteral("本轮准确度 %1% · 进度已自动保存").arg(accuracyPct_);
            leftBtn  = QStringLiteral("↺ 再练一遍");
            rightBtn = QStringLiteral("下一课 →");
        }

        p.setFont(QFont("Microsoft YaHei UI", 13, QFont::Bold));
        p.setPen(isDemoMode_ ? pal.notePlayback : (starsEarned_ > 0 ? pal.accentBg : pal.textPrimary));
        p.drawText(QRectF(box.left() + 12, box.top() + 16, box.width() - 24, 28), Qt::AlignCenter, headline);

        p.setFont(QFont("Microsoft YaHei UI", 10));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(box.left() + 16, box.top() + 50, box.width() - 32, 22), Qt::AlignCenter, subline);

        if (hasWorst) {
            worstBtnRect_ = QRectF(box.left() + 48, box.top() + 84, box.width() - 96, 32);
            QColor wb = pal.danger;
            wb.setAlphaF(0.18);
            p.setPen(QPen(pal.danger, 1.2));
            p.setBrush(wb);
            p.drawRoundedRect(worstBtnRect_, pal.radiusControl, pal.radiusControl);
            p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
            p.setPen(pal.danger);
            p.drawText(worstBtnRect_, Qt::AlignCenter,
                       QStringLiteral("死磕难点：第 %1 小节（错 %2 次）→ 一键设 A-B 循环")
                           .arg(worstMeasureIdx_ + 1).arg(worstMeasureMistakes_));
        } else {
            worstBtnRect_ = QRectF();
        }

        replayBtnRect_ = QRectF(box.left() + 36, box.bottom() - 50, 152, 34);
        nextBtnRect_   = QRectF(box.right() - 188, box.bottom() - 50, 152, 34);

        p.setPen(QPen(pal.borderHairline, 1.0));
        p.setBrush(pal.bgControl);
        p.drawRoundedRect(replayBtnRect_, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textPrimary);
        p.drawText(replayBtnRect_, Qt::AlignCenter, leftBtn);

        p.setPen(Qt::NoPen);
        p.setBrush(pal.accentBg);
        p.drawRoundedRect(nextBtnRect_, pal.radiusControl, pal.radiusControl);
        p.setPen(pal.accentFg);
        p.drawText(nextBtnRect_, Qt::AlignCenter, rightBtn);
    }
}

} // namespace piano::qtui
