#include "audio_settings_dialog.h"
#include "theme_manager.h"
#include "toggle_switch.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QSlider>
#include <QVBoxLayout>
#include <cmath>

namespace piano::qtui {

AudioSettingsDialog::AudioSettingsDialog(AudioEngine& audio,
                                         PianoSynthEngine& synth,
                                         MidiInputManager& midi,
                                         UiTheme theme,
                                         bool waterfallGpuEnabled,
                                         QWidget* parent)
    : QDialog(parent), audio_(audio), synth_(synth), midi_(midi), theme_(theme) {
    setWindowTitle(QStringLiteral("音频、驱动与乐器设置"));
    setMinimumWidth(640);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(14);

    // Header row
    auto* hdrRow = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("音频引擎与设备配置"), this);
    title->setStyleSheet("font-size:16px; font-weight:700;");
    latencyBadge_ = new QLabel(this);
    latencyBadge_->setProperty("muted", true);
    latencyBadge_->setProperty("readout", true);
    hdrRow->addWidget(title);
    hdrRow->addStretch();
    hdrRow->addWidget(latencyBadge_);
    root->addLayout(hdrRow);

    // Card 1: Routing & Drivers
    auto* card1 = new QFrame(this);
    card1->setProperty("card", true);
    auto* form1 = new QFormLayout(card1);
    form1->setContentsMargins(16, 16, 16, 16);
    form1->setSpacing(12);

    sourceCombo_ = new QComboBox(card1);
    sourceCombo_->addItem(QStringLiteral("电钢 USB 原声直通（耳机插电脑，采集电钢线路输入）"));
    sourceCombo_->addItem(QStringLiteral("电脑本地音色（.sf2 采样 / 内置温暖钢琴，所有品牌通用）"));
    sourceCombo_->addItem(QStringLiteral("耳机直插钢琴（静默伴学：琴声直出耳机，电脑不回声）"));
    form1->addRow(QStringLiteral("钢琴音源"), sourceCombo_);

    sourceHintLbl_ = new QLabel(card1);
    sourceHintLbl_->setProperty("muted", true);
    sourceHintLbl_->setWordWrap(true);
    sourceHintLbl_->setStyleSheet("font-size:11px;");
    form1->addRow(QStringLiteral(""), sourceHintLbl_);

    captureDeviceCombo_ = new QComboBox(card1);
    captureDeviceCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    captureDeviceCombo_->setMinimumWidth(360);
    if (captureDeviceCombo_->view()) captureDeviceCombo_->view()->setMinimumWidth(440);
    form1->addRow(QStringLiteral("电钢线路输入"), captureDeviceCombo_);

    driverCombo_ = new QComboBox(card1);
    driverCombo_->addItem(QStringLiteral("WASAPI 共享（低延迟，不独占耳机）"));
    driverCombo_->addItem(QStringLiteral("WASAPI 独占（最低延迟 ~3ms）"));
    driverCombo_->addItem(QStringLiteral("ASIO4ALL v2（专业低延迟驱动）"));
    form1->addRow(QStringLiteral("音频驱动"), driverCombo_);

    auto* outRow = new QHBoxLayout();
    outputDeviceCombo_ = new QComboBox(card1);
    outputDeviceCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    outputDeviceCombo_->setMinimumWidth(360);
    if (outputDeviceCombo_->view()) outputDeviceCombo_->view()->setMinimumWidth(440);
    asioPanelBtn_ = new QPushButton(QStringLiteral("ASIO 面板"), card1);
    asioPanelBtn_->setFixedWidth(92);
    outRow->addWidget(outputDeviceCombo_, 1);
    outRow->addWidget(asioPanelBtn_);
    form1->addRow(QStringLiteral("输出耳机/设备"), outRow);

    auto* midiRow = new QHBoxLayout();
    midiInputCombo_ = new QComboBox(card1);
    midiInputCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* rescanBtn = new QPushButton(QStringLiteral("重扫"), card1);
    rescanBtn->setFixedWidth(64);
    midiRow->addWidget(midiInputCombo_, 1);
    midiRow->addWidget(rescanBtn);
    form1->addRow(QStringLiteral("MIDI 键盘"), midiRow);

    auto* sfRow = new QHBoxLayout();
    soundBankCombo_ = new QComboBox(card1);
    soundBankCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    soundBankCombo_->setMinimumWidth(320);
    if (soundBankCombo_->view()) soundBankCombo_->view()->setMinimumWidth(400);
    loadSf2Btn_ = new QPushButton(QStringLiteral("导入 .sf2"), card1);
    loadSf2Btn_->setFixedWidth(84);
    pluginMgrBtn_ = new QPushButton(QStringLiteral("CLAP 插件…"), card1);
    pluginMgrBtn_->setFixedWidth(96);
    sfRow->addWidget(soundBankCombo_, 1);
    sfRow->addWidget(loadSf2Btn_);
    sfRow->addWidget(pluginMgrBtn_);
    form1->addRow(QStringLiteral("电脑音色选择"), sfRow);

    root->addWidget(card1);

    // Card 2: Volume, Reverb, Velocity Curve, Transpose
    auto* card2 = new QFrame(this);
    card2->setProperty("card", true);
    auto* form2 = new QFormLayout(card2);
    form2->setContentsMargins(16, 16, 16, 16);
    form2->setSpacing(12);

    auto* volRow = new QHBoxLayout();
    volumeSlider_ = new QSlider(Qt::Horizontal, card2);
    volumeSlider_->setRange(0, 150);
    volumeValLbl_ = new QLabel(card2);
    volumeValLbl_->setFixedWidth(48);
    volumeValLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    volumeValLbl_->setProperty("readout", true);
    volRow->addWidget(volumeSlider_, 1);
    volRow->addWidget(volumeValLbl_);
    form2->addRow(QStringLiteral("主音量"), volRow);

    auto* revRow = new QHBoxLayout();
    reverbSlider_ = new QSlider(Qt::Horizontal, card2);
    reverbSlider_->setRange(0, 100);
    reverbValLbl_ = new QLabel(card2);
    reverbValLbl_->setFixedWidth(48);
    reverbValLbl_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    reverbValLbl_->setProperty("readout", true);
    revRow->addWidget(reverbSlider_, 1);
    revRow->addWidget(reverbValLbl_);
    form2->addRow(QStringLiteral("音乐厅混响"), revRow);

    auto* exprRow = new QHBoxLayout();
    velCurveCombo_ = new QComboBox(card2);
    velCurveCombo_->addItem(QStringLiteral("轻柔（易弹响）"));
    velCurveCombo_->addItem(QStringLiteral("标准均衡"));
    velCurveCombo_->addItem(QStringLiteral("偏重（大动态）"));

    transposeCombo_ = new QComboBox(card2);
    for (int t = -12; t <= 12; ++t) {
        transposeCombo_->addItem(t == 0 ? QStringLiteral("移调 0 (原调)")
                                        : QString("移调 %1%2 半音").arg(t > 0 ? "+" : "").arg(t),
                                 t);
    }
    exprRow->addWidget(velCurveCombo_, 1);
    exprRow->addSpacing(8);
    exprRow->addWidget(transposeCombo_, 1);
    form2->addRow(QStringLiteral("触键与移调"), exprRow);

    auto* gpuRow = new QHBoxLayout();
    gpuWaterfallSwitch_ = new ToggleSwitch(card2);
    gpuWaterfallSwitch_->setIsToggled(waterfallGpuEnabled);
    gpuWaterfallSwitch_->setTheme(theme_);
    auto* gpuHintLbl = new QLabel(QStringLiteral("开启 OpenGL GPU 硬件加速（老旧核显/驱动异常可一键回退 CPU 渲染）"), card2);
    gpuHintLbl->setProperty("muted", true);
    gpuHintLbl->setWordWrap(true);
    gpuRow->addWidget(gpuWaterfallSwitch_);
    gpuRow->addSpacing(8);
    gpuRow->addWidget(gpuHintLbl, 1);
    form2->addRow(QStringLiteral("瀑布流 GPU 加速"), gpuRow);
    connect(gpuWaterfallSwitch_, &ToggleSwitch::toggled, this, [this](bool on) {
        if (syncing_) return;
        emit waterfallGpuToggled(on);
        emit settingsChanged(on ? QStringLiteral("瀑布流已切换为 GPU 硬件加速渲染（OpenGL）")
                                : QStringLiteral("瀑布流已回退为 CPU 兼容渲染（QPainter）"));
    });

    root->addWidget(card2);

    // Bottom close button
    auto* footRow = new QHBoxLayout();
    footRow->addStretch();
    auto* closeBtn = new QPushButton(QStringLiteral("完成"), this);
    closeBtn->setProperty("accent", true);
    closeBtn->setFixedWidth(96);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    footRow->addWidget(closeBtn);
    root->addLayout(footRow);

    // Signals
    connect(sourceCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_) return;
        if (idx == 0) {
            midi_.openPreferredOutput();
            if (audio_.setSoundSourceMode(SoundSourceMode::PianoUsbAudio)) {
                emit settingsChanged(QStringLiteral("已切换至电钢原声直通: ") +
                                     QString::fromStdWString(audio_.rolandCaptureDeviceName()));
            } else {
                emit settingsChanged(QStringLiteral("电钢线路输入未就绪: ") +
                                     QString::fromStdWString(audio_.rolandCaptureStatus()) +
                                     QStringLiteral("（已自动保持电脑本地音色）"));
            }
        } else if (idx == 2) {
            midi_.openPreferredOutput();
            audio_.setSoundSourceMode(SoundSourceMode::PianoDirectMonitor);
            emit settingsChanged(QStringLiteral("已切换至「耳机直插钢琴」静默伴学模式（琴声直出钢琴耳机，电脑不回声）"));
        } else {
            audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
            emit settingsChanged(QStringLiteral("已切换至电脑音色: ") +
                                 QString::fromStdWString(synth_.activeSoundName()));
        }
        syncUiFromEngines();
    });

    connect(captureDeviceCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_ || idx < 0) return;
        std::wstring chosenId;
        if (idx > 0 && static_cast<size_t>(idx - 1) < cachedCaptures_.size()) {
            chosenId = cachedCaptures_[idx - 1].id;
        }
        audio_.setCaptureDeviceId(chosenId);
        if (audio_.soundSourceMode() == SoundSourceMode::PianoUsbAudio) {
            if (audio_.isRolandCaptureRunning()) {
                emit settingsChanged(QStringLiteral("已切换电钢线路输入: ") +
                                     QString::fromStdWString(audio_.rolandCaptureDeviceName()));
            } else {
                emit settingsChanged(QStringLiteral("线路输入启动失败: ") +
                                     QString::fromStdWString(audio_.rolandCaptureStatus()));
            }
        }
        syncUiFromEngines();
    });

    connect(driverCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_) return;
        AudioDriverMode cur = audio_.currentMode();
        AudioDriverMode next = static_cast<AudioDriverMode>(idx);
        std::wstring keepDev = (cur != AudioDriverMode::Asio && next != AudioDriverMode::Asio)
                             ? audio_.currentDeviceId() : L"";
        if (audio_.start(next, keepDev)) {
            emit settingsChanged(QString("已切换音频驱动 (%1 ms / %2 Hz)")
                                     .arg(audio_.latencyMs(), 0, 'f', 1)
                                     .arg(audio_.sampleRate()));
        } else {
            QString err = QString::fromStdWString(audio_.statusText());
            audio_.start(AudioDriverMode::WasapiShared, keepDev);
            emit settingsChanged(err + QStringLiteral(" — 已恢复 WASAPI 共享模式"));
        }
        populateAudioDevices();
        syncUiFromEngines();
    });

    connect(outputDeviceCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_ || idx < 0 || static_cast<size_t>(idx) >= cachedOutputs_.size()) return;
        const auto& dev = cachedOutputs_[idx];
        if (audio_.start(audio_.currentMode(), dev.id)) {
            emit settingsChanged(QString("已切换输出设备: %1 (%2 ms)")
                                     .arg(QString::fromStdWString(dev.name))
                                     .arg(audio_.latencyMs(), 0, 'f', 1));
        } else {
            emit settingsChanged(QStringLiteral("切换输出设备失败: ") +
                                 QString::fromStdWString(audio_.statusText()));
        }
        syncUiFromEngines();
    });

    connect(midiInputCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_ || idx < 0 || static_cast<size_t>(idx) >= cachedMidis_.size()) return;
        const auto& d = cachedMidis_[idx];
        if (midi_.openDevice(d.id)) {
            emit settingsChanged(QStringLiteral("已切换 MIDI 键盘: ") + QString::fromStdWString(d.name));
        } else {
            emit settingsChanged(QString::fromStdWString(midi_.lastError()));
        }
    });

    connect(rescanBtn, &QPushButton::clicked, this, [this]() {
        if (midi_.openPreferredDevice()) {
            midi_.openPreferredOutput();
            emit settingsChanged(QStringLiteral("已重连 MIDI: ") + QString::fromStdWString(midi_.currentDeviceName()));
        } else {
            emit settingsChanged(QString::fromStdWString(midi_.lastError()));
        }
        populateCaptureDevices();
        populateMidiDevices();
        syncUiFromEngines();
    });

    connect(asioPanelBtn_, &QPushButton::clicked, this, [this]() {
        audio_.requestAsioControlPanel();
    });

    connect(soundBankCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_ || idx < 0) return;
        QString data = soundBankCombo_->itemData(idx).toString();
        if (data.startsWith("builtin:")) {
            int t = std::clamp(data.mid(8).toInt(), 0, 2);
            synth_.unloadSoundFont();
            synth_.setBuiltinTimbre(static_cast<BuiltinTimbre>(t));
            emit settingsChanged(QStringLiteral("已切换电脑音色: ") +
                                 QString::fromStdWString(synth_.activeSoundName()));
        } else if (!data.isEmpty()) {
            std::wstring err;
            if (synth_.loadSoundFont(data.toStdWString(), err)) {
                emit settingsChanged(QStringLiteral("已加载音色库: ") +
                                     QString::fromStdWString(synth_.activeSoundName()));
            } else {
                emit settingsChanged(QStringLiteral("加载音色库失败: ") + QString::fromStdWString(err));
            }
        }
        syncUiFromEngines();
    });

    connect(loadSf2Btn_, &QPushButton::clicked, this, [this]() {
        emit soundFontRequested();
        populateSoundBanks();
        syncUiFromEngines();
    });

    connect(pluginMgrBtn_, &QPushButton::clicked, this, [this]() {
        emit pluginManagerRequested();
        syncUiFromEngines();
    });

    connect(volumeSlider_, &QSlider::valueChanged, this, [this](int v) {
        volumeValLbl_->setText(QString("%1%").arg(v));
        if (!syncing_) synth_.setMasterVolume(static_cast<float>(v) / 100.0f);
    });

    connect(reverbSlider_, &QSlider::valueChanged, this, [this](int v) {
        reverbValLbl_->setText(QString("%1%").arg(v));
        if (!syncing_) synth_.setReverbAmount(static_cast<float>(v) / 100.0f);
    });

    connect(velCurveCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (!syncing_) synth_.setVelocityCurve(static_cast<VelocityCurve>(idx));
    });

    connect(transposeCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (!syncing_ && idx >= 0) synth_.setTranspose(transposeCombo_->itemData(idx).toInt());
    });

    setTheme(theme_);
    refreshDevices();
}

void AudioSettingsDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    if (gpuWaterfallSwitch_) gpuWaterfallSwitch_->setTheme(theme);
}

void AudioSettingsDialog::refreshDevices() {
    populateAudioDevices();
    populateCaptureDevices();
    populateMidiDevices();
    populateSoundBanks();
    syncUiFromEngines();
}

void AudioSettingsDialog::populateSoundBanks() {
    syncing_ = true;
    soundBankCombo_->clear();

    QSet<QString> seen;
    auto addSf2Path = [&](const QString& absPath) {
        QFileInfo fi(absPath);
        if (!fi.exists() || !fi.isFile()) return;
        QString canon = fi.canonicalFilePath().toLower();
        if (seen.contains(canon)) return;
        seen.insert(canon);
        soundBankCombo_->addItem(QStringLiteral("SF2 采样 · ") + fi.completeBaseName(), fi.absoluteFilePath());
    };

    QString curSf2 = QString::fromStdWString(synth_.loadedSoundFontPath());
    if (!curSf2.isEmpty()) addSf2Path(curSf2);

    QString baseDir = QCoreApplication::applicationDirPath();
    QStringList dirs = { baseDir + "/soundfonts", QDir(baseDir + "/..").absoluteFilePath("soundfonts") };
    for (const QString& dPath : dirs) {
        QDir dir(dPath);
        if (!dir.exists()) continue;
        for (const QFileInfo& fi : dir.entryInfoList(QStringList{"*.sf2"}, QDir::Files, QDir::Name)) {
            if (fi.size() > 100000) addSf2Path(fi.absoluteFilePath());
        }
    }

    soundBankCombo_->addItem(QStringLiteral("内置 · 温暖三角钢琴 (Warm Grand)"), QStringLiteral("builtin:0"));
    soundBankCombo_->addItem(QStringLiteral("内置 · 复古电钢琴 (Vintage Rhodes)"), QStringLiteral("builtin:1"));
    soundBankCombo_->addItem(QStringLiteral("内置 · 音乐厅管风琴 (Concert Organ)"), QStringLiteral("builtin:2"));

    QString targetData = synth_.hasSoundFont()
        ? QFileInfo(curSf2).absoluteFilePath()
        : QString("builtin:%1").arg(static_cast<int>(synth_.builtinTimbre()));
    int sel = soundBankCombo_->findData(targetData);
    if (sel >= 0) soundBankCombo_->setCurrentIndex(sel);
    syncing_ = false;
}

void AudioSettingsDialog::populateCaptureDevices() {
    syncing_ = true;
    captureDeviceCombo_->clear();
    captureDeviceCombo_->addItem(QStringLiteral("自动检测电钢 USB 音频 / 线路输入"));
    cachedCaptures_ = audio_.enumerateCaptureDevices();
    std::wstring curId = audio_.captureDeviceId();
    int curIdx = 0;
    for (size_t i = 0; i < cachedCaptures_.size(); ++i) {
        captureDeviceCombo_->addItem(QString::fromStdWString(cachedCaptures_[i].name));
        if (!curId.empty() && cachedCaptures_[i].id == curId) {
            curIdx = static_cast<int>(i) + 1;
        }
    }
    captureDeviceCombo_->setCurrentIndex(curIdx);
    syncing_ = false;
}

void AudioSettingsDialog::populateAudioDevices() {
    syncing_ = true;
    outputDeviceCombo_->clear();
    cachedOutputs_ = audio_.enumerateDevices(audio_.currentMode());
    std::wstring curId = audio_.currentDeviceId();
    int curIdx = -1;
    for (size_t i = 0; i < cachedOutputs_.size(); ++i) {
        outputDeviceCombo_->addItem(QString::fromStdWString(cachedOutputs_[i].name));
        if (cachedOutputs_[i].id == curId) curIdx = static_cast<int>(i);
    }
    if (curIdx >= 0) outputDeviceCombo_->setCurrentIndex(curIdx);
    syncing_ = false;
}

void AudioSettingsDialog::populateMidiDevices() {
    syncing_ = true;
    midiInputCombo_->clear();
    cachedMidis_ = midi_.enumerateDevices();
    int curId = midi_.currentDeviceId();
    int curIdx = -1;
    for (size_t i = 0; i < cachedMidis_.size(); ++i) {
        midiInputCombo_->addItem(QString::fromStdWString(cachedMidis_[i].name));
        if (static_cast<int>(cachedMidis_[i].id) == curId) curIdx = static_cast<int>(i);
    }
    if (curIdx >= 0) midiInputCombo_->setCurrentIndex(curIdx);
    syncing_ = false;
}

void AudioSettingsDialog::syncUiFromEngines() {
    syncing_ = true;
    SoundSourceMode srcMode = audio_.soundSourceMode();
    int srcIdx = 1;
    if (srcMode == SoundSourceMode::PianoUsbAudio && audio_.isRolandCaptureRunning()) {
        srcIdx = 0;
    } else if (srcMode == SoundSourceMode::PianoDirectMonitor) {
        srcIdx = 2;
    }
    sourceCombo_->setCurrentIndex(srcIdx);

    if (srcIdx == 0) {
        sourceHintLbl_->setText(QStringLiteral("适用：电钢支持 USB Audio 或接了 3.5mm 音频线到电脑，耳机插电脑听原声 + 节拍器。"));
    } else if (srcIdx == 2) {
        sourceHintLbl_->setText(QStringLiteral("适用：有线耳机直接插在电钢琴耳机孔上；电脑静音不回声，全屏看谱/瀑布流/伴奏回传电钢。"));
    } else {
        sourceHintLbl_->setText(QStringLiteral("适用：任意品牌电钢/MIDI 键盘仅插一根 USB 线，耳机插电脑听低延迟 .sf2 钢琴音色。"));
    }

    driverCombo_->setCurrentIndex(static_cast<int>(audio_.currentMode()));
    asioPanelBtn_->setVisible(audio_.currentMode() == AudioDriverMode::Asio);

    QString curSf2 = QString::fromStdWString(synth_.loadedSoundFontPath());
    QString targetData = synth_.hasSoundFont()
        ? QFileInfo(curSf2).absoluteFilePath()
        : QString("builtin:%1").arg(static_cast<int>(synth_.builtinTimbre()));
    int sfIdx = soundBankCombo_->findData(targetData);
    if (sfIdx >= 0) soundBankCombo_->setCurrentIndex(sfIdx);

    if (audio_.isRunning()) {
        latencyBadge_->setText(QString("%1 · %2 ms · %3 Hz")
                                   .arg(QString::fromStdWString(audio_.statusText()))
                                   .arg(audio_.latencyMs(), 0, 'f', 1)
                                   .arg(audio_.sampleRate()));
    } else {
        latencyBadge_->setText(QString::fromStdWString(audio_.statusText()));
    }

    int vol = static_cast<int>(std::round(synth_.masterVolume() * 100.0f));
    volumeSlider_->setValue(vol);
    volumeValLbl_->setText(QString("%1%").arg(vol));

    int rev = static_cast<int>(std::round(synth_.reverbAmount() * 100.0f));
    reverbSlider_->setValue(rev);
    reverbValLbl_->setText(QString("%1%").arg(rev));

    velCurveCombo_->setCurrentIndex(static_cast<int>(synth_.velocityCurve()));
    int trIdx = transposeCombo_->findData(synth_.transpose());
    if (trIdx >= 0) transposeCombo_->setCurrentIndex(trIdx);

    bool isPcSynth = (srcIdx == 1);
    captureDeviceCombo_->setEnabled(srcIdx == 0);
    soundBankCombo_->setEnabled(isPcSynth);
    loadSf2Btn_->setEnabled(isPcSynth);
    reverbSlider_->setEnabled(isPcSynth);
    velCurveCombo_->setEnabled(isPcSynth);
    transposeCombo_->setEnabled(isPcSynth);
    syncing_ = false;
}

} // namespace piano::qtui
