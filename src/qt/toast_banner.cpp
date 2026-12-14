#include "toast_banner.h"

#include <QHBoxLayout>
#include <QLabel>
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
    dotLbl_->setFixedWidth(14);
    textLbl_ = new QLabel(this);
    textLbl_->setWordWrap(true);
    textLbl_->setMaximumWidth(420);

    lay->addWidget(dotLbl_);
    lay->addWidget(textLbl_, 1);

    hideTimer_ = new QTimer(this);
    hideTimer_->setSingleShot(true);
    connect(hideTimer_, &QTimer::timeout, this, &QWidget::hide);
}

void ToastBanner::showMessage(const QString& text, bool isWarning, UiTheme theme, int durationMs) {
    const auto pal = getPalette(theme);
    QColor accent = isWarning ? pal.statusRecord : pal.statusOnline;

    setStyleSheet(QString(
        "QFrame#ToastBanner { background-color:%1; border:1px solid %2; border-radius:8px; }")
        .arg(pal.bgElevated.name(), accent.name()));
    dotLbl_->setStyleSheet(QString("color:%1; font-size:12px; font-weight:700;").arg(accent.name()));
    textLbl_->setStyleSheet(QString("color:%1; font-size:12px; font-weight:500;").arg(pal.textPrimary.name()));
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
