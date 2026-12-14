#include "theme_manager.h"

#include <QApplication>
#include <QEvent>
#include <QTimer>
#include <QWidget>

#ifdef _WIN32
#include <dwmapi.h>
#include <windows.h>
#endif

namespace piano::qtui {

ThemeManager::ThemeManager() {
    if (qApp) qApp->installEventFilter(this);
}

ThemeManager& ThemeManager::instance() {
    static ThemeManager manager;
    return manager;
}

void ThemeManager::apply(UiTheme theme, bool dangerAccent) {
    if (applying_) return;
    applying_ = true;

    theme_ = theme;
    dangerAccent_ = dangerAccent;
    setDangerAccentEnabled(dangerAccent_);

    if (qApp) {
        qApp->setPalette(buildApplicationPalette(theme_));
        qApp->setStyleSheet(buildGlobalStyleSheet(theme_));
    }
    if (qApp) {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            applyWindowChrome(widget);
        }
    }

    emit themeChanged(theme_, dangerAccent_);
    applying_ = false;
}

void ThemeManager::applyWindowChrome(QWidget* widget) const {
    if (!widget || !widget->isWindow()) return;
    if (widget->windowType() == Qt::Popup || widget->windowType() == Qt::ToolTip) return;
#ifdef _WIN32
    HWND hwnd = reinterpret_cast<HWND>(widget->winId());
    if (!hwnd) return;
    const ThemeSpec& spec = themeSpec(theme_);
    const BOOL useDark = spec.isDark ? TRUE : FALSE;
    constexpr DWORD kUseImmersiveDarkMode = 20;
    constexpr DWORD kUseImmersiveDarkModeBefore20H1 = 19;
    if (FAILED(DwmSetWindowAttribute(hwnd, kUseImmersiveDarkMode, &useDark, sizeof(useDark)))) {
        DwmSetWindowAttribute(hwnd, kUseImmersiveDarkModeBefore20H1, &useDark, sizeof(useDark));
    }
    const COLORREF caption = RGB(spec.bgSurface.red(), spec.bgSurface.green(), spec.bgSurface.blue());
    const COLORREF text = RGB(spec.textPrimary.red(), spec.textPrimary.green(), spec.textPrimary.blue());
    constexpr DWORD kCaptionColor = 35;
    constexpr DWORD kTextColor = 36;
    DwmSetWindowAttribute(hwnd, kCaptionColor, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, kTextColor, &text, sizeof(text));
#else
    Q_UNUSED(widget);
#endif
}

bool ThemeManager::eventFilter(QObject* watched, QEvent* event) {
    if ((event->type() == QEvent::Show || event->type() == QEvent::WindowActivate) &&
        watched && watched->isWidgetType()) {
        auto* widget = static_cast<QWidget*>(watched);
        if (widget->isWindow()) {
            applyWindowChrome(widget);
            // Windows may reset the caption attributes while the native window
            // is first being shown/activated; re-apply once the event loop has
            // settled so light themes never keep a stale dark title bar.
            QTimer::singleShot(0, this, [this]() {
                if (!qApp) return;
                for (QWidget* top : QApplication::topLevelWidgets()) {
                    applyWindowChrome(top);
                }
            });
        }
    }
    return QObject::eventFilter(watched, event);
}

} // namespace piano::qtui
