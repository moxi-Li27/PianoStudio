#include "waterfall_page.h"
#include "clips_notes_drawer.h"
#include "music_theory.h"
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

    // Horizontal Single-Line Continuous Rolling Score Stage (Phase 2B)
    rollingWidget_ = new RollingScoreWidget(this);
    connect(rollingWidget_, &RollingScoreWidget::seekRequested, this, &WaterfallPage::seekToBeat);
    rollingWidget_->hide();
    root->addWidget(rollingWidget_, 1);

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
    return (viewMode_ == PracticeViewMode::WaterfallOnly) ? -1.0 : 0.0;
}

void WaterfallPage::setViewMode(PracticeViewMode mode) {
    viewMode_ = mode;
    sheetWidget_->setVisible(mode == PracticeViewMode::FullSheetScore);
    if (rollingWidget_) rollingWidget_->setVisible(mode == PracticeViewMode::HorizontalRolling);
    waterfallStack_->setVisible(mode == PracticeViewMode::WaterfallOnly);
    if (mode == PracticeViewMode::FullSheetScore) {
        sheetWidget_->setDisplayMode(SheetDisplayMode::FullScore);
    }
    emit practiceStateChanged();
}

void WaterfallPage::setTheme(UiTheme theme) {
    theme_ = theme;
    if (gpuCanvas_) gpuCanvas_->setTheme(theme);
    if (cpuCanvas_) cpuCanvas_->setTheme(theme);
    if (sheetWidget_) sheetWidget_->setTheme(theme);
    if (rollingWidget_) rollingWidget_->setTheme(theme);
}

void WaterfallPage::setShowSolfege(bool solfege) {
    showSolfege_ = solfege;
    overlayCfg_.showSolfege = solfege;
    if (gpuCanvas_) gpuCanvas_->setShowSolfege(solfege);
    if (cpuCanvas_) cpuCanvas_->setShowSolfege(solfege);
    if (sheetWidget_) sheetWidget_->setShowSolfege(solfege);
    refreshOverlayConfig();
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
    if (viewMode_ == PracticeViewMode::WaterfallOnly) setViewMode(PracticeViewMode::FullSheetScore);
    else if (viewMode_ == PracticeViewMode::FullSheetScore) setViewMode(PracticeViewMode::HorizontalRolling);
    else setViewMode(PracticeViewMode::WaterfallOnly);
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
    if (accompanimentPlayer_) accompanimentPlayer_->setPlaying(false);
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
    baseSong_ = library_.songs()[index];
    trackRules_.assign(baseSong_.trackNames.size(), TrackHandAssignment::Auto);
    swapHands_ = false;
    heatmapFromRecording_ = false;
    activeHeatmap_.clear();
    rebuildDerivedSongAndOverlays(false);
    reloadLinkedAccompanimentForCurrentSong();
    wrongLiveNotes_.clear();
    timingText_.clear();
    if (sheetWidget_) sheetWidget_->resetScroll();
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::setBookmarksFilePath(const QString& path) {
    bookmarksFilePath_ = path;
    bookmarks_.loadFromFile(path.toStdWString());
    refreshOverlayConfig();
}

double WaterfallPage::beatToSongSec(double beat) const {
    return beat * (60.0 / static_cast<double>(std::max(20, engine_.song().defaultBpm)));
}

void WaterfallPage::setAccompanimentPlayer(AccompanimentPlayer* player, const QString& linksFilePath) {
    accompanimentPlayer_ = player;
    accompanimentLinksPath_ = linksFilePath;
    if (!linksFilePath.isEmpty()) {
        accompanimentLinks_.loadFromFile(linksFilePath.toStdWString());
    }
    reloadLinkedAccompanimentForCurrentSong();
    emit practiceStateChanged();
}

void WaterfallPage::setOutputSampleRate(int sampleRate) {
    if (sampleRate >= 22050 && sampleRate <= 192000) {
        accompanimentOutputSr_ = sampleRate;
        if (accompanimentPlayer_) {
            accompanimentPlayer_->setOutputSampleRate(sampleRate);
        }
    }
}

void WaterfallPage::saveActiveAccompanimentLink() {
    if (!accompanimentPlayer_ || !accompanimentPlayer_->hasTrack() || baseSong_.id.empty()) return;
    AccompanimentLink link{};
    link.audioFilePath = accompanimentPlayer_->trackPath();
    link.offsetMs = accompanimentPlayer_->offsetMs();
    link.volumePct = audioAccVolPct_;
    accompanimentLinks_.setLink(baseSong_.id, link);
    if (!accompanimentLinksPath_.isEmpty()) {
        accompanimentLinks_.saveToFile(accompanimentLinksPath_.toStdWString());
    }
}

void WaterfallPage::reloadLinkedAccompanimentForCurrentSong() {
    if (!accompanimentPlayer_) return;
    accompanimentPlayer_->unloadTrack();
    if (baseSong_.id.empty() || !accompanimentLinks_.hasLink(baseSong_.id)) return;

    AccompanimentLink link = accompanimentLinks_.linkForSong(baseSong_.id);
    std::wstring err;
    if (accompanimentPlayer_->loadTrack(link.audioFilePath, accompanimentOutputSr_, err)) {
        accompanimentPlayer_->setOffsetMs(link.offsetMs);
        audioAccVolPct_ = std::clamp(link.volumePct, 0, 150);
        accompanimentPlayer_->setVolume(static_cast<float>(audioAccVolPct_) / 100.0f);
        accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    }
}

bool WaterfallPage::loadAudioAccompaniment(const QString& filePath) {
    if (!accompanimentPlayer_) return false;
    std::wstring err;
    if (!accompanimentPlayer_->loadTrack(filePath.toStdWString(), accompanimentOutputSr_, err)) {
        emit statusNotice(QStringLiteral("导入原曲伴奏失败：") + QString::fromStdWString(err), true);
        return false;
    }
    accompanimentPlayer_->setOffsetMs(0);
    accompanimentPlayer_->setVolume(static_cast<float>(audioAccVolPct_) / 100.0f);
    accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    saveActiveAccompanimentLink();
    emit practiceStateChanged();

    const int srcSr = accompanimentPlayer_->sourceSampleRate();
    const double durSec = accompanimentPlayer_->trackDurationSec();
    QString srHint = (srcSr > 0 && srcSr != accompanimentOutputSr_)
        ? QStringLiteral("（%1 Hz → %2 Hz 已自动重采样对齐）").arg(srcSr).arg(accompanimentOutputSr_)
        : QStringLiteral("（%1 Hz）").arg(accompanimentOutputSr_);
    emit statusNotice(QStringLiteral("已绑定原曲伴奏：%1 · %2 秒%3")
                          .arg(QString::fromStdWString(accompanimentPlayer_->trackDisplayName()))
                          .arg(durSec, 0, 'f', 1)
                          .arg(srHint));
    return true;
}

void WaterfallPage::clearAudioAccompaniment() {
    if (accompanimentPlayer_) accompanimentPlayer_->unloadTrack();
    if (!baseSong_.id.empty()) {
        accompanimentLinks_.removeLink(baseSong_.id);
        if (!accompanimentLinksPath_.isEmpty()) {
            accompanimentLinks_.saveToFile(accompanimentLinksPath_.toStdWString());
        }
    }
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已移除当前曲目的原曲伴奏轨"));
}

void WaterfallPage::setAudioAccompanimentVolumePct(int pct) {
    audioAccVolPct_ = std::clamp(pct, 0, 150);
    if (accompanimentPlayer_) {
        accompanimentPlayer_->setVolume(static_cast<float>(audioAccVolPct_) / 100.0f);
    }
    saveActiveAccompanimentLink();
    emit practiceStateChanged();
}

void WaterfallPage::stepAudioAccompanimentOffsetMs(int deltaMs) {
    if (!accompanimentPlayer_ || !accompanimentPlayer_->hasTrack()) return;
    int next = std::clamp(accompanimentPlayer_->offsetMs() + deltaMs, -60000, 60000);
    accompanimentPlayer_->setOffsetMs(next);
    saveActiveAccompanimentLink();
    emit practiceStateChanged();
}

void WaterfallPage::resetAudioAccompanimentOffsetMs() {
    if (!accompanimentPlayer_ || !accompanimentPlayer_->hasTrack()) return;
    accompanimentPlayer_->setOffsetMs(0);
    saveActiveAccompanimentLink();
    emit practiceStateChanged();
}

void WaterfallPage::rebuildDerivedSongAndOverlays(bool preservePosition) {
    double savedBeat = engine_.currentBeat();
    double savedLoopA = engine_.loopA();
    double savedLoopB = engine_.loopB();
    bool wasPlaying = engine_.isPlaying();

    SongData reassigned = applyTrackHandReassignment(baseSong_, trackRules_, swapHands_);
    engine_.loadSong(reassigned, defaultStartBeatForView());
    if (preservePosition) {
        if (savedLoopA >= 0.0 && savedLoopB > savedLoopA) {
            engine_.setLoopRange(savedLoopA, savedLoopB);
        }
        engine_.seekToBeat(savedBeat);
        engine_.setPlaying(wasPlaying);
    }

    // Build pre-transposed display copy so SheetMusicWidget & RollingScoreWidget show synced key sig + pitches
    displaySong_ = reassigned;
    int tr = engine_.transposeSemitones();
    displaySong_.keyFifths = MusicTheory::transposedKeyFifths(reassigned.keyFifths, tr);
    if (tr != 0) {
        for (auto& n : displaySong_.notes) {
            n.midiNote = std::clamp(n.midiNote + tr, 21, 108);
        }
    }
    refreshOverlayConfig();
}

void WaterfallPage::refreshOverlayConfig() {
    if (!heatmapFromRecording_) {
        activeHeatmap_ = computeMeasureHeatmap(engine_.song(), engine_.measureMistakes(), engine_.timingSamples());
    }
    overlayCfg_.heatmap = activeHeatmap_;
    overlayCfg_.clips = bookmarks_.clipsForSong(baseSong_.id);
    overlayCfg_.measureNotes = bookmarks_.notesForSong(baseSong_.id);
    if (sheetWidget_) sheetWidget_->setOverlayConfig(overlayCfg_);
    if (rollingWidget_) rollingWidget_->setOverlayConfig(overlayCfg_);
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
        if (accompanimentPlayer_) accompanimentPlayer_->setPlaying(false);
    }
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::restartSong() {
    emitReleasedNotes(engine_.restart(defaultStartBeatForView()));
    if (accompanimentPlayer_ && accompanimentPlayer_->hasTrack()) {
        accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    }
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
    if (accompanimentPlayer_ && accompanimentPlayer_->hasTrack()) {
        accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    }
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
    if (rollingWidget_) rollingWidget_->setShowLabels(enabled);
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
    if (rollingWidget_) {
        rollingWidget_->setZoomScale(sheetWidget_ ? sheetWidget_->zoomScale() : (1.0f + delta));
    }
}

void WaterfallPage::stepTranspose(int deltaSemitones) {
    engine_.setTransposeSemitones(engine_.transposeSemitones() + deltaSemitones);
    rebuildDerivedSongAndOverlays(true);
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已移调 %1%2 半音（调号同步为 %3）")
                          .arg(engine_.transposeSemitones() > 0 ? "+" : "")
                          .arg(engine_.transposeSemitones())
                          .arg(QString::fromStdWString(MusicTheory::keySignatureName(displaySong_.keyFifths))));
}

void WaterfallPage::resetTranspose() {
    engine_.setTransposeSemitones(0);
    rebuildDerivedSongAndOverlays(true);
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已恢复原调（%1）")
                          .arg(QString::fromStdWString(MusicTheory::keySignatureName(displaySong_.keyFifths))));
}

void WaterfallPage::setSwapHands(bool swap) {
    swapHands_ = swap;
    rebuildDerivedSongAndOverlays(true);
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::cycleTrackAssignment(int trackIndex) {
    if (trackIndex < 0) return;
    if (trackIndex >= static_cast<int>(trackRules_.size())) {
        trackRules_.resize(trackIndex + 1, TrackHandAssignment::Auto);
    }
    int nextVal = (static_cast<int>(trackRules_[trackIndex]) + 1) % 4;
    trackRules_[trackIndex] = static_cast<TrackHandAssignment>(nextVal);
    rebuildDerivedSongAndOverlays(true);
    updateInfoStrip();
    emit practiceStateChanged();
}

void WaterfallPage::setAccompanimentVolumePct(int pct) {
    accompanimentVolPct_ = std::clamp(pct, 0, 150);
    engine_.setAccompanimentGain(static_cast<float>(accompanimentVolPct_) / 100.0f);
    emit practiceStateChanged();
}

void WaterfallPage::setShowNoteNames(bool on) {
    overlayCfg_.showNoteNames = on;
    refreshOverlayConfig();
    emit practiceStateChanged();
}

void WaterfallPage::setShowBeatCounts(bool on) {
    overlayCfg_.showBeatCounts = on;
    refreshOverlayConfig();
    emit practiceStateChanged();
}

void WaterfallPage::setShowHeatmap(bool on) {
    overlayCfg_.showHeatmap = on;
    refreshOverlayConfig();
    emit practiceStateChanged();
}

void WaterfallPage::setShowLyricsAndSections(bool on) {
    overlayCfg_.showLyricsAndSections = on;
    refreshOverlayConfig();
    emit practiceStateChanged();
}

void WaterfallPage::applyWeakLoop(int startMeasure, int endMeasure, int startSpeedPct) {
    double bb = engine_.barBeats();
    double aBeat = std::max(0.0, startMeasure * bb);
    double bBeat = std::min(engine_.song().totalBeats, (endMeasure + 1) * bb);
    engine_.setLoopRange(aBeat, bBeat);
    engine_.setSpeedPercent(startSpeedPct);
    engine_.setAutoSpeedTrain(true);
    engine_.setWaitMode(true);
    emitReleasedNotes(engine_.seekToBeat(aBeat));
    if (accompanimentPlayer_ && accompanimentPlayer_->hasTrack()) {
        accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    }
    startCountInIfEnabled();
    engine_.setPlaying(true);
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("🎯 已开启第 %1–%2 小节薄弱攻克循环（%3% 渐进自动提速）")
                          .arg(startMeasure + 1).arg(endMeasure + 1).arg(startSpeedPct));
}

void WaterfallPage::analyzeRecordingForHeatmap(const std::vector<RecordedMidiEvent>& recEvents, int bpm) {
    if (recEvents.empty()) {
        emit statusNotice(QStringLiteral("请先录制一段演奏后再分析热力图"), true);
        return;
    }
    activeHeatmap_ = analyzeRecordedMidiAgainstSong(engine_.song(), recEvents, bpm, engine_.transposeSemitones());
    heatmapFromRecording_ = true;
    overlayCfg_.showHeatmap = true;
    refreshOverlayConfig();
    auto rec = findWeakestLoopWindow(activeHeatmap_, 4);
    if (rec.valid) {
        emit statusNotice(QStringLiteral("📊 热力图已更新：") + QString::fromStdWString(rec.summary));
    } else {
        emit statusNotice(QStringLiteral("📊 热力图已更新：录音整体表现非常稳健！"));
    }
    emit practiceStateChanged();
}

void WaterfallPage::addBookmarkClip(const QString& name, int startMeasure, int endMeasure, int targetSpeedPct) {
    bookmarks_.addClip(baseSong_.id, name.toStdWString(), startMeasure, endMeasure, targetSpeedPct);
    if (!bookmarksFilePath_.isEmpty()) bookmarks_.saveToFile(bookmarksFilePath_.toStdWString());
    refreshOverlayConfig();
    emit statusNotice(QStringLiteral("🔖 已保存片段书签：第 %1–%2 小节").arg(startMeasure + 1).arg(endMeasure + 1));
    emit practiceStateChanged();
}

void WaterfallPage::activateBookmarkClip(int startMeasure, int endMeasure, int targetSpeedPct) {
    double bb = engine_.barBeats();
    double aBeat = std::max(0.0, startMeasure * bb);
    double bBeat = std::min(engine_.song().totalBeats, (endMeasure + 1) * bb);
    engine_.setLoopRange(aBeat, bBeat);
    engine_.setSpeedPercent(targetSpeedPct);
    emitReleasedNotes(engine_.seekToBeat(aBeat));
    if (accompanimentPlayer_ && accompanimentPlayer_->hasTrack()) {
        accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    }
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("▶ 已载入片段：第 %1–%2 小节（%3%）")
                          .arg(startMeasure + 1).arg(endMeasure + 1).arg(targetSpeedPct));
}

void WaterfallPage::removeBookmarkClip(const std::string& clipId) {
    if (bookmarks_.removeClip(baseSong_.id, clipId)) {
        if (!bookmarksFilePath_.isEmpty()) bookmarks_.saveToFile(bookmarksFilePath_.toStdWString());
        refreshOverlayConfig();
        emit practiceStateChanged();
    }
}

void WaterfallPage::saveMeasureNote(int measureIdx, const QString& text) {
    bookmarks_.setMeasureNote(baseSong_.id, measureIdx, text.toStdWString());
    if (!bookmarksFilePath_.isEmpty()) bookmarks_.saveToFile(bookmarksFilePath_.toStdWString());
    refreshOverlayConfig();
    emit statusNotice(text.isEmpty()
        ? QStringLiteral("已清除第 %1 小节笔记").arg(measureIdx + 1)
        : QStringLiteral("📝 已保存第 %1 小节练琴笔记").arg(measureIdx + 1));
    emit practiceStateChanged();
}

void WaterfallPage::jumpToMeasure(int measureIdx) {
    double bb = engine_.barBeats();
    seekToBeat(std::max(0.0, measureIdx * bb));
}

void WaterfallPage::syncClipsNotesDrawer(ClipsNotesDrawer* drawer) const {
    if (!drawer) return;
    double bb = engine_.barBeats();
    int totalBars = std::max(1, static_cast<int>(std::ceil(engine_.song().totalBeats / std::max(0.5, bb))));
    int curBar = std::clamp(static_cast<int>(std::floor(std::max(0.0, engine_.currentBeat()) / bb)), 0, totalBars - 1);
    int loopStartBar = (engine_.loopA() >= 0.0) ? static_cast<int>(std::round(engine_.loopA() / bb)) : -1;
    int loopEndBar = (engine_.loopB() > engine_.loopA()) ? (static_cast<int>(std::round(engine_.loopB() / bb)) - 1) : -1;
    const QString accName = (accompanimentPlayer_ && accompanimentPlayer_->hasTrack())
        ? QString::fromStdWString(accompanimentPlayer_->trackDisplayName())
        : QString();
    const int accOffsetMs = (accompanimentPlayer_ && accompanimentPlayer_->hasTrack())
        ? accompanimentPlayer_->offsetMs()
        : 0;
    drawer->refreshData(baseSong_.id,
                        QString::fromStdWString(baseSong_.title),
                        totalBars,
                        curBar,
                        loopStartBar,
                        loopEndBar,
                        engine_.speedPercent(),
                        activeHeatmap_,
                        bookmarks_.clipsForSong(baseSong_.id),
                        bookmarks_.notesForSong(baseSong_.id),
                        accName,
                        accOffsetMs);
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
    st.isRollingView = (viewMode_ == PracticeViewMode::HorizontalRolling);
    st.twoPageSpread = sheetWidget_ ? sheetWidget_->twoPageSpread() : true;
    st.pedalPageTurn = pedalPageTurn_;
    st.transposeSemitones = engine_.transposeSemitones();
    st.effectiveKeyName = QString::fromStdWString(MusicTheory::keySignatureName(displaySong_.keyFifths));
    st.swapHands = swapHands_;
    st.accompanimentVolPct = accompanimentVolPct_;
    st.hasAudioAccompaniment = (accompanimentPlayer_ && accompanimentPlayer_->hasTrack());
    if (st.hasAudioAccompaniment) {
        st.audioAccompanimentName = QString::fromStdWString(accompanimentPlayer_->trackDisplayName());
        st.audioAccompanimentOffsetMs = accompanimentPlayer_->offsetMs();
    }
    st.audioAccompanimentVolPct = audioAccVolPct_;
    st.showNoteNames = overlayCfg_.showNoteNames;
    st.showBeatCounts = overlayCfg_.showBeatCounts;
    st.showHeatmap = overlayCfg_.showHeatmap;
    st.showLyricsAndSections = overlayCfg_.showLyricsAndSections;
    for (const auto& tn : baseSong_.trackNames) {
        st.trackNames.push_back(QString::fromStdWString(tn));
    }
    st.trackRules = trackRules_;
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
    if (accompanimentPlayer_ && accompanimentPlayer_->hasTrack()) {
        accompanimentPlayer_->seekToSongSec(beatToSongSec(engine_.currentBeat()));
    }
    startCountInIfEnabled();
    engine_.setPlaying(true);
    updateInfoStrip();
    emit practiceStateChanged();
    emit statusNotice(QStringLiteral("已锁定难点：第 %1 小节 A–B 循环死磕（等待模式已开启）").arg(measureIdx + 1));
}

void WaterfallPage::updateInfoStrip() {
    const auto& song = displaySong_.notes.empty() ? engine_.song() : displaySong_;
    auto prog = library_.getProgress(song.id);
    QString keyBadge = QStringLiteral(" · ") + QString::fromStdWString(MusicTheory::keySignatureName(song.keyFifths));
    if (engine_.transposeSemitones() != 0) {
        keyBadge += QString(" (%1%2)").arg(engine_.transposeSemitones() > 0 ? "+" : "").arg(engine_.transposeSemitones());
    }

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
    if (!tickRes.mistakeMidiNotes.empty() || tickRes.timingUpdated || tickRes.completedThisTick) {
        heatmapFromRecording_ = false;
        refreshOverlayConfig();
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

    // Compensate visual playhead gently for reported external CLAP lookahead latency during active playback
    // without touching PracticeEngine's zero-latency local MIDI evaluation!
    const double visualLatencyBeat = (engine_.isPlaying() && pluginLatencyMs_ > 0.5)
        ? ((pluginLatencyMs_ / 1000.0) * (std::max(20, engine_.effectiveBpm()) / 60.0))
        : 0.0;
    const double visualBeat = engine_.currentBeat() - visualLatencyBeat;

    if (accompanimentPlayer_ && accompanimentPlayer_->hasTrack()) {
        const double songTimeSec = beatToSongSec(visualBeat);
        const double tempoRatio = (static_cast<double>(engine_.speedPercent()) / 100.0) *
                                  (engine_.adaptiveTempoEnabled() ? engine_.adaptiveFactor() : 1.0);
        const bool accPlaying = isActivePage_ && engine_.isPlaying() && !tickRes.isWaitingNow &&
                                engine_.countInBeatsRemaining() == 0 && !engine_.isFinished();
        accompanimentPlayer_->syncTransport(songTimeSec, accPlaying, tempoRatio, engine_.transposeSemitones());
    }

    if (waterfallStack_->isVisible()) {
        WaterfallSceneSnapshot snap{};
        snap.song = &engine_.song();
        snap.states = engine_.noteStates();
        snap.currentBeat = visualBeat;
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

    if (sheetWidget_->isVisible() || (rollingWidget_ && rollingWidget_->isVisible())) {
        const auto& dispSong = displaySong_.notes.empty() ? engine_.song() : displaySong_;
        const auto& states = engine_.noteStates();
        std::vector<SheetNoteRenderState> sStates(dispSong.notes.size());
        for (size_t i = 0; i < dispSong.notes.size(); ++i) {
            const auto& n = dispSong.notes[i];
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

        if (sheetWidget_->isVisible()) {
            sheetWidget_->setSceneData(&dispSong, sStates, engine_.measureMistakes(), wrongLiveNotes_,
                                       visualBeat, engine_.loopA(), engine_.loopB(),
                                       engine_.isPlaying(), tickRes.isWaitingNow,
                                       engine_.countInBeatsRemaining(), timingText_, timingState_, repeatBadge,
                                       engine_.isFinished(), engine_.handMode() == PracticeHandMode::DemoAuto,
                                       acc, stars, worstBar, worstMistakes);
        }
        if (rollingWidget_ && rollingWidget_->isVisible()) {
            rollingWidget_->setSceneData(&dispSong, sStates, wrongLiveNotes_,
                                         visualBeat, engine_.loopA(), engine_.loopB(),
                                         tickRes.isWaitingNow, engine_.countInBeatsRemaining(),
                                         timingText_, timingState_);
        }
    }
}

} // namespace piano::qtui
