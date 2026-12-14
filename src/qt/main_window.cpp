#include "main_window.h"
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
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {

QString formatMMSS(double sec) {
    int t = std::max(0, static_cast<int>(sec));
    return QString("%1:%2").arg(t / 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
}

QString truncateQ(const QString& s, int maxLen) {
    if (s.size() <= maxLen) return s;
    return s.left(maxLen - 1) + QStringLiteral("…");
}

} // namespace

// ============================================================================
// PianoMainWindow
// ============================================================================
PianoMainWindow::PianoMainWindow(QWidget* parent)
    : QMainWindow(parent), audio_(&synth_) {
    setWindowTitle(QStringLiteral("PianoStudio — 专业低延迟钢琴工作台"));
    resize(1380, 840);
    setMinimumSize(1020, 600);
    setAcceptDrops(true);

    buildUi();
    applyTheme(UiTheme::ObsidianDark);
    setupEngines();
    loadUserSettings();

    lastTickSec_ = MidiInputManager::nowSeconds();
    uiTimer_ = new QTimer(this);
    uiTimer_->setInterval(16); // ~60fps smooth visual refresh
    connect(uiTimer_, &QTimer::timeout, this, &PianoMainWindow::onUiTick);
    uiTimer_->start();
}

PianoMainWindow::~PianoMainWindow() {
    audio_.stop();
    midi_.closeDevice();
    midi_.closeOutput();
}

void PianoMainWindow::closeEvent(QCloseEvent* event) {
    saveUserSettings();
    releaseAllPcKeys();
    if (waterfallPage_) waterfallPage_->pauseAndRelease();
    stopDemoNotes();
    if (uiTimer_) uiTimer_->stop();
    audio_.stop();
    midi_.closeDevice();
    midi_.closeOutput();
    QMainWindow::closeEvent(event);
}

void PianoMainWindow::setupEngines() {
    midi_.setRealtimeCallback([this](const MidiMessage& msg) {
        if (audio_.soundSourceMode() == SoundSourceMode::PcSynth) {
            uint8_t type = msg.status & 0xF0;
            if (type == 0x90 && msg.data2 > 0) synth_.noteOn(msg.data1, msg.data2);
            else if (type == 0x80 || (type == 0x90 && msg.data2 == 0)) synth_.noteOff(msg.data1);
            else if (type == 0xB0) synth_.controlChange(msg.data1, msg.data2);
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

    bool midiOk = midi_.openPreferredDevice();
    midi_.openPreferredOutput();

    if (!audio_.start(AudioDriverMode::WasapiShared)) {
        showNotice(QStringLiteral("音频启动提示: ") + QString::fromStdWString(audio_.statusText()), true);
    }

    if (audio_.setSoundSourceMode(SoundSourceMode::PianoUsbAudio)) {
        showNotice(QStringLiteral("已直连电钢原声: ") + QString::fromStdWString(audio_.rolandCaptureDeviceName()));
    } else if (midiOk) {
        showNotice(QStringLiteral("已连接 MIDI 键盘: ") + QString::fromStdWString(midi_.currentDeviceName()));
    } else {
        setPcKeyPlayEnabled(true, false);
        showNotice(QStringLiteral("未检测到电钢 MIDI，已开启「电脑键盘弹琴」(Z–M / A–J / Q–U，点顶栏「键弹 ▾」可切换 3 套方案或关闭)"));
    }
    updateTopStatusButtons();
}

void PianoMainWindow::buildUi() {
    auto* root = new QWidget(this);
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

    stageStack_ = new QStackedWidget(root);
    stageStack_->addWidget(buildFreePlayPage());

    sightReadingPage_ = new SightReadingPage(root);
    stageStack_->addWidget(sightReadingPage_);

    waterfallPage_ = new WaterfallPage(songLibrary_, root);
    stageStack_->addWidget(waterfallPage_);

    theoryGuidePage_ = new TheoryGuidePage(root);
    stageStack_->addWidget(theoryGuidePage_);
    vbox->addWidget(stageStack_, 1);

    pianoWidget_ = new PianoKeyboardWidget(root);
    connect(sightReadingPage_, &SightReadingPage::hintNotesChanged, this, [this](const std::vector<int>& notes) {
        if (pianoWidget_ && activeTab_ == 1) pianoWidget_->setHintNotes(notes);
    });
    connect(sightReadingPage_, &SightReadingPage::audioDemoRequested, this, &PianoMainWindow::playDemoSequence);
    connect(sightReadingPage_, &SightReadingPage::rhythmClickRequested, this, [this](bool accented) {
        audio_.triggerCountInClick(accented);
    });
    connect(sightReadingPage_, &SightReadingPage::noteMistakeRecorded, this, [this](int midi) {
        if (midi >= 21 && midi <= 108) noteErrorCounts_[midi]++;
    });
    connect(waterfallPage_, &WaterfallPage::hintNotesChanged, this, [this](const std::vector<int>& notes) {
        if (pianoWidget_ && activeTab_ == 2) pianoWidget_->setHintNotes(notes);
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
        showNotice(QStringLiteral("已开启 %1/%2 拍节拍器试听（%3 BPM，按空格可随时启停）")
                       .arg(bpb).arg(unit).arg(bpm));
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
    vbox->addWidget(pianoWidget_);
    toastBanner_ = new ToastBanner(this);
}

QWidget* PianoMainWindow::buildTopHeaderBar() {
    auto* bar = new QWidget(this);
    bar->setObjectName("TopHeaderBar");
    bar->setFixedHeight(54);

    auto* hbox = new QHBoxLayout(bar);
    hbox->setContentsMargins(14, 0, 12, 0);
    hbox->setSpacing(5);

    auto* brand = new QLabel(QStringLiteral("PianoStudio"), bar);
    brand->setObjectName("BrandTitle");
    hbox->addWidget(brand);
    hbox->addSpacing(6);

    const QString tabNames[4] = {
        QStringLiteral("自由弹奏"), QStringLiteral("识谱练耳"),
        QStringLiteral("课程练曲"), QStringLiteral("乐理速查")
    };
    for (int i = 0; i < 4; ++i) {
        auto* btn = new QPushButton(tabNames[i], bar);
        btn->setProperty("navTab", true);
        btn->setProperty("active", i == 0);
        btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { switchTab(i); });
        navBtns_[i] = btn;
        hbox->addWidget(btn);
    }

    hbox->addStretch(1);

    // Transport: Record / Playback / Recordings Library (includes Save .mid & Review!)
    recBtn_ = new QPushButton(QStringLiteral("● 录音"), bar);
    recBtn_->setCursor(Qt::PointingHandCursor);
    connect(recBtn_, &QPushButton::clicked, this, [this]() {
        if (recorder_.isRecording()) {
            recorder_.stopRecording();
            showNotice(QStringLiteral("录音完成，点「▶ 回放」试听或「录音库 ▾」保存与看谱复盘"));
        } else {
            recorder_.startRecording();
            showNotice(QStringLiteral("开始录音，直接弹奏即可…"));
        }
        updateTopStatusButtons();
    });

    playRecBtn_ = new QPushButton(QStringLiteral("▶ 回放"), bar);
    playRecBtn_->setCursor(Qt::PointingHandCursor);
    connect(playRecBtn_, &QPushButton::clicked, this, [this]() {
        if (recorder_.isPlaying()) {
            recorder_.stopPlayback();
        } else if (!recorder_.startPlayback()) {
            showNotice(QStringLiteral("暂无录音内容，请先点击「● 录音」或从「录音库 ▾」选历史录音"), true);
        }
        updateTopStatusButtons();
    });

    auto* recLibBtn = new QPushButton(QStringLiteral("录音库 ▾"), bar);
    recLibBtn->setToolTip(QStringLiteral("打开录音库：保存 .mid、回放历史录音、或一键转入五线谱/瀑布流复盘"));
    recLibBtn->setCursor(Qt::PointingHandCursor);
    connect(recLibBtn, &QPushButton::clicked, this, &PianoMainWindow::openRecordingsLibrary);

    hbox->addWidget(recBtn_);
    hbox->addWidget(playRecBtn_);
    hbox->addWidget(recLibBtn);

    // Quick Drag-and-Drop Score Import Button
    auto* quickImportBtn = new QPushButton(QStringLiteral("＋ 导谱"), bar);
    quickImportBtn->setToolTip(QStringLiteral("打开拖拽导入框，拖入 .mid / .musicxml / .mxl 或整套教材文件夹"));
    quickImportBtn->setCursor(Qt::PointingHandCursor);
    connect(quickImportBtn, &QPushButton::clicked, this, &PianoMainWindow::openQuickScoreImport);
    hbox->addWidget(quickImportBtn);
    hbox->addSpacing(4);

    // Pianoteq 9-style Minimalist Metronome Cluster
    metroToggleBtn_ = new QPushButton(QStringLiteral("节拍"), bar);
    metroToggleBtn_->setCursor(Qt::PointingHandCursor);
    metroToggleBtn_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(metroToggleBtn_, &QPushButton::clicked, this, [this]() {
        auto st = audio_.getMetronomeState();
        audio_.setMetronomeEnabled(!st.enabled);
        updateTopStatusButtons();
    });
    connect(metroToggleBtn_, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) {
        showMetronomeMenu(metroToggleBtn_->mapToGlobal(p));
    });

    metroMenuBtn_ = new QPushButton(QStringLiteral("90·4/4 ▾"), bar);
    metroMenuBtn_->setCursor(Qt::PointingHandCursor);
    connect(metroMenuBtn_, &QPushButton::clicked, this, [this]() {
        showMetronomeMenu(metroMenuBtn_->mapToGlobal(QPoint(0, metroMenuBtn_->height() + 4)));
    });

    hbox->addWidget(metroToggleBtn_);
    hbox->addWidget(metroMenuBtn_);
    hbox->addSpacing(4);

    // Compact Audio/MIDI Status Pill -> Opens Clean Audio Settings Dialog
    audioStatusBtn_ = new QPushButton(QStringLiteral("音频设置 ▾"), bar);
    audioStatusBtn_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    audioStatusBtn_->setCursor(Qt::PointingHandCursor);
    connect(audioStatusBtn_, &QPushButton::clicked, this, &PianoMainWindow::openAudioSettings);
    hbox->addWidget(audioStatusBtn_);

    // PC Keyboard Virtual Piano Mode Dropdown (3 classic layouts + quick toggle)
    pcKeyBtn_ = new QPushButton(QStringLiteral("键弹 ▾"), bar);
    pcKeyBtn_->setFocusPolicy(Qt::NoFocus);
    pcKeyBtn_->setToolTip(QStringLiteral("电脑键盘模拟弹琴：点击切换开关或选择 3 套经典键位方案（三排 21 键 / AutoPiano 61 键 / DAW 仿真排）"));
    pcKeyBtn_->setCursor(Qt::PointingHandCursor);
    connect(pcKeyBtn_, &QPushButton::clicked, this, [this]() {
        showPcKeyMenu(pcKeyBtn_->mapToGlobal(QPoint(0, pcKeyBtn_->height() + 4)));
    });
    hbox->addWidget(pcKeyBtn_);

    // Hide/Show Bottom 88-Key Keyboard (Pure Music-Stand Sheet Mode!)
    keyboardToggleBtn_ = new QPushButton(QStringLiteral("藏键盘"), bar);
    keyboardToggleBtn_->setFocusPolicy(Qt::NoFocus);
    keyboardToggleBtn_->setToolTip(QStringLiteral("隐藏底部 88 键，专注整曲五线谱（适合外接谱架小屏）"));
    keyboardToggleBtn_->setCursor(Qt::PointingHandCursor);
    connect(keyboardToggleBtn_, &QPushButton::clicked, this, [this]() {
        keyboardVisible_ = !keyboardVisible_;
        if (pianoWidget_) pianoWidget_->setVisible(keyboardVisible_);
        keyboardToggleBtn_->setText(keyboardVisible_ ? QStringLiteral("藏键盘") : QStringLiteral("显键盘"));
        keyboardToggleBtn_->setProperty("accent", !keyboardVisible_);
        keyboardToggleBtn_->style()->unpolish(keyboardToggleBtn_);
        keyboardToggleBtn_->style()->polish(keyboardToggleBtn_);
    });
    hbox->addWidget(keyboardToggleBtn_);

    // Theme & Fullscreen
    themeBtn_ = new QPushButton(QStringLiteral("纸谱"), bar);
    themeBtn_->setToolTip(QStringLiteral("切换深色典雅 / 浅色精装纸谱主题 (Ctrl+T)"));
    themeBtn_->setCursor(Qt::PointingHandCursor);
    connect(themeBtn_, &QPushButton::clicked, this, [this]() {
        applyTheme(theme_ == UiTheme::ObsidianDark ? UiTheme::ArchivalLight : UiTheme::ObsidianDark);
    });
    hbox->addWidget(themeBtn_);

    fullscreenBtn_ = new QPushButton(QStringLiteral("全屏"), bar);
    fullscreenBtn_->setToolTip(QStringLiteral("全屏专注模式 (F11)"));
    fullscreenBtn_->setCursor(Qt::PointingHandCursor);
    connect(fullscreenBtn_, &QPushButton::clicked, this, &PianoMainWindow::toggleFullscreenMode);
    hbox->addWidget(fullscreenBtn_);

    return bar;
}

QWidget* PianoMainWindow::buildFreePlayPage() {
    auto* page = new QWidget(this);
    auto* hbox = new QHBoxLayout(page);
    hbox->setContentsMargins(18, 16, 18, 8);
    hbox->setSpacing(16);

    // Left 72%: Grand Staff
    staffWidget_ = new GrandStaffWidget(page);
    hbox->addWidget(staffWidget_, 72);

    // Right 28%: Elegant 3-card Inspector Rail
    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(12);

    // Card 1: Live Chord Recognition
    auto* chordCard = new QFrame(page);
    chordCard->setProperty("card", true);
    auto* chordLay = new QVBoxLayout(chordCard);
    chordLay->setContentsMargins(16, 12, 16, 12);
    chordLay->setSpacing(4);

    auto* chordHdr = new QLabel(QStringLiteral("实时和弦 / 音符识别"), chordCard);
    chordHdr->setProperty("sectionTitle", true);
    chordSymbolLbl_ = new QLabel(QStringLiteral("—"), chordCard);
    chordSymbolLbl_->setObjectName("ChordSymbol");
    chordSymbolLbl_->setAlignment(Qt::AlignCenter);

    chordChineseLbl_ = new QLabel(QStringLiteral("按下琴键自动识别"), chordCard);
    chordChineseLbl_->setObjectName("ChordChinese");
    chordChineseLbl_->setAlignment(Qt::AlignCenter);

    chordNotesLbl_ = new QLabel(QStringLiteral(" "), chordCard);
    chordNotesLbl_->setProperty("muted", true);
    chordNotesLbl_->setAlignment(Qt::AlignCenter);

    chordLay->addWidget(chordHdr);
    chordLay->addWidget(chordSymbolLbl_, 1);
    chordLay->addWidget(chordChineseLbl_);
    chordLay->addWidget(chordNotesLbl_);
    rightCol->addWidget(chordCard, 36);

    // Card 2: Scale Highlight Helper
    auto* scaleCard = new QFrame(page);
    scaleCard->setProperty("card", true);
    auto* scaleLay = new QVBoxLayout(scaleCard);
    scaleLay->setContentsMargins(16, 12, 16, 12);
    scaleLay->setSpacing(8);

    auto* scaleHdr = new QLabel(QStringLiteral("音阶辅助高亮（防按错黑键）"), scaleCard);
    scaleHdr->setProperty("sectionTitle", true);
    scaleLay->addWidget(scaleHdr);

    auto* grid = new QGridLayout();
    grid->setSpacing(6);
    const auto& presets = MusicTheory::getScalePresets();
    int maxShow = std::min<int>(static_cast<int>(presets.size()), 12);
    for (int i = 0; i < maxShow; ++i) {
        auto* chip = new QPushButton(QString::fromStdWString(presets[i].shortName), scaleCard);
        chip->setProperty("chip", true);
        chip->setProperty("active", i == 0);
        chip->setCursor(Qt::PointingHandCursor);
        connect(chip, &QPushButton::clicked, this, [this, i]() {
            selectScaleHelper(i, true);
        });
        scaleChips_.push_back(chip);
        grid->addWidget(chip, i / 4, i % 4);
    }
    scaleLay->addLayout(grid);
    rightCol->addWidget(scaleCard, 34);

    // Card 3: Dynamics, Pedal & ElaToggleSwitch Display Controls
    auto* dynCard = new QFrame(page);
    dynCard->setProperty("card", true);
    auto* dynLay = new QVBoxLayout(dynCard);
    dynLay->setContentsMargins(16, 12, 16, 12);
    dynLay->setSpacing(8);

    auto* dynTop = new QHBoxLayout();
    auto* dynHdr = new QLabel(QStringLiteral("双手力度均衡"), dynCard);
    dynHdr->setProperty("sectionTitle", true);
    auto* statsMiniBtn = new QPushButton(QStringLiteral("成长报告"), dynCard);
    statsMiniBtn->setProperty("chip", true);
    statsMiniBtn->setFocusPolicy(Qt::NoFocus);
    statsMiniBtn->setCursor(Qt::PointingHandCursor);
    statsMiniBtn->setToolTip(QStringLiteral("查看最近 7 天练琴统计、三册课程进度与 88 键错音热力图"));
    connect(statsMiniBtn, &QPushButton::clicked, this, &PianoMainWindow::openPracticeStats);
    pedalLampLbl_ = new QLabel(QStringLiteral("踏板 Ped"), dynCard);
    pedalLampLbl_->setProperty("muted", true);
    dynTop->addWidget(dynHdr);
    dynTop->addSpacing(6);
    dynTop->addWidget(statsMiniBtn);
    dynTop->addStretch();
    dynTop->addWidget(pedalLampLbl_);
    dynLay->addLayout(dynTop);

    leftMeter_  = new VelocityMeterWidget(QStringLiteral("左手力度"), true, dynCard);
    rightMeter_ = new VelocityMeterWidget(QStringLiteral("右手力度"), false, dynCard);
    dynLay->addWidget(leftMeter_);
    dynLay->addWidget(rightMeter_);

    // Sleek ToggleSwitch row: Note Labels | Solfege | Piano Animations
    auto* swRow = new QHBoxLayout();
    swRow->setSpacing(10);

    auto addSwitch = [&](const QString& text, bool initVal, ToggleSwitch*& outSw) {
        auto* pair = new QHBoxLayout();
        pair->setSpacing(5);
        auto* lbl = new QLabel(text, dynCard);
        lbl->setProperty("muted", true);
        outSw = new ToggleSwitch(dynCard);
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
        showNotice(on ? QStringLiteral("钢琴动效已开启") : QStringLiteral("钢琴动效已关闭（纯净专注模式）"));
    });

    dynLay->addLayout(swRow);
    rightCol->addWidget(dynCard, 30);

    hbox->addLayout(rightCol, 28);
    return page;
}

QWidget* PianoMainWindow::buildPlaceholderPage(const QString& title, const QString& desc) {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(28, 24, 28, 16);

    auto* card = new QFrame(page);
    card->setProperty("card", true);
    auto* inner = new QVBoxLayout(card);
    inner->setAlignment(Qt::AlignCenter);
    inner->setSpacing(14);

    auto* t = new QLabel(title, card);
    t->setStyleSheet("font-size: 20px; font-weight: 700;");
    t->setAlignment(Qt::AlignCenter);

    auto* d = new QLabel(desc, card);
    d->setProperty("muted", true);
    d->setWordWrap(true);
    d->setAlignment(Qt::AlignCenter);
    d->setMaximumWidth(640);

    inner->addWidget(t);
    inner->addWidget(d);
    lay->addWidget(card);
    return page;
}

void PianoMainWindow::applyWindowsTitleBarTheme(UiTheme theme) {
    HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) return;
    BOOL useDark = (theme == UiTheme::ObsidianDark) ? TRUE : FALSE;
    constexpr DWORD kDwmUseImmersiveDarkMode = 20;
    DwmSetWindowAttribute(hwnd, kDwmUseImmersiveDarkMode, &useDark, sizeof(useDark));

    const auto pal = getPalette(theme);
    COLORREF captionCol = RGB(pal.bgSurface.red(), pal.bgSurface.green(), pal.bgSurface.blue());
    constexpr DWORD kDwmCaptionColor = 35;
    DwmSetWindowAttribute(hwnd, kDwmCaptionColor, &captionCol, sizeof(captionCol));
}

void PianoMainWindow::applyTheme(UiTheme theme) {
    theme_ = theme;
    setStyleSheet(buildGlobalStyleSheet(theme));
    applyWindowsTitleBarTheme(theme);

    if (staffWidget_)      staffWidget_->setTheme(theme);
    if (sightReadingPage_) sightReadingPage_->setTheme(theme);
    if (waterfallPage_)    waterfallPage_->setTheme(theme);
    if (theoryGuidePage_)  theoryGuidePage_->setTheme(theme);
    if (pianoWidget_)      pianoWidget_->setTheme(theme);
    if (leftMeter_)        leftMeter_->setTheme(theme);
    if (rightMeter_)       rightMeter_->setTheme(theme);
    if (labelsSwitch_)     labelsSwitch_->setTheme(theme);
    if (solfegeSwitch_)    solfegeSwitch_->setTheme(theme);
    if (animSwitch_)       animSwitch_->setTheme(theme);
    if (themeBtn_)         themeBtn_->setText(theme == UiTheme::ObsidianDark ? QStringLiteral("纸谱") : QStringLiteral("深色"));
}

void PianoMainWindow::switchTab(int index) {
    stopDemoNotes();
    if (sightReadingPage_ && index != 1) {
        sightReadingPage_->setActivePage(false);
    }
    if (waterfallPage_ && index != 2) {
        waterfallPage_->setActivePage(false);
    }
    if (pianoWidget_) {
        pianoWidget_->setHintNotes({});
    }

    activeTab_ = index;
    stageStack_->setCurrentIndex(index);

    if (sightReadingPage_ && index == 1) {
        sightReadingPage_->setActivePage(true);
    }
    if (waterfallPage_ && index == 2) {
        waterfallPage_->setActivePage(true);
    }
    for (int i = 0; i < 4; ++i) {
        navBtns_[i]->setProperty("active", i == index);
        navBtns_[i]->style()->unpolish(navBtns_[i]);
        navBtns_[i]->style()->polish(navBtns_[i]);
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
        showNotice(QStringLiteral("音阶辅助: ") + QString::fromStdWString(ps[scaleIndex].name));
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
        fullscreenBtn_->setText(QStringLiteral("全屏"));
    } else {
        showFullScreen();
        fullscreenBtn_->setText(QStringLiteral("退出全屏"));
    }
}

void PianoMainWindow::showNotice(const QString& msg, bool isWarning) {
    if (toastBanner_) {
        toastBanner_->showMessage(msg, isWarning, theme_, isWarning ? 2800 : 2200);
    }
}

void PianoMainWindow::updateTopStatusButtons() {
    auto metro = audio_.getMetronomeState();
    metroToggleBtn_->setText(metro.enabled ? QStringLiteral("节拍 开") : QStringLiteral("节拍"));
    metroToggleBtn_->setProperty("accent", metro.enabled);
    metroToggleBtn_->style()->unpolish(metroToggleBtn_);
    metroToggleBtn_->style()->polish(metroToggleBtn_);

    metroMenuBtn_->setText(QString("%1·%2/%3 ▾")
                               .arg(metro.bpm).arg(metro.beatsPerBar).arg(metro.beatUnit));

    bool isRec = recorder_.isRecording();
    recBtn_->setText(isRec ? (QStringLiteral("■ ") + formatMMSS(recorder_.recordingElapsedSec()))
                           : (recorder_.hasRecording() ? QStringLiteral("● 重录") : QStringLiteral("● 录音")));
    recBtn_->setProperty("danger", isRec);
    recBtn_->style()->unpolish(recBtn_);
    recBtn_->style()->polish(recBtn_);

    bool isPlay = recorder_.isPlaying();
    playRecBtn_->setText(isPlay ? QStringLiteral("■ 停播") : QStringLiteral("▶ 回放"));
    playRecBtn_->setProperty("accent", isPlay);
    playRecBtn_->style()->unpolish(playRecBtn_);
    playRecBtn_->style()->polish(playRecBtn_);

    SoundSourceMode srcMode = audio_.soundSourceMode();
    QString srcStr = QStringLiteral("电脑SF2");
    if (srcMode == SoundSourceMode::PianoUsbAudio && audio_.isRolandCaptureRunning()) {
        srcStr = QStringLiteral("电钢原声");
    } else if (srcMode == SoundSourceMode::PianoDirectMonitor) {
        srcStr = QStringLiteral("直插钢琴");
    }
    QString latStr = audio_.isRunning() ? QString("%1ms").arg(audio_.latencyMs(), 0, 'f', 1) : QStringLiteral("离线");
    QString fullDev = QString::fromStdWString(audio_.currentDeviceName());
    QString devStr = truncateQ(fullDev, 22);
    audioStatusBtn_->setText(QString("%1 · %2 · %3 ▾").arg(srcStr, devStr, latStr));
    audioStatusBtn_->setToolTip(QStringLiteral("音源：%1\n输出设备：%2\n缓冲延迟：%3\n点击打开完整音频与驱动设置")
                                    .arg(srcStr, fullDev, latStr));
}

void PianoMainWindow::onUiTick() {
    double now = MidiInputManager::nowSeconds();
    float dt = static_cast<float>(std::clamp(now - lastTickSec_, 0.001, 0.05));
    lastTickSec_ = now;

    std::array<KeyVisualState, 128> keys{};
    bool sustain = false;
    float lAvg = 0.0f, rAvg = 0.0f;
    midi_.getKeyStates(keys, sustain, lAvg, rAvg);

    auto metro = audio_.getMetronomeState();
    staffWidget_->updateLiveState(keys, metro, dt);
    pianoWidget_->updateLiveState(keys, dt, sustain);
    if (sightReadingPage_) {
        sightReadingPage_->onKeyStatesUpdated(keys, dt);
    }
    if (waterfallPage_) {
        waterfallPage_->onKeyStatesUpdated(keys, dt, sustain);
    }
    if (theoryGuidePage_) {
        theoryGuidePage_->tick(dt);
    }
    bool anyNewUserKey = false;
    for (int m = 21; m <= 108; ++m) {
        bool isDown = keys[m].pressed && !keys[m].fromPlayback;
        if (isDown && !prevTheoryPressed_[m]) {
            anyNewUserKey = true;
            totalNotesPlayed_++;
            if (theoryGuidePage_) theoryGuidePage_->onLiveNoteVelocity(m, keys[m].velocity);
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

    // Update velocity meters & pedal lamp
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
    leftMeter_->updateLevel(maxL, dt);
    rightMeter_->updateLevel(maxR, dt);

    const auto pal = getPalette(theme_);
    pedalLampLbl_->setText(sustain ? QStringLiteral("踏板 Ped ●") : QStringLiteral("踏板 Ped"));
    pedalLampLbl_->setStyleSheet(sustain
        ? QString("color:%1; font-weight:700;").arg(pal.accentBrass.name())
        : QString("color:%1;").arg(pal.textMuted.name()));

    // Update Live Chord Card
    bool preferFlats = MusicTheory::getScalePresets()[selectedScaleIndex_].preferFlats;
    ChordResult chord = MusicTheory::detectChord(activeNotes, preferFlats);
    if (chord.valid) {
        QString sym = QString::fromStdWString(chord.symbol);
        if (sym != lastChordSym_) {
            lastChordSym_ = sym;
            chordSymbolLbl_->setText(sym);
            chordChineseLbl_->setText(QString::fromStdWString(chord.chineseName));
            chordNotesLbl_->setText(QStringLiteral("组成音: ") + QString::fromStdWString(chord.noteList));
        }
    } else if (!lastChordSym_.isEmpty()) {
        lastChordSym_.clear();
        chordSymbolLbl_->setText(QStringLiteral("—"));
        chordChineseLbl_->setText(QStringLiteral("按下琴键自动识别"));
        chordNotesLbl_->setText(QStringLiteral(" "));
    }

    if (recorder_.isRecording() || recorder_.isPlaying()) {
        updateTopStatusButtons();
    }

    // Lightweight USB-MIDI hot-plug polling (~every 1.0s, <2s recovery SLA) + retired SF2 reclamation
    if (now - lastHotplugCheckSec_ >= 1.0) {
        lastHotplugCheckSec_ = now;
        synth_.reclaimRetiredBanks();
        MidiHotplugEvent hp = midi_.pollHotplug();
        if (hp == MidiHotplugEvent::Connected) {
            showNotice(QStringLiteral("已自动连接 MIDI 键盘: ") +
                       QString::fromStdWString(midi_.currentDeviceName()));
            if (audio_.soundSourceMode() == SoundSourceMode::PianoUsbAudio && !audio_.isRolandCaptureRunning()) {
                audio_.setSoundSourceMode(SoundSourceMode::PianoUsbAudio);
            }
            updateTopStatusButtons();
        } else if (hp == MidiHotplugEvent::Disconnected) {
            showNotice(QStringLiteral("MIDI 键盘已断开，重新接通电源或插线后将自动重连"), true);
            updateTopStatusButtons();
        }
    }
}

} // namespace piano::qtui
