#pragma once

#include "theme_tokens.h"

#include <QFrame>
#include <QPainterPath>
#include <QFont>

class QPainter;

namespace piano::qtui {

enum class ChromeRole {
    Backdrop,   // main-window / dialog background: grid only
    DrawerShell,// drawer shell: grid + outer-corner chamfer + four brackets
    WizardCard, // wizard / form cards: chamfer only
    Readout     // status readout card: chamfer + four brackets
};

enum ChamferCorner : int {
    TopLeft = 1,
    TopRight = 2,
    BottomRight = 4,
    BottomLeft = 8,
    AllCorners = TopLeft | TopRight | BottomRight | BottomLeft
};

inline constexpr int kChamferDiagonal = TopRight | BottomLeft;

// 45-degree chamfered rectangle (or a normal rounded rect when chamfer == 0).
QPainterPath chamferedPath(const QRectF& rect, qreal chamfer, int corners, qreal radius);

// Reusable self-painted chrome surface.  It is intentionally only used for
// static key containers (drawer shell, wizard cards, readout cards); it is
// never used for the staff, waterfall, keyboard, charts or high-frequency
// widgets.  Generic QSS cards keep using radiusPanel.
class ChromeFrame : public QFrame {
public:
    explicit ChromeFrame(ChromeRole role = ChromeRole::WizardCard, QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    UiTheme theme() const { return theme_; }
    void setRole(ChromeRole role);
    void setChamferCorners(int corners);
    void setHighlighted(bool highlighted);

    QPainterPath shapePath() const;
    bool hitTest(const QPointF& point) const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    UiTheme theme_ = kDefaultTheme;
    ChromeRole role_ = ChromeRole::WizardCard;
    int chamferCorners_ = kChamferDiagonal;
    bool highlighted_ = false;
};

namespace chrome {

bool roleAllowsGrid(ChromeRole role);
bool roleAllowsBrackets(ChromeRole role);

// Paint a solid, optionally grid-backed dialog/main backdrop.  Never called
// by staff or waterfall code.
void paintBackdrop(QPainter& painter, const QRectF& rect, const ThemeSpec& spec);
void paintStructuralGrid(QPainter& painter, const QRectF& rect, const ThemeSpec& spec);
void paintCornerBrackets(QPainter& painter, const QRectF& rect, const ThemeSpec& spec);

// Cached-family font helper for painted numeric readouts.  When
// useMonoReadouts is false it returns the normal UI family.
QFont readoutFont(const ThemeSpec& spec, int pixelSize, int weight = QFont::DemiBold);

} // namespace chrome

} // namespace piano::qtui
