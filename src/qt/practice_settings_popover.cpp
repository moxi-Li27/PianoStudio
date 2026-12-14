#include "practice_settings_popover.h"
#include "toggle_switch.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace piano::qtui {

PracticeSettingsPopover::PracticeSettingsPopover(QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
    setObjectName("PracticeSettingsPopover");
    setFixedWidth(340);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // 1. Hand Mode + Restart
    auto* handHdr = new QHBoxLayout();
    auto* handTitle = new QLabel(QStringLiteral("练习手别"), this);
    handTitle->setProperty("sectionTitle", true);
    auto* restartBtn = new QPushButton(QStringLiteral("↺ 从头重来"), this);
    restartBtn->setProperty("chip", true);
    restartBtn->setCursor(Qt::PointingHandCursor);
    connect(restartBtn, &QPushButton::clicked, this, [this]() {
        emit restartRequested();
        hide();
    });
    handHdr->addWidget(handTitle);
    handHdr->addStretch();
    handHdr->addWidget(restartBtn);
    root->addLayout(handHdr);

    auto* handRow = new QHBoxLayout();
    handRow->setSpacing(5);
    static const QString kHands[4] = {
        QStringLiteral("双手"), QStringLiteral("只练右手"),
        QStringLiteral("只练左手"), QStringLiteral("全曲示范")
    };
    for (int i = 0; i < 4; ++i) {
        auto* btn = new QPushButton(kHands[i], this);
        btn->setProperty("chip", true);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            if (!syncing_) emit handModeChosen(static_cast<PracticeHandMode>(i));
        });
        handBtns_[i] = btn;
        handRow->addWidget(btn, 1);
    }
    root->addLayout(handRow);

    auto addDivider = [&]() {
        auto* line = new QFrame(this);
        line->setFrameShape(QFrame::HLine);
        line->setFixedHeight(1);
        line->setObjectName("PopoverDivider");
        root->addWidget(line);
    };

    addDivider();

    // 2. Practice Assists (Switches)
    auto* assistTitle = new QLabel(QStringLiteral("练琴辅助"), this);
    assistTitle->setProperty("sectionTitle", true);
    root->addWidget(assistTitle);

    auto addSwitchRow = [&](QVBoxLayout* targetLay, const QString& label, const QString& sub, ToggleSwitch*& outSw) {
        auto* row = new QHBoxLayout();
        row->setSpacing(8);
        auto* txtCol = new QVBoxLayout();
        txtCol->setSpacing(1);
        auto* l1 = new QLabel(label, this);
        l1->setStyleSheet("font-size: 12px; font-weight: 600;");
        auto* l2 = new QLabel(sub, this);
        l2->setProperty("muted", true);
        l2->setStyleSheet("font-size: 11px;");
        txtCol->addWidget(l1);
        txtCol->addWidget(l2);
        outSw = new ToggleSwitch(this);
        row->addLayout(txtCol, 1);
        row->addWidget(outSw);
        targetLay->addLayout(row);
    };

    addSwitchRow(root, QStringLiteral("等待按对再前进"), QStringLiteral("按准提示琴键后曲谱才继续走"), waitSw_);
    addSwitchRow(root, QStringLiteral("1 小节预备拍"), QStringLiteral("开始跟弹前先数拍倒计时"), countInSw_);
    addSwitchRow(root, QStringLiteral("循环达标自动提速"), QStringLiteral("A–B 循环命中 ≥90% 自动 +5%"), autoSpeedSw_);
    addSwitchRow(root, QStringLiteral("智能跟速伴奏"), QStringLiteral("伴奏平滑跟随你实际的弹奏速度"), adaptiveSw_);
    addSwitchRow(root, QStringLiteral("显示音名与指法"), QStringLiteral("在音条与乐谱上标注音名与建议指法"), labelsSw_);

    connect(waitSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit waitModeToggled(on);
    });
    connect(countInSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit countInToggled(on);
    });
    connect(autoSpeedSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit autoSpeedTrainToggled(on);
    });
    connect(adaptiveSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit adaptiveTempoToggled(on);
    });
    connect(labelsSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit showLabelsToggled(on);
    });

    addDivider();

    // 3. A-B Loop Section
    auto* loopHdr = new QHBoxLayout();
    auto* loopTitle = new QLabel(QStringLiteral("区间循环 (A–B)"), this);
    loopTitle->setProperty("sectionTitle", true);
    loopStatusLbl_ = new QLabel(QStringLiteral("未设置"), this);
    loopStatusLbl_->setProperty("muted", true);
    loopHdr->addWidget(loopTitle);
    loopHdr->addStretch();
    loopHdr->addWidget(loopStatusLbl_);
    root->addLayout(loopHdr);

    auto* loopRow = new QHBoxLayout();
    loopRow->setSpacing(6);
    loopABtn_ = new QPushButton(QStringLiteral("设起点 A"), this);
    loopABtn_->setProperty("chip", true);
    loopABtn_->setCursor(Qt::PointingHandCursor);
    connect(loopABtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::loopARequested);

    loopBBtn_ = new QPushButton(QStringLiteral("设终点 B"), this);
    loopBBtn_->setProperty("chip", true);
    loopBBtn_->setCursor(Qt::PointingHandCursor);
    connect(loopBBtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::loopBRequested);

    auto* clearLoopBtn = new QPushButton(QStringLiteral("清除循环"), this);
    clearLoopBtn->setProperty("chip", true);
    clearLoopBtn->setCursor(Qt::PointingHandCursor);
    connect(clearLoopBtn, &QPushButton::clicked, this, &PracticeSettingsPopover::clearLoopRequested);

    loopRow->addWidget(loopABtn_, 1);
    loopRow->addWidget(loopBBtn_, 1);
    loopRow->addWidget(clearLoopBtn, 1);
    root->addLayout(loopRow);

    // 4. Full-Sheet Reading Section (visible when in Sheet Score view)
    sheetSection_ = new QWidget(this);
    auto* sheetLay = new QVBoxLayout(sheetSection_);
    sheetLay->setContentsMargins(0, 2, 0, 0);
    sheetLay->setSpacing(8);

    auto* div2 = new QFrame(sheetSection_);
    div2->setFrameShape(QFrame::HLine);
    div2->setFixedHeight(1);
    div2->setObjectName("PopoverDivider");
    sheetLay->addWidget(div2);

    auto* sheetHdr = new QHBoxLayout();
    auto* sheetTitle = new QLabel(QStringLiteral("五线谱阅读"), sheetSection_);
    sheetTitle->setProperty("sectionTitle", true);
    auto* zOut = new QPushButton(QStringLiteral("字号 −"), sheetSection_);
    zOut->setProperty("chip", true);
    zOut->setCursor(Qt::PointingHandCursor);
    connect(zOut, &QPushButton::clicked, this, &PracticeSettingsPopover::zoomOutRequested);
    auto* zIn = new QPushButton(QStringLiteral("字号 +"), sheetSection_);
    zIn->setProperty("chip", true);
    zIn->setCursor(Qt::PointingHandCursor);
    connect(zIn, &QPushButton::clicked, this, &PracticeSettingsPopover::zoomInRequested);
    sheetHdr->addWidget(sheetTitle);
    sheetHdr->addStretch();
    sheetHdr->addWidget(zOut);
    sheetHdr->addWidget(zIn);
    sheetLay->addLayout(sheetHdr);

    addSwitchRow(sheetLay, QStringLiteral("双页展开"), QStringLiteral("多页乐谱左右双页对照显示"), twoPageSw_);
    addSwitchRow(sheetLay, QStringLiteral("踏板免手翻页"), QStringLiteral("自由看谱时轻踩延音踏板翻下一页"), pedalTurnSw_);

    connect(twoPageSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit twoPageToggled(on);
    });
    connect(pedalTurnSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit pedalPageTurnToggled(on);
    });

    root->addWidget(sheetSection_);
    setTheme(theme_);
}

void PracticeSettingsPopover::setTheme(UiTheme theme) {
    theme_ = theme;
    const auto pal = getPalette(theme);
    setStyleSheet(
        buildGlobalStyleSheet(theme) +
        QString("QFrame#PracticeSettingsPopover { background-color: %1; border: 1px solid %2; border-radius: 10px; }"
                "QFrame#PopoverDivider { background-color: %2; border: none; }")
            .arg(pal.bgElevated.name(), pal.borderHairline.name()));
}

void PracticeSettingsPopover::syncState(const PracticeSettingsSnapshot& st) {
    syncing_ = true;
    for (int i = 0; i < 4; ++i) {
        handBtns_[i]->setProperty("active", i == static_cast<int>(st.handMode));
        handBtns_[i]->style()->unpolish(handBtns_[i]);
        handBtns_[i]->style()->polish(handBtns_[i]);
    }
    waitSw_->setIsToggled(st.waitMode);
    countInSw_->setIsToggled(st.countIn);
    autoSpeedSw_->setIsToggled(st.autoSpeedTrain);
    adaptiveSw_->setIsToggled(st.adaptiveTempo);
    labelsSw_->setIsToggled(st.showBarLabels);

    loopStatusLbl_->setText(st.loopStatusText.isEmpty() ? QStringLiteral("未设置") : st.loopStatusText);
    loopABtn_->setProperty("active", st.hasLoopA);
    loopBBtn_->setProperty("active", st.hasLoopB);
    loopABtn_->style()->unpolish(loopABtn_); loopABtn_->style()->polish(loopABtn_);
    loopBBtn_->style()->unpolish(loopBBtn_); loopBBtn_->style()->polish(loopBBtn_);

    sheetSection_->setVisible(st.isSheetView);
    twoPageSw_->setIsToggled(st.twoPageSpread);
    pedalTurnSw_->setIsToggled(st.pedalPageTurn);
    adjustSize();
    syncing_ = false;
}

void PracticeSettingsPopover::showBelow(QWidget* anchor) {
    if (!anchor) return;
    adjustSize();
    QPoint pt = anchor->mapToGlobal(QPoint(anchor->width() - width(), anchor->height() + 6));
    if (QScreen* scr = QApplication::screenAt(pt)) {
        QRect avail = scr->availableGeometry();
        pt.setX(std::clamp(pt.x(), avail.left() + 8, avail.right() - width() - 8));
        pt.setY(std::clamp(pt.y(), avail.top() + 8, avail.bottom() - height() - 8));
    }
    move(pt);
    show();
    raise();
}

} // namespace piano::qtui
