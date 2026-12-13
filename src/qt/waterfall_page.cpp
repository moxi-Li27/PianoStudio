#include "waterfall_page.h"
#include "music_theory.h"
#include "piano_keyboard_widget.h"
#include "score_import_dialog.h"

#include "ElaToggleSwitch.h"

#include <QDesktopServices>
#include <QDialog>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {

QString fingerCircled(int f) {
    static const QString kF[6] = { "", QStringLiteral("①"), QStringLiteral("②"),
                                   QStringLiteral("③"), QStringLiteral("④"), QStringLiteral("⑤") };
    return (f >= 1 && f <= 5) ? kF[f] : QString();
}

QString starsText(int stars) {
    QString s;
    for (int i = 0; i < 3; ++i) s += (i < stars) ? QStringLiteral("★") : QStringLiteral("☆");
    return s;
}

} // namespace

// ============================================================================
// Pixel-Exact 88-Key Aligned Falling-Notes Waterfall Canvas
// ============================================================================
class WaterfallCanvasWidget : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallCanvasWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(180);
        setMouseTracking(true);
    }

    void setTheme(UiTheme t) { theme_ = t; update(); }
    void setShowLabels(bool show) { showLabels_ = show; update(); }
    void setShowSolfege(bool solfege) { showSolfege_ = solfege; update(); }
    void setAnimationsEnabled(bool on) { animationsEnabled_ = on; update(); }

    void setSceneData(const SongData* song,
                      const std::vector<RuntimeNoteState>& states,
                      double currentBeat,
                      PracticeHandMode handMode,
                      double loopA,
                      double loopB,
                      bool isWaiting,
                      int countInBeatLeft,
                      const QString& timingText,
                      int timingState,
                      bool finished,
                      int accuracyPct,
                      int starsEarned,
                      int worstMeasureIdx,
                      int worstMeasureMistakes) {
        song_ = song;
        states_ = states;
        currentBeat_ = currentBeat;
        handMode_ = handMode;
        loopA_ = loopA;
        loopB_ = loopB;
        isWaiting_ = isWaiting;
        countInBeatLeft_ = countInBeatLeft;
        timingText_ = timingText;
        timingState_ = timingState;
        finished_ = finished;
        accuracyPct_ = accuracyPct;
        starsEarned_ = starsEarned;
        worstMeasureIdx_ = worstMeasureIdx;
        worstMeasureMistakes_ = worstMeasureMistakes;
        update();
    }

    void addHitBurst(int midiNote, bool isLeft) {
        if (!animationsEnabled_) return;
        bursts_.push_back({ midiNote, isLeft, 0.0f });
    }

    void tickAnimations(float dt) {
        pulsePhase_ += dt * 5.0f;
        if (pulsePhase_ > 6.283185f) pulsePhase_ -= 6.283185f;
        for (auto& b : bursts_) b.age += dt;
        bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(),
                                     [](const HitBurst& b) { return b.age >= 0.45f; }),
                      bursts_.end());
    }

signals:
    void seekRequested(double beat);
    void replayRequested();
    void nextLessonRequested();
    void loopWorstMeasureRequested(int measureIdx);

protected:
    void wheelEvent(QWheelEvent* event) override {
        if (!song_) return;
        double delta = (event->angleDelta().y() > 0) ? -1.0 : 1.0;
        double target = std::clamp(currentBeat_ + delta, -1.5, std::max(0.0, song_->totalBeats));
        emit seekRequested(target);
        event->accept();
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || !song_) return;
        if (finished_) {
            if (replayBtnRect_.contains(event->position())) {
                emit replayRequested();
                return;
            }
            if (nextBtnRect_.contains(event->position())) {
                emit nextLessonRequested();
                return;
            }
            if (worstMeasureIdx_ >= 0 && worstBtnRect_.contains(event->position())) {
                emit loopWorstMeasureRequested(worstMeasureIdx_);
                return;
            }
        }
        if (event->position().y() <= 18.0 && song_->totalBeats > 0.0) {
            scrubbing_ = true;
            scrubAtX(event->position().x());
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (scrubbing_ && song_ && song_->totalBeats > 0.0) {
            scrubAtX(event->position().x());
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override { scrubbing_ = false; }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const auto pal = getPalette(theme_);
        const float W = static_cast<float>(width());
        const float H = static_cast<float>(height());

        p.fillRect(rect(), pal.bgCanvas);

        std::array<PianoKeyboardWidget::KeyColumn, 128> cols{};
        PianoKeyboardWidget::computeKeyColumns(W, cols);
        const float bedLeft  = cols[21].x;
        const float bedRight = cols[108].x + cols[108].width;
        const float bedW     = std::max(100.0f, bedRight - bedLeft);

        const float scrubH = 12.0f;
        const float stageTop = scrubH + 2.0f;
        const float hitY = H - 3.0f;
        const float stageH = std::max(60.0f, hitY - stageTop);
        const double visibleBeats = 6.2;
        const double pxPerBeat = stageH / visibleBeats;

        // Waterfall lane stage framed cleanly over the exact 88-key bed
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

        for (int m = 21; m <= 108; ++m) {
            const auto& c = cols[m];
            if (c.isBlack) {
                p.fillRect(QRectF(c.x, stageTop, c.width, stageH), blackLaneCol);
            } else if ((m % 12) == 0) {
                p.setPen(QPen(m == 60 ? midCCol : octaveLineCol, m == 60 ? 1.4 : 0.9));
                p.drawLine(QPointF(c.x, stageTop), QPointF(c.x, hitY));
            }
        }

        if (!song_) return;

        // 2. Measure & Beat Gridlines + A-B Loop Band
        double barBeats = static_cast<double>(song_->beatsPerBar) * (4.0 / std::max(1, song_->beatUnit));
        if (barBeats <= 0.0) barBeats = 4.0;
        double beatStep = 4.0 / std::max(1, song_->beatUnit);

        if (loopA_ >= 0.0 && loopB_ > loopA_) {
            float yTop = static_cast<float>(hitY - (loopB_ - currentBeat_) * pxPerBeat);
            float yBot = static_cast<float>(hitY - (loopA_ - currentBeat_) * pxPerBeat);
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

        double startVis = std::floor(currentBeat_ / beatStep) * beatStep;
        double endVis = currentBeat_ + visibleBeats + 1.0;
        for (double b = std::max(0.0, startVis); b <= endVis; b += beatStep) {
            float y = static_cast<float>(hitY - (b - currentBeat_) * pxPerBeat);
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

        for (int pass = 0; pass < 2; ++pass) {
            bool drawBlackPass = (pass == 1);
            for (size_t i = 0; i < song_->notes.size(); ++i) {
                const auto& n = song_->notes[i];
                if (n.midiNote < 21 || n.midiNote > 108) continue;
                const auto& c = cols[n.midiNote];
                if (c.isBlack != drawBlackPass) continue;

                double noteEnd = n.startBeat + n.durationBeat;
                if (noteEnd < currentBeat_ - 0.15 || n.startBeat > currentBeat_ + visibleBeats + 0.3) continue;

                float yBot = static_cast<float>(hitY - (n.startBeat - currentBeat_) * pxPerBeat);
                float yTop = static_cast<float>(hitY - (noteEnd - currentBeat_) * pxPerBeat);
                float clampedBot = std::min(hitY, yBot);
                float clampedTop = std::max(stageTop, yTop);
                float barH = clampedBot - clampedTop;
                if (barH < 2.0f) continue;

                float padX = c.isBlack ? 0.8f : 1.6f;
                QRectF barRect(c.x + padX, clampedTop, std::max(4.0f, c.width - padX * 2.0f), barH);

                bool isAutoHand = (handMode_ == PracticeHandMode::DemoAuto) ||
                                  (handMode_ == PracticeHandMode::RightOnly && n.hand == 1) ||
                                  (handMode_ == PracticeHandMode::LeftOnly && n.hand == 0);
                bool isHit = (i < states_.size() && states_[i].hit);
                bool isWaitingNote = isWaiting_ && !isAutoHand && !isHit && (n.startBeat <= currentBeat_ + 0.08);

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
                    NoteInfo ni = MusicTheory::getNoteInfo(n.midiNote, song_->keyFifths < 0);
                    QString lbl = showSolfege_
                        ? QString::fromStdWString(ni.solfege)
                        : QString::fromStdWString(song_->keyFifths < 0 ? ni.nameFlat : ni.nameSharp);
                    if (n.finger >= 1 && n.finger <= 5 && barH >= 28.0f) {
                        lbl = fingerCircled(n.finger) + "\n" + lbl;
                    } else if (n.finger >= 1 && n.finger <= 5 && barRect.width() >= 24.0f) {
                        lbl += fingerCircled(n.finger);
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
        QColor hitCol = isWaiting_ ? pal.accentBrass : pal.borderHairline;
        p.setPen(QPen(hitCol, isWaiting_ ? 2.2 : 1.4));
        p.drawLine(QPointF(bedLeft, hitY), QPointF(bedRight, hitY));

        if (isWaiting_ && !finished_) {
            QRectF pill(W * 0.5f - 115.0f, stageTop + 8.0f, 230.0f, 26.0f);
            QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
            p.setPen(QPen(pal.accentBrass, 1.2));
            p.setBrush(bg);
            p.drawRoundedRect(pill, 13.0, 13.0);
            p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
            p.setPen(pal.accentBrass);
            p.drawText(pill, Qt::AlignCenter, QStringLiteral("等待按键… 请弹下下方高亮琴键"));
        }

        if (!timingText_.isEmpty()) {
            QRectF pill(W - 156.0f, stageTop + 8.0f, 138.0f, 24.0f);
            QColor tc = (timingState_ == 0) ? pal.statusOnline : ((timingState_ < 0) ? pal.handLeft : pal.accentBrass);
            QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
            p.setPen(QPen(tc, 1.1));
            p.setBrush(bg);
            p.drawRoundedRect(pill, 12.0, 12.0);
            p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
            p.setPen(tc);
            p.drawText(pill, Qt::AlignCenter, timingText_);
        }

        if (countInBeatLeft_ > 0) {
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
            p.drawText(QRectF(badge.left(), badge.top() + 24, badge.width(), 54), Qt::AlignCenter, QString::number(countInBeatLeft_));
        }

        // 6. Top Scrubber Bar
        QRectF scrubTrack(bedLeft, 3.0f, bedW, 6.0f);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.bgControl);
        p.drawRoundedRect(scrubTrack, 3.0, 3.0);

        if (song_->totalBeats > 0.0) {
            double frac = std::clamp(currentBeat_ / song_->totalBeats, 0.0, 1.0);
            p.setBrush(pal.accentBrass);
            p.drawRoundedRect(QRectF(scrubTrack.left(), scrubTrack.top(), scrubTrack.width() * frac, scrubTrack.height()), 3.0, 3.0);

            if (loopA_ >= 0.0 && loopB_ > loopA_) {
                double fa = std::clamp(loopA_ / song_->totalBeats, 0.0, 1.0);
                double fb = std::clamp(loopB_ / song_->totalBeats, 0.0, 1.0);
                QColor lc = pal.handLeft; lc.setAlphaF(0.75);
                p.setBrush(lc);
                p.drawRect(QRectF(scrubTrack.left() + scrubTrack.width() * fa, scrubTrack.top(),
                                  std::max(3.0, scrubTrack.width() * (fb - fa)), scrubTrack.height()));
            }
        }

        // 7. Completion / Demo Finished Overlay
        if (finished_) {
            const bool isDemo = (handMode_ == PracticeHandMode::DemoAuto);
            const bool hasWorst = (!isDemo && worstMeasureIdx_ >= 0 && worstMeasureMistakes_ > 0);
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
            } else if (starsEarned_ <= 0) {
                headline = QStringLiteral("本轮未达通关线（需 ≥ 60%）");
                subline = QStringLiteral("本轮准确度 %1% · 建议开启等待模式或放慢倍速再练").arg(accuracyPct_);
                leftBtnText = QStringLiteral("↺ 再练一遍");
                rightBtnText = QStringLiteral("下一课 →");
            } else {
                headline = QStringLiteral("本课练习完成！ ") + starsText(starsEarned_);
                subline = QStringLiteral("本轮准确度 %1% · 进度已自动保存").arg(accuracyPct_);
                leftBtnText = QStringLiteral("↺ 再练一遍");
                rightBtnText = QStringLiteral("下一课 →");
            }

            p.setFont(QFont("Microsoft YaHei UI", 13, QFont::Bold));
            p.setPen(isDemo ? pal.notePlayback : (starsEarned_ > 0 ? pal.accentBrass : pal.textPrimary));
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
                               .arg(worstMeasureIdx_ + 1).arg(worstMeasureMistakes_));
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

private:
    struct HitBurst { int midi; bool isLeft; float age; };

    void scrubAtX(double x) {
        std::array<PianoKeyboardWidget::KeyColumn, 128> cols{};
        PianoKeyboardWidget::computeKeyColumns(static_cast<float>(width()), cols);
        double left = cols[21].x;
        double span = std::max(10.0, static_cast<double>(cols[108].x + cols[108].width - cols[21].x));
        double frac = std::clamp((x - left) / span, 0.0, 1.0);
        emit seekRequested(frac * song_->totalBeats);
    }

    UiTheme theme_ = UiTheme::ObsidianDark;
    const SongData* song_ = nullptr;
    std::vector<RuntimeNoteState> states_;
    double currentBeat_ = -1.5;
    PracticeHandMode handMode_ = PracticeHandMode::BothHands;
    double loopA_ = -1.0;
    double loopB_ = -1.0;
    bool isWaiting_ = false;
    int countInBeatLeft_ = 0;
    QString timingText_;
    int timingState_ = 0;
    bool finished_ = false;
    bool showLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    bool scrubbing_ = false;
    int accuracyPct_ = 0;
    int starsEarned_ = 0;
    int worstMeasureIdx_ = -1;
    int worstMeasureMistakes_ = 0;
    float pulsePhase_ = 0.0f;
    std::vector<HitBurst> bursts_;
    QRectF replayBtnRect_;
    QRectF nextBtnRect_;
    QRectF worstBtnRect_;
};

// ============================================================================
// Structured 3-Book + Custom Textbook Browser Dialog
// ============================================================================
class CourseDrawerDialog : public QDialog {
public:
    CourseDrawerDialog(SongLibrary& lib, int currentIndex, const QString& practiceSummary,
                       UiTheme theme, QWidget* parent = nullptr)
        : QDialog(parent), lib_(lib), chosenIndex_(currentIndex) {
        setWindowTitle(QStringLiteral("系统钢琴课程与教材书架"));
        resize(780, 560);
        setStyleSheet(buildGlobalStyleSheet(theme));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(16, 14, 16, 14);
        root->setSpacing(10);

        auto* topRow = new QHBoxLayout();
        auto* title = new QLabel(QStringLiteral("选择课程（支持 MIDI 与 MusicXML 整曲五线谱 / 瀑布流）"), this);
        title->setStyleSheet("font-size: 15px; font-weight: 700;");
        topRow->addWidget(title);
        topRow->addStretch();

        auto* statsBtn = new QPushButton(QStringLiteral("📊 练琴报告"), this);
        statsBtn->setProperty("accent", true);
        statsBtn->setCursor(Qt::PointingHandCursor);
        connect(statsBtn, &QPushButton::clicked, this, [this]() {
            statsRequested_ = true;
            reject();
        });
        topRow->addWidget(statsBtn);

        auto* openDirBtn = new QPushButton(QStringLiteral("打开 songs 教材文件夹"), this);
        openDirBtn->setCursor(Qt::PointingHandCursor);
        connect(openDirBtn, &QPushButton::clicked, this, [this]() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(lib_.songsDirectory())));
        });
        topRow->addWidget(openDirBtn);
        root->addLayout(topRow);

        if (!practiceSummary.isEmpty()) {
            auto* sumLbl = new QLabel(practiceSummary, this);
            sumLbl->setProperty("sectionTitle", true);
            root->addWidget(sumLbl);
        }

        auto* tabRow = new QHBoxLayout();
        tabRow->setSpacing(6);
        static const QString kTabs[4] = {
            QStringLiteral("第一册 · 零基础入门"),
            QStringLiteral("第二册 · 双手协调"),
            QStringLiteral("第三册 · 流畅名曲"),
            QStringLiteral("我的教材 (songs/)")
        };

        auto* stack = new QStackedWidget(this);
        std::array<QPushButton*, 4> tabs{};
        for (int b = 0; b < 4; ++b) {
            auto* tb = new QPushButton(kTabs[b], this);
            tb->setProperty("chip", true);
            tb->setProperty("active", b == 0);
            tb->setCursor(Qt::PointingHandCursor);
            tabs[b] = tb;
            tabRow->addWidget(tb);

            auto* scroll = new QScrollArea(this);
            scroll->setWidgetResizable(true);
            auto* cont = new QWidget(scroll);
            auto* vlay = new QVBoxLayout(cont);
            vlay->setContentsMargins(2, 4, 6, 4);
            vlay->setSpacing(8);

            int count = 0;
            const auto& songs = lib_.songs();
            for (size_t i = 0; i < songs.size(); ++i) {
                if (songs[i].bookIndex != b) continue;
                count++;
                const auto& s = songs[i];
                auto prog = lib_.getProgress(s.id);

                auto* card = new QFrame(cont);
                card->setProperty("card", true);
                auto* cl = new QHBoxLayout(card);
                cl->setContentsMargins(14, 10, 14, 10);
                cl->setSpacing(12);

                auto* info = new QVBoxLayout();
                info->setSpacing(3);
                auto* nameLbl = new QLabel(QString::fromStdWString(s.title), card);
                nameLbl->setStyleSheet("font-size: 13px; font-weight: 700;");
                auto* metaLbl = new QLabel(
                    QStringLiteral("%1 · %2/%3 拍 · 推荐 %4 BPM · %5 个音符%6")
                        .arg(QString::fromStdWString(s.bookTitle))
                        .arg(s.beatsPerBar).arg(s.beatUnit).arg(s.defaultBpm)
                        .arg(s.notes.size())
                        .arg(prog.completions > 0
                                 ? QStringLiteral(" · 最佳 %1%").arg(prog.bestAccuracy)
                                 : QString()),
                    card);
                metaLbl->setProperty("sectionTitle", true);
                auto* tipLbl = new QLabel(QString::fromStdWString(s.lessonTip), card);
                tipLbl->setProperty("muted", true);
                tipLbl->setWordWrap(true);
                info->addWidget(nameLbl);
                info->addWidget(metaLbl);
                info->addWidget(tipLbl);
                cl->addLayout(info, 1);

                auto* rightCol = new QVBoxLayout();
                rightCol->setAlignment(Qt::AlignCenter);
                auto* starLbl = new QLabel(starsText(prog.stars), card);
                starLbl->setStyleSheet("font-size: 15px; color: #C9A45C;");
                starLbl->setAlignment(Qt::AlignCenter);
                auto* pickBtn = new QPushButton(static_cast<int>(i) == currentIndex
                                                    ? QStringLiteral("正在练习")
                                                    : QStringLiteral("开始本课"),
                                                card);
                pickBtn->setProperty("accent", static_cast<int>(i) == currentIndex);
                pickBtn->setCursor(Qt::PointingHandCursor);
                connect(pickBtn, &QPushButton::clicked, this, [this, idx = static_cast<int>(i)]() {
                    chosenIndex_ = idx;
                    accept();
                });
                rightCol->addWidget(starLbl);
                rightCol->addWidget(pickBtn);
                cl->addLayout(rightCol);
                vlay->addWidget(card);
            }

            if (count == 0) {
                auto* emptyLbl = new QLabel(
                    QStringLiteral("还没有放入外部教材文件。\n\n支持 .mid / .musicxml / .xml / .mxl（MuseScore 导出真乐谱！）\n把你的小汤 1/2/3 或任意曲谱放入：\n%1\n或直接拖进 PianoStudio 窗口即可立即跟弹与看整曲五线谱！")
                        .arg(QString::fromStdWString(lib_.songsDirectory())),
                    cont);
                emptyLbl->setProperty("muted", true);
                emptyLbl->setWordWrap(true);
                emptyLbl->setAlignment(Qt::AlignCenter);
                emptyLbl->setContentsMargins(20, 40, 20, 40);
                vlay->addWidget(emptyLbl);
            }
            vlay->addStretch();
            scroll->setWidget(cont);
            stack->addWidget(scroll);
        }

        for (int b = 0; b < 4; ++b) {
            connect(tabs[b], &QPushButton::clicked, this, [stack, tabs, b]() {
                stack->setCurrentIndex(b);
                for (int k = 0; k < 4; ++k) {
                    tabs[k]->setProperty("active", k == b);
                    tabs[k]->style()->unpolish(tabs[k]);
                    tabs[k]->style()->polish(tabs[k]);
                }
            });
        }
        tabRow->addStretch();

        if (currentIndex >= 0 && currentIndex < static_cast<int>(lib_.songs().size())) {
            int initBook = std::clamp(lib_.songs()[currentIndex].bookIndex, 0, 3);
            tabs[initBook]->click();
        }

        root->addLayout(tabRow);
        root->addWidget(stack, 1);
    }

    int chosenIndex() const { return chosenIndex_; }
    bool statsRequested() const { return statsRequested_; }

private:
    SongLibrary& lib_;
    int chosenIndex_ = 0;
    bool statsRequested_ = false;
};

// ============================================================================
// WaterfallPage (Unified 3-View Course + Sheet Music + Waterfall Trainer)
// ============================================================================
WaterfallPage::WaterfallPage(SongLibrary& library, QWidget* parent)
    : QWidget(parent), library_(library) {
    buildUi();
    setViewMode(PracticeViewMode::WaterfallOnly);
    if (!library_.songs().empty()) {
        loadSongByIndex(0);
    }
}

void WaterfallPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 6, 0, 0);
    root->setSpacing(4);

    // Top compact controls strip
    auto* ctrlWrap = new QWidget(this);
    auto* ctrlWrapLay = new QVBoxLayout(ctrlWrap);
    ctrlWrapLay->setContentsMargins(14, 0, 14, 0);
    ctrlWrapLay->setSpacing(0);

    auto* barCard = new QFrame(ctrlWrap);
    barCard->setProperty("card", true);
    auto* cardLay = new QVBoxLayout(barCard);
    cardLay->setContentsMargins(12, 7, 12, 7);
    cardLay->setSpacing(5);

    // Row 1: Course Drawer | Song Title | 3-View Switcher | Progress | Import Score
    auto* row1 = new QHBoxLayout();
    row1->setSpacing(8);

    bookDrawerBtn_ = new QPushButton(QStringLiteral("📚 课程书架 ▾"), barCard);
    bookDrawerBtn_->setProperty("accent", true);
    bookDrawerBtn_->setCursor(Qt::PointingHandCursor);
    connect(bookDrawerBtn_, &QPushButton::clicked, this, &WaterfallPage::openCourseDrawer);
    row1->addWidget(bookDrawerBtn_);

    songTitleLbl_ = new QLabel(QStringLiteral("未选择课程"), barCard);
    songTitleLbl_->setStyleSheet("font-size: 13px; font-weight: 700;");
    songTitleLbl_->setMaximumWidth(280);
    row1->addWidget(songTitleLbl_);

    songMetaLbl_ = new QLabel(barCard);
    songMetaLbl_->setProperty("sectionTitle", true);
    row1->addWidget(songMetaLbl_);

    row1->addSpacing(8);

    // 2-View Mode Switcher: Waterfall | Full Sheet Score
    static const QString kViewLabels[2] = {
        QStringLiteral("瀑布流"),
        QStringLiteral("整曲五线谱")
    };
    for (int i = 0; i < 2; ++i) {
        auto* vb = new QPushButton(kViewLabels[i], barCard);
        vb->setProperty("chip", true);
        vb->setProperty("active", i == static_cast<int>(viewMode_));
        vb->setCursor(Qt::PointingHandCursor);
        connect(vb, &QPushButton::clicked, this, [this, i]() {
            setViewMode(static_cast<PracticeViewMode>(i));
        });
        viewBtns_[i] = vb;
        row1->addWidget(vb);
    }

    // Quick Sheet Zoom Buttons (shown when viewing Full Sheet Score)
    zoomOutBtn_ = new QPushButton(QStringLiteral("字−"), barCard);
    zoomOutBtn_->setProperty("chip", true);
    zoomOutBtn_->setToolTip(QStringLiteral("缩小五线谱（也可按住 Ctrl + 滚轮）"));
    zoomOutBtn_->setCursor(Qt::PointingHandCursor);
    connect(zoomOutBtn_, &QPushButton::clicked, this, [this]() {
        if (sheetWidget_) sheetWidget_->setZoomScale(sheetWidget_->zoomScale() - 0.10f);
    });
    zoomInBtn_ = new QPushButton(QStringLiteral("字+"), barCard);
    zoomInBtn_->setProperty("chip", true);
    zoomInBtn_->setToolTip(QStringLiteral("放大五线谱（也可按住 Ctrl + 滚轮）"));
    zoomInBtn_->setCursor(Qt::PointingHandCursor);
    connect(zoomInBtn_, &QPushButton::clicked, this, [this]() {
        if (sheetWidget_) sheetWidget_->setZoomScale(sheetWidget_->zoomScale() + 0.10f);
    });
    row1->addWidget(zoomOutBtn_);
    row1->addWidget(zoomInBtn_);

    twoPageBtn_ = new QPushButton(QStringLiteral("双页"), barCard);
    twoPageBtn_->setProperty("chip", true);
    twoPageBtn_->setProperty("active", true);
    twoPageBtn_->setToolTip(QStringLiteral("大于 1 页时自动左右双页展开（再点切换为单页居中）"));
    twoPageBtn_->setCursor(Qt::PointingHandCursor);
    connect(twoPageBtn_, &QPushButton::clicked, this, [this]() {
        if (!sheetWidget_) return;
        bool next = !sheetWidget_->twoPageSpread();
        sheetWidget_->setTwoPageSpread(next);
        twoPageBtn_->setProperty("active", next);
        twoPageBtn_->style()->unpolish(twoPageBtn_);
        twoPageBtn_->style()->polish(twoPageBtn_);
    });
    row1->addWidget(twoPageBtn_);

    pedalTurnBtn_ = new QPushButton(QStringLiteral("踏板翻页"), barCard);
    pedalTurnBtn_->setProperty("chip", true);
    pedalTurnBtn_->setProperty("active", false);
    pedalTurnBtn_->setToolTip(QStringLiteral("开启后，在整曲五线谱自由看谱时轻踩踏板即可免手翻页"));
    pedalTurnBtn_->setCursor(Qt::PointingHandCursor);
    connect(pedalTurnBtn_, &QPushButton::clicked, this, [this]() {
        pedalPageTurn_ = !pedalPageTurn_;
        pedalTurnBtn_->setProperty("active", pedalPageTurn_);
        pedalTurnBtn_->style()->unpolish(pedalTurnBtn_);
        pedalTurnBtn_->style()->polish(pedalTurnBtn_);
        emit statusNotice(pedalPageTurn_
            ? QStringLiteral("踏板免手翻页已开启：自由看谱时轻踩一下踏板即可翻到下一页")
            : QStringLiteral("踏板免手翻页已关闭"));
    });
    row1->addWidget(pedalTurnBtn_);

    row1->addStretch(1);

    progressLbl_ = new QLabel(barCard);
    progressLbl_->setProperty("muted", true);
    row1->addWidget(progressLbl_);
    cardLay->addLayout(row1);

    // Lesson Tip line (wraps cleanly so it never stretches the window!)
    lessonTipLbl_ = new QLabel(barCard);
    lessonTipLbl_->setProperty("muted", true);
    lessonTipLbl_->setWordWrap(true);
    cardLay->addWidget(lessonTipLbl_);

    // Row 2: Transport | Hand Split | Compact Toggle Chips | Tempo | A-B Loop
    auto* row2 = new QHBoxLayout();
    row2->setSpacing(5);

    playBtn_ = new QPushButton(QStringLiteral("▶ 开始跟弹"), barCard);
    playBtn_->setProperty("accent", true);
    playBtn_->setCursor(Qt::PointingHandCursor);
    connect(playBtn_, &QPushButton::clicked, this, &WaterfallPage::togglePlayPause);
    row2->addWidget(playBtn_);

    auto* restartBtn = new QPushButton(QStringLiteral("↺ 重来"), barCard);
    restartBtn->setCursor(Qt::PointingHandCursor);
    connect(restartBtn, &QPushButton::clicked, this, &WaterfallPage::restartSong);
    row2->addWidget(restartBtn);
    row2->addSpacing(3);

    static const QString kHandLabels[4] = {
        QStringLiteral("双手"), QStringLiteral("只练右手"),
        QStringLiteral("只练左手"), QStringLiteral("全曲示范")
    };
    for (int i = 0; i < 4; ++i) {
        auto* hb = new QPushButton(kHandLabels[i], barCard);
        hb->setProperty("chip", true);
        hb->setProperty("active", i == 0);
        hb->setCursor(Qt::PointingHandCursor);
        connect(hb, &QPushButton::clicked, this, [this, i]() {
            setHandMode(static_cast<PracticeHandMode>(i));
        });
        handBtns_[i] = hb;
        row2->addWidget(hb);
    }
    row2->addSpacing(4);

    auto makeChipToggle = [&](const QString& text, const QString& tip, bool initVal, QPushButton*& outBtn) {
        outBtn = new QPushButton(text, barCard);
        outBtn->setProperty("chip", true);
        outBtn->setProperty("active", initVal);
        outBtn->setToolTip(tip);
        outBtn->setCursor(Qt::PointingHandCursor);
        row2->addWidget(outBtn);
    };
    auto setChipActive = [](QPushButton* b, bool on) {
        if (!b) return;
        b->setProperty("active", on);
        b->style()->unpolish(b);
        b->style()->polish(b);
    };

    makeChipToggle(QStringLiteral("等待"), QStringLiteral("等待模式：按对目标音符才继续前进"), waitMode_, waitBtn_);
    makeChipToggle(QStringLiteral("预备拍"), QStringLiteral("开始前先打 1 小节预备拍倒计时"), countInEnabled_, countInBtn_);
    makeChipToggle(QStringLiteral("渐进"), QStringLiteral("A–B 循环达标 (≥90%) 自动提速 +5%"), autoSpeedTrain_, speedTrainBtn_);
    makeChipToggle(QStringLiteral("跟速"), QStringLiteral("智能跟速伴奏：伴奏平滑跟随你实际弹奏的速度"), adaptiveTempoEnabled_, adaptiveBtn_);
    makeChipToggle(QStringLiteral("指法"), QStringLiteral("在瀑布流音条与五线谱上显示音名和指法"), showBarLabels_, labelBtn_);

    connect(waitBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        waitMode_ = !waitMode_;
        setChipActive(waitBtn_, waitMode_);
        if (!waitMode_ && !lastWaitingHints_.empty()) {
            lastWaitingHints_.clear();
            emit hintNotesChanged({});
        }
    });
    connect(countInBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        countInEnabled_ = !countInEnabled_;
        setChipActive(countInBtn_, countInEnabled_);
    });
    connect(speedTrainBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        autoSpeedTrain_ = !autoSpeedTrain_;
        setChipActive(speedTrainBtn_, autoSpeedTrain_);
        if (autoSpeedTrain_ && (loopA_ < 0.0 || loopB_ <= loopA_)) {
            emit statusNotice(QStringLiteral("渐进提速已开启：请先用右侧「设A / 设B」划定要死磕的小节区间"));
        }
    });
    connect(adaptiveBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        adaptiveTempoEnabled_ = !adaptiveTempoEnabled_;
        setChipActive(adaptiveBtn_, adaptiveTempoEnabled_);
        adaptiveFactor_ = 1.0;
        lastAdaptiveHitBeat_ = -1.0;
        if (adaptiveTempoEnabled_) {
            if (waitMode_) {
                waitMode_ = false;
                setChipActive(waitBtn_, false);
            }
            emit statusNotice(QStringLiteral("智能跟速伴奏已开启（自动切流畅模式）：伴奏将实时跟随你的实际弹奏速度呼吸！"));
        }
        updateControlLabels();
    });
    connect(labelBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        showBarLabels_ = !showBarLabels_;
        setChipActive(labelBtn_, showBarLabels_);
        if (canvas_) canvas_->setShowLabels(showBarLabels_);
        if (sheetWidget_) sheetWidget_->setShowLabels(showBarLabels_);
    });

    row2->addSpacing(4);
    speedSlider_ = new QSlider(Qt::Horizontal, barCard);
    speedSlider_->setRange(25, 125);
    speedSlider_->setSingleStep(5);
    speedSlider_->setValue(100);
    speedSlider_->setFixedWidth(82);
    speedValLbl_ = new QLabel(QStringLiteral("100%"), barCard);
    speedValLbl_->setFixedWidth(68);
    connect(speedSlider_, &QSlider::valueChanged, this, [this](int val) {
        speedPercent_ = val;
        updateControlLabels();
    });
    row2->addWidget(speedSlider_);
    row2->addWidget(speedValLbl_);

    row2->addStretch(1);

    loopABtn_ = new QPushButton(QStringLiteral("设A"), barCard);
    loopABtn_->setProperty("chip", true);
    loopABtn_->setCursor(Qt::PointingHandCursor);
    connect(loopABtn_, &QPushButton::clicked, this, &WaterfallPage::setLoopPointA);

    loopBBtn_ = new QPushButton(QStringLiteral("设B"), barCard);
    loopBBtn_->setProperty("chip", true);
    loopBBtn_->setCursor(Qt::PointingHandCursor);
    connect(loopBBtn_, &QPushButton::clicked, this, &WaterfallPage::setLoopPointB);

    loopClearBtn_ = new QPushButton(QStringLiteral("清循环"), barCard);
    loopClearBtn_->setProperty("chip", true);
    loopClearBtn_->setCursor(Qt::PointingHandCursor);
    connect(loopClearBtn_, &QPushButton::clicked, this, &WaterfallPage::clearLoop);

    row2->addWidget(loopABtn_);
    row2->addWidget(loopBBtn_);
    row2->addWidget(loopClearBtn_);
    cardLay->addLayout(row2);

    ctrlWrapLay->addWidget(barCard);
    root->addWidget(ctrlWrap);

    // Sheet Music Stage (used in both DualCombined scrolling strip & FullSheetScore!)
    sheetWidget_ = new SheetMusicWidget(this);
    connect(sheetWidget_, &SheetMusicWidget::seekRequested, this, &WaterfallPage::seekToBeat);
    connect(sheetWidget_, &SheetMusicWidget::replayRequested, this, [this]() {
        restartSong();
        startCountInIfEnabled();
        playing_ = true;
        updateControlLabels();
    });
    connect(sheetWidget_, &SheetMusicWidget::nextOrPracticeRequested, this, [this]() {
        if (handMode_ == PracticeHandMode::DemoAuto) {
            setHandMode(PracticeHandMode::BothHands);
            restartSong();
            startCountInIfEnabled();
            playing_ = true;
            updateControlLabels();
            return;
        }
        if (currentSongIndex_ + 1 < static_cast<int>(library_.songs().size())) {
            loadSongByIndex(currentSongIndex_ + 1);
            startCountInIfEnabled();
            playing_ = true;
            updateControlLabels();
        }
    });
    connect(sheetWidget_, &SheetMusicWidget::loopWorstMeasureRequested, this, &WaterfallPage::loopSingleMeasure);
    root->addWidget(sheetWidget_, 1);

    // Waterfall Stage (pixel-aligned to bottom 88 keys)
    canvas_ = new WaterfallCanvasWidget(this);
    connect(canvas_, &WaterfallCanvasWidget::seekRequested, this, &WaterfallPage::seekToBeat);
    connect(canvas_, &WaterfallCanvasWidget::replayRequested, this, [this]() {
        restartSong();
        startCountInIfEnabled();
        playing_ = true;
        updateControlLabels();
    });
    connect(canvas_, &WaterfallCanvasWidget::nextLessonRequested, this, [this]() {
        if (handMode_ == PracticeHandMode::DemoAuto) {
            setHandMode(PracticeHandMode::BothHands);
            restartSong();
            startCountInIfEnabled();
            playing_ = true;
            updateControlLabels();
            return;
        }
        if (currentSongIndex_ + 1 < static_cast<int>(library_.songs().size())) {
            loadSongByIndex(currentSongIndex_ + 1);
            startCountInIfEnabled();
            playing_ = true;
            updateControlLabels();
        }
    });
    connect(canvas_, &WaterfallCanvasWidget::loopWorstMeasureRequested, this, &WaterfallPage::loopSingleMeasure);
    root->addWidget(canvas_, 1);
}

void WaterfallPage::setViewMode(PracticeViewMode mode) {
    viewMode_ = mode;
    for (int i = 0; i < 2; ++i) {
        viewBtns_[i]->setProperty("active", i == static_cast<int>(mode));
        viewBtns_[i]->style()->unpolish(viewBtns_[i]);
        viewBtns_[i]->style()->polish(viewBtns_[i]);
    }
    if (mode == PracticeViewMode::WaterfallOnly) {
        sheetWidget_->hide();
        canvas_->show();
        if (zoomOutBtn_) zoomOutBtn_->hide();
        if (zoomInBtn_) zoomInBtn_->hide();
        if (twoPageBtn_) twoPageBtn_->hide();
        if (pedalTurnBtn_) pedalTurnBtn_->hide();
    } else {
        sheetWidget_->setDisplayMode(SheetDisplayMode::FullScore);
        sheetWidget_->show();
        canvas_->hide();
        if (zoomOutBtn_) zoomOutBtn_->show();
        if (zoomInBtn_) zoomInBtn_->show();
        if (twoPageBtn_) twoPageBtn_->show();
        if (pedalTurnBtn_) pedalTurnBtn_->show();
    }
}

void WaterfallPage::setTheme(UiTheme theme) {
    theme_ = theme;
    if (canvas_) canvas_->setTheme(theme);
    if (sheetWidget_) sheetWidget_->setTheme(theme);
}

void WaterfallPage::setShowSolfege(bool solfege) {
    showSolfege_ = solfege;
    if (canvas_) canvas_->setShowSolfege(solfege);
    if (sheetWidget_) sheetWidget_->setShowSolfege(solfege);
}

void WaterfallPage::setAnimationsEnabled(bool enabled) {
    animationsEnabled_ = enabled;
    if (canvas_) canvas_->setAnimationsEnabled(enabled);
}

void WaterfallPage::setActivePage(bool active) {
    isActivePage_ = active;
    if (!active) pauseAndRelease();
}

void WaterfallPage::scrollSheetPages(int deltaPages) {
    if (sheetWidget_ && viewMode_ == PracticeViewMode::FullSheetScore) {
        sheetWidget_->scrollByPages(deltaPages);
    }
}

void WaterfallPage::togglePlayShortcut() {
    togglePlayPause();
}

void WaterfallPage::restartShortcut() {
    restartSong();
    startCountInIfEnabled();
    playing_ = true;
    updateControlLabels();
}

void WaterfallPage::toggleViewShortcut() {
    setViewMode(viewMode_ == PracticeViewMode::WaterfallOnly
                    ? PracticeViewMode::FullSheetScore
                    : PracticeViewMode::WaterfallOnly);
}

void WaterfallPage::nudgeMeasures(int deltaMeasures) {
    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    if (barBeats <= 0.0) barBeats = 4.0;
    double curBar = std::floor(std::max(0.0, currentBeat_) / barBeats);
    seekToBeat(std::max(0.0, (curBar + deltaMeasures) * barBeats));
}

void WaterfallPage::pauseAndRelease() {
    playing_ = false;
    countInBeatsRemaining_ = 0;
    releaseAllAutoNotes();
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::loadSongByIndex(int index) {
    if (index < 0 || index >= static_cast<int>(library_.songs().size())) return;
    pauseAndRelease();
    currentSongIndex_ = index;
    currentSong_ = library_.songs()[index];
    loopA_ = -1.0;
    loopB_ = -1.0;
    if (sheetWidget_) sheetWidget_->resetScroll();
    restartSong();
}

void WaterfallPage::loadCustomSong(const SongData& song, bool preferSheetView) {
    int idx = library_.addOrUpdateExternalSong(song);
    loadSongByIndex(idx);
    if (preferSheetView) setViewMode(PracticeViewMode::FullSheetScore);
}

void WaterfallPage::setPracticeSummaryText(const QString& summary) {
    practiceSummaryText_ = summary;
}

bool WaterfallPage::importExternalScoreFile(const QString& filePath) {
    SongData s{};
    std::wstring err;
    if (!library_.loadExternalScore(filePath.toStdWString(), s, err)) {
        emit statusNotice(QStringLiteral("导入曲谱失败: ") + QString::fromStdWString(err), true);
        return false;
    }
    int idx = library_.addOrUpdateExternalSong(s);
    loadSongByIndex(idx);
    emit statusNotice(QStringLiteral("已导入曲谱: ") + QString::fromStdWString(s.title));
    return true;
}

void WaterfallPage::openCourseDrawer() {
    pauseAndRelease();
    CourseDrawerDialog dlg(library_, currentSongIndex_, practiceSummaryText_, theme_, this);
    if (dlg.exec() == QDialog::Accepted) {
        loadSongByIndex(dlg.chosenIndex());
    } else if (dlg.statsRequested()) {
        emit practiceStatsRequested();
    }
}

void WaterfallPage::openImportScoreDialog() {
    pauseAndRelease();
    ScoreImportDialog dlg(library_, theme_, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.firstImportedFilePath().isEmpty()) {
        importExternalScoreFile(dlg.firstImportedFilePath());
        if (dlg.importedCount() > 1) {
            emit statusNotice(QStringLiteral("已批量导入 %1 首曲谱并归档到「我的教材」书架！")
                                  .arg(dlg.importedCount()));
        }
    }
}

void WaterfallPage::startCountInIfEnabled() {
    if (!countInEnabled_ || handMode_ == PracticeHandMode::DemoAuto) {
        countInBeatsRemaining_ = 0;
        return;
    }
    countInTotalBeats_ = std::max(1, currentSong_.beatsPerBar);
    countInBeatsRemaining_ = countInTotalBeats_;
    countInTimerSec_ = 0.0;
    emit countInClickRequested(true); // immediate beat 1 click!
}

void WaterfallPage::togglePlayPause() {
    if (currentSong_.notes.empty()) return;
    if (lessonFinished_) {
        restartSong();
        startCountInIfEnabled();
        playing_ = true;
    } else if (!playing_) {
        if (currentBeat_ <= ((loopA_ >= 0.0) ? loopA_ + 0.05 : 0.05)) {
            startCountInIfEnabled();
        }
        playing_ = true;
    } else {
        playing_ = false;
        countInBeatsRemaining_ = 0;
        releaseAllAutoNotes();
    }
    updateControlLabels();
}

void WaterfallPage::restartSong() {
    releaseAllAutoNotes();
    lessonFinished_ = false;
    countInBeatsRemaining_ = 0;
    hitCount_ = 0;
    wrongPressCount_ = 0;
    loopPassHits_ = 0;
    loopPassWrongs_ = 0;
    adaptiveFactor_ = 1.0;
    lastAdaptiveHitBeat_ = -1.0;
    wrongLiveNotes_.clear();
    timingText_.clear();

    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    int totalBars = std::max(1, static_cast<int>(std::ceil(currentSong_.totalBeats / std::max(0.5, barBeats))));
    measureMistakes_.assign(totalBars, 0);
    repeatTaken_.assign(currentSong_.repeats.size(), false);

    currentBeat_ = (loopA_ >= 0.0) ? loopA_ : ((viewMode_ == PracticeViewMode::FullSheetScore) ? 0.0 : -1.0);
    resetRuntimeStatesFromBeat(currentBeat_);
    totalPracticedNotes_ = computeFullPlaythroughNotes();
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::seekToBeat(double beat) {
    releaseAllAutoNotes();
    lessonFinished_ = false;
    countInBeatsRemaining_ = 0;
    currentBeat_ = std::clamp(beat, -1.0, std::max(0.0, currentSong_.totalBeats));
    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    if (barBeats <= 0.0) barBeats = 4.0;
    for (size_t r = 0; r < currentSong_.repeats.size() && r < repeatTaken_.size(); ++r) {
        if (currentBeat_ <= currentSong_.repeats[r].startMeasure * barBeats + 0.02) {
            repeatTaken_[r] = false;
        }
    }
    resetRuntimeStatesFromBeat(currentBeat_);
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::setHandMode(PracticeHandMode mode) {
    releaseAllAutoNotes();
    handMode_ = mode;
    for (int i = 0; i < 4; ++i) {
        handBtns_[i]->setProperty("active", i == static_cast<int>(mode));
        handBtns_[i]->style()->unpolish(handBtns_[i]);
        handBtns_[i]->style()->polish(handBtns_[i]);
    }
    resetRuntimeStatesFromBeat(currentBeat_);
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::setLoopPointA() {
    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    double snapped = std::max(0.0, std::floor(std::max(0.0, currentBeat_) / barBeats) * barBeats);
    loopA_ = snapped;
    if (loopB_ <= loopA_) loopB_ = -1.0;
    updateControlLabels();
    emit statusNotice(QStringLiteral("已设循环起点 A: 第 %1 小节").arg(static_cast<int>(std::round(loopA_ / barBeats)) + 1));
}

void WaterfallPage::setLoopPointB() {
    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    double snapped = std::ceil(std::max(barBeats, currentBeat_ + 0.1) / barBeats) * barBeats;
    if (loopA_ < 0.0) loopA_ = 0.0;
    loopB_ = std::min(currentSong_.totalBeats, std::max(loopA_ + barBeats, snapped));
    resetRuntimeStatesFromBeat(currentBeat_);
    updateControlLabels();
    emit statusNotice(QStringLiteral("已开启 A–B 循环：第 %1 → %2 小节")
                          .arg(static_cast<int>(std::round(loopA_ / barBeats)) + 1)
                          .arg(static_cast<int>(std::round(loopB_ / barBeats))));
}

void WaterfallPage::clearLoop() {
    loopA_ = -1.0;
    loopB_ = -1.0;
    updateControlLabels();
}

void WaterfallPage::loopSingleMeasure(int measureIdx) {
    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    loopA_ = std::max(0.0, measureIdx * barBeats);
    loopB_ = std::min(currentSong_.totalBeats, (measureIdx + 1) * barBeats);
    waitMode_ = true;
    if (waitBtn_) {
        waitBtn_->setProperty("active", true);
        waitBtn_->style()->unpolish(waitBtn_);
        waitBtn_->style()->polish(waitBtn_);
    }
    restartSong();
    startCountInIfEnabled();
    playing_ = true;
    updateControlLabels();
    emit statusNotice(QStringLiteral("已锁定难点：第 %1 小节 A–B 循环死磕（等待模式已开启）").arg(measureIdx + 1));
}

void WaterfallPage::resetRuntimeStatesFromBeat(double beat) {
    noteStates_.assign(currentSong_.notes.size(), RuntimeNoteState{});
    totalPracticedNotes_ = computeFullPlaythroughNotes();
    loopPassExpected_ = 0;
    loopPassHits_ = 0;
    loopPassWrongs_ = 0;
    for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
        const auto& n = currentSong_.notes[i];
        if (isHandPracticed(n.hand)) {
            if (loopA_ >= 0.0 && loopB_ > loopA_ && n.startBeat >= loopA_ - 0.01 && n.startBeat < loopB_ - 0.01) {
                loopPassExpected_++;
            }
        }
        if (n.startBeat < beat - 0.02) {
            noteStates_[i].hit = true;
            noteStates_[i].autoOn = true;
            noteStates_[i].autoOff = true;
        }
    }
}

void WaterfallPage::resetNoteStatesInRange(double startBeat, double endBeat) {
    for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
        const auto& n = currentSong_.notes[i];
        if (n.startBeat >= startBeat - 0.02 && n.startBeat < endBeat + 0.02) {
            noteStates_[i] = RuntimeNoteState{};
        }
    }
}

int WaterfallPage::computeFullPlaythroughNotes() const {
    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    if (barBeats <= 0.0) barBeats = 4.0;
    int count = 0;
    for (const auto& n : currentSong_.notes) {
        if (!isHandPracticed(n.hand)) continue;
        count++;
        int mIdx = static_cast<int>(std::floor((n.startBeat + 1e-4) / barBeats));
        for (const auto& rep : currentSong_.repeats) {
            if (mIdx >= rep.startMeasure && mIdx <= rep.endMeasure) {
                bool inVolta1 = (rep.volta1Start >= 0 && rep.volta2Start > rep.endMeasure && mIdx >= rep.volta1Start);
                if (!inVolta1) count++; // Played a second time on Repeat Pass 2
            }
        }
    }
    return count;
}

void WaterfallPage::releaseAllAutoNotes() {
    for (int m : activeAutoNotes_) emit autoNoteOff(m);
    activeAutoNotes_.clear();
}

bool WaterfallPage::isHandPracticed(int hand) const {
    if (handMode_ == PracticeHandMode::DemoAuto) return false;
    if (handMode_ == PracticeHandMode::BothHands) return true;
    if (handMode_ == PracticeHandMode::RightOnly) return hand == 0;
    return hand == 1;
}

bool WaterfallPage::isHandAutoPlayed(int hand) const {
    if (handMode_ == PracticeHandMode::DemoAuto) return true;
    if (handMode_ == PracticeHandMode::RightOnly) return hand == 1;
    if (handMode_ == PracticeHandMode::LeftOnly) return hand == 0;
    return false;
}

int WaterfallPage::findWorstMeasure(int& outMistakes) const {
    outMistakes = 0;
    int worstIdx = -1;
    for (size_t i = 0; i < measureMistakes_.size(); ++i) {
        if (measureMistakes_[i] > outMistakes) {
            outMistakes = measureMistakes_[i];
            worstIdx = static_cast<int>(i);
        }
    }
    return worstIdx;
}

void WaterfallPage::completeLesson() {
    playing_ = false;
    lessonFinished_ = true;
    countInBeatsRemaining_ = 0;
    releaseAllAutoNotes();
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    if (handMode_ != PracticeHandMode::DemoAuto && totalPracticedNotes_ > 0) {
        int denom = std::max(1, totalPracticedNotes_ + wrongPressCount_);
        int acc = std::clamp(static_cast<int>(std::round(100.0 * hitCount_ / denom)), 0, 100);
        library_.recordCompletion(currentSong_.id, acc);
    }
    updateControlLabels();
}

void WaterfallPage::updateControlLabels() {
    auto prog = library_.getProgress(currentSong_.id);
    QString fullTitle = QString::fromStdWString(currentSong_.title) + " " + starsText(prog.stars);
    QFontMetrics fm(songTitleLbl_->font());
    songTitleLbl_->setText(fm.elidedText(fullTitle, Qt::ElideRight, 272));
    songTitleLbl_->setToolTip(fullTitle);
    int effBpm = std::max(20, static_cast<int>(std::round(currentSong_.defaultBpm * (speedPercent_ / 100.0) * adaptiveFactor_)));
    QString keyBadge;
    if (currentSong_.keyFifths > 0) keyBadge = QStringLiteral(" · %1♯").arg(currentSong_.keyFifths);
    else if (currentSong_.keyFifths < 0) keyBadge = QStringLiteral(" · %1♭").arg(-currentSong_.keyFifths);
    songMetaLbl_->setText(QStringLiteral("%1/%2 拍%3 · %4 BPM")
                              .arg(currentSong_.beatsPerBar).arg(currentSong_.beatUnit)
                              .arg(keyBadge).arg(currentSong_.defaultBpm));
    lessonTipLbl_->setText(QString::fromStdWString(currentSong_.lessonTip));
    speedValLbl_->setText(adaptiveTempoEnabled_
        ? QStringLiteral("跟速 %1").arg(effBpm)
        : QString("%1%·%2").arg(speedPercent_).arg(effBpm));

    playBtn_->setText(playing_ ? QStringLiteral("⏸ 暂停")
                               : (handMode_ == PracticeHandMode::DemoAuto ? QStringLiteral("▶ 播放示范")
                                                                          : QStringLiteral("▶ 开始跟弹")));

    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    int curBar = std::max(1, static_cast<int>(std::floor(std::max(0.0, currentBeat_) / barBeats)) + 1);
    int totBar = std::max(1, static_cast<int>(std::ceil(currentSong_.totalBeats / barBeats)));
    if (handMode_ == PracticeHandMode::DemoAuto) {
        progressLbl_->setText(QStringLiteral("第 %1/%2 小节 · 示范模式").arg(curBar).arg(totBar));
    } else {
        int acc = (hitCount_ + wrongPressCount_ > 0)
            ? static_cast<int>(std::round(100.0 * hitCount_ / (hitCount_ + wrongPressCount_)))
            : 100;
        progressLbl_->setText(QStringLiteral("第 %1/%2 小节 · 命中 %3%").arg(curBar).arg(totBar).arg(acc));
    }

    loopABtn_->setProperty("active", loopA_ >= 0.0);
    loopBBtn_->setProperty("active", loopB_ > loopA_ && loopA_ >= 0.0);
    loopABtn_->style()->unpolish(loopABtn_); loopABtn_->style()->polish(loopABtn_);
    loopBBtn_->style()->unpolish(loopBBtn_); loopBBtn_->style()->polish(loopBBtn_);
}

void WaterfallPage::onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal) {
    practiceClockSec_ += dt;
    if (pedalTurnCooldown_ > 0.0f) pedalTurnCooldown_ = std::max(0.0f, pedalTurnCooldown_ - dt);

    if (!isActivePage_) {
        for (int m = 21; m <= 108; ++m) prevPressed_[m] = keys[m].pressed;
        prevSustainDown_ = sustainPedal;
        return;
    }

    // Hands-free Pedal Page Turn when reading Full Sheet Score freely (not running active Wait playback)
    if (pedalPageTurn_ && viewMode_ == PracticeViewMode::FullSheetScore && !playing_) {
        if (sustainPedal && !prevSustainDown_ && pedalTurnCooldown_ <= 0.0f) {
            pedalTurnCooldown_ = 0.55f;
            sheetWidget_->scrollByPages(1);
        }
    }
    prevSustainDown_ = sustainPedal;

    canvas_->tickAnimations(dt);

    if (wrongNoteClearTimer_ > 0.0f) {
        wrongNoteClearTimer_ -= dt;
        if (wrongNoteClearTimer_ <= 0.0f) wrongLiveNotes_.clear();
    }
    if (timingClearTimer_ > 0.0f) {
        timingClearTimer_ -= dt;
        if (timingClearTimer_ <= 0.0f) timingText_.clear();
    }

    // Collect newly pressed live user notes
    std::vector<int> newlyPressed;
    for (int m = 21; m <= 108; ++m) {
        bool down = keys[m].pressed && !keys[m].fromPlayback;
        if (down && !prevPressed_[m]) newlyPressed.push_back(m);
        prevPressed_[m] = down;
    }

    bool isWaitingNow = false;
    std::vector<int> waitingHints;

    double barBeats = static_cast<double>(currentSong_.beatsPerBar) * (4.0 / std::max(1, currentSong_.beatUnit));
    if (barBeats <= 0.0) barBeats = 4.0;
    int curMeasureIdx = std::clamp(static_cast<int>(std::floor(std::max(0.0, currentBeat_) / barBeats)),
                                   0, std::max(0, static_cast<int>(measureMistakes_.size()) - 1));

    auto recordWrongNote = [&](int midi) {
        wrongPressCount_++;
        loopPassWrongs_++;
        if (curMeasureIdx >= 0 && curMeasureIdx < static_cast<int>(measureMistakes_.size())) {
            measureMistakes_[curMeasureIdx]++;
        }
        wrongLiveNotes_ = { midi };
        wrongNoteClearTimer_ = 0.65f;
        emit noteMistakeRecorded(midi);
    };

    if (playing_ && !lessonFinished_ && !currentSong_.notes.empty()) {
        double baseEffBpm = currentSong_.defaultBpm * (speedPercent_ / 100.0);
        double effBpm = baseEffBpm * (adaptiveTempoEnabled_ ? adaptiveFactor_ : 1.0);
        double beatsPerSec = effBpm / 60.0;
        double beatDurSec = (60.0 / baseEffBpm) * (4.0 / std::max(1, currentSong_.beatUnit));

        // 0. 1-Measure Audible Count-in before playback starts
        if (countInBeatsRemaining_ > 0) {
            countInTimerSec_ += dt;
            if (countInTimerSec_ >= beatDurSec) {
                countInTimerSec_ -= beatDurSec;
                countInBeatsRemaining_--;
                if (countInBeatsRemaining_ > 0) {
                    emit countInClickRequested(false);
                }
            }
        } else {
            // 1. Check Wait Mode or Free-Flow matching
            if (waitMode_ && handMode_ != PracticeHandMode::DemoAuto) {
                // Pre-hit anticipation window (0.24 beats): natural early keypresses count cleanly as hits!
                std::vector<int> remainingPressed;
                for (int pressedMidi : newlyPressed) {
                    bool preMatched = false;
                    for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
                        const auto& n = currentSong_.notes[i];
                        if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                        if (n.midiNote == pressedMidi &&
                            n.startBeat >= currentBeat_ - 0.12 &&
                            n.startBeat <= currentBeat_ + 0.24) {
                            noteStates_[i].hit = true;
                            hitCount_++;
                            loopPassHits_++;
                            canvas_->addHitBurst(pressedMidi, n.hand == 1);

                            // PianoBooster-style Smart Adaptive Tempo Follower
                            if (adaptiveTempoEnabled_) {
                                if (lastAdaptiveHitBeat_ >= 0.0) {
                                    double dBeat = n.startBeat - lastAdaptiveHitBeat_;
                                    double dtReal = practiceClockSec_ - lastAdaptiveHitTimeSec_;
                                    if (dBeat >= 0.25 && dBeat <= 4.0 && dtReal >= 0.10 && dtReal <= 4.0) {
                                        double expectedSec = dBeat * (60.0 / baseEffBpm);
                                        double ratio = std::clamp(expectedSec / dtReal, 0.65, 1.30);
                                        adaptiveFactor_ = adaptiveFactor_ * 0.72 + ratio * 0.28;
                                    }
                                }
                                lastAdaptiveHitBeat_ = n.startBeat;
                                lastAdaptiveHitTimeSec_ = practiceClockSec_;
                            }
                            preMatched = true;
                            break;
                        }
                    }
                    if (!preMatched) remainingPressed.push_back(pressedMidi);
                }

                double earliestUnhit = 1e9;
                std::vector<size_t> dueIndices;
                for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
                    const auto& n = currentSong_.notes[i];
                    if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                    if (n.startBeat <= currentBeat_ + 0.05) {
                        earliestUnhit = std::min(earliestUnhit, n.startBeat);
                    }
                }

                if (earliestUnhit < 1e8) {
                    for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
                        const auto& n = currentSong_.notes[i];
                        if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                        if (n.startBeat <= earliestUnhit + 0.06) dueIndices.push_back(i);
                    }

                    for (int pressedMidi : remainingPressed) {
                        bool matched = false;
                        for (size_t idx : dueIndices) {
                            if (!noteStates_[idx].hit && currentSong_.notes[idx].midiNote == pressedMidi) {
                                noteStates_[idx].hit = true;
                                hitCount_++;
                                loopPassHits_++;
                                canvas_->addHitBurst(pressedMidi, currentSong_.notes[idx].hand == 1);
                                matched = true;
                                break;
                            }
                        }
                        if (!matched) recordWrongNote(pressedMidi);
                    }

                    for (size_t idx : dueIndices) {
                        if (!noteStates_[idx].hit) {
                            isWaitingNow = true;
                            waitingHints.push_back(currentSong_.notes[idx].midiNote);
                        }
                    }
                    if (isWaitingNow) {
                        currentBeat_ = std::min(currentBeat_, earliestUnhit);
                    }
                } else {
                    for (int pressedMidi : remainingPressed) {
                        recordWrongNote(pressedMidi);
                    }
                }
            } else if (!newlyPressed.empty() && handMode_ != PracticeHandMode::DemoAuto) {
                // Free-Flow Mode: match within ±0.45 beats + compute timing offset feedback!
                for (int pressedMidi : newlyPressed) {
                    bool matched = false;
                    for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
                        const auto& n = currentSong_.notes[i];
                        if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                        double diffBeat = currentBeat_ - n.startBeat;
                        if (n.midiNote == pressedMidi && std::fabs(diffBeat) <= 0.45) {
                            noteStates_[i].hit = true;
                            hitCount_++;
                            loopPassHits_++;
                            canvas_->addHitBurst(pressedMidi, n.hand == 1);

                            // PianoBooster-style Smart Adaptive Tempo Follower
                            if (adaptiveTempoEnabled_) {
                                if (lastAdaptiveHitBeat_ >= 0.0) {
                                    double dBeat = n.startBeat - lastAdaptiveHitBeat_;
                                    double dtReal = practiceClockSec_ - lastAdaptiveHitTimeSec_;
                                    if (dBeat >= 0.25 && dBeat <= 4.0 && dtReal >= 0.10 && dtReal <= 4.0) {
                                        double expectedSec = dBeat * (60.0 / baseEffBpm);
                                        double ratio = std::clamp(expectedSec / dtReal, 0.65, 1.30);
                                        adaptiveFactor_ = adaptiveFactor_ * 0.72 + ratio * 0.28;
                                    }
                                }
                                lastAdaptiveHitBeat_ = n.startBeat;
                                lastAdaptiveHitTimeSec_ = practiceClockSec_;
                            }

                            int diffMs = static_cast<int>(std::round(diffBeat * (60000.0 / effBpm)));
                            if (std::abs(diffMs) <= 45) {
                                timingText_ = QStringLiteral("节奏精准 ✓");
                                timingState_ = 0;
                            } else if (diffMs < 0) {
                                timingText_ = QStringLiteral("← 偏快 %1ms").arg(-diffMs);
                                timingState_ = -1;
                            } else {
                                timingText_ = QStringLiteral("偏慢 +%1ms →").arg(diffMs);
                                timingState_ = 1;
                            }
                            timingClearTimer_ = 1.15f;
                            matched = true;
                            break;
                        }
                    }
                    if (!matched) recordWrongNote(pressedMidi);
                }
            }

            // 2. Advance beat
            if (!isWaitingNow) {
                currentBeat_ += beatsPerSec * dt;
            }

            // 3. Auto-Accompaniment / Demo playback
            for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
                const auto& n = currentSong_.notes[i];
                if (!isHandAutoPlayed(n.hand)) continue;
                auto& st = noteStates_[i];
                if (!st.autoOn && currentBeat_ >= n.startBeat) {
                    st.autoOn = true;
                    activeAutoNotes_.insert(n.midiNote);
                    emit autoNoteOn(n.midiNote, n.velocity);
                }
                if (st.autoOn && !st.autoOff && currentBeat_ >= n.startBeat + n.durationBeat) {
                    st.autoOff = true;
                    activeAutoNotes_.erase(n.midiNote);
                    emit autoNoteOff(n.midiNote);
                }
            }

            // 4. A-B Loop Wrap, Authentic Repeat Barlines (:|| & Volta 1./2.), or Lesson Completion
            if (loopA_ >= 0.0 && loopB_ > loopA_ && currentBeat_ >= loopB_) {
                if (autoSpeedTrain_ && handMode_ != PracticeHandMode::DemoAuto &&
                    loopPassExpected_ > 0 && speedPercent_ < 100) {
                    int passDenom = std::max(1, loopPassExpected_ + loopPassWrongs_);
                    int passAcc = static_cast<int>(std::round(100.0 * loopPassHits_ / passDenom));
                    if (passAcc >= 90) {
                        speedPercent_ = std::min(100, speedPercent_ + 5);
                        speedSlider_->blockSignals(true);
                        speedSlider_->setValue(speedPercent_);
                        speedSlider_->blockSignals(false);
                        emit statusNotice(QStringLiteral("🔥 本遍循环命中 %1%，自动提速至 %2%！")
                                              .arg(passAcc).arg(speedPercent_));
                    }
                }
                releaseAllAutoNotes();
                currentBeat_ = loopA_;
                resetRuntimeStatesFromBeat(currentBeat_);
            } else {
                bool jumpedByRepeat = false;
                for (size_t r = 0; r < currentSong_.repeats.size() && r < repeatTaken_.size(); ++r) {
                    const auto& rep = currentSong_.repeats[r];
                    double repStartBeat = rep.startMeasure * barBeats;
                    double repEndBeat   = (rep.endMeasure + 1) * barBeats;

                    // Pass 2: skip Volta 1. straight into Volta 2.!
                    if (repeatTaken_[r] && rep.volta1Start >= 0 && rep.volta2Start > rep.endMeasure) {
                        double v1Beat = rep.volta1Start * barBeats;
                        double v2Beat = rep.volta2Start * barBeats;
                        if (currentBeat_ >= v1Beat - 0.01 && currentBeat_ < v2Beat - 0.01) {
                            releaseAllAutoNotes();
                            currentBeat_ = v2Beat;
                            resetNoteStatesInRange(v2Beat, currentSong_.totalBeats);
                            emit statusNotice(QStringLiteral("⏭ 第 2 遍自动跳过「1. 房子」，进入「2. 房子」"));
                            jumpedByRepeat = true;
                            break;
                        }
                    }

                    // Pass 1: reached backward repeat :|| -> jump cleanly back to ||: (or Bar 1)!
                    if (!repeatTaken_[r] && currentBeat_ >= repEndBeat - 0.01) {
                        repeatTaken_[r] = true;
                        releaseAllAutoNotes();
                        currentBeat_ = repStartBeat;
                        resetNoteStatesInRange(repStartBeat, repEndBeat);
                        emit statusNotice(QStringLiteral("↺ 遇到反复记号 :||，自动回到第 %1 小节弹第 2 遍")
                                              .arg(rep.startMeasure + 1));
                        jumpedByRepeat = true;
                        break;
                    }
                }

                if (!jumpedByRepeat && currentBeat_ >= currentSong_.totalBeats + 0.5) {
                    completeLesson();
                }
            }
        }
        updateControlLabels();
    }

    if (waitingHints != lastWaitingHints_) {
        lastWaitingHints_ = waitingHints;
        emit hintNotesChanged(waitingHints);
    }

    int acc = 0, stars = 0;
    if (handMode_ != PracticeHandMode::DemoAuto && totalPracticedNotes_ > 0) {
        int denom = std::max(1, totalPracticedNotes_ + wrongPressCount_);
        acc = std::clamp(static_cast<int>(std::round(100.0 * hitCount_ / denom)), 0, 100);
        stars = (acc >= 95) ? 3 : (acc >= 80 ? 2 : (acc >= 60 ? 1 : 0));
    }
    int worstMistakes = 0;
    int worstBar = findWorstMeasure(worstMistakes);

    if (canvas_->isVisible()) {
        canvas_->setSceneData(&currentSong_, noteStates_, currentBeat_, handMode_,
                              loopA_, loopB_, isWaitingNow, countInBeatsRemaining_,
                              timingText_, timingState_, lessonFinished_, acc, stars,
                              worstBar, worstMistakes);
    }
    if (sheetWidget_->isVisible()) {
        std::vector<SheetNoteRenderState> sStates(currentSong_.notes.size());
        for (size_t i = 0; i < currentSong_.notes.size(); ++i) {
            const auto& n = currentSong_.notes[i];
            bool isAuto = isHandAutoPlayed(n.hand);
            bool isHit = (i < noteStates_.size() && noteStates_[i].hit);
            bool isWait = isWaitingNow && !isAuto && !isHit && (n.startBeat <= currentBeat_ + 0.08);
            sStates[i] = { isHit, isAuto, isWait };
        }
        QString repeatBadge;
        for (size_t r = 0; r < currentSong_.repeats.size() && r < repeatTaken_.size(); ++r) {
            const auto& rep = currentSong_.repeats[r];
            int maxM = std::max(rep.endMeasure, rep.volta2Start);
            if (curMeasureIdx >= rep.startMeasure && curMeasureIdx <= maxM) {
                if (!repeatTaken_[r]) {
                    repeatBadge = QStringLiteral("↺ 反复段 · 第 1 / 2 遍");
                } else if (rep.volta2Start > rep.endMeasure && curMeasureIdx < rep.volta2Start) {
                    repeatBadge = QStringLiteral("↺ 第 2 遍（将跳至 2. 房子）");
                } else {
                    repeatBadge = QStringLiteral("↺ 反复段 · 第 2 / 2 遍");
                }
                break;
            }
        }
        sheetWidget_->setSceneData(&currentSong_, sStates, measureMistakes_, wrongLiveNotes_,
                                   currentBeat_, loopA_, loopB_, playing_, isWaitingNow,
                                   countInBeatsRemaining_, timingText_, timingState_, repeatBadge,
                                   lessonFinished_, handMode_ == PracticeHandMode::DemoAuto,
                                   acc, stars, worstBar, worstMistakes);
    }
}

} // namespace piano::qtui

#include "waterfall_page.moc"
