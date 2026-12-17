#include "theme_chrome.h"

#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {

constexpr qreal kGridStep = 24.0;
constexpr qreal kBracketInset = 5.0;
constexpr qreal kBracketLength = 8.0;

QColor fillForRole(ChromeRole role, const ThemeSpec& spec) {
    switch (role) {
        case ChromeRole::Backdrop: return spec.bgCanvas;
        case ChromeRole::DrawerShell: return spec.bgSurface;
        case ChromeRole::WizardCard:
        case ChromeRole::Readout: return spec.bgElevated;
    }
    return spec.bgElevated;
}

bool hasCorner(int corners, int corner) {
    return (corners & corner) != 0;
}

} // namespace

QPainterPath chamferedPath(const QRectF& rect, qreal chamfer, int corners, qreal radius) {
    QPainterPath path;
    if (rect.width() <= 0.0 || rect.height() <= 0.0) return path;

    const qreal x = rect.left();
    const qreal y = rect.top();
    const qreal w = rect.width();
    const qreal h = rect.height();
    const qreal maxChamfer = std::min(w, h) * 0.5;
    const qreal c = std::clamp(chamfer, 0.0, maxChamfer);

    if (c <= 0.01) {
        const qreal r = std::clamp(radius, 0.0, std::min(w, h) * 0.5);
        if (r > 0.01) path.addRoundedRect(rect, r, r);
        else path.addRect(rect);
        return path;
    }

    const bool tl = hasCorner(corners, TopLeft);
    const bool tr = hasCorner(corners, TopRight);
    const bool br = hasCorner(corners, BottomRight);
    const bool bl = hasCorner(corners, BottomLeft);

    QPolygonF poly;
    if (tl) poly << QPointF(x + c, y); else poly << QPointF(x, y);
    if (tr) poly << QPointF(x + w - c, y) << QPointF(x + w, y + c);
    else poly << QPointF(x + w, y);
    if (br) poly << QPointF(x + w, y + h - c) << QPointF(x + w - c, y + h);
    else poly << QPointF(x + w, y + h);
    if (bl) poly << QPointF(x + c, y + h) << QPointF(x, y + h - c);
    else poly << QPointF(x, y + h);
    if (tl) poly << QPointF(x, y + c);

    path.addPolygon(poly);
    path.closeSubpath();
    return path;
}

ChromeFrame::ChromeFrame(ChromeRole role, QWidget* parent)
    : QFrame(parent), role_(role) {
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, false);
    setAutoFillBackground(false);
    if (role == ChromeRole::DrawerShell) chamferCorners_ = AllCorners;
    else if (role == ChromeRole::Backdrop) chamferCorners_ = 0;
    else chamferCorners_ = kChamferDiagonal;
}

void ChromeFrame::setTheme(UiTheme theme) {
    theme_ = theme;
    update();
}

void ChromeFrame::setRole(ChromeRole role) {
    role_ = role;
    update();
}

void ChromeFrame::setChamferCorners(int corners) {
    chamferCorners_ = corners;
    update();
}

void ChromeFrame::setHighlighted(bool highlighted) {
    highlighted_ = highlighted;
    update();
}

QPainterPath ChromeFrame::shapePath() const {
    const ThemeSpec& spec = themeSpec(theme_);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (role_ == ChromeRole::Backdrop) {
        QPainterPath path;
        path.addRect(QRectF(rect()));
        return path;
    }
    return chamferedPath(r, spec.chamferSize, chamferCorners_, spec.radiusPanel);
}

bool ChromeFrame::hitTest(const QPointF& point) const {
    return shapePath().contains(point);
}

void ChromeFrame::paintEvent(QPaintEvent*) {
    const ThemeSpec& spec = themeSpec(theme_);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (role_ == ChromeRole::Backdrop) {
        chrome::paintBackdrop(p, QRectF(rect()), spec);
        return;
    }

    const QPainterPath path = shapePath();
    const QColor fill = fillForRole(role_, spec);
    p.fillPath(path, fill);

    if (chrome::roleAllowsGrid(role_) && spec.showGridOverlay) {
        p.save();
        p.setClipPath(path);
        chrome::paintStructuralGrid(p, QRectF(rect()), spec);
        p.restore();
    }

    QColor borderColor = spec.borderHairline;
    qreal borderWidth = spec.borderWidth;
    if (highlighted_) {
        borderColor = spec.accentBg;
        borderWidth = 2.0;
    }
    p.setPen(QPen(borderColor, borderWidth));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);

    if (chrome::roleAllowsBrackets(role_) && spec.showCornerBrackets) {
        chrome::paintCornerBrackets(p, QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), spec);
    }
}

namespace chrome {

bool roleAllowsGrid(ChromeRole role) {
    return role == ChromeRole::Backdrop || role == ChromeRole::DrawerShell;
}

bool roleAllowsBrackets(ChromeRole role) {
    return role == ChromeRole::DrawerShell || role == ChromeRole::Readout;
}

void paintStructuralGrid(QPainter& painter, const QRectF& rect, const ThemeSpec& spec) {
    if (!spec.showGridOverlay || spec.gridLine.alpha() == 0) return;
    if (rect.width() <= 0.0 || rect.height() <= 0.0) return;

    painter.save();
    QPen pen(spec.gridLine, 0);
    pen.setCosmetic(true);
    painter.setPen(pen);
    const qreal left = std::ceil(rect.left() / kGridStep) * kGridStep;
    const qreal top = std::ceil(rect.top() / kGridStep) * kGridStep;
    for (qreal x = left; x <= rect.right(); x += kGridStep) {
        painter.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    }
    for (qreal y = top; y <= rect.bottom(); y += kGridStep) {
        painter.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
    painter.restore();
}

void paintCornerBrackets(QPainter& painter, const QRectF& rect, const ThemeSpec& spec) {
    if (!spec.showCornerBrackets) return;
    if (rect.width() < 24.0 || rect.height() < 24.0) return;

    painter.save();
    QPen pen(spec.accentBg, 0);
    pen.setCosmetic(true);
    painter.setPen(pen);

    const qreal l = rect.left() + kBracketInset;
    const qreal r = rect.right() - kBracketInset;
    const qreal t = rect.top() + kBracketInset;
    const qreal b = rect.bottom() - kBracketInset;
    const qreal len = kBracketLength;

    // Top-left
    painter.drawLine(QPointF(l, t), QPointF(l + len, t));
    painter.drawLine(QPointF(l, t), QPointF(l, t + len));
    // Top-right
    painter.drawLine(QPointF(r, t), QPointF(r - len, t));
    painter.drawLine(QPointF(r, t), QPointF(r, t + len));
    // Bottom-right
    painter.drawLine(QPointF(r, b), QPointF(r - len, b));
    painter.drawLine(QPointF(r, b), QPointF(r, b - len));
    // Bottom-left
    painter.drawLine(QPointF(l, b), QPointF(l + len, b));
    painter.drawLine(QPointF(l, b), QPointF(l, b - len));
    painter.restore();
}

void paintBackdrop(QPainter& painter, const QRectF& rect, const ThemeSpec& spec) {
    painter.fillRect(rect, spec.bgCanvas);
    paintStructuralGrid(painter, rect, spec);
}

QFont readoutFont(const ThemeSpec& spec, int pixelSize, int weight) {
    QFont font;
    if (spec.useMonoReadouts) {
        font.setFamilies({ QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"), QStringLiteral("Courier New") });
    } else {
        font.setFamilies({ QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI") });
    }
    font.setPixelSize(std::max(1, pixelSize));
    font.setWeight(static_cast<QFont::Weight>(weight));
    return font;
}

} // namespace chrome

} // namespace piano::qtui
