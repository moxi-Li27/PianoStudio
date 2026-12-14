#pragma once

#include "hardware_expression.h"
#include "theme_tokens.h"

#include <QFont>
#include <QWidget>

namespace piano::qtui {

// Interactive visual Velocity Curve calibrator with draggable P1/P2 spline handles
// and live incoming MIDI velocity hit indicator.
class VelocityCurveWidget : public QWidget {
    Q_OBJECT
public:
    explicit VelocityCurveWidget(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setProfile(const VelocityCurveProfile& profile);
    const VelocityCurveProfile& profile() const { return profile_; }

    // Flash live incoming hit velocity (rawVel 1..127 -> mappedVel 1..127)
    void showLiveHit(int rawVelocity, int mappedVelocity);

signals:
    void profileChanged(const VelocityCurveProfile& profile);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void refreshFonts();
    QRectF plotRect() const;
    QPointF normToPixel(float nx, float ny) const;
    QPointF pixelToNorm(const QPointF& pt) const;

    UiTheme theme_ = UiTheme::ConcertDark;
    QFont tagFont_;
    QFont axisFont_;
    VelocityCurveProfile profile_ = VelocityCurveProfile::fromPreset(VelocityPreset::Normal);
    int draggingHandle_ = 0; // 0=none, 1=P1, 2=P2
    int lastRawVel_ = 0;
    int lastMappedVel_ = 0;
};

} // namespace piano::qtui
