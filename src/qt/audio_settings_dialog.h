#pragma once

#include "audio_engine.h"
#include "midi_input.h"
#include "synth_engine.h"
#include "theme_tokens.h"

#include <QDialog>
#include <vector>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

namespace piano::qtui {

class ToggleSwitch;

class AudioSettingsDialog : public QDialog {
    Q_OBJECT
public:
    AudioSettingsDialog(AudioEngine& audio,
                        PianoSynthEngine& synth,
                        MidiInputManager& midi,
                        UiTheme theme,
                        bool waterfallGpuEnabled = true,
                        QWidget* parent = nullptr);

    void refreshDevices();
    void setTheme(UiTheme theme);

signals:
    void soundFontRequested();
    void pluginManagerRequested();
    void settingsChanged(const QString& message);
    void waterfallGpuToggled(bool enabled);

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

    QComboBox* sourceCombo_ = nullptr;
    QLabel* sourceHintLbl_ = nullptr;
    QComboBox* captureDeviceCombo_ = nullptr;
    QComboBox* driverCombo_ = nullptr;
    QComboBox* outputDeviceCombo_ = nullptr;
    QComboBox* midiInputCombo_ = nullptr;
    QPushButton* asioPanelBtn_ = nullptr;
    QComboBox* soundBankCombo_ = nullptr;
    QPushButton* loadSf2Btn_ = nullptr;
    QPushButton* pluginMgrBtn_ = nullptr;
    QLabel* latencyBadge_ = nullptr;

    QSlider* volumeSlider_ = nullptr;
    QLabel* volumeValLbl_ = nullptr;
    QSlider* reverbSlider_ = nullptr;
    QLabel* reverbValLbl_ = nullptr;
    QComboBox* velCurveCombo_ = nullptr;
    QComboBox* transposeCombo_ = nullptr;
    ToggleSwitch* gpuWaterfallSwitch_ = nullptr;

    std::vector<AudioDeviceInfo> cachedOutputs_;
    std::vector<AudioDeviceInfo> cachedCaptures_;
    std::vector<MidiDeviceInfo> cachedMidis_;
    bool syncing_ = false;
};

} // namespace piano::qtui
