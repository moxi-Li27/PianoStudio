#pragma once

#include "theme_tokens.h"

#include <QFrame>

class QKeyEvent;
class QPushButton;

namespace piano::qtui {

class ToggleSwitch;

// Top-bar "外观" popover: 风格 × 明暗 two-row segmented choice plus the
// single-red warning switch.  It is a Qt::Popup like PracticeSettingsPopover
// and relies on the application-level QSS; only ToggleSwitch needs setTheme().
class AppearancePopover : public QFrame {
    Q_OBJECT
public:
    explicit AppearancePopover(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void syncState(UiTheme theme, bool dangerEnabled);
    void showBelow(QWidget* anchor);

signals:
    void styleChosen(ThemeStyle style);
    void modeChosen(ThemeMode mode);
    void dangerToggled(bool enabled);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    UiTheme theme_ = kDefaultTheme;
    QPushButton* styleBtns_[2] = { nullptr, nullptr };
    QPushButton* modeBtns_[2] = { nullptr, nullptr };
    ToggleSwitch* dangerSwitch_ = nullptr;
    bool syncing_ = false;
};

} // namespace piano::qtui
