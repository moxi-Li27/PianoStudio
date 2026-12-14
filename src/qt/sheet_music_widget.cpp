#include "sheet_music_widget.h"
#include "sheet_layout_engine.h"
#include "music_font.h"
#include "music_theory.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <map>

namespace piano::qtui {

SheetMusicWidget::SheetMusicWidget(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
}

void SheetMusicWidget::setDisplayMode(SheetDisplayMode mode) {
    mode_ = mode;
    if (mode == SheetDisplayMode::ScrollingStrip) {
        setMinimumHeight(148);
        setMaximumHeight(186);
    } else {
        setMinimumHeight(240);
        setMaximumHeight(16777215);
    }
    update();
}

void SheetMusicWidget::setTheme(UiTheme theme) { theme_ = theme; update(); }
void SheetMusicWidget::setShowLabels(bool show) { showLabels_ = show; update(); }
void SheetMusicWidget::setShowSolfege(bool solfege) { showSolfege_ = solfege; update(); }
void SheetMusicWidget::setZoomScale(float scale) { zoomScale_ = std::clamp(scale, 0.80f, 1.45f); update(); }
void SheetMusicWidget::setTwoPageSpread(bool enabled) { twoPageSpread_ = enabled; scrollY_ = 0.0f; update(); }
void SheetMusicWidget::resetScroll() { scrollY_ = 0.0f; update(); }

void SheetMusicWidget::scrollByPages(int deltaPages) {
    if (mode_ != SheetDisplayMode::FullScore) return;
    float step = std::max(160.0f, static_cast<float>(height()) * 0.72f);
    scrollY_ = std::clamp(scrollY_ + deltaPages * step, 0.0f, maxScrollY_);
    update();
}

void SheetMusicWidget::setSceneData(const SongData* song,
                                    const std::vector<SheetNoteRenderState>& noteStates,
                                    const std::vector<int>& measureMistakes,
                                    const std::vector<int>& wrongLiveNotes,
                                    double currentBeat,
                                    double loopA,
                                    double loopB,
                                    bool playing,
                                    bool isWaiting,
                                    int countInBeatLeft,
                                    const QString& timingText,
                                    int timingState,
                                    const QString& repeatPassText,
                                    bool finished,
                                    bool isDemoMode,
                                    int accuracyPct,
                                    int starsEarned,
                                    int worstMeasureIdx,
                                    int worstMeasureMistakes) {
    song_ = song;
    states_ = noteStates;
    measureMistakes_ = measureMistakes;
    wrongNotes_ = wrongLiveNotes;
    currentBeat_ = currentBeat;
    loopA_ = loopA;
    loopB_ = loopB;
    playing_ = playing;
    isWaiting_ = isWaiting;
    countInBeatLeft_ = countInBeatLeft;
    timingText_ = timingText;
    timingState_ = timingState;
    repeatPassText_ = repeatPassText;
    finished_ = finished;
    isDemoMode_ = isDemoMode;
    accuracyPct_ = accuracyPct;
    starsEarned_ = starsEarned;
    worstMeasureIdx_ = worstMeasureIdx;
    worstMeasureMistakes_ = worstMeasureMistakes;
    update();
}

void SheetMusicWidget::wheelEvent(QWheelEvent* event) {
    if (mode_ == SheetDisplayMode::FullScore) {
        if (event->modifiers() & Qt::ControlModifier) {
            float step = (event->angleDelta().y() > 0) ? 0.08f : -0.08f;
            setZoomScale(zoomScale_ + step);
        } else {
            float delta = (event->angleDelta().y() > 0) ? -76.0f : 76.0f;
            scrollY_ = std::clamp(scrollY_ + delta, 0.0f, maxScrollY_);
            update();
        }
        event->accept();
    } else {
        QWidget::wheelEvent(event);
    }
}

void SheetMusicWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !song_) return;

    if (finished_ && mode_ == SheetDisplayMode::FullScore) {
        if (replayBtnRect_.contains(event->position())) {
            emit replayRequested();
            return;
        }
        if (nextBtnRect_.contains(event->position())) {
            emit nextOrPracticeRequested();
            return;
        }
        if (worstMeasureIdx_ >= 0 && worstBtnRect_.contains(event->position())) {
            emit loopWorstMeasureRequested(worstMeasureIdx_);
            return;
        }
    }

    if (mode_ == SheetDisplayMode::FullScore) {
        for (const auto& mb : measureBoxes_) {
            if (mb.rect.contains(event->position())) {
                emit seekRequested(mb.startBeat);
                return;
            }
        }
    }
}

void SheetMusicWidget::mouseMoveEvent(QMouseEvent* event) {
    if (mode_ != SheetDisplayMode::FullScore) return;
    int newHover = -1;
    for (const auto& mb : measureBoxes_) {
        if (mb.rect.contains(event->position())) {
            newHover = mb.measureIdx;
            break;
        }
    }
    if (newHover != hoveredMeasureIdx_) {
        hoveredMeasureIdx_ = newHover;
        setCursor(newHover >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void SheetMusicWidget::leaveEvent(QEvent*) {
    if (hoveredMeasureIdx_ != -1) {
        hoveredMeasureIdx_ = -1;
        setCursor(Qt::ArrowCursor);
        update();
    }
}


void SheetMusicWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const auto pal = getPalette(theme_);
    p.fillRect(rect(), pal.staffBg);

    if (!song_) return;

    if (mode_ == SheetDisplayMode::FullScore) {
        paintFullScore(p, pal);
    } else {
        paintScrollingStrip(p, pal);
    }
    paintStatusOverlays(p, pal);
}

void SheetMusicWidget::paintFullScore(QPainter& p, const DesignPalette& pal) {
    measureBoxes_.clear();

    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());

    p.fillRect(rect(), pal.bgCanvas);

    const FullScoreLayout L = computeFullScoreLayout(*song_, W, H, zoomScale_, twoPageSpread_);
    const double barBeats    = L.barBeats;
    const int totalBars      = L.totalBars;
    const float outerPadY    = L.outerPadY;
    const float spreadGapY   = L.spreadGapY;
    const float titleHeaderH = L.titleHeaderH;
    const float footerH      = L.footerH;
    const float pageTopInner = L.pageTopInner;
    const float pageH        = L.pageH;
    const bool useTwoPage    = L.useTwoPage;
    const float pageW        = L.pageW;
    const float stepH        = L.stepH;
    const float lineGap      = L.lineGap;
    const float systemH      = L.systemH;
    const int barsPerSys     = L.barsPerSys;
    const float pageMarginX  = L.pageMarginX;
    const int numSystems     = L.numSystems;
    const int totalPages     = L.totalPages;
    const auto& sysPlace     = L.sysPlace;
    const float totalContentH = L.totalContentH;
    maxScrollY_ = L.maxScrollY;

    // Smooth auto-follow active spread / active system during playback
    if (playing_ && !finished_) {
        int curBar = std::clamp(static_cast<int>(std::floor(std::max(0.0, currentBeat_) / barBeats)), 0, totalBars - 1);
        int curSys = std::clamp(curBar / barsPerSys, 0, numSystems - 1);
        float desiredY = 0.0f;
        if (useTwoPage) {
            int curSpread = sysPlace[curSys].pageIdx / 2;
            desiredY = std::clamp(curSpread * (pageH + spreadGapY), 0.0f, maxScrollY_);
        } else {
            desiredY = std::clamp(outerPadY + titleHeaderH + curSys * systemH - H * 0.22f, 0.0f, maxScrollY_);
        }
        scrollY_ += (desiredY - scrollY_) * 0.18f;
    } else {
        scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);
    }

    auto pageOrigin = [&](int pageIdx) -> QPointF {
        return L.pageOrigin(pageIdx, W, scrollY_);
    };

    // Draw paper page card(s)
    if (useTwoPage) {
        for (int pg = 0; pg < totalPages; ++pg) {
            QPointF orig = pageOrigin(pg);
            QRectF pr(orig.x(), orig.y(), pageW, pageH);
            if (pr.bottom() < -20.0f || pr.top() > H + 20.0f) continue;

            // Subtle book spine edge shadow + crisp archival/obsidian page card
            p.setPen(QPen(pal.borderHairline, 1.0));
            p.setBrush(pal.staffBg);
            p.drawRoundedRect(pr, 9.0, 9.0);

            // Page footer number (- 1 -, - 2 -)
            p.setFont(QFont("Georgia", 9));
            p.setPen(pal.textMuted);
            p.drawText(QRectF(pr.left(), pr.bottom() - footerH + 2.0f, pr.width(), footerH - 4.0f),
                       Qt::AlignCenter, QString("— %1 / %2 —").arg(pg + 1).arg(totalPages));
        }
    } else {
        QPointF orig = pageOrigin(0);
        QRectF pageRect(orig.x(), orig.y(), pageW, std::max(pageH, totalContentH - outerPadY * 2.0f));
        p.setPen(QPen(pal.borderHairline, 1.0));
        p.setBrush(pal.staffBg);
        p.drawRoundedRect(pageRect, 10.0, 10.0);
    }

    // Engraved Sheet Title & Tempo at top of Page 1
    {
        QPointF p0 = pageOrigin(0);
        float hdrTop = static_cast<float>(p0.y()) + 12.0f;
        if (hdrTop + titleHeaderH > 0.0f && hdrTop < H) {
            int titlePt = useTwoPage ? static_cast<int>(13 * std::clamp(zoomScale_, 0.9f, 1.15f))
                                     : static_cast<int>(15 * std::clamp(zoomScale_, 0.9f, 1.2f));
            p.setFont(QFont("Microsoft YaHei UI", titlePt, QFont::Bold));
            p.setPen(pal.textPrimary);
            p.drawText(QRectF(p0.x() + 20.0f, hdrTop, pageW - 40.0f, 28.0f),
                       Qt::AlignCenter, QString::fromStdWString(song_->title));

            p.setFont(QFont("Microsoft YaHei UI", 9));
            p.setPen(pal.textSecondary);
            QString keyLbl = keySignatureLabel(song_->keyFifths);
            QString subMeta = keyLbl.isEmpty()
                ? QStringLiteral("%1  ·  ♩ = %2  ·  %3/%4 拍")
                      .arg(QString::fromStdWString(song_->bookTitle))
                      .arg(song_->defaultBpm).arg(song_->beatsPerBar).arg(song_->beatUnit)
                : QStringLiteral("%1  ·  %2  ·  ♩ = %3  ·  %4/%5 拍")
                      .arg(QString::fromStdWString(song_->bookTitle), keyLbl)
                      .arg(song_->defaultBpm).arg(song_->beatsPerBar).arg(song_->beatUnit);
            p.drawText(QRectF(p0.x() + 20.0f, hdrTop + 30.0f, pageW - 40.0f, 20.0f),
                       Qt::AlignCenter, subMeta);
        }
    }

    const float keySigW = std::abs(song_->keyFifths) * (stepH * 2.0f) + (song_->keyFifths != 0 ? 8.0f : 0.0f);
    const bool preferFlats = (song_->keyFifths < 0);

    for (int sys = 0; sys < numSystems; ++sys) {
        float sysPageLeft = 0.0f;
        float sysTop = 0.0f;
        if (useTwoPage) {
            const auto& pl = sysPlace[sys];
            QPointF orig = pageOrigin(pl.pageIdx);
            sysPageLeft = static_cast<float>(orig.x());
            float topOff = (pl.pageIdx == 0) ? (pageTopInner + titleHeaderH) : pageTopInner;
            sysTop = static_cast<float>(orig.y()) + topOff + pl.slotInPage * systemH;
        } else {
            QPointF orig = pageOrigin(0);
            sysPageLeft = static_cast<float>(orig.x());
            sysTop = static_cast<float>(orig.y()) + pageTopInner + titleHeaderH + sys * systemH;
        }
        float sysBot = sysTop + systemH;
        if (sysBot < -24.0f || sysTop > H + 24.0f) continue;

        int firstBar = sys * barsPerSys;
        int barsInThisSys = std::min(barsPerSys, totalBars - firstBar);

        float sysLeft = sysPageLeft + pageMarginX;
        float sysRight = sysPageLeft + pageW - pageMarginX;
        float midY = sysTop + systemH * 0.52f;
        float trebleE4Y = midY - stepH * 3.0f;
        float bassA3Y   = midY + stepH * 3.0f;
        float topLineY  = trebleE4Y - 4.0f * lineGap;
        float botLineY  = bassA3Y + 4.0f * lineGap;

        // 5 Treble + 5 Bass lines
        p.setPen(QPen(pal.staffLine, 1.15));
        for (int i = 0; i < 5; ++i) {
            float ly = trebleE4Y - i * lineGap;
            p.drawLine(QPointF(sysLeft, ly), QPointF(sysRight, ly));
        }
        for (int i = 0; i < 5; ++i) {
            float ly = bassA3Y + i * lineGap;
            p.drawLine(QPointF(sysLeft, ly), QPointF(sysRight, ly));
        }
        // Left Grand Staff Bar + Classical Curly Brace {
        p.setPen(QPen(pal.staffLine, 2.2));
        p.drawLine(QPointF(sysLeft, topLineY), QPointF(sysLeft, botLineY));
        drawGrandBrace(p, sysLeft - 3.5f, topLineY, botLineY, pal.staffClef);

        // Clefs + Key Signature + Time Sig (on system 0)
        drawTrebleClef(p, sysLeft + stepH * 3.3f, trebleE4Y - lineGap, stepH, pal.staffClef);
        drawBassClef(p, sysLeft + stepH * 3.3f, bassA3Y + lineGap, stepH, pal.staffClef);
        drawKeySignature(p, sysLeft + stepH * 6.5f, trebleE4Y, bassA3Y, stepH, song_->keyFifths, pal.staffClef);

        float headerW = stepH * 7.1f + keySigW;
        if (sys == 0) {
            float tsX = sysLeft + headerW + 3.0f;
            p.setPen(pal.staffClef);
            if (MusicFont::isLoaded()) {
                p.setFont(MusicFont::fontForStaff(stepH));
                QString topNum = MusicFont::timeSigNumber(song_->beatsPerBar);
                QString botNum = MusicFont::timeSigNumber(song_->beatUnit);
                p.drawText(QPointF(tsX, trebleE4Y - 3.0f * lineGap), topNum);
                p.drawText(QPointF(tsX, trebleE4Y - 1.0f * lineGap), botNum);
                p.drawText(QPointF(tsX, bassA3Y + 1.0f * lineGap), topNum);
                p.drawText(QPointF(tsX, bassA3Y + 3.0f * lineGap), botNum);
            } else {
                p.setFont(QFont("Georgia", std::max(13, static_cast<int>(stepH * 2.5f)), QFont::Bold));
                p.drawText(QRectF(tsX, topLineY - 2, stepH * 3.2f, lineGap * 2.1f), Qt::AlignCenter, QString::number(song_->beatsPerBar));
                p.drawText(QRectF(tsX, topLineY + lineGap * 2.0f - 2, stepH * 3.2f, lineGap * 2.1f), Qt::AlignCenter, QString::number(song_->beatUnit));
                p.drawText(QRectF(tsX, bassA3Y - 2, stepH * 3.2f, lineGap * 2.1f), Qt::AlignCenter, QString::number(song_->beatsPerBar));
                p.drawText(QRectF(tsX, bassA3Y + lineGap * 2.0f - 2, stepH * 3.2f, lineGap * 2.1f), Qt::AlignCenter, QString::number(song_->beatUnit));
            }
            headerW += stepH * 4.2f;
        }

        float barsAreaLeft = sysLeft + headerW + 8.0f;
        float barW = std::max(90.0f, (sysRight - barsAreaLeft) / static_cast<float>(barsPerSys));

        // Draw each measure in this system
        for (int bOff = 0; bOff < barsInThisSys; ++bOff) {
            int mIdx = firstBar + bOff;
            double mStart = mIdx * barBeats;
            double mEnd   = mStart + barBeats;
            float bx0 = barsAreaLeft + bOff * barW;
            float bx1 = bx0 + barW;

            QRectF mRect(bx0, topLineY - 22.0f, barW, (botLineY - topLineY) + 42.0f);
            measureBoxes_.push_back({ mIdx, mStart, mRect });
            SheetOverlayLayer::paintMeasureBackdrop(p, *song_, overlayCfg_, pal, mIdx, bx0, bx1, topLineY, botLineY);

            // Hover Highlight (click any measure to jump!)
            if (hoveredMeasureIdx_ == mIdx && !finished_) {
                QColor hc = pal.accentBrass;
                hc.setAlphaF(0.06);
                p.fillRect(QRectF(bx0, topLineY - 8.0f, barW, (botLineY - topLineY) + 16.0f), hc);
            }

            // A-B Loop Highlight Tint
            if (loopA_ >= 0.0 && loopB_ > loopA_ && mStart >= loopA_ - 0.01 && mEnd <= loopB_ + 0.01) {
                QColor lc = pal.accentBrass;
                lc.setAlphaF(0.11);
                p.fillRect(QRectF(bx0, topLineY - 8.0f, barW, (botLineY - topLineY) + 16.0f), lc);
            }

            // Measure number + optional mistake heatmap badge
            p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
            p.setPen(pal.textMuted);
            p.drawText(QRectF(bx0 + 4.0f, topLineY - 20.0f, 36.0f, 16.0f),
                       Qt::AlignLeft | Qt::AlignVCenter, QString::number(mIdx + 1));

            if (mIdx < static_cast<int>(measureMistakes_.size()) && measureMistakes_[mIdx] > 0) {
                int mc = measureMistakes_[mIdx];
                QRectF pill(bx1 - 40.0f, topLineY - 20.0f, 34.0f, 16.0f);
                QColor bg = pal.statusRecord;
                bg.setAlphaF(0.20);
                p.setPen(Qt::NoPen);
                p.setBrush(bg);
                p.drawRoundedRect(pill, 4.0, 4.0);
                p.setPen(pal.statusRecord);
                p.drawText(pill, Qt::AlignCenter, QString("×%1").arg(mc));
            }

            // Check Repeat Barlines (||: and :||) & Volta Brackets (1. / 2.)
            bool hasForwardRepeat = false;
            bool hasBackwardRepeat = false;
            int voltaTag = 0; // 1 = Volta 1., 2 = Volta 2.
            bool voltaClosedRight = false;
            for (const auto& rep : song_->repeats) {
                if (rep.startMeasure == mIdx && rep.startMeasure > 0) hasForwardRepeat = true;
                if (rep.endMeasure == mIdx) hasBackwardRepeat = true;
                if (rep.volta1Start >= 0 && mIdx >= rep.volta1Start && mIdx <= rep.endMeasure) {
                    voltaTag = 1;
                    if (mIdx == rep.endMeasure) voltaClosedRight = true;
                }
                if (rep.volta2Start >= 0 && mIdx == rep.volta2Start) {
                    voltaTag = 2;
                }
            }

            auto drawRepeatDots = [&](float dotX) {
                p.setPen(Qt::NoPen);
                p.setBrush(pal.accentBrass);
                float r = std::max(2.0f, stepH * 0.34f);
                // Spaces 2 & 3 of Treble & Bass staves
                p.drawEllipse(QPointF(dotX, trebleE4Y - lineGap * 1.5f), r, r);
                p.drawEllipse(QPointF(dotX, trebleE4Y - lineGap * 2.5f), r, r);
                p.drawEllipse(QPointF(dotX, bassA3Y + lineGap * 1.5f), r, r);
                p.drawEllipse(QPointF(dotX, bassA3Y + lineGap * 2.5f), r, r);
            };

            if (hasForwardRepeat) {
                p.setPen(QPen(pal.accentBrass, 3.2));
                p.drawLine(QPointF(bx0 + 1.5f, topLineY), QPointF(bx0 + 1.5f, botLineY));
                p.setPen(QPen(pal.accentBrass, 1.3));
                p.drawLine(QPointF(bx0 + 6.5f, topLineY), QPointF(bx0 + 6.5f, botLineY));
                drawRepeatDots(bx0 + 12.0f);
            }

            // Barline on right edge (normal, final double ||, or backward repeat :||)
            bool isLastBar = (mIdx == totalBars - 1);
            if (hasBackwardRepeat) {
                drawRepeatDots(bx1 - 12.5f);
                p.setPen(QPen(pal.accentBrass, 1.3));
                p.drawLine(QPointF(bx1 - 6.5f, topLineY), QPointF(bx1 - 6.5f, botLineY));
                p.setPen(QPen(pal.accentBrass, 3.4));
                p.drawLine(QPointF(bx1 - 1.5f, topLineY), QPointF(bx1 - 1.5f, botLineY));
            } else if (isLastBar) {
                p.setPen(QPen(pal.staffLine, 1.3));
                p.drawLine(QPointF(bx1 - 5.5f, topLineY), QPointF(bx1 - 5.5f, botLineY));
                p.setPen(QPen(pal.staffLine, 3.2));
                p.drawLine(QPointF(bx1 - 1.0f, topLineY), QPointF(bx1 - 1.0f, botLineY));
            } else {
                p.setPen(QPen(pal.staffLine, 1.2));
                p.drawLine(QPointF(bx1, topLineY), QPointF(bx1, botLineY));
            }

            // Volta 1. / 2. Bracket above measure
            if (voltaTag > 0) {
                float vy = topLineY - 26.0f;
                p.setPen(QPen(pal.accentBrass, 1.6));
                p.drawLine(QPointF(bx0 + 2.0f, vy + 12.0f), QPointF(bx0 + 2.0f, vy));
                p.drawLine(QPointF(bx0 + 2.0f, vy), QPointF(bx1 - 2.0f, vy));
                if (voltaClosedRight) {
                    p.drawLine(QPointF(bx1 - 2.0f, vy), QPointF(bx1 - 2.0f, vy + 12.0f));
                }
                p.setFont(QFont("Georgia", 9, QFont::Bold));
                p.setPen(pal.accentBrass);
                p.drawText(QRectF(bx0 + 7.0f, vy + 1.0f, 36.0f, 15.0f),
                           Qt::AlignLeft | Qt::AlignVCenter,
                           voltaTag == 1 ? QStringLiteral("1.") : QStringLiteral("2."));
            }

            // Notes belonging to this measure: group by (hand, beat) for chord stems & 8th/16th beaming!
            float notePadL = hasForwardRepeat ? 24.0f : 18.0f;
            float notePadR = hasBackwardRepeat ? 24.0f : 18.0f;
            float usableW = std::max(28.0f, barW - notePadL - notePadR);
            float rx = stepH * 1.22f;
            float ry = stepH * 0.86f;

            struct HeadItem {
                int midi, step, acc, finger;
                float ny, xOff;
                QColor col;
                bool glow;
                bool tieIn;
                bool tieOut;
            };
            struct ChordEvent {
                double beat;
                double dur;
                float x;
                bool isBass;
                bool isWhole, isHalf, isEighth, isSixteenth, isDotted;
                bool stemDown;
                float minY, maxY;
                float stemX, stemTipY;
                QColor stemCol;
                std::vector<HeadItem> heads;
            };

            for (int hand = 0; hand <= 1; ++hand) {
                bool isBass = (hand == 1);
                std::vector<ChordEvent> events;
                // Per-measure accidental state machine (resets cleanly at each barline!)
                std::map<int, int> measAccState;

                auto resolveMeasureAccidental = [&](int midiNote, bool isTiedContinuation) -> int {
                    int rawAcc = MusicTheory::getAccidental(midiNote, preferFlats);
                    int step = MusicTheory::getDiatonicStep(midiNote, preferFlats);
                    int diatonicPc = ((step % 7) + 7) % 7;
                    int curAcc = measAccState.count(step)
                        ? measAccState[step]
                        : keyAccidentalForDiatonic(diatonicPc, song_->keyFifths);
                    if (isTiedContinuation && bOff > 0) {
                        measAccState[step] = rawAcc;
                        return 0; // continuation across barline on same system never repeats accidental
                    }
                    if (rawAcc == curAcc) return 0;
                    measAccState[step] = rawAcc;
                    return (rawAcc == 0) ? 2 : rawAcc; // 2 = natural sign (♮)
                };

                for (size_t i = 0; i < song_->notes.size(); ++i) {
                    const auto& n = song_->notes[i];
                    if (n.hand != hand) continue;
                    double nEnd = n.startBeat + n.durationBeat;
                    bool startsHere = (n.startBeat >= mStart - 1e-4 && n.startBeat < mEnd - 1e-4);
                    bool carriesIn  = (n.startBeat < mStart - 1e-4 && nEnd > mStart + 0.14);
                    if (!startsHere && !carriesIn) continue;

                    double segStart = startsHere ? n.startBeat : mStart;
                    double segEnd   = std::min(mEnd, nEnd);
                    double segDur   = std::max(0.12, segEnd - segStart);
                    bool tieIn  = carriesIn;
                    bool tieOut = (nEnd > mEnd + 0.14);

                    double frac = std::clamp((segStart - mStart) / barBeats, 0.0, 0.99);
                    float nx = bx0 + notePadL + static_cast<float>(frac) * usableW;
                    int step = MusicTheory::getDiatonicStep(n.midiNote, preferFlats);
                    int acc  = resolveMeasureAccidental(n.midiNote, tieIn);
                    float ny = isBass
                        ? ((step == 28) ? midY : (bassA3Y + (26 - step) * stepH))
                        : ((step == 28) ? midY : (trebleE4Y - (step - 30) * stepH));

                    const auto& st = (i < states_.size()) ? states_[i] : SheetNoteRenderState{};
                    QColor col;
                    if (st.isAuto)         col = pal.notePlayback;
                    else if (st.hit)       col = pal.statusOnline;
                    else if (st.isWaiting) col = pal.accentBrass;
                    else                   col = isBass ? pal.handLeft : pal.handRight;

                    HeadItem hi{ n.midiNote, step, acc, tieIn ? 0 : n.finger, ny, 0.0f, col, st.isWaiting && !tieIn, tieIn, tieOut };
                    if (!events.empty() && std::fabs(events.back().beat - segStart) < 0.03) {
                        events.back().heads.push_back(hi);
                        events.back().dur = std::min(events.back().dur, segDur);
                        if (st.isWaiting && !tieIn) events.back().stemCol = pal.accentBrass;
                    } else {
                        ChordEvent ev{};
                        ev.beat = segStart;
                        ev.dur  = segDur;
                        ev.x    = nx;
                        ev.isBass = isBass;
                        ev.stemCol = col;
                        ev.heads.push_back(hi);
                        events.push_back(std::move(ev));
                    }
                }

                // Finalize each chord's geometry (2nd-interval offsets, stem direction & length)
                for (auto& ev : events) {
                    std::sort(ev.heads.begin(), ev.heads.end(), [](const HeadItem& a, const HeadItem& b) {
                        return a.step < b.step;
                    });
                    for (size_t k = 1; k < ev.heads.size(); ++k) {
                        if (std::abs(ev.heads[k].step - ev.heads[k - 1].step) <= 1 && ev.heads[k - 1].xOff == 0.0f) {
                            ev.heads[k].xOff = rx * 1.95f;
                        }
                    }
                    ev.isWhole     = (ev.dur >= 3.35);
                    ev.isHalf      = (!ev.isWhole && ev.dur >= 1.60);
                    ev.isEighth    = (ev.dur < 0.72 && ev.dur >= 0.34);
                    ev.isSixteenth = (ev.dur < 0.34);
                    ev.isDotted    = (ev.dur >= 2.65 && ev.dur <= 3.25) ||
                                     (ev.dur >= 1.32 && ev.dur <= 1.59) ||
                                     (ev.dur >= 0.65 && ev.dur <= 0.78);

                    int avgStep = 0;
                    ev.minY = 1e9f; ev.maxY = -1e9f;
                    for (const auto& h : ev.heads) {
                        avgStep += h.step;
                        ev.minY = std::min(ev.minY, h.ny);
                        ev.maxY = std::max(ev.maxY, h.ny);
                    }
                    avgStep /= std::max<int>(1, static_cast<int>(ev.heads.size()));
                    int midStep = isBass ? 22 : 34;
                    ev.stemDown = (avgStep >= midStep);
                    ev.stemX    = ev.stemDown ? (ev.x - rx * 0.85f) : (ev.x + rx * 0.85f);
                    float stemLen = stepH * 5.7f;
                    ev.stemTipY = ev.stemDown ? (ev.maxY + stemLen) : (ev.minY - stemLen);
                }

                // Identify beamed 8th/16th groups (within same half-bar in 4/4 or per beat in 3/4)
                std::vector<bool> beamed(events.size(), false);
                double beamUnit = (song_->beatsPerBar == 4 && song_->beatUnit == 4) ? 2.0 : 1.0;

                size_t idx = 0;
                while (idx < events.size()) {
                    if (!(events[idx].isEighth || events[idx].isSixteenth)) { idx++; continue; }
                    size_t end = idx;
                    int grpBucket = static_cast<int>(std::floor((events[idx].beat - mStart + 1e-4) / beamUnit));
                    while (end + 1 < events.size()) {
                        const auto& cur = events[end];
                        const auto& nxt = events[end + 1];
                        int nxtBucket = static_cast<int>(std::floor((nxt.beat - mStart + 1e-4) / beamUnit));
                        if ((nxt.isEighth || nxt.isSixteenth) &&
                            nxtBucket == grpBucket &&
                            (nxt.beat - cur.beat) <= 0.56) {
                            end++;
                        } else {
                            break;
                        }
                    }

                    if (end > idx) {
                        // Unify stem direction across the beamed group
                        int downVotes = 0;
                        for (size_t k = idx; k <= end; ++k) downVotes += events[k].stemDown ? 1 : -1;
                        bool grpDown = (downVotes >= 0);

                        float tipY = grpDown ? -1e9f : 1e9f;
                        for (size_t k = idx; k <= end; ++k) {
                            events[k].stemDown = grpDown;
                            events[k].stemX = grpDown ? (events[k].x - rx * 0.85f) : (events[k].x + rx * 0.85f);
                            float candidate = grpDown ? (events[k].maxY + stepH * 5.5f) : (events[k].minY - stepH * 5.5f);
                            tipY = grpDown ? std::max(tipY, candidate) : std::min(tipY, candidate);
                            beamed[k] = true;
                        }
                        // Slight musical slope clamped to 1.5*stepH
                        float yFirst = grpDown ? (events[idx].maxY + stepH * 5.5f) : (events[idx].minY - stepH * 5.5f);
                        float yLast  = grpDown ? (events[end].maxY + stepH * 5.5f) : (events[end].minY - stepH * 5.5f);
                        float slope = std::clamp(yLast - yFirst, -stepH * 1.4f, stepH * 1.4f);
                        float yA = tipY - (grpDown ? 0.0f : 0.0f);
                        float yB = tipY;
                        if (std::fabs(slope) > 0.5f) {
                            if (grpDown) {
                                yA = (slope > 0) ? (tipY - slope * 0.5f) : tipY;
                                yB = (slope > 0) ? tipY : (tipY + slope * 0.5f);
                            } else {
                                yA = (slope < 0) ? (tipY - slope * 0.5f) : tipY;
                                yB = (slope < 0) ? tipY : (tipY + slope * 0.5f);
                            }
                        }

                        float xA = events[idx].stemX;
                        float xB = events[end].stemX;
                        float span = std::max(1.0f, xB - xA);
                        for (size_t k = idx; k <= end; ++k) {
                            float t = (events[k].stemX - xA) / span;
                            events[k].stemTipY = yA + (yB - yA) * t;
                            // Draw stem to beam
                            p.setPen(QPen(events[k].stemCol, 1.35, Qt::SolidLine, Qt::RoundCap));
                            float originY = grpDown ? events[k].minY : events[k].maxY;
                            p.drawLine(QPointF(events[k].stemX, originY), QPointF(events[k].stemX, events[k].stemTipY));
                        }
                        // Primary beam
                        p.setPen(QPen(events[idx].stemCol, 3.2, Qt::SolidLine, Qt::FlatCap));
                        p.drawLine(QPointF(xA, yA), QPointF(xB, yB));

                        // Secondary 16th beam for consecutive 16th notes
                        bool all16 = true;
                        for (size_t k = idx; k <= end; ++k) if (!events[k].isSixteenth) all16 = false;
                        if (all16) {
                            float off2 = grpDown ? -4.8f : 4.8f;
                            p.setPen(QPen(events[idx].stemCol, 2.4, Qt::SolidLine, Qt::FlatCap));
                            p.drawLine(QPointF(xA, yA + off2), QPointF(xB, yB + off2));
                        }
                    }
                    idx = end + 1;
                }

                // Draw noteheads, ledger lines, accidentals, dots, fingering & un-beamed stems/flags
                for (size_t k = 0; k < events.size(); ++k) {
                    const auto& ev = events[k];

                    // Un-beamed stem & flag
                    if (!ev.isWhole && !beamed[k]) {
                        float originY = ev.stemDown ? ev.minY : ev.maxY;
                        p.setPen(QPen(ev.stemCol, 1.4, Qt::SolidLine, Qt::RoundCap));
                        p.drawLine(QPointF(ev.stemX, originY), QPointF(ev.stemX, ev.stemTipY));

                        if (ev.isEighth || ev.isSixteenth) {
                            if (MusicFont::isLoaded()) {
                                p.setFont(MusicFont::fontForStaff(stepH));
                                p.setPen(ev.stemCol);
                                QString fl = ev.isSixteenth
                                    ? (ev.stemDown ? MusicFont::flag16thDown() : MusicFont::flag16thUp())
                                    : (ev.stemDown ? MusicFont::flag8thDown() : MusicFont::flag8thUp());
                                p.drawText(QPointF(ev.stemX, ev.stemTipY), fl);
                            } else {
                                auto drawFlag = [&](float fy) {
                                    QPainterPath fp;
                                    fp.moveTo(ev.stemX, fy);
                                    if (ev.stemDown) {
                                        fp.cubicTo(ev.stemX + stepH * 1.4f, fy - stepH * 0.8f,
                                                   ev.stemX + stepH * 1.9f, fy - stepH * 2.2f,
                                                   ev.stemX + stepH * 0.7f, fy - stepH * 3.1f);
                                    } else {
                                        fp.cubicTo(ev.stemX + stepH * 1.4f, fy + stepH * 0.8f,
                                                   ev.stemX + stepH * 1.9f, fy + stepH * 2.2f,
                                                   ev.stemX + stepH * 0.7f, fy + stepH * 3.1f);
                                    }
                                    p.setPen(QPen(ev.stemCol, 1.6, Qt::SolidLine, Qt::RoundCap));
                                    p.setBrush(Qt::NoBrush);
                                    p.drawPath(fp);
                                };
                                drawFlag(ev.stemTipY);
                                if (ev.isSixteenth) {
                                    drawFlag(ev.stemDown ? (ev.stemTipY - stepH * 1.2f) : (ev.stemTipY + stepH * 1.2f));
                                }
                            }
                        }
                    }

                    // Draw each notehead in this chord
                    for (const auto& hi : ev.heads) {
                        float nx = ev.x + hi.xOff;
                        float ny = hi.ny;

                        // Ledger lines
                        p.setPen(QPen(pal.staffLine, 1.1));
                        if (!isBass) {
                            if (hi.step <= 28) {
                                for (int s = 28; s >= hi.step; s -= 2) {
                                    float ly = (s == 28) ? midY : (trebleE4Y - (s - 30) * stepH);
                                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                                }
                            } else if (hi.step >= 40) {
                                for (int s = 40; s <= hi.step; s += 2) {
                                    float ly = trebleE4Y - (s - 30) * stepH;
                                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                                }
                            }
                        } else {
                            if (hi.step >= 28) {
                                for (int s = 28; s <= hi.step; s += 2) {
                                    float ly = (s == 28) ? midY : (bassA3Y + (26 - s) * stepH);
                                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                                }
                            } else if (hi.step <= 16) {
                                for (int s = 16; s >= hi.step; s -= 2) {
                                    float ly = bassA3Y + (26 - s) * stepH;
                                    p.drawLine(QPointF(nx - rx * 1.55f, ly), QPointF(nx + rx * 1.55f, ly));
                                }
                            }
                        }

                        if (hi.glow) {
                            QColor rc = pal.accentBrass; rc.setAlphaF(0.45);
                            p.setPen(QPen(rc, 2.0));
                            p.setBrush(Qt::NoBrush);
                            p.drawEllipse(QPointF(nx, ny), rx * 1.75f, ry * 1.85f);
                        }

                        if (hi.acc != 0) {
                            p.setPen(hi.col);
                            if (MusicFont::isLoaded()) {
                                p.setFont(MusicFont::fontForStaff(stepH));
                                QString aSym = (hi.acc == 1) ? MusicFont::accSharp()
                                                             : (hi.acc == -1 ? MusicFont::accFlat() : MusicFont::accNatural());
                                p.drawText(QPointF(ev.x - rx * 2.4f, ny), aSym);
                            } else {
                                QString aSym = (hi.acc == 1) ? QStringLiteral("♯") : (hi.acc == -1 ? QStringLiteral("♭") : QStringLiteral("♮"));
                                p.setFont(QFont("Segoe UI Symbol", std::max(9, static_cast<int>(stepH * 2.0f)), QFont::Bold));
                                p.drawText(QRectF(ev.x - rx * 3.0f, ny - 12.0f, rx * 2.0f, 24.0f), Qt::AlignCenter, aSym);
                            }
                        }

                        p.save();
                        p.translate(nx, ny);
                        p.rotate(-18.0);
                        if (ev.isWhole || ev.isHalf) {
                            p.setPen(QPen(hi.col, std::max(1.5f, stepH * 0.32f)));
                            p.setBrush(pal.staffBg);
                        } else {
                            p.setPen(Qt::NoPen);
                            p.setBrush(hi.col);
                        }
                        p.drawEllipse(QPointF(0, 0), rx, ry);
                        p.restore();

                        if (ev.isDotted) {
                            p.setPen(Qt::NoPen);
                            p.setBrush(hi.col);
                            p.drawEllipse(QPointF(nx + rx + 3.2f, ny - stepH * 0.25f), 1.8f, 1.8f);
                        }

                        // Curved Bezier Tie Arcs across barlines & system breaks
                        bool curveUp = ev.isWhole ? (!isBass) : ev.stemDown;
                        if (hi.tieOut) {
                            float tStart = nx + rx * 1.15f;
                            float tEnd = (bOff + 1 < barsInThisSys)
                                ? (bx1 + notePadL - rx * 1.15f)
                                : (bx1 - 2.0f);
                            drawTaperedTieArc(p, tStart, tEnd, ny, curveUp, stepH, hi.col);
                        }
                        if (hi.tieIn && bOff == 0) {
                            float tStart = std::max(bx0 + 2.0f, nx - rx * 3.0f);
                            float tEnd   = nx - rx * 1.15f;
                            drawTaperedTieArc(p, tStart, tEnd, ny, curveUp, stepH, hi.col);
                        }
                    }

                    // Fingering label placed cleanly clear of stems/beams
                    if (showLabels_ && ev.heads.size() == 1) {
                        const auto& h0 = ev.heads[0];
                        if (h0.finger >= 1 && h0.finger <= 5) {
                            p.setFont(QFont("Microsoft YaHei UI", 7, QFont::Bold));
                            p.setPen(pal.accentBrass);
                            float fy = isBass
                                ? (std::max(h0.ny + stepH * 2.0f, (ev.stemDown ? ev.stemTipY + 2.0f : h0.ny + stepH * 2.0f)))
                                : (std::min(h0.ny - stepH * 3.2f, (!ev.stemDown ? ev.stemTipY - 13.0f : h0.ny - stepH * 3.2f)));
                            p.drawText(QRectF(ev.x - 8, fy, 16, 12), Qt::AlignCenter, QString::number(h0.finger));
                        } else if (showSolfege_) {
                            NoteInfo ni = MusicTheory::getNoteInfo(h0.midi, preferFlats);
                            p.setFont(QFont("Microsoft YaHei UI", 7));
                            p.setPen(pal.textMuted);
                            float fy = isBass ? (h0.ny + stepH * 1.9f) : (h0.ny - stepH * 3.2f);
                            p.drawText(QRectF(ev.x - 14, fy, 28, 12), Qt::AlignCenter, QString::fromStdWString(ni.solfege));
                        }
                    }
                }

                // Automatic Standard Musical Rest Filling (Whole / Half / Quarter / Eighth rests!)
                if (MusicFont::isLoaded()) {
                    p.setFont(MusicFont::fontForStaff(stepH));
                    QColor restCol = pal.staffClef;
                    restCol.setAlphaF(0.76);
                    p.setPen(restCol);
                    float line4Y = isBass ? (bassA3Y + lineGap) : (trebleE4Y - 3.0f * lineGap);
                    float line3Y = isBass ? (bassA3Y + 2.0f * lineGap) : (trebleE4Y - 2.0f * lineGap);

                    if (events.empty()) {
                        // Whole-measure rest centered in measure
                        p.drawText(QPointF(bx0 + barW * 0.5f - stepH * 1.1f, line4Y), MusicFont::restWhole());
                    } else {
                        std::vector<std::pair<double, double>> spans;
                        for (const auto& ev : events) {
                            double s0 = std::clamp(ev.beat - mStart, 0.0, barBeats);
                            // Round visual articulation gap (0.92x) back up slightly so contiguous notes don't trigger rests
                            double s1 = std::clamp(s0 + ev.dur * 1.10, s0, barBeats);
                            if (!spans.empty() && s0 <= spans.back().second + 0.14) {
                                spans.back().second = std::max(spans.back().second, s1);
                            } else {
                                spans.push_back({ s0, s1 });
                            }
                        }

                        auto drawRestsInGap = [&](double g0, double g1) {
                            double cur = g0;
                            while (g1 - cur >= 0.42) {
                                double rem = g1 - cur;
                                double rDur = 0.5;
                                QString glyph = MusicFont::restEighth();
                                float ryPos = line3Y;
                                if (rem >= 1.85 && std::fmod(cur + 0.05, 1.0) < 0.12) {
                                    rDur = 2.0; glyph = MusicFont::restHalf(); ryPos = line3Y;
                                } else if (rem >= 0.88) {
                                    rDur = 1.0; glyph = MusicFont::restQuarter(); ryPos = line3Y;
                                }
                                float rxPos = bx0 + notePadL + static_cast<float>(cur / barBeats) * usableW;
                                p.drawText(QPointF(rxPos, ryPos), glyph);
                                cur += rDur;
                            }
                        };

                        double prevEnd = 0.0;
                        for (const auto& sp : spans) {
                            if (sp.first - prevEnd >= 0.42) drawRestsInGap(prevEnd, sp.first);
                            prevEnd = std::max(prevEnd, sp.second);
                        }
                        if (barBeats - prevEnd >= 0.42) drawRestsInGap(prevEnd, barBeats);
                    }
                }
            }

            // Dynamic Markings (pp / p / mp / mf / f / ff) with automatic notehead collision avoidance
            if (!song_->dynamics.empty()) {
                QFont dynFont("Georgia", std::max(10, static_cast<int>(stepH * 1.85f)), QFont::Bold, true);
                p.setFont(dynFont);
                for (const auto& dm : song_->dynamics) {
                    if (dm.beat >= mStart - 1e-4 && dm.beat < mEnd - 1e-4) {
                        double frac = std::clamp((dm.beat - mStart) / barBeats, 0.0, 0.95);
                        float dx = bx0 + notePadL + static_cast<float>(frac) * usableW;

                        // Collect nearby notehead Y positions to guarantee zero overlap
                        std::vector<float> nearYs;
                        for (const auto& n : song_->notes) {
                            if (std::fabs(n.startBeat - dm.beat) <= 0.75) {
                                int ns = MusicTheory::getDiatonicStep(n.midiNote, preferFlats);
                                float ny = (n.hand == 1)
                                    ? ((ns == 28) ? midY : (bassA3Y + (26 - ns) * stepH))
                                    : ((ns == 28) ? midY : (trebleE4Y - (ns - 30) * stepH));
                                nearYs.push_back(ny);
                            }
                        }

                        auto isClearY = [&](float cy) -> bool {
                            for (float ny : nearYs) {
                                if (std::fabs(ny - cy) < stepH * 2.15f) return false;
                            }
                            return true;
                        };

                        // Priority: inter-staff center (if completely clear of notes) -> cleanly below bass staff (never touches staff lines!)
                        float dy = midY;
                        if (!isClearY(midY)) {
                            float maxNearY = botLineY;
                            for (float ny : nearYs) maxNearY = std::max(maxNearY, ny);
                            dy = std::max(botLineY + stepH * 2.7f, maxNearY + stepH * 2.8f);
                        }

                        QRectF dRect(dx - 18.0f, dy - stepH * 1.55f, 36.0f, stepH * 3.1f);
                        p.setPen(pal.textPrimary);
                        p.drawText(dRect, Qt::AlignCenter, QString::fromStdWString(dm.text));
                    }
                }
            }

            // Playhead cursor inside active measure
            SheetOverlayLayer::paintMeasureForeground(p, *song_, overlayCfg_, pal, mIdx, mStart, mEnd, barBeats, bx0, notePadL, usableW, stepH, topLineY, trebleE4Y, midY, bassA3Y, botLineY);
            if (currentBeat_ >= mStart - 1e-4 && currentBeat_ < mEnd + (isLastBar ? 0.5 : 0.0)) {
                double frac = std::clamp((currentBeat_ - mStart) / barBeats, 0.0, 1.0);
                float px = bx0 + notePadL + static_cast<float>(frac) * usableW;
                QColor pc = isWaiting_ ? pal.accentBrass : pal.statusOnline;
                pc.setAlphaF(0.75);
                p.setPen(QPen(pc, 2.0));
                p.drawLine(QPointF(px, topLineY - 10.0f), QPointF(px, botLineY + 10.0f));

                // Draw live wrong pressed notes in Crimson right at playhead!
                for (int wm : wrongNotes_) {
                    bool isBassW = (wm < 60);
                    int wStep = MusicTheory::getDiatonicStep(wm, preferFlats);
                    int wAcc  = displayedAccidental(wm, song_->keyFifths);
                    float wy = isBassW
                        ? ((wStep == 28) ? midY : (bassA3Y + (26 - wStep) * stepH))
                        : ((wStep == 28) ? midY : (trebleE4Y - (wStep - 30) * stepH));
                    drawEngravedNote(p, px + 8.0f, wy, wStep, wAcc, 1.0, isBassW, 0, wm,
                                     preferFlats, stepH, midY, trebleE4Y, bassA3Y, pal, pal.statusRecord, false);
                }
            }
        }
    }

    // Minimalist Scrollbar Indicator on Right Edge
    if (maxScrollY_ > 1.0f) {
        float trackH = H - 20.0f;
        float thumbH = std::max(28.0f, trackH * (H / (H + maxScrollY_)));
        float thumbY = 10.0f + (scrollY_ / maxScrollY_) * (trackH - thumbH);
        QColor tc = pal.accentBrass;
        tc.setAlphaF(0.45);
        p.setPen(Qt::NoPen);
        p.setBrush(tc);
        p.drawRoundedRect(QRectF(W - 8.0f, thumbY, 4.5f, thumbH), 2.2, 2.2);
    }
}

} // namespace piano::qtui
