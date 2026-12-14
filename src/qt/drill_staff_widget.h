#pragma once

#include "sight_reading_page.h"
#include "music_font.h"

#include <QPainter>
#include <QPainterPath>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <vector>

namespace piano::qtui {

// ============================================================================
// Multi-Mode Bravura Staff & Rhythm Canvas (Sight / Ear / Rhythm Tap)
// ============================================================================
class DrillStaffWidget : public QWidget {
public:
    explicit DrillStaffWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(260);
    }

    void setTheme(UiTheme t) { theme_ = t; update(); }
    void setDrillMode(DrillMode m) { mode_ = m; update(); }
    void setShowTargetLabel(bool show) { showTargetLabel_ = show; update(); }

    void setQuestion(const SightReadingQuestion& q, int levelIndex) {
        question_ = q;
        levelIndex_ = levelIndex;
        wrongNotes_.clear();
        successFlash_ = 0.0f;
        feedbackText_ = defaultPrompt();
        feedbackState_ = 0;
        update();
    }

    void setRhythmScene(const std::vector<RhythmEvent>& pattern,
                        bool running, int countInLeft, double curBeat,
                        const QString& fbText, int fbState) {
        rhythmPattern_ = pattern;
        rhythmRunning_ = running;
        rhythmCountInLeft_ = countInLeft;
        rhythmCurBeat_ = curBeat;
        if (!fbText.isEmpty()) {
            feedbackText_ = fbText;
            feedbackState_ = fbState;
        }
        update();
    }

    void showWrong(const std::vector<int>& wrongNotes, const QString& msg) {
        wrongNotes_ = wrongNotes;
        feedbackText_ = msg;
        feedbackState_ = -1;
        update();
    }

    void showSuccess(const QString& msg) {
        wrongNotes_.clear();
        successFlash_ = 1.0f;
        feedbackText_ = msg;
        feedbackState_ = 1;
        update();
    }

    void setHintActive(bool active) {
        if (hintActive_ != active) {
            hintActive_ = active;
            update();
        }
    }

    void tick(float dt) {
        if (successFlash_ > 0.0f) {
            successFlash_ = std::max(0.0f, successFlash_ - dt * 2.6f);
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const auto pal = getPalette(theme_);
        QRectF cardRect = rect().adjusted(1, 1, -1, -1);

        p.setPen(QPen(pal.borderHairline, 1.0));
        p.setBrush(pal.staffBg);
        p.drawRoundedRect(cardRect, 12.0, 12.0);

        if (mode_ == DrillMode::RhythmTap) {
            paintRhythmStage(p, cardRect, pal);
        } else {
            paintGrandStaffDrill(p, cardRect, pal);
        }

        // Bottom feedback bar inside card
        QRectF fbRect(cardRect.left() + 20, cardRect.bottom() - 36, cardRect.width() - 40, 26);
        QColor fbCol = pal.textMuted;
        if (feedbackState_ == 1) fbCol = pal.statusOnline;
        else if (feedbackState_ == -1) fbCol = pal.statusRecord;

        p.setFont(QFont("Microsoft YaHei UI", 10, feedbackState_ == 0 ? QFont::Normal : QFont::DemiBold));
        p.setPen(fbCol);
        p.drawText(fbRect, Qt::AlignCenter, feedbackText_);
    }

private:
    QString defaultPrompt() const {
        if (mode_ == DrillMode::EarTraining) {
            return question_.targetNotes.size() > 1
                ? QStringLiteral("仔细听刚才弹出的和弦，在钢琴上同时按下对应琴键（可点「重听本题」）")
                : QStringLiteral("仔细听刚才发出的声音，不看谱直接在钢琴上找出这个音！");
        }
        if (question_.targetNotes.size() > 1) {
            return QStringLiteral("请同时弹下这组和弦音符（支持真琴 MIDI 或鼠标点按）");
        }
        return QStringLiteral("请认出谱面上的金色音符，并在琴键上弹下");
    }

    bool useBassClef(int midiNote) const {
        if (midiNote < 60) return true;
        if (midiNote == 60 && question_.forceBassClef) return true;
        return false;
    }

    void paintRhythmStage(QPainter& p, const QRectF& cardRect, const DesignPalette& pal) {
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(cardRect.left() + 20, cardRect.top() + 12, cardRect.width() - 40, 22),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("节奏打拍训练（4/4 拍） · 跟着节拍器敲击钢琴任意一个键！"));

        float leftX = static_cast<float>(cardRect.left()) + 56.0f;
        float rightX = static_cast<float>(cardRect.right()) - 46.0f;
        float midY = static_cast<float>(cardRect.center().y()) + 6.0f;
        float stepH = 8.5f;

        // Horizontal single-line percussion rhythm staff
        p.setPen(QPen(pal.staffLine, 1.8));
        p.drawLine(QPointF(leftX, midY), QPointF(rightX, midY));
        p.drawLine(QPointF(leftX, midY - 22), QPointF(leftX, midY + 22));
        p.setPen(QPen(pal.staffLine, 3.2));
        p.drawLine(QPointF(rightX, midY - 22), QPointF(rightX, midY + 22));

        // 4/4 Time signature on left
        p.setPen(pal.staffClef);
        if (MusicFont::isLoaded()) {
            p.setFont(MusicFont::fontForStaff(stepH * 0.9f));
            p.drawText(QPointF(leftX + 12, midY - 12), MusicFont::timeSigNumber(4));
            p.drawText(QPointF(leftX + 12, midY + 14), MusicFont::timeSigNumber(4));
        } else {
            p.setFont(QFont("Georgia", 16, QFont::Bold));
            p.drawText(QRectF(leftX + 10, midY - 24, 24, 24), Qt::AlignCenter, "4");
            p.drawText(QRectF(leftX + 10, midY, 24, 24), Qt::AlignCenter, "4");
        }

        float beatAreaLeft = leftX + 64.0f;
        float beatAreaW = std::max(120.0f, rightX - beatAreaLeft - 36.0f);

        // Beat ruler ticks (1, 2, 3, 4)
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        for (int b = 0; b < 4; ++b) {
            float bx = beatAreaLeft + (b / 4.0f) * beatAreaW;
            QColor bc = pal.borderHairline; bc.setAlphaF(0.5);
            p.setPen(QPen(bc, 1.0, Qt::DashLine));
            p.drawLine(QPointF(bx, midY - 56), QPointF(bx, midY + 52));
            p.setPen(pal.textMuted);
            p.drawText(QRectF(bx - 14, midY + 56, 28, 18), Qt::AlignCenter, QString::number(b + 1));
        }

        // Draw rhythm notes & rests
        float rx = 9.0f, ry = 6.5f;
        for (size_t i = 0; i < rhythmPattern_.size(); ++i) {
            const auto& ev = rhythmPattern_[i];
            float ex = beatAreaLeft + static_cast<float>(ev.startBeat / 4.0) * beatAreaW;

            QColor col = pal.accentBrass;
            if (ev.hitState == 1) col = pal.statusOnline;
            else if (ev.hitState == 2) col = pal.handLeft;
            else if (ev.hitState == -1) col = pal.statusRecord;

            if (ev.isRest) {
                p.setPen(pal.staffClef);
                if (MusicFont::isLoaded()) {
                    p.setFont(MusicFont::fontForStaff(stepH));
                    QString rg = (ev.durBeat >= 1.8) ? MusicFont::restHalf()
                               : ((ev.durBeat >= 0.8) ? MusicFont::restQuarter() : MusicFont::restEighth());
                    p.drawText(QPointF(ex - 6, midY), rg);
                } else {
                    p.setFont(QFont("Microsoft YaHei UI", 11, QFont::Bold));
                    p.drawText(QRectF(ex - 16, midY - 14, 32, 28), Qt::AlignCenter, QStringLiteral("休"));
                }
                continue;
            }

            bool isHalf = (ev.durBeat >= 1.7);
            bool isEighth = (ev.durBeat < 0.72);
            bool isDotted = (ev.durBeat >= 1.35 && ev.durBeat <= 1.65);

            // Notehead
            p.save();
            p.translate(ex, midY);
            p.rotate(-18.0);
            if (isHalf) {
                p.setPen(QPen(col, 2.4));
                p.setBrush(pal.staffBg);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(col);
            }
            p.drawEllipse(QPointF(0, 0), rx, ry);
            p.restore();

            if (isDotted) {
                p.setPen(Qt::NoPen);
                p.setBrush(col);
                p.drawEllipse(QPointF(ex + rx + 5.0f, midY - 2.0f), 2.8f, 2.8f);
            }

            // Stem up
            float sx = ex + rx * 0.85f;
            float tipY = midY - 46.0f;
            p.setPen(QPen(col, 2.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(sx, midY), QPointF(sx, tipY));

            // Beam pairs of consecutive 8th notes cleanly
            bool beamedNext = (isEighth && i + 1 < rhythmPattern_.size() &&
                               !rhythmPattern_[i + 1].isRest && rhythmPattern_[i + 1].durBeat < 0.72 &&
                               std::fabs(rhythmPattern_[i + 1].startBeat - ev.startBeat - 0.5) < 0.05 &&
                               std::fmod(ev.startBeat + 0.02, 1.0) < 0.1);
            bool beamedPrev = (isEighth && i > 0 &&
                               !rhythmPattern_[i - 1].isRest && rhythmPattern_[i - 1].durBeat < 0.72 &&
                               std::fabs(ev.startBeat - rhythmPattern_[i - 1].startBeat - 0.5) < 0.05 &&
                               std::fmod(rhythmPattern_[i - 1].startBeat + 0.02, 1.0) < 0.1);
            if (beamedNext) {
                float nxtX = beatAreaLeft + static_cast<float>(rhythmPattern_[i + 1].startBeat / 4.0) * beatAreaW + rx * 0.85f;
                p.setPen(QPen(col, 4.5, Qt::SolidLine, Qt::FlatCap));
                p.drawLine(QPointF(sx, tipY), QPointF(nxtX, tipY));
            } else if (isEighth && !beamedPrev && MusicFont::isLoaded()) {
                p.setFont(MusicFont::fontForStaff(stepH));
                p.setPen(col);
                p.drawText(QPointF(sx, tipY), MusicFont::flag8thUp());
            }

            // Hit offset readout above note
            if (ev.hitState == 1 || ev.hitState == 2) {
                p.setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
                p.setPen(col);
                QString tag = (ev.hitState == 1)
                    ? QStringLiteral("精准")
                    : QString("%1%2ms").arg(ev.offsetMs > 0 ? "+" : "").arg(ev.offsetMs);
                p.drawText(QRectF(ex - 26, midY - 72, 52, 18), Qt::AlignCenter, tag);
            } else if (ev.hitState == -1) {
                p.setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
                p.setPen(pal.statusRecord);
                p.drawText(QRectF(ex - 18, midY - 72, 36, 18), Qt::AlignCenter, QStringLiteral("漏拍"));
            }
        }

        // Playhead sweep
        if (rhythmRunning_ && rhythmCountInLeft_ == 0) {
            float px = beatAreaLeft + static_cast<float>(std::clamp(rhythmCurBeat_ / 4.0, 0.0, 1.0)) * beatAreaW;
            p.setPen(QPen(pal.statusOnline, 2.4));
            p.drawLine(QPointF(px, midY - 62), QPointF(px, midY + 46));
        }

        // Count-in badge
        if (rhythmRunning_ && rhythmCountInLeft_ > 0) {
            QRectF badge(cardRect.center().x() - 60, cardRect.center().y() - 42, 120, 84);
            QColor bg = pal.bgElevated; bg.setAlphaF(0.95);
            p.setPen(QPen(pal.accentBrass, 2.0));
            p.setBrush(bg);
            p.drawRoundedRect(badge, 12.0, 12.0);
            p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
            p.setPen(pal.textSecondary);
            p.drawText(QRectF(badge.left(), badge.top() + 8, badge.width(), 18), Qt::AlignCenter, QStringLiteral("预备拍"));
            p.setFont(QFont("Georgia", 28, QFont::Bold));
            p.setPen(pal.accentBrass);
            p.drawText(QRectF(badge.left(), badge.top() + 24, badge.width(), 50), Qt::AlignCenter, QString::number(rhythmCountInLeft_));
        }
    }

    void paintGrandStaffDrill(QPainter& p, const QRectF& cardRect, const DesignPalette& pal) {
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textSecondary);
        QString modeHint;
        if (mode_ == DrillMode::EarTraining) {
            modeHint = (question_.targetNotes.size() > 1)
                ? QStringLiteral("听音摸键（和弦听辨） · 凭耳朵在钢琴上弹下听到的和弦")
                : QStringLiteral("听音摸键（练耳） · 凭耳朵在钢琴上找出刚才发出的音高");
        } else if (question_.targetNotes.size() > 1) {
            modeHint = QStringLiteral("同时按下谱面和弦的所有音符 · ") + question_.chordLabel;
        } else {
            bool isBass = useBassClef(question_.targetNotes.empty() ? 60 : question_.targetNotes[0]);
            modeHint = isBass
                ? QStringLiteral("低音谱表（左手区域） · 直接在钢琴上弹下对应琴键")
                : QStringLiteral("高音谱表（右手区域） · 直接在钢琴上弹下对应琴键");
        }
        p.drawText(QRectF(cardRect.left() + 20, cardRect.top() + 12, cardRect.width() - 180, 22),
                   Qt::AlignLeft | Qt::AlignVCenter, modeHint);

        if (hintActive_ && feedbackState_ != 1) {
            p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
            p.setPen(pal.accentBrass);
            p.drawText(QRectF(cardRect.right() - 165, cardRect.top() + 12, 145, 22),
                       Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("✦ 下方琴键已提示"));
        }

        float innerTop = static_cast<float>(cardRect.top()) + 52.0f;
        float innerBot = static_cast<float>(cardRect.bottom()) - 46.0f;
        float innerH = std::max(140.0f, innerBot - innerTop);

        float stepH = std::clamp(innerH / 28.0f, 5.8f, 11.8f);
        float lineGap = stepH * 2.0f;
        float midY = (innerTop + innerBot) * 0.5f;
        float trebleE4Y = midY - stepH * 2.6f;
        float bassA3Y   = midY + stepH * 2.6f;

        float staffLeft  = static_cast<float>(cardRect.left()) + 44.0f;
        float staffRight = static_cast<float>(cardRect.right()) - 36.0f;

        p.setPen(QPen(pal.staffLine, 1.2));
        for (int i = 0; i < 5; ++i) {
            p.drawLine(QPointF(staffLeft, trebleE4Y - i * lineGap), QPointF(staffRight, trebleE4Y - i * lineGap));
            p.drawLine(QPointF(staffLeft, bassA3Y + i * lineGap), QPointF(staffRight, bassA3Y + i * lineGap));
        }

        float topLineY = trebleE4Y - 4.0f * lineGap;
        float botLineY = bassA3Y + 4.0f * lineGap;
        p.setPen(QPen(pal.staffLine, 2.0));
        p.drawLine(QPointF(staffLeft, topLineY), QPointF(staffLeft, botLineY));
        p.setPen(QPen(pal.staffLine, 1.4));
        p.drawLine(QPointF(staffRight, topLineY), QPointF(staffRight, botLineY));

        QColor guideCol = pal.middleC; guideCol.setAlphaF(0.24);
        p.setPen(QPen(guideCol, 1.0, Qt::DashLine));
        p.drawLine(QPointF(staffLeft + 74.0f, midY), QPointF(staffRight - 58.0f, midY));
        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(pal.middleC);
        p.drawText(QRectF(staffRight - 56.0f, midY - 10.0f, 52.0f, 20.0f),
                   Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("中央 C4"));

        drawClefs(p, staffLeft + 34.0f, trebleE4Y - lineGap, bassA3Y + lineGap, stepH, pal.staffClef);

        float targetX = staffLeft + (staffRight - staffLeft) * 0.48f;
        float wrongX  = targetX + stepH * 7.8f;

        // In EarTraining mode, hide the target note until answered correctly!
        if (mode_ == DrillMode::EarTraining && feedbackState_ != 1) {
            QRectF mysteryBox(targetX - 115, midY - 34, 230, 68);
            QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
            p.setPen(QPen(pal.accentBrass, 1.6, Qt::DashLine));
            p.setBrush(bg);
            p.drawRoundedRect(mysteryBox, 12.0, 12.0);
            p.setFont(QFont("Microsoft YaHei UI", 16, QFont::Bold));
            p.setPen(pal.accentBrass);
            p.drawText(QRectF(mysteryBox.left(), mysteryBox.top() + 8, mysteryBox.width(), 28),
                       Qt::AlignCenter, QStringLiteral("🔊  ？"));
            p.setFont(QFont("Microsoft YaHei UI", 9));
            p.setPen(pal.textSecondary);
            p.drawText(QRectF(mysteryBox.left(), mysteryBox.top() + 38, mysteryBox.width(), 22),
                       Qt::AlignCenter, QStringLiteral("听音后在钢琴上弹下对应琴键"));
        } else {
            QColor targetCol = (feedbackState_ == 1) ? pal.statusOnline : pal.accentBrass;
            drawNoteCluster(p, question_.targetNotes, question_.preferFlats, targetX,
                            stepH, midY, trebleE4Y, bassA3Y, pal, targetCol,
                            showTargetLabel_ || feedbackState_ == 1, true);
        }

        if (!wrongNotes_.empty()) {
            drawNoteCluster(p, wrongNotes_, question_.preferFlats, wrongX,
                            stepH, midY, trebleE4Y, bassA3Y, pal, pal.statusRecord,
                            true, false);
        }
    }

    void drawClefs(QPainter& p, float x, float gLineY, float fLineY, float s, const QColor& col) {
        if (MusicFont::isLoaded()) {
            p.setFont(MusicFont::fontForStaff(s));
            p.setPen(col);
            p.drawText(QPointF(x - s * 1.9f, gLineY), MusicFont::gClef());
            p.drawText(QPointF(x - s * 1.9f, fLineY), MusicFont::fClef());
            return;
        }
        QPainterPath tp;
        tp.moveTo(x + s * 0.4f, gLineY + s * 0.2f);
        tp.cubicTo(x - s * 1.4f, gLineY - s * 1.8f, x + s * 2.2f, gLineY - s * 2.2f, x + s * 1.8f, gLineY + s * 0.5f);
        tp.cubicTo(x + s * 1.5f, gLineY + s * 2.4f, x - s * 2.3f, gLineY + s * 2.3f, x - s * 2.0f, gLineY - s * 0.8f);
        tp.cubicTo(x - s * 1.7f, gLineY - s * 3.8f, x + s * 1.8f, gLineY - s * 6.5f, x + s * 0.6f, gLineY - s * 8.6f);
        tp.cubicTo(x - s * 0.6f, gLineY - s * 9.8f, x - s * 1.3f, gLineY - s * 6.5f, x + s * 0.2f, gLineY + s * 3.8f);
        p.setPen(QPen(col, std::max(2.1f, s * 0.25f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(tp);

        QPainterPath bp;
        bp.moveTo(x - s * 1.1f, fLineY + s * 0.2f);
        bp.cubicTo(x - s * 1.6f, fLineY - s * 2.6f, x + s * 2.2f, fLineY - s * 2.6f, x + s * 1.9f, fLineY + s * 0.6f);
        bp.cubicTo(x + s * 1.6f, fLineY + s * 3.4f, x - s * 0.4f, fLineY + s * 4.8f, x - s * 1.8f, fLineY + s * 5.6f);
        p.drawPath(bp);
    }

    void drawNoteCluster(QPainter& p,
                         const std::vector<int>& notes,
                         bool preferFlats,
                         float baseX,
                         float stepH,
                         float midY,
                         float trebleE4Y,
                         float bassA3Y,
                         const DesignPalette& pal,
                         const QColor& col,
                         bool showLabel,
                         bool isTarget) {
        if (notes.empty()) return;

        struct Item { int midi, step, acc; bool isBass; float y, xOff; };
        std::vector<Item> items;
        for (int m : notes) {
            Item it{};
            it.midi = m;
            it.step = MusicTheory::getDiatonicStep(m, preferFlats);
            it.acc  = MusicTheory::getAccidental(m, preferFlats);
            it.isBass = useBassClef(m);
            it.xOff = 0.0f;
            it.y = !it.isBass
                ? ((it.step == 28) ? midY : (trebleE4Y - (it.step - 30) * stepH))
                : ((it.step == 28) ? midY : (bassA3Y + (26 - it.step) * stepH));
            items.push_back(it);
        }
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.step < b.step; });

        float rx = stepH * 1.32f;
        float ry = stepH * 0.94f;
        for (size_t i = 1; i < items.size(); ++i) {
            if (items[i].isBass == items[i - 1].isBass &&
                std::abs(items[i].step - items[i - 1].step) <= 1 &&
                items[i - 1].xOff == 0.0f) {
                items[i].xOff = rx * 2.05f;
            }
        }

        QFont lblFont("Microsoft YaHei UI", 9, QFont::DemiBold);
        for (const auto& it : items) {
            float nx = baseX + it.xOff;
            float ny = it.y;

            p.setPen(QPen(pal.staffLine, 1.4));
            if (!it.isBass) {
                if (it.step <= 28) {
                    for (int s = 28; s >= it.step; s -= 2) {
                        float ly = (s == 28) ? midY : (trebleE4Y - (s - 30) * stepH);
                        p.drawLine(QPointF(nx - rx * 1.75f, ly), QPointF(nx + rx * 1.75f, ly));
                    }
                } else if (it.step >= 40) {
                    for (int s = 40; s <= it.step; s += 2) {
                        float ly = trebleE4Y - (s - 30) * stepH;
                        p.drawLine(QPointF(nx - rx * 1.75f, ly), QPointF(nx + rx * 1.75f, ly));
                    }
                }
            } else {
                if (it.step >= 28) {
                    for (int s = 28; s <= it.step; s += 2) {
                        float ly = (s == 28) ? midY : (bassA3Y + (26 - s) * stepH);
                        p.drawLine(QPointF(nx - rx * 1.75f, ly), QPointF(nx + rx * 1.75f, ly));
                    }
                } else if (it.step <= 16) {
                    for (int s = 16; s >= it.step; s -= 2) {
                        float ly = bassA3Y + (26 - s) * stepH;
                        p.drawLine(QPointF(nx - rx * 1.75f, ly), QPointF(nx + rx * 1.75f, ly));
                    }
                }
            }

            if (isTarget && successFlash_ > 0.04f) {
                QColor rc = pal.statusOnline; rc.setAlphaF(successFlash_ * 0.55f);
                p.setPen(QPen(rc, 2.0)); p.setBrush(Qt::NoBrush);
                float rr = rx * (1.4f + (1.0f - successFlash_) * 1.6f);
                p.drawEllipse(QPointF(nx, ny), rr, rr * 0.85f);
            }

            if (it.acc != 0) {
                p.setPen(col);
                if (MusicFont::isLoaded()) {
                    p.setFont(MusicFont::fontForStaff(stepH));
                    p.drawText(QPointF(nx - rx * 2.5f, ny),
                               it.acc > 0 ? MusicFont::accSharp() : MusicFont::accFlat());
                } else {
                    p.setFont(QFont("Segoe UI Symbol", 14, QFont::Bold));
                    p.drawText(QRectF(nx - rx * 3.3f, ny - 15.0f, rx * 2.2f, 30.0f),
                               Qt::AlignCenter, it.acc > 0 ? QStringLiteral("♯") : QStringLiteral("♭"));
                }
            }

            p.save();
            p.translate(nx, ny);
            p.rotate(-18.0);
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawEllipse(QPointF(0, 0), rx, ry);
            p.restore();

            if (items.size() == 1) {
                int midLineStep = it.isBass ? 22 : 34;
                bool stemDown = (it.step >= midLineStep);
                float stemX = stemDown ? (nx - rx * 0.88f) : (nx + rx * 0.88f);
                float stemEndY = stemDown ? (ny + stepH * 6.5f) : (ny - stepH * 6.5f);
                p.setPen(QPen(col, 1.8, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(stemX, ny), QPointF(stemX, stemEndY));
            }

            if (showLabel) {
                NoteInfo ni = MusicTheory::getNoteInfo(it.midi, preferFlats);
                QString lbl = QString::fromStdWString(preferFlats ? ni.nameFlat : ni.nameSharp)
                              + " (" + QString::fromStdWString(ni.solfege) + ")";
                p.setFont(lblFont);
                p.setPen(col);
                p.drawText(QRectF(nx + rx + 10.0f, ny - 11.0f, 110.0f, 22.0f),
                           Qt::AlignLeft | Qt::AlignVCenter, lbl);
            }
        }
    }

    UiTheme theme_ = UiTheme::ObsidianDark;
    DrillMode mode_ = DrillMode::SightReading;
    SightReadingQuestion question_;
    std::vector<RhythmEvent> rhythmPattern_;
    bool rhythmRunning_ = false;
    int rhythmCountInLeft_ = 0;
    double rhythmCurBeat_ = 0.0;
    int levelIndex_ = 0;
    std::vector<int> wrongNotes_;
    QString feedbackText_;
    int feedbackState_ = 0;
    float successFlash_ = 0.0f;
    bool showTargetLabel_ = false;
    bool hintActive_ = false;
};

} // namespace piano::qtui
