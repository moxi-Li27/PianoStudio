#include "sight_reading_page.h"
#include "music_font.h"
#include "toggle_switch.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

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

// ============================================================================
// SightReadingPage (Sight Reading + Ear Training + Rhythm Tap)
// ============================================================================
SightReadingPage::SightReadingPage(QWidget* parent)
    : QWidget(parent),
      rng_(static_cast<unsigned int>(std::chrono::steady_clock::now().time_since_epoch().count())) {
    buildUi();
    switchDrillMode(DrillMode::SightReading);
}

void SightReadingPage::buildUi() {
    auto* hbox = new QHBoxLayout(this);
    hbox->setContentsMargins(18, 14, 18, 8);
    hbox->setSpacing(16);

    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    // Top Card: 3 Mode Pills + Level Chips + Mode Action Buttons
    auto* levelCard = new QFrame(this);
    levelCard->setProperty("card", true);
    auto* cardV = new QVBoxLayout(levelCard);
    cardV->setContentsMargins(12, 8, 12, 8);
    cardV->setSpacing(6);

    auto* modeRow = new QHBoxLayout();
    modeRow->setSpacing(6);
    static const QString kModes[3] = {
        QStringLiteral("👁 看谱认音"),
        QStringLiteral("👂 听音摸键（练耳）"),
        QStringLiteral("🥁 节奏打拍")
    };
    for (int i = 0; i < 3; ++i) {
        auto* mb = new QPushButton(kModes[i], levelCard);
        mb->setProperty("chip", true);
        mb->setProperty("active", i == 0);
        mb->setCursor(Qt::PointingHandCursor);
        connect(mb, &QPushButton::clicked, this, [this, i]() {
            switchDrillMode(static_cast<DrillMode>(i));
        });
        modeBtns_[i] = mb;
        modeRow->addWidget(mb);
    }
    modeRow->addStretch();

    earRefBtn_ = new QPushButton(QStringLiteral("🔊 听标准 C4"), levelCard);
    earRefBtn_->setCursor(Qt::PointingHandCursor);
    connect(earRefBtn_, &QPushButton::clicked, this, [this]() {
        emit audioDemoRequested({ {60, 88, 0, 520} });
    });
    earReplayBtn_ = new QPushButton(QStringLiteral("🔊 重听本题"), levelCard);
    earReplayBtn_->setProperty("accent", true);
    earReplayBtn_->setCursor(Qt::PointingHandCursor);
    connect(earReplayBtn_, &QPushButton::clicked, this, [this]() {
        playCurrentEarPrompt(false);
    });
    rhythmStartBtn_ = new QPushButton(QStringLiteral("▶ 开始打拍"), levelCard);
    rhythmStartBtn_->setProperty("accent", true);
    rhythmStartBtn_->setCursor(Qt::PointingHandCursor);
    connect(rhythmStartBtn_, &QPushButton::clicked, this, &SightReadingPage::startRhythmAttempt);

    auto* skipBtn = new QPushButton(QStringLiteral("换一题"), levelCard);
    skipBtn->setCursor(Qt::PointingHandCursor);
    connect(skipBtn, &QPushButton::clicked, this, &SightReadingPage::nextQuestion);

    modeRow->addWidget(earRefBtn_);
    modeRow->addWidget(earReplayBtn_);
    modeRow->addWidget(rhythmStartBtn_);
    modeRow->addWidget(skipBtn);
    cardV->addLayout(modeRow);

    auto* lvlRow = new QHBoxLayout();
    lvlRow->setSpacing(6);
    for (int i = 0; i < 5; ++i) {
        auto* btn = new QPushButton(levelCard);
        btn->setProperty("chip", true);
        btn->setProperty("active", i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { selectLevel(i); });
        levelBtns_[i] = btn;
        lvlRow->addWidget(btn);
    }
    lvlRow->addStretch();
    cardV->addLayout(lvlRow);

    leftCol->addWidget(levelCard);

    drillStaff_ = new DrillStaffWidget(this);
    leftCol->addWidget(drillStaff_, 1);
    hbox->addLayout(leftCol, 72);

    // Right 28%: Stats, Weak Notes & Assistance Switches
    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(12);

    auto* statCard = new QFrame(this);
    statCard->setProperty("card", true);
    auto* statLay = new QVBoxLayout(statCard);
    statLay->setContentsMargins(16, 12, 16, 12);
    statLay->setSpacing(10);

    auto* statHdr = new QLabel(QStringLiteral("综合训练数据"), statCard);
    statHdr->setProperty("sectionTitle", true);
    statLay->addWidget(statHdr);

    levelDescLbl_ = new QLabel(statCard);
    levelDescLbl_->setProperty("muted", true);
    levelDescLbl_->setWordWrap(true);
    statLay->addWidget(levelDescLbl_);

    auto* metricGrid = new QGridLayout();
    metricGrid->setSpacing(10);
    auto makeMetric = [&](const QString& title, QLabel*& valLbl, int r, int c) {
        auto* box = new QFrame(statCard);
        auto* bl = new QVBoxLayout(box);
        bl->setContentsMargins(8, 6, 8, 6);
        bl->setSpacing(2);
        valLbl = new QLabel(QStringLiteral("0"), box);
        valLbl->setStyleSheet("font-size: 20px; font-weight: 700;");
        valLbl->setAlignment(Qt::AlignCenter);
        auto* tl = new QLabel(title, box);
        tl->setProperty("muted", true);
        tl->setAlignment(Qt::AlignCenter);
        bl->addWidget(valLbl);
        bl->addWidget(tl);
        metricGrid->addWidget(box, r, c);
    };
    makeMetric(QStringLiteral("当前连击"), comboValLbl_, 0, 0);
    makeMetric(QStringLiteral("命中率"), accuracyValLbl_, 0, 1);
    makeMetric(QStringLiteral("平均反应"), reactionValLbl_, 1, 0);
    makeMetric(QStringLiteral("累计完成"), countValLbl_, 1, 1);
    statLay->addLayout(metricGrid);
    rightCol->addWidget(statCard, 44);

    auto* weakCard = new QFrame(this);
    weakCard->setProperty("card", true);
    auto* weakLay = new QVBoxLayout(weakCard);
    weakLay->setContentsMargins(16, 12, 16, 12);
    weakLay->setSpacing(8);

    auto* weakHdr = new QLabel(QStringLiteral("薄弱音符强化追踪"), weakCard);
    weakHdr->setProperty("sectionTitle", true);
    weakLay->addWidget(weakHdr);

    weakNotesLbl_ = new QLabel(QStringLiteral("做错或反应较慢的音符会自动提高出题权重，帮你快速攻克短板。"), weakCard);
    weakNotesLbl_->setProperty("muted", true);
    weakNotesLbl_->setWordWrap(true);
    weakLay->addWidget(weakNotesLbl_, 1);

    auto* resetBtn = new QPushButton(QStringLiteral("重置本轮统计"), weakCard);
    resetBtn->setCursor(Qt::PointingHandCursor);
    connect(resetBtn, &QPushButton::clicked, this, &SightReadingPage::resetStats);
    weakLay->addWidget(resetBtn);
    rightCol->addWidget(weakCard, 30);

    auto* optCard = new QFrame(this);
    optCard->setProperty("card", true);
    auto* optLay = new QVBoxLayout(optCard);
    optLay->setContentsMargins(16, 12, 16, 12);
    optLay->setSpacing(10);

    auto* optHdr = new QLabel(QStringLiteral("新手辅助选项"), optCard);
    optHdr->setProperty("sectionTitle", true);
    optLay->addWidget(optHdr);

    auto addRow = [&](const QString& label, bool initVal, ToggleSwitch*& sw) {
        auto* row = new QHBoxLayout();
        auto* lbl = new QLabel(label, optCard);
        sw = new ToggleSwitch(optCard);
        sw->setIsToggled(initVal);
        row->addWidget(lbl);
        row->addStretch();
        row->addWidget(sw);
        optLay->addLayout(row);
    };
    addRow(QStringLiteral("3秒未按自动亮琴键提示"), autoHintEnabled_, autoHintSwitch_);
    addRow(QStringLiteral("识谱显示音名与唱名"), showAnswerHintLabel_, showLabelSwitch_);

    connect(autoHintSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        autoHintEnabled_ = on;
        if (!on) clearHintIfNeeded();
    });
    connect(showLabelSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        showAnswerHintLabel_ = on;
        drillStaff_->setShowTargetLabel(on);
    });

    optLay->addStretch();
    rightCol->addWidget(optCard, 26);

    hbox->addLayout(rightCol, 28);
}

void SightReadingPage::setTheme(UiTheme theme) {
    theme_ = theme;
    if (drillStaff_) drillStaff_->setTheme(theme);
    if (autoHintSwitch_) autoHintSwitch_->setTheme(theme);
    if (showLabelSwitch_) showLabelSwitch_->setTheme(theme);
    refreshStatsUi();
}

void SightReadingPage::setActivePage(bool active) {
    isActivePage_ = active;
    if (!active) {
        rhythmRunning_ = false;
        clearHintIfNeeded();
    } else if (drillMode_ == DrillMode::EarTraining) {
        playCurrentEarPrompt(true);
    } else if (hintShownForQuestion_ && autoHintEnabled_) {
        emit hintNotesChanged(currentQ_.targetNotes);
    }
}

void SightReadingPage::clearHintIfNeeded() {
    if (hintShownForQuestion_) {
        hintShownForQuestion_ = false;
        drillStaff_->setHintActive(false);
        emit hintNotesChanged({});
    }
}

void SightReadingPage::switchDrillMode(DrillMode mode) {
    drillMode_ = mode;
    rhythmRunning_ = false;
    clearHintIfNeeded();
    drillStaff_->setDrillMode(mode);

    for (int i = 0; i < 3; ++i) {
        modeBtns_[i]->setProperty("active", i == static_cast<int>(mode));
        modeBtns_[i]->style()->unpolish(modeBtns_[i]);
        modeBtns_[i]->style()->polish(modeBtns_[i]);
    }

    earRefBtn_->setVisible(mode == DrillMode::EarTraining);
    earReplayBtn_->setVisible(mode == DrillMode::EarTraining);
    rhythmStartBtn_->setVisible(mode == DrillMode::RhythmTap);

    if (mode == DrillMode::SightReading) {
        static const QString kL[5] = {
            QStringLiteral("Lv.1 中央C五音"), QStringLiteral("Lv.2 高音谱表"),
            QStringLiteral("Lv.3 低音谱表"), QStringLiteral("Lv.4 双手大谱表"),
            QStringLiteral("Lv.5 升降与和弦")
        };
        for (int i = 0; i < 5; ++i) { levelBtns_[i]->setText(kL[i]); levelBtns_[i]->show(); }
    } else if (mode == DrillMode::EarTraining) {
        static const QString kL[4] = {
            QStringLiteral("Lv.1 中央C五音"), QStringLiteral("Lv.2 C大调全八度"),
            QStringLiteral("Lv.3 含黑键全音域"), QStringLiteral("Lv.4 听辨大小三和弦")
        };
        for (int i = 0; i < 4; ++i) { levelBtns_[i]->setText(kL[i]); levelBtns_[i]->show(); }
        levelBtns_[4]->hide();
    } else {
        static const QString kL[3] = {
            QStringLiteral("Lv.1 四分与二分"), QStringLiteral("Lv.2 八分音符律动"),
            QStringLiteral("Lv.3 附点与休止符")
        };
        for (int i = 0; i < 3; ++i) { levelBtns_[i]->setText(kL[i]); levelBtns_[i]->show(); }
        levelBtns_[3]->hide();
        levelBtns_[4]->hide();
    }
    selectLevel(0);
}

void SightReadingPage::selectLevel(int levelIndex) {
    int maxLvl = (drillMode_ == DrillMode::SightReading) ? 4 : (drillMode_ == DrillMode::EarTraining ? 3 : 2);
    levelIndex_ = std::clamp(levelIndex, 0, maxLvl);
    for (int i = 0; i < 5; ++i) {
        levelBtns_[i]->setProperty("active", i == levelIndex_);
        levelBtns_[i]->style()->unpolish(levelBtns_[i]);
        levelBtns_[i]->style()->polish(levelBtns_[i]);
    }
    if (drillMode_ == DrillMode::SightReading) {
        static const QString kDescs[5] = {
            QStringLiteral("目标：记住中央 C4 及左右各 5 个核心白键位置（F3–G4），建立五线谱坐标锚点。"),
            QStringLiteral("目标：熟练识别高音谱表（右手 C4–A5）的所有五线与四间，不再数线。"),
            QStringLiteral("目标：攻克新手最易混淆的低音谱表（左手 E2–C4），记住第四线 F3。"),
            QStringLiteral("目标：高音与低音谱表随机切换（G2–G5），训练双手快速看谱切换能力。"),
            QStringLiteral("目标：识别 ♯/♭ 临时升降号，以及常用伴奏三和弦与属七和弦直觉按法。")
        };
        levelDescLbl_->setText(kDescs[levelIndex_]);
    } else if (drillMode_ == DrillMode::EarTraining) {
        static const QString kDescs[4] = {
            QStringLiteral("练耳入门：先听标准中央 C4，再凭相对音高在 C4–G4 中找出听到的白键！"),
            QStringLiteral("练耳进阶：覆盖完整 C4–C5 八度，建立 Do-Re-Mi-Fa-Sol-La-Si 的耳朵直觉。"),
            QStringLiteral("半音听辨：加入全部黑键（C4–C5 十二平均律），精准区分半音与全音距离。"),
            QStringLiteral("和弦听辨：区分明亮的大三和弦（C/F/G）与忧郁的小三和弦（Dm/Em/Am）。")
        };
        levelDescLbl_->setText(kDescs[levelIndex_]);
    } else {
        static const QString kDescs[3] = {
            QStringLiteral("节奏入门：用四分(1拍)和二分(2拍)稳住 84 BPM 内心节拍，点「开始打拍」跟敲任意琴键！"),
            QStringLiteral("节奏进阶：加入流畅的八分音符（半拍）组合，训练均匀平稳的律动感。"),
            QStringLiteral("节奏挑战：结合附点四分音符与休止符——看到休止符千万管住手别敲！")
        };
        levelDescLbl_->setText(kDescs[levelIndex_]);
    }
    nextQuestion();
    refreshStatsUi();
}

void SightReadingPage::playCurrentEarPrompt(bool withRefC4) {
    if (currentQ_.targetNotes.empty()) return;
    std::vector<DemoNoteEvent> evs;
    int offset = 0;
    if (withRefC4 && earPlayRefC4_) {
        evs.push_back({ 60, 76, 0, 420 });
        offset = 560;
    }
    for (int m : currentQ_.targetNotes) {
        evs.push_back({ m, 92, offset, 760 });
    }
    emit audioDemoRequested(evs);
}

void SightReadingPage::generateRhythmPattern() {
    rhythmPattern_.clear();
    rhythmRunning_ = false;
    rhythmBpm_ = (levelIndex_ == 0) ? 84 : 88;

    static const std::vector<std::vector<std::pair<double, bool>>> kLv1 = {
        {{1,false},{1,false},{1,false},{1,false}},
        {{2,false},{1,false},{1,false}},
        {{1,false},{1,false},{2,false}},
        {{2,false},{2,false}},
        {{1,false},{2,false},{1,false}}
    };
    static const std::vector<std::vector<std::pair<double, bool>>> kLv2 = {
        {{1,false},{0.5,false},{0.5,false},{1,false},{1,false}},
        {{0.5,false},{0.5,false},{1,false},{0.5,false},{0.5,false},{1,false}},
        {{1,false},{1,false},{0.5,false},{0.5,false},{1,false}},
        {{0.5,false},{0.5,false},{0.5,false},{0.5,false},{2,false}},
        {{1,false},{0.5,false},{0.5,false},{2,false}}
    };
    static const std::vector<std::vector<std::pair<double, bool>>> kLv3 = {
        {{1.5,false},{0.5,false},{1,false},{1,false}},
        {{1,false},{1,true},{0.5,false},{0.5,false},{1,false}},
        {{1.5,false},{0.5,false},{1,true},{1,false}},
        {{0.5,false},{0.5,false},{1,true},{1.5,false},{0.5,false}},
        {{1,false},{0.5,false},{0.5,false},{1,true},{1,false}}
    };

    const auto& pool = (levelIndex_ == 0) ? kLv1 : (levelIndex_ == 1 ? kLv2 : kLv3);
    size_t idx = std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng_);
    double beat = 0.0;
    for (const auto& item : pool[idx]) {
        rhythmPattern_.push_back({ beat, item.first, item.second, 0, 0 });
        beat += item.first;
    }
    drillStaff_->setRhythmScene(rhythmPattern_, false, 0, 0.0,
                                QStringLiteral("点击上方「▶ 开始打拍」，听完 4 拍预备拍后按节拍敲任意琴键"), 0);
}

void SightReadingPage::startRhythmAttempt() {
    if (rhythmPattern_.empty()) generateRhythmPattern();
    for (auto& ev : rhythmPattern_) { ev.hitState = 0; ev.offsetMs = 0; }
    rhythmRunning_ = true;
    rhythmCountInLeft_ = 4;
    rhythmCountInTimer_ = 0.0;
    rhythmCurBeat_ = 0.0;
    rhythmLastClickBeat_ = -1;
    rhythmExtraTaps_ = 0;
    emit rhythmClickRequested(true);
    drillStaff_->setRhythmScene(rhythmPattern_, true, rhythmCountInLeft_, 0.0,
                                QStringLiteral("听预备拍准备：4 · 3 · 2 · 1…"), 0);
}

void SightReadingPage::nextQuestion() {
    clearHintIfNeeded();
    waitingAdvance_ = false;
    advanceTimerSec_ = 0.0f;
    questionElapsedSec_ = 0.0f;
    currentQuestionHadMistake_ = false;
    wrongPressedNotes_.clear();

    if (drillMode_ == DrillMode::RhythmTap) {
        generateRhythmPattern();
        return;
    }

    SightReadingQuestion q{};

    auto pickWeightedSingle = [&](const std::vector<int>& pool) -> int {
        std::vector<double> weights;
        weights.reserve(pool.size());
        for (int m : pool) {
            double w = 1.0;
            auto it = noteStats_.find(m);
            if (it != noteStats_.end() && it->second.attempts > 0) {
                double missRate = static_cast<double>(it->second.misses) / it->second.attempts;
                double avgMs = it->second.totalReactionMs / it->second.attempts;
                double slowBonus = std::clamp((avgMs - 1200.0) / 2000.0, 0.0, 1.5);
                w = std::clamp(0.75 + missRate * 3.0 + slowBonus, 0.6, 4.5);
            }
            if (lastQuestionNotes_.size() == 1 && lastQuestionNotes_[0] == m && pool.size() > 1) w *= 0.02;
            weights.push_back(w);
        }
        std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
        return pool[dist(rng_)];
    };

    auto collectWhiteKeys = [](int low, int high) {
        std::vector<int> v;
        for (int m = low; m <= high; ++m) if (!MusicTheory::isBlackKey(m)) v.push_back(m);
        return v;
    };

    if (drillMode_ == DrillMode::EarTraining) {
        if (levelIndex_ == 0) {
            q.targetNotes = { pickWeightedSingle({60, 62, 64, 65, 67}) };
        } else if (levelIndex_ == 1) {
            q.targetNotes = { pickWeightedSingle(collectWhiteKeys(60, 72)) };
        } else if (levelIndex_ == 2) {
            std::vector<int> chromatic;
            for (int m = 60; m <= 72; ++m) chromatic.push_back(m);
            q.targetNotes = { pickWeightedSingle(chromatic) };
        } else {
            struct ChordItem { std::vector<int> notes; QString label; };
            static const std::vector<ChordItem> kChords = {
                {{60, 64, 67}, QStringLiteral("C 大三和弦")},
                {{62, 65, 69}, QStringLiteral("Dm 小三和弦")},
                {{64, 67, 71}, QStringLiteral("Em 小三和弦")},
                {{65, 69, 72}, QStringLiteral("F 大三和弦")},
                {{67, 71, 74}, QStringLiteral("G 大三和弦")},
                {{57, 60, 64}, QStringLiteral("Am 小三和弦")}
            };
            size_t idx = std::uniform_int_distribution<size_t>(0, kChords.size() - 1)(rng_);
            if (kChords[idx].notes == lastQuestionNotes_) idx = (idx + 1) % kChords.size();
            q.targetNotes = kChords[idx].notes;
            q.chordLabel = kChords[idx].label;
        }
        currentQ_ = q;
        lastQuestionNotes_ = q.targetNotes;
        drillStaff_->setQuestion(currentQ_, levelIndex_);
        if (isActivePage_) playCurrentEarPrompt(true);
        return;
    }

    // SightReading Mode (Lv.1 .. Lv.5)
    if (levelIndex_ == 0) {
        std::vector<int> pool = { 53, 55, 57, 59, 60, 62, 64, 65, 67 };
        int note = pickWeightedSingle(pool);
        q.targetNotes = { note };
        q.forceBassClef = (note == 60) ? (std::uniform_int_distribution<int>(0, 1)(rng_) == 1) : (note < 60);
    } else if (levelIndex_ == 1) {
        q.targetNotes = { pickWeightedSingle(collectWhiteKeys(60, 81)) };
    } else if (levelIndex_ == 2) {
        int note = pickWeightedSingle(collectWhiteKeys(40, 60));
        q.targetNotes = { note };
        q.forceBassClef = true;
    } else if (levelIndex_ == 3) {
        int note = pickWeightedSingle(collectWhiteKeys(43, 79));
        q.targetNotes = { note };
        q.forceBassClef = (note == 60) ? (std::uniform_int_distribution<int>(0, 1)(rng_) == 1) : (note < 60);
    } else {
        bool doChord = (std::uniform_int_distribution<int>(0, 99)(rng_) < 45);
        if (doChord) {
            struct ChordItem { std::vector<int> notes; QString label; };
            static const std::vector<ChordItem> kChords = {
                {{60, 64, 67}, QStringLiteral("C 大三和弦 (C-E-G)")},
                {{62, 65, 69}, QStringLiteral("Dm 小三和弦 (D-F-A)")},
                {{64, 67, 71}, QStringLiteral("Em 小三和弦 (E-G-B)")},
                {{65, 69, 72}, QStringLiteral("F 大三和弦 (F-A-C)")},
                {{67, 71, 74}, QStringLiteral("G 大三和弦 (G-B-D)")},
                {{57, 60, 64}, QStringLiteral("Am 小三和弦 (A-C-E)")},
                {{55, 59, 62, 65}, QStringLiteral("G7 属七和弦 (G-B-D-F)")},
                {{48, 52, 55}, QStringLiteral("左手 C 大三和弦 (C3-E3-G3)")},
                {{53, 57, 60}, QStringLiteral("左手 F 大三和弦 (F3-A3-C4)")}
            };
            size_t idx = std::uniform_int_distribution<size_t>(0, kChords.size() - 1)(rng_);
            if (kChords[idx].notes == lastQuestionNotes_) idx = (idx + 1) % kChords.size();
            q.targetNotes = kChords[idx].notes;
            q.chordLabel = kChords[idx].label;
            q.forceBassClef = (q.targetNotes.back() <= 60);
        } else {
            std::vector<int> pool;
            for (int m = 48; m <= 75; ++m) if (MusicTheory::isBlackKey(m)) pool.push_back(m);
            int note = pickWeightedSingle(pool);
            q.targetNotes = { note };
            q.preferFlats = (std::uniform_int_distribution<int>(0, 1)(rng_) == 1);
            q.forceBassClef = (note < 60);
        }
    }

    currentQ_ = q;
    lastQuestionNotes_ = q.targetNotes;
    drillStaff_->setQuestion(currentQ_, levelIndex_);
}

void SightReadingPage::onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt) {
    if (!isActivePage_) {
        for (int m = 21; m <= 108; ++m) prevPressed_[m] = keys[m].pressed;
        return;
    }

    drillStaff_->tick(dt);

    // --- Rhythm Tap Mode Engine ---
    if (drillMode_ == DrillMode::RhythmTap) {
        bool anyTap = false;
        for (int m = 21; m <= 108; ++m) {
            bool down = keys[m].pressed && !keys[m].fromPlayback;
            if (down && !prevPressed_[m]) anyTap = true;
            prevPressed_[m] = down;
        }
        if (!rhythmRunning_) return;

        double beatSec = 60.0 / static_cast<double>(rhythmBpm_);
        if (rhythmCountInLeft_ > 0) {
            rhythmCountInTimer_ += dt;
            if (rhythmCountInTimer_ >= beatSec) {
                rhythmCountInTimer_ -= beatSec;
                rhythmCountInLeft_--;
                if (rhythmCountInLeft_ > 0) {
                    emit rhythmClickRequested(false);
                } else {
                    emit rhythmClickRequested(true);
                    rhythmLastClickBeat_ = 0;
                }
            }
            drillStaff_->setRhythmScene(rhythmPattern_, true, rhythmCountInLeft_, 0.0,
                                        rhythmCountInLeft_ > 0 ? QStringLiteral("听预备拍准备…") : QStringLiteral("开始敲击节奏！"), 0);
            return;
        }

        rhythmCurBeat_ += dt / beatSec;
        int curIntBeat = static_cast<int>(std::floor(rhythmCurBeat_));
        if (curIntBeat > rhythmLastClickBeat_ && curIntBeat < 4) {
            rhythmLastClickBeat_ = curIntBeat;
            emit rhythmClickRequested(curIntBeat == 0);
        }

        if (anyTap) {
            double bestDist = 1e9;
            int bestIdx = -1;
            for (size_t i = 0; i < rhythmPattern_.size(); ++i) {
                if (rhythmPattern_[i].isRest || rhythmPattern_[i].hitState != 0) continue;
                double d = std::fabs(rhythmCurBeat_ - rhythmPattern_[i].startBeat);
                if (d < bestDist && d <= 0.28) {
                    bestDist = d;
                    bestIdx = static_cast<int>(i);
                }
            }
            if (bestIdx >= 0) {
                double diffSec = (rhythmCurBeat_ - rhythmPattern_[bestIdx].startBeat) * beatSec;
                int ms = static_cast<int>(std::round(diffSec * 1000.0));
                rhythmPattern_[bestIdx].offsetMs = ms;
                rhythmPattern_[bestIdx].hitState = (std::abs(ms) <= 55) ? 1 : 2;
            } else {
                rhythmExtraTaps_++;
            }
        }

        // Mark passed unhit notes as missed
        for (auto& ev : rhythmPattern_) {
            if (!ev.isRest && ev.hitState == 0 && rhythmCurBeat_ > ev.startBeat + 0.30) {
                ev.hitState = -1;
            }
        }

        if (rhythmCurBeat_ >= 4.25) {
            rhythmRunning_ = false;
            int totalNotes = 0, hits = 0, sumAbsMs = 0;
            for (const auto& ev : rhythmPattern_) {
                if (ev.isRest) continue;
                totalNotes++;
                if (ev.hitState == 1 || ev.hitState == 2) {
                    hits++;
                    sumAbsMs += std::abs(ev.offsetMs);
                }
            }
            int score = (totalNotes > 0) ? std::max(0, static_cast<int>(std::round(100.0 * hits / (totalNotes + rhythmExtraTaps_)))) : 100;
            int avgMs = (hits > 0) ? (sumAbsMs / hits) : 0;
            totalCompleted_++;
            if (score >= 85) { totalFirstTryCorrect_++; currentCombo_++; } else { currentCombo_ = 0; }
            totalSuccessReactionMs_ += avgMs;
            refreshStatsUi();
            drillStaff_->setRhythmScene(
                rhythmPattern_, false, 0, 4.0,
                QStringLiteral("本小节节奏得分 %1% · 平均误差 %2ms%3")
                    .arg(score).arg(avgMs)
                    .arg(rhythmExtraTaps_ > 0 ? QStringLiteral("（多敲 %1 次）").arg(rhythmExtraTaps_) : QString()),
                score >= 80 ? 1 : -1);
        } else {
            drillStaff_->setRhythmScene(rhythmPattern_, true, 0, rhythmCurBeat_, QString(), 0);
        }
        return;
    }

    // --- SightReading & EarTraining Mode Engine ---
    if (waitingAdvance_) {
        advanceTimerSec_ -= dt;
        for (int m = 21; m <= 108; ++m) prevPressed_[m] = keys[m].pressed;
        if (advanceTimerSec_ <= 0.0f) nextQuestion();
        return;
    }

    questionElapsedSec_ += dt;
    if (drillMode_ == DrillMode::SightReading && autoHintEnabled_ && !hintShownForQuestion_ && questionElapsedSec_ >= 3.0f) {
        hintShownForQuestion_ = true;
        drillStaff_->setHintActive(true);
        emit hintNotesChanged(currentQ_.targetNotes);
    }

    if (currentQ_.targetNotes.size() == 1) {
        for (int m = 21; m <= 108; ++m) {
            bool isDown = keys[m].pressed && !keys[m].fromPlayback;
            if (isDown && !prevPressed_[m]) {
                evaluateSinglePress(m);
                break;
            }
        }
    } else {
        evaluateChordState(keys);
    }

    for (int m = 21; m <= 108; ++m) {
        prevPressed_[m] = keys[m].pressed && !keys[m].fromPlayback;
    }
}

void SightReadingPage::evaluateSinglePress(int pressedNote) {
    int target = currentQ_.targetNotes[0];
    if (pressedNote == target) recordSuccess();
    else recordMistake(pressedNote);
}

void SightReadingPage::evaluateChordState(const std::array<KeyVisualState, 128>& keys) {
    for (int m = 21; m <= 108; ++m) {
        bool isDown = keys[m].pressed && !keys[m].fromPlayback;
        if (isDown && !prevPressed_[m]) {
            bool inTarget = std::find(currentQ_.targetNotes.begin(), currentQ_.targetNotes.end(), m)
                            != currentQ_.targetNotes.end();
            if (!inTarget) {
                recordMistake(m);
                return;
            }
        }
    }
    bool allHeld = true;
    for (int t : currentQ_.targetNotes) {
        if (!(keys[t].pressed && !keys[t].fromPlayback)) { allHeld = false; break; }
    }
    if (allHeld) recordSuccess();
}

void SightReadingPage::recordSuccess() {
    clearHintIfNeeded();
    double reactMs = std::clamp(questionElapsedSec_ * 1000.0, 80.0, 15000.0);

    totalCompleted_++;
    totalSuccessReactionMs_ += reactMs;
    if (!currentQuestionHadMistake_) {
        totalFirstTryCorrect_++;
        currentCombo_++;
        bestCombo_ = std::max(bestCombo_, currentCombo_);
    } else {
        currentCombo_ = 0;
    }

    for (int m : currentQ_.targetNotes) {
        auto& st = noteStats_[m];
        st.attempts++;
        st.totalReactionMs += reactMs;
    }

    QString okMsg;
    if (currentQ_.targetNotes.size() == 1) {
        NoteInfo ni = MusicTheory::getNoteInfo(currentQ_.targetNotes[0], currentQ_.preferFlats);
        okMsg = QStringLiteral("✓ 正确！%1 (%2) · %3 秒")
                    .arg(QString::fromStdWString(currentQ_.preferFlats ? ni.nameFlat : ni.nameSharp))
                    .arg(QString::fromStdWString(ni.solfege))
                    .arg(reactMs / 1000.0, 0, 'f', 2);
    } else {
        okMsg = QStringLiteral("✓ 和弦完整命中！%1 · %2 秒")
                    .arg(currentQ_.chordLabel)
                    .arg(reactMs / 1000.0, 0, 'f', 2);
    }
    drillStaff_->showSuccess(okMsg);
    refreshStatsUi();

    waitingAdvance_ = true;
    advanceTimerSec_ = (drillMode_ == DrillMode::EarTraining) ? 0.65f : 0.34f;
}

void SightReadingPage::recordMistake(int wrongNote) {
    currentQuestionHadMistake_ = true;
    currentCombo_ = 0;

    for (int m : currentQ_.targetNotes) {
        auto& st = noteStats_[m];
        st.attempts++;
        st.misses++;
        emit noteMistakeRecorded(m);
    }

    NoteInfo wInfo = MusicTheory::getNoteInfo(wrongNote, currentQ_.preferFlats);
    QString wName = QString::fromStdWString(currentQ_.preferFlats ? wInfo.nameFlat : wInfo.nameSharp);

    QString dirHint;
    if (currentQ_.targetNotes.size() == 1) {
        int diff = wrongNote - currentQ_.targetNotes[0];
        if (diff > 0) dirHint = QStringLiteral("偏高了 %1 个半音，往左找").arg(diff);
        else          dirHint = QStringLiteral("偏低了 %1 个半音，往右找").arg(-diff);
    } else {
        dirHint = QStringLiteral("不在目标和弦内，再听/看一遍试试");
    }

    wrongPressedNotes_ = { wrongNote };
    drillStaff_->showWrong(wrongPressedNotes_,
                           QStringLiteral("按下了 %1 — %2").arg(wName, dirHint));
    refreshStatsUi();
}

void SightReadingPage::resetStats() {
    totalCompleted_ = 0;
    totalFirstTryCorrect_ = 0;
    currentCombo_ = 0;
    bestCombo_ = 0;
    totalSuccessReactionMs_ = 0.0;
    noteStats_.clear();
    refreshStatsUi();
}

void SightReadingPage::refreshStatsUi() {
    const auto pal = getPalette(theme_);
    comboValLbl_->setText(QString::number(currentCombo_));
    comboValLbl_->setStyleSheet(QString("font-size: 20px; font-weight: 700; color: %1;").arg(pal.accentBrass.name()));

    int acc = (totalCompleted_ > 0)
        ? static_cast<int>(std::round(100.0 * totalFirstTryCorrect_ / totalCompleted_))
        : 100;
    accuracyValLbl_->setText(totalCompleted_ > 0 ? QString("%1%").arg(acc) : QStringLiteral("—"));
    accuracyValLbl_->setStyleSheet(QString("font-size: 20px; font-weight: 700; color: %1;")
        .arg((acc >= 85 ? pal.statusOnline : pal.textPrimary).name()));

    if (totalCompleted_ > 0) {
        double avgVal = totalSuccessReactionMs_ / totalCompleted_;
        if (drillMode_ == DrillMode::RhythmTap) {
            reactionValLbl_->setText(QString("%1ms").arg(static_cast<int>(std::round(avgVal))));
        } else {
            reactionValLbl_->setText(QString("%1s").arg(avgVal / 1000.0, 0, 'f', 2));
        }
    } else {
        reactionValLbl_->setText(QStringLiteral("—"));
    }
    reactionValLbl_->setStyleSheet(QString("font-size: 20px; font-weight: 700; color: %1;").arg(pal.textPrimary.name()));

    countValLbl_->setText(QString::number(totalCompleted_));
    countValLbl_->setStyleSheet(QString("font-size: 20px; font-weight: 700; color: %1;").arg(pal.handLeft.name()));

    struct WeakEntry { int midi; int misses; double score; };
    std::vector<WeakEntry> list;
    for (const auto& [m, st] : noteStats_) {
        if (st.misses > 0 || (st.attempts > 0 && st.totalReactionMs / st.attempts > 2500.0)) {
            double avgMs = st.totalReactionMs / std::max(1, st.attempts);
            list.push_back({ m, st.misses, st.misses * 1000.0 + avgMs });
        }
    }
    std::sort(list.begin(), list.end(), [](const WeakEntry& a, const WeakEntry& b) { return a.score > b.score; });

    if (list.empty()) {
        weakNotesLbl_->setText(QStringLiteral("暂无薄弱音符。继续保持，做错或反应慢的音会自动提高强化出题概率！"));
    } else {
        QStringList lines;
        int n = std::min<int>(3, static_cast<int>(list.size()));
        for (int i = 0; i < n; ++i) {
            NoteInfo ni = MusicTheory::getNoteInfo(list[i].midi, false);
            lines << QStringLiteral("• %1 (%2) — 错 %3 次，已自动加权强化")
                         .arg(QString::fromStdWString(ni.nameSharp))
                         .arg(QString::fromStdWString(ni.solfege))
                         .arg(list[i].misses);
        }
        weakNotesLbl_->setText(lines.join("\n"));
    }
}

} // namespace piano::qtui
