#include "grand_staff_widget.h"
#include "music_font.h"

#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <vector>

namespace piano::qtui {

namespace {
constexpr float kPi = 3.14159265358979323846f;
}

GrandStaffWidget::GrandStaffWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(240);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
}

void GrandStaffWidget::setTheme(UiTheme theme) { theme_ = theme; update(); }
void GrandStaffWidget::setShowNoteLabels(bool show) { showNoteLabels_ = show; update(); }
void GrandStaffWidget::setShowSolfege(bool show) { showSolfege_ = show; update(); }
void GrandStaffWidget::setAnimationsEnabled(bool enabled) { animationsEnabled_ = enabled; update(); }
void GrandStaffWidget::setSelectedScaleIndex(int idx) { selectedScaleIndex_ = idx; update(); }

void GrandStaffWidget::updateLiveState(const std::array<KeyVisualState, 128>& keys,
                                       const MetronomeState& metro,
                                       float dt) {
    metro_ = metro;
    float rise = 1.0f - std::exp(-dt * 42.0f);
    float fade = 1.0f - std::exp(-dt * 9.5f);
    float popDecay = std::exp(-dt * 14.0f);

    for (int m = 21; m <= 108; ++m) {
        const auto& kv = keys[m];
        auto& na = anims_[m];
        bool active = kv.pressed || kv.sustained;

        if (kv.pressed && !na.wasPressed) {
            na.pop = animationsEnabled_ ? 1.0f : 0.0f;
            na.lastPlayback = kv.fromPlayback;
        }
        if (kv.pressed) na.lastPlayback = kv.fromPlayback;
        na.wasPressed = kv.pressed;

        float target = kv.pressed ? 1.0f : (kv.sustained ? 0.62f : 0.0f);
        if (animationsEnabled_) {
            na.alpha += (target - na.alpha) * (active ? rise : fade);
            if (na.alpha < 0.005f) na.alpha = 0.0f;
            na.pop *= popDecay;
            if (na.pop < 0.004f) na.pop = 0.0f;
        } else {
            na.alpha = target;
            na.pop = 0.0f;
        }
    }
    update();
}

void GrandStaffWidget::drawTrebleClef(QPainter& p, float x, float gLineY, float stepH, const QColor& col) {
    if (MusicFont::isLoaded()) {
        p.setFont(MusicFont::fontForStaff(stepH));
        p.setPen(col);
        p.drawText(QPointF(x - stepH * 1.9f, gLineY), MusicFont::gClef());
        return;
    }
    float s = stepH;
    QPainterPath path;
    path.moveTo(x + s * 0.4f, gLineY + s * 0.2f);
    path.cubicTo(x - s * 1.4f, gLineY - s * 1.8f, x + s * 2.2f, gLineY - s * 2.2f, x + s * 1.8f, gLineY + s * 0.5f);
    path.cubicTo(x + s * 1.5f, gLineY + s * 2.4f, x - s * 2.3f, gLineY + s * 2.3f, x - s * 2.0f, gLineY - s * 0.8f);
    path.cubicTo(x - s * 1.7f, gLineY - s * 3.8f, x + s * 1.8f, gLineY - s * 6.5f, x + s * 0.6f, gLineY - s * 8.6f);
    path.cubicTo(x - s * 0.6f, gLineY - s * 9.8f, x - s * 1.3f, gLineY - s * 6.5f, x + s * 0.2f, gLineY + s * 3.8f);
    path.cubicTo(x + s * 0.4f, gLineY + s * 5.2f, x - s * 1.4f, gLineY + s * 5.5f, x - s * 1.3f, gLineY + s * 4.1f);

    QPen pen(col, std::max(2.1f, s * 0.25f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);

    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawEllipse(QPointF(x - s * 1.15f, gLineY + s * 4.2f), s * 0.44f, s * 0.44f);
}

void GrandStaffWidget::drawBassClef(QPainter& p, float x, float fLineY, float stepH, const QColor& col) {
    if (MusicFont::isLoaded()) {
        p.setFont(MusicFont::fontForStaff(stepH));
        p.setPen(col);
        p.drawText(QPointF(x - stepH * 1.9f, fLineY), MusicFont::fClef());
        return;
    }
    float s = stepH;
    QPainterPath path;
    path.moveTo(x - s * 1.1f, fLineY + s * 0.2f);
    path.cubicTo(x - s * 1.6f, fLineY - s * 2.6f, x + s * 2.2f, fLineY - s * 2.6f, x + s * 1.9f, fLineY + s * 0.6f);
    path.cubicTo(x + s * 1.6f, fLineY + s * 3.4f, x - s * 0.4f, fLineY + s * 4.8f, x - s * 1.8f, fLineY + s * 5.6f);

    QPen pen(col, std::max(2.4f, s * 0.29f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);

    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawEllipse(QPointF(x - s * 0.9f, fLineY + s * 0.1f), s * 0.62f, s * 0.62f);
    p.drawEllipse(QPointF(x + s * 2.9f, fLineY - s * 0.95f), s * 0.40f, s * 0.40f);
    p.drawEllipse(QPointF(x + s * 2.9f, fLineY + s * 0.95f), s * 0.40f, s * 0.40f);
}

void GrandStaffWidget::drawPendulum(QPainter& p, const QRectF& box, const DesignPalette& pal) {
    float cx = static_cast<float>(box.center().x());
    float pivotY = static_cast<float>(box.bottom()) - 5.0f;
    float armLen = static_cast<float>(box.height()) - 10.0f;

    QColor tickCol = pal.borderHairline;
    p.setPen(QPen(tickCol, 1.2));
    for (int i = -2; i <= 2; ++i) {
        float a = (static_cast<float>(i) * 16.0f) * (kPi / 180.0f);
        p.drawLine(QPointF(cx + std::sin(a) * (armLen - 4.0f), pivotY - std::cos(a) * (armLen - 4.0f)),
                   QPointF(cx + std::sin(a) * (armLen + 2.0f), pivotY - std::cos(a) * (armLen + 2.0f)));
    }

    float angleRad = 0.0f;
    if (metro_.enabled) {
        float dir = (metro_.totalBeats % 2 == 0) ? 1.0f : -1.0f;
        float swing = std::cos(kPi * metro_.beatPhase);
        angleRad = dir * swing * (32.0f * kPi / 180.0f);
    }

    float tipX = cx + std::sin(angleRad) * armLen;
    float tipY = pivotY - std::cos(angleRad) * armLen;
    float bobX = cx + std::sin(angleRad) * (armLen * 0.68f);
    float bobY = pivotY - std::cos(angleRad) * (armLen * 0.68f);

    QColor rodCol = (metro_.currentBeat == 0 && metro_.beatFlash > 0.15f) ? pal.accentBrass : pal.textSecondary;
    p.setPen(QPen(rodCol, 2.0, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(cx, pivotY), QPointF(tipX, tipY));

    float bobR = 4.2f + (metro_.enabled ? 1.6f * metro_.beatFlash : 0.0f);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.accentBrass);
    p.drawEllipse(QPointF(bobX, bobY), bobR, bobR);

    p.setBrush(pal.textMuted);
    p.drawEllipse(QPointF(cx, pivotY), 2.8f, 2.8f);
}

void GrandStaffWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const DesignPalette pal = getPalette(theme_);
    QRectF cardRect = rect().adjusted(1, 1, -1, -1);

    // Refined Obsidian / Archival Paper card
    p.setPen(QPen(pal.borderHairline, 1.0));
    p.setBrush(pal.staffBg);
    p.drawRoundedRect(cardRect, 12.0, 12.0);

    // Subtle header inside card
    QFont headerFont("Microsoft YaHei UI", 9, QFont::DemiBold);
    p.setFont(headerFont);
    p.setPen(pal.textSecondary);
    p.drawText(QRectF(cardRect.left() + 20, cardRect.top() + 12, cardRect.width() - 220, 22),
               Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("实时五线谱大谱表 · 左手石板蓝 / 右手香槟金"));

    // Animated Metronome Pendulum + Beat Dots when active
    if (metro_.enabled) {
        QRectF pendBox(cardRect.right() - 68, cardRect.top() + 6, 52, 44);
        drawPendulum(p, pendBox, pal);

        int bpb = std::max(1, metro_.beatsPerBar);
        float gap = 16.0f;
        float startX = static_cast<float>(pendBox.left()) - 18.0f - (bpb - 1) * gap;
        float dotY = static_cast<float>(cardRect.top()) + 24.0f;
        for (int b = 0; b < bpb; ++b) {
            bool isCur = (b == metro_.currentBeat);
            QColor col = isCur ? ((b == 0 && metro_.accentFirst) ? pal.accentBrass : pal.handLeft) : pal.borderHairline;
            if (animationsEnabled_ && isCur && metro_.beatFlash > 0.05f) {
                QColor ring = col;
                ring.setAlphaF(metro_.beatFlash * 0.45f);
                p.setPen(QPen(ring, 1.5));
                p.setBrush(Qt::NoBrush);
                float rr = 5.0f + (1.0f - metro_.beatFlash) * 8.5f;
                p.drawEllipse(QPointF(startX + b * gap, dotY), rr, rr);
            }
            float r = isCur ? (4.8f + 1.5f * metro_.beatFlash) : 3.6f;
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawEllipse(QPointF(startX + b * gap, dotY), r, r);
        }
    }

    float innerTop = static_cast<float>(cardRect.top()) + 54.0f;
    float innerBot = static_cast<float>(cardRect.bottom()) - 24.0f;
    float innerH = std::max(140.0f, innerBot - innerTop);

    float stepH = std::clamp(innerH / 28.0f, 5.5f, 11.5f);
    float lineGap = stepH * 2.0f;
    float midY = (innerTop + innerBot) * 0.5f;
    float trebleE4Y = midY - stepH * 2.6f;
    float bassA3Y   = midY + stepH * 2.6f;

    float staffLeft  = static_cast<float>(cardRect.left()) + 40.0f;
    float staffRight = static_cast<float>(cardRect.right()) - 32.0f;

    // 5 Treble + 5 Bass lines
    p.setPen(QPen(pal.staffLine, 1.2));
    for (int i = 0; i < 5; ++i) {
        float ly = trebleE4Y - i * lineGap;
        p.drawLine(QPointF(staffLeft, ly), QPointF(staffRight, ly));
    }
    for (int i = 0; i < 5; ++i) {
        float ly = bassA3Y + i * lineGap;
        p.drawLine(QPointF(staffLeft, ly), QPointF(staffRight, ly));
    }

    float topLineY = trebleE4Y - 4.0f * lineGap;
    float botLineY = bassA3Y + 4.0f * lineGap;
    p.setPen(QPen(pal.staffLine, 2.0));
    p.drawLine(QPointF(staffLeft, topLineY), QPointF(staffLeft, botLineY));
    p.setPen(QPen(pal.staffLine, 1.4));
    p.drawLine(QPointF(staffRight, topLineY), QPointF(staffRight, botLineY));

    // Restrained champagne-gold Middle C dashed anchor line
    QColor guideCol = pal.middleC;
    guideCol.setAlphaF(0.28);
    QPen dashPen(guideCol, 1.0, Qt::DashLine);
    p.setPen(dashPen);
    p.drawLine(QPointF(staffLeft + 74.0f, midY), QPointF(staffRight - 56.0f, midY));

    QFont tinyFont("Microsoft YaHei UI", 8, QFont::DemiBold);
    p.setFont(tinyFont);
    p.setPen(pal.middleC);
    p.drawText(QRectF(staffRight - 54.0f, midY - 11.0f, 50.0f, 22.0f),
               Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("中央 C4"));

    // Draw Vector Clefs
    drawTrebleClef(p, staffLeft + 34.0f, trebleE4Y - lineGap, stepH, pal.staffClef);
    drawBassClef(p, staffLeft + 34.0f, bassA3Y + lineGap, stepH, pal.staffClef);

    bool preferFlats = MusicTheory::getScalePresets()[selectedScaleIndex_].preferFlats;
    struct StaffNote {
        int midi, step, acc;
        bool isTreble, fromPlayback;
        float alpha, pop, y, xOffset;
    };
    std::vector<StaffNote> trebleNotes, bassNotes;

    for (int m = 21; m <= 108; ++m) {
        const auto& na = anims_[m];
        if (na.alpha <= 0.02f) continue;

        StaffNote sn{};
        sn.midi = m;
        sn.step = MusicTheory::getDiatonicStep(m, preferFlats);
        sn.acc  = MusicTheory::getAccidental(m, preferFlats);
        sn.isTreble = (m >= 60);
        sn.fromPlayback = na.lastPlayback;
        sn.alpha = na.alpha;
        sn.pop = na.pop;
        sn.xOffset = 0.0f;
        if (sn.isTreble) {
            sn.y = (sn.step == 28) ? midY : (trebleE4Y - (sn.step - 30) * stepH);
            trebleNotes.push_back(sn);
        } else {
            sn.y = bassA3Y + (26 - sn.step) * stepH;
            bassNotes.push_back(sn);
        }
    }

    auto renderGroup = [&](std::vector<StaffNote>& group, float baseX, bool isTreble) {
        std::sort(group.begin(), group.end(), [](const StaffNote& a, const StaffNote& b) {
            return a.step < b.step;
        });
        float rx = stepH * 1.24f;
        float ry = stepH * 0.90f;
        for (size_t i = 1; i < group.size(); ++i) {
            if (std::abs(group[i].step - group[i - 1].step) <= 1 && group[i - 1].xOffset == 0.0f) {
                group[i].xOffset = rx * 2.05f;
            }
        }

        QFont accFont("Segoe UI Symbol", 13, QFont::Bold);
        for (const auto& sn : group) {
            float nx = baseX + sn.xOffset;
            float ny = sn.y;
            float sc = 1.0f + 0.22f * sn.pop;

            // Ledger lines
            QColor lc = pal.staffLine;
            lc.setAlphaF(sn.alpha);
            p.setPen(QPen(lc, 1.3));
            if (isTreble) {
                if (sn.step <= 28) {
                    for (int s = 28; s >= sn.step; s -= 2) {
                        float ly = (s == 28) ? midY : (trebleE4Y - (s - 30) * stepH);
                        p.drawLine(QPointF(nx - rx * 1.65f, ly), QPointF(nx + rx * 1.65f, ly));
                    }
                } else if (sn.step >= 40) {
                    for (int s = 40; s <= sn.step; s += 2) {
                        float ly = trebleE4Y - (s - 30) * stepH;
                        p.drawLine(QPointF(nx - rx * 1.65f, ly), QPointF(nx + rx * 1.65f, ly));
                    }
                }
            } else {
                if (sn.step >= 28) {
                    for (int s = 28; s <= sn.step; s += 2) {
                        float ly = bassA3Y + (26 - s) * stepH;
                        p.drawLine(QPointF(nx - rx * 1.65f, ly), QPointF(nx + rx * 1.65f, ly));
                    }
                } else if (sn.step <= 16) {
                    for (int s = 16; s >= sn.step; s -= 2) {
                        float ly = bassA3Y + (26 - s) * stepH;
                        p.drawLine(QPointF(nx - rx * 1.65f, ly), QPointF(nx + rx * 1.65f, ly));
                    }
                }
            }

            QColor nc = sn.fromPlayback ? pal.notePlayback : (isTreble ? pal.handRight : pal.handLeft);
            nc.setAlphaF(sn.alpha);

            if (animationsEnabled_ && sn.pop > 0.04f) {
                QColor rc = nc;
                rc.setAlphaF(sn.pop * 0.45f);
                p.setPen(QPen(rc, 1.5));
                p.setBrush(Qt::NoBrush);
                float rr = rx * (1.25f + (1.0f - sn.pop) * 1.3f);
                p.drawEllipse(QPointF(nx, ny), rr, rr * 0.8f);
            }

            if (sn.acc != 0) {
                p.setPen(nc);
                if (MusicFont::isLoaded()) {
                    p.setFont(MusicFont::fontForStaff(stepH));
                    p.drawText(QPointF(nx - rx * 2.5f, ny),
                               sn.acc > 0 ? MusicFont::accSharp() : MusicFont::accFlat());
                } else {
                    p.setFont(accFont);
                    p.drawText(QRectF(nx - rx * 3.1f, ny - 14.0f, rx * 2.1f, 28.0f),
                               Qt::AlignCenter, sn.acc > 0 ? QStringLiteral("♯") : QStringLiteral("♭"));
                }
            }

            p.save();
            p.translate(nx, ny);
            p.rotate(-18.0);
            p.setPen(Qt::NoPen);
            p.setBrush(nc);
            p.drawEllipse(QPointF(0, 0), rx * sc, ry * sc);
            p.restore();

            if (showNoteLabels_) {
                NoteInfo ni = MusicTheory::getNoteInfo(sn.midi, preferFlats);
                QString lbl = QString::fromStdWString(preferFlats ? ni.nameFlat : ni.nameSharp);
                if (showSolfege_) lbl += " " + QString::fromStdWString(ni.solfege);
                p.setFont(tinyFont);
                p.setPen(nc);
                p.drawText(QRectF(nx + rx + 9.0f, ny - 10.0f, 92.0f, 20.0f),
                           Qt::AlignLeft | Qt::AlignVCenter, lbl);
            }
        }
    };

    float centerX = staffLeft + (staffRight - staffLeft) * 0.44f;
    renderGroup(bassNotes, centerX - 28.0f, false);
    renderGroup(trebleNotes, centerX + 28.0f, true);

    if (trebleNotes.empty() && bassNotes.empty()) {
        p.setFont(QFont("Microsoft YaHei UI", 9));
        p.setPen(pal.textMuted);
        p.drawText(QRectF(staffLeft + 70.0f, cardRect.bottom() - 34.0f, staffRight - staffLeft - 80.0f, 22.0f),
                   Qt::AlignCenter, QStringLiteral("弹下电钢琴 / MIDI 键盘或点击下方琴键，实时在此呈现五线谱位置"));
    }
}

} // namespace piano::qtui
