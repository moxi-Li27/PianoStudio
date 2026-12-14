#pragma once

#include "practice_engine.h"
#include "theme_tokens.h"

#include <QFrame>
#include <QString>
#include <array>

class QLabel;
class QPushButton;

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
    bool twoPageSpread = true;
    bool pedalPageTurn = false;
    bool hasLoopA = false;
    bool hasLoopB = false;
    QString loopStatusText;
};

// Clean Chinese popup panel attached to the top bar's "练琴设置 ▾" button.
// Houses all practice-mode controls in Phase 2A and serves as the unified mount point for Phase 2B.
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

private:
    UiTheme theme_ = UiTheme::ObsidianDark;
    bool syncing_ = false;

    std::array<QPushButton*, 4> handBtns_{};
    ToggleSwitch* waitSw_ = nullptr;
    ToggleSwitch* countInSw_ = nullptr;
    ToggleSwitch* autoSpeedSw_ = nullptr;
    ToggleSwitch* adaptiveSw_ = nullptr;
    ToggleSwitch* labelsSw_ = nullptr;

    QLabel* loopStatusLbl_ = nullptr;
    QPushButton* loopABtn_ = nullptr;
    QPushButton* loopBBtn_ = nullptr;

    QWidget* sheetSection_ = nullptr;
    ToggleSwitch* twoPageSw_ = nullptr;
    ToggleSwitch* pedalTurnSw_ = nullptr;
};

} // namespace piano::qtui
