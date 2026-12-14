#include "waterfall_page.h"
#include "waterfall_cpu_canvas.h"
#include "waterfall_gpu_canvas.h"
#include "waterfall_scene.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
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
    root->setContentsMargins(0, 2, 0, 0);
    root->setSpacing(2);

    // Ultra-clean 26px single-line song/progress ribbon (zero button clutter!)
    auto* infoStrip = new QWidget(this);
    infoStrip->setFixedHeight(26);
    auto* infoLay = new QHBoxLayout(infoStrip);
    infoLay->setContentsMargins(16, 0, 16, 0);
    infoLay->setSpacing(10);

    songTitleLbl_ = new QLabel(QStringLiteral("未选择课程"), infoStrip);
    songTitleLbl_->setStyleSheet("font-size: 12px; font-weight: 700;");
    infoLay->addWidget(songTitleLbl_);

    lessonTipLbl_ = new QLabel(infoStrip);
    lessonTipLbl_->setProperty("muted", true);
    lessonTipLbl_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    infoLay->addWidget(lessonTipLbl_, 1);

    progressLbl_ = new QLabel(infoStrip);
    progressLbl_->setProperty("sectionTitle", true);
    infoLay->addWidget(progressLbl_);

    root->addWidget(infoStrip);

    auto handleReplay = [this]() {
        restartSong();
        startCountInIfEnabled();
        engine_.setPlaying(true);
        updateInfoStrip();
        emit practiceStateChanged();
    };
    auto handleNextOrPractice = [this]() {
        if (engine_.handMode() == PracticeHandMode::DemoAuto) {
            setHandMode(PracticeHandMode::BothHands);
            restartSong();
            startCountInIfEnabled();
            engine_.setPlaying(true);
            updateInfoStrip();
            emit practiceStateChanged();
            return;
        }
        if (currentSongIndex_ + 1 < static_cast<int>(library_.songs().size())) {
            loadSongByIndex(currentSongIndex_ + 1);
            startCountInIfEnabled();
            engine_.setPlaying(true);
            updateInfoStrip();
            emit practiceStateChanged();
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
    waterfallStack_->addWidget(gpuCanvas_);
    waterfallStack_->addWidget(cpuCanvas_);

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
    if (mode == PracticeViewMode::WaterfallOnly) {
        sheetWidget_->hide();
        waterfallStack_->show();
    } else {
        sheetWidget_->setDisplayMode(SheetDisplayMode::FullScore);
        sheetWidget_->show();
        waterfallStack_->hide();
    }
    emit practiceStateChanged();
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
    updateInfoStrip();
    emit practiceStateChanged();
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
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::loadSongByIndex(int index) {
    if (index < 0 || index >= static_cast<int>(library_.songs().size())) return;
    pauseAndRelease();
    currentSongIndex_ = index;
    engine_.loadSong(library_.songs()[index], defaultStartBeatForView());
    wrongLiveNotes_.clear();
    timingText_.clear();
    if (sheetWidget_) sheetWidget_->resetScroll();
    updateInfoStrip();
    emit practiceStateChanged();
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
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::restartSong() {
    emitReleasedNotes(engine_.restart(defaultStartBeatForView()));
    wrongLiveNotes_.clear();
    timingText_.clear();
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::seekToBeat(double beat) {
    emitReleasedNotes(engine_.seekToBeat(beat));
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::setHandMode(PracticeHandMode mode) {
    emitReleasedNotes(engine_.setHandMode(mode));
    if (!lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::setWaitMode(bool enabled) {
    engine_.setWaitMode(enabled);
    if (!enabled && !lastWaitingHints_.empty()) {
        lastWaitingHints_.clear();
        emit hintNotesChanged({});
    }
    emit practiceStateChanged();
}

void WaterfallPage::setCountInEnabled(bool enabled) {
    engine_.setCountInEnabled(enabled);
    emit practiceStateChanged();
}

void WaterfallPage::setAutoSpeedTrain(bool enabled) {
    engine_.setAutoSpeedTrain(enabled);
    if (enabled && (engine_.loopA() < 0.0 || engine_.loopB() <= engine_.loopA())) {
        emit statusNotice(QStringLiteral("循环自动提速已开启：请在「练琴设置」中先设好 A–B 循环小节"));
    }
    emit practiceStateChanged();
}

void WaterfallPage::setAdaptiveTempoEnabled(bool enabled) {
    engine_.setAdaptiveTempoEnabled(enabled);
    if (enabled) {
        emit statusNotice(QStringLiteral("智能跟速伴奏已开启（自动切流畅模式）：伴奏将跟随你的实际速度"));
    }
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::setShowBarLabels(bool enabled) {
    showBarLabels_ = enabled;
    if (gpuCanvas_) gpuCanvas_->setShowLabels(enabled);
    if (cpuCanvas_) cpuCanvas_->setShowLabels(enabled);
    if (sheetWidget_) sheetWidget_->setShowLabels(enabled);
    emit practiceStateChanged();
}

void WaterfallPage::setSpeedPercent(int pct) {
    engine_.setSpeedPercent(pct);
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::stepSpeedPercent(int deltaPct) {
    setSpeedPercent(engine_.speedPercent() + deltaPct);
}

void WaterfallPage::setLoopPointA() {
    int bar = engine_.setLoopPointA();
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已设循环起点 A：第 %1 小节").arg(bar));
}

void WaterfallPage::setLoopPointB() {
    auto [barA, barB] = engine_.setLoopPointB();
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已开启 A–B 循环：第 %1 → %2 小节").arg(barA).arg(barB));
}

void WaterfallPage::clearLoop() {
    engine_.clearLoop();
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::adjustSheetZoom(float delta) {
    if (sheetWidget_) {
        sheetWidget_->setZoomScale(sheetWidget_->zoomScale() + delta);
    }
}

void WaterfallPage::setTwoPageSpread(bool enabled) {
    if (sheetWidget_) sheetWidget_->setTwoPageSpread(enabled);
    emit practiceStateChanged();
}

void WaterfallPage::setPedalPageTurn(bool enabled) {
    pedalPageTurn_ = enabled;
    emit statusNotice(enabled
        ? QStringLiteral("踏板免手翻页已开启：自由看谱时轻踩踏板即可翻到下一页")
        : QStringLiteral("踏板免手翻页已关闭"));
    emit practiceStateChanged();
}

PracticeSettingsSnapshot WaterfallPage::practiceSettingsSnapshot() const {
    PracticeSettingsSnapshot st{};
    st.handMode = engine_.handMode();
    st.waitMode = engine_.waitMode();
    st.countIn = engine_.countInEnabled();
    st.autoSpeedTrain = engine_.autoSpeedTrain();
    st.adaptiveTempo = engine_.adaptiveTempoEnabled();
    st.showBarLabels = showBarLabels_;
    st.isSheetView = (viewMode_ == PracticeViewMode::FullSheetScore);
    st.twoPageSpread = sheetWidget_ ? sheetWidget_->twoPageSpread() : true;
    st.pedalPageTurn = pedalPageTurn_;
    st.hasLoopA = (engine_.loopA() >= 0.0);
    st.hasLoopB = (engine_.loopA() >= 0.0 && engine_.loopB() > engine_.loopA());
    if (st.hasLoopB) {
        double bb = engine_.barBeats();
        int aBar = static_cast<int>(std::round(engine_.loopA() / bb)) + 1;
        int bBar = static_cast<int>(std::round(engine_.loopB() / bb));
        st.loopStatusText = QStringLiteral("第 %1 → %2 小节").arg(aBar).arg(bBar);
    } else if (st.hasLoopA) {
        double bb = engine_.barBeats();
        int aBar = static_cast<int>(std::round(engine_.loopA() / bb)) + 1;
        st.loopStatusText = QStringLiteral("起点 A：第 %1 小节").arg(aBar);
    }
    return st;
}

void WaterfallPage::loopSingleMeasure(int measureIdx) {
    emitReleasedNotes(engine_.loopSingleMeasure(measureIdx, defaultStartBeatForView()));
    startCountInIfEnabled();
    engine_.setPlaying(true);
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已锁定难点：第 %1 小节 A–B 循环死磕（等待模式已开启）").arg(measureIdx + 1));
}

void WaterfallPage::updateInfoStrip() {
    const auto& song = engine_.song();
    auto prog = library_.getProgress(song.id);
    QString keyBadge;
    if (song.keyFifths > 0) keyBadge = QStringLiteral(" · %1♯").arg(song.keyFifths);
    else if (song.keyFifths < 0) keyBadge = QStringLiteral(" · %1♭").arg(-song.keyFifths);

    QString fullTitle = QString::fromStdWString(song.title) + " " + waterfallStarsText(prog.stars) +
                        QStringLiteral("  ·  %1/%2 拍%3").arg(song.beatsPerBar).arg(song.beatUnit).arg(keyBadge);
    songTitleLbl_->setText(fullTitle);
    songTitleLbl_->setToolTip(fullTitle);

    QString tip = QString::fromStdWString(song.lessonTip);
    lessonTipLbl_->setText(tip);
    lessonTipLbl_->setToolTip(tip);

    double bb = engine_.barBeats();
    int curBar = std::max(1, static_cast<int>(std::floor(std::max(0.0, engine_.currentBeat()) / bb)) + 1);
    int totBar = std::max(1, static_cast<int>(std::ceil(song.totalBeats / bb)));
    if (engine_.handMode() == PracticeHandMode::DemoAuto) {
        progressLbl_->setText(QStringLiteral("第 %1/%2 小节 · 示范").arg(curBar).arg(totBar));
    } else {
        progressLbl_->setText(QStringLiteral("第 %1/%2 小节 · 命中 %3%")
                                  .arg(curBar).arg(totBar).arg(engine_.liveAccuracyPct()));
    }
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
    if (tickRes.speedChangedThisTick || tickRes.completedThisTick) {
        emit practiceStateChanged();
    }
    if (!tickRes.noticeMessage.empty()) {
        emit statusNotice(QString::fromStdWString(tickRes.noticeMessage), tickRes.noticeIsWarning);
    }
    if (tickRes.completedThisTick && tickRes.recordCompletionEligible) {
        library_.recordCompletion(engine_.song().id, tickRes.completedAccuracyPct);
    }
    if (wasPlaying || tickRes.completedThisTick) {
        updateInfoStrip();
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
