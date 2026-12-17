#include "piano_keyboard_widget.h"
#include "theme_chrome.h"

#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {

int gKeyCount = 88;
int gOctaveOffset = 0;
int gVisibleMinMidi = 21;
int gVisibleMaxMidi = 108;

void recomputeVisibleRange() {
    int baseMin = 21, baseMax = 108;
    int maxOctShift = 0, minOctShift = 0;
    switch (gKeyCount) {
        case 25: baseMin = 48; baseMax = 72;  minOctShift = -2; maxOctShift = 3; break; // C3..C5
        case 37: baseMin = 48; baseMax = 84;  minOctShift = -2; maxOctShift = 2; break; // C3..C6
        case 49: baseMin = 36; baseMax = 84;  minOctShift = -1; maxOctShift = 2; break; // C2..C6
        case 61: baseMin = 36; baseMax = 96;  minOctShift = -1; maxOctShift = 1; break; // C2..C7
        case 73: baseMin = 28; baseMax = 100; minOctShift = -1; maxOctShift = 1; break; // E1..E7
        default: gKeyCount = 88; baseMin = 21; baseMax = 108; minOctShift = 0; maxOctShift = 0; break;
    }
    gOctaveOffset = std::clamp(gOctaveOffset, minOctShift, maxOctShift);
    int shiftedMin = baseMin + gOctaveOffset * 12;
    int shiftedMax = baseMax + gOctaveOffset * 12;
    if (shiftedMin < 21) {
        int delta = 21 - shiftedMin;
        shiftedMin += delta;
        shiftedMax += delta;
    }
    if (shiftedMax > 108) {
        int delta = shiftedMax - 108;
        shiftedMin -= delta;
        shiftedMax -= delta;
    }
    gVisibleMinMidi = std::clamp(shiftedMin, 21, 108);
    gVisibleMaxMidi = std::clamp(shiftedMax, gVisibleMinMidi, 108);
}

QColor mixColor(const QColor& a, const QColor& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return QColor::fromRgbF(
        a.redF() + (b.redF() - a.redF()) * t,
        a.greenF() + (b.greenF() - a.greenF()) * t,
        a.blueF() + (b.blueF() - a.blueF()) * t,
        a.alphaF() + (b.alphaF() - a.alphaF()) * t
    );
}

float easeOutCubic(float t) {
    float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

double luminanceOf(const QColor& c) {
    auto linear = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
}

bool isLightColor(const QColor& c) {
    return luminanceOf(c) > 0.45;
}

QString pcKeyLabelForMidi(int midi, int baseMidi, PcKeyLayout layout) {
    if (layout == PcKeyLayout::ThreeRow21) {
        static const int kWhiteOffs[21] = {
            0, 2, 4, 5, 7, 9, 11,
            12, 14, 16, 17, 19, 21, 23,
            24, 26, 28, 29, 31, 33, 35
        };
        static const char* kLabels[21] = {
            "Z", "X", "C", "V", "B", "N", "M",
            "A", "S", "D", "F", "G", "H", "J",
            "Q", "W", "E", "R", "T", "Y", "U"
        };
        int off = midi - baseMidi;
        for (int i = 0; i < 21; ++i) {
            if (kWhiteOffs[i] == off) return QString::fromLatin1(kLabels[i]);
            if (kWhiteOffs[i] + 1 == off && MusicTheory::isBlackKey(midi)) {
                return QStringLiteral("⇧");
            }
        }
        return {};
    }

    if (layout == PcKeyLayout::AutoPiano61) {
        // Exact AutoPiano / VirtualPiano 61-key layout: 36 white keys C2 (36) .. C7 (96)
        static const char* kWhiteLabels[36] = {
            "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
            "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P",
            "A", "S", "D", "F", "G", "H", "J", "K", "L",
            "Z", "X", "C", "V", "B", "N", "M"
        };
        if (midi < 36 || midi > 96) return {};
        if (MusicTheory::isBlackKey(midi)) {
            return (midi >= 37 && midi <= 95) ? QStringLiteral("⇧") : QString{};
        }
        int wi = 0;
        for (int m = 36; m <= 96; ++m) {
            if (!MusicTheory::isBlackKey(m)) {
                if (m == midi && wi < 36) return QString::fromLatin1(kWhiteLabels[wi]);
                wi++;
            }
        }
        return {};
    }

    // DawChromatic: 29 chromatic keys
    static const char* kDawLabels[29] = {
        "Z", "S", "X", "D", "C", "V", "G", "B", "H", "N", "J", "M",
        "Q", "2", "W", "3", "E", "R", "5", "T", "6", "Y", "7", "U",
        "I", "9", "O", "0", "P"
    };
    int off = midi - baseMidi;
    if (off >= 0 && off < 29) {
        return QString::fromLatin1(kDawLabels[off]);
    }
    return {};
}

} // namespace

PianoKeyboardWidget::PianoKeyboardWidget(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFixedHeight(176);
    refreshFonts();
}

void PianoKeyboardWidget::setGlobalKeyRange(int keyCount, int octaveOffset) {
    gKeyCount = keyCount;
    gOctaveOffset = octaveOffset;
    recomputeVisibleRange();
}

int PianoKeyboardWidget::visibleMinMidi() { return gVisibleMinMidi; }
int PianoKeyboardWidget::visibleMaxMidi() { return gVisibleMaxMidi; }
int PianoKeyboardWidget::globalKeyCount() { return gKeyCount; }
int PianoKeyboardWidget::globalOctaveOffset() { return gOctaveOffset; }

void PianoKeyboardWidget::setKeyRange(int keyCount, int octaveOffset) {
    setGlobalKeyRange(keyCount, octaveOffset);
    resizeEvent(nullptr);
    update();
}

void PianoKeyboardWidget::resizeEvent(QResizeEvent* event) {
    if (event) QWidget::resizeEvent(event);
    int whiteCount = 0;
    for (int m = gVisibleMinMidi; m <= gVisibleMaxMidi; ++m) {
        if (!MusicTheory::isBlackKey(m)) whiteCount++;
    }
    whiteCount = std::max(7, whiteCount);
    float maxWhiteW = (gKeyCount <= 37) ? 38.0f : (gKeyCount <= 61 ? 33.0f : 29.0f);
    float availW = std::max(100.0f, static_cast<float>(width()) - 12.0f);
    float totalW = std::min(availW, static_cast<float>(whiteCount) * maxWhiteW);
    float whiteW = totalW / static_cast<float>(whiteCount);
    // Maintain authentic grand piano key proportion (~6.0 : 1 height-to-width ratio)
    int idealKeyH = std::clamp(static_cast<int>(std::round(whiteW * 6.0f)), 118, 178);
    int targetH = idealKeyH + 27; // 16px aura + 7px crimson felt + 4px bottom lip
    if (height() != targetH) {
        setFixedHeight(targetH);
    }
}

void PianoKeyboardWidget::computeKeyColumns(float widgetWidth, std::array<KeyColumn, 128>& outCols) {
    outCols.fill(KeyColumn{});
    const int minM = gVisibleMinMidi;
    const int maxM = gVisibleMaxMidi;
    int whiteCount = 0;
    for (int m = minM; m <= maxM; ++m) {
        if (!MusicTheory::isBlackKey(m)) whiteCount++;
    }
    whiteCount = std::max(7, whiteCount);

    const float maxWhiteW = (gKeyCount <= 37) ? 38.0f : (gKeyCount <= 61 ? 33.0f : 29.0f);
    const float availW = std::max(100.0f, widgetWidth - 12.0f);
    const float totalW = std::min(availW, static_cast<float>(whiteCount) * maxWhiteW);
    const float startX = (widgetWidth - totalW) * 0.5f;
    const float whiteW = totalW / static_cast<float>(whiteCount);
    const float blackW = whiteW * 0.60f;

    std::array<float, 128> whiteX{};
    int wi = 0;
    for (int m = minM; m <= maxM; ++m) {
        if (!MusicTheory::isBlackKey(m)) {
            whiteX[m] = startX + wi * whiteW;
            outCols[m] = { whiteX[m], whiteW, whiteX[m] + whiteW * 0.5f, false };
            wi++;
        }
    }
    for (int m = minM; m <= maxM; ++m) {
        if (MusicTheory::isBlackKey(m)) {
            float cx = (m - 1 >= minM) ? (whiteX[m - 1] + whiteW) : startX;
            outCols[m] = { cx - blackW * 0.5f, blackW, cx, true };
        }
    }
}

void PianoKeyboardWidget::setTheme(UiTheme theme) {
    theme_ = theme;
    refreshFonts();
    update();
}

void PianoKeyboardWidget::refreshFonts() {
    const ThemeSpec& spec = themeSpec(theme_);
    labelFont_ = chrome::readoutFont(spec, 9, QFont::DemiBold);
    capFont_ = chrome::readoutFont(spec, 9, QFont::Bold);
    pillFont_ = chrome::readoutFont(spec, 9, QFont::Bold);
}
void PianoKeyboardWidget::setShowNoteLabels(bool show) { showNoteLabels_ = show; update(); }
void PianoKeyboardWidget::setShowSolfege(bool show) { showSolfege_ = show; update(); }
void PianoKeyboardWidget::setAnimationsEnabled(bool enabled) {
    animationsEnabled_ = enabled;
    if (!enabled) halos_.clear();
    update();
}
void PianoKeyboardWidget::setSelectedScaleIndex(int idx) { selectedScaleIndex_ = idx; update(); }

void PianoKeyboardWidget::setHintNotes(const std::vector<int>& hintMidiNotes) {
    hintNotes_.fill(false);
    for (int n : hintMidiNotes) {
        if (n >= 0 && n < 128) hintNotes_[n] = true;
    }
    update();
}

void PianoKeyboardWidget::setPcKeyMap(bool enabled, int baseMidiNote, PcKeyLayout layout) {
    pcKeyMapEnabled_ = enabled;
    pcKeyBaseMidi_ = std::clamp(baseMidiNote, 24, 72);
    pcKeyLayout_ = layout;
    update();
}

void PianoKeyboardWidget::updateLiveState(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal) {
    PedalState ps{};
    ps.damperCc = sustainPedal ? 127 : 0;
    updateLiveState(keys, dt, ps);
}

void PianoKeyboardWidget::updateLiveState(const std::array<KeyVisualState, 128>& keys, float dt, const PedalState& pedals) {
    pedalState_ = pedals;
    sustainPedal_ = (pedals.damperLevel01() > 0.01f);
    hintPulsePhase_ += dt * 4.2f;
    if (hintPulsePhase_ > 6.283185f) hintPulsePhase_ -= 6.283185f;
    float fastRise = 1.0f - std::exp(-dt * 42.0f);
    float spring   = 1.0f - std::exp(-dt * 16.0f);
    float glowFade = 1.0f - std::exp(-dt * 7.5f);

    for (int m = 21; m <= 108; ++m) {
        const auto& kv = keys[m];
        auto& ka = anims_[m];
        bool active = kv.pressed || kv.sustained;

        if (kv.pressed && !ka.wasPressed) {
            ka.lastPlayback = kv.fromPlayback;
            if (animationsEnabled_) {
                halos_.push_back(Halo{
                    m, 0.0f, 0.42f + 0.25f * (kv.velocity / 127.0f),
                    0.35f + 0.65f * (kv.velocity / 127.0f), m < 60, kv.fromPlayback
                });
            }
        }
        if (kv.pressed) ka.lastPlayback = kv.fromPlayback;
        ka.wasPressed = kv.pressed;

        float targetPress = kv.pressed ? 1.0f : (kv.sustained ? 0.35f : 0.0f);
        float targetGlow  = kv.pressed ? (0.45f + 0.55f * (kv.velocity / 127.0f))
                                       : (kv.sustained ? 0.35f : 0.0f);

        if (animationsEnabled_) {
            ka.press += (targetPress - ka.press) * (kv.pressed ? fastRise : spring);
            if (ka.press < 0.002f) ka.press = 0.0f;
            ka.glow += (targetGlow - ka.glow) * (active ? fastRise : glowFade);
            if (ka.glow < 0.002f) ka.glow = 0.0f;
        } else {
            ka.press = targetPress;
            ka.glow = targetGlow;
        }
    }

    for (auto& h : halos_) h.age += dt;
    halos_.erase(std::remove_if(halos_.begin(), halos_.end(),
                                [](const Halo& h) { return h.age >= h.life; }),
                 halos_.end());
    update();
}

int PianoKeyboardWidget::hitTest(const QPointF& pt) const {
    for (const auto& g : geoms_) {
        if (g.isBlack && g.rect.contains(pt)) return g.midi;
    }
    for (const auto& g : geoms_) {
        if (!g.isBlack && g.rect.contains(pt)) return g.midi;
    }
    return -1;
}

void PianoKeyboardWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    int k = hitTest(event->position());
    if (k >= 0) {
        mousePressedKey_ = k;
        emit keyPressedByMouse(k, 92);
    }
}

void PianoKeyboardWidget::mouseMoveEvent(QMouseEvent* event) {
    int k = hitTest(event->position());
    hoveredKey_ = k;
    if (mousePressedKey_ >= 0 && k != mousePressedKey_) {
        emit keyReleasedByMouse(mousePressedKey_);
        mousePressedKey_ = k;
        if (k >= 0) emit keyPressedByMouse(k, 92);
    }
    update();
}

void PianoKeyboardWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && mousePressedKey_ >= 0) {
        emit keyReleasedByMouse(mousePressedKey_);
        mousePressedKey_ = -1;
    }
}

void PianoKeyboardWidget::leaveEvent(QEvent*) {
    hoveredKey_ = -1;
    update();
}

void PianoKeyboardWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const ThemeSpec& pal = themeSpec(theme_);
    const bool industrial = (pal.style == ThemeStyle::Industrial);
    const qreal keyRadius = static_cast<qreal>(pal.radiusKey);
    const qreal pillRadius = static_cast<qreal>(pal.radiusControl);
    geoms_.clear();
    geoms_.reserve(88);

    // Top 22px headroom reserved for subtle rising energy aura when animations are ON
    const float auraBand = 16.0f;
    const float bedTop = auraBand;
    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());

    // Fill aura strip background seamlessly with main canvas
    p.fillRect(QRectF(0, 0, W, bedTop), pal.bgCanvas);

    // Shared single-source-of-truth adaptive key columns (aspect-ratio preserved & centered on wide screens!)
    const int minM = gVisibleMinMidi;
    const int maxM = gVisibleMaxMidi;
    std::array<KeyColumn, 128> cols{};
    computeKeyColumns(W, cols);
    const float bedLeft  = cols[minM].x;
    const float bedRight = cols[maxM].x + cols[maxM].width;
    const float whiteW   = cols[minM].width;
    const float blackW   = whiteW * 0.60f;

    std::array<float, 128> whiteX{};
    std::array<float, 128> centerX{};
    std::array<float, 128> keyW{};
    for (int m = minM; m <= maxM; ++m) {
        whiteX[m]  = cols[m].x;
        centerX[m] = cols[m].centerX;
        keyW[m]    = cols[m].width;
    }

    // Subtle rising concert-brass/sapphire aura above active keys
    if (animationsEnabled_) {
        for (int m = minM; m <= maxM; ++m) {
            const auto& ka = anims_[m];
            if (ka.glow <= 0.03f) continue;
            QColor col = industrial
                ? pal.accentBg
                : (ka.lastPlayback ? pal.notePlayback : (m < 60 ? pal.handLeft : pal.handRight));
            QLinearGradient g(0, bedTop, 0, 0);
            QColor c0 = col; c0.setAlphaF(ka.glow * 0.45f);
            QColor c1 = col; c1.setAlphaF(0.0);
            g.setColorAt(0.0, c0);
            g.setColorAt(1.0, c1);
            p.fillRect(QRectF(centerX[m] - keyW[m] * 0.52f, 0, keyW[m] * 1.04f, bedTop), g);
        }
        for (const auto& h : halos_) {
            if (h.midi < minM || h.midi > maxM) continue;
            float t = std::clamp(h.age / h.life, 0.0f, 1.0f);
            float inv = 1.0f - t;
            float y = bedTop - 2.0f - easeOutCubic(t) * (auraBand - 2.0f);
            QColor col = industrial
                ? pal.accentBg
                : (h.isPlayback ? pal.notePlayback : (h.isLeft ? pal.handLeft : pal.handRight));
            col.setAlphaF(inv * inv * 0.7f * h.strength);
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawEllipse(QPointF(centerX[h.midi], y), keyW[h.midi] * 0.45f, 2.2f);
        }
    }

    // Keyboard bed & classic crimson felt strip framed cleanly around the 88 keys
    p.fillRect(QRectF(0, bedTop, W, H - bedTop), pal.bgSurface);
    p.setPen(QPen(pal.borderHairline, 1.0));
    p.drawLine(QPointF(0, bedTop), QPointF(W, bedTop));

    QLinearGradient feltGrad(0, bedTop + 1, 0, bedTop + 7);
    if (sustainPedal_) {
        feltGrad.setColorAt(0.0, pal.accentBg.darker(115));
        feltGrad.setColorAt(1.0, pal.accentBg);
    } else {
        feltGrad.setColorAt(0.0, pal.keyFelt.darker(135));
        feltGrad.setColorAt(1.0, pal.keyFelt);
    }
    p.fillRect(QRectF(bedLeft, bedTop + 1, bedRight - bedLeft, 6.0f), feltGrad);

    // Sleek piano-lacquer side cheek-blocks when centered on wide/fullscreen displays
    if (bedLeft > 10.0f) {
        QColor trimCol = pal.borderHairline;
        p.setPen(QPen(trimCol, 1.0));
        p.drawLine(QPointF(bedLeft - 1.0f, bedTop), QPointF(bedLeft - 1.0f, H));
        p.drawLine(QPointF(bedRight + 1.0f, bedTop), QPointF(bedRight + 1.0f, H));
    }

    if (sustainPedal_ || pedalState_.isSostenutoDown() || pedalState_.softCc >= 16) {
        QStringList pedParts;
        if (pedalState_.softCc >= 16) pedParts << QStringLiteral("柔音");
        if (pedalState_.isSostenutoDown()) pedParts << QStringLiteral("持音");
        if (sustainPedal_) {
            int pct = static_cast<int>(std::round(pedalState_.damperLevel01() * 100.0f));
            pedParts << (pedalState_.isHalfPedalZone()
                ? QStringLiteral("半踏板 %1%").arg(pct)
                : QStringLiteral("延音 ●"));
        }
        QString pedText = pedParts.join(QStringLiteral(" · "));
        float pillW = std::max(72.0f, static_cast<float>(pedText.size()) * 11.0f + 16.0f);
        QRectF pedPill(W * 0.5f - pillW * 0.5f, 1.0f, pillW, 14.0f);
        p.setPen(QPen(pal.accentBg, 1.0));
        p.setBrush(pal.bgElevated);
        p.drawRoundedRect(pedPill, pillRadius, pillRadius);
        p.setFont(pillFont_);
        p.setPen(pal.accentBg);
        p.drawText(pedPill, Qt::AlignCenter, pedText);
    }

    const float keyTop = bedTop + 7.0f;
    const float keyH = std::max(40.0f, H - keyTop - 4.0f);
    const float blackH = keyH * 0.62f;

    p.setFont(labelFont_);

    // Pass 1: White ivory keys
    for (int m = minM; m <= maxM; ++m) {
        if (MusicTheory::isBlackKey(m)) continue;
        const auto& ka = anims_[m];
        float kx = whiteX[m];
        QRectF hitR(kx + 0.5f, keyTop, whiteW - 1.0f, keyH);
        geoms_.push_back(KeyGeom{ m, false, hitR });

        float shift = ka.press * 2.6f;
        QRectF kr(kx + 0.5f, keyTop + shift * 0.35f, whiteW - 1.0f, keyH - (1.0f - ka.press) * 2.4f);

        // 3D bottom lip (concert only; industrial keys stay flat)
        if (!industrial && ka.press < 0.95f) {
            QColor lip = pal.keyWhiteLip;
            lip.setAlphaF(0.75f * (1.0f - ka.press));
            p.setPen(Qt::NoPen);
            p.setBrush(lip);
            p.drawRoundedRect(QRectF(kr.left(), kr.bottom() - 3.5f, kr.width(), keyTop + keyH - (kr.bottom() - 3.5f)), keyRadius, keyRadius);
        }

        const QColor activeCol = industrial
            ? pal.accentBg
            : (ka.lastPlayback ? pal.notePlayback : (m < 60 ? pal.handLeft : pal.handRight));
        const QColor baseTop = (hoveredKey_ == m && ka.glow < 0.05f) ? pal.keyWhiteTop.lighter(104) : pal.keyWhiteTop;
        const QColor topC = mixColor(baseTop, activeCol, ka.glow * 0.85f);
        const bool fillLight = isLightColor(topC);

        p.setPen(QPen(pal.keyWhiteBorder, industrial ? 1.0 : 0.75));
        if (industrial) {
            p.setBrush(topC);
        } else {
            const QColor botC = mixColor(pal.keyWhiteBottom, activeCol.darker(112), ka.glow * 0.88f);
            QLinearGradient kg(0, kr.top(), 0, kr.bottom());
            kg.setColorAt(0.0, topC);
            kg.setColorAt(1.0, botC);
            p.setBrush(kg);
        }
        p.drawRoundedRect(kr, keyRadius, keyRadius);

        if (!industrial && ka.press > 0.05f) {
            QLinearGradient sh(0, kr.top(), 0, kr.top() + 10.0f);
            QColor shadow = pal.middleC;
            shadow.setAlpha(static_cast<int>(45 * ka.press));
            sh.setColorAt(0.0, shadow);
            QColor shadowEnd = pal.middleC;
            shadowEnd.setAlpha(0);
            sh.setColorAt(1.0, shadowEnd);
            p.fillRect(QRectF(kr.left() + 1, kr.top(), kr.width() - 2, 10.0f), sh);
        }

        if (hintNotes_[m] && ka.glow < 0.25f) {
            float pulse = animationsEnabled_ ? (0.48f + 0.34f * std::sin(hintPulsePhase_)) : 0.72f;
            QColor hc = pal.middleC;
            hc.setAlphaF(pulse);
            p.setPen(QPen(pal.middleC, 1.8));
            p.setBrush(hc);
            p.drawRoundedRect(kr.adjusted(1.5, 1.5, -1.5, -1.5), keyRadius, keyRadius);
        } else if (MusicTheory::isNoteInScale(m, selectedScaleIndex_) && ka.glow < 0.15f) {
            p.fillRect(QRectF(kr.left() + 2, kr.bottom() - 24, kr.width() - 4, 21), pal.scaleHint);
        }

        if (m == 60) {
            p.setPen(Qt::NoPen);
            p.setBrush(fillLight ? pal.middleC : pal.accentFg);
            p.drawEllipse(QPointF(kr.center().x(), kr.bottom() - 23.0f), 3.3f, 3.3f);
        }

        if (pcKeyMapEnabled_) {
            QString keyCap = pcKeyLabelForMidi(m, pcKeyBaseMidi_, pcKeyLayout_);
            if (!keyCap.isEmpty()) {
                const bool capActive = ka.glow > 0.35f;
                float capW = std::min(16.0f, whiteW - 4.0f);
                float capH = 14.0f;
                float capY = (m == 60) ? (kr.bottom() - 44.0f) : (kr.bottom() - 36.0f);
                QRectF capR(kr.center().x() - capW * 0.5f, capY, capW, capH);
                p.setPen(QPen(capActive ? pal.accentFg : pal.keyCapText, 0.9));
                p.setBrush(capActive ? pal.accentBg : pal.keyCapBg);
                p.drawRoundedRect(capR, keyRadius, keyRadius);
                p.setFont(capFont_);
                p.setPen(capActive ? pal.accentFg : pal.keyCapText);
                p.drawText(capR, Qt::AlignCenter, keyCap);
                p.setFont(labelFont_);
            }
        }

        const bool isC = (m % 12 == 0);
        if (showNoteLabels_ && (isC || whiteW >= 20.0f || ka.glow > 0.15f)) {
            NoteInfo ni = MusicTheory::getNoteInfo(m, false);
            QString lbl = isC ? QString::fromStdWString(ni.nameSharp)
                              : QString::fromStdWString(showSolfege_ ? ni.solfege : MusicTheory::pitchClassName(ni.pitchClass, false));
            const QColor labelCol = (ka.glow > 0.45f)
                ? (fillLight ? pal.keyLabel : pal.accentFg)
                : (isC ? pal.middleC : pal.keyLabel);
            p.setPen(labelCol);
            p.drawText(QRectF(kr.left(), kr.bottom() - 17, kr.width(), 15), Qt::AlignCenter, lbl);
        }
    }

    // Pass 2: Matte ebony black keys
    for (int m = minM; m <= maxM; ++m) {
        if (!MusicTheory::isBlackKey(m)) continue;
        const auto& ka = anims_[m];
        float bx = centerX[m] - blackW * 0.5f;
        QRectF hitR(bx, keyTop, blackW, blackH);
        geoms_.push_back(KeyGeom{ m, true, hitR });

        float shift = ka.press * 2.2f;
        // Drop shadow (concert only; industrial keys stay flat)
        if (!industrial) {
            p.setPen(Qt::NoPen);
            QColor shadow = pal.middleC;
            shadow.setAlpha(static_cast<int>(78 * (1.0f - ka.press * 0.55f)));
            p.setBrush(shadow);
            p.drawRoundedRect(QRectF(bx + 1.5f, keyTop + 2.0f, blackW + 1.5f, blackH + 2.5f), keyRadius, keyRadius);
        }

        QRectF kr(bx, keyTop + shift * 0.35f, blackW, blackH + shift * 0.25f);
        const QColor activeCol = industrial
            ? pal.keyCapText
            : (ka.lastPlayback ? pal.notePlayback : (m < 60 ? pal.handLeft : pal.handRight));
        const QColor topC = mixColor((hoveredKey_ == m && ka.glow < 0.05f) ? pal.keyBlackTop.lighter(130) : pal.keyBlackTop,
                                     activeCol, ka.glow * 0.90f);

        p.setPen(Qt::NoPen);
        if (industrial) {
            p.setBrush(topC);
        } else {
            const QColor botC = mixColor(pal.keyBlackBottom, activeCol.darker(120), ka.glow * 0.92f);
            QLinearGradient bg(0, kr.top(), 0, kr.bottom());
            bg.setColorAt(0.0, topC);
            bg.setColorAt(1.0, botC);
            p.setBrush(bg);
        }
        p.drawRoundedRect(kr, keyRadius, keyRadius);

        // Front bevel sheen (concert only)
        if (!industrial) {
            QColor bevel = pal.keyWhiteTop;
            bevel.setAlpha(static_cast<int>(30 * (1.0f - ka.press * 0.5f)));
            p.fillRect(QRectF(kr.left() + 2, kr.bottom() - 6.5f, kr.width() - 4, 4.5f), bevel);
        }

        if (hintNotes_[m] && ka.glow < 0.25f) {
            float pulse = animationsEnabled_ ? (0.55f + 0.35f * std::sin(hintPulsePhase_)) : 0.80f;
            QColor hc = pal.keyCapText;
            hc.setAlphaF(pulse);
            p.setPen(QPen(pal.keyCapText, 1.6));
            p.setBrush(hc);
            p.drawRoundedRect(kr.adjusted(1, 1, -1, -1), keyRadius, keyRadius);
        } else if (MusicTheory::isNoteInScale(m, selectedScaleIndex_) && ka.glow < 0.15f) {
            QColor scaleDot = pal.scaleHint;
            scaleDot.setAlpha(255);
            if (luminanceOf(scaleDot) < 0.35) scaleDot = pal.keyCapText;
            p.setPen(Qt::NoPen);
            p.setBrush(scaleDot);
            p.drawEllipse(QPointF(centerX[m], kr.bottom() - 12.0f), 2.8f, 2.8f);
        }

        if (pcKeyMapEnabled_) {
            QString keyCap = pcKeyLabelForMidi(m, pcKeyBaseMidi_, pcKeyLayout_);
            if (!keyCap.isEmpty()) {
                const bool capActive = ka.glow > 0.35f;
                float capW = std::min(13.0f, blackW - 2.0f);
                float capH = 13.0f;
                QRectF capR(centerX[m] - capW * 0.5f, kr.bottom() - 22.0f, capW, capH);
                p.setPen(QPen(capActive ? pal.accentFg : pal.keyCapText, 0.8));
                p.setBrush(capActive ? pal.accentBg : pal.keyCapBg);
                p.drawRoundedRect(capR, keyRadius, keyRadius);
                p.setFont(capFont_);
                p.setPen(capActive ? pal.accentFg : pal.keyCapText);
                p.drawText(capR, Qt::AlignCenter, keyCap);
                p.setFont(labelFont_);
            }
        }
    }
}

} // namespace piano::qtui
