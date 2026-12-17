#include "practice_settings_popover.h"
#include "theme_manager.h"
#include "toggle_switch.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace piano::qtui {

namespace {
QString trackRuleLabel(TrackHandAssignment rule) {
    switch (rule) {
        case TrackHandAssignment::RightHand: return QStringLiteral("右手");
        case TrackHandAssignment::LeftHand:  return QStringLiteral("左手");
        case TrackHandAssignment::Mute:      return QStringLiteral("静音");
        default:                             return QStringLiteral("默认");
    }
}
} // namespace

PracticeSettingsPopover::PracticeSettingsPopover(QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
    setObjectName("PracticeSettingsPopover");
    setFixedWidth(366);
    setMaximumHeight(580);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(2, 2, 2, 2);
    outer->setSpacing(0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outer->addWidget(scroll);

    auto* body = new QWidget(scroll);
    auto* root = new QVBoxLayout(body);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(9);
    scroll->setWidget(body);

    auto addDivider = [&](QVBoxLayout* target) {
        auto* line = new QFrame(body);
        line->setFrameShape(QFrame::HLine);
        line->setFixedHeight(1);
        line->setObjectName("PopoverDivider");
        target->addWidget(line);
    };

    auto addSwitchRow = [&](QVBoxLayout* targetLay, const QString& label, const QString& sub, ToggleSwitch*& outSw) {
        auto* row = new QHBoxLayout();
        row->setSpacing(8);
        auto* txtCol = new QVBoxLayout();
        txtCol->setSpacing(1);
        auto* l1 = new QLabel(label, body);
        l1->setStyleSheet("font-size: 12px; font-weight: 600;");
        auto* l2 = new QLabel(sub, body);
        l2->setProperty("muted", true);
        l2->setStyleSheet("font-size: 11px;");
        txtCol->addWidget(l1);
        txtCol->addWidget(l2);
        outSw = new ToggleSwitch(body);
        row->addLayout(txtCol, 1);
        row->addWidget(outSw);
        targetLay->addLayout(row);
    };

    // 1. Hand Mode + Restart
    auto* handHdr = new QHBoxLayout();
    auto* handTitle = new QLabel(QStringLiteral("练习手别"), body);
    handTitle->setProperty("sectionTitle", true);
    auto* restartBtn = new QPushButton(QStringLiteral("↺ 从头重来"), body);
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
        auto* btn = new QPushButton(kHands[i], body);
        btn->setProperty("chip", true);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            if (!syncing_) emit handModeChosen(static_cast<PracticeHandMode>(i));
        });
        handBtns_[i] = btn;
        handRow->addWidget(btn, 1);
    }
    root->addLayout(handRow);

    addDivider(root);

    // 2. Real-time Transpose & Key Signature Sync + Mixer + Track Reassignment
    auto* transHdr = new QHBoxLayout();
    auto* transTitle = new QLabel(QStringLiteral("实时移调（调号同步切换）"), body);
    transTitle->setProperty("sectionTitle", true);
    transHdr->addWidget(transTitle);
    transHdr->addStretch();
    root->addLayout(transHdr);

    auto* transRow = new QHBoxLayout();
    transRow->setSpacing(6);
    auto* trDown = new QPushButton(QStringLiteral("−1 半音"), body);
    trDown->setProperty("chip", true);
    trDown->setCursor(Qt::PointingHandCursor);
    connect(trDown, &QPushButton::clicked, this, [this]() { emit transposeStepRequested(-1); });

    transposeValBtn_ = new QPushButton(QStringLiteral("原调 · C 大调"), body);
    transposeValBtn_->setProperty("chip", true);
    transposeValBtn_->setProperty("readout", true);
    transposeValBtn_->setCursor(Qt::PointingHandCursor);
    transposeValBtn_->setToolTip(QStringLiteral("点击一键恢复原调"));
    connect(transposeValBtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::transposeResetRequested);

    auto* trUp = new QPushButton(QStringLiteral("+1 半音"), body);
    trUp->setProperty("chip", true);
    trUp->setCursor(Qt::PointingHandCursor);
    connect(trUp, &QPushButton::clicked, this, [this]() { emit transposeStepRequested(+1); });

    transRow->addWidget(trDown);
    transRow->addWidget(transposeValBtn_, 1);
    transRow->addWidget(trUp);
    root->addLayout(transRow);

    // Accompaniment Mixer Slider
    auto* volRow = new QHBoxLayout();
    volRow->setSpacing(8);
    auto* volTitle = new QLabel(QStringLiteral("自动伴奏音量"), body);
    volTitle->setStyleSheet("font-size:12px;");
    accompVolSlider_ = new QSlider(Qt::Horizontal, body);
    accompVolSlider_->setRange(0, 150);
    accompVolSlider_->setValue(100);
    accompVolLbl_ = new QLabel(QStringLiteral("100%"), body);
    accompVolLbl_->setProperty("readout", true);
    accompVolLbl_->setFixedWidth(38);
    accompVolLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    accompVolLbl_->setProperty("muted", true);
    connect(accompVolSlider_, &QSlider::valueChanged, this, [this](int v) {
        accompVolLbl_->setText(QString("%1%").arg(v));
        if (!syncing_) emit accompanimentVolumeChanged(v);
    });
    volRow->addWidget(volTitle);
    volRow->addWidget(accompVolSlider_, 1);
    volRow->addWidget(accompVolLbl_);
    root->addLayout(volRow);

    addSwitchRow(root, QStringLiteral("左右手音轨互换"), QStringLiteral("快速交换当前曲目的左右手分谱"), swapHandsSw_);
    connect(swapHandsSw_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (!syncing_) emit swapHandsToggled(on);
    });

    tracksLay_ = new QVBoxLayout();
    tracksLay_->setSpacing(4);
    root->addLayout(tracksLay_);

    addDivider(root);

    // 2.5 Phase 3B: Audio Accompaniment Track (WAV/FLAC/MP3/Ogg + SoundTouch time-stretch)
    auto* accHdr = new QHBoxLayout();
    auto* accTitle = new QLabel(QStringLiteral("原曲伴奏轨（变速不变调）"), body);
    accTitle->setProperty("sectionTitle", true);
    auto* accImportBtn = new QPushButton(QStringLiteral("导入伴奏…"), body);
    accImportBtn->setProperty("chip", true);
    accImportBtn->setCursor(Qt::PointingHandCursor);
    connect(accImportBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit importAudioAccompanimentRequested();
    });
    audioAccClearBtn_ = new QPushButton(QStringLiteral("清除"), body);
    audioAccClearBtn_->setProperty("chip", true);
    audioAccClearBtn_->setCursor(Qt::PointingHandCursor);
    connect(audioAccClearBtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::clearAudioAccompanimentRequested);
    accHdr->addWidget(accTitle);
    accHdr->addStretch();
    accHdr->addWidget(accImportBtn);
    accHdr->addWidget(audioAccClearBtn_);
    root->addLayout(accHdr);

    audioAccNameLbl_ = new QLabel(QStringLiteral("未绑定原曲伴奏（支持 WAV / FLAC / MP3 / Ogg）"), body);
    audioAccNameLbl_->setProperty("muted", true);
    audioAccNameLbl_->setStyleSheet("font-size:11px;");
    root->addWidget(audioAccNameLbl_);

    audioAccDetailBox_ = new QWidget(body);
    auto* accDetLay = new QVBoxLayout(audioAccDetailBox_);
    accDetLay->setContentsMargins(0, 2, 0, 0);
    accDetLay->setSpacing(6);

    auto* accVolRow = new QHBoxLayout();
    accVolRow->setSpacing(8);
    auto* accVolTitle = new QLabel(QStringLiteral("原曲伴奏音量"), audioAccDetailBox_);
    accVolTitle->setStyleSheet("font-size:12px;");
    audioAccVolSlider_ = new QSlider(Qt::Horizontal, audioAccDetailBox_);
    audioAccVolSlider_->setRange(0, 150);
    audioAccVolSlider_->setValue(80);
    audioAccVolLbl_ = new QLabel(QStringLiteral("80%"), audioAccDetailBox_);
    audioAccVolLbl_->setProperty("readout", true);
    audioAccVolLbl_->setFixedWidth(38);
    audioAccVolLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    audioAccVolLbl_->setProperty("muted", true);
    connect(audioAccVolSlider_, &QSlider::valueChanged, this, [this](int v) {
        audioAccVolLbl_->setText(QString("%1%").arg(v));
        if (!syncing_) emit audioAccompanimentVolumeChanged(v);
    });
    accVolRow->addWidget(accVolTitle);
    accVolRow->addWidget(audioAccVolSlider_, 1);
    accVolRow->addWidget(audioAccVolLbl_);
    accDetLay->addLayout(accVolRow);

    auto* offRow = new QHBoxLayout();
    offRow->setSpacing(6);
    auto* offLbl = new QLabel(QStringLiteral("前奏对齐偏移"), audioAccDetailBox_);
    offLbl->setStyleSheet("font-size:12px;");
    auto* offMinus = new QPushButton(QStringLiteral("−50ms"), audioAccDetailBox_);
    offMinus->setProperty("chip", true);
    offMinus->setCursor(Qt::PointingHandCursor);
    connect(offMinus, &QPushButton::clicked, this, [this]() { emit audioAccompanimentOffsetStepRequested(-50); });
    audioAccOffsetValBtn_ = new QPushButton(QStringLiteral("0 ms"), audioAccDetailBox_);
    audioAccOffsetValBtn_->setProperty("chip", true);
    audioAccOffsetValBtn_->setProperty("readout", true);
    audioAccOffsetValBtn_->setCursor(Qt::PointingHandCursor);
    audioAccOffsetValBtn_->setToolTip(QStringLiteral("点击归零"));
    connect(audioAccOffsetValBtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::audioAccompanimentOffsetResetRequested);
    auto* offPlus = new QPushButton(QStringLiteral("+50ms"), audioAccDetailBox_);
    offPlus->setProperty("chip", true);
    offPlus->setCursor(Qt::PointingHandCursor);
    connect(offPlus, &QPushButton::clicked, this, [this]() { emit audioAccompanimentOffsetStepRequested(+50); });
    offRow->addWidget(offLbl);
    offRow->addStretch();
    offRow->addWidget(offMinus);
    offRow->addWidget(audioAccOffsetValBtn_);
    offRow->addWidget(offPlus);
    accDetLay->addLayout(offRow);
    root->addWidget(audioAccDetailBox_);

    addDivider(root);

    // 3. Practice Assists
    auto* assistTitle = new QLabel(QStringLiteral("练琴辅助"), body);
    assistTitle->setProperty("sectionTitle", true);
    root->addWidget(assistTitle);

    addSwitchRow(root, QStringLiteral("等待按对再前进"), QStringLiteral("按准提示琴键后曲谱才继续走"), waitSw_);
    addSwitchRow(root, QStringLiteral("1 小节预备拍"), QStringLiteral("开始跟弹前先数拍倒计时"), countInSw_);
    addSwitchRow(root, QStringLiteral("循环达标自动提速"), QStringLiteral("A–B 循环命中 ≥90% 自动 +5%"), autoSpeedSw_);
    addSwitchRow(root, QStringLiteral("智能跟速伴奏"), QStringLiteral("伴奏平滑跟随你实际的弹奏速度"), adaptiveSw_);
    addSwitchRow(root, QStringLiteral("显示建议指法"), QStringLiteral("在音条与五线谱上标注推荐手指编号"), labelsSw_);

    connect(waitSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit waitModeToggled(on); });
    connect(countInSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit countInToggled(on); });
    connect(autoSpeedSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit autoSpeedTrainToggled(on); });
    connect(adaptiveSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit adaptiveTempoToggled(on); });
    connect(labelsSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit showLabelsToggled(on); });

    addDivider(root);

    // 4. Score Reading Aids & Heatmap Overlays
    auto* aidTitle = new QLabel(QStringLiteral("识谱减负与热力图"), body);
    aidTitle->setProperty("sectionTitle", true);
    root->addWidget(aidTitle);

    addSwitchRow(root, QStringLiteral("音符上方显示音名 (C–B)"), QStringLiteral("在五线谱与滚谱音符上方标注音名"), noteNamesSw_);
    addSwitchRow(root, QStringLiteral("显示拍子计数 (1 & 2 &)"), QStringLiteral("在每小节上方显示节拍细分标尺"), beatCountsSw_);
    addSwitchRow(root, QStringLiteral("显示薄弱小节热力图"), QStringLiteral("用色带标出错音率高与抢/拖拍小节"), heatmapSw_);
    addSwitchRow(root, QStringLiteral("显示歌词与段落标记"), QStringLiteral("展示乐谱内置歌词与 [A]/[B] 段落"), lyricsSw_);

    connect(noteNamesSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit showNoteNamesToggled(on); });
    connect(beatCountsSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit showBeatCountsToggled(on); });
    connect(heatmapSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit showHeatmapToggled(on); });
    connect(lyricsSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit showLyricsToggled(on); });

    addDivider(root);

    // 5. A-B Loop & Clips/Notes Drawer
    auto* loopHdr = new QHBoxLayout();
    auto* loopTitle = new QLabel(QStringLiteral("区间循环 (A–B) 与片段书签"), body);
    loopTitle->setProperty("sectionTitle", true);
    loopStatusLbl_ = new QLabel(QStringLiteral("未设置"), body);
    loopStatusLbl_->setProperty("muted", true);
    loopHdr->addWidget(loopTitle);
    loopHdr->addStretch();
    loopHdr->addWidget(loopStatusLbl_);
    root->addLayout(loopHdr);

    auto* loopRow = new QHBoxLayout();
    loopRow->setSpacing(6);
    loopABtn_ = new QPushButton(QStringLiteral("设起点 A"), body);
    loopABtn_->setProperty("chip", true);
    loopABtn_->setCursor(Qt::PointingHandCursor);
    connect(loopABtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::loopARequested);

    loopBBtn_ = new QPushButton(QStringLiteral("设终点 B"), body);
    loopBBtn_->setProperty("chip", true);
    loopBBtn_->setCursor(Qt::PointingHandCursor);
    connect(loopBBtn_, &QPushButton::clicked, this, &PracticeSettingsPopover::loopBRequested);

    auto* clearLoopBtn = new QPushButton(QStringLiteral("清除循环"), body);
    clearLoopBtn->setProperty("chip", true);
    clearLoopBtn->setCursor(Qt::PointingHandCursor);
    connect(clearLoopBtn, &QPushButton::clicked, this, &PracticeSettingsPopover::clearLoopRequested);

    loopRow->addWidget(loopABtn_, 1);
    loopRow->addWidget(loopBBtn_, 1);
    loopRow->addWidget(clearLoopBtn, 1);
    root->addLayout(loopRow);

    auto* drawerBtn = new QPushButton(QStringLiteral("打开片段书签、小节笔记与弱点分析 →"), body);
    drawerBtn->setProperty("accent", true);
    drawerBtn->setCursor(Qt::PointingHandCursor);
    connect(drawerBtn, &QPushButton::clicked, this, [this]() {
        hide();
        emit openClipsNotesDrawerRequested();
    });
    root->addWidget(drawerBtn);

    // 6. Sheet & Rolling Zoom / Spread
    sheetSection_ = new QWidget(body);
    auto* sheetLay = new QVBoxLayout(sheetSection_);
    sheetLay->setContentsMargins(0, 2, 0, 0);
    sheetLay->setSpacing(8);
    addDivider(sheetLay);

    auto* sheetHdr = new QHBoxLayout();
    auto* sheetTitle = new QLabel(QStringLiteral("乐谱排版与缩放"), sheetSection_);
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

    addSwitchRow(sheetLay, QStringLiteral("双页展开"), QStringLiteral("多页纸谱左右双页对照显示"), twoPageSw_);
    addSwitchRow(sheetLay, QStringLiteral("踏板免手翻页"), QStringLiteral("自由看谱时轻踩延音踏板翻下一页"), pedalTurnSw_);

    connect(twoPageSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit twoPageToggled(on); });
    connect(pedalTurnSw_, &ToggleSwitch::toggled, this, [this](bool on) { if (!syncing_) emit pedalPageTurnToggled(on); });

    root->addWidget(sheetSection_);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme theme, bool) { setTheme(theme); });
    setTheme(theme_);
}

void PracticeSettingsPopover::setTheme(UiTheme theme) {
    theme_ = theme;
    for (ToggleSwitch* sw : findChildren<ToggleSwitch*>()) {
        sw->setTheme(theme);
    }
    update();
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

    QString trPrefix = (st.transposeSemitones == 0)
        ? QStringLiteral("原调")
        : QString("%1%2").arg(st.transposeSemitones > 0 ? "+" : "").arg(st.transposeSemitones);
    transposeValBtn_->setText(QString("%1 · %2").arg(trPrefix, st.effectiveKeyName));
    transposeValBtn_->setProperty("active", st.transposeSemitones != 0);
    transposeValBtn_->style()->unpolish(transposeValBtn_);
    transposeValBtn_->style()->polish(transposeValBtn_);

    swapHandsSw_->setIsToggled(st.swapHands);
    accompVolSlider_->setValue(std::clamp(st.accompanimentVolPct, 0, 150));
    accompVolLbl_->setText(QString("%1%").arg(st.accompanimentVolPct));

    // Rebuild compact per-track hand reassignment chips
    while (QLayoutItem* item = tracksLay_->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    for (size_t i = 0; i < st.trackNames.size() && i < 6; ++i) {
        auto* rowW = new QWidget(this);
        auto* rl = new QHBoxLayout(rowW);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(6);
        auto* lbl = new QLabel(st.trackNames[i], rowW);
        lbl->setProperty("muted", true);
        lbl->setStyleSheet("font-size:11px;");
        TrackHandAssignment rule = (i < st.trackRules.size()) ? st.trackRules[i] : TrackHandAssignment::Auto;
        auto* btn = new QPushButton(QStringLiteral("分配：%1 ↻").arg(trackRuleLabel(rule)), rowW);
        btn->setProperty("chip", true);
        btn->setProperty("active", rule != TrackHandAssignment::Auto);
        btn->setCursor(Qt::PointingHandCursor);
        int idx = static_cast<int>(i);
        connect(btn, &QPushButton::clicked, this, [this, idx]() {
            if (!syncing_) emit trackAssignmentCycleRequested(idx);
        });
        rl->addWidget(lbl, 1);
        rl->addWidget(btn);
        tracksLay_->addWidget(rowW);
    }

    noteNamesSw_->setIsToggled(st.showNoteNames);
    beatCountsSw_->setIsToggled(st.showBeatCounts);
    heatmapSw_->setIsToggled(st.showHeatmap);
    lyricsSw_->setIsToggled(st.showLyricsAndSections);

    loopStatusLbl_->setText(st.loopStatusText.isEmpty() ? QStringLiteral("未设置") : st.loopStatusText);
    loopABtn_->setProperty("active", st.hasLoopA);
    loopBBtn_->setProperty("active", st.hasLoopB);
    loopABtn_->style()->unpolish(loopABtn_); loopABtn_->style()->polish(loopABtn_);
    loopBBtn_->style()->unpolish(loopBBtn_); loopBBtn_->style()->polish(loopBBtn_);

    sheetSection_->setVisible(st.isSheetView || st.isRollingView);
    twoPageSw_->setIsToggled(st.twoPageSpread);
    pedalTurnSw_->setIsToggled(st.pedalPageTurn);

    // Phase 3B accompaniment UI state
    if (audioAccClearBtn_) audioAccClearBtn_->setVisible(st.hasAudioAccompaniment);
    if (audioAccDetailBox_) audioAccDetailBox_->setVisible(st.hasAudioAccompaniment);
    if (audioAccNameLbl_) {
        audioAccNameLbl_->setText(st.hasAudioAccompaniment
            ? (QStringLiteral("已绑定：") + st.audioAccompanimentName)
            : QStringLiteral("未绑定原曲伴奏（支持 WAV / FLAC / MP3 / Ogg）"));
    }
    if (audioAccVolSlider_) audioAccVolSlider_->setValue(std::clamp(st.audioAccompanimentVolPct, 0, 150));
    if (audioAccVolLbl_) audioAccVolLbl_->setText(QString("%1%").arg(st.audioAccompanimentVolPct));
    if (audioAccOffsetValBtn_) {
        audioAccOffsetValBtn_->setText(st.audioAccompanimentOffsetMs == 0
            ? QStringLiteral("0 ms")
            : QString("%1%2 ms").arg(st.audioAccompanimentOffsetMs > 0 ? "+" : "").arg(st.audioAccompanimentOffsetMs));
    }

    syncing_ = false;
}

void PracticeSettingsPopover::showBelow(QWidget* anchor) {
    if (!anchor) return;
    resize(width(), std::min(560, sizeHint().height() + 8));
    QPoint pt = anchor->mapToGlobal(QPoint(anchor->width() - width(), anchor->height() + 6));
    if (QScreen* scr = QApplication::screenAt(pt)) {
        QRect avail = scr->availableGeometry();
        int maxH = std::min(560, avail.height() - 24);
        if (height() > maxH) resize(width(), maxH);
        pt.setX(std::clamp(pt.x(), avail.left() + 8, avail.right() - width() - 8));
        pt.setY(std::clamp(pt.y(), avail.top() + 8, avail.bottom() - height() - 8));
    }
    move(pt);
    show();
    raise();
}

} // namespace piano::qtui
