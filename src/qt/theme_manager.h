#pragma once

#include "theme_tokens.h"

#include <QObject>

namespace piano::qtui {

// Single owner of the active appearance.  It applies the application-wide
// palette/stylesheet, keeps native title bars in sync, and broadcasts one
// signal so open drawers/popovers/non-modal windows can refresh custom-painted
// content.  Persistence stays in PianoMainWindow (settings.ini owner).
class ThemeManager : public QObject {
    Q_OBJECT
public:
    static ThemeManager& instance();

    UiTheme theme() const { return theme_; }
    bool dangerAccent() const { return dangerAccent_; }
    const ThemeSpec& spec() const { return themeSpec(theme_); }

    void apply(UiTheme theme, bool dangerAccent);

signals:
    void themeChanged(UiTheme theme, bool dangerAccent);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    ThemeManager();
    void applyWindowChrome(QWidget* widget) const;

    UiTheme theme_ = kDefaultTheme;
    bool dangerAccent_ = true;
    bool applying_ = false;
};

} // namespace piano::qtui
