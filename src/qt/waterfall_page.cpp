#include "waterfall_page.h"
#include "course_drawer_dialog.h"
#include "score_import_dialog.h"
#include "waterfall_cpu_canvas.h"
#include "waterfall_gpu_canvas.h"
#include "waterfall_scene.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

WaterfallPage::WaterfallPage(SongLibrary& library, QWidget* parent)
    : QWidget(parent), library_(library) {
    buildUi();
    setViewMode(PracticeViewMode::WaterfallOnly);
    if (!library_.songs().empty()) {
        loadSongByIndex(0);
    }
}

void WaterfallPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 6, 0, 0);
    root->setSpacing(4);

    auto* ctrlWrap = new QWidget(this);
    auto* ctrlWrapLay = new QVBoxLayout(ctrlWrap);
    ctrlWrapLay->setContentsMargins(14, 0, 14, 0);
    ctrlWrapLay->setSpacing(0);

    auto* barCard = new QFrame(ctrlWrap);
    barCard->setProperty("card", true);
    auto* cardLay = new QVBoxLayout(barCard);
    cardLay->setContentsMargins(12, 7, 12, 7);
    cardLay->setSpacing(5);

    // Row 1: Course Drawer | Song Title | View Switcher | Sheet Controls | Progress
    auto* row1 = new QHBoxLayout();
    row1->setSpacing(8);

    bookDrawerBtn_ = new QPushButton(QStringLiteral("📚 课程书架 ▾"), barCard);
    bookDrawerBtn_->setProperty("accent", true);
    bookDrawerBtn_->setCursor(Qt::PointingHandCursor);
    connect(bookDrawerBtn_, &QPushButton::clicked, this, &WaterfallPage::openCourseDrawer);
    row1->addWidget(bookDrawerBtn_);

    songTitleLbl_ = new QLabel(QStringLiteral("未选择课程"), barCard);
    songTitleLbl_->setStyleSheet("font-size: 13px; font-weight: 700;");
    songTitleLbl_->setMaximumWidth(280);
    row1->addWidget(songTitleLbl_);

    songMetaLbl_ = new QLabel(barCard);
    songMetaLbl_->setProperty("sectionTitle", true);
    row1->addWidget(songMetaLbl_);

    row1->addSpacing(8);

    static const QString kViewLabels[2] = {
        QStringLiteral("瀑布流"),
        QStringLiteral("整曲五线谱")
    };
    for (int i = 0; i < 2; ++i) {
        auto* vb = new QPushButton(kViewLabels[i], barCard);
        vb->setProperty("chip", true);
        vb->setProperty("active", i == static_cast<int>(viewMode_));
        vb->setCursor(Qt::PointingHandCursor);
        connect(vb, &QPushButton::clicked, this, [this, i]() {
            setViewMode(static_cast<PracticeViewMode>(i));
        });
        viewBtns_[i] = vb;
        row1->addWidget(vb);
    }

    zoomOutBtn_ = new QPushButton(QStringLiteral("字−"), barCard);
    zoomOutBtn_->setProperty("chip", true);
    zoomOutBtn_->setToolTip(QStringLiteral("缩小五线谱（也可按住 Ctrl + 滚轮）"));
    zoomOutBtn_->setCursor(Qt::PointingHandCursor);
    connect(zoomOutBtn_, &QPushButton::clicked, this, [this]() {
        if (sheetWidget_) sheetWidget_->setZoomScale(sheetWidget_->zoomScale() - 0.10f);
    });
    zoomInBtn_ = new QPushButton(QStringLiteral("字+"), barCard);
    zoomInBtn_->setProperty("chip", true);
    zoomInBtn_->setToolTip(QStringLiteral("放大五线谱（也可按住 Ctrl + 滚轮）"));
    zoomInBtn_->setCursor(Qt::PointingHandCursor);
    connect(zoomInBtn_, &QPushButton::clicked, this, [this]() {
        if (sheetWidget_) sheetWidget_->setZoomScale(sheetWidget_->zoomScale() + 0.10f);
    });
    row1->addWidget(zoomOutBtn_);
    row1->addWidget(zoomInBtn_);

    twoPageBtn_ = new QPushButton(QStringLiteral("双页"), barCard);
    twoPageBtn_->setProperty("chip", true);
    twoPageBtn_->setProperty("active", true);
    twoPageBtn_->setToolTip(QStringLiteral("大于 1 页时自动左右双页展开（再点切换为单页居中）"));
    twoPageBtn_->setCursor(Qt::PointingHandCursor);
    connect(twoPageBtn_, &QPushButton::clicked, this, [this]() {
        if (!sheetWidget_) return;
        bool next = !sheetWidget_->twoPageSpread();
        sheetWidget_->setTwoPageSpread(next);
        twoPageBtn_->setProperty("active", next);
        twoPageBtn_->style()->unpolish(twoPageBtn_);
        twoPageBtn_->style()->polish(twoPageBtn_);
    });
    row1->addWidget(twoPageBtn_);

    pedalTurnBtn_ = new QPushButton(QStringLiteral("踏板翻页"), barCard);
    pedalTurnBtn_->setProperty("chip", true);
    pedalTurnBtn_->setProperty("active", false);
    pedalTurnBtn_->setToolTip(QStringLiteral("开启后，在整曲五线谱自由看谱时轻踩踏板即可免手翻页"));
    pedalTurnBtn_->setCursor(Qt::PointingHandCursor);
    connect(pedalTurnBtn_, &QPushButton::clicked, this, [this]() {
        pedalPageTurn_ = !pedalPageTurn_;
        pedalTurnBtn_->setProperty("active", pedalPageTurn_);
        pedalTurnBtn_->style()->unpolish(pedalTurnBtn_);
        pedalTurnBtn_->style()->polish(pedalTurnBtn_);
        emit statusNotice(pedalPageTurn_
            ? QStringLiteral("踏板免手翻页已开启：自由看谱时轻踩一下踏板即可翻到下一页")
            : QStringLiteral("踏板免手翻页已关闭"));
    });
    row1->addWidget(pedalTurnBtn_);

    row1->addStretch(1);
    progressLbl_ = new QLabel(barCard);
    progressLbl_->setProperty("muted", true);
    row1->addWidget(progressLbl_);
    cardLay->addLayout(row1);

    lessonTipLbl_ = new QLabel(barCard);
    lessonTipLbl_->setProperty("muted", true);
    lessonTipLbl_->setWordWrap(true);
    cardLay->addWidget(lessonTipLbl_);

    // Row 2: Transport | Hand Split | Mode Chips | Tempo | A-B Loop
    auto* row2 = new QHBoxLayout();
    row2->setSpacing(5);

    playBtn_ = new QPushButton(QStringLiteral("▶ 开始跟弹"), barCard);
    playBtn_->setProperty("accent", true);
    playBtn_->setCursor(Qt::PointingHandCursor);
    connect(playBtn_, &QPushButton::clicked, this, &WaterfallPage::togglePlayPause);
    row2->addWidget(playBtn_);

    auto* restartBtn = new QPushButton(QStringLiteral("↺ 重来"), barCard);
    restartBtn->setCursor(Qt::PointingHandCursor);
    connect(restartBtn, &QPushButton::clicked, this, &WaterfallPage::restartSong);
    row2->addWidget(restartBtn);
    row2->addSpacing(3);

    static const QString kHandLabels[4] = {
        QStringLiteral("双手"), QStringLiteral("只练右手"),
        QStringLiteral("只练左手"), QStringLiteral("全曲示范")
    };
    for (int i = 0; i < 4; ++i) {
        auto* hb = new QPushButton(kHandLabels[i], barCard);
        hb->setProperty("chip", true);
        hb->setProperty("active", i == 0);
        hb->setCursor(Qt::PointingHandCursor);
        connect(hb, &QPushButton::clicked, this, [this, i]() {
            setHandMode(static_cast<PracticeHandMode>(i));
        });
        handBtns_[i] = hb;
        row2->addWidget(hb);
    }
    row2->addSpacing(4);

    auto makeChipToggle = [&](const QString& text, const QString& tip, bool initVal, QPushButton*& outBtn) {
        outBtn = new QPushButton(text, barCard);
        outBtn->setProperty("chip", true);
        outBtn->setProperty("active", initVal);
        outBtn->setToolTip(tip);
        outBtn->setCursor(Qt::PointingHandCursor);
        row2->addWidget(outBtn);
    };
    auto setChipActive = [](QPushButton* b, bool on) {
        if (!b) return;
        b->setProperty("active", on);
        b->style()->unpolish(b);
        b->style()->polish(b);
    };

    makeChipToggle(QStringLiteral("等待"), QStringLiteral("等待模式：按对目标音符才继续前进"), engine_.waitMode(), waitBtn_);
    makeChipToggle(QStringLiteral("预备拍"), QStringLiteral("开始前先打 1 小节预备拍倒计时"), engine_.countInEnabled(), countInBtn_);
    makeChipToggle(QStringLiteral("渐进"), QStringLiteral("A–B 循环达标 (≥90%) 自动提速 +5%"), engine_.autoSpeedTrain(), speedTrainBtn_);
    makeChipToggle(QStringLiteral("跟速"), QStringLiteral("智能跟速伴奏：伴奏平滑跟随你实际弹奏的速度"), engine_.adaptiveTempoEnabled(), adaptiveBtn_);
    makeChipToggle(QStringLiteral("指法"), QStringLiteral("在瀑布流音条与五线谱上显示音名和指法"), showBarLabels_, labelBtn_);

    connect(waitBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        bool next = !engine_.waitMode();
        engine_.setWaitMode(next);
        setChipActive(waitBtn_, next);
        if (!next && !lastWaitingHints_.empty()) {
            lastWaitingHints_.clear();
            emit hintNotesChanged({});
        }
    });
    connect(countInBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        bool next = !engine_.countInEnabled();
        engine_.setCountInEnabled(next);
        setChipActive(countInBtn_, next);
    });
    connect(speedTrainBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        bool next = !engine_.autoSpeedTrain();
        engine_.setAutoSpeedTrain(next);
        setChipActive(speedTrainBtn_, next);
        if (next && (engine_.loopA() < 0.0 || engine_.loopB() <= engine_.loopA())) {
            emit statusNotice(QStringLiteral("渐进提速已开启：请先用右侧「设A / 设B」划定要死磕的小节区间"));
        }
    });
    connect(adaptiveBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        bool next = !engine_.adaptiveTempoEnabled();
        engine_.setAdaptiveTempoEnabled(next);
        setChipActive(adaptiveBtn_, next);
        if (next) {
            setChipActive(waitBtn_, false);
            emit statusNotice(QStringLiteral("智能跟速伴奏已开启（自动切流畅模式）：伴奏将实时跟随你的实际弹奏速度呼吸！"));
        }
        updateControlLabels();
    });
    connect(labelBtn_, &QPushButton::clicked, this, [this, setChipActive]() {
        showBarLabels_ = !showBarLabels_;
        setChipActive(labelBtn_, showBarLabels_);
        if (gpuCanvas_) gpuCanvas_->setShowLabels(showBarLabels_);
        if (cpuCanvas_) cpuCanvas_->setShowLabels(showBarLabels_);
        if (sheetWidget_) sheetWidget_->setShowLabels(showBarLabels_);
    });

    row2->addSpacing(4);
    speedSlider_ = new QSlider(Qt::Horizontal, barCard);
    speedSlider_->setRange(25, 125);
    speedSlider_->setSingleStep(5);
    speedSlider_->setValue(100);
    speedSlider_->setFixedWidth(82);
    speedValLbl_ = new QLabel(QStringLiteral("100%"), barCard);
    speedValLbl_->setFixedWidth(68);
    connect(speedSlider_, &QSlider::valueChanged, this, [this](int val) {
        engine_.setSpeedPercent(val);
        updateControlLabels();
    });
    row2->addWidget(speedSlider_);
    row2->addWidget(speedValLbl_);

    row2->addStretch(1);

    loopABtn_ = new QPushButton(QStringLiteral("设A"), barCard);
    loopABtn_->setProperty("chip", true);
    loopABtn_->setCursor(Qt::PointingHandCursor);
    connect(loopABtn_, &QPushButton::clicked, this, &WaterfallPage::setLoopPointA);

    loopBBtn_ = new QPushButton(QStringLiteral("设B"), barCard);
    loopBBtn_->setProperty("chip", true);
    loopBBtn_->setCursor(Qt::PointingHandCursor);
    connect(loopBBtn_, &QPushButton::clicked, this, &WaterfallPage::setLoopPointB);

    loopClearBtn_ = new QPushButton(QStringLiteral("清循环"), barCard);
    loopClearBtn_->setProperty("chip", true);
    loopClearBtn_->setCursor(Qt::PointingHandCursor);
    connect(loopClearBtn_, &QPushButton::clicked, this, &WaterfallPage::clearLoop);

    row2->addWidget(loopABtn_);
    row2->addWidget(loopBBtn_);
    row2->addWidget(loopClearBtn_);
    cardLay->addLayout(row2);

    ctrlWrapLay->addWidget(barCard);
    root->addWidget(ctrlWrap);

    auto handleReplay = [this]() {
        restartSong();
        startCountInIfEnabled();
        engine_.setPlaying(true);
        updateControlLabels();
    };
    auto handleNextOrPractice = [this]() {
        if (engine_.handMode() == PracticeHandMode::DemoAuto) {
            setHandMode(PracticeHandMode::BothHands);
            restartSong();
            startCountInIfEnabled();
            engine_.setPlaying(true);
            updateControlLabels();
            return;
        }
        if (currentSongIndex_ + 1 < static_cast<int>(library_.songs().size())) {
            loadSongByIndex(currentSongIndex_ + 1);
            startCountInIfEnabled();
            engine_.setPlaying(true);
            updateControlLabels();
        }
    };

    // Sheet Music Stage
    sheetWidget_ = new SheetMusicWidget(this);
    connect(sheetWidget_, &SheetMusicWidget::seekRequested, this, &WaterfallPage::seekToBeat);
    connect(sheetWidget_, &SheetMusicWidget::replayRequested, this, handleReplay);
    connect(sheetWidget_, &SheetMusicWidget::nextOrPracticeRequested, this, handleNextOrPractice);
    connect(sheetWidget_, &SheetMusicWidget::loopWorstMeasureRequested, this, &WaterfallPage::loopSingleMeasure);
    root->addWidget(sheetWidget_, 1);

    // Waterfall Stage: Dual GPU (OpenGL SDF) + CPU (QPainter Fallback) Stack
    waterfallStack_ = new QStackedWidget(this);
    gpuCanvas_ = new WaterfallGpuCanvas(waterfallStack_);
    cpuCanvas_ = new WaterfallCpuCanvas(waterfallStack_);
    waterfallStack_->addWidget(gpuCanvas_); // index 0 = GPU
    waterfallStack_->addWidget(cpuCanvas_); // index 1 = CPU fallback

    connect(gpuCanvas_, &WaterfallGpuCanvas::seekRequested, this, &WaterfallPage::seekToBeat);
    connect(gpuCanvas_, &WaterfallGpuCanvas::replayRequested, this, handleReplay);
    connect(gpuCanvas_, &WaterfallGpuCanvas::nextLessonRequested, this, handleNextOrPractice);
    connect(gpuCanvas_, &WaterfallGpuCanvas::loopWorstMeasureRequested, this, &WaterfallPage::loopSingleMeasure);
    connect(gpuCanvas_, &WaterfallGpuCanvas::gpuInitFailed, this, [this](const QString& reason) {
        gpuAccelEnabled_ = false;
        syncActiveWaterfallCanvas();
        emit statusNotice(reason, true);
    });

    connect(cpuCanvas_, &WaterfallCpuCanvas::seekRequested, this, &WaterfallPage::seekToBeat);
    connect(cpuCanvas_, &WaterfallCpuCanvas::replayRequested, this, handleReplay);
    connect(cpuCanvas_, &WaterfallCpuCanvas::nextLessonRequested, this, handleNextOrPractice);
    connect(cpuCanvas_, &WaterfallCpuCanvas::loopWorstMeasureRequested, this, &WaterfallPage::loopSingleMeasure);

    syncActiveWaterfallCanvas();
    root->addWidget(waterfallStack_, 1);
}

void WaterfallPage::syncActiveWaterfallCanvas() {
    if (!waterfallStack_) return;
    waterfallStack_->setCurrentIndex(gpuAccelEnabled_ ? 0 : 1);
}

void WaterfallPage::setGpuAccelerationEnabled(bool enabled) {
    gpuAccelEnabled_ = enabled;
    syncActiveWaterfallCanvas();
}

double WaterfallPage::defaultStartBeatForView() const {
    return (viewMode_ == PracticeViewMode::FullSheetScore) ? 0.0 : -1.0;
}

void WaterfallPage::setViewMode(PracticeViewMode mode) {
    viewMode_ = mode;
    for (int i = 0; i < 2; ++i) {
        viewBtns_[i]->setProperty("active", i == static_cast<int>(mode));
        viewBtns_[i]->style()->unpolish(viewBtns_[i]);
        viewBtns_[i]->style()->polish(viewBtns_[i]);
    }
    if (mode == PracticeViewMode::WaterfallOnly) {
        sheetWidget_->hide();
        waterfallStack_->show();
        if (zoomOutBtn_) zoomOutBtn_->hide();
        if (zoomInBtn_) zoomInBtn_->hide();
        if (twoPageBtn_) twoPageBtn_->hide();
        if (pedalTurnBtn_) pedalTurnBtn_->hide();
    } else {
        sheetWidget_->setDisplayMode(SheetDisplayMode::FullScore);
        sheetWidget_->show();
        waterfallStack_->hide();
        if (zoomOutBtn_) zoomOutBtn_->show();
        if (zoomInBtn_) zoomInBtn_->show();
        if (twoPageBtn_) twoPageBtn_->show();
        if (pedalTurnBtn_) pedalTurnBtn_->show();
    }
}

void WaterfallPage::setTheme(UiTheme theme) {
    theme_ = theme;
    if (gpuCanvas_) gpuCanvas_->setTheme(theme);
    if (cpuCanvas_) cpuCanvas_->setTheme(theme);
    if (sheetWidget_) sheetWidget_->setTheme(theme);
}

void WaterfallPage::setShowSolfege(bool solfege) {
    showSolfege_ = solfege;
    if (gpuCanvas_) gpuCanvas_->setShowSolfege(solfege);
    if (cpuCanvas_) cpuCanvas_->setShowSolfege(solfege);
    if (sheetWidget_) sheetWidget_->setShowSolfege(solfege);
}

void WaterfallPage::setAnimationsEnabled(bool enabled) {
    animationsEnabled_ = enabled;
    if (gpuCanvas_) gpuCanvas_->setAnimationsEnabled(enabled);
    if (cpuCanvas_) cpuCanvas_->setAnimationsEnabled(enabled);
}

void WaterfallPage::setActivePage(bool active) {
    isActivePage_ = active;
    if (!active) pauseAndRelease();
}

void WaterfallPage::scrollSheetPages(int deltaPages) {
    if (sheetWidget_ && viewMode_ == PracticeViewMode::FullSheetScore) {
        sheetWidget_->scrollByPages(deltaPages);
    }
}

void WaterfallPage::togglePlayShortcut() {
    togglePlayPause();
}

void WaterfallPage::restartShortcut() {
    restartSong();
    startCountInIfEnabled();
    engine_.setPlaying(true);
    updateControlLabels();
}

void WaterfallPage::toggleViewShortcut() {
    setViewMode(viewMode_ == PracticeViewMode::WaterfallOnly
                    ? PracticeViewMode::FullSheetScore
                    : PracticeViewMode::WaterfallOnly);
}

void WaterfallPage::nudgeMeasures(int deltaMeasures) {
    double bb = engine_.barBeats();
    double curBar = std::floor(std::max(0.0, engine_.currentBeat()) / bb);
    seekToBeat(std::max(0.0, (curBar + deltaMeasures) * bb));
}

void WaterfallPage::emitReleasedNotes(const std::vector<int>& notes) {
    for (int m : notes) emit autoNoteOff(m);
}

void WaterfallPage::pauseAndRelease() {
    emitReleasedNotes(engine_.pause());
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::loadSongByIndex(int index) {
    if (index < 0 || index >= static_cast<int>(library_.songs().size())) return;
    pauseAndRelease();
    currentSongIndex_ = index;
    engine_.loadSong(library_.songs()[index], defaultStartBeatForView());
    wrongLiveNotes_.clear();
    timingText_.clear();
    if (sheetWidget_) sheetWidget_->resetScroll();
    updateControlLabels();
}

void WaterfallPage::loadCustomSong(const SongData& song, bool preferSheetView) {
    int idx = library_.addOrUpdateExternalSong(song);
    loadSongByIndex(idx);
    if (preferSheetView) setViewMode(PracticeViewMode::FullSheetScore);
}

void WaterfallPage::setPracticeSummaryText(const QString& summary) {
    practiceSummaryText_ = summary;
}

bool WaterfallPage::importExternalScoreFile(const QString& filePath) {
    SongData s{};
    std::wstring err;
    if (!library_.loadExternalScore(filePath.toStdWString(), s, err)) {
        emit statusNotice(QStringLiteral("导入曲谱失败: ") + QString::fromStdWString(err), true);
        return false;
    }
    int idx = library_.addOrUpdateExternalSong(s);
    loadSongByIndex(idx);
    emit statusNotice(QStringLiteral("已导入曲谱: ") + QString::fromStdWString(s.title));
    return true;
}

void WaterfallPage::openCourseDrawer() {
    pauseAndRelease();
    CourseDrawerDialog dlg(library_, currentSongIndex_, practiceSummaryText_, theme_, this);
    if (dlg.exec() == QDialog::Accepted) {
        loadSongByIndex(dlg.chosenIndex());
    } else if (dlg.statsRequested()) {
        emit practiceStatsRequested();
    }
}

void WaterfallPage::openImportScoreDialog() {
    pauseAndRelease();
    ScoreImportDialog dlg(library_, theme_, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.firstImportedFilePath().isEmpty()) {
        importExternalScoreFile(dlg.firstImportedFilePath());
        if (dlg.importedCount() > 1) {
            emit statusNotice(QStringLiteral("已批量导入 %1 首曲谱并归档到「我的教材」书架！")
                                  .arg(dlg.importedCount()));
        }
    }
}

void WaterfallPage::startCountInIfEnabled() {
    if (engine_.startCountInIfEnabled()) {
        emit countInClickRequested(true);
    }
}

void WaterfallPage::togglePlayPause() {
    if (engine_.song().notes.empty()) return;
    if (engine_.isFinished()) {
        restartSong();
        startCountInIfEnabled();
        engine_.setPlaying(true);
    } else if (!engine_.isPlaying()) {
        double startRef = (engine_.loopA() >= 0.0) ? engine_.loopA() + 0.05 : 0.05;
        if (engine_.currentBeat() <= startRef) {
            startCountInIfEnabled();
        }
        engine_.setPlaying(true);
    } else {
        emitReleasedNotes(engine_.pause());
    }
    updateControlLabels();
}

void WaterfallPage::restartSong() {
    emitReleasedNotes(engine_.restart(defaultStartBeatForView()));
    wrongLiveNotes_.clear();
    timingText_.clear();
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::seekToBeat(double beat) {
    emitReleasedNotes(engine_.seekToBeat(beat));
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::setHandMode(PracticeHandMode mode) {
    emitReleasedNotes(engine_.setHandMode(mode));
    for (int i = 0; i < 4; ++i) {
        handBtns_[i]->setProperty("active", i == static_cast<int>(mode));
        handBtns_[i]->style()->unpolish(handBtns_[i]);
        handBtns_[i]->style()->polish(handBtns_[i]);
    }
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateControlLabels();
}

void WaterfallPage::setLoopPointA() {
    int bar = engine_.setLoopPointA();
    updateControlLabels();
    emit statusNotice(QStringLiteral("已设循环起点 A: 第 %1 小节").arg(bar));
}

void WaterfallPage::setLoopPointB() {
    auto [barA, barB] = engine_.setLoopPointB();
    updateControlLabels();
    emit statusNotice(QStringLiteral("已开启 A–B 循环：第 %1 → %2 小节").arg(barA).arg(barB));
}

void WaterfallPage::clearLoop() {
    engine_.clearLoop();
    updateControlLabels();
}

void WaterfallPage::loopSingleMeasure(int measureIdx) {
    emitReleasedNotes(engine_.loopSingleMeasure(measureIdx, defaultStartBeatForView()));
    if (waitBtn_) {
        waitBtn_->setProperty("active", true);
        waitBtn_->style()->unpolish(waitBtn_);
        waitBtn_->style()->polish(waitBtn_);
    }
    startCountInIfEnabled();
    engine_.setPlaying(true);
    updateControlLabels();
    emit statusNotice(QStringLiteral("已锁定难点：第 %1 小节 A–B 循环死磕（等待模式已开启）").arg(measureIdx + 1));
}

void WaterfallPage::updateControlLabels() {
    const auto& song = engine_.song();
    auto prog = library_.getProgress(song.id);
    QString fullTitle = QString::fromStdWString(song.title) + " " + waterfallStarsText(prog.stars);
    QFontMetrics fm(songTitleLbl_->font());
    songTitleLbl_->setText(fm.elidedText(fullTitle, Qt::ElideRight, 272));
    songTitleLbl_->setToolTip(fullTitle);

    int effBpm = engine_.effectiveBpm();
    QString keyBadge;
    if (song.keyFifths > 0) keyBadge = QStringLiteral(" · %1♯").arg(song.keyFifths);
    else if (song.keyFifths < 0) keyBadge = QStringLiteral(" · %1♭").arg(-song.keyFifths);
    songMetaLbl_->setText(QStringLiteral("%1/%2 拍%3 · %4 BPM")
                              .arg(song.beatsPerBar).arg(song.beatUnit)
                              .arg(keyBadge).arg(song.defaultBpm));
    lessonTipLbl_->setText(QString::fromStdWString(song.lessonTip));
    speedValLbl_->setText(engine_.adaptiveTempoEnabled()
        ? QStringLiteral("跟速 %1").arg(effBpm)
        : QString("%1%·%2").arg(engine_.speedPercent()).arg(effBpm));

    playBtn_->setText(engine_.isPlaying()
                          ? QStringLiteral("⏸ 暂停")
                          : (engine_.handMode() == PracticeHandMode::DemoAuto
                                 ? QStringLiteral("▶ 播放示范")
                                 : QStringLiteral("▶ 开始跟弹")));

    double bb = engine_.barBeats();
    int curBar = std::max(1, static_cast<int>(std::floor(std::max(0.0, engine_.currentBeat()) / bb)) + 1);
    int totBar = std::max(1, static_cast<int>(std::ceil(song.totalBeats / bb)));
    if (engine_.handMode() == PracticeHandMode::DemoAuto) {
        progressLbl_->setText(QStringLiteral("第 %1/%2 小节 · 示范模式").arg(curBar).arg(totBar));
    } else {
        progressLbl_->setText(QStringLiteral("第 %1/%2 小节 · 命中 %3%")
                                  .arg(curBar).arg(totBar).arg(engine_.liveAccuracyPct()));
    }

    loopABtn_->setProperty("active", engine_.loopA() >= 0.0);
    loopBBtn_->setProperty("active", engine_.loopB() > engine_.loopA() && engine_.loopA() >= 0.0);
    loopABtn_->style()->unpolish(loopABtn_); loopABtn_->style()->polish(loopABtn_);
    loopBBtn_->style()->unpolish(loopBBtn_); loopBBtn_->style()->polish(loopBBtn_);
}

void WaterfallPage::onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal) {
    if (pedalTurnCooldown_ > 0.0f) pedalTurnCooldown_ = std::max(0.0f, pedalTurnCooldown_ - dt);

    if (!isActivePage_) {
        for (int m = 21; m <= 108; ++m) prevPressed_[m] = keys[m].pressed;
        prevSustainDown_ = sustainPedal;
        return;
    }

    if (pedalPageTurn_ && viewMode_ == PracticeViewMode::FullSheetScore && !engine_.isPlaying()) {
        if (sustainPedal && !prevSustainDown_ && pedalTurnCooldown_ <= 0.0f) {
            pedalTurnCooldown_ = 0.55f;
            sheetWidget_->scrollByPages(1);
        }
    }
    prevSustainDown_ = sustainPedal;

    if (gpuAccelEnabled_ && gpuCanvas_) gpuCanvas_->tickAnimations(dt);
    else if (cpuCanvas_) cpuCanvas_->tickAnimations(dt);

    if (wrongNoteClearTimer_ > 0.0f) {
        wrongNoteClearTimer_ -= dt;
        if (wrongNoteClearTimer_ <= 0.0f) wrongLiveNotes_.clear();
    }
    if (timingClearTimer_ > 0.0f) {
        timingClearTimer_ -= dt;
        if (timingClearTimer_ <= 0.0f) timingText_.clear();
    }

    std::vector<int> newlyPressed;
    for (int m = 21; m <= 108; ++m) {
        bool down = keys[m].pressed && !keys[m].fromPlayback;
        if (down && !prevPressed_[m]) newlyPressed.push_back(m);
        prevPressed_[m] = down;
    }

    const bool wasPlaying = engine_.isPlaying();
    const PracticeTickResult tickRes = engine_.tick(newlyPressed, dt);

    if (tickRes.countInClick) emit countInClickRequested(tickRes.countInClickAccented);
    for (const auto& [midi, vel] : tickRes.autoNoteOns) emit autoNoteOn(midi, vel);
    for (int midi : tickRes.autoNoteOffs) emit autoNoteOff(midi);
    for (const auto& [midi, isLeft] : tickRes.hitBursts) {
        if (gpuAccelEnabled_ && gpuCanvas_) gpuCanvas_->addHitBurst(midi, isLeft);
        else if (cpuCanvas_) cpuCanvas_->addHitBurst(midi, isLeft);
    }
    for (int midi : tickRes.mistakeMidiNotes) {
        wrongLiveNotes_ = { midi };
        wrongNoteClearTimer_ = 0.65f;
        emit noteMistakeRecorded(midi);
    }
    if (tickRes.timingUpdated) {
        timingText_ = QString::fromStdWString(tickRes.timingText);
        timingState_ = tickRes.timingState;
        timingClearTimer_ = 1.15f;
    }
    if (tickRes.speedChangedThisTick) {
        speedSlider_->blockSignals(true);
        speedSlider_->setValue(engine_.speedPercent());
        speedSlider_->blockSignals(false);
    }
    if (!tickRes.noticeMessage.empty()) {
        emit statusNotice(QString::fromStdWString(tickRes.noticeMessage), tickRes.noticeIsWarning);
    }
    if (tickRes.completedThisTick && tickRes.recordCompletionEligible) {
        library_.recordCompletion(engine_.song().id, tickRes.completedAccuracyPct);
    }
    if (wasPlaying || tickRes.completedThisTick) {
        updateControlLabels();
    }

    if (tickRes.waitingHints != lastWaitingHints_) {
        lastWaitingHints_ = tickRes.waitingHints;
        emit hintNotesChanged(tickRes.waitingHints);
    }

    int worstMistakes = 0;
    int worstBar = engine_.findWorstMeasure(worstMistakes);
    const int acc = engine_.finalAccuracyPct();
    const int stars = engine_.finalStarsEarned();

    if (waterfallStack_->isVisible()) {
        WaterfallSceneSnapshot snap{};
        snap.song = &engine_.song();
        snap.states = engine_.noteStates();
        snap.currentBeat = engine_.currentBeat();
        snap.handMode = engine_.handMode();
        snap.transposeSemitones = engine_.transposeSemitones();
        snap.loopA = engine_.loopA();
        snap.loopB = engine_.loopB();
        snap.isWaiting = tickRes.isWaitingNow;
        snap.countInBeatLeft = engine_.countInBeatsRemaining();
        snap.timingText = timingText_;
        snap.timingState = timingState_;
        snap.finished = engine_.isFinished();
        snap.accuracyPct = acc;
        snap.starsEarned = stars;
        snap.worstMeasureIdx = worstBar;
        snap.worstMeasureMistakes = worstMistakes;
        if (gpuAccelEnabled_ && gpuCanvas_) gpuCanvas_->setSceneSnapshot(snap);
        else if (cpuCanvas_) cpuCanvas_->setSceneSnapshot(snap);
    }

    if (sheetWidget_->isVisible()) {
        const auto& song = engine_.song();
        const auto& states = engine_.noteStates();
        std::vector<SheetNoteRenderState> sStates(song.notes.size());
        for (size_t i = 0; i < song.notes.size(); ++i) {
            const auto& n = song.notes[i];
            bool isAuto = engine_.isHandAutoPlayed(n.hand);
            bool isHit = (i < states.size() && states[i].hit);
            bool isWait = tickRes.isWaitingNow && !isAuto && !isHit && (n.startBeat <= engine_.currentBeat() + 0.08);
            sStates[i] = { isHit, isAuto, isWait };
        }
        double bb = engine_.barBeats();
        int curMeasureIdx = std::clamp(
            static_cast<int>(std::floor(std::max(0.0, engine_.currentBeat()) / bb)),
            0, std::max(0, static_cast<int>(engine_.measureMistakes().size()) - 1));
        QString repeatBadge = QString::fromStdWString(engine_.repeatStatusBadge(curMeasureIdx));

        sheetWidget_->setSceneData(&song, sStates, engine_.measureMistakes(), wrongLiveNotes_,
                                   engine_.currentBeat(), engine_.loopA(), engine_.loopB(),
                                   engine_.isPlaying(), tickRes.isWaitingNow,
                                   engine_.countInBeatsRemaining(), timingText_, timingState_, repeatBadge,
                                   engine_.isFinished(), engine_.handMode() == PracticeHandMode::DemoAuto,
                                   acc, stars, worstBar, worstMistakes);
    }
}

} // namespace piano::qtui
