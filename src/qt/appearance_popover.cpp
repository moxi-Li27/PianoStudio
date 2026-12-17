#include "appearance_popover.h"
#include "toggle_switch.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace piano::qtui {

AppearancePopover::AppearancePopover(QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
    setObjectName(QStringLiteral("AppearancePopover"));
    setFixedWidth(332);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 12, 14, 12);
    outer->setSpacing(10);

    auto* title = new QLabel(QStringLiteral("外观"), this);
    title->setProperty("sectionTitle", true);
    outer->addWidget(title);

    auto makeRowLabel = [&](const QString& text) {
        auto* lbl = new QLabel(text, this);
        lbl->setProperty("sectionTitle", true);
        lbl->setFixedWidth(52);
        return lbl;
    };

    auto addSegButton = [&](QHBoxLayout* row, const QString& text, QPushButton*& out) {
        out = new QPushButton(text, this);
        out->setProperty("seg", true);
        out->setCursor(Qt::PointingHandCursor);
        out->setFocusPolicy(Qt::NoFocus);
        row->addWidget(out, 1);
    };

    // Row 1: style
    auto* styleRow = new QHBoxLayout();
    styleRow->setSpacing(6);
    styleRow->addWidget(makeRowLabel(QStringLiteral("风格")));
    addSegButton(styleRow, QStringLiteral("高雅黑白"), styleBtns_[0]);
    addSegButton(styleRow, QStringLiteral("工业科幻"), styleBtns_[1]);
    outer->addLayout(styleRow);

    // Row 2: brightness
    auto* modeRow = new QHBoxLayout();
    modeRow->setSpacing(6);
    modeRow->addWidget(makeRowLabel(QStringLiteral("明暗")));
    addSegButton(modeRow, QStringLiteral("浅色"), modeBtns_[0]);
    addSegButton(modeRow, QStringLiteral("深色"), modeBtns_[1]);
    outer->addLayout(modeRow);

    // Row 3: single warning-red switch
    auto* dangerRow = new QHBoxLayout();
    dangerRow->setSpacing(8);
    auto* dangerText = new QVBoxLayout();
    dangerText->setSpacing(1);
    auto* dangerTitle = new QLabel(QStringLiteral("单点警示红"), this);
    dangerTitle->setProperty("sectionTitle", true);
    auto* dangerHint = new QLabel(QStringLiteral("仅录音、错音 / 错误告警使用；关闭后全主题黑白"), this);
    dangerHint->setProperty("muted", true);
    dangerHint->setWordWrap(true);
    dangerHint->setStyleSheet(QStringLiteral("font-size: 11px;"));
    dangerText->addWidget(dangerTitle);
    dangerText->addWidget(dangerHint);
    dangerSwitch_ = new ToggleSwitch(this);
    dangerSwitch_->setIsToggled(true);
    dangerRow->addLayout(dangerText, 1);
    dangerRow->addWidget(dangerSwitch_);
    outer->addLayout(dangerRow);

    auto* foot = new QLabel(QStringLiteral("Ctrl+T 只切换明暗，保留当前风格"), this);
    foot->setProperty("muted", true);
    foot->setStyleSheet(QStringLiteral("font-size: 11px;"));
    outer->addWidget(foot);

    connect(styleBtns_[0], &QPushButton::clicked, this, [this]() {
        emit styleChosen(ThemeStyle::Concert);
    });
    connect(styleBtns_[1], &QPushButton::clicked, this, [this]() {
        emit styleChosen(ThemeStyle::Industrial);
    });
    connect(modeBtns_[0], &QPushButton::clicked, this, [this]() {
        emit modeChosen(ThemeMode::Light);
    });
    connect(modeBtns_[1], &QPushButton::clicked, this, [this]() {
        emit modeChosen(ThemeMode::Dark);
    });
    connect(dangerSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit dangerToggled(on);
    });
}

void AppearancePopover::setTheme(UiTheme theme) {
    theme_ = theme;
    if (dangerSwitch_) dangerSwitch_->setTheme(theme);
    update();
}

void AppearancePopover::syncState(UiTheme theme, bool dangerEnabled) {
    theme_ = theme;
    syncing_ = true;
    const int styleIdx = themeStyleOf(theme) == ThemeStyle::Industrial ? 1 : 0;
    const int modeIdx = themeModeOf(theme) == ThemeMode::Light ? 0 : 1;
    for (int i = 0; i < 2; ++i) {
        styleBtns_[i]->setProperty("active", i == styleIdx);
        modeBtns_[i]->setProperty("active", i == modeIdx);
        for (QPushButton* btn : { styleBtns_[i], modeBtns_[i] }) {
            btn->style()->unpolish(btn);
            btn->style()->polish(btn);
        }
    }
    if (dangerSwitch_) {
        dangerSwitch_->setTheme(theme);
        dangerSwitch_->setIsToggled(dangerEnabled);
    }
    syncing_ = false;
    update();
}

void AppearancePopover::showBelow(QWidget* anchor) {
    if (!anchor) return;
    adjustSize();
    QPoint pt = anchor->mapToGlobal(QPoint(anchor->width() - width(), anchor->height() + 6));
    if (QScreen* scr = QApplication::screenAt(pt)) {
        const QRect avail = scr->availableGeometry();
        pt.setX(std::clamp(pt.x(), avail.left() + 8, avail.right() - width() - 8));
        pt.setY(std::clamp(pt.y(), avail.top() + 8, avail.bottom() - height() - 8));
    }
    move(pt);
    show();
    raise();
}

void AppearancePopover::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

} // namespace piano::qtui
