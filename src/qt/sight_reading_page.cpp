#include "sight_reading_page.h"
#include "drill_staff_widget.h"
#include "toggle_switch.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

namespace piano::qtui {

// ============================================================================
// SightReadingPage (Sight Reading + Ear Training + Rhythm Tap)
// ============================================================================
SightReadingPage::SightReadingPage(QWidget* parent)
    : QWidget(parent),
      rng_(static_cast<unsigned int>(std::chrono::steady_clock::now().time_since_epoch().count())) {
    buildUi();
    switchDrillMode(DrillMode::SightReading);
}

void SightReadingPage::buildUi() {
    auto* hbox = new QHBoxLayout(this);
    hbox->setContentsMargins(18, 14, 18, 8);
    hbox->setSpacing(16);

    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    // Top Card: 3 Mode Pills + Level Chips + Mode Action Buttons
    auto* levelCard = new QFrame(this);
    levelCard->setProperty("card", true);
    auto* cardV = new QVBoxLayout(levelCard);
    cardV->setContentsMargins(12, 8, 12, 8);
    cardV->setSpacing(6);

    auto* modeRow = new QHBoxLayout();
    modeRow->setSpacing(6);
    static const QString kModes[3] = {
        QStringLiteral("看谱认音"),
        QStringLiteral("听音摸键（练耳）"),
        QStringLiteral("节奏打拍")
    };
    for (int i = 0; i < 3; ++i) {
        auto* mb = new QPushButton(kModes[i], levelCard);
        mb->setProperty("chip", true);
        mb->setProperty("active", i == 0);
        mb->setCursor(Qt::PointingHandCursor);
        connect(mb, &QPushButton::clicked, this, [this, i]() {
            switchDrillMode(static_cast<DrillMode>(i));
        });
        modeBtns_[i] = mb;
        modeRow->addWidget(mb);
    }
    modeRow->addStretch();

    earRefBtn_ = new QPushButton(QStringLiteral("听标准 C4"), levelCard);
    earRefBtn_->setCursor(Qt::PointingHandCursor);
    connect(earRefBtn_, &QPushButton::clicked, this, [this]() {
        emit audioDemoRequested({ {60, 88, 0, 520} });
    });
    earReplayBtn_ = new QPushButton(QStringLiteral("重听本题"), levelCard);
    earReplayBtn_->setProperty("accent", true);
    earReplayBtn_->setCursor(Qt::PointingHandCursor);
    connect(earReplayBtn_, &QPushButton::clicked, this, [this]() {
        playCurrentEarPrompt(false);
    });
    rhythmStartBtn_ = new QPushButton(QStringLiteral("▶ 开始打拍"), levelCard);
    rhythmStartBtn_->setProperty("accent", true);
    rhythmStartBtn_->setCursor(Qt::PointingHandCursor);
    connect(rhythmStartBtn_, &QPushButton::clicked, this, &SightReadingPage::startRhythmAttempt);

    auto* skipBtn = new QPushButton(QStringLiteral("换一题"), levelCard);
    skipBtn->setCursor(Qt::PointingHandCursor);
    connect(skipBtn, &QPushButton::clicked, this, &SightReadingPage::nextQuestion);

    modeRow->addWidget(earRefBtn_);
    modeRow->addWidget(earReplayBtn_);
    modeRow->addWidget(rhythmStartBtn_);
    modeRow->addWidget(skipBtn);
    cardV->addLayout(modeRow);

    auto* lvlRow = new QHBoxLayout();
    lvlRow->setSpacing(6);
    for (int i = 0; i < 5; ++i) {
        auto* btn = new QPushButton(levelCard);
        btn->setProperty("chip", true);
        btn->setProperty("active", i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { selectLevel(i); });
        levelBtns_[i] = btn;
        lvlRow->addWidget(btn);
    }
    lvlRow->addStretch();
    cardV->addLayout(lvlRow);

    // Phase 2B: Progressive Circle-of-Fifths Mastery Bar
    auto* mastRow = new QHBoxLayout();
    mastRow->setSpacing(6);
    masteryToggleBtn_ = new QPushButton(QStringLiteral("五度圈渐进闯关：开启"), levelCard);
    masteryToggleBtn_->setProperty("chip", true);
    masteryToggleBtn_->setProperty("active", true);
    masteryToggleBtn_->setCursor(Qt::PointingHandCursor);
    connect(masteryToggleBtn_, &QPushButton::clicked, this, [this]() {
        masteryModeEnabled_ = !masteryModeEnabled_;
        roundPromptCount_ = 0;
        roundFirstTryHits_ = 0;
        roundReactionSumMs_ = 0.0;
        refreshMasteryUi();
        nextQuestion();
    });

    masteryPrevBtn_ = new QPushButton(QStringLiteral("◀"), levelCard);
    masteryPrevBtn_->setProperty("chip", true);
    masteryPrevBtn_->setFixedWidth(28);
    masteryPrevBtn_->setCursor(Qt::PointingHandCursor);
    connect(masteryPrevBtn_, &QPushButton::clicked, this, [this]() {
        if (mastery_.setActiveTier(mastery_.activeTierIndex() - 1)) {
            roundPromptCount_ = 0;
            roundFirstTryHits_ = 0;
            roundReactionSumMs_ = 0.0;
            refreshMasteryUi();
            nextQuestion();
        }
    });

    masteryStatusLbl_ = new QLabel(levelCard);
    masteryStatusLbl_->setProperty("muted", true);
    masteryStatusLbl_->setStyleSheet("font-size:12px;");

    masteryNextBtn_ = new QPushButton(QStringLiteral("▶"), levelCard);
    masteryNextBtn_->setProperty("chip", true);
    masteryNextBtn_->setFixedWidth(28);
    masteryNextBtn_->setCursor(Qt::PointingHandCursor);
    connect(masteryNextBtn_, &QPushButton::clicked, this, [this]() {
        if (mastery_.setActiveTier(mastery_.activeTierIndex() + 1)) {
            roundPromptCount_ = 0;
            roundFirstTryHits_ = 0;
            roundReactionSumMs_ = 0.0;
            refreshMasteryUi();
            nextQuestion();
        }
    });

    mastRow->addWidget(masteryToggleBtn_);
    mastRow->addWidget(masteryPrevBtn_);
    mastRow->addWidget(masteryStatusLbl_, 1);
    mastRow->addWidget(masteryNextBtn_);
    cardV->addLayout(mastRow);

    leftCol->addWidget(levelCard);

    drillStaff_ = new DrillStaffWidget(this);
    leftCol->addWidget(drillStaff_, 1);
    hbox->addLayout(leftCol, 72);

    // Right 28%: Stats, Weak Notes & Assistance Switches
    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(12);

    auto* statCard = new QFrame(this);
    statCard->setProperty("card", true);
    auto* statLay = new QVBoxLayout(statCard);
    statLay->setContentsMargins(16, 12, 16, 12);
    statLay->setSpacing(10);

    auto* statHdr = new QLabel(QStringLiteral("综合训练数据"), statCard);
    statHdr->setProperty("sectionTitle", true);
    statLay->addWidget(statHdr);

    levelDescLbl_ = new QLabel(statCard);
    levelDescLbl_->setProperty("muted", true);
    levelDescLbl_->setWordWrap(true);
    statLay->addWidget(levelDescLbl_);

    auto* metricGrid = new QGridLayout();
    metricGrid->setSpacing(10);
    auto makeMetric = [&](const QString& title, QLabel*& valLbl, int r, int c) {
        auto* box = new QFrame(statCard);
        auto* bl = new QVBoxLayout(box);
        bl->setContentsMargins(8, 6, 8, 6);
        bl->setSpacing(2);
        valLbl = new QLabel(QStringLiteral("0"), box);
        valLbl->setStyleSheet("font-size: 20px; font-weight: 700;");
        valLbl->setProperty("readout", true);
        valLbl->setAlignment(Qt::AlignCenter);
        auto* tl = new QLabel(title, box);
        tl->setProperty("muted", true);
        tl->setAlignment(Qt::AlignCenter);
        bl->addWidget(valLbl);
        bl->addWidget(tl);
        metricGrid->addWidget(box, r, c);
    };
    makeMetric(QStringLiteral("当前连击"), comboValLbl_, 0, 0);
    makeMetric(QStringLiteral("命中率"), accuracyValLbl_, 0, 1);
    makeMetric(QStringLiteral("平均反应"), reactionValLbl_, 1, 0);
    makeMetric(QStringLiteral("累计完成"), countValLbl_, 1, 1);
    statLay->addLayout(metricGrid);
    rightCol->addWidget(statCard, 44);

    auto* weakCard = new QFrame(this);
    weakCard->setProperty("card", true);
    auto* weakLay = new QVBoxLayout(weakCard);
    weakLay->setContentsMargins(16, 12, 16, 12);
    weakLay->setSpacing(8);

    auto* weakHdr = new QLabel(QStringLiteral("薄弱音符强化追踪"), weakCard);
    weakHdr->setProperty("sectionTitle", true);
    weakLay->addWidget(weakHdr);

    weakNotesLbl_ = new QLabel(QStringLiteral("做错或反应较慢的音符会自动提高出题权重，帮你快速攻克短板。"), weakCard);
    weakNotesLbl_->setProperty("muted", true);
    weakNotesLbl_->setWordWrap(true);
    weakLay->addWidget(weakNotesLbl_, 1);

    auto* resetBtn = new QPushButton(QStringLiteral("重置本轮统计"), weakCard);
    resetBtn->setCursor(Qt::PointingHandCursor);
    connect(resetBtn, &QPushButton::clicked, this, &SightReadingPage::resetStats);
    weakLay->addWidget(resetBtn);
    rightCol->addWidget(weakCard, 30);

    auto* optCard = new QFrame(this);
    optCard->setProperty("card", true);
    auto* optLay = new QVBoxLayout(optCard);
    optLay->setContentsMargins(16, 12, 16, 12);
    optLay->setSpacing(10);

    auto* optHdr = new QLabel(QStringLiteral("新手辅助选项"), optCard);
    optHdr->setProperty("sectionTitle", true);
    optLay->addWidget(optHdr);

    auto addRow = [&](const QString& label, bool initVal, ToggleSwitch*& sw) {
        auto* row = new QHBoxLayout();
        auto* lbl = new QLabel(label, optCard);
        sw = new ToggleSwitch(optCard);
        sw->setIsToggled(initVal);
        row->addWidget(lbl);
        row->addStretch();
        row->addWidget(sw);
        optLay->addLayout(row);
    };
    addRow(QStringLiteral("3秒未按自动亮琴键提示"), autoHintEnabled_, autoHintSwitch_);
    addRow(QStringLiteral("识谱显示音名与唱名"), showAnswerHintLabel_, showLabelSwitch_);

    connect(autoHintSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        autoHintEnabled_ = on;
        if (!on) clearHintIfNeeded();
    });
    connect(showLabelSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        showAnswerHintLabel_ = on;
        drillStaff_->setShowTargetLabel(on);
    });

    optLay->addStretch();
    rightCol->addWidget(optCard, 26);

    hbox->addLayout(rightCol, 28);
}

void SightReadingPage::setTheme(UiTheme theme) {
    theme_ = theme;
    if (drillStaff_) drillStaff_->setTheme(theme);
    if (autoHintSwitch_) autoHintSwitch_->setTheme(theme);
    if (showLabelSwitch_) showLabelSwitch_->setTheme(theme);
    refreshMasteryUi();
    refreshStatsUi();
}

void SightReadingPage::setMasteryFilePath(const QString& filePath) {
    masteryFilePath_ = filePath;
    mastery_.loadFromFile(filePath.toStdWString());
    refreshMasteryUi();
    nextQuestion();
}

void SightReadingPage::refreshMasteryUi() {
    if (!masteryToggleBtn_ || !masteryStatusLbl_) return;
    masteryToggleBtn_->setText(masteryModeEnabled_
        ? QStringLiteral("五度圈渐进闯关：开启")
        : QStringLiteral("五度圈渐进闯关：关闭"));
    masteryToggleBtn_->setProperty("active", masteryModeEnabled_);
    masteryToggleBtn_->style()->unpolish(masteryToggleBtn_);
    masteryToggleBtn_->style()->polish(masteryToggleBtn_);

    const auto& tier = mastery_.activeTier();
    const auto& prog = mastery_.progressForTier(tier.tierIndex);
    masteryPrevBtn_->setEnabled(masteryModeEnabled_ && tier.tierIndex > 0);
    masteryNextBtn_->setEnabled(masteryModeEnabled_ && tier.tierIndex < mastery_.unlockedTier());

    if (masteryModeEnabled_) {
        masteryStatusLbl_->setText(
            QStringLiteral("Lv.%1/%2 %3 · %4 · 目标 %5 BPM · 达标 %6/%7 · 本轮 %8/10")
                .arg(tier.tierIndex + 1)
                .arg(mastery_.tierCount())
                .arg(QString::fromStdWString(tier.keyLabel))
                .arg(QString::fromStdWString(tier.rhythmLabel))
                .arg(mastery_.currentTargetBpm())
                .arg(prog.consecutivePasses)
                .arg(tier.requiredStreak)
                .arg(roundPromptCount_));
    } else {
        masteryStatusLbl_->setText(QStringLiteral("自由自选难度模式（开启闯关后按五度圈自动解锁调号与提速）"));
    }
}

void SightReadingPage::setActivePage(bool active) {
    isActivePage_ = active;
    if (!active) {
        rhythmRunning_ = false;
        clearHintIfNeeded();
    } else if (drillMode_ == DrillMode::EarTraining) {
        playCurrentEarPrompt(true);
    } else if (hintShownForQuestion_ && autoHintEnabled_) {
        emit hintNotesChanged(currentQ_.targetNotes);
    }
}

void SightReadingPage::clearHintIfNeeded() {
    if (hintShownForQuestion_) {
        hintShownForQuestion_ = false;
        drillStaff_->setHintActive(false);
        emit hintNotesChanged({});
    }
}

void SightReadingPage::switchDrillMode(DrillMode mode) {
    drillMode_ = mode;
    rhythmRunning_ = false;
    clearHintIfNeeded();
    drillStaff_->setDrillMode(mode);

    for (int i = 0; i < 3; ++i) {
        modeBtns_[i]->setProperty("active", i == static_cast<int>(mode));
        modeBtns_[i]->style()->unpolish(modeBtns_[i]);
        modeBtns_[i]->style()->polish(modeBtns_[i]);
    }

    earRefBtn_->setVisible(mode == DrillMode::EarTraining);
    earReplayBtn_->setVisible(mode == DrillMode::EarTraining);
    rhythmStartBtn_->setVisible(mode == DrillMode::RhythmTap);

    if (mode == DrillMode::SightReading) {
        static const QString kL[5] = {
            QStringLiteral("Lv.1 中央C五音"), QStringLiteral("Lv.2 高音谱表"),
            QStringLiteral("Lv.3 低音谱表"), QStringLiteral("Lv.4 双手大谱表"),
            QStringLiteral("Lv.5 升降与和弦")
        };
        for (int i = 0; i < 5; ++i) { levelBtns_[i]->setText(kL[i]); levelBtns_[i]->show(); }
    } else if (mode == DrillMode::EarTraining) {
        static const QString kL[4] = {
            QStringLiteral("Lv.1 中央C五音"), QStringLiteral("Lv.2 C大调全八度"),
            QStringLiteral("Lv.3 含黑键全音域"), QStringLiteral("Lv.4 听辨大小三和弦")
        };
        for (int i = 0; i < 4; ++i) { levelBtns_[i]->setText(kL[i]); levelBtns_[i]->show(); }
        levelBtns_[4]->hide();
    } else {
        static const QString kL[3] = {
            QStringLiteral("Lv.1 四分与二分"), QStringLiteral("Lv.2 八分音符律动"),
            QStringLiteral("Lv.3 附点与休止符")
        };
        for (int i = 0; i < 3; ++i) { levelBtns_[i]->setText(kL[i]); levelBtns_[i]->show(); }
        levelBtns_[3]->hide();
        levelBtns_[4]->hide();
    }
    selectLevel(0);
}

void SightReadingPage::selectLevel(int levelIndex) {
    int maxLvl = (drillMode_ == DrillMode::SightReading) ? 4 : (drillMode_ == DrillMode::EarTraining ? 3 : 2);
    levelIndex_ = std::clamp(levelIndex, 0, maxLvl);
    for (int i = 0; i < 5; ++i) {
        levelBtns_[i]->setProperty("active", i == levelIndex_);
        levelBtns_[i]->style()->unpolish(levelBtns_[i]);
        levelBtns_[i]->style()->polish(levelBtns_[i]);
    }
    if (drillMode_ == DrillMode::SightReading) {
        static const QString kDescs[5] = {
            QStringLiteral("目标：记住中央 C4 及左右各 5 个核心白键位置（F3–G4），建立五线谱坐标锚点。"),
            QStringLiteral("目标：熟练识别高音谱表（右手 C4–A5）的所有五线与四间，不再数线。"),
            QStringLiteral("目标：攻克新手最易混淆的低音谱表（左手 E2–C4），记住第四线 F3。"),
            QStringLiteral("目标：高音与低音谱表随机切换（G2–G5），训练双手快速看谱切换能力。"),
            QStringLiteral("目标：识别 ♯/♭ 临时升降号，以及常用伴奏三和弦与属七和弦直觉按法。")
        };
        levelDescLbl_->setText(kDescs[levelIndex_]);
    } else if (drillMode_ == DrillMode::EarTraining) {
        static const QString kDescs[4] = {
            QStringLiteral("练耳入门：先听标准中央 C4，再凭相对音高在 C4–G4 中找出听到的白键！"),
            QStringLiteral("练耳进阶：覆盖完整 C4–C5 八度，建立 Do-Re-Mi-Fa-Sol-La-Si 的耳朵直觉。"),
            QStringLiteral("半音听辨：加入全部黑键（C4–C5 十二平均律），精准区分半音与全音距离。"),
            QStringLiteral("和弦听辨：区分明亮的大三和弦（C/F/G）与忧郁的小三和弦（Dm/Em/Am）。")
        };
        levelDescLbl_->setText(kDescs[levelIndex_]);
    } else {
        static const QString kDescs[3] = {
            QStringLiteral("节奏入门：用四分(1拍)和二分(2拍)稳住 84 BPM 内心节拍，点「开始打拍」跟敲任意琴键！"),
            QStringLiteral("节奏进阶：加入流畅的八分音符（半拍）组合，训练均匀平稳的律动感。"),
            QStringLiteral("节奏挑战：结合附点四分音符与休止符——看到休止符千万管住手别敲！")
        };
        levelDescLbl_->setText(kDescs[levelIndex_]);
    }
    nextQuestion();
    refreshStatsUi();
}

void SightReadingPage::playCurrentEarPrompt(bool withRefC4) {
    if (currentQ_.targetNotes.empty()) return;
    std::vector<DemoNoteEvent> evs;
    int offset = 0;
    if (withRefC4 && earPlayRefC4_) {
        evs.push_back({ 60, 76, 0, 420 });
        offset = 560;
    }
    for (int m : currentQ_.targetNotes) {
        evs.push_back({ m, 92, offset, 760 });
    }
    emit audioDemoRequested(evs);
}

void SightReadingPage::generateRhythmPattern() {
    rhythmPattern_.clear();
    rhythmRunning_ = false;
    int effLvl = masteryModeEnabled_
        ? std::clamp(mastery_.activeTier().rhythmComplexity, 0, 2)
        : levelIndex_;
    rhythmBpm_ = masteryModeEnabled_ ? mastery_.currentTargetBpm() : ((levelIndex_ == 0) ? 84 : 88);

    static const std::vector<std::vector<std::pair<double, bool>>> kLv1 = {
        {{1,false},{1,false},{1,false},{1,false}},
        {{2,false},{1,false},{1,false}},
        {{1,false},{1,false},{2,false}},
        {{2,false},{2,false}},
        {{1,false},{2,false},{1,false}}
    };
    static const std::vector<std::vector<std::pair<double, bool>>> kLv2 = {
        {{1,false},{0.5,false},{0.5,false},{1,false},{1,false}},
        {{0.5,false},{0.5,false},{1,false},{0.5,false},{0.5,false},{1,false}},
        {{1,false},{1,false},{0.5,false},{0.5,false},{1,false}},
        {{0.5,false},{0.5,false},{0.5,false},{0.5,false},{2,false}},
        {{1,false},{0.5,false},{0.5,false},{2,false}}
    };
    static const std::vector<std::vector<std::pair<double, bool>>> kLv3 = {
        {{1.5,false},{0.5,false},{1,false},{1,false}},
        {{1,false},{1,true},{0.5,false},{0.5,false},{1,false}},
        {{1.5,false},{0.5,false},{1,true},{1,false}},
        {{0.5,false},{0.5,false},{1,true},{1.5,false},{0.5,false}},
        {{1,false},{0.5,false},{0.5,false},{1,true},{1,false}}
    };

    const auto& pool = (effLvl == 0) ? kLv1 : (effLvl == 1 ? kLv2 : kLv3);
    size_t idx = std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng_);
    double beat = 0.0;
    for (const auto& item : pool[idx]) {
        rhythmPattern_.push_back({ beat, item.first, item.second, 0, 0 });
        beat += item.first;
    }
    drillStaff_->setRhythmScene(rhythmPattern_, false, 0, 0.0,
                                QStringLiteral("点击上方「▶ 开始打拍」，听完 4 拍预备拍后按节拍敲任意琴键"), 0);
}

void SightReadingPage::startRhythmAttempt() {
    if (rhythmPattern_.empty()) generateRhythmPattern();
    for (auto& ev : rhythmPattern_) { ev.hitState = 0; ev.offsetMs = 0; }
    rhythmRunning_ = true;
    rhythmCountInLeft_ = 4;
    rhythmCountInTimer_ = 0.0;
    rhythmCurBeat_ = 0.0;
    rhythmLastClickBeat_ = -1;
    rhythmExtraTaps_ = 0;
    emit rhythmClickRequested(true);
    drillStaff_->setRhythmScene(rhythmPattern_, true, rhythmCountInLeft_, 0.0,
                                QStringLiteral("听预备拍准备：4 · 3 · 2 · 1…"), 0);
}

void SightReadingPage::nextQuestion() {
    clearHintIfNeeded();
    waitingAdvance_ = false;
    advanceTimerSec_ = 0.0f;
    questionElapsedSec_ = 0.0f;
    currentQuestionHadMistake_ = false;
    wrongPressedNotes_.clear();

    if (drillMode_ == DrillMode::RhythmTap) {
        generateRhythmPattern();
        return;
    }

    SightReadingQuestion q{};

    auto pickWeightedSingle = [&](const std::vector<int>& pool) -> int {
        std::vector<double> weights;
        weights.reserve(pool.size());
        for (int m : pool) {
            double w = 1.0;
            auto it = noteStats_.find(m);
            if (it != noteStats_.end() && it->second.attempts > 0) {
                double missRate = static_cast<double>(it->second.misses) / it->second.attempts;
                double avgMs = it->second.totalReactionMs / it->second.attempts;
                double slowBonus = std::clamp((avgMs - 1200.0) / 2000.0, 0.0, 1.5);
                w = std::clamp(0.75 + missRate * 3.0 + slowBonus, 0.6, 4.5);
            }
            if (lastQuestionNotes_.size() == 1 && lastQuestionNotes_[0] == m && pool.size() > 1) w *= 0.02;
            weights.push_back(w);
        }
        std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
        return pool[dist(rng_)];
    };

    auto collectWhiteKeys = [](int low, int high) {
        std::vector<int> v;
        for (int m = low; m <= high; ++m) if (!MusicTheory::isBlackKey(m)) v.push_back(m);
        return v;
    };

    if (drillMode_ == DrillMode::EarTraining) {
        if (levelIndex_ == 0) {
            q.targetNotes = { pickWeightedSingle({60, 62, 64, 65, 67}) };
        } else if (levelIndex_ == 1) {
            q.targetNotes = { pickWeightedSingle(collectWhiteKeys(60, 72)) };
        } else if (levelIndex_ == 2) {
            std::vector<int> chromatic;
            for (int m = 60; m <= 72; ++m) chromatic.push_back(m);
            q.targetNotes = { pickWeightedSingle(chromatic) };
        } else {
            struct ChordItem { std::vector<int> notes; QString label; };
            static const std::vector<ChordItem> kChords = {
                {{60, 64, 67}, QStringLiteral("C 大三和弦")},
                {{62, 65, 69}, QStringLiteral("Dm 小三和弦")},
                {{64, 67, 71}, QStringLiteral("Em 小三和弦")},
                {{65, 69, 72}, QStringLiteral("F 大三和弦")},
                {{67, 71, 74}, QStringLiteral("G 大三和弦")},
                {{57, 60, 64}, QStringLiteral("Am 小三和弦")}
            };
            size_t idx = std::uniform_int_distribution<size_t>(0, kChords.size() - 1)(rng_);
            if (kChords[idx].notes == lastQuestionNotes_) idx = (idx + 1) % kChords.size();
            q.targetNotes = kChords[idx].notes;
            q.chordLabel = kChords[idx].label;
        }
        currentQ_ = q;
        lastQuestionNotes_ = q.targetNotes;
        drillStaff_->setQuestion(currentQ_, levelIndex_);
        if (isActivePage_) playCurrentEarPrompt(true);
        return;
    }

    // SightReading Mode: Circle-of-Fifths Mastery Mode OR manual Lv.1..Lv.5
    if (masteryModeEnabled_) {
        const auto& tier = mastery_.activeTier();
        int loMidi = (tier.tierIndex == 0) ? 53 : (tier.tierIndex <= 2 ? 48 : 43);
        int hiMidi = (tier.tierIndex == 0) ? 67 : (tier.tierIndex <= 2 ? 74 : 79);
        auto pool = mastery_.activeTierScaleMidiNotes(loMidi, hiMidi);
        if (pool.empty()) pool = collectWhiteKeys(53, 67);
        int note = pickWeightedSingle(pool);
        q.targetNotes = { note };
        q.preferFlats = (tier.keyFifths < 0);
        q.forceBassClef = (note == 60) ? (std::uniform_int_distribution<int>(0, 1)(rng_) == 1) : (note < 60);
    } else if (levelIndex_ == 0) {
        std::vector<int> pool = { 53, 55, 57, 59, 60, 62, 64, 65, 67 };
        int note = pickWeightedSingle(pool);
        q.targetNotes = { note };
        q.forceBassClef = (note == 60) ? (std::uniform_int_distribution<int>(0, 1)(rng_) == 1) : (note < 60);
    } else if (levelIndex_ == 1) {
        q.targetNotes = { pickWeightedSingle(collectWhiteKeys(60, 81)) };
    } else if (levelIndex_ == 2) {
        int note = pickWeightedSingle(collectWhiteKeys(40, 60));
        q.targetNotes = { note };
        q.forceBassClef = true;
    } else if (levelIndex_ == 3) {
        int note = pickWeightedSingle(collectWhiteKeys(43, 79));
        q.targetNotes = { note };
        q.forceBassClef = (note == 60) ? (std::uniform_int_distribution<int>(0, 1)(rng_) == 1) : (note < 60);
    } else {
        bool doChord = (std::uniform_int_distribution<int>(0, 99)(rng_) < 45);
        if (doChord) {
            struct ChordItem { std::vector<int> notes; QString label; };
            static const std::vector<ChordItem> kChords = {
                {{60, 64, 67}, QStringLiteral("C 大三和弦 (C-E-G)")},
                {{62, 65, 69}, QStringLiteral("Dm 小三和弦 (D-F-A)")},
                {{64, 67, 71}, QStringLiteral("Em 小三和弦 (E-G-B)")},
                {{65, 69, 72}, QStringLiteral("F 大三和弦 (F-A-C)")},
                {{67, 71, 74}, QStringLiteral("G 大三和弦 (G-B-D)")},
                {{57, 60, 64}, QStringLiteral("Am 小三和弦 (A-C-E)")},
                {{55, 59, 62, 65}, QStringLiteral("G7 属七和弦 (G-B-D-F)")},
                {{48, 52, 55}, QStringLiteral("左手 C 大三和弦 (C3-E3-G3)")},
                {{53, 57, 60}, QStringLiteral("左手 F 大三和弦 (F3-A3-C4)")}
            };
            size_t idx = std::uniform_int_distribution<size_t>(0, kChords.size() - 1)(rng_);
            if (kChords[idx].notes == lastQuestionNotes_) idx = (idx + 1) % kChords.size();
            q.targetNotes = kChords[idx].notes;
            q.chordLabel = kChords[idx].label;
            q.forceBassClef = (q.targetNotes.back() <= 60);
        } else {
            std::vector<int> pool;
            for (int m = 48; m <= 75; ++m) if (MusicTheory::isBlackKey(m)) pool.push_back(m);
            int note = pickWeightedSingle(pool);
            q.targetNotes = { note };
            q.preferFlats = (std::uniform_int_distribution<int>(0, 1)(rng_) == 1);
            q.forceBassClef = (note < 60);
        }
    }

    currentQ_ = q;
    lastQuestionNotes_ = q.targetNotes;
    drillStaff_->setQuestion(currentQ_, levelIndex_);
}

void SightReadingPage::onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt) {
    if (!isActivePage_) {
        for (int m = 21; m <= 108; ++m) prevPressed_[m] = keys[m].pressed;
        return;
    }

    drillStaff_->tick(dt);

    // --- Rhythm Tap Mode Engine ---
    if (drillMode_ == DrillMode::RhythmTap) {
        bool anyTap = false;
        for (int m = 21; m <= 108; ++m) {
            bool down = keys[m].pressed && !keys[m].fromPlayback;
            if (down && !prevPressed_[m]) anyTap = true;
            prevPressed_[m] = down;
        }
        if (!rhythmRunning_) return;

        double beatSec = 60.0 / static_cast<double>(rhythmBpm_);
        if (rhythmCountInLeft_ > 0) {
            rhythmCountInTimer_ += dt;
            if (rhythmCountInTimer_ >= beatSec) {
                rhythmCountInTimer_ -= beatSec;
                rhythmCountInLeft_--;
                if (rhythmCountInLeft_ > 0) {
                    emit rhythmClickRequested(false);
                } else {
                    emit rhythmClickRequested(true);
                    rhythmLastClickBeat_ = 0;
                }
            }
            drillStaff_->setRhythmScene(rhythmPattern_, true, rhythmCountInLeft_, 0.0,
                                        rhythmCountInLeft_ > 0 ? QStringLiteral("听预备拍准备…") : QStringLiteral("开始敲击节奏！"), 0);
            return;
        }

        rhythmCurBeat_ += dt / beatSec;
        int curIntBeat = static_cast<int>(std::floor(rhythmCurBeat_));
        if (curIntBeat > rhythmLastClickBeat_ && curIntBeat < 4) {
            rhythmLastClickBeat_ = curIntBeat;
            emit rhythmClickRequested(curIntBeat == 0);
        }

        if (anyTap) {
            double bestDist = 1e9;
            int bestIdx = -1;
            for (size_t i = 0; i < rhythmPattern_.size(); ++i) {
                if (rhythmPattern_[i].isRest || rhythmPattern_[i].hitState != 0) continue;
                double d = std::fabs(rhythmCurBeat_ - rhythmPattern_[i].startBeat);
                if (d < bestDist && d <= 0.28) {
                    bestDist = d;
                    bestIdx = static_cast<int>(i);
                }
            }
            if (bestIdx >= 0) {
                double diffSec = (rhythmCurBeat_ - rhythmPattern_[bestIdx].startBeat) * beatSec;
                int ms = static_cast<int>(std::round(diffSec * 1000.0));
                rhythmPattern_[bestIdx].offsetMs = ms;
                rhythmPattern_[bestIdx].hitState = (std::abs(ms) <= 55) ? 1 : 2;
            } else {
                rhythmExtraTaps_++;
            }
        }

        // Mark passed unhit notes as missed
        for (auto& ev : rhythmPattern_) {
            if (!ev.isRest && ev.hitState == 0 && rhythmCurBeat_ > ev.startBeat + 0.30) {
                ev.hitState = -1;
            }
        }

        if (rhythmCurBeat_ >= 4.25) {
            rhythmRunning_ = false;
            int totalNotes = 0, hits = 0, sumAbsMs = 0;
            for (const auto& ev : rhythmPattern_) {
                if (ev.isRest) continue;
                totalNotes++;
                if (ev.hitState == 1 || ev.hitState == 2) {
                    hits++;
                    sumAbsMs += std::abs(ev.offsetMs);
                }
            }
            int score = (totalNotes > 0) ? std::max(0, static_cast<int>(std::round(100.0 * hits / (totalNotes + rhythmExtraTaps_)))) : 100;
            int avgMs = (hits > 0) ? (sumAbsMs / hits) : 0;
            totalCompleted_++;
            if (score >= 85) { totalFirstTryCorrect_++; currentCombo_++; } else { currentCombo_ = 0; }
            totalSuccessReactionMs_ += avgMs;
            if (masteryModeEnabled_) {
                auto outcome = mastery_.recordRoundResult(hits, std::max(1, totalNotes + rhythmExtraTaps_), avgMs);
                if (!masteryFilePath_.isEmpty()) mastery_.saveToFile(masteryFilePath_.toStdWString());
                refreshMasteryUi();
                emit statusNotice(QString::fromStdWString(outcome.message), !outcome.passedRound);
            }
            refreshStatsUi();
            drillStaff_->setRhythmScene(
                rhythmPattern_, false, 0, 4.0,
                QStringLiteral("本小节节奏得分 %1% · 平均误差 %2ms%3")
                    .arg(score).arg(avgMs)
                    .arg(rhythmExtraTaps_ > 0 ? QStringLiteral("（多敲 %1 次）").arg(rhythmExtraTaps_) : QString()),
                score >= 80 ? 1 : -1);
        } else {
            drillStaff_->setRhythmScene(rhythmPattern_, true, 0, rhythmCurBeat_, QString(), 0);
        }
        return;
    }

    // --- SightReading & EarTraining Mode Engine ---
    if (waitingAdvance_) {
        advanceTimerSec_ -= dt;
        for (int m = 21; m <= 108; ++m) prevPressed_[m] = keys[m].pressed;
        if (advanceTimerSec_ <= 0.0f) nextQuestion();
        return;
    }

    questionElapsedSec_ += dt;
    if (drillMode_ == DrillMode::SightReading && autoHintEnabled_ && !hintShownForQuestion_ && questionElapsedSec_ >= 3.0f) {
        hintShownForQuestion_ = true;
        drillStaff_->setHintActive(true);
        emit hintNotesChanged(currentQ_.targetNotes);
    }

    if (currentQ_.targetNotes.size() == 1) {
        for (int m = 21; m <= 108; ++m) {
            bool isDown = keys[m].pressed && !keys[m].fromPlayback;
            if (isDown && !prevPressed_[m]) {
                evaluateSinglePress(m);
                break;
            }
        }
    } else {
        evaluateChordState(keys);
    }

    for (int m = 21; m <= 108; ++m) {
        prevPressed_[m] = keys[m].pressed && !keys[m].fromPlayback;
    }
}

void SightReadingPage::evaluateSinglePress(int pressedNote) {
    int target = currentQ_.targetNotes[0];
    if (pressedNote == target) recordSuccess();
    else recordMistake(pressedNote);
}

void SightReadingPage::evaluateChordState(const std::array<KeyVisualState, 128>& keys) {
    for (int m = 21; m <= 108; ++m) {
        bool isDown = keys[m].pressed && !keys[m].fromPlayback;
        if (isDown && !prevPressed_[m]) {
            bool inTarget = std::find(currentQ_.targetNotes.begin(), currentQ_.targetNotes.end(), m)
                            != currentQ_.targetNotes.end();
            if (!inTarget) {
                recordMistake(m);
                return;
            }
        }
    }
    bool allHeld = true;
    for (int t : currentQ_.targetNotes) {
        if (!(keys[t].pressed && !keys[t].fromPlayback)) { allHeld = false; break; }
    }
    if (allHeld) recordSuccess();
}

void SightReadingPage::recordSuccess() {
    clearHintIfNeeded();
    double reactMs = std::clamp(questionElapsedSec_ * 1000.0, 80.0, 15000.0);

    totalCompleted_++;
    totalSuccessReactionMs_ += reactMs;
    if (!currentQuestionHadMistake_) {
        totalFirstTryCorrect_++;
        currentCombo_++;
        bestCombo_ = std::max(bestCombo_, currentCombo_);
    } else {
        currentCombo_ = 0;
    }

    for (int m : currentQ_.targetNotes) {
        auto& st = noteStats_[m];
        st.attempts++;
        st.totalReactionMs += reactMs;
    }

    QString okMsg;
    if (currentQ_.targetNotes.size() == 1) {
        NoteInfo ni = MusicTheory::getNoteInfo(currentQ_.targetNotes[0], currentQ_.preferFlats);
        okMsg = QStringLiteral("✓ 正确！%1 (%2) · %3 秒")
                    .arg(QString::fromStdWString(currentQ_.preferFlats ? ni.nameFlat : ni.nameSharp))
                    .arg(QString::fromStdWString(ni.solfege))
                    .arg(reactMs / 1000.0, 0, 'f', 2);
    } else {
        okMsg = QStringLiteral("✓ 和弦完整命中！%1 · %2 秒")
                    .arg(currentQ_.chordLabel)
                    .arg(reactMs / 1000.0, 0, 'f', 2);
    }
    drillStaff_->showSuccess(okMsg);
    if (masteryModeEnabled_ && drillMode_ == DrillMode::SightReading) {
        roundPromptCount_++;
        roundReactionSumMs_ += reactMs;
        if (!currentQuestionHadMistake_) roundFirstTryHits_++;
        if (roundPromptCount_ >= 10) {
            double avgResp = roundReactionSumMs_ / 10.0;
            auto outcome = mastery_.recordRoundResult(roundFirstTryHits_, 10, avgResp);
            roundPromptCount_ = 0;
            roundFirstTryHits_ = 0;
            roundReactionSumMs_ = 0.0;
            if (!masteryFilePath_.isEmpty()) mastery_.saveToFile(masteryFilePath_.toStdWString());
            emit statusNotice(QString::fromStdWString(outcome.message), !outcome.passedRound);
        }
        refreshMasteryUi();
    }
    refreshStatsUi();

    waitingAdvance_ = true;
    advanceTimerSec_ = (drillMode_ == DrillMode::EarTraining) ? 0.65f : 0.34f;
}

void SightReadingPage::recordMistake(int wrongNote) {
    currentQuestionHadMistake_ = true;
    currentCombo_ = 0;

    for (int m : currentQ_.targetNotes) {
        auto& st = noteStats_[m];
        st.attempts++;
        st.misses++;
        emit noteMistakeRecorded(m);
    }

    NoteInfo wInfo = MusicTheory::getNoteInfo(wrongNote, currentQ_.preferFlats);
    QString wName = QString::fromStdWString(currentQ_.preferFlats ? wInfo.nameFlat : wInfo.nameSharp);

    QString dirHint;
    if (currentQ_.targetNotes.size() == 1) {
        int diff = wrongNote - currentQ_.targetNotes[0];
        if (diff > 0) dirHint = QStringLiteral("偏高了 %1 个半音，往左找").arg(diff);
        else          dirHint = QStringLiteral("偏低了 %1 个半音，往右找").arg(-diff);
    } else {
        dirHint = QStringLiteral("不在目标和弦内，再听/看一遍试试");
    }

    wrongPressedNotes_ = { wrongNote };
    drillStaff_->showWrong(wrongPressedNotes_,
                           QStringLiteral("按下了 %1 — %2").arg(wName, dirHint));
    refreshStatsUi();
}

void SightReadingPage::resetStats() {
    totalCompleted_ = 0;
    totalFirstTryCorrect_ = 0;
    currentCombo_ = 0;
    bestCombo_ = 0;
    totalSuccessReactionMs_ = 0.0;
    noteStats_.clear();
    refreshStatsUi();
}

void SightReadingPage::refreshStatsUi() {
    const ThemeSpec& pal = themeSpec(theme_);
    auto applyMetricStyle = [](QLabel* lbl, const QString& qss) {
        if (lbl->styleSheet() != qss) lbl->setStyleSheet(qss);
    };
    comboValLbl_->setText(QString::number(currentCombo_));
    applyMetricStyle(comboValLbl_, QString("font-size: 20px; font-weight: 700; color: %1;").arg(pal.accentBg.name()));

    int acc = (totalCompleted_ > 0)
        ? static_cast<int>(std::round(100.0 * totalFirstTryCorrect_ / totalCompleted_))
        : 100;
    accuracyValLbl_->setText(totalCompleted_ > 0 ? QString("%1%").arg(acc) : QStringLiteral("—"));
    applyMetricStyle(accuracyValLbl_, QString("font-size: 20px; font-weight: 700; color: %1;")
        .arg((acc >= 85 ? pal.accentBg : pal.textPrimary).name()));

    if (totalCompleted_ > 0) {
        double avgVal = totalSuccessReactionMs_ / totalCompleted_;
        if (drillMode_ == DrillMode::RhythmTap) {
            reactionValLbl_->setText(QString("%1ms").arg(static_cast<int>(std::round(avgVal))));
        } else {
            reactionValLbl_->setText(QString("%1s").arg(avgVal / 1000.0, 0, 'f', 2));
        }
    } else {
        reactionValLbl_->setText(QStringLiteral("—"));
    }
    applyMetricStyle(reactionValLbl_, QString("font-size: 20px; font-weight: 700; color: %1;").arg(pal.textPrimary.name()));

    countValLbl_->setText(QString::number(totalCompleted_));
    applyMetricStyle(countValLbl_, QString("font-size: 20px; font-weight: 700; color: %1;").arg(pal.handLeft.name()));

    struct WeakEntry { int midi; int misses; double score; };
    std::vector<WeakEntry> list;
    for (const auto& [m, st] : noteStats_) {
        if (st.misses > 0 || (st.attempts > 0 && st.totalReactionMs / st.attempts > 2500.0)) {
            double avgMs = st.totalReactionMs / std::max(1, st.attempts);
            list.push_back({ m, st.misses, st.misses * 1000.0 + avgMs });
        }
    }
    std::sort(list.begin(), list.end(), [](const WeakEntry& a, const WeakEntry& b) { return a.score > b.score; });

    if (list.empty()) {
        weakNotesLbl_->setText(QStringLiteral("暂无薄弱音符。继续保持，做错或反应慢的音会自动提高强化出题概率！"));
    } else {
        QStringList lines;
        int n = std::min<int>(3, static_cast<int>(list.size()));
        for (int i = 0; i < n; ++i) {
            NoteInfo ni = MusicTheory::getNoteInfo(list[i].midi, false);
            lines << QStringLiteral("• %1 (%2) — 错 %3 次，已自动加权强化")
                         .arg(QString::fromStdWString(ni.nameSharp))
                         .arg(QString::fromStdWString(ni.solfege))
                         .arg(list[i].misses);
        }
        weakNotesLbl_->setText(lines.join("\n"));
    }
}

} // namespace piano::qtui
