#pragma once

#include "theme_tokens.h"

#include <QWidget>

class QHBoxLayout;
class QLabel;
class QPropertyAnimation;
class QPushButton;
class QVBoxLayout;

namespace piano::qtui {

class ChromeFrame;

// Reusable translucent-backdrop overlay drawer that slides in from the left or right edge
// without squeezing or reflowing the underlying score / waterfall stage.
class OverlayDrawer : public QWidget {
    Q_OBJECT
public:
    enum class Side { Left, Right };

    explicit OverlayDrawer(QWidget* parentWindow);

    void setTheme(UiTheme theme);
    void openWithContent(const QString& title,
                         QWidget* contentWidget,
                         Side side = Side::Right,
                         int panelWidth = 520);
    void closeDrawer();
    bool isOpen() const { return open_; }
    QWidget* currentContent() const { return currentContent_; }

    // Call from parent resizeEvent so backdrop & panel track window geometry cleanly
    void syncToParent();

signals:
    void closed();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    QRect targetPanelRect() const;
    QRect hiddenPanelRect() const;
    void detachCurrentContent();

    UiTheme theme_ = UiTheme::ConcertDark;
    Side side_ = Side::Right;
    int panelWidth_ = 520;
    bool open_ = false;

    ChromeFrame* panel_ = nullptr;
    QLabel* titleLbl_ = nullptr;
    QPushButton* closeBtn_ = nullptr;
    QVBoxLayout* bodyLay_ = nullptr;
    QWidget* currentContent_ = nullptr;
    QWidget* savedContentParent_ = nullptr;
    QPropertyAnimation* anim_ = nullptr;
};

} // namespace piano::qtui
