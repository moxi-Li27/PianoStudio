#include "toggle_switch.h"

#include <QPainter>
#include <QVariantAnimation>

namespace piano::qtui {

ToggleSwitch::ToggleSwitch(QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(42, 22);
    setFocusPolicy(Qt::NoFocus);

    anim_ = new QVariantAnimation(this);
    anim_->setDuration(140);
    anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        thumbPos_ = v.toReal();
        update();
    });
}

void ToggleSwitch::setTheme(UiTheme theme) {
    theme_ = theme;
    update();
}

void ToggleSwitch::setIsToggled(bool checked) {
    if (isChecked() == checked) {
        thumbPos_ = checked ? 1.0 : 0.0;
        update();
        return;
    }
    blockSignals(true);
    setChecked(checked);
    blockSignals(false);
    thumbPos_ = checked ? 1.0 : 0.0;
    update();
}

void ToggleSwitch::nextCheckState() {
    QAbstractButton::nextCheckState();
    anim_->stop();
    anim_->setStartValue(thumbPos_);
    anim_->setEndValue(isChecked() ? 1.0 : 0.0);
    anim_->start();
}

void ToggleSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto pal = getPalette(theme_);
    QRectF track = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    qreal r = track.height() * 0.5;

    QColor trackCol = isChecked() ? pal.accentBrass : pal.bgControl;
    QColor borderCol = isChecked() ? pal.accentBrass : pal.borderHairline;
    if (!isEnabled()) {
        trackCol.setAlphaF(0.45);
        borderCol.setAlphaF(0.45);
    }

    p.setPen(QPen(borderCol, 1.0));
    p.setBrush(trackCol);
    p.drawRoundedRect(track, r, r);

    qreal margin = 3.0;
    qreal diameter = track.height() - margin * 2.0;
    qreal xMin = track.left() + margin;
    qreal xMax = track.right() - margin - diameter;
    qreal tx = xMin + (xMax - xMin) * thumbPos_;

    QColor thumbCol = isChecked()
        ? (theme_ == UiTheme::ObsidianDark ? QColor("#12110F") : QColor("#FFFDFA"))
        : pal.textSecondary;
    p.setPen(Qt::NoPen);
    p.setBrush(thumbCol);
    p.drawEllipse(QRectF(tx, track.top() + margin, diameter, diameter));
}

} // namespace piano::qtui
