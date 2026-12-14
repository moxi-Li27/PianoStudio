#include "audio_troubleshooter_dialog.h"
#include "music_theory.h"
#include "theme_chrome.h"
#include "theme_manager.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace piano::qtui {

namespace {

void setLabelTone(QLabel* label, const char* tone) {
    if (!label) return;
    const QString value = tone ? QString::fromLatin1(tone) : QString();
    if (label->property("tone").toString() == value) return;
    label->setProperty("tone", value);
    label->style()->unpolish(label);
    label->style()->polish(label);
}

void setLabelText(QLabel* label, const QString& text) {
    if (label && label->text() != text) label->setText(text);
}

void setVisibleIfChanged(QWidget* widget, bool visible) {
    if (widget && widget->isHidden() == visible) widget->setVisible(visible);
}

} // namespace

AudioTroubleshooterDialog::AudioTroubleshooterDialog(AudioEngine& audio,
                                                     PianoSynthEngine& synth,
                                                     MidiInputManager& midi,
                                                     UiTheme theme,
                                                     QWidget* parent)
    : QDialog(parent), audio_(audio), synth_(synth), midi_(midi), theme_(theme) {
    setWindowTitle(QStringLiteral("没声音？一键排查"));
    setFixedSize(580, 440);
    setAttribute(Qt::WA_OpaquePaintEvent, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    auto* hdr = new QLabel(QStringLiteral("自动检测钢琴连接与发声状态（按一下琴键可实时验证）"), this);
    hdr->setStyleSheet("font-size: 14px; font-weight: 700;");
    root->addWidget(hdr);

    int cardIdx = 0;
    auto makeRowCard = [&](const QString& titleText, QLabel*& statusLbl, QLabel*& detailLbl,
                           const QString& btnText, QPushButton*& outBtn) {
        auto* card = new ChromeFrame(ChromeRole::Readout, this);
        statusCards_[cardIdx++] = card;
        auto* cl = new QHBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(10);

        auto* left = new QVBoxLayout();
        left->setSpacing(2);
        auto* t = new QLabel(titleText, card);
        t->setProperty("sectionTitle", true);
        statusLbl = new QLabel(card);
        statusLbl->setStyleSheet("font-size: 13px; font-weight: 700;");
        detailLbl = new QLabel(card);
        detailLbl->setProperty("muted", true);
        detailLbl->setWordWrap(true);
        left->addWidget(t);
        left->addWidget(statusLbl);
        left->addWidget(detailLbl);

        cl->addLayout(left, 1);
        if (!btnText.isEmpty()) {
            outBtn = new QPushButton(btnText, card);
            outBtn->setCursor(Qt::PointingHandCursor);
            cl->addWidget(outBtn);
        }
        root->addWidget(card);
    };

    QPushButton* rescanMidiBtn = nullptr;
    makeRowCard(QStringLiteral("① 钢琴按键信号"), midiStatusLbl_, midiDetailLbl_,
                QStringLiteral("重新扫描"), rescanMidiBtn);
    connect(rescanMidiBtn, &QPushButton::clicked, this, [this]() {
        midi_.pollHotplug();
        refreshDiagnostics();
    });

    makeRowCard(QStringLiteral("② 电脑声音输出通道"), audioStatusLbl_, audioDetailLbl_,
                QStringLiteral("一键切稳定模式"), fixDriverBtn_);
    connect(fixDriverBtn_, &QPushButton::clicked, this, [this]() {
        if (audio_.start(AudioDriverMode::WasapiShared, L"")) {
            emit settingsRepaired(QStringLiteral("已切换至系统默认稳定发声模式"));
        }
        refreshDiagnostics();
    });

    makeRowCard(QStringLiteral("③ 软件音量与监听模式"), volStatusLbl_, volDetailLbl_,
                QStringLiteral("一键修复音量"), fixVolBtn_);
    connect(fixVolBtn_, &QPushButton::clicked, this, [this]() {
        if (audio_.soundSourceMode() == SoundSourceMode::PianoDirectMonitor) {
            audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
        }
        if (synth_.masterVolume() < 0.5f) {
            synth_.setMasterVolume(0.85f);
        }
        emit settingsRepaired(QStringLiteral("已恢复电脑本地发声并将音量设为 85%"));
        refreshDiagnostics();
    });

    // ④ Play test chord card
    auto* testCard = new ChromeFrame(ChromeRole::WizardCard, this);
    testCard_ = testCard;
    auto* tl = new QHBoxLayout(testCard);
    tl->setContentsMargins(14, 10, 14, 10);
    tl->setSpacing(10);

    auto* testTip = new QLabel(
        QStringLiteral("④ 点右侧播放测试琴音。如果仍听不到，请检查 Windows 右下角小喇叭是否静音，或在高级设置里更换耳机。"),
        testCard);
    testTip->setProperty("muted", true);
    testTip->setWordWrap(true);

    auto* testBtn = new QPushButton(QStringLiteral("▶ 播放测试琴音"), testCard);
    testBtn->setProperty("accent", true);
    testBtn->setCursor(Qt::PointingHandCursor);
    connect(testBtn, &QPushButton::clicked, this, &AudioTroubleshooterDialog::playTestChord);

    tl->addWidget(testTip, 1);
    tl->addWidget(testBtn);
    root->addWidget(testCard);

    // Footer
    auto* foot = new QHBoxLayout();
    auto* advBtn = new QPushButton(QStringLiteral("打开高级音频设置…"), this);
    advBtn->setCursor(Qt::PointingHandCursor);
    connect(advBtn, &QPushButton::clicked, this, [this]() {
        accept();
        emit openAdvancedAudioRequested();
    });

    auto* closeBtn = new QPushButton(QStringLiteral("完成"), this);
    closeBtn->setProperty("accent", true);
    closeBtn->setFixedWidth(92);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    foot->addWidget(advBtn);
    foot->addStretch();
    foot->addWidget(closeBtn);
    root->addLayout(foot);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme theme, bool) { setTheme(theme); });
    setTheme(theme_);

    timer_ = new QTimer(this);
    timer_->setInterval(200);
    connect(timer_, &QTimer::timeout, this, &AudioTroubleshooterDialog::refreshDiagnostics);
    timer_->start();
    refreshDiagnostics();
}

void AudioTroubleshooterDialog::playTestChord() {
    if (!audio_.isRunning()) {
        audio_.start(AudioDriverMode::WasapiShared, L"");
    }
    if (audio_.soundSourceMode() == SoundSourceMode::PianoDirectMonitor) {
        audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
    }
    if (synth_.masterVolume() < 0.2f) {
        synth_.setMasterVolume(0.85f);
    }
    static const uint8_t kChord[3] = { 60, 64, 67 };
    for (uint8_t n : kChord) synth_.noteOn(n, 100);
    QTimer::singleShot(900, this, [this]() {
        for (uint8_t n : { uint8_t(60), uint8_t(64), uint8_t(67) }) synth_.noteOff(n);
    });
    refreshDiagnostics();
}

void AudioTroubleshooterDialog::refreshDiagnostics() {
    // Check live pressed MIDI keys
    std::array<KeyVisualState, 128> keys{};
    bool dummySus = false;
    float dummyL = 0.0f, dummyR = 0.0f;
    midi_.getKeyStates(keys, dummySus, dummyL, dummyR);
    for (int m = 21; m <= 108; ++m) {
        bool down = keys[m].pressed && !keys[m].fromPlayback;
        if (down && !prevPressed_[m]) {
            NoteInfo ni = MusicTheory::getNoteInfo(m, false);
            lastNoteName_ = QString::fromStdWString(ni.nameSharp);
        }
        prevPressed_[m] = down;
    }

    // 1. MIDI
    if (midi_.isConnected()) {
        setLabelText(midiStatusLbl_, QStringLiteral("● 已连接：%1").arg(QString::fromStdWString(midi_.currentDeviceName())));
        setLabelTone(midiStatusLbl_, "ok");
        setLabelText(midiDetailLbl_, lastNoteName_.isEmpty()
            ? QStringLiteral("钢琴已识别，现在按任意琴键即可在这里看到按键反馈")
            : QStringLiteral("✓ 已收到实时琴键信号（最近按下：%1）").arg(lastNoteName_));
    } else {
        setLabelText(midiStatusLbl_, QStringLiteral("● 未检测到实体钢琴"));
        setLabelTone(midiStatusLbl_, "muted");
        setLabelText(midiDetailLbl_, QStringLiteral("请确认线插在电钢「USB TO HOST」口且已开机；若只想先用电脑试玩，可忽略此项。"));
    }

    // 2. Audio output channel & exclusive conflict
    if (audio_.isRunning()) {
        setLabelText(audioStatusLbl_, QStringLiteral("● 发声通道正常"));
        setLabelTone(audioStatusLbl_, "ok");
        QString dev = QString::fromStdWString(audio_.currentDeviceName());
        setLabelText(audioDetailLbl_, QStringLiteral("当前输出：%1（若你戴着蓝牙/有线耳机却听不到，可在高级设置切换耳机）").arg(dev));
        setVisibleIfChanged(fixDriverBtn_, audio_.currentMode() != AudioDriverMode::WasapiShared);
    } else {
        setLabelText(audioStatusLbl_, QStringLiteral("● 声音通道未启动或被其他软件占用"));
        setLabelTone(audioStatusLbl_, "danger");
        setLabelText(audioDetailLbl_, QStringLiteral("可能因浏览器/音乐软件占用了音频独占通道，点右侧按钮即可一键恢复。"));
        setVisibleIfChanged(fixDriverBtn_, true);
    }

    // 3. Volume & silent mode check
    const bool isSilentDirect = (audio_.soundSourceMode() == SoundSourceMode::PianoDirectMonitor);
    const int volPct = static_cast<int>(std::round(synth_.masterVolume() * 100.0f));
    if (isSilentDirect) {
        setLabelText(volStatusLbl_, QStringLiteral("● 当前为「耳机插电钢」静默模式"));
        setLabelTone(volStatusLbl_, "muted");
        setLabelText(volDetailLbl_, QStringLiteral("此模式下电脑主动静音防止重音；如果你的耳机实际插在电脑上，点右侧一键切回本地发声。"));
        if (fixVolBtn_->text() != QStringLiteral("切回电脑发声")) fixVolBtn_->setText(QStringLiteral("切回电脑发声"));
        setVisibleIfChanged(fixVolBtn_, true);
    } else if (volPct < 15) {
        setLabelText(volStatusLbl_, QStringLiteral("● 软件内音量过低（%1%）").arg(volPct));
        setLabelTone(volStatusLbl_, "danger");
        setLabelText(volDetailLbl_, QStringLiteral("点击右侧按钮一键恢复至 85% 舒适音量。"));
        if (fixVolBtn_->text() != QStringLiteral("恢复音量")) fixVolBtn_->setText(QStringLiteral("恢复音量"));
        setVisibleIfChanged(fixVolBtn_, true);
    } else {
        setLabelText(volStatusLbl_, QStringLiteral("● 电脑发声已开启 · 音量 %1%").arg(volPct));
        setLabelTone(volStatusLbl_, "ok");
        setLabelText(volDetailLbl_, QStringLiteral("软件发声配置正常。"));
        setVisibleIfChanged(fixVolBtn_, false);
    }
}

void AudioTroubleshooterDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    for (ChromeFrame* card : statusCards_) {
        if (card) card->setTheme(theme);
    }
    if (testCard_) testCard_->setTheme(theme);
    update();
}

void AudioTroubleshooterDialog::paintEvent(QPaintEvent*) {
    QPainter p(this);
    chrome::paintBackdrop(p, QRectF(rect()), themeSpec(theme_));
}

} // namespace piano::qtui
