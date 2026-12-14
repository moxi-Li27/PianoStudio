#include "waterfall_cpu_canvas.h"
#include "piano_keyboard_widget.h"

#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

namespace piano::qtui {

WaterfallCpuCanvas::WaterfallCpuCanvas(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(180);
    setMouseTracking(true);
}

void WaterfallCpuCanvas::addHitBurst(int midiNote, bool isLeft) {
    if (!animationsEnabled_) return;
    bursts_.push_back({ midiNote, isLeft, 0.0f });
}

void WaterfallCpuCanvas::tickAnimations(float dt) {
    pulsePhase_ += dt * 5.0f;
    if (pulsePhase_ > 6.283185f) pulsePhase_ -= 6.283185f;
    for (auto& b : bursts_) b.age += dt;
    bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(),
                                 [](const WaterfallHitBurst& b) { return b.age >= 0.45f; }),
                  bursts_.end());
}

void WaterfallCpuCanvas::wheelEvent(QWheelEvent* event) {
    if (!scene_.song) return;
    double delta = (event->angleDelta().y() > 0) ? -1.0 : 1.0;
    double target = std::clamp(scene_.currentBeat + delta, -1.5, std::max(0.0, scene_.song->totalBeats));
    emit seekRequested(target);
    event->accept();
}

void WaterfallCpuCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !scene_.song) return;
    if (scene_.finished) {
        if (replayBtnRect_.contains(event->position())) {
            emit replayRequested();
            return;
        }
        if (nextBtnRect_.contains(event->position())) {
            emit nextLessonRequested();
            return;
        }
        if (scene_.worstMeasureIdx >= 0 && worstBtnRect_.contains(event->position())) {
            emit loopWorstMeasureRequested(scene_.worstMeasureIdx);
            return;
        }
    }
    if (event->position().y() <= 18.0 && scene_.song->totalBeats > 0.0) {
        scrubbing_ = true;
        scrubAtX(event->position().x());
    }
}

void WaterfallCpuCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (scrubbing_ && scene_.song && scene_.song->totalBeats > 0.0) {
        scrubAtX(event->position().x());
    }
}

void WaterfallCpuCanvas::mouseReleaseEvent(QMouseEvent*) {
    scrubbing_ = false;
}

void WaterfallCpuCanvas::scrubAtX(double x) {
    std::array<PianoKeyboardWidget::KeyColumn, 128> cols{};
    PianoKeyboardWidget::computeKeyColumns(static_cast<float>(width()), cols);
    int minM = PianoKeyboardWidget::visibleMinMidi();
    int maxM = PianoKeyboardWidget::visibleMaxMidi();
    double left = cols[minM].x;
    double span = std::max(10.0, static_cast<double>(cols[maxM].x + cols[maxM].width - cols[minM].x));
    double frac = std::clamp((x - left) / span, 0.0, 1.0);
    emit seekRequested(frac * scene_.song->totalBeats);
}

void WaterfallCpuCanvas::paintEvent(QPaintEvent*) {
    ++renderedFrames_;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const auto pal = getPalette(theme_);
    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());

    p.fillRect(rect(), pal.bgCanvas);

    std::array<PianoKeyboardWidget::KeyColumn, 128> cols{};
    PianoKeyboardWidget::computeKeyColumns(W, cols);
    const int minM = PianoKeyboardWidget::visibleMinMidi();
    const int maxM = PianoKeyboardWidget::visibleMaxMidi();
    const float bedLeft  = cols[minM].x;
    const float bedRight = cols[maxM].x + cols[maxM].width;
    const float bedW     = std::max(100.0f, bedRight - bedLeft);

    const float scrubH = 12.0f;
    const float stageTop = scrubH + 2.0f;
    const float hitY = H - 3.0f;
    const float stageH = std::max(60.0f, hitY - stageTop);
    const double visibleBeats = 6.2;
    const double pxPerBeat = stageH / visibleBeats;

    p.fillRect(QRectF(bedLeft, stageTop, bedW, stageH), pal.staffBg);
    if (bedLeft > 10.0f) {
        p.setPen(QPen(pal.borderHairline, 1.0));
        p.drawLine(QPointF(bedLeft - 1.0f, stageTop), QPointF(bedLeft - 1.0f, hitY));
        p.drawLine(QPointF(bedRight + 1.0f, stageTop), QPointF(bedRight + 1.0f, hitY));
    }

    // 1. Subtle key-lane background guides
    QColor blackLaneCol = (theme_ == UiTheme::ObsidianDark)
        ? QColor(255, 255, 255, 7)
        : QColor(0, 0, 0, 10);
    QColor octaveLineCol = pal.borderHairline;
    octaveLineCol.setAlphaF(0.42);
    QColor midCCol = pal.middleC;
    midCCol.setAlphaF(0.32);

    for (int m = minM; m <= maxM; ++m) {
        const auto& c = cols[m];
        if (c.width <= 0.0f) continue;
        if (c.isBlack) {
            p.fillRect(QRectF(c.x, stageTop, c.width, stageH), blackLaneCol);
        } else if ((m % 12) == 0) {
            p.setPen(QPen(m == 60 ? midCCol : octaveLineCol, m == 60 ? 1.4 : 0.9));
            p.drawLine(QPointF(c.x, stageTop), QPointF(c.x, hitY));
        }
    }

    const SongData* song = scene_.song;
    if (!song) return;

    // 2. Measure & Beat Gridlines + A-B Loop Band
    double barBeats = static_cast<double>(song->beatsPerBar) * (4.0 / std::max(1, song->beatUnit));
    if (barBeats <= 0.0) barBeats = 4.0;
    double beatStep = 4.0 / std::max(1, song->beatUnit);

    if (scene_.loopA >= 0.0 && scene_.loopB > scene_.loopA) {
        float yTop = static_cast<float>(hitY - (scene_.loopB - scene_.currentBeat) * pxPerBeat);
        float yBot = static_cast<float>(hitY - (scene_.loopA - scene_.currentBeat) * pxPerBeat);
        float cy0 = std::clamp(yTop, stageTop, hitY);
        float cy1 = std::clamp(yBot, stageTop, hitY);
        if (cy1 > cy0) {
            QColor lc = pal.accentBrass;
            lc.setAlphaF(0.08);
            p.fillRect(QRectF(bedLeft, cy0, bedW, cy1 - cy0), lc);
        }
        p.setPen(QPen(pal.accentBrass, 1.4, Qt::DashLine));
        if (yBot >= stageTop && yBot <= hitY) p.drawLine(QPointF(bedLeft, yBot), QPointF(bedRight, yBot));
        if (yTop >= stageTop && yTop <= hitY) p.drawLine(QPointF(bedLeft, yTop), QPointF(bedRight, yTop));
    }

    QColor barLineCol = pal.borderHairline; barLineCol.setAlphaF(0.75);
    QColor beatLineCol = pal.borderHairline; beatLineCol.setAlphaF(0.22);
    QFont barFont("Microsoft YaHei UI", 8, QFont::DemiBold);

    double startVis = std::floor(scene_.currentBeat / beatStep) * beatStep;
    double endVis = scene_.currentBeat + visibleBeats + 1.0;
    for (double b = std::max(0.0, startVis); b <= endVis; b += beatStep) {
        float y = static_cast<float>(hitY - (b - scene_.currentBeat) * pxPerBeat);
        if (y < stageTop || y > hitY) continue;
        bool isBar = (std::fmod(b + 1e-4, barBeats) < 0.02);
        p.setPen(QPen(isBar ? barLineCol : beatLineCol, isBar ? 1.1 : 0.7));
        p.drawLine(QPointF(bedLeft, y), QPointF(bedRight, y));
        if (isBar) {
            int barNum = static_cast<int>(std::round(b / barBeats)) + 1;
            p.setFont(barFont);
            p.setPen(pal.textMuted);
            p.drawText(QRectF(bedLeft + 6.0f, y - 16.0f, 70.0f, 15.0f),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       QStringLiteral("第 %1 小节").arg(barNum));
        }
    }

    // 3. Falling Note Bars
    float waitPulse = 0.55f + 0.45f * std::sin(pulsePhase_);
    QFont noteFont("Microsoft YaHei UI", 8, QFont::Bold);
    const bool preferFlats = (song->keyFifths < 0);

    for (int pass = 0; pass < 2; ++pass) {
        bool drawBlackPass = (pass == 1);
        for (size_t i = 0; i < song->notes.size(); ++i) {
            const auto& n = song->notes[i];
            int displayMidi = std::clamp(n.midiNote + scene_.transposeSemitones, 21, 108);
            const auto& c = cols[displayMidi];
            if (c.width <= 0.0f || c.isBlack != drawBlackPass) continue;

            double noteEnd = n.startBeat + n.durationBeat;
            if (noteEnd < scene_.currentBeat - 0.15 || n.startBeat > scene_.currentBeat + visibleBeats + 0.3) continue;

            float yBot = static_cast<float>(hitY - (n.startBeat - scene_.currentBeat) * pxPerBeat);
            float yTop = static_cast<float>(hitY - (noteEnd - scene_.currentBeat) * pxPerBeat);
            float clampedBot = std::min(hitY, yBot);
            float clampedTop = std::max(stageTop, yTop);
            float barH = clampedBot - clampedTop;
            if (barH < 2.0f) continue;

            float padX = c.isBlack ? 0.8f : 1.6f;
            QRectF barRect(c.x + padX, clampedTop, std::max(4.0f, c.width - padX * 2.0f), barH);

            bool isAutoHand = (scene_.handMode == PracticeHandMode::DemoAuto) ||
                              (scene_.handMode == PracticeHandMode::RightOnly && n.hand == 1) ||
                              (scene_.handMode == PracticeHandMode::LeftOnly && n.hand == 0);
            bool isHit = (i < scene_.states.size() && scene_.states[i].hit);
            bool isWaitingNote = scene_.isWaiting && !isAutoHand && !isHit && (n.startBeat <= scene_.currentBeat + 0.08);

            QColor baseCol;
            if (isAutoHand)      baseCol = pal.notePlayback;
            else if (isHit)      baseCol = pal.statusOnline;
            else                 baseCol = (n.hand == 1) ? pal.handLeft : pal.handRight;
            if (c.isBlack) baseCol = baseCol.darker(118);

            QColor topCol = baseCol.lighter(115);
            QColor botCol = baseCol;
            if (isAutoHand) { topCol.setAlphaF(0.68); botCol.setAlphaF(0.58); }

            QLinearGradient grad(barRect.left(), barRect.top(), barRect.right(), barRect.top());
            grad.setColorAt(0.0, topCol);
            grad.setColorAt(1.0, botCol);

            if (isWaitingNote) {
                QColor glow = pal.accentBrass;
                glow.setAlphaF(0.45f + 0.45f * waitPulse);
                p.setPen(QPen(glow, 2.2));
            } else {
                QColor edge = baseCol.darker(135);
                edge.setAlphaF(isAutoHand ? 0.55 : 0.85);
                p.setPen(QPen(edge, 1.0));
            }
            p.setBrush(grad);
            p.drawRoundedRect(barRect, 4.5, 4.5);

            if (showLabels_ && barH >= 15.0f && barRect.width() >= 11.0f) {
                const QString& baseLbl = cachedWaterfallNoteLabel(displayMidi, showSolfege_, preferFlats);
                QString lbl = baseLbl;
                if (n.finger >= 1 && n.finger <= 5 && barH >= 28.0f) {
                    lbl = waterfallFingerCircled(n.finger) + "\n" + baseLbl;
                } else if (n.finger >= 1 && n.finger <= 5 && barRect.width() >= 24.0f) {
                    lbl = baseLbl + waterfallFingerCircled(n.finger);
                }
                p.setFont(noteFont);
                p.setPen(QColor("#11100E"));
                QRectF textRect(barRect.left(), std::max(barRect.top(), barRect.bottom() - 32.0f),
                                barRect.width(), std::min<double>(barH, 30.0));
                p.drawText(textRect, Qt::AlignCenter, lbl);
            }
        }
    }

    // 4. Hit Sparkle Bursts
    for (const auto& b : bursts_) {
        if (b.midi < 21 || b.midi > 108) continue;
        float t = std::clamp(b.age / 0.45f, 0.0f, 1.0f);
        float inv = 1.0f - t;
        QColor bc = b.isLeft ? pal.handLeft : pal.accentBrass;
        bc.setAlphaF(inv * inv * 0.75f);
        p.setPen(QPen(bc, 1.8));
        p.setBrush(Qt::NoBrush);
        float rx = cols[b.midi].width * (0.45f + t * 0.85f);
        p.drawEllipse(QPointF(cols[b.midi].centerX, hitY - 4.0f), rx, 5.0f + t * 10.0f);
    }

    // 5. Hit-Line, Waiting Banner, Timing Pill & Count-in Badge
    QColor hitCol = scene_.isWaiting ? pal.accentBrass : pal.borderHairline;
    p.setPen(QPen(hitCol, scene_.isWaiting ? 2.2 : 1.4));
    p.drawLine(QPointF(bedLeft, hitY), QPointF(bedRight, hitY));

    if (scene_.isWaiting && !scene_.finished) {
        QRectF pill(W * 0.5f - 115.0f, stageTop + 8.0f, 230.0f, 26.0f);
        QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
        p.setPen(QPen(pal.accentBrass, 1.2));
        p.setBrush(bg);
        p.drawRoundedRect(pill, 13.0, 13.0);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.accentBrass);
        p.drawText(pill, Qt::AlignCenter, QStringLiteral("等待按键… 请弹下下方高亮琴键"));
    }

    if (!scene_.timingText.isEmpty()) {
        QRectF pill(W - 156.0f, stageTop + 8.0f, 138.0f, 24.0f);
        QColor tc = (scene_.timingState == 0) ? pal.statusOnline : ((scene_.timingState < 0) ? pal.handLeft : pal.accentBrass);
        QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
        p.setPen(QPen(tc, 1.1));
        p.setBrush(bg);
        p.drawRoundedRect(pill, 12.0, 12.0);
        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(tc);
        p.drawText(pill, Qt::AlignCenter, scene_.timingText);
    }

    if (scene_.countInBeatLeft > 0) {
        QRectF badge(W * 0.5f - 64.0f, H * 0.5f - 44.0f, 128.0f, 88.0f);
        QColor bg = pal.bgElevated; bg.setAlphaF(0.94);
        p.setPen(QPen(pal.accentBrass, 2.0));
        p.setBrush(bg);
        p.drawRoundedRect(badge, 14.0, 14.0);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(badge.left(), badge.top() + 8, badge.width(), 18), Qt::AlignCenter, QStringLiteral("预备拍"));
        p.setFont(QFont("Georgia", 30, QFont::Bold));
        p.setPen(pal.accentBrass);
        p.drawText(QRectF(badge.left(), badge.top() + 24, badge.width(), 54), Qt::AlignCenter, QString::number(scene_.countInBeatLeft));
    }

    // 6. Top Scrubber Bar
    QRectF scrubTrack(bedLeft, 3.0f, bedW, 6.0f);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.bgControl);
    p.drawRoundedRect(scrubTrack, 3.0, 3.0);

    if (song->totalBeats > 0.0) {
        double frac = std::clamp(scene_.currentBeat / song->totalBeats, 0.0, 1.0);
        p.setBrush(pal.accentBrass);
        p.drawRoundedRect(QRectF(scrubTrack.left(), scrubTrack.top(), scrubTrack.width() * frac, scrubTrack.height()), 3.0, 3.0);

        if (scene_.loopA >= 0.0 && scene_.loopB > scene_.loopA) {
            double fa = std::clamp(scene_.loopA / song->totalBeats, 0.0, 1.0);
            double fb = std::clamp(scene_.loopB / song->totalBeats, 0.0, 1.0);
            QColor lc = pal.handLeft; lc.setAlphaF(0.75);
            p.setBrush(lc);
            p.drawRect(QRectF(scrubTrack.left() + scrubTrack.width() * fa, scrubTrack.top(),
                              std::max(3.0, scrubTrack.width() * (fb - fa)), scrubTrack.height()));
        }
    }

    // 7. Completion / Demo Finished Overlay
    if (scene_.finished) {
        const bool isDemo = (scene_.handMode == PracticeHandMode::DemoAuto);
        const bool hasWorst = (!isDemo && scene_.worstMeasureIdx >= 0 && scene_.worstMeasureMistakes > 0);
        float boxH = hasWorst ? 196.0f : 164.0f;
        QRectF box(W * 0.5f - 205.0f, H * 0.5f - boxH * 0.5f, 410.0f, boxH);
        QColor ov = pal.bgElevated; ov.setAlphaF(0.96);
        p.setPen(QPen(pal.accentBrass, 1.6));
        p.setBrush(ov);
        p.drawRoundedRect(box, 14.0, 14.0);

        QString headline, subline, leftBtnText, rightBtnText;
        if (isDemo) {
            headline = QStringLiteral("全曲示范播放完毕");
            subline = QStringLiteral("示范模式仅供试听参考，不计入通关成绩与星级");
            leftBtnText = QStringLiteral("↺ 重听示范");
            rightBtnText = QStringLiteral("开始双手跟弹 →");
        } else if (scene_.starsEarned <= 0) {
            headline = QStringLiteral("本轮未达通关线（需 ≥ 60%）");
            subline = QStringLiteral("本轮准确度 %1% · 建议开启等待模式或放慢倍速再练").arg(scene_.accuracyPct);
            leftBtnText = QStringLiteral("↺ 再练一遍");
            rightBtnText = QStringLiteral("下一课 →");
        } else {
            headline = QStringLiteral("本课练习完成！ ") + waterfallStarsText(scene_.starsEarned);
            subline = QStringLiteral("本轮准确度 %1% · 进度已自动保存").arg(scene_.accuracyPct);
            leftBtnText = QStringLiteral("↺ 再练一遍");
            rightBtnText = QStringLiteral("下一课 →");
        }

        p.setFont(QFont("Microsoft YaHei UI", 13, QFont::Bold));
        p.setPen(isDemo ? pal.notePlayback : (scene_.starsEarned > 0 ? pal.accentBrass : pal.textPrimary));
        p.drawText(QRectF(box.left() + 12, box.top() + 16, box.width() - 24, 28), Qt::AlignCenter, headline);

        p.setFont(QFont("Microsoft YaHei UI", 10));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(box.left() + 16, box.top() + 50, box.width() - 32, 22), Qt::AlignCenter, subline);

        if (hasWorst) {
            worstBtnRect_ = QRectF(box.left() + 48, box.top() + 84, box.width() - 96, 32);
            QColor wb = pal.statusRecord; wb.setAlphaF(0.18);
            p.setPen(QPen(pal.statusRecord, 1.2));
            p.setBrush(wb);
            p.drawRoundedRect(worstBtnRect_, 7.0, 7.0);
            p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
            p.setPen(pal.statusRecord);
            p.drawText(worstBtnRect_, Qt::AlignCenter,
                       QStringLiteral("🎯 死磕难点：第 %1 小节（错 %2 次）→ 一键设 A-B 循环")
                           .arg(scene_.worstMeasureIdx + 1).arg(scene_.worstMeasureMistakes));
        } else {
            worstBtnRect_ = QRectF();
        }

        replayBtnRect_ = QRectF(box.left() + 36, box.bottom() - 50, 152, 34);
        nextBtnRect_   = QRectF(box.right() - 188, box.bottom() - 50, 152, 34);

        p.setPen(QPen(pal.borderHairline, 1.0));
        p.setBrush(pal.bgControl);
        p.drawRoundedRect(replayBtnRect_, 7.0, 7.0);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textPrimary);
        p.drawText(replayBtnRect_, Qt::AlignCenter, leftBtnText);

        p.setPen(Qt::NoPen);
        p.setBrush(pal.accentBrass);
        p.drawRoundedRect(nextBtnRect_, 7.0, 7.0);
        p.setPen(theme_ == UiTheme::ObsidianDark ? QColor("#11100E") : QColor("#FFFDFA"));
        p.drawText(nextBtnRect_, Qt::AlignCenter, rightBtnText);
    }
}

} // namespace piano::qtui
