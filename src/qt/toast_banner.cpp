#include "toast_banner.h"
#include "theme_manager.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QStyle>
#include <QTimer>
#include <algorithm>

namespace piano::qtui {

ToastBanner::ToastBanner(QWidget* parent) : QFrame(parent) {
    setObjectName("ToastBanner");
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    hide();

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(12, 8, 14, 8);
    lay->setSpacing(8);

    dotLbl_ = new QLabel(QStringLiteral("●"), this);
    dotLbl_->setObjectName(QStringLiteral("ToastDot"));
    dotLbl_->setFixedWidth(14);
    textLbl_ = new QLabel(this);
    textLbl_->setObjectName(QStringLiteral("ToastText"));
    textLbl_->setWordWrap(true);
    textLbl_->setMaximumWidth(420);

    lay->addWidget(dotLbl_);
    lay->addWidget(textLbl_, 1);

    hideTimer_ = new QTimer(this);
    hideTimer_->setSingleShot(true);
    connect(hideTimer_, &QTimer::timeout, this, &QWidget::hide);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme theme, bool) { setTheme(theme); });
}

void ToastBanner::setTheme(UiTheme theme) {
    theme_ = theme;
    applyTone();
}

void ToastBanner::applyTone() {
    const QString tone = warning_ ? QStringLiteral("danger") : QStringLiteral("ok");
    auto apply = [&tone](QWidget* widget) {
        if (widget->property("tone").toString() == tone) return;
        widget->setProperty("tone", tone);
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    };
    apply(this);
    apply(dotLbl_);
    update();
}

void ToastBanner::showMessage(const QString& text, bool isWarning, UiTheme theme, int durationMs) {
    theme_ = theme;
    warning_ = isWarning;
    applyTone();
    textLbl_->setText(text);

    adjustSize();
    reposition();
    raise();
    show();
    hideTimer_->start(std::max(800, durationMs));
}

void ToastBanner::reposition() {
    if (!parentWidget()) return;
    int pw = parentWidget()->width();
    int w = std::min(sizeHint().width(), std::max(240, pw - 36));
    int h = sizeHint().height();
    setGeometry(pw - w - 16, 62, w, h);
}

} // namespace piano::qtui
