#include "overlay_drawer.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace piano::qtui {

OverlayDrawer::OverlayDrawer(QWidget* parentWindow) : QWidget(parentWindow) {
    hide();
    setFocusPolicy(Qt::StrongFocus);

    panel_ = new QFrame(this);
    panel_->setObjectName("OverlayDrawerPanel");

    auto* pLay = new QVBoxLayout(panel_);
    pLay->setContentsMargins(0, 0, 0, 0);
    pLay->setSpacing(0);

    // Header bar
    auto* hdr = new QFrame(panel_);
    hdr->setObjectName("OverlayDrawerHeader");
    hdr->setFixedHeight(46);
    auto* hLay = new QHBoxLayout(hdr);
    hLay->setContentsMargins(16, 0, 12, 0);
    hLay->setSpacing(8);

    titleLbl_ = new QLabel(hdr);
    titleLbl_->setStyleSheet("font-size: 14px; font-weight: 700;");
    hLay->addWidget(titleLbl_, 1);

    closeBtn_ = new QPushButton(QStringLiteral("✕"), hdr);
    closeBtn_->setFixedSize(28, 28);
    closeBtn_->setCursor(Qt::PointingHandCursor);
    closeBtn_->setToolTip(QStringLiteral("关闭抽屉 (Esc)"));
    connect(closeBtn_, &QPushButton::clicked, this, &OverlayDrawer::closeDrawer);
    hLay->addWidget(closeBtn_);
    pLay->addWidget(hdr);

    // Content container
    auto* bodyWrap = new QWidget(panel_);
    bodyLay_ = new QVBoxLayout(bodyWrap);
    bodyLay_->setContentsMargins(0, 0, 0, 0);
    bodyLay_->setSpacing(0);
    pLay->addWidget(bodyWrap, 1);

    anim_ = new QPropertyAnimation(panel_, "geometry", this);
    anim_->setDuration(175);
    anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(anim_, &QPropertyAnimation::finished, this, [this]() {
        if (!open_) {
            detachCurrentContent();
            hide();
            emit closed();
        }
    });

    setTheme(theme_);
}

void OverlayDrawer::setTheme(UiTheme theme) {
    theme_ = theme;
    const auto pal = getPalette(theme);
    const QString borderSide = (side_ == Side::Right) ? "border-left" : "border-right";
    panel_->setStyleSheet(
        QString("QFrame#OverlayDrawerPanel { background-color: %1; %2: 1px solid %3; }"
                "QFrame#OverlayDrawerHeader { background-color: %4; border-bottom: 1px solid %3; }")
            .arg(pal.bgCanvas.name(), borderSide, pal.borderHairline.name(), pal.bgSurface.name()));
    update();
}

QRect OverlayDrawer::targetPanelRect() const {
    int pw = std::clamp(panelWidth_, 320, std::max(320, width() - 64));
    int x = (side_ == Side::Right) ? (width() - pw) : 0;
    return QRect(x, 0, pw, height());
}

QRect OverlayDrawer::hiddenPanelRect() const {
    int pw = std::clamp(panelWidth_, 320, std::max(320, width() - 64));
    int x = (side_ == Side::Right) ? width() : -pw;
    return QRect(x, 0, pw, height());
}

void OverlayDrawer::detachCurrentContent() {
    if (!currentContent_) return;
    bodyLay_->removeWidget(currentContent_);
    currentContent_->hide();
    if (savedContentParent_) {
        currentContent_->setParent(savedContentParent_);
    }
    currentContent_ = nullptr;
    savedContentParent_ = nullptr;
}

void OverlayDrawer::openWithContent(const QString& title,
                                    QWidget* contentWidget,
                                    Side side,
                                    int panelWidth) {
    if (!contentWidget) return;
    anim_->stop();
    if (currentContent_ && currentContent_ != contentWidget) {
        detachCurrentContent();
    }

    side_ = side;
    panelWidth_ = panelWidth;
    titleLbl_->setText(title);
    setTheme(theme_);

    if (parentWidget()) {
        setGeometry(parentWidget()->rect());
    }

    if (currentContent_ != contentWidget) {
        savedContentParent_ = contentWidget->parentWidget();
        currentContent_ = contentWidget;
        contentWidget->setParent(panel_);
        bodyLay_->addWidget(contentWidget, 1);
    }
    contentWidget->show();

    open_ = true;
    show();
    raise();
    setFocus();

    panel_->setGeometry(hiddenPanelRect());
    anim_->setStartValue(hiddenPanelRect());
    anim_->setEndValue(targetPanelRect());
    anim_->start();
}

void OverlayDrawer::closeDrawer() {
    if (!open_ && !isVisible()) return;
    open_ = false;
    anim_->stop();
    anim_->setStartValue(panel_->geometry());
    anim_->setEndValue(hiddenPanelRect());
    anim_->start();
}

void OverlayDrawer::syncToParent() {
    if (!parentWidget() || !isVisible()) return;
    setGeometry(parentWidget()->rect());
    raise();
    if (open_ && anim_->state() != QAbstractAnimation::Running) {
        panel_->setGeometry(targetPanelRect());
    }
}

void OverlayDrawer::paintEvent(QPaintEvent*) {
    QPainter p(this);
    QColor dim = (theme_ == UiTheme::ObsidianDark)
        ? QColor(6, 6, 10, 140)
        : QColor(28, 24, 18, 95);
    p.fillRect(rect(), dim);
}

void OverlayDrawer::mousePressEvent(QMouseEvent* event) {
    if (!panel_->geometry().contains(event->position().toPoint())) {
        closeDrawer();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void OverlayDrawer::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        closeDrawer();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace piano::qtui
