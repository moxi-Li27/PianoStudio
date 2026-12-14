#pragma once

#include "theme_tokens.h"

#include <QFrame>

class QLabel;
class QTimer;

namespace piano::qtui {

class ToastBanner : public QFrame {
    Q_OBJECT
public:
    explicit ToastBanner(QWidget* parent = nullptr);

    void showMessage(const QString& text, bool isWarning, UiTheme theme, int durationMs = 2400);
    void reposition();

private:
    QLabel* dotLbl_ = nullptr;
    QLabel* textLbl_ = nullptr;
    QTimer* hideTimer_ = nullptr;
};

} // namespace piano::qtui
