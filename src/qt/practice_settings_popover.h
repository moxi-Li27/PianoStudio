#pragma once

#include "practice_engine.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QFrame>
#include <QString>
#include <array>
#include <vector>

class QLabel;
class QPushButton;
class QSlider;
class QVBoxLayout;

namespace piano::qtui {

class ToggleSwitch;

struct PracticeSettingsSnapshot {
    PracticeHandMode handMode = PracticeHandMode::BothHands;
    bool waitMode = true;
    bool countIn = true;
    bool autoSpeedTrain = false;
    bool adaptiveTempo = false;
    bool showBarLabels = true;
    bool isSheetView = false;
    bool isRollingView = false;
    bool twoPageSpread = true;
    bool pedalPageTurn = false;
    bool hasLoopA = false;
    bool hasLoopB = false;
    QString loopStatusText;

    // Phase 2B micro-controls & score overlays
    int transposeSemitones = 0;
    QString effectiveKeyName;
    bool swapHands = false;
    int accompanimentVolPct = 100;
    bool showNoteNames = false;
    bool showBeatCounts = false;
    bool showHeatmap = true;
    bool showLyricsAndSections = true;
    std::vector<QString> trackNames;
    std::vector<TrackHandAssignment> trackRules;

    // Phase 3B audio accompaniment track
    bool hasAudioAccompaniment = false;
    QString audioAccompanimentName;
    int audioAccompanimentVolPct = 80;
    int audioAccompanimentOffsetMs = 0;
};

// Clean Chinese popup panel attached to the top bar's "练琴设置 ▾" button.
class PracticeSettingsPopover : public QFrame {
    Q_OBJECT
public:
    explicit PracticeSettingsPopover(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void syncState(const PracticeSettingsSnapshot& st);
    void showBelow(QWidget* anchor);

signals:
    void handModeChosen(PracticeHandMode mode);
    void restartRequested();
    void waitModeToggled(bool on);
    void countInToggled(bool on);
    void autoSpeedTrainToggled(bool on);
    void adaptiveTempoToggled(bool on);
    void showLabelsToggled(bool on);
    void loopARequested();
    void loopBRequested();
    void clearLoopRequested();
    void zoomOutRequested();
    void zoomInRequested();
    void twoPageToggled(bool on);
    void pedalPageTurnToggled(bool on);

    // Phase 2B micro-controls
    void transposeStepRequested(int deltaSemitones);
    void transposeResetRequested();
    void swapHandsToggled(bool on);
    void trackAssignmentCycleRequested(int trackIndex);
    void accompanimentVolumeChanged(int pct);
    void showNoteNamesToggled(bool on);
    void showBeatCountsToggled(bool on);
    void showHeatmapToggled(bool on);
    void showLyricsToggled(bool on);
    void openClipsNotesDrawerRequested();

    // Phase 3B audio accompaniment track controls
    void importAudioAccompanimentRequested();
    void clearAudioAccompanimentRequested();
    void audioAccompanimentVolumeChanged(int pct);
    void audioAccompanimentOffsetStepRequested(int deltaMs);
    void audioAccompanimentOffsetResetRequested();

private:
    UiTheme theme_ = UiTheme::ObsidianDark;
    bool syncing_ = false;

    std::array<QPushButton*, 4> handBtns_{};
    ToggleSwitch* waitSw_ = nullptr;
    ToggleSwitch* countInSw_ = nullptr;
    ToggleSwitch* autoSpeedSw_ = nullptr;
    ToggleSwitch* adaptiveSw_ = nullptr;
    ToggleSwitch* labelsSw_ = nullptr;

    QPushButton* transposeValBtn_ = nullptr;
    ToggleSwitch* swapHandsSw_ = nullptr;
    QSlider* accompVolSlider_ = nullptr;
    QLabel* accompVolLbl_ = nullptr;
    QVBoxLayout* tracksLay_ = nullptr;

    // Phase 3B audio accompaniment controls
    QLabel* audioAccNameLbl_ = nullptr;
    QPushButton* audioAccClearBtn_ = nullptr;
    QWidget* audioAccDetailBox_ = nullptr;
    QSlider* audioAccVolSlider_ = nullptr;
    QLabel* audioAccVolLbl_ = nullptr;
    QPushButton* audioAccOffsetValBtn_ = nullptr;

    ToggleSwitch* noteNamesSw_ = nullptr;
    ToggleSwitch* beatCountsSw_ = nullptr;
    ToggleSwitch* heatmapSw_ = nullptr;
    ToggleSwitch* lyricsSw_ = nullptr;

    QLabel* loopStatusLbl_ = nullptr;
    QPushButton* loopABtn_ = nullptr;
    QPushButton* loopBBtn_ = nullptr;

    QWidget* sheetSection_ = nullptr;
    ToggleSwitch* twoPageSw_ = nullptr;
    ToggleSwitch* pedalTurnSw_ = nullptr;
};

} // namespace piano::qtui
