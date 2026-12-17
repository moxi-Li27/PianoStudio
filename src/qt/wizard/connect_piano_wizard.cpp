#include "connect_piano_wizard.h"
#include "music_theory.h"
#include "theme_chrome.h"
#include "theme_manager.h"

#include <QFrame>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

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

// Compact 2-octave live key strip (C3..B4) for Step 2 visual press feedback
class MiniTestKeyboard : public QWidget {
public:
    explicit MiniTestKeyboard(UiTheme theme, QWidget* parent = nullptr)
        : QWidget(parent), theme_(theme) {
        setFixedHeight(86);
        setTheme(theme);
    }

    void setTheme(UiTheme theme) {
        theme_ = theme;
        c4Font_ = chrome::readoutFont(themeSpec(theme_), 10, QFont::Bold);
        update();
    }

    void setPressedState(const std::array<KeyVisualState, 128>& keys, int highlightMidi) {
        pressed_.fill(false);
        for (int m = 21; m <= 108; ++m) {
            if (keys[m].pressed) {
                int mapped = 48 + ((m - 48) % 24 + 24) % 24;
                pressed_[mapped] = true;
            }
        }
        lastMidi_ = (highlightMidi >= 21 && highlightMidi <= 108)
            ? (48 + ((highlightMidi - 48) % 24 + 24) % 24)
            : -1;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const ThemeSpec& pal = themeSpec(theme_);
        const bool industrial = (pal.style == ThemeStyle::Industrial);
        const qreal keyRadius = static_cast<qreal>(pal.radiusKey);
        const int numWhites = 14; // C3..B4
        const float w = static_cast<float>(width());
        const float h = static_cast<float>(height());
        const float kw = w / numWhites;

        static const int kWhiteMidis[14] = { 48,50,52,53,55,57,59, 60,62,64,65,67,69,71 };
        for (int i = 0; i < numWhites; ++i) {
            int m = kWhiteMidis[i];
            QRectF r(i * kw + 0.5f, 1.0f, kw - 1.0f, h - 2.0f);
            bool active = pressed_[m] || (m == lastMidi_);
            p.setPen(QPen(pal.keyWhiteBorder, 1.0));
            p.setBrush(active ? pal.accentBg : pal.keyWhiteTop);
            p.drawRoundedRect(r, keyRadius, keyRadius);
            if (m == 60) {
                p.setPen(active ? pal.accentFg : pal.middleC);
                p.setFont(c4Font_);
                p.drawText(QRectF(r.left(), r.bottom() - 18, r.width(), 16), Qt::AlignCenter, "C4");
            }
        }

        // Black keys
        struct Bk { int midi; float pos; };
        static const Bk kBlacks[] = {
            {49, 0.65f}, {51, 1.65f}, {54, 3.65f}, {56, 4.65f}, {58, 5.65f},
            {61, 7.65f}, {63, 8.65f}, {66, 10.65f}, {68, 11.65f}, {70, 12.65f}
        };
        for (const auto& b : kBlacks) {
            QRectF r(b.pos * kw, 1.0f, kw * 0.68f, h * 0.60f);
            bool active = pressed_[b.midi] || (b.midi == lastMidi_);
            p.setPen(Qt::NoPen);
            p.setBrush(active ? (industrial ? pal.keyCapText : pal.handLeft) : pal.keyBlackTop);
            p.drawRoundedRect(r, keyRadius, keyRadius);
        }
    }

private:
    UiTheme theme_;
    QFont c4Font_;
    std::array<bool, 128> pressed_{};
    int lastMidi_ = -1;
};

} // namespace

ConnectPianoWizard::ConnectPianoWizard(AudioEngine& audio,
                                       PianoSynthEngine& synth,
                                       MidiInputManager& midi,
                                       UiTheme theme,
                                       QWidget* parent)
    : QDialog(parent), audio_(audio), synth_(synth), midi_(midi), theme_(theme) {
    setWindowTitle(QStringLiteral("连接我的钢琴 · 3 步快速向导"));
    setFixedSize(640, 480);
    setAttribute(Qt::WA_OpaquePaintEvent, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(14);

    // Stepper header
    auto* hdrRow = new QHBoxLayout();
    hdrRow->setSpacing(10);
    static const QString kSteps[3] = {
        QStringLiteral("① 插线检测"),
        QStringLiteral("② 试按确认"),
        QStringLiteral("③ 选听声方式")
    };
    for (int i = 0; i < 3; ++i) {
        auto* badge = new QLabel(kSteps[i], this);
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedHeight(30);
        stepBadges_[i] = badge;
        hdrRow->addWidget(badge, 1);
    }
    root->addLayout(hdrRow);

    stack_ = new QStackedWidget(this);
    auto* p1 = new QWidget(stack_);
    auto* p2 = new QWidget(stack_);
    auto* p3 = new QWidget(stack_);
    buildStep1Cable(p1);
    buildStep2KeyTest(p2);
    buildStep3Monitor(p3);
    stack_->addWidget(p1);
    stack_->addWidget(p2);
    stack_->addWidget(p3);
    root->addWidget(stack_, 1);

    // Default choice based on current engine state
    if (audio_.soundSourceMode() == SoundSourceMode::PianoDirectMonitor) {
        selectMonitorChoice(WizardMonitorChoice::HeadphonesOnPiano);
    } else {
        selectMonitorChoice(WizardMonitorChoice::HeadphonesOnPc);
    }

    goToStep(0);

    pollTimer_ = new QTimer(this);
    pollTimer_->setInterval(120);
    connect(pollTimer_, &QTimer::timeout, this, &ConnectPianoWizard::pollHardware);
    pollTimer_->start();
    pollHardware();

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme theme, bool) { setTheme(theme); });
    setTheme(theme_);
}

void ConnectPianoWizard::buildStep1Cable(QWidget* page) {
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 0);
    lay->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("第 1 步：把电钢 / 键盘通过数据线连到电脑"), page);
    title->setStyleSheet("font-size: 16px; font-weight: 700;");
    lay->addWidget(title);

    // Visual cable hint card
    auto* guideCard = new ChromeFrame(ChromeRole::WizardCard, page);
    guideCard_ = guideCard;
    auto* gl = new QVBoxLayout(guideCard);
    gl->setContentsMargins(16, 12, 16, 12);
    gl->setSpacing(8);

    auto* okTip = new QLabel(
        QStringLiteral("✓ 正确插口：请把数据线插在电钢背面或侧面标有 「USB TO HOST」（方口或 Type-C）的接口上，另一头插进电脑，并打开电钢电源。"),
        guideCard);
    okTip->setWordWrap(true);
    okTip->setStyleSheet("font-size: 13px; font-weight: 600;");

    auto* errTip = new QLabel(
        QStringLiteral("✕ 常见插错：不要插在电钢的「耳机圆孔」或「U 盘插口 (USB TO DEVICE)」里；普通充电线若无数据传输功能也无法识别。"),
        guideCard);
    errTip->setProperty("muted", true);
    errTip->setWordWrap(true);

    gl->addWidget(okTip);
    gl->addWidget(errTip);
    lay->addWidget(guideCard);

    // Live detection banner card
    detectCard_ = new ChromeFrame(ChromeRole::Readout, page);
    auto* dl = new QHBoxLayout(detectCard_);
    dl->setContentsMargins(16, 14, 16, 14);
    dl->setSpacing(12);

    auto* dTxt = new QVBoxLayout();
    dTxt->setSpacing(3);
    detectStatusLbl_ = new QLabel(QStringLiteral("正在自动寻找你的钢琴…"), detectCard_);
    detectStatusLbl_->setStyleSheet("font-size: 14px; font-weight: 700;");
    detectDeviceLbl_ = new QLabel(QStringLiteral("插上线并打开电源后，这里会自动亮起设备名称"), detectCard_);
    detectDeviceLbl_->setProperty("muted", true);
    dTxt->addWidget(detectStatusLbl_);
    dTxt->addWidget(detectDeviceLbl_);

    auto* rescanBtn = new QPushButton(QStringLiteral("重新扫描"), detectCard_);
    rescanBtn->setCursor(Qt::PointingHandCursor);
    connect(rescanBtn, &QPushButton::clicked, this, [this]() {
        midi_.pollHotplug();
        pollHardware();
    });

    dl->addLayout(dTxt, 1);
    dl->addWidget(rescanBtn);
    lay->addWidget(detectCard_);
    lay->addStretch();

    // Footer buttons
    auto* foot = new QHBoxLayout();
    auto* skipBtn = new QPushButton(QStringLiteral("暂时没琴 / 跳过向导"), page);
    skipBtn->setCursor(Qt::PointingHandCursor);
    connect(skipBtn, &QPushButton::clicked, this, [this]() {
        skipped_ = true;
        chosenMode_ = WizardMonitorChoice::PlayWithPcKeyboard;
        reject();
    });

    step1NextBtn_ = new QPushButton(QStringLiteral("下一步：试按确认 →"), page);
    step1NextBtn_->setProperty("accent", true);
    step1NextBtn_->setCursor(Qt::PointingHandCursor);
    connect(step1NextBtn_, &QPushButton::clicked, this, [this]() {
        goToStep(1);
    });

    foot->addWidget(skipBtn);
    foot->addStretch();
    foot->addWidget(step1NextBtn_);
    lay->addLayout(foot);
}

void ConnectPianoWizard::buildStep2KeyTest(QWidget* page) {
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 0);
    lay->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("第 2 步：在钢琴上随便按一个琴键"), page);
    title->setStyleSheet("font-size: 16px; font-weight: 700;");
    lay->addWidget(title);

    auto* sub = new QLabel(QStringLiteral("按下去时，下方屏幕琴键会同步亮起并反馈音高，证明电脑已经收到你的琴键信号。"), page);
    sub->setProperty("muted", true);
    sub->setWordWrap(true);
    lay->addWidget(sub);

    auto* keyCard = new ChromeFrame(ChromeRole::WizardCard, page);
    keyCard_ = keyCard;
    auto* kl = new QVBoxLayout(keyCard);
    kl->setContentsMargins(14, 14, 14, 14);
    kl->setSpacing(10);

    miniKeysWidget_ = new MiniTestKeyboard(theme_, keyCard);
    kl->addWidget(miniKeysWidget_);

    keyTestStatusLbl_ = new QLabel(QStringLiteral("等待你按下任意一个琴键…"), keyCard);
    keyTestStatusLbl_->setAlignment(Qt::AlignCenter);
    keyTestStatusLbl_->setStyleSheet("font-size: 14px; font-weight: 700;");
    kl->addWidget(keyTestStatusLbl_);
    lay->addWidget(keyCard);
    lay->addStretch();

    auto* foot = new QHBoxLayout();
    auto* backBtn = new QPushButton(QStringLiteral("← 上一步"), page);
    backBtn->setCursor(Qt::PointingHandCursor);
    connect(backBtn, &QPushButton::clicked, this, [this]() { goToStep(0); });

    step2NextBtn_ = new QPushButton(QStringLiteral("下一步：选听声方式 →"), page);
    step2NextBtn_->setProperty("accent", true);
    step2NextBtn_->setCursor(Qt::PointingHandCursor);
    connect(step2NextBtn_, &QPushButton::clicked, this, [this]() { goToStep(2); });

    foot->addWidget(backBtn);
    foot->addStretch();
    foot->addWidget(step2NextBtn_);
    lay->addLayout(foot);
}

void ConnectPianoWizard::buildStep3Monitor(QWidget* page) {
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 0);
    lay->setSpacing(10);

    auto* title = new QLabel(QStringLiteral("第 3 步：你现在怎么听声音？（可随时在右上角切换）"), page);
    title->setStyleSheet("font-size: 16px; font-weight: 700;");
    lay->addWidget(title);

    struct ModeOption {
        WizardMonitorChoice choice;
        QString title;
        QString desc;
    };
    const ModeOption opts[3] = {
        {
            WizardMonitorChoice::HeadphonesOnPc,
            QStringLiteral("耳机 / 音箱插在电脑上（推荐）"),
            QStringLiteral("电脑直接发出低延迟钢琴音色，弹琴声、节拍器和曲谱伴奏都会一起传进你的耳机。")
        },
        {
            WizardMonitorChoice::HeadphonesOnPiano,
            QStringLiteral("耳机直接插在电钢上（静默伴学）"),
            QStringLiteral("继续听电钢自带的原琴音色；软件自动静音防回声，只负责同步五线谱、瀑布流与跟弹。")
        },
        {
            WizardMonitorChoice::PlayWithPcKeyboard,
            QStringLiteral("暂时没接钢琴，先用电脑键盘试玩"),
            QStringLiteral("自动开启电脑键盘模拟钢琴，马上可以体验瀑布流、识谱练耳和内置教材。")
        }
    };

    for (int i = 0; i < 3; ++i) {
        auto* card = new ChromeFrame(ChromeRole::WizardCard, page);
        auto* cl = new QHBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(12);

        auto* info = new QVBoxLayout();
        info->setSpacing(3);
        auto* t = new QLabel(opts[i].title, card);
        t->setStyleSheet("font-size: 13px; font-weight: 700;");
        auto* d = new QLabel(opts[i].desc, card);
        d->setProperty("muted", true);
        d->setWordWrap(true);
        info->addWidget(t);
        info->addWidget(d);

        auto* pick = new QPushButton(QStringLiteral("选择"), card);
        pick->setFixedWidth(68);
        pick->setCursor(Qt::PointingHandCursor);
        connect(pick, &QPushButton::clicked, this, [this, c = opts[i].choice]() {
            selectMonitorChoice(c);
        });

        cl->addLayout(info, 1);
        cl->addWidget(pick);
        modeCards_[i] = card;
        modePickBtns_[i] = pick;
        lay->addWidget(card);
    }

    lay->addStretch();

    auto* foot = new QHBoxLayout();
    auto* backBtn = new QPushButton(QStringLiteral("← 上一步"), page);
    backBtn->setCursor(Qt::PointingHandCursor);
    connect(backBtn, &QPushButton::clicked, this, [this]() { goToStep(1); });

    auto* doneBtn = new QPushButton(QStringLiteral("完成，开始练琴 ✓"), page);
    doneBtn->setProperty("accent", true);
    doneBtn->setFixedWidth(156);
    doneBtn->setCursor(Qt::PointingHandCursor);
    connect(doneBtn, &QPushButton::clicked, this, &QDialog::accept);

    foot->addWidget(backBtn);
    foot->addStretch();
    foot->addWidget(doneBtn);
    lay->addLayout(foot);
}

void ConnectPianoWizard::goToStep(int stepIdx) {
    currentStep_ = std::clamp(stepIdx, 0, 2);
    stack_->setCurrentIndex(currentStep_);
    const ThemeSpec& pal = themeSpec(theme_);
    for (int i = 0; i < 3; ++i) {
        bool active = (i == currentStep_);
        bool done = (i < currentStep_);
        QString bg = active ? pal.accentBg.name() : (done ? pal.bgControlHover.name() : pal.bgControl.name());
        QString fg = active ? pal.accentFg.name()
                            : (done ? pal.accentBg.name() : pal.textMuted.name());
        stepBadges_[i]->setStyleSheet(
            QString("background-color: %1; color: %2; border-radius: %3px; font-weight: 700; font-size: 12px;")
                .arg(bg, fg)
                .arg(pal.radiusControl));
    }
}

void ConnectPianoWizard::selectMonitorChoice(WizardMonitorChoice choice) {
    chosenMode_ = choice;
    int idx = (choice == WizardMonitorChoice::HeadphonesOnPc) ? 0
            : (choice == WizardMonitorChoice::HeadphonesOnPiano ? 1 : 2);
    for (int i = 0; i < 3; ++i) {
        bool sel = (i == idx);
        modeCards_[i]->setHighlighted(sel);
        modePickBtns_[i]->setText(sel ? QStringLiteral("✓ 已选") : QStringLiteral("选择"));
        modePickBtns_[i]->setProperty("accent", sel);
        modePickBtns_[i]->style()->unpolish(modePickBtns_[i]);
        modePickBtns_[i]->style()->polish(modePickBtns_[i]);
    }
}

void ConnectPianoWizard::pollHardware() {
    static int tickCount = 0;
    if (++tickCount % 4 == 0) {
        midi_.pollHotplug();
    }

    const bool connected = midi_.isConnected();
    if (connected) {
        const QString devName = QString::fromStdWString(midi_.currentDeviceName());
        setLabelText(detectStatusLbl_, QStringLiteral("● 已检测到钢琴！"));
        setLabelTone(detectStatusLbl_, "ok");
        setLabelText(detectDeviceLbl_, QStringLiteral("设备名称：%1").arg(devName));
        if (!lastConnected_) {
            lastConnected_ = true;
            detectCard_->setHighlighted(true);
        }
        if (step1NextBtn_->text() != QStringLiteral("下一步：试按确认 →")) {
            step1NextBtn_->setText(QStringLiteral("下一步：试按确认 →"));
        }
    } else {
        setLabelText(detectStatusLbl_, QStringLiteral("正在自动寻找你的钢琴…"));
        setLabelTone(detectStatusLbl_, "muted");
        setLabelText(detectDeviceLbl_, QStringLiteral("插上 USB TO HOST 线并打开电源，几秒内会自动识别"));
        if (lastConnected_) {
            lastConnected_ = false;
            detectCard_->setHighlighted(false);
        }
        if (step1NextBtn_->text() != QStringLiteral("跳过插线，下一步 →")) {
            step1NextBtn_->setText(QStringLiteral("跳过插线，下一步 →"));
        }
    }

    // Step 2: Watch live MIDI presses
    std::array<KeyVisualState, 128> keys{};
    bool dummySus = false;
    float dummyL = 0.0f, dummyR = 0.0f;
    midi_.getKeyStates(keys, dummySus, dummyL, dummyR);
    for (int m = 21; m <= 108; ++m) {
        bool down = keys[m].pressed && !keys[m].fromPlayback;
        if (down && !prevMidiPressed_[m]) {
            lastTestedMidi_ = m;
            if (currentStep_ == 1) {
                keyTestPassed_ = true;
                if (audio_.soundSourceMode() != SoundSourceMode::PianoDirectMonitor) {
                    synth_.noteOn(static_cast<uint8_t>(m), std::max<uint8_t>(84, keys[m].velocity));
                }
                NoteInfo ni = MusicTheory::getNoteInfo(m, false);
                setLabelText(keyTestStatusLbl_,
                             QStringLiteral("✓ 连接成功！已收到琴键信号（%1 · %2）")
                                 .arg(QString::fromStdWString(ni.nameSharp), QString::fromStdWString(ni.solfege)));
                setLabelTone(keyTestStatusLbl_, "ok");
            }
        }
        prevMidiPressed_[m] = down;
    }

    if (auto* mk = static_cast<MiniTestKeyboard*>(miniKeysWidget_)) {
        mk->setPressedState(keys, lastTestedMidi_);
    }
}

void ConnectPianoWizard::setTheme(UiTheme theme) {
    theme_ = theme;
    if (guideCard_) guideCard_->setTheme(theme);
    if (keyCard_) keyCard_->setTheme(theme);
    if (detectCard_) detectCard_->setTheme(theme);
    for (ChromeFrame* card : modeCards_) {
        if (card) card->setTheme(theme);
    }
    if (auto* mk = static_cast<MiniTestKeyboard*>(miniKeysWidget_)) {
        mk->setTheme(theme);
    }
    goToStep(currentStep_);
    update();
}

void ConnectPianoWizard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    chrome::paintBackdrop(p, QRectF(rect()), themeSpec(theme_));
}

} // namespace piano::qtui
