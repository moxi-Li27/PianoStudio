#pragma once

#include "theme_tokens.h"

#include <QAbstractButton>

class QVariantAnimation;

namespace piano::qtui {

class ToggleSwitch : public QAbstractButton {
    Q_OBJECT
public:
    explicit ToggleSwitch(QWidget* parent = nullptr);

    void setIsToggled(bool checked);
    bool isToggled() const { return isChecked(); }
    void setTheme(UiTheme theme);

    QSize sizeHint() const override { return QSize(42, 22); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void nextCheckState() override;

private:
    UiTheme theme_ = UiTheme::ObsidianDark;
    QVariantAnimation* anim_ = nullptr;
    qreal thumbPos_ = 0.0;
};

} // namespace piano::qtui
