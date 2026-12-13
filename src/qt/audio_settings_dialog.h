#pragma once

#include "audio_engine.h"
#include "midi_input.h"
#include "synth_engine.h"
#include "theme_tokens.h"

#include <QDialog>
#include <vector>

class QLabel;
class ElaComboBox;
class ElaSlider;
class ElaPushButton;

namespace piano::qtui {

class AudioSettingsDialog : public QDialog {
    Q_OBJECT
public:
    AudioSettingsDialog(AudioEngine& audio,
                        PianoSynthEngine& synth,
                        MidiInputManager& midi,
                        UiTheme theme,
                        QWidget* parent = nullptr);

    void refreshDevices();

signals:
    void soundFontRequested();
    void settingsChanged(const QString& message);

private:
    void populateAudioDevices();
    void populateCaptureDevices();
    void populateMidiDevices();
    void populateSoundBanks();
    void syncUiFromEngines();

    AudioEngine& audio_;
    PianoSynthEngine& synth_;
    MidiInputManager& midi_;
    UiTheme theme_;

    ElaComboBox* sourceCombo_ = nullptr;
    QLabel* sourceHintLbl_ = nullptr;
    ElaComboBox* captureDeviceCombo_ = nullptr;
    ElaComboBox* driverCombo_ = nullptr;
    ElaComboBox* outputDeviceCombo_ = nullptr;
    ElaComboBox* midiInputCombo_ = nullptr;
    ElaPushButton* asioPanelBtn_ = nullptr;
    ElaComboBox* soundBankCombo_ = nullptr;
    ElaPushButton* loadSf2Btn_ = nullptr;
    QLabel* latencyBadge_ = nullptr;

    ElaSlider* volumeSlider_ = nullptr;
    QLabel* volumeValLbl_ = nullptr;
    ElaSlider* reverbSlider_ = nullptr;
    QLabel* reverbValLbl_ = nullptr;
    ElaComboBox* velCurveCombo_ = nullptr;
    ElaComboBox* transposeCombo_ = nullptr;

    std::vector<AudioDeviceInfo> cachedOutputs_;
    std::vector<AudioDeviceInfo> cachedCaptures_;
    std::vector<MidiDeviceInfo> cachedMidis_;
    bool syncing_ = false;
};

} // namespace piano::qtui
