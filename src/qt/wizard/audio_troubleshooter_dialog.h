#pragma once

#include "audio_engine.h"
#include "midi_input.h"
#include "synth_engine.h"
#include "theme_tokens.h"

#include <QDialog>
#include <array>

class QLabel;
class QPaintEvent;
class QPushButton;
class QTimer;

namespace piano::qtui {

class ChromeFrame;

// Beginner-friendly "没声音？一键排查" diagnostic & one-click repair dialog.
class AudioTroubleshooterDialog : public QDialog {
    Q_OBJECT
public:
    AudioTroubleshooterDialog(AudioEngine& audio,
                              PianoSynthEngine& synth,
                              MidiInputManager& midi,
                              UiTheme theme,
                              QWidget* parent = nullptr);
    void setTheme(UiTheme theme);

signals:
    void openAdvancedAudioRequested();
    void settingsRepaired(const QString& notice);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void refreshDiagnostics();
    void playTestChord();

    AudioEngine& audio_;
    PianoSynthEngine& synth_;
    MidiInputManager& midi_;
    UiTheme theme_;

    QLabel* midiStatusLbl_ = nullptr;
    QLabel* midiDetailLbl_ = nullptr;

    QLabel* audioStatusLbl_ = nullptr;
    QLabel* audioDetailLbl_ = nullptr;
    QPushButton* fixDriverBtn_ = nullptr;

    QLabel* volStatusLbl_ = nullptr;
    QLabel* volDetailLbl_ = nullptr;
    QPushButton* fixVolBtn_ = nullptr;
    std::array<ChromeFrame*, 3> statusCards_{};
    ChromeFrame* testCard_ = nullptr;

    std::array<bool, 128> prevPressed_{};
    QString lastNoteName_;
    QTimer* timer_ = nullptr;
};

} // namespace piano::qtui
