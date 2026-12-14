#pragma once

#include "audio_engine.h"
#include "midi_input.h"
#include "synth_engine.h"
#include "theme_tokens.h"

#include <QDialog>
#include <array>

class QFrame;
class QLabel;
class QPaintEvent;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace piano::qtui {

class ChromeFrame;

enum class WizardMonitorChoice {
    None = 0,
    HeadphonesOnPc = 1,    // 耳机插电脑 -> PcSynth
    HeadphonesOnPiano = 2, // 耳机插电钢 -> PianoDirectMonitor
    PlayWithPcKeyboard = 3 // 先用电脑试玩 -> PcSynth + PC Keyboard Play
};

// 3-Step beginner-friendly "Connect Piano" guided setup wizard (zero technical jargon).
class ConnectPianoWizard : public QDialog {
    Q_OBJECT
public:
    ConnectPianoWizard(AudioEngine& audio,
                       PianoSynthEngine& synth,
                       MidiInputManager& midi,
                       UiTheme theme,
                       QWidget* parent = nullptr);

    WizardMonitorChoice chosenMode() const { return chosenMode_; }
    bool skipped() const { return skipped_; }
    void setTheme(UiTheme theme);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void buildStep1Cable(QWidget* page);
    void buildStep2KeyTest(QWidget* page);
    void buildStep3Monitor(QWidget* page);
    void goToStep(int stepIdx);
    void selectMonitorChoice(WizardMonitorChoice choice);
    void pollHardware();

    AudioEngine& audio_;
    PianoSynthEngine& synth_;
    MidiInputManager& midi_;
    UiTheme theme_;

    int currentStep_ = 0;
    bool keyTestPassed_ = false;
    bool skipped_ = false;
    WizardMonitorChoice chosenMode_ = WizardMonitorChoice::HeadphonesOnPc;
    std::array<bool, 128> prevMidiPressed_{};

    std::array<QLabel*, 3> stepBadges_{};
    QStackedWidget* stack_ = nullptr;

    // Step 1 widgets
    ChromeFrame* guideCard_ = nullptr;
    ChromeFrame* detectCard_ = nullptr;
    QLabel* detectStatusLbl_ = nullptr;
    QLabel* detectDeviceLbl_ = nullptr;
    QPushButton* step1NextBtn_ = nullptr;
    bool lastConnected_ = false;

    // Step 2 widgets
    ChromeFrame* keyCard_ = nullptr;
    QWidget* miniKeysWidget_ = nullptr;
    QLabel* keyTestStatusLbl_ = nullptr;
    QPushButton* step2NextBtn_ = nullptr;
    int lastTestedMidi_ = -1;

    // Step 3 widgets
    std::array<ChromeFrame*, 3> modeCards_{};
    std::array<QPushButton*, 3> modePickBtns_{};

    QTimer* pollTimer_ = nullptr;
};

} // namespace piano::qtui
