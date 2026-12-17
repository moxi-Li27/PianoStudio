#include "velocity_curve_widget.h"
#include "theme_chrome.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

VelocityCurveWidget::VelocityCurveWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(260, 220);
    setMouseTracking(true);
    refreshFonts();
}

void VelocityCurveWidget::setTheme(UiTheme theme) {
    theme_ = theme;
    refreshFonts();
    update();
}

void VelocityCurveWidget::refreshFonts() {
    const ThemeSpec& spec = themeSpec(theme_);
    tagFont_ = chrome::readoutFont(spec, 11, QFont::DemiBold);
    axisFont_ = chrome::readoutFont(spec, 11, QFont::Normal);
}

void VelocityCurveWidget::setProfile(const VelocityCurveProfile& profile) {
    profile_ = profile;
    profile_.clampControlPoints();
    update();
}

void VelocityCurveWidget::showLiveHit(int rawVelocity, int mappedVelocity) {
    lastRawVel_ = std::clamp(rawVelocity, 0, 127);
    lastMappedVel_ = std::clamp(mappedVelocity, 0, 127);
    update();
}

QRectF VelocityCurveWidget::plotRect() const {
    return QRectF(36.0, 14.0, std::max(60.0, width() - 52.0), std::max(60.0, height() - 42.0));
}

QPointF VelocityCurveWidget::normToPixel(float nx, float ny) const {
    QRectF r = plotRect();
    return QPointF(r.left() + nx * r.width(), r.bottom() - ny * r.height());
}

QPointF VelocityCurveWidget::pixelToNorm(const QPointF& pt) const {
    QRectF r = plotRect();
    float nx = static_cast<float>((pt.x() - r.left()) / std::max(1.0, r.width()));
    float ny = static_cast<float>((r.bottom() - pt.y()) / std::max(1.0, r.height()));
    return QPointF(std::clamp(nx, 0.0f, 1.0f), std::clamp(ny, 0.0f, 1.0f));
}

void VelocityCurveWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    QPointF p1 = normToPixel(profile_.p1x, profile_.p1y);
    QPointF p2 = normToPixel(profile_.p2x, profile_.p2y);
    double d1 = std::hypot(event->position().x() - p1.x(), event->position().y() - p1.y());
    double d2 = std::hypot(event->position().x() - p2.x(), event->position().y() - p2.y());
    if (d1 <= 16.0 && d1 <= d2) {
        draggingHandle_ = 1;
    } else if (d2 <= 16.0) {
        draggingHandle_ = 2;
    } else {
        draggingHandle_ = 0;
    }
}

void VelocityCurveWidget::mouseMoveEvent(QMouseEvent* event) {
    if (draggingHandle_ == 0) {
        QPointF p1 = normToPixel(profile_.p1x, profile_.p1y);
        QPointF p2 = normToPixel(profile_.p2x, profile_.p2y);
        double d1 = std::hypot(event->position().x() - p1.x(), event->position().y() - p1.y());
        double d2 = std::hypot(event->position().x() - p2.x(), event->position().y() - p2.y());
        setCursor((d1 <= 16.0 || d2 <= 16.0) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        return;
    }

    QPointF n = pixelToNorm(event->position());
    profile_.preset = VelocityPreset::Custom;
    if (draggingHandle_ == 1) {
        profile_.p1x = std::clamp(static_cast<float>(n.x()), 0.08f, profile_.p2x - 0.10f);
        profile_.p1y = std::clamp(static_cast<float>(n.y()), 0.04f, profile_.p2y);
    } else if (draggingHandle_ == 2) {
        profile_.p2x = std::clamp(static_cast<float>(n.x()), profile_.p1x + 0.10f, 0.92f);
        profile_.p2y = std::clamp(static_cast<float>(n.y()), profile_.p1y, 0.98f);
    }
    profile_.clampControlPoints();
    update();
    emit profileChanged(profile_);
}

void VelocityCurveWidget::mouseReleaseEvent(QMouseEvent*) {
    draggingHandle_ = 0;
}

void VelocityCurveWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const ThemeSpec& pal = themeSpec(theme_);
    QRectF r = plotRect();

    // Background card
    p.setPen(QPen(pal.borderHairline, 1.0));
    p.setBrush(pal.bgCanvas);
    p.drawRoundedRect(r.adjusted(-4, -4, 4, 4), pal.radiusPanel, pal.radiusPanel);

    // Subtle 4x4 grid
    QColor gridCol = pal.borderHairline;
    gridCol.setAlpha(110);
    p.setPen(QPen(gridCol, 0.8));
    for (int i = 1; i <= 3; ++i) {
        float t = i / 4.0f;
        p.drawLine(QPointF(r.left() + t * r.width(), r.top()),
                   QPointF(r.left() + t * r.width(), r.bottom()));
        p.drawLine(QPointF(r.left(), r.bottom() - t * r.height()),
                   QPointF(r.right(), r.bottom() - t * r.height()));
    }

    // Linear diagonal reference
    QPen refPen(pal.textMuted, 1.0, Qt::DashLine);
    p.setPen(refPen);
    p.drawLine(normToPixel(0.0f, 0.0f), normToPixel(1.0f, 1.0f));

    // Shaded area under curve + smooth spline
    QPainterPath curve;
    constexpr int kSteps = 64;
    for (int i = 0; i <= kSteps; ++i) {
        float x = static_cast<float>(i) / kSteps;
        float y = profile_.evaluateNormalized(x);
        QPointF pt = normToPixel(x, y);
        if (i == 0) curve.moveTo(pt);
        else curve.lineTo(pt);
    }
    QPainterPath area = curve;
    area.lineTo(normToPixel(1.0f, 0.0f));
    area.lineTo(normToPixel(0.0f, 0.0f));
    area.closeSubpath();

    p.setPen(Qt::NoPen);
    p.setBrush(pal.accentSoft);
    p.drawPath(area);

    p.setPen(QPen(pal.accentBg, 2.4));
    p.setBrush(Qt::NoBrush);
    p.drawPath(curve);

    // Live hit indicator dot
    if (lastRawVel_ > 0) {
        float rx = lastRawVel_ / 127.0f;
        float ry = lastMappedVel_ / 127.0f;
        QPointF hitPt = normToPixel(rx, ry);
        QColor guideC = pal.handLeft;
        guideC.setAlpha(120);
        p.setPen(QPen(guideC, 1.0, Qt::DotLine));
        p.drawLine(QPointF(hitPt.x(), r.bottom()), hitPt);
        p.drawLine(QPointF(r.left(), hitPt.y()), hitPt);

        p.setPen(QPen(pal.accentFg, 1.5));
        p.setBrush(pal.handLeft);
        p.drawEllipse(hitPt, 5.5, 5.5);
    }

    // Draggable control points P1, P2
    auto drawHandle = [&](float nx, float ny, bool active, const QString& tag) {
        QPointF pt = normToPixel(nx, ny);
        p.setPen(QPen(active ? pal.accentFg : pal.accentBg, 2.0));
        p.setBrush(active ? pal.accentBg : pal.bgElevated);
        p.drawEllipse(pt, active ? 7.5 : 6.5, active ? 7.5 : 6.5);
        p.setFont(tagFont_);
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(pt.x() + 9, pt.y() - 10, 32, 18), Qt::AlignLeft | Qt::AlignVCenter, tag);
    };
    drawHandle(profile_.p1x, profile_.p1y, draggingHandle_ == 1, QStringLiteral("轻"));
    drawHandle(profile_.p2x, profile_.p2y, draggingHandle_ == 2, QStringLiteral("重"));

    // Axis labels
    p.setFont(axisFont_);
    p.setPen(pal.textMuted);
    p.drawText(QRectF(r.left(), r.bottom() + 6, r.width(), 18), Qt::AlignCenter,
               QStringLiteral("按键盘原始力度 (轻 → 重)"));
    p.save();
    p.translate(14, r.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-70, -10, 140, 18), Qt::AlignCenter, QStringLiteral("输出响度"));
    p.restore();
}

} // namespace piano::qtui
