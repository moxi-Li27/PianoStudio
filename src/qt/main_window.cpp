#include "main_window.h"
#include "appearance_popover.h"
#include "clips_notes_drawer.h"
#include "hardware_settings_dialog.h"
#include "overlay_drawer.h"
#include "plugin_editor_window.h"
#include "practice_settings_popover.h"
#include "song_library_drawer.h"
#include "theme_chrome.h"
#include "theme_manager.h"
#include "toast_banner.h"
#include "toggle_switch.h"
#include "velocity_meter_widget.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {

QString formatMMSS(double sec) {
    int t = std::max(0, static_cast<int>(sec));
    return QString("%1:%2").arg(t / 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
}

} // namespace

// ============================================================================
// PianoMainWindow (Phase 2A Minimalist Skeleton + Overlay Drawers + Wizard)
// ============================================================================
PianoMainWindow::PianoMainWindow(QWidget* parent)
    : QMainWindow(parent), synthRouter_(synth_), audio_(&synthRouter_) {
    setWindowTitle(QStringLiteral("PianoStudio — 专业低延迟钢琴工作台"));
    resize(1280, 780);
    setMinimumSize(1024, 600);
    setAcceptDrops(true);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme theme, bool dangerAccent) {
                theme_ = theme;
                dangerAccent_ = dangerAccent;
                applyThemeToWidgets();
            });

    buildUi();
    loadAppearanceSettings();
    setupEngines();
    loadUserSettings();
    updateTopBarForMode();
    updatePracticeControlsUi();
    updateTopStatusButtons();

    lastTickSec_ = MidiInputManager::nowSeconds();
    uiTimer_ = new QTimer(this);
    uiTimer_->setInterval(16);
    connect(uiTimer_, &QTimer::timeout, this, &PianoMainWindow::onUiTick);
    uiTimer_->start();

    // First-run 3-step wizard trigger: ONLY when wizardCompleted=false AND no MIDI device connected
    QTimer::singleShot(350, this, [this]() {
        if (!wizardCompleted_ && !midi_.isConnected()) {
            openConnectPianoWizard(true);
        }
    });
}

PianoMainWindow::~PianoMainWindow() {
    if (pluginEditorWin_) pluginEditorWin_->closeEditor();
    audio_.setAccompanimentPlayer(nullptr);
    audio_.stop();
    synthRouter_.clearPlugin();
    midi_.closeDevice();
    midi_.closeOutput();
}

void PianoMainWindow::closeEvent(QCloseEvent* event) {
    saveActivePluginStateFile();
    saveUserSettings();
    releaseAllPcKeys();
    if (waterfallPage_) waterfallPage_->pauseAndRelease();
    stopDemoNotes();
    if (uiTimer_) uiTimer_->stop();
    if (pluginEditorWin_) pluginEditorWin_->closeEditor();
    audio_.setAccompanimentPlayer(nullptr);
    audio_.stop();
    synthRouter_.clearPlugin();
    midi_.closeDevice();
    midi_.closeOutput();
    QMainWindow::closeEvent(event);
}

void PianoMainWindow::setupEngines() {
    midi_.setRealtimeCallback([this](const MidiMessage& msg) {
        if (audio_.soundSourceMode() == SoundSourceMode::PcSynth) {
            uint8_t type = msg.status & 0xF0;
            if (type == 0x90 && msg.data2 > 0) synthRouter_.noteOn(msg.data1, msg.data2);
            else if (type == 0x80 || (type == 0x90 && msg.data2 == 0)) synthRouter_.noteOff(msg.data1);
            else if (type == 0xB0) synthRouter_.controlChange(msg.data1, msg.data2);
        }
        recorder_.onIncomingMidi(msg);
    });

    audio_.setPreRenderHook([this](int numFrames, int sampleRate) {
        recorder_.advancePlayback(numFrames, sampleRate, [this](uint8_t status, uint8_t d1, uint8_t d2) {
            uint8_t type = status & 0xF0;
            bool sendHardwareMidi = (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected());
            if (sendHardwareMidi) midi_.sendShortMidiOut(status, d1, d2);
            if (type == 0x90 && d2 > 0) midi_.injectNote(d1, d2, true);
            else if (type == 0x80 || (type == 0x90 && d2 == 0)) midi_.injectNote(d1, 0, true);
            else if (type == 0xB0) midi_.injectControlChange(d1, d2, true);
        });
    });

    autoLoadSoundFont();
    audio_.setAccompanimentPlayer(&accompaniment_);

    bool midiOk = midi_.openPreferredDevice();
    midi_.openPreferredOutput();

    if (!audio_.start(AudioDriverMode::WasapiShared)) {
        showNotice(QStringLiteral("发声通道未就绪，请点右上角「连接钢琴 ▾ → 没声音？一键排查」"), true);
    }
    if (waterfallPage_) {
        waterfallPage_->setOutputSampleRate(audio_.sampleRate());
    }

    if (midiOk) {
        showNotice(QStringLiteral("已连接钢琴：%1").arg(QString::fromStdWString(midi_.currentDeviceName())));
    } else {
        setPcKeyPlayEnabled(true, false);
    }
    updateTopStatusButtons();
}

void PianoMainWindow::buildUi() {
    auto* root = new ChromeFrame(ChromeRole::Backdrop, this);
    rootFrame_ = root;
    root->setObjectName("CentralRoot");
    setCentralWidget(root);

    auto* vbox = new QVBoxLayout(root);
    vbox->setContentsMargins(0, 0, 0, 0);
    vbox->setSpacing(0);

    vbox->addWidget(buildTopHeaderBar());

    QString baseDir = QCoreApplication::applicationDirPath();
    QString projectDir = QDir(baseDir + "/..").exists("soundfonts") ? QDir(baseDir + "/..").absolutePath() : baseDir;
    songLibrary_.reload((projectDir + "/songs").toStdWString(),
                        (projectDir + "/lesson_progress.txt").toStdWString());

    // 3 Pure Modes in Main Stage: 0 = 自由弹, 1 = 练曲, 2 = 识谱练耳
    stageStack_ = new QStackedWidget(root);
    freePlayPage_ = buildFreePlayPage();
    stageStack_->addWidget(freePlayPage_);

    waterfallPage_ = new WaterfallPage(songLibrary_, root);
    waterfallPage_->setBookmarksFilePath(projectDir + "/practice_bookmarks.txt");
    waterfallPage_->setAccompanimentPlayer(&accompaniment_, projectDir + "/accompaniment_links.txt");
    stageStack_->addWidget(waterfallPage_);

    sightReadingPage_ = new SightReadingPage(root);
    sightReadingPage_->setMasteryFilePath(projectDir + "/sight_mastery.txt");
    stageStack_->addWidget(sightReadingPage_);
    vbox->addWidget(stageStack_, 1);

    // Bottom keyboard collapse handle + 88-key keyboard
    vbox->addWidget(buildKeyboardHandleBar());
    pianoWidget_ = new PianoKeyboardWidget(root);
    vbox->addWidget(pianoWidget_);

    // Overlay Drawers & Popovers (zero layout footprint on main stage!)
    overlayDrawer_ = new OverlayDrawer(this);
    songLibraryDrawer_ = new SongLibraryDrawer(songLibrary_, this);
    songLibraryDrawer_->hide();
    connect(songLibraryDrawer_, &SongLibraryDrawer::songSelected, this, [this](int idx) {
        if (waterfallPage_) waterfallPage_->loadSongByIndex(idx);
        overlayDrawer_->closeDrawer();
        switchTab(1);
    });
    connect(songLibraryDrawer_, &SongLibraryDrawer::importScoreRequested, this, [this]() {
        overlayDrawer_->closeDrawer();
        openQuickScoreImport();
    });
    connect(songLibraryDrawer_, &SongLibraryDrawer::practiceStatsRequested, this, [this]() {
        overlayDrawer_->closeDrawer();
        openPracticeStats();
    });

    theoryGuidePage_ = new TheoryGuidePage(this);
    theoryGuidePage_->hide();

    practicePopover_ = new PracticeSettingsPopover(this);
    connect(practicePopover_, &PracticeSettingsPopover::handModeChosen, this, [this](PracticeHandMode m) {
        if (waterfallPage_) waterfallPage_->setHandMode(m);
    });
    connect(practicePopover_, &PracticeSettingsPopover::restartRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->restartSong();
    });
    connect(practicePopover_, &PracticeSettingsPopover::waitModeToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setWaitMode(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::countInToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setCountInEnabled(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::autoSpeedTrainToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setAutoSpeedTrain(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::adaptiveTempoToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setAdaptiveTempoEnabled(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::showLabelsToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setShowBarLabels(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::loopARequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->setLoopPointA();
    });
    connect(practicePopover_, &PracticeSettingsPopover::loopBRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->setLoopPointB();
    });
    connect(practicePopover_, &PracticeSettingsPopover::clearLoopRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->clearLoop();
    });
    connect(practicePopover_, &PracticeSettingsPopover::zoomOutRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->adjustSheetZoom(-0.10f);
    });
    connect(practicePopover_, &PracticeSettingsPopover::zoomInRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->adjustSheetZoom(+0.10f);
    });
    connect(practicePopover_, &PracticeSettingsPopover::twoPageToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setTwoPageSpread(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::pedalPageTurnToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setPedalPageTurn(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::transposeStepRequested, this, [this](int delta) {
        if (waterfallPage_) waterfallPage_->stepTranspose(delta);
    });
    connect(practicePopover_, &PracticeSettingsPopover::transposeResetRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->resetTranspose();
    });
    connect(practicePopover_, &PracticeSettingsPopover::swapHandsToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setSwapHands(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::trackAssignmentCycleRequested, this, [this](int idx) {
        if (waterfallPage_) waterfallPage_->cycleTrackAssignment(idx);
    });
    connect(practicePopover_, &PracticeSettingsPopover::accompanimentVolumeChanged, this, [this](int pct) {
        if (waterfallPage_) waterfallPage_->setAccompanimentVolumePct(pct);
    });
    connect(practicePopover_, &PracticeSettingsPopover::importAudioAccompanimentRequested, this, [this]() {
        if (practicePopover_) practicePopover_->hide();
        openAudioAccompanimentDialog();
    });
    connect(practicePopover_, &PracticeSettingsPopover::clearAudioAccompanimentRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->clearAudioAccompaniment();
    });
    connect(practicePopover_, &PracticeSettingsPopover::audioAccompanimentVolumeChanged, this, [this](int pct) {
        if (waterfallPage_) waterfallPage_->setAudioAccompanimentVolumePct(pct);
    });
    connect(practicePopover_, &PracticeSettingsPopover::audioAccompanimentOffsetStepRequested, this, [this](int deltaMs) {
        if (waterfallPage_) waterfallPage_->stepAudioAccompanimentOffsetMs(deltaMs);
    });
    connect(practicePopover_, &PracticeSettingsPopover::audioAccompanimentOffsetResetRequested, this, [this]() {
        if (waterfallPage_) waterfallPage_->resetAudioAccompanimentOffsetMs();
    });
    connect(practicePopover_, &PracticeSettingsPopover::showNoteNamesToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setShowNoteNames(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::showBeatCountsToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setShowBeatCounts(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::showHeatmapToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setShowHeatmap(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::showLyricsToggled, this, [this](bool on) {
        if (waterfallPage_) waterfallPage_->setShowLyricsAndSections(on);
    });
    connect(practicePopover_, &PracticeSettingsPopover::openClipsNotesDrawerRequested, this, &PianoMainWindow::openClipsNotesDrawer);

    clipsNotesDrawer_ = new ClipsNotesDrawer(this);
    clipsNotesDrawer_->hide();
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::applyWeakLoopRequested, this, [this](int s, int e, int spd) {
        if (overlayDrawer_) overlayDrawer_->closeDrawer();
        if (waterfallPage_) waterfallPage_->applyWeakLoop(s, e, spd);
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::analyzeRecordingHeatmapRequested, this, [this]() {
        if (waterfallPage_) {
            waterfallPage_->analyzeRecordingForHeatmap(recorder_.getEventsCopy(), audio_.getMetronomeState().bpm);
            waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
        }
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::addClipRequested, this, [this](const QString& name, int s, int e, int spd) {
        if (waterfallPage_) {
            waterfallPage_->addBookmarkClip(name, s, e, spd);
            waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
        }
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::activateClipRequested, this, [this](int s, int e, int spd) {
        if (overlayDrawer_) overlayDrawer_->closeDrawer();
        if (waterfallPage_) waterfallPage_->activateBookmarkClip(s, e, spd);
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::removeClipRequested, this, [this](const std::string& id) {
        if (waterfallPage_) {
            waterfallPage_->removeBookmarkClip(id);
            waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
        }
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::saveMeasureNoteRequested, this, [this](int m, const QString& txt) {
        if (waterfallPage_) {
            waterfallPage_->saveMeasureNote(m, txt);
            waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
        }
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::jumpToMeasureRequested, this, [this](int m) {
        if (overlayDrawer_) overlayDrawer_->closeDrawer();
        if (waterfallPage_) waterfallPage_->jumpToMeasure(m);
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::importAccompanimentRequested, this, [this]() {
        openAudioAccompanimentDialog();
    });
    connect(clipsNotesDrawer_, &ClipsNotesDrawer::clearAccompanimentRequested, this, [this]() {
        if (waterfallPage_) {
            waterfallPage_->clearAudioAccompaniment();
            waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
        }
    });

    freeAssistPopover_ = buildFreePlayAssistPopover();

    // Wire cross-module signals
    connect(sightReadingPage_, &SightReadingPage::hintNotesChanged, this, [this](const std::vector<int>& notes) {
        if (pianoWidget_ && activeTab_ == 2) pianoWidget_->setHintNotes(notes);
    });
    connect(sightReadingPage_, &SightReadingPage::audioDemoRequested, this, &PianoMainWindow::playDemoSequence);
    connect(sightReadingPage_, &SightReadingPage::rhythmClickRequested, this, [this](bool accented) {
        audio_.triggerCountInClick(accented);
    });
    connect(sightReadingPage_, &SightReadingPage::noteMistakeRecorded, this, [this](int midi) {
        if (midi >= 21 && midi <= 108) noteErrorCounts_[midi]++;
    });
    connect(sightReadingPage_, &SightReadingPage::statusNotice, this, &PianoMainWindow::showNotice);

    connect(waterfallPage_, &WaterfallPage::hintNotesChanged, this, [this](const std::vector<int>& notes) {
        if (pianoWidget_ && activeTab_ == 1) pianoWidget_->setHintNotes(notes);
    });
    connect(waterfallPage_, &WaterfallPage::autoNoteOn, this, [this](int note, int vel) {
        if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
            midi_.sendShortMidiOut(0x90, static_cast<uint8_t>(note), static_cast<uint8_t>(vel));
        }
        midi_.injectNote(static_cast<uint8_t>(note), static_cast<uint8_t>(vel), true);
    });
    connect(waterfallPage_, &WaterfallPage::autoNoteOff, this, [this](int note) {
        if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
            midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(note), 0);
        }
        midi_.injectNote(static_cast<uint8_t>(note), 0, true);
    });
    connect(waterfallPage_, &WaterfallPage::countInClickRequested, this, [this](bool accented) {
        audio_.triggerCountInClick(accented);
    });
    connect(waterfallPage_, &WaterfallPage::statusNotice, this, &PianoMainWindow::showNotice);
    connect(waterfallPage_, &WaterfallPage::noteMistakeRecorded, this, [this](int midi) {
        if (midi >= 21 && midi <= 108) noteErrorCounts_[midi]++;
    });
    connect(waterfallPage_, &WaterfallPage::practiceStatsRequested, this, &PianoMainWindow::openPracticeStats);
    connect(waterfallPage_, &WaterfallPage::practiceStateChanged, this, &PianoMainWindow::updatePracticeControlsUi);

    connect(theoryGuidePage_, &TheoryGuidePage::demoSequenceRequested, this, &PianoMainWindow::playDemoSequence);
    connect(theoryGuidePage_, &TheoryGuidePage::scaleHighlightRequested, this, [this](int scaleIdx) {
        selectScaleHelper(scaleIdx, true);
    });
    connect(theoryGuidePage_, &TheoryGuidePage::metronomePreviewRequested, this,
            [this](int bpb, int unit, int bpm) {
        audio_.setMetronomeTimeSig(bpb, unit);
        audio_.setMetronomeBpm(bpm);
        audio_.setMetronomeEnabled(true);
        updateTopStatusButtons();
        showNotice(QStringLiteral("已开启 %1/%2 拍节拍器试听（速度 %3）").arg(bpb).arg(unit).arg(bpm));
    });

    connect(pianoWidget_, &PianoKeyboardWidget::keyPressedByMouse, this, [this](int note, int vel) {
        if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
            midi_.sendShortMidiOut(0x90, static_cast<uint8_t>(note), static_cast<uint8_t>(vel));
        }
        midi_.injectNote(static_cast<uint8_t>(note), static_cast<uint8_t>(vel), false);
    });
    connect(pianoWidget_, &PianoKeyboardWidget::keyReleasedByMouse, this, [this](int note) {
        if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
            midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(note), 0);
        }
        midi_.injectNote(static_cast<uint8_t>(note), 0, false);
    });

    toastBanner_ = new ToastBanner(this);

    appearancePopover_ = new AppearancePopover(this);
    connect(appearancePopover_, &AppearancePopover::styleChosen, this, [this](ThemeStyle style) {
        applyAppearance(composeTheme(style, themeModeOf(theme_)), dangerAccent_, true);
    });
    connect(appearancePopover_, &AppearancePopover::modeChosen, this, [this](ThemeMode mode) {
        applyAppearance(composeTheme(themeStyleOf(theme_), mode), dangerAccent_, true);
    });
    connect(appearancePopover_, &AppearancePopover::dangerToggled, this, [this](bool enabled) {
        applyAppearance(theme_, enabled, true);
    });
}

QWidget* PianoMainWindow::buildTopHeaderBar() {
    auto* bar = new QWidget(this);
    bar->setObjectName("TopHeaderBar");
    bar->setFixedHeight(42);

    auto* hbox = new QHBoxLayout(bar);
    hbox->setContentsMargins(12, 0, 12, 0);
    hbox->setSpacing(6);

    // ---- LEFT ZONE: 选曲 + 3 模式分段切换 (自由弹 | 练曲 | 识谱练耳) ----
    songDrawerBtn_ = new QPushButton(QStringLiteral("选曲"), bar);
    songDrawerBtn_->setFocusPolicy(Qt::NoFocus);
    songDrawerBtn_->setCursor(Qt::PointingHandCursor);
    songDrawerBtn_->setToolTip(QStringLiteral("打开曲库与导入乐谱抽屉"));
    connect(songDrawerBtn_, &QPushButton::clicked, this, &PianoMainWindow::openSongLibraryDrawer);
    hbox->addWidget(songDrawerBtn_);

    auto* modeSeg = new QFrame(bar);
    modeSeg->setObjectName("ModeSegment");
    auto* modeLay = new QHBoxLayout(modeSeg);
    modeLay->setContentsMargins(2, 2, 2, 2);
    modeLay->setSpacing(2);
    static const QString kModes[3] = {
        QStringLiteral("自由弹"),
        QStringLiteral("练曲"),
        QStringLiteral("识谱练耳")
    };
    for (int i = 0; i < 3; ++i) {
        auto* btn = new QPushButton(kModes[i], modeSeg);
        btn->setProperty("seg", true);
        btn->setProperty("active", i == 0);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { switchTab(i); });
        modeBtns_[i] = btn;
        modeLay->addWidget(btn);
    }
    hbox->addWidget(modeSeg);

    hbox->addStretch(1);

    // ---- CENTER ZONE: Mode-Dynamic Transport & Controls ----
    playPracticeBtn_ = new QPushButton(QStringLiteral("▶ 播放"), bar);
    playPracticeBtn_->setProperty("accent", true);
    playPracticeBtn_->setFocusPolicy(Qt::NoFocus);
    playPracticeBtn_->setCursor(Qt::PointingHandCursor);
    connect(playPracticeBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->togglePlayPause();
    });
    hbox->addWidget(playPracticeBtn_);

    recBtn_ = new QPushButton(QStringLiteral("● 录音"), bar);
    recBtn_->setProperty("readout", true);
    recBtn_->setFocusPolicy(Qt::NoFocus);
    recBtn_->setCursor(Qt::PointingHandCursor);
    recBtn_->setToolTip(QStringLiteral("开始 / 停止录音（录音库与复盘请在右上角设置菜单打开）"));
    connect(recBtn_, &QPushButton::clicked, this, [this]() {
        if (recorder_.isRecording()) {
            recorder_.stopRecording();
            showNotice(QStringLiteral("录音完成！可在右上角「⚙ → 录音库与复盘」回放或看谱复盘"));
        } else {
            recorder_.startRecording();
            showNotice(QStringLiteral("正在录音，直接弹奏即可…"));
        }
        updateTopStatusButtons();
    });
    hbox->addWidget(recBtn_);

    // Compact Speed Stepper Capsule: − 100% +
    speedCapsule_ = new QFrame(bar);
    speedCapsule_->setObjectName("SpeedCapsule");
    auto* spdLay = new QHBoxLayout(speedCapsule_);
    spdLay->setContentsMargins(2, 2, 2, 2);
    spdLay->setSpacing(1);

    speedMinusBtn_ = new QPushButton(QStringLiteral("−"), speedCapsule_);
    speedMinusBtn_->setProperty("seg", true);
    speedMinusBtn_->setFixedWidth(24);
    speedMinusBtn_->setFocusPolicy(Qt::NoFocus);
    speedMinusBtn_->setCursor(Qt::PointingHandCursor);
    speedMinusBtn_->setToolTip(QStringLiteral("放慢 5%"));
    connect(speedMinusBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->stepSpeedPercent(-5);
    });

    speedValueBtn_ = new QPushButton(QStringLiteral("100%"), speedCapsule_);
    speedValueBtn_->setProperty("seg", true);
    speedValueBtn_->setProperty("readout", true);
    speedValueBtn_->setFixedWidth(52);
    speedValueBtn_->setFocusPolicy(Qt::NoFocus);
    speedValueBtn_->setCursor(Qt::PointingHandCursor);
    speedValueBtn_->setToolTip(QStringLiteral("点击恢复 100% 原速"));
    connect(speedValueBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->setSpeedPercent(100);
    });

    speedPlusBtn_ = new QPushButton(QStringLiteral("+"), speedCapsule_);
    speedPlusBtn_->setProperty("seg", true);
    speedPlusBtn_->setFixedWidth(24);
    speedPlusBtn_->setFocusPolicy(Qt::NoFocus);
    speedPlusBtn_->setCursor(Qt::PointingHandCursor);
    speedPlusBtn_->setToolTip(QStringLiteral("加快 5%"));
    connect(speedPlusBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->stepSpeedPercent(+5);
    });

    spdLay->addWidget(speedMinusBtn_);
    spdLay->addWidget(speedValueBtn_);
    spdLay->addWidget(speedPlusBtn_);
    hbox->addWidget(speedCapsule_);

    // Compact Metronome Capsule: [节拍] [90▾]
    metroCapsule_ = new QFrame(bar);
    metroCapsule_->setObjectName("MetroCapsule");
    auto* mLay = new QHBoxLayout(metroCapsule_);
    mLay->setContentsMargins(2, 2, 2, 2);
    mLay->setSpacing(1);

    metroToggleBtn_ = new QPushButton(QStringLiteral("节拍"), metroCapsule_);
    metroToggleBtn_->setProperty("seg", true);
    metroToggleBtn_->setFocusPolicy(Qt::NoFocus);
    metroToggleBtn_->setCursor(Qt::PointingHandCursor);
    connect(metroToggleBtn_, &QPushButton::clicked, this, [this]() {
        auto st = audio_.getMetronomeState();
        audio_.setMetronomeEnabled(!st.enabled);
        updateTopStatusButtons();
    });

    metroMenuBtn_ = new QPushButton(QStringLiteral("90 ▾"), metroCapsule_);
    metroMenuBtn_->setProperty("seg", true);
    metroMenuBtn_->setProperty("readout", true);
    metroMenuBtn_->setFocusPolicy(Qt::NoFocus);
    metroMenuBtn_->setCursor(Qt::PointingHandCursor);
    metroMenuBtn_->setToolTip(QStringLiteral("调节节拍器速度、拍号、音量与音色"));
    connect(metroMenuBtn_, &QPushButton::clicked, this, [this]() {
        showMetronomeMenu(metroMenuBtn_->mapToGlobal(QPoint(0, metroMenuBtn_->height() + 4)));
    });

    mLay->addWidget(metroToggleBtn_);
    mLay->addWidget(metroMenuBtn_);
    hbox->addWidget(metroCapsule_);

    practiceSettingsBtn_ = new QPushButton(QStringLiteral("练琴设置 ▾"), bar);
    practiceSettingsBtn_->setFocusPolicy(Qt::NoFocus);
    practiceSettingsBtn_->setCursor(Qt::PointingHandCursor);
    connect(practiceSettingsBtn_, &QPushButton::clicked, this, &PianoMainWindow::showPracticeSettingsPopover);
    hbox->addWidget(practiceSettingsBtn_);

    freeAssistBtn_ = new QPushButton(QStringLiteral("辅助 ▾"), bar);
    freeAssistBtn_->setFocusPolicy(Qt::NoFocus);
    freeAssistBtn_->setCursor(Qt::PointingHandCursor);
    freeAssistBtn_->setToolTip(QStringLiteral("音阶高亮、力度均衡表与琴键显示开关"));
    connect(freeAssistBtn_, &QPushButton::clicked, this, &PianoMainWindow::showFreePlayAssistPopover);
    hbox->addWidget(freeAssistBtn_);

    hbox->addStretch(1);

    // ---- RIGHT ZONE: [五线谱|瀑布流] + 连接钢琴 + 外观 + 全屏 + 设置⚙ ----
    viewSegment_ = new QFrame(bar);
    viewSegment_->setObjectName("ViewSegment");
    auto* vLay = new QHBoxLayout(viewSegment_);
    vLay->setContentsMargins(2, 2, 2, 2);
    vLay->setSpacing(2);

    viewSheetBtn_ = new QPushButton(QStringLiteral("五线谱"), viewSegment_);
    viewSheetBtn_->setProperty("seg", true);
    viewSheetBtn_->setFocusPolicy(Qt::NoFocus);
    viewSheetBtn_->setCursor(Qt::PointingHandCursor);
    connect(viewSheetBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->setViewMode(PracticeViewMode::FullSheetScore);
    });

    viewRollingBtn_ = new QPushButton(QStringLiteral("滚谱"), viewSegment_);
    viewRollingBtn_->setProperty("seg", true);
    viewRollingBtn_->setFocusPolicy(Qt::NoFocus);
    viewRollingBtn_->setCursor(Qt::PointingHandCursor);
    viewRollingBtn_->setToolTip(QStringLiteral("横版单行连续滚谱模式"));
    connect(viewRollingBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->setViewMode(PracticeViewMode::HorizontalRolling);
    });

    viewWaterfallBtn_ = new QPushButton(QStringLiteral("瀑布流"), viewSegment_);
    viewWaterfallBtn_->setProperty("seg", true);
    viewWaterfallBtn_->setFocusPolicy(Qt::NoFocus);
    viewWaterfallBtn_->setCursor(Qt::PointingHandCursor);
    connect(viewWaterfallBtn_, &QPushButton::clicked, this, [this]() {
        if (waterfallPage_) waterfallPage_->setViewMode(PracticeViewMode::WaterfallOnly);
    });

    vLay->addWidget(viewSheetBtn_);
    vLay->addWidget(viewRollingBtn_);
    vLay->addWidget(viewWaterfallBtn_);
    hbox->addWidget(viewSegment_);

    connectPianoBtn_ = new QPushButton(QStringLiteral("连接钢琴 ▾"), bar);
    connectPianoBtn_->setFocusPolicy(Qt::NoFocus);
    connectPianoBtn_->setCursor(Qt::PointingHandCursor);
    connectPianoBtn_->setToolTip(QStringLiteral("切换耳机接法、重新打开 3 步连接向导或一键排查没声音"));
    connect(connectPianoBtn_, &QPushButton::clicked, this, [this]() {
        showConnectPianoMenu(connectPianoBtn_->mapToGlobal(QPoint(0, connectPianoBtn_->height() + 4)));
    });
    hbox->addWidget(connectPianoBtn_);

    appearanceBtn_ = new QPushButton(QStringLiteral("外观 ▾"), bar);
    appearanceBtn_->setFocusPolicy(Qt::NoFocus);
    appearanceBtn_->setToolTip(QStringLiteral("外观：风格与明暗（Ctrl+T 切换明暗）"));
    appearanceBtn_->setCursor(Qt::PointingHandCursor);
    connect(appearanceBtn_, &QPushButton::clicked, this, &PianoMainWindow::showAppearancePopover);
    hbox->addWidget(appearanceBtn_);

    fullscreenBtn_ = new QPushButton(QStringLiteral("⛶"), bar);
    fullscreenBtn_->setProperty("iconBtn", true);
    fullscreenBtn_->setFocusPolicy(Qt::NoFocus);
    fullscreenBtn_->setToolTip(QStringLiteral("全屏专注模式"));
    fullscreenBtn_->setCursor(Qt::PointingHandCursor);
    connect(fullscreenBtn_, &QPushButton::clicked, this, &PianoMainWindow::toggleFullscreenMode);
    hbox->addWidget(fullscreenBtn_);

    settingsGearBtn_ = new QPushButton(QStringLiteral("⚙"), bar);
    settingsGearBtn_->setProperty("iconBtn", true);
    settingsGearBtn_->setFocusPolicy(Qt::NoFocus);
    settingsGearBtn_->setToolTip(QStringLiteral("录音复盘、练习统计、乐理速查与高级音频设置"));
    settingsGearBtn_->setCursor(Qt::PointingHandCursor);
    connect(settingsGearBtn_, &QPushButton::clicked, this, [this]() {
        showSettingsGearMenu(settingsGearBtn_->mapToGlobal(QPoint(settingsGearBtn_->width() - 180, settingsGearBtn_->height() + 4)));
    });
    hbox->addWidget(settingsGearBtn_);

    return bar;
}

QWidget* PianoMainWindow::buildKeyboardHandleBar() {
    auto* strip = new QWidget(this);
    strip->setFixedHeight(22);
    auto* lay = new QHBoxLayout(strip);
    lay->setContentsMargins(8, 1, 8, 0);
    lay->setSpacing(6);

    kbOctDownBtn_ = new QPushButton(QStringLiteral("◀ −八度"), strip);
    kbOctDownBtn_->setProperty("seg", true);
    kbOctDownBtn_->setFixedHeight(19);
    kbOctDownBtn_->setFocusPolicy(Qt::NoFocus);
    kbOctDownBtn_->setCursor(Qt::PointingHandCursor);
    connect(kbOctDownBtn_, &QPushButton::clicked, this, [this]() {
        applyKeyboardRange(keyboardKeyCount_, keyboardOctaveOffset_ - 1, true);
        saveUserSettings();
    });

    kbRangeLbl_ = new QLabel(QStringLiteral("88键 (A0–C8)"), strip);
    kbRangeLbl_->setProperty("muted", true);
    kbRangeLbl_->setProperty("readout", true);
    kbRangeLbl_->setStyleSheet("font-size:11px;");

    kbOctUpBtn_ = new QPushButton(QStringLiteral("+八度 ▶"), strip);
    kbOctUpBtn_->setProperty("seg", true);
    kbOctUpBtn_->setFixedHeight(19);
    kbOctUpBtn_->setFocusPolicy(Qt::NoFocus);
    kbOctUpBtn_->setCursor(Qt::PointingHandCursor);
    connect(kbOctUpBtn_, &QPushButton::clicked, this, [this]() {
        applyKeyboardRange(keyboardKeyCount_, keyboardOctaveOffset_ + 1, true);
        saveUserSettings();
    });

    lay->addStretch(1);
    lay->addWidget(kbOctDownBtn_);
    lay->addWidget(kbRangeLbl_);
    lay->addWidget(kbOctUpBtn_);

    keyboardHandleBtn_ = new QPushButton(QStringLiteral("▾ 收起琴键"), strip);
    keyboardHandleBtn_->setObjectName("KeyboardHandleBtn");
    keyboardHandleBtn_->setFixedHeight(19);
    keyboardHandleBtn_->setFocusPolicy(Qt::NoFocus);
    keyboardHandleBtn_->setCursor(Qt::PointingHandCursor);
    keyboardHandleBtn_->setToolTip(QStringLiteral("一键收起或展开底部琴键，获得更大乐谱视野"));
    connect(keyboardHandleBtn_, &QPushButton::clicked, this, &PianoMainWindow::toggleKeyboardVisible);
    lay->addWidget(keyboardHandleBtn_);
    lay->addStretch(1);

    kbOctDownBtn_->setVisible(false);
    kbRangeLbl_->setVisible(false);
    kbOctUpBtn_->setVisible(false);
    return strip;
}

QWidget* PianoMainWindow::buildFreePlayPage() {
    // Zero persistent sidebar! GrandStaffWidget occupies 100% of stage width.
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(16, 12, 16, 6);
    lay->setSpacing(0);

    staffWidget_ = new GrandStaffWidget(page);
    lay->addWidget(staffWidget_, 1);

    // Lightweight floating chord badge anchored at top-right of the GrandStaff stage
    chordFloatPill_ = new ChromeFrame(ChromeRole::Readout, page);
    chordFloatPill_->setTheme(theme_);
    chordFloatPill_->setFixedWidth(210);
    auto* cl = new QVBoxLayout(chordFloatPill_);
    cl->setContentsMargins(12, 8, 12, 8);
    cl->setSpacing(2);

    auto* topRow = new QHBoxLayout();
    auto* hdr = new QLabel(QStringLiteral("实时和弦"), chordFloatPill_);
    hdr->setProperty("muted", true);
    pedalLampLbl_ = new QLabel(QStringLiteral("踏板"), chordFloatPill_);
    pedalLampLbl_->setProperty("muted", true);
    topRow->addWidget(hdr);
    topRow->addStretch();
    topRow->addWidget(pedalLampLbl_);
    cl->addLayout(topRow);

    chordSymbolLbl_ = new QLabel(QStringLiteral("—"), chordFloatPill_);
    chordSymbolLbl_->setObjectName(QStringLiteral("ChordSymbol"));
    chordSymbolLbl_->setAlignment(Qt::AlignCenter);

    chordChineseLbl_ = new QLabel(QStringLiteral("按下琴键自动识别"), chordFloatPill_);
    chordChineseLbl_->setObjectName(QStringLiteral("ChordChinese"));
    chordChineseLbl_->setAlignment(Qt::AlignCenter);

    chordNotesLbl_ = new QLabel(QStringLiteral(" "), chordFloatPill_);
    chordNotesLbl_->setProperty("muted", true);
    chordNotesLbl_->setAlignment(Qt::AlignCenter);

    cl->addWidget(chordSymbolLbl_);
    cl->addWidget(chordChineseLbl_);
    cl->addWidget(chordNotesLbl_);
    chordFloatPill_->adjustSize();
    chordFloatPill_->raise();

    return page;
}

QFrame* PianoMainWindow::buildFreePlayAssistPopover() {
    auto* pop = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint);
    pop->setObjectName("FreeAssistPopover");
    pop->setFixedWidth(330);

    auto* root = new QVBoxLayout(pop);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // 1. Scale Highlight Helper
    auto* scaleHdr = new QLabel(QStringLiteral("音阶高亮提示（防按错黑键）"), pop);
    scaleHdr->setProperty("sectionTitle", true);
    root->addWidget(scaleHdr);

    auto* grid = new QGridLayout();
    grid->setSpacing(5);
    const auto& presets = MusicTheory::getScalePresets();
    int maxShow = std::min<int>(static_cast<int>(presets.size()), 12);
    for (int i = 0; i < maxShow; ++i) {
        auto* chip = new QPushButton(QString::fromStdWString(presets[i].shortName), pop);
        chip->setProperty("chip", true);
        chip->setProperty("active", i == 0);
        chip->setCursor(Qt::PointingHandCursor);
        connect(chip, &QPushButton::clicked, this, [this, i]() {
            selectScaleHelper(i, true);
        });
        scaleChips_.push_back(chip);
        grid->addWidget(chip, i / 4, i % 4);
    }
    root->addLayout(grid);

    // 2. Dual-hand Velocity Meters
    auto* dynHdr = new QLabel(QStringLiteral("双手力度均衡"), pop);
    dynHdr->setProperty("sectionTitle", true);
    root->addWidget(dynHdr);

    leftMeter_  = new VelocityMeterWidget(QStringLiteral("左手力度"), true, pop);
    rightMeter_ = new VelocityMeterWidget(QStringLiteral("右手力度"), false, pop);
    root->addWidget(leftMeter_);
    root->addWidget(rightMeter_);

    // 3. Display Toggles
    auto* swRow = new QHBoxLayout();
    swRow->setSpacing(10);
    auto addSwitch = [&](const QString& text, bool initVal, ToggleSwitch*& outSw) {
        auto* pair = new QHBoxLayout();
        pair->setSpacing(5);
        auto* lbl = new QLabel(text, pop);
        lbl->setProperty("muted", true);
        outSw = new ToggleSwitch(pop);
        outSw->setIsToggled(initVal);
        pair->addWidget(lbl);
        pair->addWidget(outSw);
        swRow->addLayout(pair);
    };
    addSwitch(QStringLiteral("音名"), showNoteLabels_, labelsSwitch_);
    addSwitch(QStringLiteral("唱名"), showSolfege_, solfegeSwitch_);
    addSwitch(QStringLiteral("动效"), animationsEnabled_, animSwitch_);

    connect(labelsSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        showNoteLabels_ = on;
        staffWidget_->setShowNoteLabels(on);
        pianoWidget_->setShowNoteLabels(on);
    });
    connect(solfegeSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        showSolfege_ = on;
        if (on && !showNoteLabels_) {
            showNoteLabels_ = true;
            labelsSwitch_->setIsToggled(true);
            staffWidget_->setShowNoteLabels(true);
            pianoWidget_->setShowNoteLabels(true);
        }
        staffWidget_->setShowSolfege(on);
        pianoWidget_->setShowSolfege(on);
        if (waterfallPage_) waterfallPage_->setShowSolfege(on);
    });
    connect(animSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        animationsEnabled_ = on;
        staffWidget_->setAnimationsEnabled(on);
        pianoWidget_->setAnimationsEnabled(on);
        if (waterfallPage_) waterfallPage_->setAnimationsEnabled(on);
    });
    root->addLayout(swRow);

    // Quick link to Theory Guide drawer
    auto* theoryBtn = new QPushButton(QStringLiteral("打开乐理速查抽屉 →"), pop);
    theoryBtn->setCursor(Qt::PointingHandCursor);
    connect(theoryBtn, &QPushButton::clicked, this, [this]() {
        if (freeAssistPopover_) freeAssistPopover_->hide();
        openTheoryGuideDrawer();
    });
    root->addWidget(theoryBtn);

    return pop;
}

void PianoMainWindow::repositionFreePlayChordPill() {
    if (!freePlayPage_ || !chordFloatPill_) return;
    chordFloatPill_->adjustSize();
    int refW = std::max(freePlayPage_->width(), width());
    int x = std::max(16, refW - chordFloatPill_->width() - 28);
    chordFloatPill_->move(x, 22);
    chordFloatPill_->raise();
}

void PianoMainWindow::applyAppearance(UiTheme theme, bool dangerAccent, bool persist) {
    theme_ = theme;
    dangerAccent_ = dangerAccent;
    ThemeManager::instance().apply(theme, dangerAccent);
    if (persist) saveAppearanceSettings();
}

void PianoMainWindow::applyThemeToWidgets() {
    if (rootFrame_)        rootFrame_->setTheme(theme_);
    if (staffWidget_)      staffWidget_->setTheme(theme_);
    if (sightReadingPage_) sightReadingPage_->setTheme(theme_);
    if (waterfallPage_)    waterfallPage_->setTheme(theme_);
    if (theoryGuidePage_)  theoryGuidePage_->setTheme(theme_);
    if (pianoWidget_)      pianoWidget_->setTheme(theme_);
    if (overlayDrawer_)    overlayDrawer_->setTheme(theme_);
    if (clipsNotesDrawer_) clipsNotesDrawer_->setTheme(theme_);
    if (practicePopover_)  practicePopover_->setTheme(theme_);
    if (chordFloatPill_)   chordFloatPill_->setTheme(theme_);
    if (leftMeter_)        leftMeter_->setTheme(theme_);
    if (rightMeter_)       rightMeter_->setTheme(theme_);
    if (labelsSwitch_)     labelsSwitch_->setTheme(theme_);
    if (solfegeSwitch_)    solfegeSwitch_->setTheme(theme_);
    if (animSwitch_)       animSwitch_->setTheme(theme_);
    if (toastBanner_)      toastBanner_->setTheme(theme_);
    if (pluginEditorWin_)  pluginEditorWin_->setTheme(theme_);
    if (activeHardwareDlg_) activeHardwareDlg_->setTheme(theme_);
    syncAppearanceUi();
    updateTopStatusButtons();
}

void PianoMainWindow::syncAppearanceUi() {
    const QString styleName = themeStyleOf(theme_) == ThemeStyle::Industrial
        ? QStringLiteral("工业科幻")
        : QStringLiteral("高雅黑白");
    const QString modeName = themeModeOf(theme_) == ThemeMode::Light
        ? QStringLiteral("浅色")
        : QStringLiteral("深色");
    if (appearanceBtn_) {
        appearanceBtn_->setToolTip(QStringLiteral("外观：%1 · %2（Ctrl+T 切换明暗）").arg(styleName, modeName));
    }
    if (appearancePopover_) {
        appearancePopover_->setTheme(theme_);
        appearancePopover_->syncState(theme_, dangerAccent_);
    }
}

void PianoMainWindow::switchTab(int index) {
    index = std::clamp(index, 0, 2);
    stopDemoNotes();
    if (waterfallPage_ && index != 1) {
        waterfallPage_->setActivePage(false);
    }
    if (sightReadingPage_ && index != 2) {
        sightReadingPage_->setActivePage(false);
    }
    if (pianoWidget_) {
        pianoWidget_->setHintNotes({});
    }

    activeTab_ = index;
    stageStack_->setCurrentIndex(index);

    if (waterfallPage_ && index == 1) {
        waterfallPage_->setActivePage(true);
    }
    if (sightReadingPage_ && index == 2) {
        sightReadingPage_->setActivePage(true);
    }

    for (int i = 0; i < 3; ++i) {
        modeBtns_[i]->setProperty("active", i == index);
        modeBtns_[i]->style()->unpolish(modeBtns_[i]);
        modeBtns_[i]->style()->polish(modeBtns_[i]);
    }
    updateTopBarForMode();
    repositionFreePlayChordPill();
}

void PianoMainWindow::updateTopBarForMode() {
    const bool isFree     = (activeTab_ == 0);
    const bool isPractice = (activeTab_ == 1);

    if (playPracticeBtn_)     playPracticeBtn_->setVisible(isPractice);
    if (recBtn_)              recBtn_->setVisible(isFree || isPractice);
    if (speedCapsule_)        speedCapsule_->setVisible(isPractice);
    if (metroCapsule_)        metroCapsule_->setVisible(true);
    if (practiceSettingsBtn_) practiceSettingsBtn_->setVisible(isPractice);
    if (freeAssistBtn_)       freeAssistBtn_->setVisible(isFree);
    if (viewSegment_)         viewSegment_->setVisible(isPractice);
}

void PianoMainWindow::updatePracticeControlsUi() {
    if (!waterfallPage_) return;

    if (playPracticeBtn_) {
        playPracticeBtn_->setText(waterfallPage_->isPlaying()
            ? QStringLiteral("⏸ 暂停")
            : (waterfallPage_->handMode() == PracticeHandMode::DemoAuto
                   ? QStringLiteral("▶ 示范")
                   : QStringLiteral("▶ 播放")));
    }
    if (speedValueBtn_) {
        speedValueBtn_->setText(waterfallPage_->adaptiveTempoEnabled()
            ? QStringLiteral("跟速")
            : QString("%1%").arg(waterfallPage_->speedPercent()));
    }
    if (viewSheetBtn_ && viewRollingBtn_ && viewWaterfallBtn_) {
        const auto vm = waterfallPage_->viewMode();
        viewSheetBtn_->setProperty("active", vm == PracticeViewMode::FullSheetScore);
        viewRollingBtn_->setProperty("active", vm == PracticeViewMode::HorizontalRolling);
        viewWaterfallBtn_->setProperty("active", vm == PracticeViewMode::WaterfallOnly);
        viewSheetBtn_->style()->unpolish(viewSheetBtn_); viewSheetBtn_->style()->polish(viewSheetBtn_);
        viewRollingBtn_->style()->unpolish(viewRollingBtn_); viewRollingBtn_->style()->polish(viewRollingBtn_);
        viewWaterfallBtn_->style()->unpolish(viewWaterfallBtn_); viewWaterfallBtn_->style()->polish(viewWaterfallBtn_);
    }
    if (practicePopover_ && practicePopover_->isVisible()) {
        practicePopover_->syncState(waterfallPage_->practiceSettingsSnapshot());
    }
    if (clipsNotesDrawer_ && overlayDrawer_ && overlayDrawer_->isOpen() &&
        overlayDrawer_->currentContent() == clipsNotesDrawer_) {
        waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
    }
}

void PianoMainWindow::toggleKeyboardVisible() {
    keyboardVisible_ = !keyboardVisible_;
    if (pianoWidget_) pianoWidget_->setVisible(keyboardVisible_);
    if (keyboardHandleBtn_) {
        keyboardHandleBtn_->setText(keyboardVisible_
            ? QStringLiteral("▾ 收起琴键")
            : QStringLiteral("▴ 展开琴键"));
    }
}

void PianoMainWindow::applyKeyboardRange(int keyCount, int octaveOffset, bool announce) {
    PianoKeyboardWidget::setGlobalKeyRange(keyCount, octaveOffset);
    keyboardKeyCount_ = PianoKeyboardWidget::globalKeyCount();
    keyboardOctaveOffset_ = PianoKeyboardWidget::globalOctaveOffset();
    if (pianoWidget_) {
        pianoWidget_->setKeyRange(keyboardKeyCount_, keyboardOctaveOffset_);
    }
    bool showOctCtrls = (keyboardKeyCount_ < 88);
    if (kbOctDownBtn_) kbOctDownBtn_->setVisible(showOctCtrls);
    if (kbRangeLbl_) {
        kbRangeLbl_->setVisible(showOctCtrls);
        NoteInfo lo = MusicTheory::getNoteInfo(PianoKeyboardWidget::visibleMinMidi());
        NoteInfo hi = MusicTheory::getNoteInfo(PianoKeyboardWidget::visibleMaxMidi());
        kbRangeLbl_->setText(QStringLiteral("%1键 · %2–%3")
                                 .arg(keyboardKeyCount_)
                                 .arg(QString::fromStdWString(lo.nameSharp))
                                 .arg(QString::fromStdWString(hi.nameSharp)));
    }
    if (kbOctUpBtn_) kbOctUpBtn_->setVisible(showOctCtrls);
    if (announce) {
        NoteInfo lo = MusicTheory::getNoteInfo(PianoKeyboardWidget::visibleMinMidi());
        NoteInfo hi = MusicTheory::getNoteInfo(PianoKeyboardWidget::visibleMaxMidi());
        showNotice(QStringLiteral("琴键视野：%1 键（%2 – %3）")
                       .arg(keyboardKeyCount_)
                       .arg(QString::fromStdWString(lo.nameSharp))
                       .arg(QString::fromStdWString(hi.nameSharp)));
    }
}

void PianoMainWindow::selectScaleHelper(int scaleIndex, bool announce) {
    const auto& ps = MusicTheory::getScalePresets();
    if (scaleIndex < 0 || scaleIndex >= static_cast<int>(ps.size())) return;
    selectedScaleIndex_ = scaleIndex;
    if (staffWidget_) staffWidget_->setSelectedScaleIndex(scaleIndex);
    if (pianoWidget_) pianoWidget_->setSelectedScaleIndex(scaleIndex);
    for (size_t j = 0; j < scaleChips_.size(); ++j) {
        scaleChips_[j]->setProperty("active", static_cast<int>(j) == scaleIndex);
        scaleChips_[j]->style()->unpolish(scaleChips_[j]);
        scaleChips_[j]->style()->polish(scaleChips_[j]);
    }
    if (announce) {
        showNotice(QStringLiteral("音阶辅助：%1").arg(QString::fromStdWString(ps[scaleIndex].name)));
    }
}

void PianoMainWindow::stopDemoNotes() {
    ++demoGeneration_;
    bool sendHardwareMidi = (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected());
    for (int n : activeDemoNotes_) {
        if (sendHardwareMidi) midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(n), 0);
        midi_.injectNote(static_cast<uint8_t>(n), 0, true);
    }
    activeDemoNotes_.clear();
}

void PianoMainWindow::playDemoSequence(const std::vector<DemoNoteEvent>& events) {
    stopDemoNotes();
    uint64_t gen = demoGeneration_;
    for (const auto& ev : events) {
        int note = std::clamp(ev.midiNote, 21, 108);
        int vel  = std::clamp(ev.velocity, 1, 127);
        int startMs = std::max(0, ev.startMs);
        int endMs   = startMs + std::max(50, ev.durationMs);

        QTimer::singleShot(startMs, this, [this, gen, note, vel]() {
            if (gen != demoGeneration_) return;
            bool sendHardwareMidi = (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected());
            if (sendHardwareMidi) midi_.sendShortMidiOut(0x90, static_cast<uint8_t>(note), static_cast<uint8_t>(vel));
            midi_.injectNote(static_cast<uint8_t>(note), static_cast<uint8_t>(vel), true);
            activeDemoNotes_.push_back(note);
        });
        QTimer::singleShot(endMs, this, [this, gen, note]() {
            if (gen != demoGeneration_) return;
            bool sendHardwareMidi = (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected());
            if (sendHardwareMidi) midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(note), 0);
            midi_.injectNote(static_cast<uint8_t>(note), 0, true);
            auto it = std::find(activeDemoNotes_.begin(), activeDemoNotes_.end(), note);
            if (it != activeDemoNotes_.end()) activeDemoNotes_.erase(it);
        });
    }
}

void PianoMainWindow::toggleFullscreenMode() {
    if (isFullScreen()) {
        showNormal();
        if (fullscreenBtn_) {
            fullscreenBtn_->setText(QStringLiteral("⛶"));
            fullscreenBtn_->setToolTip(QStringLiteral("全屏专注模式"));
        }
    } else {
        showFullScreen();
        if (fullscreenBtn_) {
            fullscreenBtn_->setText(QStringLiteral("✕"));
            fullscreenBtn_->setToolTip(QStringLiteral("退出全屏"));
        }
    }
}

void PianoMainWindow::showNotice(const QString& msg, bool isWarning) {
    if (toastBanner_) {
        toastBanner_->showMessage(msg, isWarning, theme_, isWarning ? 2800 : 2200);
    }
}

void PianoMainWindow::updateTopStatusButtons() {
    auto metro = audio_.getMetronomeState();
    if (metroToggleBtn_) {
        if (metroToggleBtn_->property("active").toBool() != metro.enabled) {
            metroToggleBtn_->setProperty("active", metro.enabled);
            metroToggleBtn_->style()->unpolish(metroToggleBtn_);
            metroToggleBtn_->style()->polish(metroToggleBtn_);
        }
    }
    if (metroMenuBtn_) {
        metroMenuBtn_->setText(QString("%1 ▾").arg(metro.bpm));
    }

    if (recBtn_) {
        bool isRec = recorder_.isRecording();
        recBtn_->setText(isRec ? (QStringLiteral("■ ") + formatMMSS(recorder_.recordingElapsedSec()))
                               : QStringLiteral("● 录音"));
        if (recBtn_->property("danger").toBool() != isRec) {
            recBtn_->setProperty("danger", isRec);
            recBtn_->style()->unpolish(recBtn_);
            recBtn_->style()->polish(recBtn_);
        }
    }

    if (connectPianoBtn_) {
        if (midi_.isConnected()) {
            connectPianoBtn_->setText(QStringLiteral("● 已连接钢琴 ▾"));
            connectPianoBtn_->setToolTip(QStringLiteral("已连接：%1\n点击切换耳机接法或排查声音问题")
                                             .arg(QString::fromStdWString(midi_.currentDeviceName())));
        } else {
            connectPianoBtn_->setText(QStringLiteral("连接钢琴 ▾"));
            connectPianoBtn_->setToolTip(QStringLiteral("点击打开 3 步连接向导、切换听声方式或一键排查"));
        }
        const bool connected = midi_.isConnected();
        if (connectPianoBtn_->property("connected").toBool() != connected) {
            connectPianoBtn_->setProperty("connected", connected);
            connectPianoBtn_->style()->unpolish(connectPianoBtn_);
            connectPianoBtn_->style()->polish(connectPianoBtn_);
        }
    }
}

void PianoMainWindow::onUiTick() {
    double now = MidiInputManager::nowSeconds();
    float dt = static_cast<float>(std::clamp(now - lastTickSec_, 0.001, 0.05));
    lastTickSec_ = now;

    std::array<KeyVisualState, 128> keys{};
    bool sustain = false;
    float lAvg = 0.0f, rAvg = 0.0f;
    midi_.getKeyStates(keys, sustain, lAvg, rAvg);
    const PedalState pedals = midi_.getPedalState();

    auto metro = audio_.getMetronomeState();
    staffWidget_->updateLiveState(keys, metro, dt);
    pianoWidget_->updateLiveState(keys, dt, pedals);
    if (activeHardwareDlg_) {
        activeHardwareDlg_->updateLivePedals(pedals);
    }
    if (sightReadingPage_) {
        sightReadingPage_->onKeyStatesUpdated(keys, dt);
    }
    if (waterfallPage_) {
        waterfallPage_->onKeyStatesUpdated(keys, dt, sustain);
    }
    if (theoryGuidePage_ && overlayDrawer_ && overlayDrawer_->isOpen() &&
        overlayDrawer_->currentContent() == theoryGuidePage_) {
        theoryGuidePage_->tick(dt);
    }

    bool anyNewUserKey = false;
    for (int m = 21; m <= 108; ++m) {
        bool isDown = keys[m].pressed && !keys[m].fromPlayback;
        if (isDown && !prevTheoryPressed_[m]) {
            anyNewUserKey = true;
            totalNotesPlayed_++;
            if (theoryGuidePage_) theoryGuidePage_->onLiveNoteVelocity(m, keys[m].velocity);
            if (activeHardwareDlg_) {
                uint8_t mapped = synth_.velocityCurveProfile().mapVelocity(keys[m].velocity);
                activeHardwareDlg_->notifyLiveVelocity(keys[m].velocity, mapped);
            }
        }
        prevTheoryPressed_[m] = isDown;
    }
    if (anyNewUserKey) {
        activePracticeGraceSec_ = 15.0f;
    }
    if (activePracticeGraceSec_ > 0.0f) {
        activePracticeGraceSec_ = std::max(0.0f, activePracticeGraceSec_ - dt);
        todayPracticeSec_ += dt;
        updatePracticeSummary();
    }

    float maxL = 0.0f, maxR = 0.0f;
    std::vector<int> activeNotes;
    for (int m = 21; m <= 108; ++m) {
        if (keys[m].pressed || keys[m].sustained) activeNotes.push_back(m);
        if (keys[m].pressed) {
            float v = static_cast<float>(keys[m].velocity) / 127.0f;
            if (m < 60) maxL = std::max(maxL, v);
            else        maxR = std::max(maxR, v);
        }
    }
    if (leftMeter_)  leftMeter_->updateLevel(maxL, dt);
    if (rightMeter_) rightMeter_->updateLevel(maxR, dt);

    if (pedalLampLbl_) {
        pedalLampLbl_->setText(sustain ? QStringLiteral("● 踏板") : QStringLiteral("踏板"));
        if (pedalLampLbl_->property("pedalActive").toBool() != sustain) {
            pedalLampLbl_->setProperty("pedalActive", sustain);
            pedalLampLbl_->style()->unpolish(pedalLampLbl_);
            pedalLampLbl_->style()->polish(pedalLampLbl_);
        }
    }

    const auto& scalePresets = MusicTheory::getScalePresets();
    bool preferFlats = (selectedScaleIndex_ >= 0 && selectedScaleIndex_ < static_cast<int>(scalePresets.size()))
                           ? scalePresets[selectedScaleIndex_].preferFlats
                           : false;
    auto chord = MusicTheory::detectChord(activeNotes, preferFlats);
    if (chord.valid) {
        QString sym = QString::fromStdWString(chord.symbol);
        if (sym != lastChordSym_) {
            lastChordSym_ = sym;
            chordSymbolLbl_->setText(sym);
            chordChineseLbl_->setText(QString::fromStdWString(chord.chineseName));
            chordNotesLbl_->setText(QString::fromStdWString(chord.noteList));
        }
    } else if (!lastChordSym_.isEmpty()) {
        lastChordSym_.clear();
        chordSymbolLbl_->setText(QStringLiteral("—"));
        chordChineseLbl_->setText(QStringLiteral("按下琴键自动识别"));
        chordNotesLbl_->setText(QStringLiteral(" "));
    }

    synthRouter_.processMainThreadCallbacks();
    if (waterfallPage_) {
        waterfallPage_->setPluginLatencyMs(synthRouter_.activePluginLatencyMs());
        waterfallPage_->setOutputSampleRate(audio_.sampleRate());
    }
    synth_.reclaimRetiredBanks();

    if (now - lastHotplugCheckSec_ >= 1.0) {
        lastHotplugCheckSec_ = now;
        MidiHotplugEvent hp = midi_.pollHotplug();
        if (hp == MidiHotplugEvent::Connected) {
            midi_.openPreferredOutput();
            if (audio_.soundSourceMode() == SoundSourceMode::PianoUsbAudio && !audio_.isRolandCaptureRunning()) {
                audio_.setSoundSourceMode(SoundSourceMode::PianoUsbAudio);
            }
            if (pcKeyPlayEnabled_) setPcKeyPlayEnabled(false, false);
            updateTopStatusButtons();
            showNotice(QStringLiteral("已自动重连钢琴：%1").arg(QString::fromStdWString(midi_.currentDeviceName())));
        } else if (hp == MidiHotplugEvent::Disconnected) {
            midi_.closeOutput();
            updateTopStatusButtons();
            showNotice(QStringLiteral("钢琴连接已断开（插回 USB 线将自动重连）"), true);
        }
    }

    if (recorder_.isRecording() || recorder_.isPlaying()) {
        updateTopStatusButtons();
    }
}

} // namespace piano::qtui
