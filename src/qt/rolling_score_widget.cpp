#include "rolling_score_widget.h"
#include "music_font.h"
#include "music_theory.h"
#include "sheet_layout_engine.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

RollingScoreWidget::RollingScoreWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(200);
    setMouseTracking(true);
}

void RollingScoreWidget::setTheme(UiTheme theme) { theme_ = theme; update(); }
void RollingScoreWidget::setZoomScale(float scale) { zoomScale_ = std::clamp(scale, 0.75f, 1.55f); update(); }
void RollingScoreWidget::setShowLabels(bool show) { showLabels_ = show; update(); }
void RollingScoreWidget::setOverlayConfig(const SheetOverlayConfig& cfg) { overlayCfg_ = cfg; update(); }

void RollingScoreWidget::setSceneData(const SongData* song,
                                      const std::vector<SheetNoteRenderState>& noteStates,
                                      const std::vector<int>& wrongLiveNotes,
                                      double currentBeat,
                                      double loopA,
                                      double loopB,
                                      bool isWaiting,
                                      int countInBeatLeft,
                                      const QString& timingText,
                                      int timingState) {
    song_ = song;
    states_ = noteStates;
    wrongNotes_ = wrongLiveNotes;
    currentBeat_ = currentBeat;
    loopA_ = loopA;
    loopB_ = loopB;
    isWaiting_ = isWaiting;
    countInBeatLeft_ = countInBeatLeft;
    timingText_ = timingText;
    timingState_ = timingState;
    update();
}

float RollingScoreWidget::playheadX() const {
    return std::clamp(width() * 0.24f, 175.0f, 290.0f);
}

float RollingScoreWidget::pxPerBeat() const {
    return 94.0f * zoomScale_;
}

void RollingScoreWidget::wheelEvent(QWheelEvent* event) {
    if (!song_) return;
    double delta = (event->angleDelta().y() > 0) ? -1.0 : 1.0;
    double target = std::clamp(currentBeat_ + delta, -1.5, std::max(0.0, song_->totalBeats));
    emit seekRequested(target);
    event->accept();
}

void RollingScoreWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !song_) return;
    double clickedBeat = currentBeat_ + (event->position().x() - playheadX()) / std::max(20.0f, pxPerBeat());
    emit seekRequested(std::clamp(clickedBeat, 0.0, std::max(0.0, song_->totalBeats)));
}

void RollingScoreWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const DesignPalette pal = getPalette(theme_);
    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());

    // Clean full-width rolling paper band
    p.fillRect(rect(), pal.bgCanvas);
    QRectF paper(12.0f, 8.0f, std::max(80.0f, W - 24.0f), std::max(120.0f, H - 16.0f));
    p.setPen(QPen(pal.borderHairline, 1.0));
    p.setBrush(pal.staffBg);
    p.drawRoundedRect(paper, 10.0, 10.0);

    if (!song_) return;

    // Vertical grand staff metrics centered cleanly in viewport
    const float stepH = std::clamp(static_cast<float>(paper.height() / 36.0) * zoomScale_, 5.8f, 9.2f);
    const float lineGap = stepH * 2.0f;
    const float midY = paper.center().y() + 4.0f;
    const float trebleE4Y = midY - stepH * 3.0f;
    const float bassA3Y = midY + stepH * 3.0f;
    const float topLineY = trebleE4Y - 4.0f * lineGap;
    const float botLineY = bassA3Y + 4.0f * lineGap;

    const float headerLeft = paper.left() + 14.0f;
    const float phX = playheadX();
    const float ppb = pxPerBeat();
    const float scrollLeft = headerLeft + 92.0f + std::abs(song_->keyFifths) * stepH * 1.45f;
    const float scrollRight = paper.right() - 12.0f;

    auto beatToX = [&](double beat) -> float {
        return phX + static_cast<float>(beat - currentBeat_) * ppb;
    };

    const double barBeats = std::max(0.5, static_cast<double>(song_->beatsPerBar) * (4.0 / std::max(1, song_->beatUnit)));
    const int totalBars = std::max(1, static_cast<int>(std::ceil(song_->totalBeats / barBeats)));
    const bool preferFlats = (song_->keyFifths < 0);

    // 1. Clipped scrolling region (barlines, heatmap, loop band, notes, beat counts, lyrics)
    p.save();
    p.setClipRect(QRectF(scrollLeft, paper.top() + 2.0f, std::max(40.0f, scrollRight - scrollLeft), paper.height() - 4.0f));

    // Staff lines across rolling area
    p.setPen(QPen(pal.staffLine, 1.1));
    for (int i = 0; i < 5; ++i) {
        float ty = trebleE4Y - i * lineGap;
        float by = bassA3Y + i * lineGap;
        p.drawLine(QPointF(scrollLeft, ty), QPointF(scrollRight, ty));
        p.drawLine(QPointF(scrollLeft, by), QPointF(scrollRight, by));
    }

    // Visible measures
    double minVisBeat = currentBeat_ - (phX - scrollLeft) / ppb - barBeats;
    double maxVisBeat = currentBeat_ + (scrollRight - phX) / ppb + barBeats;
    int firstBar = std::max(0, static_cast<int>(std::floor(minVisBeat / barBeats)));
    int lastBar = std::min(totalBars - 1, static_cast<int>(std::ceil(maxVisBeat / barBeats)));

    for (int mIdx = firstBar; mIdx <= lastBar; ++mIdx) {
        double mStart = mIdx * barBeats;
        double mEnd = mStart + barBeats;
        float bx0 = beatToX(mStart);
        float bx1 = beatToX(mEnd);

        // Weak-measure heatmap, section markers, clip & note badges
        SheetOverlayLayer::paintMeasureBackdrop(p, *song_, overlayCfg_, pal, mIdx, bx0, bx1, topLineY, botLineY);

        // A-B Loop highlight band
        if (loopA_ >= 0.0 && loopB_ > loopA_ && mStart >= loopA_ - 0.01 && mEnd <= loopB_ + 0.01) {
            QColor lc = pal.accentBrass;
            lc.setAlphaF(0.11f);
            p.fillRect(QRectF(bx0, topLineY - 8.0f, bx1 - bx0, (botLineY - topLineY) + 16.0f), lc);
        }

        // Measure number cleanly above beat ruler
        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(pal.textMuted);
        p.drawText(QRectF(bx0 + 4.0f, topLineY - 36.0f, 36.0f, 14.0f),
                   Qt::AlignLeft | Qt::AlignVCenter, QString::number(mIdx + 1));

        // Beat count ruler (1 & 2 &) cleanly above top heat strip
        if (overlayCfg_.showBeatCounts) {
            SheetOverlayLayer::paintBeatCountRuler(p, *song_, pal, bx0 + 6.0f, std::max(24.0f, (bx1 - bx0) - 12.0f), topLineY - 22.0f);
        }

        // Subtle beat ticks inside measure
        QColor subCol = pal.borderHairline;
        subCol.setAlphaF(0.26f);
        p.setPen(QPen(subCol, 0.7, Qt::DotLine));
        double beatStep = 4.0 / std::max(1, song_->beatUnit);
        for (double b = mStart + beatStep; b < mEnd - 0.05; b += beatStep) {
            float sx = beatToX(b);
            p.drawLine(QPointF(sx, topLineY), QPointF(sx, botLineY));
        }

        // Barline (final double bar on last measure)
        if (mIdx == totalBars - 1) {
            p.setPen(QPen(pal.staffLine, 1.3));
            p.drawLine(QPointF(bx1 - 5.5f, topLineY), QPointF(bx1 - 5.5f, botLineY));
            p.setPen(QPen(pal.staffLine, 3.2));
            p.drawLine(QPointF(bx1 - 1.0f, topLineY), QPointF(bx1 - 1.0f, botLineY));
        } else {
            p.setPen(QPen(pal.staffLine, 1.2));
            p.drawLine(QPointF(bx1, topLineY), QPointF(bx1, botLineY));
        }
    }

    // Dynamics
    if (!song_->dynamics.empty()) {
        p.setFont(QFont("Georgia", std::max(10, static_cast<int>(stepH * 1.75f)), QFont::Bold, true));
        p.setPen(pal.textPrimary);
        for (const auto& dm : song_->dynamics) {
            if (dm.beat < minVisBeat || dm.beat > maxVisBeat) continue;
            float dx = beatToX(dm.beat);
            p.drawText(QRectF(dx - 16.0f, midY - stepH * 1.4f, 32.0f, stepH * 2.8f),
                       Qt::AlignCenter, QString::fromStdWString(dm.text));
        }
    }

    // Lyrics
    if (overlayCfg_.showLyricsAndSections && !song_->lyrics.empty()) {
        p.setFont(QFont("Microsoft YaHei UI", 9));
        p.setPen(pal.textSecondary);
        for (const auto& lyr : song_->lyrics) {
            if (lyr.beat < minVisBeat || lyr.beat > maxVisBeat) continue;
            float lx = beatToX(lyr.beat);
            p.drawText(QRectF(lx - 26.0f, botLineY + 14.0f, 52.0f, 16.0f),
                       Qt::AlignCenter, QString::fromStdWString(lyr.text));
        }
    }

    // Notes (continuous exact beat X coordinates -> zero playhead drift!)
    const float rx = stepH * 1.22f;
    const float ry = stepH * 0.86f;
    for (size_t i = 0; i < song_->notes.size(); ++i) {
        const auto& n = song_->notes[i];
        if (n.startBeat + n.durationBeat < minVisBeat || n.startBeat > maxVisBeat) continue;

        float nx = beatToX(n.startBeat);
        bool isBass = (n.hand == 1);
        int step = MusicTheory::getDiatonicStep(n.midiNote, preferFlats);
        int acc = displayedAccidental(n.midiNote, song_->keyFifths);
        float ny = isBass
            ? ((step == 28) ? midY : (bassA3Y + (26 - step) * stepH))
            : ((step == 28) ? midY : (trebleE4Y - (step - 30) * stepH));

        SheetNoteRenderState st = (i < states_.size()) ? states_[i] : SheetNoteRenderState{};
        QColor col;
        if (st.hit) col = pal.statusOnline;
        else if (st.isAuto) { col = pal.notePlayback; col.setAlphaF(0.68f); }
        else col = isBass ? pal.handLeft : pal.handRight;

        // Subtle duration tail bar so beginners immediately feel note length in rolling mode
        float durW = std::max(0.0f, static_cast<float>(n.durationBeat) * ppb - rx * 1.6f);
        if (durW >= 6.0f) {
            QColor tailC = col;
            tailC.setAlphaF(0.20f);
            p.setPen(Qt::NoPen);
            p.setBrush(tailC);
            p.drawRoundedRect(QRectF(nx + rx * 0.6f, ny - ry * 0.48f, durW, ry * 0.96f), 2.5, 2.5);
        }

        // Ledger lines
        p.setPen(QPen(pal.staffLine, 1.1));
        if (!isBass) {
            if (step <= 28) {
                for (int s = 28; s >= step; s -= 2) {
                    float ly = (s == 28) ? midY : (trebleE4Y - (s - 30) * stepH);
                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                }
            } else if (step >= 40) {
                for (int s = 40; s <= step; s += 2) {
                    float ly = trebleE4Y - (s - 30) * stepH;
                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                }
            }
        } else {
            if (step >= 28) {
                for (int s = 28; s <= step; s += 2) {
                    float ly = (s == 28) ? midY : (bassA3Y + (26 - s) * stepH);
                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                }
            } else if (step <= 16) {
                for (int s = 16; s >= step; s -= 2) {
                    float ly = bassA3Y + (26 - s) * stepH;
                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                }
            }
        }

        // Waiting pulse ring
        if (st.isWaiting) {
            QColor rc = pal.accentBrass;
            rc.setAlphaF(0.55f);
            p.setPen(QPen(rc, 2.1));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(nx, ny), rx * 1.75f, ry * 1.85f);
        }

        // Accidental
        if (acc != 0) {
            p.setPen(col);
            if (MusicFont::isLoaded()) {
                p.setFont(MusicFont::fontForStaff(stepH));
                p.drawText(QPointF(nx - rx * 2.4f, ny), acc == 1 ? MusicFont::accSharp() : MusicFont::accFlat());
            } else {
                p.setFont(QFont("Segoe UI Symbol", std::max(9, static_cast<int>(stepH * 1.9f)), QFont::Bold));
                p.drawText(QRectF(nx - rx * 3.0f, ny - 11.0f, rx * 2.0f, 22.0f), Qt::AlignCenter,
                           acc == 1 ? QStringLiteral("♯") : QStringLiteral("♭"));
            }
        }

        // Stem (for non-whole notes)
        bool isWhole = (n.durationBeat >= 3.25);
        bool isHalf  = (!isWhole && n.durationBeat >= 1.55);
        if (!isWhole) {
            bool stemDown = isBass ? (step >= 22) : (step >= 34);
            float sx = stemDown ? (nx - rx * 0.90f) : (nx + rx * 0.90f);
            float syEnd = stemDown ? (ny + stepH * 5.8f) : (ny - stepH * 5.8f);
            p.setPen(QPen(col, 1.4));
            p.drawLine(QPointF(sx, ny), QPointF(sx, syEnd));
            if (n.durationBeat < 0.72) {
                QPainterPath fp;
                fp.moveTo(sx, syEnd);
                if (stemDown) fp.cubicTo(sx + stepH * 1.6f, syEnd - stepH * 1.2f, sx + stepH * 1.7f, syEnd - stepH * 2.5f, sx + stepH * 0.5f, syEnd - stepH * 3.2f);
                else          fp.cubicTo(sx + stepH * 1.6f, syEnd + stepH * 1.2f, sx + stepH * 1.7f, syEnd + stepH * 2.5f, sx + stepH * 0.5f, syEnd + stepH * 3.2f);
                p.setPen(QPen(col, 1.8));
                p.setBrush(Qt::NoBrush);
                p.drawPath(fp);
            }
        }

        // Notehead
        p.save();
        p.translate(nx, ny);
        p.rotate(-18.0);
        if (isWhole || isHalf) {
            p.setPen(QPen(col, std::max(1.5f, stepH * 0.30f)));
            p.setBrush(pal.staffBg);
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(col);
        }
        p.drawEllipse(QPointF(0, 0), rx, ry);
        p.restore();

        // Fingering & optional Note Name (C–B) cleanly above/below
        if (overlayCfg_.showNoteNames) {
            NoteInfo ni = MusicTheory::getNoteInfo(n.midiNote, preferFlats);
            QString txt = overlayCfg_.showSolfege
                ? QString::fromStdWString(ni.solfege)
                : QString::fromStdWString(MusicTheory::pitchClassName(ni.pitchClass, preferFlats));
            p.setFont(QFont("Microsoft YaHei UI", 7, QFont::Bold));
            p.setPen(col);
            float ly = isBass ? (ny + stepH * 1.8f) : (ny - stepH * 3.0f);
            p.drawText(QRectF(nx - 14.0f, ly, 28.0f, 12.0f), Qt::AlignCenter, txt);
        } else if (showLabels_ && n.finger >= 1 && n.finger <= 5) {
            p.setFont(QFont("Microsoft YaHei UI", 7, QFont::Bold));
            p.setPen(pal.accentBrass);
            float fy = isBass ? (ny + stepH * 1.9f) : (ny - stepH * 3.0f);
            p.drawText(QRectF(nx - 8.0f, fy, 16.0f, 12.0f), Qt::AlignCenter, QString::number(n.finger));
        }
    }

    // Live wrong pressed notes at playhead
    for (int wm : wrongNotes_) {
        bool isBassW = (wm < 60);
        int wStep = MusicTheory::getDiatonicStep(wm, preferFlats);
        float wy = isBassW
            ? ((wStep == 28) ? midY : (bassA3Y + (26 - wStep) * stepH))
            : ((wStep == 28) ? midY : (trebleE4Y - (wStep - 30) * stepH));
        p.setPen(Qt::NoPen);
        p.setBrush(pal.statusRecord);
        p.drawEllipse(QPointF(phX + 8.0f, wy), rx, ry);
    }

    // Playhead cursor line (fixed X, exact beat alignment!)
    QColor pc = isWaiting_ ? pal.accentBrass : pal.statusOnline;
    pc.setAlphaF(0.85f);
    p.setPen(QPen(pc, 2.2));
    p.drawLine(QPointF(phX, topLineY - 14.0f), QPointF(phX, botLineY + 14.0f));
    p.setBrush(pc);
    p.setPen(Qt::NoPen);
    QPolygonF tri;
    tri << QPointF(phX - 5.5f, topLineY - 18.0f)
        << QPointF(phX + 5.5f, topLineY - 18.0f)
        << QPointF(phX, topLineY - 11.0f);
    p.drawPolygon(tri);

    p.restore();

    // 2. Fixed Left Header (opaque mask + Grand Brace + Treble/Bass Clefs + Key Sig + Time Sig)
    p.fillRect(QRectF(paper.left() + 1.0f, paper.top() + 2.0f, scrollLeft - paper.left() - 1.0f, paper.height() - 4.0f), pal.staffBg);
    p.setPen(QPen(pal.staffLine, 1.1));
    for (int i = 0; i < 5; ++i) {
        p.drawLine(QPointF(headerLeft, trebleE4Y - i * lineGap), QPointF(scrollLeft, trebleE4Y - i * lineGap));
        p.drawLine(QPointF(headerLeft, bassA3Y + i * lineGap), QPointF(scrollLeft, bassA3Y + i * lineGap));
    }
    p.setPen(QPen(pal.staffClef, 2.0));
    p.drawLine(QPointF(headerLeft, topLineY), QPointF(headerLeft, botLineY));

    p.setPen(pal.staffClef);
    if (MusicFont::isLoaded()) {
        p.setFont(MusicFont::fontForStaff(stepH));
        p.drawText(QPointF(headerLeft + 6.0f, trebleE4Y - lineGap), MusicFont::gClef());
        p.drawText(QPointF(headerLeft + 6.0f, bassA3Y + lineGap), MusicFont::fClef());
    } else {
        p.setFont(QFont("Segoe UI Symbol", std::max(18, static_cast<int>(stepH * 4.0f))));
        p.drawText(QRectF(headerLeft + 4.0f, topLineY - 8.0f, 32.0f, lineGap * 5.0f), Qt::AlignCenter, QStringLiteral("𝄞"));
        p.drawText(QRectF(headerLeft + 4.0f, bassA3Y - 6.0f, 32.0f, lineGap * 4.5f), Qt::AlignCenter, QStringLiteral("𝄢"));
    }

    // Key Signature (synced with live transposition!)
    int absF = std::min(7, std::abs(song_->keyFifths));
    if (absF > 0) {
        static const int kSharpT[7] = { 38, 35, 39, 36, 33, 37, 34 };
        static const int kSharpB[7] = { 24, 21, 25, 22, 19, 23, 20 };
        static const int kFlatT[7]  = { 34, 37, 33, 36, 32, 35, 31 };
        static const int kFlatB[7]  = { 20, 23, 19, 22, 18, 21, 17 };
        bool isSharp = (song_->keyFifths > 0);
        float kx0 = headerLeft + stepH * 6.0f;
        QString sym = MusicFont::isLoaded()
            ? (isSharp ? MusicFont::accSharp() : MusicFont::accFlat())
            : (isSharp ? QStringLiteral("♯") : QStringLiteral("♭"));
        if (MusicFont::isLoaded()) p.setFont(MusicFont::fontForStaff(stepH));
        else p.setFont(QFont("Segoe UI Symbol", std::max(10, static_cast<int>(stepH * 1.9f)), QFont::Bold));
        for (int i = 0; i < absF; ++i) {
            float ax = kx0 + i * (stepH * 1.45f);
            float ty = trebleE4Y - ((isSharp ? kSharpT[i] : kFlatT[i]) - 30) * stepH;
            float by = bassA3Y + (26 - (isSharp ? kSharpB[i] : kFlatB[i])) * stepH;
            p.drawText(QPointF(ax, ty), sym);
            p.drawText(QPointF(ax, by), sym);
        }
    }

    // Time Signature
    float tsX = scrollLeft - 28.0f;
    p.setFont(QFont("Georgia", std::max(11, static_cast<int>(stepH * 2.0f)), QFont::Bold));
    p.drawText(QRectF(tsX, topLineY, 24.0f, lineGap * 2.0f), Qt::AlignCenter, QString::number(song_->beatsPerBar));
    p.drawText(QRectF(tsX, topLineY + lineGap * 2.0f, 24.0f, lineGap * 2.0f), Qt::AlignCenter, QString::number(song_->beatUnit));
    p.drawText(QRectF(tsX, bassA3Y, 24.0f, lineGap * 2.0f), Qt::AlignCenter, QString::number(song_->beatsPerBar));
    p.drawText(QRectF(tsX, bassA3Y + lineGap * 2.0f, 24.0f, lineGap * 2.0f), Qt::AlignCenter, QString::number(song_->beatUnit));

    // Top-left rolling score title & transposed key badge
    p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
    p.setPen(pal.textSecondary);
    QString hdr = QStringLiteral("横版滚谱 · %1  (%2 · %3/%4)")
                      .arg(QString::fromStdWString(song_->title))
                      .arg(QString::fromStdWString(MusicTheory::keySignatureName(song_->keyFifths)))
                      .arg(song_->beatsPerBar).arg(song_->beatUnit);
    p.drawText(QRectF(paper.left() + 14.0f, paper.top() + 6.0f, paper.width() - 180.0f, 20.0f),
               Qt::AlignLeft | Qt::AlignVCenter, hdr);

    // Count-in or Timing feedback badge
    if (countInBeatLeft_ > 0) {
        QRectF pill(W * 0.5f - 66.0f, paper.top() + 10.0f, 132.0f, 30.0f);
        p.setPen(QPen(pal.accentBrass, 1.4));
        p.setBrush(pal.bgElevated);
        p.drawRoundedRect(pill, 15.0, 15.0);
        p.setFont(QFont("Microsoft YaHei UI", 12, QFont::Bold));
        p.setPen(pal.accentBrass);
        p.drawText(pill, Qt::AlignCenter, QStringLiteral("预备拍  %1").arg(countInBeatLeft_));
    } else if (!timingText_.isEmpty()) {
        QColor tc = (timingState_ == 0) ? pal.statusOnline : pal.accentBrass;
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(tc);
        p.drawText(QRectF(paper.right() - 160.0f, paper.top() + 6.0f, 146.0f, 20.0f),
                   Qt::AlignRight | Qt::AlignVCenter, timingText_);
    }
}

} // namespace piano::qtui
