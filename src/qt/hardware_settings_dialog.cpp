#include "hardware_settings_dialog.h"
#include "theme_chrome.h"
#include "theme_manager.h"
#include "velocity_curve_widget.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>

namespace piano::qtui {

namespace {
constexpr int kKeySizes[6] = { 25, 37, 49, 61, 73, 88 };
}

HardwareSettingsDialog::HardwareSettingsDialog(UiTheme theme,
                                               const VelocityCurveProfile& currentProfile,
                                               int currentKeyCount,
                                               QWidget* parent)
    : QDialog(parent), theme_(theme), profile_(currentProfile), keyCount_(currentKeyCount) {
    setWindowTitle(QStringLiteral("硬件与手感设置 — 力度曲线 · 三踏板 · 琴键规格"));
    setMinimumSize(560, 560);
    resize(600, 600);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(14);

    // 1. Velocity Curve Section
    auto* velCard = new QFrame(this);
    velCard->setProperty("card", true);
    auto* velLay = new QVBoxLayout(velCard);
    velLay->setContentsMargins(14, 12, 14, 12);
    velLay->setSpacing(8);

    auto* velHead = new QHBoxLayout();
    auto* velTitle = new QLabel(QStringLiteral("① 键盘力度曲线校准器（拖动曲线节点自定义触键手感）"), velCard);
    velTitle->setStyleSheet("font-weight:700; font-size:13px;");
    liveVelLbl_ = new QLabel(QStringLiteral("请按任意琴键测试力度…"), velCard);
    liveVelLbl_->setProperty("muted", true);
    liveVelLbl_->setProperty("readout", true);
    velHead->addWidget(velTitle);
    velHead->addStretch(1);
    velHead->addWidget(liveVelLbl_);
    velLay->addLayout(velHead);

    auto* presetRow = new QHBoxLayout();
    presetRow->setSpacing(6);
    const QString presetLabels[5] = {
        QStringLiteral("轻柔（易响）"),
        QStringLiteral("标准均衡"),
        QStringLiteral("偏重（大动态）"),
        QStringLiteral("线性直通"),
        QStringLiteral("自定义")
    };
    for (int i = 0; i < 5; ++i) {
        auto* btn = new QPushButton(presetLabels[i], velCard);
        btn->setProperty("chip", true);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            if (i == 4) {
                profile_.preset = VelocityPreset::Custom;
                selectPreset(VelocityPreset::Custom, true);
            } else {
                selectPreset(static_cast<VelocityPreset>(i), true);
            }
        });
        presetBtns_[i] = btn;
        presetRow->addWidget(btn);
    }
    velLay->addLayout(presetRow);

    curveWidget_ = new VelocityCurveWidget(velCard);
    curveWidget_->setTheme(theme_);
    curveWidget_->setProfile(profile_);
    connect(curveWidget_, &VelocityCurveWidget::profileChanged, this, [this](const VelocityCurveProfile& p) {
        profile_ = p;
        for (int i = 0; i < 5; ++i) {
            presetBtns_[i]->setProperty("active", i == static_cast<int>(profile_.preset));
            presetBtns_[i]->style()->unpolish(presetBtns_[i]);
            presetBtns_[i]->style()->polish(presetBtns_[i]);
        }
        emit velocityProfileChanged(profile_);
    });
    velLay->addWidget(curveWidget_);
    root->addWidget(velCard);

    // 2. Live 3-Pedal Monitor (Continuous Half-Pedal CC64 + Sostenuto + Una Corda)
    auto* pedCard = new QFrame(this);
    pedCard->setProperty("card", true);
    auto* pedLay = new QVBoxLayout(pedCard);
    pedLay->setContentsMargins(14, 12, 14, 12);
    pedLay->setSpacing(8);

    auto* pedHead = new QHBoxLayout();
    auto* pedTitle = new QLabel(QStringLiteral("② 实体三踏板实时感应（支持连续半踏板控制）"), pedCard);
    pedTitle->setStyleSheet("font-weight:700; font-size:13px;");
    damperStateLbl_ = new QLabel(QStringLiteral("右踏板：未踩下（干音）"), pedCard);
    damperStateLbl_->setProperty("muted", true);
    damperStateLbl_->setProperty("readout", true);
    pedHead->addWidget(pedTitle);
    pedHead->addStretch(1);
    pedHead->addWidget(damperStateLbl_);
    pedLay->addLayout(pedHead);

    auto makePedalRow = [&](const QString& labelText, QProgressBar*& barOut) {
        auto* row = new QHBoxLayout();
        row->setSpacing(8);
        auto* lbl = new QLabel(labelText, pedCard);
        lbl->setFixedWidth(135);
        lbl->setProperty("muted", true);
        barOut = new QProgressBar(pedCard);
        barOut->setRange(0, 127);
        barOut->setValue(0);
        barOut->setFixedHeight(14);
        barOut->setFormat(QStringLiteral("%p%"));
        row->addWidget(lbl);
        row->addWidget(barOut, 1);
        pedLay->addLayout(row);
    };
    makePedalRow(QStringLiteral("左踏板 · 柔音踏板"), softBar_);
    makePedalRow(QStringLiteral("中踏板 · 持音踏板"), sostBar_);
    makePedalRow(QStringLiteral("右踏板 · 延音/半踏板"), damperBar_);
    root->addWidget(pedCard);

    // 3. Adaptive Keyboard Size Selector (25 / 37 / 49 / 61 / 73 / 88 keys)
    auto* kbCard = new QFrame(this);
    kbCard->setProperty("card", true);
    auto* kbLay = new QVBoxLayout(kbCard);
    kbLay->setContentsMargins(14, 12, 14, 12);
    kbLay->setSpacing(8);

    auto* kbTitle = new QLabel(QStringLiteral("③ 屏幕琴键规格自适应（匹配您的实体键盘键数）"), kbCard);
    kbTitle->setStyleSheet("font-weight:700; font-size:13px;");
    auto* kbHint = new QLabel(QStringLiteral("选择小于 88 键时，屏幕底部琴键区会自动提供「◀ −八度 / +八度 ▶」按钮，瀑布流也会自动对齐。"), kbCard);
    kbHint->setProperty("muted", true);
    kbHint->setWordWrap(true);
    kbLay->addWidget(kbTitle);
    kbLay->addWidget(kbHint);

    auto* kbRow = new QHBoxLayout();
    kbRow->setSpacing(6);
    for (int i = 0; i < 6; ++i) {
        int kc = kKeySizes[i];
        auto* btn = new QPushButton(QStringLiteral("%1 键").arg(kc), kbCard);
        btn->setProperty("chip", true);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, kc]() { selectKeyCount(kc, true); });
        keySizeBtns_[i] = btn;
        kbRow->addWidget(btn);
    }
    kbLay->addLayout(kbRow);
    root->addWidget(kbCard);

    // Close button
    auto* foot = new QHBoxLayout();
    foot->addStretch(1);
    auto* okBtn = new QPushButton(QStringLiteral("完成"), this);
    okBtn->setProperty("accent", true);
    okBtn->setFixedWidth(96);
    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
    foot->addWidget(okBtn);
    root->addLayout(foot);

    // Initialize visual active states
    for (int i = 0; i < 5; ++i) {
        presetBtns_[i]->setProperty("active", i == static_cast<int>(profile_.preset));
    }
    selectKeyCount(keyCount_, false);
    setTheme(theme_);
}

void HardwareSettingsDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    if (curveWidget_) curveWidget_->setTheme(theme);
    const QFont barFont = chrome::readoutFont(themeSpec(theme), 11, QFont::Normal);
    auto applyBarFont = [&barFont](QProgressBar* bar) {
        if (bar) bar->setFont(barFont);
    };
    applyBarFont(softBar_);
    applyBarFont(sostBar_);
    applyBarFont(damperBar_);
}

void HardwareSettingsDialog::selectPreset(VelocityPreset preset, bool emitSignal) {
    if (preset != VelocityPreset::Custom) {
        profile_ = VelocityCurveProfile::fromPreset(preset);
    } else {
        profile_.preset = VelocityPreset::Custom;
    }
    if (curveWidget_) curveWidget_->setProfile(profile_);
    for (int i = 0; i < 5; ++i) {
        presetBtns_[i]->setProperty("active", i == static_cast<int>(profile_.preset));
        presetBtns_[i]->style()->unpolish(presetBtns_[i]);
        presetBtns_[i]->style()->polish(presetBtns_[i]);
    }
    if (emitSignal) emit velocityProfileChanged(profile_);
}

void HardwareSettingsDialog::selectKeyCount(int keyCount, bool emitSignal) {
    keyCount_ = keyCount;
    for (int i = 0; i < 6; ++i) {
        keySizeBtns_[i]->setProperty("active", kKeySizes[i] == keyCount_);
        keySizeBtns_[i]->style()->unpolish(keySizeBtns_[i]);
        keySizeBtns_[i]->style()->polish(keySizeBtns_[i]);
    }
    if (emitSignal) emit keyboardKeyCountChanged(keyCount_);
}

void HardwareSettingsDialog::updateLivePedals(const PedalState& pedals) {
    if (softBar_) softBar_->setValue(pedals.softCc);
    if (sostBar_) sostBar_->setValue(pedals.sostenutoCc);
    if (damperBar_) damperBar_->setValue(pedals.damperCc);
    if (damperStateLbl_) {
        int pct = static_cast<int>(std::round(pedals.damperLevel01() * 100.0f));
        if (pedals.isFullSustain()) {
            damperStateLbl_->setText(QStringLiteral("右踏板：全延音 (%1%)").arg(pct));
        } else if (pedals.isHalfPedalZone()) {
            damperStateLbl_->setText(QStringLiteral("右踏板：半踏板缓冲 (%1%)").arg(pct));
        } else {
            damperStateLbl_->setText(QStringLiteral("右踏板：干音（未踩下）"));
        }
    }
}

void HardwareSettingsDialog::notifyLiveVelocity(int rawVel, int mappedVel) {
    if (curveWidget_) curveWidget_->showLiveHit(rawVel, mappedVel);
    if (liveVelLbl_) {
        liveVelLbl_->setText(QStringLiteral("实测力度：原始 %1 → 映射 %2").arg(rawVel).arg(mappedVel));
    }
}

} // namespace piano::qtui
