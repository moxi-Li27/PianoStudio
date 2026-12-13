#include "theory_guide_page.h"
#include "music_theory.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace piano::qtui {

// ============================================================================
// Live MIDI Velocity Dynamics Gauge (pp - p - mp - mf - f - ff)
// ============================================================================
class LiveDynamicGaugeWidget : public QWidget {
public:
    explicit LiveDynamicGaugeWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedHeight(86);
    }

    void setTheme(UiTheme t) { theme_ = t; update(); }

    void onVelocity(int midiNote, int velocity) {
        lastNote_ = midiNote;
        lastVelocity_ = std::clamp(velocity, 0, 127);
        targetLevel_ = static_cast<float>(lastVelocity_) / 127.0f;
        displayLevel_ = std::max(displayLevel_, targetLevel_);
        holdSec_ = 1.6f;
        update();
    }

    void tick(float dt) {
        if (holdSec_ > 0.0f) {
            holdSec_ -= dt;
        } else if (displayLevel_ > 0.002f) {
            displayLevel_ *= std::exp(-dt * 2.5f);
            if (displayLevel_ < 0.004f) displayLevel_ = 0.0f;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const auto pal = getPalette(theme_);
        QRectF r = rect().adjusted(1, 1, -1, -1);

        p.setPen(QPen(pal.borderHairline, 1.0));
        p.setBrush(pal.bgElevated);
        p.drawRoundedRect(r, 10.0, 10.0);

        // Header line
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.accentBrass);
        p.drawText(QRectF(r.left() + 16, r.top() + 8, 240, 20),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("真琴力度实测仪（按下任意琴键感受力度分层）"));

        // Current velocity readout on the right
        QString dynName = QStringLiteral("等待按键…");
        int activeIdx = -1;
        if (lastVelocity_ > 0 && displayLevel_ > 0.02f) {
            if (lastVelocity_ <= 30)      { activeIdx = 0; dynName = QStringLiteral("pp 很弱"); }
            else if (lastVelocity_ <= 52) { activeIdx = 1; dynName = QStringLiteral("p 弱"); }
            else if (lastVelocity_ <= 72) { activeIdx = 2; dynName = QStringLiteral("mp 中弱"); }
            else if (lastVelocity_ <= 92) { activeIdx = 3; dynName = QStringLiteral("mf 中强"); }
            else if (lastVelocity_ <= 112){ activeIdx = 4; dynName = QStringLiteral("f 强"); }
            else                          { activeIdx = 5; dynName = QStringLiteral("ff 很强"); }
            NoteInfo ni = MusicTheory::getNoteInfo(lastNote_, false);
            dynName = QStringLiteral("%1  ·  力度 %2 / 127  (%3)")
                          .arg(dynName)
                          .arg(lastVelocity_)
                          .arg(QString::fromStdWString(ni.nameSharp));
        }

        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::Bold));
        p.setPen(activeIdx >= 0 ? pal.textPrimary : pal.textMuted);
        p.drawText(QRectF(r.left() + 260, r.top() + 8, r.width() - 276, 20),
                   Qt::AlignRight | Qt::AlignVCenter, dynName);

        // 6 Dynamic segments: pp, p, mp, mf, f, ff
        static const QString kMarks[6] = { "pp", "p", "mp", "mf", "f", "ff" };
        static const QString kCns[6]   = {
            QStringLiteral("很弱"), QStringLiteral("弱"), QStringLiteral("中弱"),
            QStringLiteral("中强"), QStringLiteral("强"), QStringLiteral("很强")
        };

        float segGap = 8.0f;
        float leftPad = 16.0f;
        float totalW = static_cast<float>(r.width()) - leftPad * 2.0f - segGap * 5.0f;
        float segW = totalW / 6.0f;
        float segY = static_cast<float>(r.top()) + 34.0f;
        float segH = 40.0f;

        for (int i = 0; i < 6; ++i) {
            QRectF sr(r.left() + leftPad + i * (segW + segGap), segY, segW, segH);
            bool lit = (activeIdx >= 0 && i <= activeIdx);
            bool isExact = (i == activeIdx);

            QColor bg = pal.bgControl;
            QColor bd = pal.borderHairline;
            QColor tx = pal.textSecondary;
            if (isExact) {
                bg = pal.accentBrass;
                bd = pal.accentBrass;
                tx = (theme_ == UiTheme::ObsidianDark) ? QColor("#11100E") : QColor("#FFFDFA");
            } else if (lit) {
                bg = pal.accentBrassSoft;
                bd = pal.accentBrass;
                tx = pal.accentBrass;
            }

            p.setPen(QPen(bd, isExact ? 1.5 : 1.0));
            p.setBrush(bg);
            p.drawRoundedRect(sr, 7.0, 7.0);

            QFont mf("Georgia", 12, QFont::Bold);
            mf.setItalic(true);
            p.setFont(mf);
            p.setPen(tx);
            p.drawText(QRectF(sr.left(), sr.top() + 2, sr.width(), 20), Qt::AlignCenter, kMarks[i]);

            p.setFont(QFont("Microsoft YaHei UI", 8));
            p.drawText(QRectF(sr.left(), sr.top() + 21, sr.width(), 16), Qt::AlignCenter, kCns[i]);
        }
    }

private:
    UiTheme theme_ = UiTheme::ObsidianDark;
    int lastNote_ = 60;
    int lastVelocity_ = 0;
    float targetLevel_ = 0.0f;
    float displayLevel_ = 0.0f;
    float holdSec_ = 0.0f;
};

// ============================================================================
// Vector Music Engraving Canvas for Individual Symbol Cards
// ============================================================================
class SymbolCanvasWidget : public QWidget {
public:
    SymbolCanvasWidget(int kindInt, QWidget* parent = nullptr)
        : QWidget(parent), kind_(kindInt) {
        setFixedHeight(84);
    }

    void setTheme(UiTheme t) { theme_ = t; update(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const auto pal = getPalette(theme_);
        QRectF r = rect().adjusted(0, 0, -1, -1);

        p.setPen(QPen(pal.borderHairline, 0.8));
        p.setBrush(pal.staffBg);
        p.drawRoundedRect(r, 8.0, 8.0);

        float cx = static_cast<float>(r.center().x());
        float cy = static_cast<float>(r.center().y());
        float gap = 9.0f; // staff line spacing

        auto drawFiveLines = [&](float yMid, float leftPad = 14.0f) {
            p.setPen(QPen(pal.staffLine, 1.0));
            for (int i = -2; i <= 2; ++i) {
                float ly = yMid + i * gap;
                p.drawLine(QPointF(r.left() + leftPad, ly), QPointF(r.right() - leftPad, ly));
            }
        };

        auto drawTreble = [&](float x, float gLineY, float s, const QColor& col) {
            QPainterPath path;
            path.moveTo(x + s * 0.4f, gLineY + s * 0.2f);
            path.cubicTo(x - s * 1.4f, gLineY - s * 1.8f, x + s * 2.2f, gLineY - s * 2.2f, x + s * 1.8f, gLineY + s * 0.5f);
            path.cubicTo(x + s * 1.5f, gLineY + s * 2.4f, x - s * 2.3f, gLineY + s * 2.3f, x - s * 2.0f, gLineY - s * 0.8f);
            path.cubicTo(x - s * 1.7f, gLineY - s * 3.8f, x + s * 1.8f, gLineY - s * 6.5f, x + s * 0.6f, gLineY - s * 8.6f);
            path.cubicTo(x - s * 0.6f, gLineY - s * 9.8f, x - s * 1.3f, gLineY - s * 6.5f, x + s * 0.2f, gLineY + s * 3.8f);
            path.cubicTo(x + s * 0.4f, gLineY + s * 5.2f, x - s * 1.4f, gLineY + s * 5.5f, x - s * 1.3f, gLineY + s * 4.1f);
            p.setPen(QPen(col, std::max(1.8f, s * 0.26f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawEllipse(QPointF(x - s * 1.1f, gLineY + s * 4.1f), s * 0.4f, s * 0.4f);
        };

        auto drawBass = [&](float x, float fLineY, float s, const QColor& col) {
            QPainterPath path;
            path.moveTo(x - s * 1.1f, fLineY + s * 0.2f);
            path.cubicTo(x - s * 1.6f, fLineY - s * 2.6f, x + s * 2.2f, fLineY - s * 2.6f, x + s * 1.9f, fLineY + s * 0.6f);
            path.cubicTo(x + s * 1.6f, fLineY + s * 3.4f, x - s * 0.4f, fLineY + s * 4.8f, x - s * 1.8f, fLineY + s * 5.6f);
            p.setPen(QPen(col, std::max(2.0f, s * 0.30f), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawEllipse(QPointF(x - s * 0.9f, fLineY + s * 0.1f), s * 0.6f, s * 0.6f);
            p.drawEllipse(QPointF(x + s * 2.8f, fLineY - s * 0.9f), s * 0.38f, s * 0.38f);
            p.drawEllipse(QPointF(x + s * 2.8f, fLineY + s * 0.9f), s * 0.38f, s * 0.38f);
        };

        auto drawNoteHead = [&](float x, float y, bool filled, const QColor& col, float rx = 6.2f, float ry = 4.4f) {
            p.save();
            p.translate(x, y);
            p.rotate(-18.0);
            if (filled) {
                p.setPen(Qt::NoPen);
                p.setBrush(col);
            } else {
                p.setPen(QPen(col, 2.0));
                p.setBrush(Qt::NoBrush);
            }
            p.drawEllipse(QPointF(0, 0), rx, ry);
            p.restore();
        };

        auto drawStem = [&](float nx, float ny, bool up, float len, const QColor& col) {
            float sx = up ? (nx + 5.6f) : (nx - 5.6f);
            float ey = up ? (ny - len) : (ny + len);
            p.setPen(QPen(col, 1.8, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(sx, ny), QPointF(sx, ey));
        };

        auto drawGlyphText = [&](const QString& txt, const QColor& col, int ptSize, bool italic = false, const QString& fam = "Georgia") {
            QFont f(fam, ptSize, QFont::Bold);
            f.setItalic(italic);
            p.setFont(f);
            p.setPen(col);
            p.drawText(r, Qt::AlignCenter, txt);
        };

        auto drawKeySig = [&](int sharpsOrFlats) {
            drawFiveLines(cy);
            drawTreble(static_cast<float>(r.left()) + 34.0f, cy + gap, 4.5f, pal.staffClef);
            QFont sf("Segoe UI Symbol", 13, QFont::Bold);
            p.setFont(sf);
            p.setPen(pal.accentBrass);
            // Treble sharp Y positions (in half-gaps from center B4): F5(-4), C5(-1), G5(-5), D5(-2)
            static const float kSharpY[4] = { -2.0f, -0.5f, -2.5f, -1.0f };
            // Treble flat Y positions: B4(0), E5(-1.5), A4(0.5)
            static const float kFlatY[3]  = { 0.0f, -1.5f, 0.5f };
            float sx = static_cast<float>(r.left()) + 64.0f;
            if (sharpsOrFlats > 0) {
                for (int i = 0; i < sharpsOrFlats && i < 4; ++i) {
                    p.drawText(QRectF(sx + i * 14.0f, cy + kSharpY[i] * gap - 13.0f, 18, 26),
                               Qt::AlignCenter, QStringLiteral("♯"));
                }
            } else if (sharpsOrFlats < 0) {
                int n = -sharpsOrFlats;
                for (int i = 0; i < n && i < 3; ++i) {
                    p.drawText(QRectF(sx + i * 14.0f, cy + kFlatY[i] * gap - 13.0f, 18, 26),
                               Qt::AlignCenter, QStringLiteral("♭"));
                }
            } else {
                p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
                p.setPen(pal.textMuted);
                p.drawText(QRectF(sx + 6.0f, cy - 12.0f, 96, 24), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("无升降号"));
            }
        };

        // Match TheoryGuidePage::SymbolKind order
        switch (kind_) {
            case 0: // TrebleClef
                drawFiveLines(cy);
                drawTreble(cx - 18, cy + gap, 4.7f, pal.accentBrass);
                drawNoteHead(cx + 24, cy + gap, true, pal.handRight);
                p.setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
                p.setPen(pal.handRight);
                p.drawText(QRectF(cx + 35, cy + gap - 10, 42, 20), Qt::AlignLeft | Qt::AlignVCenter, "G4");
                break;
            case 1: // BassClef
                drawFiveLines(cy);
                drawBass(cx - 18, cy - gap, 4.7f, pal.handLeft);
                drawNoteHead(cx + 24, cy - gap, true, pal.handLeft);
                p.setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
                p.setPen(pal.handLeft);
                p.drawText(QRectF(cx + 35, cy - gap - 10, 42, 20), Qt::AlignLeft | Qt::AlignVCenter, "F3");
                break;
            case 2: // GrandBrace
                for (int s = 0; s < 2; ++s) {
                    float ym = cy + (s == 0 ? -18.0f : 18.0f);
                    p.setPen(QPen(pal.staffLine, 0.9));
                    for (int i = -2; i <= 2; ++i) {
                        p.drawLine(QPointF(cx - 40, ym + i * 5.0f), QPointF(cx + 48, ym + i * 5.0f));
                    }
                }
                p.setPen(QPen(pal.accentBrass, 2.2));
                p.drawLine(QPointF(cx - 40, cy - 28), QPointF(cx - 40, cy + 28));
                drawGlyphText("{", pal.accentBrass, 30, false, "Times New Roman");
                break;
            case 3: // MiddleCLedger
                drawFiveLines(cy - 6.0f);
                p.setPen(QPen(pal.accentBrass, 1.5));
                p.drawLine(QPointF(cx - 14, cy + 21.0f), QPointF(cx + 14, cy + 21.0f));
                drawNoteHead(cx, cy + 21.0f, true, pal.accentBrass);
                p.setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
                p.setPen(pal.accentBrass);
                p.drawText(QRectF(cx + 18, cy + 11.0f, 64, 20), Qt::AlignLeft | Qt::AlignVCenter, "中央 C4");
                break;
            case 4: // Sharp
                drawFiveLines(cy);
                drawGlyphText(QStringLiteral("♯"), pal.accentBrass, 28, false, "Segoe UI Symbol");
                break;
            case 5: // Flat
                drawFiveLines(cy);
                drawGlyphText(QStringLiteral("♭"), pal.handLeft, 28, false, "Segoe UI Symbol");
                break;
            case 6: // Natural
                drawFiveLines(cy);
                drawGlyphText(QStringLiteral("♮"), pal.textPrimary, 28, false, "Segoe UI Symbol");
                break;
            case 7: drawKeySig(0); break;  // KeyC
            case 8: drawKeySig(1); break;  // KeyG
            case 9: drawKeySig(2); break;  // KeyD
            case 10: drawKeySig(-1); break;// KeyF
            case 11: drawKeySig(-2); break;// KeyBb
            case 12: drawKeySig(0); break; // KeyAm
            case 13: // WholeNote
                drawFiveLines(cy);
                drawNoteHead(cx, cy, false, pal.accentBrass, 7.6f, 5.2f);
                break;
            case 14: // HalfNote
                drawFiveLines(cy);
                drawNoteHead(cx, cy + gap * 0.5f, false, pal.accentBrass);
                drawStem(cx, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                break;
            case 15: // QuarterNote
                drawFiveLines(cy);
                drawNoteHead(cx, cy + gap * 0.5f, true, pal.accentBrass);
                drawStem(cx, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                break;
            case 16: // EighthNote (beamed pair)
                drawFiveLines(cy);
                drawNoteHead(cx - 16, cy + gap * 0.5f, true, pal.accentBrass);
                drawNoteHead(cx + 16, cy + gap * 0.5f, true, pal.accentBrass);
                drawStem(cx - 16, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                drawStem(cx + 16, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                p.setPen(QPen(pal.accentBrass, 3.8, Qt::SolidLine, Qt::FlatCap));
                p.drawLine(QPointF(cx - 10.4f, cy + gap * 0.5f - 25.0f),
                           QPointF(cx + 21.6f, cy + gap * 0.5f - 25.0f));
                break;
            case 17: // SixteenthNote (double-beamed pair)
                drawFiveLines(cy);
                drawNoteHead(cx - 16, cy + gap * 0.5f, true, pal.accentBrass);
                drawNoteHead(cx + 16, cy + gap * 0.5f, true, pal.accentBrass);
                drawStem(cx - 16, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                drawStem(cx + 16, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                p.setPen(QPen(pal.accentBrass, 3.0, Qt::SolidLine, Qt::FlatCap));
                p.drawLine(QPointF(cx - 10.4f, cy + gap * 0.5f - 25.0f),
                           QPointF(cx + 21.6f, cy + gap * 0.5f - 25.0f));
                p.drawLine(QPointF(cx - 10.4f, cy + gap * 0.5f - 19.0f),
                           QPointF(cx + 21.6f, cy + gap * 0.5f - 19.0f));
                break;
            case 18: // DottedHalf
                drawFiveLines(cy);
                drawNoteHead(cx - 6, cy + gap * 0.5f, false, pal.accentBrass);
                drawStem(cx - 6, cy + gap * 0.5f, true, 26.0f, pal.accentBrass);
                p.setPen(Qt::NoPen);
                p.setBrush(pal.accentBrass);
                p.drawEllipse(QPointF(cx + 9.0f, cy + gap * 0.5f), 2.8f, 2.8f);
                break;
            case 19: // RestsGroup
                drawFiveLines(cy);
                p.setPen(Qt::NoPen);
                p.setBrush(pal.accentBrass);
                // Whole rest (hangs under 4th line)
                p.drawRect(QRectF(cx - 44, cy - gap, 14, 4.5));
                // Half rest (sits on 3rd line)
                p.drawRect(QRectF(cx - 16, cy - 4.5, 14, 4.5));
                // Quarter rest zigzag
                p.setPen(QPen(pal.accentBrass, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                {
                    QPainterPath qp;
                    qp.moveTo(cx + 16, cy - 12);
                    qp.lineTo(cx + 22, cy - 4);
                    qp.lineTo(cx + 15, cy + 4);
                    qp.lineTo(cx + 22, cy + 12);
                    p.drawPath(qp);
                }
                // Eighth rest
                p.setBrush(pal.accentBrass);
                p.drawEllipse(QPointF(cx + 40, cy - 3), 2.6, 2.6);
                p.drawLine(QPointF(cx + 42, cy - 3), QPointF(cx + 37, cy + 11));
                break;
            case 20: // Time44
            case 21: // Time34
            case 22: // Time24
            case 23: // Time68
            {
                drawFiveLines(cy);
                const char* topS[4] = { "4", "3", "2", "6" };
                const char* botS[4] = { "4", "4", "4", "8" };
                int idx = kind_ - 20;
                p.setFont(QFont("Georgia", 18, QFont::Bold));
                p.setPen(pal.accentBrass);
                p.drawText(QRectF(cx - 24, cy - 22, 48, 22), Qt::AlignCenter, topS[idx]);
                p.drawText(QRectF(cx - 24, cy - 1, 48, 22), Qt::AlignCenter, botS[idx]);
                break;
            }
            case 24: drawGlyphText("pp", pal.handLeft, 24, true); break;
            case 25: drawGlyphText("p",  pal.handLeft, 24, true); break;
            case 26: drawGlyphText("mp", pal.textPrimary, 24, true); break;
            case 27: drawGlyphText("mf", pal.textPrimary, 24, true); break;
            case 28: drawGlyphText("f",  pal.accentBrass, 24, true); break;
            case 29: drawGlyphText("ff", pal.accentBrass, 24, true); break;
            case 30: // Crescendo <
                p.setPen(QPen(pal.accentBrass, 2.4, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(cx - 38, cy), QPointF(cx + 38, cy - 13));
                p.drawLine(QPointF(cx - 38, cy), QPointF(cx + 38, cy + 13));
                break;
            case 31: // Diminuendo >
                p.setPen(QPen(pal.handLeft, 2.4, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(cx - 38, cy - 13), QPointF(cx + 38, cy));
                p.drawLine(QPointF(cx - 38, cy + 13), QPointF(cx + 38, cy));
                break;
            case 32: // SlurVsTie
                drawFiveLines(cy);
                // Tie (same pitch) left
                drawNoteHead(cx - 48, cy + gap, true, pal.handLeft);
                drawNoteHead(cx - 22, cy + gap, true, pal.handLeft);
                {
                    QPainterPath tp;
                    tp.moveTo(cx - 46, cy + gap + 6);
                    tp.quadTo(cx - 35, cy + gap + 18, cx - 24, cy + gap + 6);
                    p.setPen(QPen(pal.handLeft, 2.0));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(tp);
                }
                // Slur (different pitches) right
                drawNoteHead(cx + 14, cy + gap, true, pal.accentBrass);
                drawNoteHead(cx + 42, cy - gap * 0.5f, true, pal.accentBrass);
                {
                    QPainterPath sp;
                    sp.moveTo(cx + 14, cy + gap - 9);
                    sp.quadTo(cx + 26, cy - gap - 12, cx + 42, cy - gap * 0.5f - 8);
                    p.setPen(QPen(pal.accentBrass, 2.0));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(sp);
                }
                break;
            case 33: // Staccato
                drawFiveLines(cy);
                drawNoteHead(cx, cy, true, pal.accentBrass);
                drawStem(cx, cy, true, 24.0f, pal.accentBrass);
                p.setPen(Qt::NoPen);
                p.setBrush(pal.accentBrass);
                p.drawEllipse(QPointF(cx, cy + 10.5f), 2.8f, 2.8f);
                break;
            case 34: // Accent >
                drawFiveLines(cy);
                drawNoteHead(cx, cy + 4, true, pal.accentBrass);
                drawStem(cx, cy + 4, true, 24.0f, pal.accentBrass);
                p.setPen(QPen(pal.accentBrass, 2.2, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(cx - 8, cy + 13), QPointF(cx + 8, cy + 17));
                p.drawLine(QPointF(cx - 8, cy + 21), QPointF(cx + 8, cy + 17));
                break;
            case 35: // Fermata
                drawFiveLines(cy + 6);
                drawNoteHead(cx, cy + 6, false, pal.accentBrass, 7.2f, 5.0f);
                {
                    QPainterPath fp;
                    fp.moveTo(cx - 15, cy - 8);
                    fp.quadTo(cx, cy - 26, cx + 15, cy - 8);
                    p.setPen(QPen(pal.accentBrass, 2.3, Qt::SolidLine, Qt::RoundCap));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(fp);
                }
                p.setPen(Qt::NoPen);
                p.setBrush(pal.accentBrass);
                p.drawEllipse(QPointF(cx, cy - 10), 2.6, 2.6);
                break;
            case 36: // PedalMark
                drawGlyphText("Ped.  ———  *", pal.accentBrass, 16, true);
                break;
            case 37: // RepeatBar
                drawFiveLines(cy);
                p.setPen(QPen(pal.accentBrass, 4.0));
                p.drawLine(QPointF(cx + 16, cy - 2 * gap), QPointF(cx + 16, cy + 2 * gap));
                p.setPen(QPen(pal.accentBrass, 1.4));
                p.drawLine(QPointF(cx + 10, cy - 2 * gap), QPointF(cx + 10, cy + 2 * gap));
                p.setPen(Qt::NoPen);
                p.setBrush(pal.accentBrass);
                p.drawEllipse(QPointF(cx + 3, cy - gap * 0.5f), 2.6, 2.6);
                p.drawEllipse(QPointF(cx + 3, cy + gap * 0.5f), 2.6, 2.6);
                break;
            case 38: // VoltaBrackets
                drawFiveLines(cy + 10);
                p.setPen(QPen(pal.accentBrass, 1.8));
                p.drawLine(QPointF(cx - 56, cy - 16), QPointF(cx - 56, cy - 28));
                p.drawLine(QPointF(cx - 56, cy - 28), QPointF(cx - 4, cy - 28));
                p.drawLine(QPointF(cx + 4, cy - 16), QPointF(cx + 4, cy - 28));
                p.drawLine(QPointF(cx + 4, cy - 28), QPointF(cx + 56, cy - 28));
                p.setFont(QFont("Georgia", 10, QFont::Bold));
                p.drawText(QRectF(cx - 52, cy - 27, 24, 16), Qt::AlignLeft | Qt::AlignVCenter, "1.");
                p.drawText(QRectF(cx + 8,  cy - 27, 24, 16), Qt::AlignLeft | Qt::AlignVCenter, "2.");
                break;
            default:
                break;
        }
    }

private:
    int kind_ = 0;
    UiTheme theme_ = UiTheme::ObsidianDark;
};

// ============================================================================
// TheoryGuidePage
// ============================================================================
TheoryGuidePage::TheoryGuidePage(QWidget* parent) : QWidget(parent) {
    buildUi();
}

void TheoryGuidePage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 14, 18, 8);
    root->setSpacing(10);

    // Top Category Pill Bar
    auto* navCard = new QFrame(this);
    navCard->setProperty("card", true);
    auto* navRow = new QHBoxLayout(navCard);
    navRow->setContentsMargins(12, 8, 12, 8);
    navRow->setSpacing(8);

    static const QString kCats[6] = {
        QStringLiteral("谱号与认谱"),
        QStringLiteral("变音与调号"),
        QStringLiteral("音符与时值"),
        QStringLiteral("拍号与节拍"),
        QStringLiteral("力度与表情"),
        QStringLiteral("演奏法与反复")
    };
    for (int i = 0; i < 6; ++i) {
        auto* btn = new QPushButton(kCats[i], navCard);
        btn->setProperty("chip", true);
        btn->setProperty("active", i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { switchCategory(i); });
        catBtns_[i] = btn;
        navRow->addWidget(btn);
    }
    navRow->addStretch();

    auto* clearScaleBtn = new QPushButton(QStringLiteral("清除底部音阶高亮"), navCard);
    clearScaleBtn->setCursor(Qt::PointingHandCursor);
    connect(clearScaleBtn, &QPushButton::clicked, this, [this]() { emit scaleHighlightRequested(0); });
    navRow->addWidget(clearScaleBtn);
    root->addWidget(navCard);

    catStack_ = new QStackedWidget(this);

    auto makeScaleDemo = [](int rootMidi, bool minor) {
        static const int kMaj[8] = {0, 2, 4, 5, 7, 9, 11, 12};
        static const int kMin[8] = {0, 2, 3, 5, 7, 8, 10, 12};
        const int* iv = minor ? kMin : kMaj;
        std::vector<DemoNoteEvent> evs;
        for (int i = 0; i < 8; ++i) {
            evs.push_back({ rootMidi + iv[i], 88, i * 240, 220 });
        }
        return evs;
    };

    // --- Category 0: 谱号与认谱 ---
    {
        std::vector<QWidget*> cards;
        cards.push_back(createSymbolCard(SymbolKind::TrebleClef,
            QStringLiteral("高音谱号 (G 谱号)"), QStringLiteral("右手主用"),
            QStringLiteral("螺旋中心紧紧卷住「第二线」，说明第二线就是 G4 (Sol)。钢琴上通常对应中央 C 及右侧的右手旋律区。"),
            QStringLiteral("听 G4 定位音"), [this]() {
                emit demoSequenceRequested({ {67, 92, 0, 700} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::BassClef,
            QStringLiteral("低音谱号 (F 谱号)"), QStringLiteral("左手主用"),
            QStringLiteral("右侧两个小圆点夹住「第四线」，说明第四线就是 F3 (Fa)。通常对应中央 C 左侧的左手和声与伴奏。"),
            QStringLiteral("听 F3 定位音"), [this]() {
                emit demoSequenceRequested({ {53, 92, 0, 700} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::GrandBrace,
            QStringLiteral("大谱表花括号"), QStringLiteral("双手合奏"),
            QStringLiteral("用花括号把上面的高音谱表和下面的低音谱表连起来，表示上下对齐的音符需要左手和右手同时弹下。"),
            QStringLiteral("听双手 C 和弦"), [this]() {
                emit demoSequenceRequested({ {48, 86, 0, 800}, {55, 84, 0, 800}, {60, 90, 0, 800}, {64, 90, 0, 800} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::MiddleCLedger,
            QStringLiteral("中央 C4 与加线"), QStringLiteral("核心坐标"),
            QStringLiteral("高音谱表下加一线、低音谱表上加一线，指向的都是琴键正中央的 C4 (Do)。背熟它，就能向两侧快速推算所有音！"),
            QStringLiteral("听中央 C4"), [this]() {
                emit demoSequenceRequested({ {60, 95, 0, 800} });
            }));
        catStack_->addWidget(createCategoryScrollPage(cards));
    }

    // --- Category 1: 变音与调号 ---
    {
        std::vector<QWidget*> cards;
        cards.push_back(createSymbolCard(SymbolKind::Sharp,
            QStringLiteral("升号 (♯ Sharp)"), QStringLiteral("向右升高半音"),
            QStringLiteral("把该音升高半音（往右侧紧邻的黑键或白键挪一格）。只对同一小节内的相同音高有效。"),
            QStringLiteral("听 F4 → F♯4"), [this]() {
                emit demoSequenceRequested({ {65, 86, 0, 380}, {66, 94, 420, 520} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::Flat,
            QStringLiteral("降号 (♭ Flat)"), QStringLiteral("向左降低半音"),
            QStringLiteral("把该音降低半音（往左侧紧邻的黑键或白键挪一格）。例如 B♭ 就是 B 左边的黑键。"),
            QStringLiteral("听 B4 → B♭4"), [this]() {
                emit demoSequenceRequested({ {71, 86, 0, 380}, {70, 94, 420, 520} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::Natural,
            QStringLiteral("还原号 (♮ Natural)"), QStringLiteral("取消升降"),
            QStringLiteral("暂时取消前面的升号或降号（包括调号里的固定升降），让音符回到本来的白键位置。")));
        cards.push_back(createSymbolCard(SymbolKind::KeyC,
            QStringLiteral("C 大调（无升降号）"), QStringLiteral("全白键入门"),
            QStringLiteral("最友好的调式，音阶 C-D-E-F-G-A-B 全在白键上，明亮平稳。"),
            QStringLiteral("亮琴键 & 听音阶"), [this, makeScaleDemo]() {
                emit scaleHighlightRequested(1);
                emit demoSequenceRequested(makeScaleDemo(60, false));
            }));
        cards.push_back(createSymbolCard(SymbolKind::KeyG,
            QStringLiteral("G 大调（1 个升号 F♯）"), QStringLiteral("逢 F 弹黑键"),
            QStringLiteral("谱首有一个 ♯ 在 F 线上：整首曲子里所有 F (Fa) 都要自动弹右边黑键 F♯！"),
            QStringLiteral("亮琴键 & 听音阶"), [this, makeScaleDemo]() {
                emit scaleHighlightRequested(2);
                emit demoSequenceRequested(makeScaleDemo(67, false));
            }));
        cards.push_back(createSymbolCard(SymbolKind::KeyD,
            QStringLiteral("D 大调（2 个升号 F♯, C♯）"), QStringLiteral("2 升号"),
            QStringLiteral("谱首两个升号：整首曲子中所有 F 升为 F♯、所有 C 升为 C♯。"),
            QStringLiteral("亮琴键 & 听音阶"), [this, makeScaleDemo]() {
                emit scaleHighlightRequested(3);
                emit demoSequenceRequested(makeScaleDemo(62, false));
            }));
        cards.push_back(createSymbolCard(SymbolKind::KeyF,
            QStringLiteral("F 大调（1 个降号 B♭）"), QStringLiteral("逢 B 弹黑键"),
            QStringLiteral("谱首有一个 ♭ 在 B 线上：整首曲子里所有 B (Si) 都要自动降到左边黑键 B♭！"),
            QStringLiteral("亮琴键 & 听音阶"), [this, makeScaleDemo]() {
                emit scaleHighlightRequested(6);
                emit demoSequenceRequested(makeScaleDemo(65, false));
            }));
        cards.push_back(createSymbolCard(SymbolKind::KeyBb,
            QStringLiteral("B♭ 大调（2 个降号 B♭, E♭）"), QStringLiteral("流行常用"),
            QStringLiteral("所有 B 降为 B♭、所有 E 降为 E♭，温暖柔和，流行与爵士钢琴极常用。"),
            QStringLiteral("亮琴键 & 听音阶"), [this, makeScaleDemo]() {
                emit scaleHighlightRequested(7);
                emit demoSequenceRequested(makeScaleDemo(58, false));
            }));
        cards.push_back(createSymbolCard(SymbolKind::KeyAm,
            QStringLiteral("A 自然小调（无升降号）"), QStringLiteral("全白键抒情"),
            QStringLiteral("和 C 大调一样全是白键，但以 A (La) 为主音，带有淡淡忧伤与叙事感。"),
            QStringLiteral("亮琴键 & 听音阶"), [this, makeScaleDemo]() {
                emit scaleHighlightRequested(9);
                emit demoSequenceRequested(makeScaleDemo(57, true));
            }));
        catStack_->addWidget(createCategoryScrollPage(cards));
    }

    // --- Category 2: 音符与时值 ---
    {
        std::vector<QWidget*> cards;
        cards.push_back(createSymbolCard(SymbolKind::WholeNote,
            QStringLiteral("全音符"), QStringLiteral("4 拍"),
            QStringLiteral("空心椭圆、没有符干。在 4/4 拍中按住不放数满 4 拍（1-2-3-4）。"),
            QStringLiteral("试听 4 拍"), [this]() {
                emit demoSequenceRequested({ {60, 88, 0, 1800} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::HalfNote,
            QStringLiteral("二分音符"), QStringLiteral("2 拍"),
            QStringLiteral("空心椭圆 + 符干。时值是全音符的一半，弹下去按住数 2 拍（1-2）。"),
            QStringLiteral("试听 2+2 拍"), [this]() {
                emit demoSequenceRequested({ {60, 88, 0, 880}, {64, 88, 920, 880} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::QuarterNote,
            QStringLiteral("四分音符"), QStringLiteral("1 拍"),
            QStringLiteral("实心黑头 + 符干。最基础的节拍单位，通常节拍器响一下就是 1 个四分音符。"),
            QStringLiteral("试听 4 个 1 拍"), [this]() {
                emit demoSequenceRequested({ {60, 90, 0, 400}, {62, 86, 460, 400}, {64, 86, 920, 400}, {67, 90, 1380, 400} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::EighthNote,
            QStringLiteral("八分音符"), QStringLiteral("半拍 (0.5)"),
            QStringLiteral("实心黑头 + 单条符尾/连梁。两个八分音符刚好拼成 1 拍，读作「大大」。"),
            QStringLiteral("试听八分律动"), [this]() {
                emit demoSequenceRequested({
                    {60, 90, 0, 200}, {62, 82, 230, 200}, {64, 90, 460, 200}, {65, 82, 690, 200},
                    {67, 92, 920, 420}
                });
            }));
        cards.push_back(createSymbolCard(SymbolKind::SixteenthNote,
            QStringLiteral("十六分音符"), QStringLiteral("1/4 拍"),
            QStringLiteral("两条连梁。四个十六分音符拼成 1 拍，常用于灵动的快速跑动与琶音。"),
            QStringLiteral("试听十六分跑动"), [this]() {
                emit demoSequenceRequested({
                    {60, 88, 0, 110}, {62, 84, 120, 110}, {64, 84, 240, 110}, {65, 84, 360, 110},
                    {67, 94, 480, 420}
                });
            }));
        cards.push_back(createSymbolCard(SymbolKind::DottedHalf,
            QStringLiteral("附点音符"), QStringLiteral("延长自身一半"),
            QStringLiteral("音符右侧的小黑点叫做附点：把原时值拉长 50%。例如附点二分 = 2 + 1 = 3 拍。"),
            QStringLiteral("试听 3 拍 + 1 拍"), [this]() {
                emit demoSequenceRequested({ {64, 88, 0, 1320}, {67, 90, 1380, 420} });
            }));
        cards.push_back(createSymbolCard(SymbolKind::RestsGroup,
            QStringLiteral("常用休止符"), QStringLiteral("停顿但数拍"),
            QStringLiteral("从左到右：全休止(吊在线下)、二分休止(坐在线上)、四分休止(闪电)、八分休止。手松开但心里节拍不能停！")));
        catStack_->addWidget(createCategoryScrollPage(cards));
    }

    // --- Category 3: 拍号与节拍 ---
    {
        std::vector<QWidget*> cards;
        cards.push_back(createSymbolCard(SymbolKind::Time44,
            QStringLiteral("4/4 拍（常见拍）"), QStringLiteral("强 - 弱 - 次强 - 弱"),
            QStringLiteral("下面 4 表示以四分音符为 1 拍，上面 4 表示每小节 4 拍。90% 的流行歌与现代钢琴曲都是 4/4 拍。"),
            QStringLiteral("用节拍器试听 4/4"), [this]() {
                emit metronomePreviewRequested(4, 4, 92);
            }));
        cards.push_back(createSymbolCard(SymbolKind::Time34,
            QStringLiteral("3/4 拍（华尔兹拍）"), QStringLiteral("强 - 弱 - 弱"),
            QStringLiteral("每小节 3 拍，像圆舞曲「蹦-嚓-嚓」般优雅旋转，如《生日快乐》《卡农》圆舞版。"),
            QStringLiteral("用节拍器试听 3/4"), [this]() {
                emit metronomePreviewRequested(3, 4, 108);
            }));
        cards.push_back(createSymbolCard(SymbolKind::Time24,
            QStringLiteral("2/4 拍（进行曲拍）"), QStringLiteral("强 - 弱"),
            QStringLiteral("每小节 2 拍，「一二、一二」干脆利落，常见于欢快儿歌、进行曲与波尔卡。"),
            QStringLiteral("用节拍器试听 2/4"), [this]() {
                emit metronomePreviewRequested(2, 4, 104);
            }));
        cards.push_back(createSymbolCard(SymbolKind::Time68,
            QStringLiteral("6/8 拍（摇摆抒情拍）"), QStringLiteral("强弱弱 · 次强弱弱"),
            QStringLiteral("以八分音符为 1 拍，每小节 6 拍（两组 3 拍），自带船歌般的摇曳流动感，如《致爱丽丝》或抒情民谣。"),
            QStringLiteral("用节拍器试听 6/8"), [this]() {
                emit metronomePreviewRequested(6, 8, 132);
            }));
        catStack_->addWidget(createCategoryScrollPage(cards));
    }

    // --- Category 4: 力度与表情 (with Live MIDI Velocity Gauge!) ---
    {
        dynGauge_ = new LiveDynamicGaugeWidget(this);
        std::vector<QWidget*> cards;
        cards.push_back(createSymbolCard(SymbolKind::DynPP,
            QStringLiteral("pp (Pianissimo)"), QStringLiteral("很弱 · 力度 1–30"),
            QStringLiteral("像耳语一样极轻触键，手指贴键缓缓下压，不要抬高敲击。")));
        cards.push_back(createSymbolCard(SymbolKind::DynP,
            QStringLiteral("p (Piano)"), QStringLiteral("弱 · 力度 31–52"),
            QStringLiteral("柔和安静，常用于抒情段落或左手轻柔伴奏。")));
        cards.push_back(createSymbolCard(SymbolKind::DynMP,
            QStringLiteral("mp (Mezzo-piano)"), QStringLiteral("中弱 · 力度 53–72"),
            QStringLiteral("比弱稍微明亮一点，轻松自然的叙述音量。")));
        cards.push_back(createSymbolCard(SymbolKind::DynMF,
            QStringLiteral("mf (Mezzo-forte)"), QStringLiteral("中强 · 力度 73–92"),
            QStringLiteral("最常用的舒适中等音量，声音饱满但不刺耳。")));
        cards.push_back(createSymbolCard(SymbolKind::DynF,
            QStringLiteral("f (Forte)"), QStringLiteral("强 · 力度 93–112"),
            QStringLiteral("依靠手臂自然重量果断下键，洪亮有张力。")));
        cards.push_back(createSymbolCard(SymbolKind::DynFF,
            QStringLiteral("ff (Fortissimo)"), QStringLiteral("很强 · 力度 113–127"),
            QStringLiteral("乐曲高潮处最饱满辉煌的音响，注意手腕放松不僵硬。")));
        cards.push_back(createSymbolCard(SymbolKind::Crescendo,
            QStringLiteral("渐强 (Crescendo)"), QStringLiteral("越来越响"),
            QStringLiteral("开口向右张开的尖角符号，表示从左到右逐音平稳加强力度。"),
            QStringLiteral("试听渐强"), [this]() {
                emit demoSequenceRequested({
                    {60, 35, 0, 260}, {62, 55, 280, 260}, {64, 78, 560, 260}, {67, 105, 840, 260}, {72, 122, 1120, 500}
                });
            }));
        cards.push_back(createSymbolCard(SymbolKind::Diminuendo,
            QStringLiteral("渐弱 (Diminuendo)"), QStringLiteral("越来越轻"),
            QStringLiteral("开口向左收拢的尖角符号，常用于乐句结尾，让声音优雅地淡出。"),
            QStringLiteral("试听渐弱"), [this]() {
                emit demoSequenceRequested({
                    {72, 114, 0, 260}, {67, 92, 280, 260}, {64, 70, 560, 260}, {62, 48, 840, 260}, {60, 28, 1120, 500}
                });
            }));
        catStack_->addWidget(createCategoryScrollPage(cards, dynGauge_));
    }

    // --- Category 5: 演奏法与反复 ---
    {
        std::vector<QWidget*> cards;
        cards.push_back(createSymbolCard(SymbolKind::SlurVsTie,
            QStringLiteral("延音线 vs 连音线"), QStringLiteral("新手最易混"),
            QStringLiteral("左图「延音线」连两个相同音高：只弹第一下，两拍合并按住。\n右图「连音线」连不同音高：像唱歌一样圆滑过渡，前音未放后音落。"),
            QStringLiteral("对比试听"), [this]() {
                emit demoSequenceRequested({
                    {60, 86, 0, 950}, // Tie held
                    {64, 86, 1200, 360}, {67, 86, 1500, 360}, {72, 90, 1800, 520} // Legato slur
                });
            }));
        cards.push_back(createSymbolCard(SymbolKind::Staccato,
            QStringLiteral("跳音 / 断奏 (Staccato)"), QStringLiteral("短促轻快"),
            QStringLiteral("音符正上方或正下方的小圆点（注意别和右侧的附点搞混！），触键后立刻轻巧弹起，像水珠跳动。"),
            QStringLiteral("试听跳音"), [this]() {
                emit demoSequenceRequested({
                    {60, 90, 0, 90}, {64, 90, 280, 90}, {67, 90, 560, 90}, {72, 95, 840, 90}
                });
            }));
        cards.push_back(createSymbolCard(SymbolKind::Accent,
            QStringLiteral("重音记号 (>)"), QStringLiteral("突出强调"),
            QStringLiteral("标在单个音符上方的「>」号，表示这个音要弹得比周围更果断、更突出。"),
            QStringLiteral("试听重音"), [this]() {
                emit demoSequenceRequested({
                    {60, 68, 0, 260}, {64, 118, 300, 320}, {67, 68, 660, 260}
                });
            }));
        cards.push_back(createSymbolCard(SymbolKind::Fermata,
            QStringLiteral("自由延长记号 (Fermata)"), QStringLiteral("像一只眼睛"),
            QStringLiteral("半圆弧加中心一点，表示这个音可以根据情绪自由延长约原时值的 1.5–2 倍，常在乐曲结束处出现。")));
        cards.push_back(createSymbolCard(SymbolKind::PedalMark,
            QStringLiteral("延音踏板 (Ped. / ✱)"), QStringLiteral("右脚控制"),
            QStringLiteral("看到 Ped. 右脚踩下延音踏板让琴声融合；看到 ✱ 抬脚换干净，避免不同和弦混在一起变浑浊。")));
        cards.push_back(createSymbolCard(SymbolKind::RepeatBar,
            QStringLiteral("反复记号 (||: :||)"), QStringLiteral("再弹一遍"),
            QStringLiteral("双竖线内侧带两个小圆点，弹到结尾的 :|| 时，立刻跳回前面的 ||:（或曲首）再完整弹一遍。")));
        cards.push_back(createSymbolCard(SymbolKind::VoltaBrackets,
            QStringLiteral("反复跳房子 (1. / 2.)"), QStringLiteral("两遍不同结尾"),
            QStringLiteral("第一遍弹进「1. 房子」遇到反复线跳回；第二遍弹到这里时直接跳过 1. 房子，进入「2. 房子」继续！")));
        catStack_->addWidget(createCategoryScrollPage(cards));
    }

    root->addWidget(catStack_, 1);
}

QWidget* TheoryGuidePage::createCategoryScrollPage(const std::vector<QWidget*>& cards, QWidget* topBanner) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* container = new QWidget(scroll);
    auto* vlay = new QVBoxLayout(container);
    vlay->setContentsMargins(0, 2, 6, 8);
    vlay->setSpacing(12);

    if (topBanner) {
        vlay->addWidget(topBanner);
    }

    auto* grid = new QGridLayout();
    grid->setSpacing(12);
    const int cols = 3;
    for (size_t i = 0; i < cards.size(); ++i) {
        grid->addWidget(cards[i], static_cast<int>(i) / cols, static_cast<int>(i) % cols);
    }
    for (int c = 0; c < cols; ++c) {
        grid->setColumnStretch(c, 1);
    }
    vlay->addLayout(grid);
    vlay->addStretch(1);

    scroll->setWidget(container);
    return scroll;
}

QWidget* TheoryGuidePage::createSymbolCard(SymbolKind kind,
                                           const QString& title,
                                           const QString& badge,
                                           const QString& plainDesc,
                                           const QString& actionText,
                                           std::function<void()> onAction) {
    auto* card = new QFrame(this);
    card->setProperty("card", true);
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(8);

    auto* hdrRow = new QHBoxLayout();
    auto* titleLbl = new QLabel(title, card);
    titleLbl->setStyleSheet("font-size: 14px; font-weight: 700;");
    auto* badgeLbl = new QLabel(badge, card);
    badgeLbl->setProperty("sectionTitle", true);
    hdrRow->addWidget(titleLbl);
    hdrRow->addStretch();
    hdrRow->addWidget(badgeLbl);
    lay->addLayout(hdrRow);

    auto* canvas = new SymbolCanvasWidget(static_cast<int>(kind), card);
    canvases_.push_back(canvas);
    lay->addWidget(canvas);

    auto* descLbl = new QLabel(plainDesc, card);
    descLbl->setProperty("muted", true);
    descLbl->setWordWrap(true);
    lay->addWidget(descLbl, 1);

    if (!actionText.isEmpty() && onAction) {
        auto* btn = new QPushButton(QStringLiteral("▶ ") + actionText, card);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [cb = std::move(onAction)]() { cb(); });
        lay->addWidget(btn);
    }

    return card;
}

void TheoryGuidePage::switchCategory(int index) {
    activeCategory_ = std::clamp(index, 0, 5);
    catStack_->setCurrentIndex(activeCategory_);
    for (int i = 0; i < 6; ++i) {
        catBtns_[i]->setProperty("active", i == activeCategory_);
        catBtns_[i]->style()->unpolish(catBtns_[i]);
        catBtns_[i]->style()->polish(catBtns_[i]);
    }
}

void TheoryGuidePage::setTheme(UiTheme theme) {
    theme_ = theme;
    if (dynGauge_) dynGauge_->setTheme(theme);
    for (auto* cv : canvases_) cv->setTheme(theme);
}

void TheoryGuidePage::onLiveNoteVelocity(int midiNote, int velocity) {
    if (dynGauge_) dynGauge_->onVelocity(midiNote, velocity);
}

void TheoryGuidePage::tick(float dt) {
    if (dynGauge_) dynGauge_->tick(dt);
}

} // namespace piano::qtui
