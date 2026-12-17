#pragma once

#include "theme_chrome.h"
#include "theme_tokens.h"

#include <QFont>
#include <QPainter>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

// Pro Audio Velocity Balance Meter with Smooth Decay & Peak Hold Needle
class VelocityMeterWidget : public QWidget {
public:
    VelocityMeterWidget(const QString& label, bool isLeft, QWidget* parent = nullptr)
        : QWidget(parent), label_(label), isLeft_(isLeft) {
        setFixedHeight(20);
        font_ = chrome::readoutFont(themeSpec(theme_), 11, QFont::DemiBold);
    }

    void setTheme(UiTheme t) {
        theme_ = t;
        font_ = chrome::readoutFont(themeSpec(theme_), 11, QFont::DemiBold);
        update();
    }
    void updateLevel(float target01, float dt) {
        if (target01 > level_) {
            level_ += (target01 - level_) * (1.0f - std::exp(-dt * 28.0f));
        } else {
            level_ *= std::exp(-dt * 3.8f);
            if (level_ < 0.003f) level_ = 0.0f;
        }
        if (level_ >= peak_) {
            peak_ = level_;
            holdSec_ = 0.65f;
        } else if (holdSec_ > 0.0f) {
            holdSec_ -= dt;
        } else {
            peak_ *= std::exp(-dt * 2.8f);
            if (peak_ < 0.004f) peak_ = 0.0f;
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const ThemeSpec& pal = themeSpec(theme_);
        QColor barCol = isLeft_ ? pal.handLeft : pal.handRight;

        p.setFont(font_);
        p.setPen(barCol);
        p.drawText(QRectF(0, 0, 52, height()), Qt::AlignLeft | Qt::AlignVCenter, label_);

        QRectF track(56, 5, std::max(20, width() - 60), height() - 10);
        p.setPen(QPen(pal.borderHairline, 0.8));
        p.setBrush(pal.bgControl);
        p.drawRoundedRect(track, pal.radiusControl, pal.radiusControl);

        if (level_ > 0.005f) {
            QRectF fill(track.left(), track.top(), track.width() * std::clamp(level_, 0.0f, 1.0f), track.height());
            p.setPen(Qt::NoPen);
            p.setBrush(barCol);
            p.drawRoundedRect(fill, pal.radiusControl, pal.radiusControl);
        }
        if (peak_ > 0.02f) {
            double px = track.left() + track.width() * std::clamp(peak_, 0.0f, 1.0f);
            p.setPen(Qt::NoPen);
            p.setBrush(pal.textPrimary);
            p.drawRect(QRectF(px - 1.2, track.top() - 1, 2.4, track.height() + 2));
        }
    }

private:
    QString label_;
    bool isLeft_ = true;
    UiTheme theme_ = UiTheme::ConcertDark;
    QFont font_;
    float level_ = 0.0f;
    float peak_ = 0.0f;
    float holdSec_ = 0.0f;
};

} // namespace piano::qtui
