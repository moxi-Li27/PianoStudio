#include "main_window.h"
#include "audio_settings_dialog.h"
#include "practice_stats_dialog.h"
#include "recordings_dialog.h"
#include "score_import_dialog.h"

#include "ElaMessageBar.h"
#include "ElaTheme.h"
#include "ElaToggleSwitch.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace piano::qtui {

// ============================================================================
// Pro Audio Velocity Balance Meter with Smooth Decay & Peak Hold Needle
// ============================================================================
class VelocityMeterWidget : public QWidget {
public:
    VelocityMeterWidget(const QString& label, bool isLeft, QWidget* parent = nullptr)
        : QWidget(parent), label_(label), isLeft_(isLeft) {
        setFixedHeight(20);
    }

    void setTheme(UiTheme t) { theme_ = t; update(); }
    void updateLevel(float target01, float dt) {
        if (target01 > level_) {
            level_ += (target01 - level_) * (1.0f - std::exp(-dt * 28.0f));
        } else {
            level_ *= std::exp(-dt * 3.8f);
            if (level_ < 0.003f) level_ = 0.0f;
        }
        if (level_ >= peak_) {
            peak_ = level_;
            holdSec_ = 0.65f;
        } else if (holdSec_ > 0.0f) {
            holdSec_ -= dt;
        } else {
            peak_ *= std::exp(-dt * 2.8f);
            if (peak_ < 0.004f) peak_ = 0.0f;
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = getPalette(theme_);
        QColor barCol = isLeft_ ? pal.handLeft : pal.handRight;

        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(barCol);
        p.drawText(QRectF(0, 0, 52, height()), Qt::AlignLeft | Qt::AlignVCenter, label_);

        QRectF track(56, 5, std::max(20, width() - 60), height() - 10);
        p.setPen(QPen(pal.borderHairline, 0.8));
        p.setBrush(pal.bgControl);
        p.drawRoundedRect(track, 4, 4);

        if (level_ > 0.005f) {
            QRectF fill(track.left(), track.top(), track.width() * std::clamp(level_, 0.0f, 1.0f), track.height());
            p.setPen(Qt::NoPen);
            p.setBrush(barCol);
            p.drawRoundedRect(fill, 4, 4);
        }
        if (peak_ > 0.02f) {
            double px = track.left() + track.width() * std::clamp(peak_, 0.0f, 1.0f);
            p.setPen(Qt::NoPen);
            p.setBrush(pal.textPrimary);
            p.drawRect(QRectF(px - 1.2, track.top() - 1, 2.4, track.height() + 2));
        }
    }

private:
    QString label_;
    bool isLeft_ = true;
    UiTheme theme_ = UiTheme::ObsidianDark;
    float level_ = 0.0f;
    float peak_ = 0.0f;
    float holdSec_ = 0.0f;
};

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

    // Sleek ElaToggleSwitch row: Note Labels | Solfege | Piano Animations
    auto* swRow = new QHBoxLayout();
    swRow->setSpacing(10);

    auto addSwitch = [&](const QString& text, bool initVal, ElaToggleSwitch*& outSw) {
        auto* pair = new QHBoxLayout();
        pair->setSpacing(5);
        auto* lbl = new QLabel(text, dynCard);
        lbl->setProperty("muted", true);
        outSw = new ElaToggleSwitch(dynCard);
        outSw->setIsToggled(initVal);
        pair->addWidget(lbl);
        pair->addWidget(outSw);
        swRow->addLayout(pair);
    };

    addSwitch(QStringLiteral("音名"), showNoteLabels_, labelsSwitch_);
    addSwitch(QStringLiteral("唱名"), showSolfege_, solfegeSwitch_);
    addSwitch(QStringLiteral("动效"), animationsEnabled_, animSwitch_);

    connect(labelsSwitch_, &ElaToggleSwitch::toggled, this, [this](bool on) {
        showNoteLabels_ = on;
        staffWidget_->setShowNoteLabels(on);
        pianoWidget_->setShowNoteLabels(on);
    });
    connect(solfegeSwitch_, &ElaToggleSwitch::toggled, this, [this](bool on) {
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
    connect(animSwitch_, &ElaToggleSwitch::toggled, this, [this](bool on) {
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

void PianoMainWindow::syncElaThemeColors(UiTheme theme) {
    const auto pal = getPalette(theme);
    auto mode = (theme == UiTheme::ObsidianDark) ? ElaThemeType::Dark : ElaThemeType::Light;

    eTheme->setThemeColor(mode, ElaThemeType::WindowBase, pal.bgCanvas);
    eTheme->setThemeColor(mode, ElaThemeType::PopupBase, pal.bgElevated);
    eTheme->setThemeColor(mode, ElaThemeType::BasicBase, pal.bgControl);
    eTheme->setThemeColor(mode, ElaThemeType::BasicHover, pal.bgControlHover);
    eTheme->setThemeColor(mode, ElaThemeType::BasicText, pal.textPrimary);
    eTheme->setThemeColor(mode, ElaThemeType::BasicTextNoFocus, pal.textSecondary);
    eTheme->setThemeColor(mode, ElaThemeType::BasicBorder, pal.borderHairline);
    eTheme->setThemeColor(mode, ElaThemeType::PrimaryNormal, pal.accentBrass);
    eTheme->setThemeColor(mode, ElaThemeType::PrimaryHover, pal.accentBrass.lighter(110));
    eTheme->setThemeColor(mode, ElaThemeType::PrimaryPress, pal.accentBrass.darker(110));
    eTheme->setThemeMode(mode);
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
    syncElaThemeColors(theme);
    setStyleSheet(buildGlobalStyleSheet(theme));
    applyWindowsTitleBarTheme(theme);

    if (staffWidget_)      staffWidget_->setTheme(theme);
    if (sightReadingPage_) sightReadingPage_->setTheme(theme);
    if (waterfallPage_)    waterfallPage_->setTheme(theme);
    if (theoryGuidePage_)  theoryGuidePage_->setTheme(theme);
    if (pianoWidget_)      pianoWidget_->setTheme(theme);
    if (leftMeter_)        leftMeter_->setTheme(theme);
    if (rightMeter_)       rightMeter_->setTheme(theme);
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

void PianoMainWindow::showMetronomeMenu(const QPoint& globalPos) {
    auto st = audio_.getMetronomeState();
    QMenu root(this);

    static const int kTempos[] = {
        40, 44, 48, 52, 56, 60, 63, 66, 69, 72, 76, 80, 84, 88, 92, 96, 100,
        104, 108, 112, 116, 120, 126, 132, 138, 144, 152, 160, 168, 176, 184, 192, 200, 208
    };
    static const std::pair<int, int> kSigs[] = {
        {1,1}, {2,2}, {2,4}, {3,4}, {4,4}, {5,4}, {8,4},
        {3,8}, {6,8}, {7,8}, {8,8}, {9,8}, {12,8}
    };
    static const float kVolDbs[] = {
        -100.0f, -35.0f, -30.0f, -25.0f, -20.0f, -15.0f, -10.0f, -7.0f, -5.0f,
        -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 7.0f, 10.0f, 15.0f, 20.0f
    };
    static const QString kSounds[5] = {
        QStringLiteral("真实原木 (Realistic)"),
        QStringLiteral("鼓棒 (Drumsticks)"),
        QStringLiteral("机械 (Mechanical)"),
        QStringLiteral("木鱼 (Woodblock)"),
        QStringLiteral("电子 (Electronic)")
    };

    auto* tempoMenu = root.addMenu(QStringLiteral("速度"));
    for (int bpm : kTempos) {
        QAction* act = tempoMenu->addAction(QString("%1 bpm").arg(bpm));
        act->setCheckable(true);
        act->setChecked(st.bpm == bpm);
        connect(act, &QAction::triggered, this, [this, bpm]() {
            audio_.setMetronomeBpm(bpm);
            updateTopStatusButtons();
        });
    }
    tempoMenu->addSeparator();
    QAction* customAct = tempoMenu->addAction(QStringLiteral("自定义…"));
    connect(customAct, &QAction::triggered, this, [this, st]() {
        bool ok = false;
        int val = QInputDialog::getInt(this, QStringLiteral("自定义速度"),
                                       QStringLiteral("输入速度 (20–300 BPM):"),
                                       st.bpm, 20, 300, 1, &ok);
        if (ok) {
            audio_.setMetronomeBpm(val);
            updateTopStatusButtons();
        }
    });

    auto* sigMenu = root.addMenu(QStringLiteral("拍号"));
    for (auto sig : kSigs) {
        QAction* act = sigMenu->addAction(QString("%1/%2").arg(sig.first).arg(sig.second));
        act->setCheckable(true);
        act->setChecked(st.beatsPerBar == sig.first && st.beatUnit == sig.second);
        connect(act, &QAction::triggered, this, [this, sig]() {
            audio_.setMetronomeTimeSig(sig.first, sig.second);
            updateTopStatusButtons();
        });
    }

    auto* volMenu = root.addMenu(QStringLiteral("音量"));
    for (size_t i = 0; i < std::size(kVolDbs); ++i) {
        float db = kVolDbs[i];
        QString label = (i == 0) ? QStringLiteral("静音")
                                 : QString("%1%2 dB").arg(db >= 0 ? "+" : "").arg(static_cast<int>(db));
        QAction* act = volMenu->addAction(label);
        act->setCheckable(true);
        act->setChecked(i == 0 ? (st.volumeDb <= -99.0f) : (std::fabs(st.volumeDb - db) < 0.25f));
        connect(act, &QAction::triggered, this, [this, db]() {
            audio_.setMetronomeVolumeDb(db);
        });
    }

    auto* sndMenu = root.addMenu(QStringLiteral("音色"));
    for (int i = 0; i < 5; ++i) {
        QAction* act = sndMenu->addAction(kSounds[i]);
        act->setCheckable(true);
        act->setChecked(static_cast<int>(st.sound) == i);
        connect(act, &QAction::triggered, this, [this, i]() {
            audio_.setMetronomeSound(static_cast<MetronomeSound>(i));
        });
    }

    QAction* accAct = root.addAction(QStringLiteral("首拍重音"));
    accAct->setCheckable(true);
    accAct->setChecked(st.accentFirst);
    connect(accAct, &QAction::triggered, this, [this](bool checked) {
        audio_.setMetronomeAccent(checked);
    });

    root.exec(globalPos);
}

void PianoMainWindow::openQuickScoreImport() {
    if (waterfallPage_) waterfallPage_->pauseAndRelease();
    ScoreImportDialog dlg(songLibrary_, theme_, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.firstImportedFilePath().isEmpty()) {
        if (waterfallPage_ && waterfallPage_->importExternalScoreFile(dlg.firstImportedFilePath())) {
            switchTab(2);
            if (dlg.importedCount() > 1) {
                showNotice(QStringLiteral("已成功导入 %1 首曲谱至「我的教材」书架！").arg(dlg.importedCount()));
            }
        }
    }
}

void PianoMainWindow::openRecordingsLibrary() {
    auto metro = audio_.getMetronomeState();
    RecordingsDialog dlg(recorder_, songLibrary_, recordingsDirPath(), metro.bpm, theme_, this);
    connect(&dlg, &RecordingsDialog::playCurrentTakeRequested, this, [this]() {
        if (!recorder_.startPlayback()) {
            showNotice(QStringLiteral("当前没有可回放的录音"), true);
        }
        updateTopStatusButtons();
    });
    connect(&dlg, &RecordingsDialog::saveCurrentTakeRequested, this, &PianoMainWindow::saveRecordingDialog);
    connect(&dlg, &RecordingsDialog::reviewCurrentTakeRequested, this, &PianoMainWindow::reviewCurrentRecording);
    connect(&dlg, &RecordingsDialog::playSavedFileRequested, this, &PianoMainWindow::playSavedRecordingFile);
    connect(&dlg, &RecordingsDialog::reviewSavedFileRequested, this, [this](const QString& path) {
        if (waterfallPage_ && waterfallPage_->importExternalScoreFile(path)) {
            waterfallPage_->toggleViewShortcut(); // ensure easy visual check
            switchTab(2);
            showNotice(QStringLiteral("已将历史录音载入复盘视图（可自由切换瀑布流/整曲五线谱）"));
        }
    });
    dlg.exec();
}

void PianoMainWindow::openPracticeStats() {
    PracticeStatsSnapshot snap{};
    snap.todaySec = todayPracticeSec_;
    snap.streakDays = practiceStreakDays_;
    snap.totalNotes = totalNotesPlayed_;
    snap.noteErrors = noteErrorCounts_;

    QDate today = QDate::currentDate();
    QString todayIso = today.toString(Qt::ISODate);
    dailyHistorySec_[todayIso] = todayPracticeSec_;

    snap.last7Days.reserve(7);
    for (int d = 6; d >= 0; --d) {
        QDate dt = today.addDays(-d);
        QString iso = dt.toString(Qt::ISODate);
        double sec = dailyHistorySec_.count(iso) ? dailyHistorySec_[iso] : 0.0;
        snap.last7Days.push_back({ dt.toString("MM/dd"), sec / 60.0 });
    }

    PracticeStatsDialog dlg(snap, songLibrary_, theme_, this);
    connect(&dlg, &PracticeStatsDialog::resetMistakesRequested, this, [this]() {
        noteErrorCounts_.fill(0);
        saveUserSettings();
        showNotice(QStringLiteral("已清空 88 键错音热力图统计"));
    });
    dlg.exec();
}

void PianoMainWindow::reviewCurrentRecording() {
    auto evs = recorder_.getEventsCopy();
    if (evs.empty()) {
        showNotice(QStringLiteral("暂无录音内容可复盘"), true);
        return;
    }
    auto metro = audio_.getMetronomeState();
    int bpm = std::clamp(metro.bpm, 40, 220);
    double beatsPerSec = bpm / 60.0;

    SongData s{};
    s.id = "rec_latest_take";
    s.title = L"刚才的演奏录音（复盘）";
    s.bookTitle = L"我的录音复盘";
    s.lessonTip = L"【录音复盘】按录制时速度自动转为五线谱与瀑布流，可直接查看双手对齐、音高与节奏精准度。";
    s.bookIndex = 3;
    s.defaultBpm = bpm;
    s.beatsPerBar = metro.beatsPerBar;
    s.beatUnit = metro.beatUnit;

    struct ActiveN { bool on = false; double startSec = 0.0; int vel = 86; };
    ActiveN active[128]{};
    double firstNoteSec = -1.0;

    for (const auto& ev : evs) {
        uint8_t type = ev.status & 0xF0;
        if (type == 0x90 && ev.data2 > 0 && ev.data1 >= 21 && ev.data1 <= 108) {
            if (firstNoteSec < 0.0) firstNoteSec = ev.timeSec;
            if (active[ev.data1].on) {
                double sb = std::max(0.0, (active[ev.data1].startSec - firstNoteSec) * beatsPerSec);
                double db = std::max(0.15, (ev.timeSec - active[ev.data1].startSec) * beatsPerSec);
                s.notes.push_back({ ev.data1, active[ev.data1].vel, sb, db, ev.data1 < 60 ? 1 : 0, 0 });
            }
            active[ev.data1] = { true, ev.timeSec, ev.data2 };
        } else if ((type == 0x80 || (type == 0x90 && ev.data2 == 0)) && ev.data1 >= 21 && ev.data1 <= 108) {
            if (active[ev.data1].on && firstNoteSec >= 0.0) {
                double sb = std::max(0.0, (active[ev.data1].startSec - firstNoteSec) * beatsPerSec);
                double db = std::max(0.15, (ev.timeSec - active[ev.data1].startSec) * beatsPerSec);
                s.notes.push_back({ ev.data1, active[ev.data1].vel, sb, db, ev.data1 < 60 ? 1 : 0, 0 });
                active[ev.data1].on = false;
            }
        }
    }
    if (s.notes.empty()) {
        showNotice(QStringLiteral("录音中未检测到有效钢琴音符"), true);
        return;
    }
    std::sort(s.notes.begin(), s.notes.end(), [](const SongNote& a, const SongNote& b) {
        return a.startBeat < b.startBeat;
    });
    double maxEnd = 4.0;
    for (const auto& n : s.notes) maxEnd = std::max(maxEnd, n.startBeat + n.durationBeat);
    double barBeats = static_cast<double>(s.beatsPerBar) * (4.0 / std::max(1, s.beatUnit));
    s.totalBeats = std::ceil(maxEnd / barBeats) * barBeats;

    if (waterfallPage_) {
        waterfallPage_->loadCustomSong(s, true);
        switchTab(2);
        showNotice(QStringLiteral("已将刚才的录音转为整曲五线谱复盘！"));
    }
}

void PianoMainWindow::playSavedRecordingFile(const QString& midiPath) {
    SongData s{};
    std::wstring err;
    if (!songLibrary_.loadExternalMidi(midiPath.toStdWString(), s, err)) {
        showNotice(QStringLiteral("读取录音失败: ") + QString::fromStdWString(err), true);
        return;
    }
    double secPerBeat = 60.0 / std::max(30, s.defaultBpm);
    std::vector<RecordedMidiEvent> evs;
    evs.reserve(s.notes.size() * 2);
    for (const auto& n : s.notes) {
        evs.push_back({ n.startBeat * secPerBeat, 0x90, static_cast<uint8_t>(n.midiNote), static_cast<uint8_t>(n.velocity) });
        evs.push_back({ (n.startBeat + n.durationBeat) * secPerBeat, 0x80, static_cast<uint8_t>(n.midiNote), 0 });
    }
    std::sort(evs.begin(), evs.end(), [](const RecordedMidiEvent& a, const RecordedMidiEvent& b) {
        return a.timeSec < b.timeSec;
    });
    recorder_.loadEvents(std::move(evs));
    recorder_.startPlayback();
    updateTopStatusButtons();
    showNotice(QStringLiteral("正在回放历史录音: ") + QFileInfo(midiPath).fileName());
}

void PianoMainWindow::openAudioSettings() {
    AudioSettingsDialog dlg(audio_, synth_, midi_, theme_, this);
    connect(&dlg, &AudioSettingsDialog::soundFontRequested, this, &PianoMainWindow::openSoundFontDialog);
    connect(&dlg, &AudioSettingsDialog::settingsChanged, this, [this](const QString& msg) {
        showNotice(msg);
        updateTopStatusButtons();
        saveUserSettings();
    });
    dlg.exec();
    updateTopStatusButtons();
    saveUserSettings();
}

void PianoMainWindow::autoLoadSoundFont() {
    QString baseDir = QCoreApplication::applicationDirPath();
    // Search both adjacent soundfonts/ and parent d:\piano\soundfonts/
    QStringList dirs = { baseDir + "/soundfonts", QDir(baseDir + "/..").absoluteFilePath("soundfonts") };
    QDir().mkpath(baseDir + "/recordings");

    QFileInfo bestSf2;
    qint64 bestSize = 0;
    for (const auto& dPath : dirs) {
        QDir dir(dPath);
        if (!dir.exists()) continue;
        for (const QFileInfo& fi : dir.entryInfoList(QStringList{"*.sf2"}, QDir::Files)) {
            if (fi.size() > 100000 && fi.size() > bestSize) {
                bestSize = fi.size();
                bestSf2 = fi;
            }
        }
    }
    if (bestSf2.exists()) {
        std::wstring err;
        synth_.loadSoundFont(bestSf2.absoluteFilePath().toStdWString(), err);
    }
}

void PianoMainWindow::loadSoundFontFile(const QString& path) {
    std::wstring err;
    if (synth_.loadSoundFont(path.toStdWString(), err)) {
        showNotice(QStringLiteral("已加载音色库: ") + QString::fromStdWString(synth_.activeSoundName()));
        updateTopStatusButtons();
    } else {
        showNotice(QStringLiteral("加载音色库失败: ") + QString::fromStdWString(err), true);
    }
}

void PianoMainWindow::openSoundFontDialog() {
    QString initDir = QDir(QCoreApplication::applicationDirPath() + "/..").absoluteFilePath("soundfonts");
    QString file = QFileDialog::getOpenFileName(this, QStringLiteral("选择 SoundFont 2 (.sf2) 钢琴音色库"),
                                                initDir, QStringLiteral("SoundFont 2 (*.sf2)"));
    if (!file.isEmpty()) loadSoundFontFile(file);
}

void PianoMainWindow::saveRecordingDialog() {
    if (!recorder_.hasRecording()) {
        showNotice(QStringLiteral("请先点击「● 录音」弹奏一段再保存"), true);
        return;
    }
    QString recDir = recordingsDirPath();
    QDir().mkpath(recDir);
    QString defName = recDir + "/piano_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".mid";
    QString file = QFileDialog::getSaveFileName(this, QStringLiteral("保存录音为标准 MIDI 文件"),
                                                defName, QStringLiteral("标准 MIDI 文件 (*.mid)"));
    if (file.isEmpty()) return;
    std::wstring err;
    if (recorder_.saveToMidiFile(file.toStdWString(), err)) {
        showNotice(QStringLiteral("录音已保存: ") + QFileInfo(file).fileName());
    } else {
        showNotice(QStringLiteral("保存失败: ") + QString::fromStdWString(err), true);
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

int PianoMainWindow::mapQtKeyToCanonicalSlot(int qtKey) const {
    if (pcKeyLayout_ == PcKeyLayout::ThreeRow21) {
        switch (qtKey) {
            // Row 1 (Lower octave C..B)
            case Qt::Key_Z: return 0;  case Qt::Key_X: return 1;  case Qt::Key_C: return 2;
            case Qt::Key_V: return 3;  case Qt::Key_B: return 4;  case Qt::Key_N: return 5;  case Qt::Key_M: return 6;
            // Row 2 (Middle octave C4..B4)
            case Qt::Key_A: return 7;  case Qt::Key_S: return 8;  case Qt::Key_D: return 9;
            case Qt::Key_F: return 10; case Qt::Key_G: return 11; case Qt::Key_H: return 12; case Qt::Key_J: return 13;
            // Row 3 (Upper octave C5..B5)
            case Qt::Key_Q: return 14; case Qt::Key_W: return 15; case Qt::Key_E: return 16;
            case Qt::Key_R: return 17; case Qt::Key_T: return 18; case Qt::Key_Y: return 19; case Qt::Key_U: return 20;
            default: return -1;
        }
    }

    if (pcKeyLayout_ == PcKeyLayout::AutoPiano61) {
        switch (qtKey) {
            // 1..0 (with shifted symbols so Shift+number never gets stuck!)
            case Qt::Key_1: case Qt::Key_Exclam:     return 0;
            case Qt::Key_2: case Qt::Key_At:         return 1;
            case Qt::Key_3: case Qt::Key_NumberSign: return 2;
            case Qt::Key_4: case Qt::Key_Dollar:     return 3;
            case Qt::Key_5: case Qt::Key_Percent:    return 4;
            case Qt::Key_6: case Qt::Key_AsciiCircum:return 5;
            case Qt::Key_7: case Qt::Key_Ampersand:  return 6;
            case Qt::Key_8: case Qt::Key_Asterisk:   return 7;
            case Qt::Key_9: case Qt::Key_ParenLeft:  return 8;
            case Qt::Key_0: case Qt::Key_ParenRight: return 9;
            // Q..P
            case Qt::Key_Q: return 10; case Qt::Key_W: return 11; case Qt::Key_E: return 12;
            case Qt::Key_R: return 13; case Qt::Key_T: return 14; case Qt::Key_Y: return 15;
            case Qt::Key_U: return 16; case Qt::Key_I: return 17; case Qt::Key_O: return 18; case Qt::Key_P: return 19;
            // A..L
            case Qt::Key_A: return 20; case Qt::Key_S: return 21; case Qt::Key_D: return 22;
            case Qt::Key_F: return 23; case Qt::Key_G: return 24; case Qt::Key_H: return 25;
            case Qt::Key_J: return 26; case Qt::Key_K: return 27; case Qt::Key_L: return 28;
            // Z..M
            case Qt::Key_Z: return 29; case Qt::Key_X: return 30; case Qt::Key_C: return 31;
            case Qt::Key_V: return 32; case Qt::Key_B: return 33; case Qt::Key_N: return 34; case Qt::Key_M: return 35;
            default: return -1;
        }
    }

    // DawChromatic (29 chromatic keys)
    switch (qtKey) {
        case Qt::Key_Z: return 0;  case Qt::Key_S: return 1;  case Qt::Key_X: return 2;  case Qt::Key_D: return 3;
        case Qt::Key_C: return 4;  case Qt::Key_V: return 5;  case Qt::Key_G: return 6;  case Qt::Key_B: return 7;
        case Qt::Key_H: return 8;  case Qt::Key_N: return 9;  case Qt::Key_J: return 10; case Qt::Key_M: return 11;
        case Qt::Key_Q: return 12; case Qt::Key_2: case Qt::Key_At: return 13;
        case Qt::Key_W: return 14; case Qt::Key_3: case Qt::Key_NumberSign: return 15;
        case Qt::Key_E: return 16; case Qt::Key_R: return 17;
        case Qt::Key_5: case Qt::Key_Percent: return 18;
        case Qt::Key_T: return 19; case Qt::Key_6: case Qt::Key_AsciiCircum: return 20;
        case Qt::Key_Y: return 21; case Qt::Key_7: case Qt::Key_Ampersand: return 22;
        case Qt::Key_U: return 23; case Qt::Key_I: return 24;
        case Qt::Key_9: case Qt::Key_ParenLeft: return 25;
        case Qt::Key_O: return 26; case Qt::Key_0: case Qt::Key_ParenRight: return 27;
        case Qt::Key_P: return 28;
        default: return -1;
    }
}

int PianoMainWindow::slotToMidiNote(int slot, bool shiftHeld) const {
    if (pcKeyLayout_ == PcKeyLayout::ThreeRow21) {
        static const int kWhiteOffs[21] = {
            0, 2, 4, 5, 7, 9, 11,
            12, 14, 16, 17, 19, 21, 23,
            24, 26, 28, 29, 31, 33, 35
        };
        if (slot < 0 || slot >= 21) return -1;
        int midi = pcKeyBaseMidi_ + kWhiteOffs[slot];
        if (shiftHeld && MusicTheory::isBlackKey(midi + 1)) midi += 1;
        return std::clamp(midi, 21, 108);
    }

    if (pcKeyLayout_ == PcKeyLayout::AutoPiano61) {
        if (slot < 0 || slot >= 36) return -1;
        // 36 white keys C2 (36) .. C7 (96)
        static const int kWhiteMidi[36] = {
            36, 38, 40, 41, 43, 45, 47, 48, 50, 52, // 1..0 (C2..E3)
            53, 55, 57, 59, 60, 62, 64, 65, 67, 69, // Q..P (F3..A4, T=C4)
            71, 72, 74, 76, 77, 79, 81, 83, 84,     // A..L (B4..C6)
            86, 88, 89, 91, 93, 95, 96              // Z..M (D6..C7)
        };
        int midi = kWhiteMidi[slot];
        if (shiftHeld && midi < 96 && MusicTheory::isBlackKey(midi + 1)) midi += 1;
        return std::clamp(midi, 21, 108);
    }

    if (slot < 0 || slot >= 29) return -1;
    return std::clamp(pcKeyBaseMidi_ + slot, 21, 108);
}

void PianoMainWindow::releaseAllPcKeys() {
    bool sendHardwareMidi = (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected());
    for (const auto& kv : activePcKeys_) {
        int midiNote = kv.second;
        if (sendHardwareMidi) midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(midiNote), 0);
        midi_.injectNote(static_cast<uint8_t>(midiNote), 0, false);
    }
    activePcKeys_.clear();
    if (pcSustainHeld_) {
        pcSustainHeld_ = false;
        if (sendHardwareMidi) midi_.sendShortMidiOut(0xB0, 64, 0);
        midi_.injectControlChange(64, 0, false);
    }
}

void PianoMainWindow::showPcKeyMenu(const QPoint& globalPos) {
    QMenu menu(this);

    QAction* toggleAct = menu.addAction(pcKeyPlayEnabled_
        ? QStringLiteral("关闭电脑键盘弹琴（恢复 R / V 快捷键）")
        : QStringLiteral("开启电脑键盘弹琴"));
    QFont bf = toggleAct->font();
    bf.setBold(true);
    toggleAct->setFont(bf);
    connect(toggleAct, &QAction::triggered, this, [this]() {
        setPcKeyPlayEnabled(!pcKeyPlayEnabled_, true);
    });

    menu.addSeparator();

    struct LayoutOpt { PcKeyLayout id; QString text; };
    const LayoutOpt opts[3] = {
        { PcKeyLayout::ThreeRow21,   QStringLiteral("三排 21 键自然排（Z–M / A–J / Q–U · 推荐）") },
        { PcKeyLayout::AutoPiano61,  QStringLiteral("AutoPiano 标准 61 键（1–0 / Q–P / A–L / Z–M · 5 八度）") },
        { PcKeyLayout::DawChromatic, QStringLiteral("编曲 DAW 黑白仿真排（Z–M+SDGHJ / Q–P+23567）") }
    };
    for (const auto& o : opts) {
        QAction* act = menu.addAction(o.text);
        act->setCheckable(true);
        act->setChecked(pcKeyLayout_ == o.id);
        connect(act, &QAction::triggered, this, [this, o]() {
            setPcKeyLayout(o.id, true);
        });
    }

    menu.exec(globalPos);
}

void PianoMainWindow::setPcKeyLayout(PcKeyLayout layout, bool announce) {
    releaseAllPcKeys();
    pcKeyLayout_ = layout;
    if (!pcKeyPlayEnabled_) {
        setPcKeyPlayEnabled(true, false);
    }
    if (pianoWidget_) pianoWidget_->setPcKeyMap(pcKeyPlayEnabled_, pcKeyBaseMidi_, pcKeyLayout_);
    saveUserSettings();
    if (announce) {
        if (layout == PcKeyLayout::ThreeRow21) {
            int lowOct = (pcKeyBaseMidi_ / 12) - 1;
            showNotice(QStringLiteral("已切换「三排 21 键自然排」：Z–M / A–J / Q–U（C%1–B%2，Shift 黑键，Tab 延音，[ / ] 移八度）")
                           .arg(lowOct).arg(lowOct + 2));
        } else if (layout == PcKeyLayout::AutoPiano61) {
            showNotice(QStringLiteral("已切换「AutoPiano 标准 61 键」：1–0 / Q–P / A–L / Z–M（C2–C7，T=中央C，Shift 黑键，Tab 延音）"));
        } else {
            int lowOct = (pcKeyBaseMidi_ / 12) - 1;
            showNotice(QStringLiteral("已切换「编曲 DAW 黑白仿真排」：Z–M / Q–P（C%1–E%2，免 Shift 弹黑键，Shift 延音）")
                           .arg(lowOct).arg(lowOct + 2));
        }
    }
}

void PianoMainWindow::setPcKeyPlayEnabled(bool enabled, bool announce) {
    if (!enabled) releaseAllPcKeys();
    pcKeyPlayEnabled_ = enabled;
    if (pianoWidget_) pianoWidget_->setPcKeyMap(pcKeyPlayEnabled_, pcKeyBaseMidi_, pcKeyLayout_);
    if (pcKeyBtn_) {
        pcKeyBtn_->setText(pcKeyPlayEnabled_ ? QStringLiteral("键弹 开 ▾") : QStringLiteral("键弹 ▾"));
        pcKeyBtn_->setProperty("accent", pcKeyPlayEnabled_);
        pcKeyBtn_->style()->unpolish(pcKeyBtn_);
        pcKeyBtn_->style()->polish(pcKeyBtn_);
    }
    if (announce) {
        if (pcKeyPlayEnabled_) {
            setPcKeyLayout(pcKeyLayout_, true);
        } else {
            showNotice(QStringLiteral("电脑键盘弹琴已关闭（恢复课程页 R / V 快捷键）"));
        }
    }
}

void PianoMainWindow::showNotice(const QString& msg, bool isWarning) {
    if (isWarning) {
        ElaMessageBar::warning(ElaMessageBarType::TopRight, QStringLiteral("提示"), msg, 2800, this);
    } else {
        ElaMessageBar::success(ElaMessageBarType::TopRight, QStringLiteral("PianoStudio"), msg, 2200, this);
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

    // Lightweight USB-MIDI hot-plug polling (~every 1.8s, zero audio-thread overhead)
    if (now - lastHotplugCheckSec_ >= 1.8) {
        lastHotplugCheckSec_ = now;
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

bool PianoMainWindow::focusNextPrevChild(bool next) {
    if (pcKeyPlayEnabled_) return false; // Keep Tab available for sustain pedal!
    return QMainWindow::focusNextPrevChild(next);
}

void PianoMainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::ActivationChange && !isActiveWindow()) {
        releaseAllPcKeys();
    }
    QMainWindow::changeEvent(event);
}

void PianoMainWindow::keyPressEvent(QKeyEvent* event) {
    if (pcKeyPlayEnabled_ && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        int sustainKey = (pcKeyLayout_ == PcKeyLayout::DawChromatic) ? Qt::Key_Shift : Qt::Key_Tab;
        if (event->key() == sustainKey && !event->isAutoRepeat()) {
            pcSustainHeld_ = true;
            if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
                midi_.sendShortMidiOut(0xB0, 64, 127);
            }
            midi_.injectControlChange(64, 127, false);
            return;
        }
        if (pcKeyLayout_ != PcKeyLayout::AutoPiano61) {
            if (event->key() == Qt::Key_BracketLeft || event->key() == Qt::Key_Minus) {
                if (!event->isAutoRepeat() && pcKeyBaseMidi_ > 24) {
                    releaseAllPcKeys();
                    pcKeyBaseMidi_ -= 12;
                    if (pianoWidget_) pianoWidget_->setPcKeyMap(true, pcKeyBaseMidi_, pcKeyLayout_);
                    int lowOct = (pcKeyBaseMidi_ / 12) - 1;
                    showNotice(QStringLiteral("电脑键盘音域已降至 C%1 起").arg(lowOct));
                }
                return;
            }
            if (event->key() == Qt::Key_BracketRight || event->key() == Qt::Key_Equal) {
                int maxBase = (pcKeyLayout_ == PcKeyLayout::ThreeRow21) ? 60 : 72;
                if (!event->isAutoRepeat() && pcKeyBaseMidi_ < maxBase) {
                    releaseAllPcKeys();
                    pcKeyBaseMidi_ += 12;
                    if (pianoWidget_) pianoWidget_->setPcKeyMap(true, pcKeyBaseMidi_, pcKeyLayout_);
                    int lowOct = (pcKeyBaseMidi_ / 12) - 1;
                    showNotice(QStringLiteral("电脑键盘音域已升至 C%1 起").arg(lowOct));
                }
                return;
            }
        }
        int slot = mapQtKeyToCanonicalSlot(event->key());
        if (slot >= 0) {
            if (!event->isAutoRepeat() && activePcKeys_.find(slot) == activePcKeys_.end()) {
                bool shiftHeld = (event->modifiers() & Qt::ShiftModifier) != 0;
                int midiNote = slotToMidiNote(slot, shiftHeld);
                if (midiNote >= 21 && midiNote <= 108) {
                    activePcKeys_[slot] = midiNote;
                    if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
                        midi_.sendShortMidiOut(0x90, static_cast<uint8_t>(midiNote), 94);
                    }
                    midi_.injectNote(static_cast<uint8_t>(midiNote), 94, false);
                }
            }
            return;
        }
    }

    if (event->key() == Qt::Key_F11) {
        toggleFullscreenMode();
    } else if (event->key() == Qt::Key_Escape && isFullScreen()) {
        toggleFullscreenMode();
    } else if (event->key() == Qt::Key_PageDown && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->scrollSheetPages(1);
    } else if (event->key() == Qt::Key_PageUp && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->scrollSheetPages(-1);
    } else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->togglePlayShortcut();
    } else if (event->key() == Qt::Key_R && !(event->modifiers() & Qt::ControlModifier) && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->restartShortcut();
    } else if (event->key() == Qt::Key_V && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->toggleViewShortcut();
    } else if (event->key() == Qt::Key_Left && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->nudgeMeasures(-1);
    } else if (event->key() == Qt::Key_Right && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->nudgeMeasures(1);
    } else if (event->key() == Qt::Key_Space) {
        auto st = audio_.getMetronomeState();
        audio_.setMetronomeEnabled(!st.enabled);
        updateTopStatusButtons();
    } else if (event->modifiers() & Qt::ControlModifier) {
        if (event->key() == Qt::Key_T) {
            applyTheme(theme_ == UiTheme::ObsidianDark ? UiTheme::ArchivalLight : UiTheme::ObsidianDark);
        } else if (event->key() == Qt::Key_O) {
            openSoundFontDialog();
        } else if (event->key() == Qt::Key_R) {
            recBtn_->click();
        }
    } else {
        QMainWindow::keyPressEvent(event);
    }
}

void PianoMainWindow::keyReleaseEvent(QKeyEvent* event) {
    if (event->isAutoRepeat()) {
        QMainWindow::keyReleaseEvent(event);
        return;
    }
    int sustainKey = (pcKeyLayout_ == PcKeyLayout::DawChromatic) ? Qt::Key_Shift : Qt::Key_Tab;
    if (event->key() == sustainKey && pcSustainHeld_) {
        pcSustainHeld_ = false;
        if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
            midi_.sendShortMidiOut(0xB0, 64, 0);
        }
        midi_.injectControlChange(64, 0, false);
        return;
    }
    int slot = mapQtKeyToCanonicalSlot(event->key());
    if (slot >= 0) {
        auto it = activePcKeys_.find(slot);
        if (it != activePcKeys_.end()) {
            int midiNote = it->second;
            activePcKeys_.erase(it);
            if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
                midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(midiNote), 0);
            }
            midi_.injectNote(static_cast<uint8_t>(midiNote), 0, false);
            return;
        }
    }
    QMainWindow::keyReleaseEvent(event);
}

void PianoMainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void PianoMainWindow::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        QString local = url.toLocalFile();
        if (local.endsWith(".sf2", Qt::CaseInsensitive)) {
            loadSoundFontFile(local);
            break;
        } else if (local.endsWith(".mid", Qt::CaseInsensitive) ||
                   local.endsWith(".midi", Qt::CaseInsensitive) ||
                   local.endsWith(".musicxml", Qt::CaseInsensitive) ||
                   local.endsWith(".xml", Qt::CaseInsensitive) ||
                   local.endsWith(".mxl", Qt::CaseInsensitive)) {
            if (waterfallPage_ && waterfallPage_->importExternalScoreFile(local)) {
                switchTab(2);
            }
            break;
        }
    }
}

QString PianoMainWindow::settingsIniPath() const {
    QString baseDir = QCoreApplication::applicationDirPath();
    QString projectDir = QDir(baseDir + "/..").exists("soundfonts") ? QDir(baseDir + "/..").absolutePath() : baseDir;
    return projectDir + "/settings.ini";
}

QString PianoMainWindow::recordingsDirPath() const {
    QString baseDir = QCoreApplication::applicationDirPath();
    QString projectDir = QDir(baseDir + "/..").exists("soundfonts") ? QDir(baseDir + "/..").absolutePath() : baseDir;
    return projectDir + "/recordings";
}

void PianoMainWindow::updatePracticeSummary() {
    if (!waterfallPage_) return;
    int mins = static_cast<int>(todayPracticeSec_ / 60.0);
    waterfallPage_->setPracticeSummaryText(
        QStringLiteral("✦ 今日有效练琴 %1 分钟 · 连续打卡 %2 天 · 累计弹奏 %3 音")
            .arg(mins).arg(practiceStreakDays_).arg(totalNotesPlayed_));
}

void PianoMainWindow::saveUserSettings() {
    QSettings s(settingsIniPath(), QSettings::IniFormat);

    s.beginGroup("UI");
    s.setValue("theme", static_cast<int>(theme_));
    s.setValue("geometry", saveGeometry());
    s.setValue("keyboardVisible", keyboardVisible_);
    s.setValue("showNoteLabels", showNoteLabels_);
    s.setValue("showSolfege", showSolfege_);
    s.setValue("animationsEnabled", animationsEnabled_);
    s.setValue("selectedScaleIndex", selectedScaleIndex_);
    s.setValue("pcKeyBaseMidi", pcKeyBaseMidi_);
    s.setValue("pcKeyLayout", static_cast<int>(pcKeyLayout_));
    s.endGroup();

    auto m = audio_.getMetronomeState();
    s.beginGroup("Metronome");
    s.setValue("bpm", m.bpm);
    s.setValue("beatsPerBar", m.beatsPerBar);
    s.setValue("beatUnit", m.beatUnit);
    s.setValue("volumeDb", static_cast<double>(m.volumeDb));
    s.setValue("sound", static_cast<int>(m.sound));
    s.setValue("accentFirst", m.accentFirst);
    s.endGroup();

    s.beginGroup("Audio");
    s.setValue("driverMode", static_cast<int>(audio_.currentMode()));
    s.setValue("deviceId", QString::fromStdWString(audio_.currentDeviceId()));
    s.setValue("captureDeviceId", QString::fromStdWString(audio_.captureDeviceId()));
    s.setValue("soundSource", static_cast<int>(audio_.soundSourceMode()));
    s.setValue("builtinTimbre", static_cast<int>(synth_.builtinTimbre()));
    s.setValue("soundBankPath", synth_.hasSoundFont()
                   ? QString::fromStdWString(synth_.loadedSoundFontPath())
                   : QStringLiteral("builtin"));
    s.setValue("masterVolume", static_cast<double>(synth_.masterVolume()));
    s.setValue("reverb", static_cast<double>(synth_.reverbAmount()));
    s.setValue("velocityCurve", static_cast<int>(synth_.velocityCurve()));
    s.setValue("transpose", synth_.transpose());
    s.endGroup();

    QString todayIso = practiceDate_.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : practiceDate_;
    dailyHistorySec_[todayIso] = todayPracticeSec_;

    s.beginGroup("Practice");
    s.setValue("date", todayIso);
    s.setValue("todaySec", todayPracticeSec_);
    s.setValue("streakDays", practiceStreakDays_);
    s.setValue("totalNotes", totalNotesPlayed_);
    s.endGroup();

    s.beginGroup("PracticeHistory");
    QDate cutoff = QDate::currentDate().addDays(-14);
    for (const auto& kv : dailyHistorySec_) {
        QDate d = QDate::fromString(kv.first, Qt::ISODate);
        if (d.isValid() && d >= cutoff && kv.second > 0.1) {
            s.setValue(kv.first, kv.second);
        }
    }
    s.endGroup();

    s.beginGroup("NoteErrors");
    s.remove("");
    for (int m = 21; m <= 108; ++m) {
        if (noteErrorCounts_[m] > 0) {
            s.setValue(QString::number(m), noteErrorCounts_[m]);
        }
    }
    s.endGroup();
    s.sync();
}

void PianoMainWindow::loadUserSettings() {
    QString path = settingsIniPath();
    if (!QFileInfo::exists(path)) {
        practiceDate_ = QDate::currentDate().toString(Qt::ISODate);
        updatePracticeSummary();
        return;
    }
    QSettings s(path, QSettings::IniFormat);

    s.beginGroup("UI");
    int t = s.value("theme", 0).toInt();
    applyTheme(t == 1 ? UiTheme::ArchivalLight : UiTheme::ObsidianDark);

    QByteArray geom = s.value("geometry").toByteArray();
    if (!geom.isEmpty()) restoreGeometry(geom);

    keyboardVisible_ = s.value("keyboardVisible", true).toBool();
    if (pianoWidget_) pianoWidget_->setVisible(keyboardVisible_);
    if (keyboardToggleBtn_) {
        keyboardToggleBtn_->setText(keyboardVisible_ ? QStringLiteral("藏键盘") : QStringLiteral("显键盘"));
        keyboardToggleBtn_->setProperty("accent", !keyboardVisible_);
        keyboardToggleBtn_->style()->unpolish(keyboardToggleBtn_);
        keyboardToggleBtn_->style()->polish(keyboardToggleBtn_);
    }

    showNoteLabels_    = s.value("showNoteLabels", true).toBool();
    showSolfege_       = s.value("showSolfege", false).toBool();
    animationsEnabled_ = s.value("animationsEnabled", true).toBool();
    if (labelsSwitch_)  labelsSwitch_->setIsToggled(showNoteLabels_);
    if (solfegeSwitch_) solfegeSwitch_->setIsToggled(showSolfege_);
    if (animSwitch_)    animSwitch_->setIsToggled(animationsEnabled_);
    if (staffWidget_) {
        staffWidget_->setShowNoteLabels(showNoteLabels_);
        staffWidget_->setShowSolfege(showSolfege_);
        staffWidget_->setAnimationsEnabled(animationsEnabled_);
    }
    if (pianoWidget_) {
        pianoWidget_->setShowNoteLabels(showNoteLabels_);
        pianoWidget_->setShowSolfege(showSolfege_);
        pianoWidget_->setAnimationsEnabled(animationsEnabled_);
    }
    if (waterfallPage_) {
        waterfallPage_->setShowSolfege(showSolfege_);
        waterfallPage_->setAnimationsEnabled(animationsEnabled_);
    }

    int scaleIdx = s.value("selectedScaleIndex", 0).toInt();
    if (scaleIdx > 0) selectScaleHelper(scaleIdx, false);
    pcKeyBaseMidi_ = std::clamp(s.value("pcKeyBaseMidi", 48).toInt(), 24, 72);
    pcKeyLayout_ = static_cast<PcKeyLayout>(std::clamp(s.value("pcKeyLayout", 0).toInt(), 0, 2));
    if (pianoWidget_) pianoWidget_->setPcKeyMap(pcKeyPlayEnabled_, pcKeyBaseMidi_, pcKeyLayout_);
    s.endGroup();

    s.beginGroup("Metronome");
    audio_.setMetronomeBpm(s.value("bpm", 90).toInt());
    audio_.setMetronomeTimeSig(s.value("beatsPerBar", 4).toInt(), s.value("beatUnit", 4).toInt());
    audio_.setMetronomeVolumeDb(static_cast<float>(s.value("volumeDb", -5.0).toDouble()));
    audio_.setMetronomeSound(static_cast<MetronomeSound>(std::clamp(s.value("sound", 0).toInt(), 0, 4)));
    audio_.setMetronomeAccent(s.value("accentFirst", true).toBool());
    s.endGroup();

    s.beginGroup("Audio");
    synth_.setMasterVolume(static_cast<float>(s.value("masterVolume", 0.90).toDouble()));
    synth_.setReverbAmount(static_cast<float>(s.value("reverb", 0.25).toDouble()));
    synth_.setVelocityCurve(static_cast<VelocityCurve>(std::clamp(s.value("velocityCurve", 1).toInt(), 0, 2)));
    synth_.setTranspose(std::clamp(s.value("transpose", 0).toInt(), -12, 12));
    synth_.setBuiltinTimbre(static_cast<BuiltinTimbre>(std::clamp(s.value("builtinTimbre", 0).toInt(), 0, 2)));
    QString savedBank = s.value("soundBankPath", "").toString();
    if (savedBank == QStringLiteral("builtin")) {
        synth_.unloadSoundFont();
    } else if (!savedBank.isEmpty() && QFileInfo::exists(savedBank)) {
        std::wstring sfErr;
        synth_.loadSoundFont(savedBank.toStdWString(), sfErr);
    }

    int savedDrv = std::clamp(s.value("driverMode", 0).toInt(), 0, 2);
    QString savedDev = s.value("deviceId", "").toString();
    if (savedDrv != static_cast<int>(audio_.currentMode()) || !savedDev.isEmpty()) {
        if (!audio_.start(static_cast<AudioDriverMode>(savedDrv), savedDev.toStdWString())) {
            audio_.start(AudioDriverMode::WasapiShared); // safe fallback
        }
    }
    QString savedCapDev = s.value("captureDeviceId", "").toString();
    audio_.setCaptureDeviceId(savedCapDev.toStdWString());
    int savedSrc = std::clamp(s.value("soundSource", 0).toInt(), 0, 2);
    audio_.setSoundSourceMode(static_cast<SoundSourceMode>(savedSrc));
    s.endGroup();

    s.beginGroup("Practice");
    QString todayStr = QDate::currentDate().toString(Qt::ISODate);
    QString savedDate = s.value("date", "").toString();
    totalNotesPlayed_ = s.value("totalNotes", 0).toInt();
    if (savedDate == todayStr) {
        practiceDate_ = todayStr;
        todayPracticeSec_ = s.value("todaySec", 0.0).toDouble();
        practiceStreakDays_ = std::max(1, s.value("streakDays", 1).toInt());
    } else {
        practiceDate_ = todayStr;
        todayPracticeSec_ = 0.0;
        QDate prevD = QDate::fromString(savedDate, Qt::ISODate);
        if (prevD.isValid() && prevD.daysTo(QDate::currentDate()) == 1) {
            practiceStreakDays_ = s.value("streakDays", 1).toInt() + 1;
        } else {
            practiceStreakDays_ = 1;
        }
    }
    s.endGroup();
    s.beginGroup("PracticeHistory");
    for (const QString& k : s.childKeys()) {
        dailyHistorySec_[k] = std::max(0.0, s.value(k, 0.0).toDouble());
    }
    s.endGroup();
    dailyHistorySec_[todayStr] = todayPracticeSec_;

    s.beginGroup("NoteErrors");
    noteErrorCounts_.fill(0);
    for (const QString& k : s.childKeys()) {
        bool ok = false;
        int m = k.toInt(&ok);
        if (ok && m >= 21 && m <= 108) {
            noteErrorCounts_[m] = std::max(0, s.value(k, 0).toInt());
        }
    }
    s.endGroup();
    updatePracticeSummary();

    updateTopStatusButtons();
}

} // namespace piano::qtui
