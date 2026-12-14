#pragma once

#include "hardware_expression.h"
#include "theme_tokens.h"

#include <QDialog>
#include <array>

class QLabel;
class QProgressBar;
class QPushButton;

namespace piano::qtui {

class VelocityCurveWidget;

// Hardware & Feel Settings Dialog:
// 1. Visual Velocity Curve Calibrator (5 presets + draggable custom spline + live hit monitor)
// 2. Live 3-Pedal Monitor (Una Corda / Sostenuto / Continuous Half-Pedal Damper)
// 3. Adaptive Keyboard Size Selector (25 / 37 / 49 / 61 / 73 / 88 keys)
class HardwareSettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit HardwareSettingsDialog(UiTheme theme,
                                    const VelocityCurveProfile& currentProfile,
                                    int currentKeyCount,
                                    QWidget* parent = nullptr);

    void updateLivePedals(const PedalState& pedals);
    void notifyLiveVelocity(int rawVel, int mappedVel);
    void setTheme(UiTheme theme);

signals:
    void velocityProfileChanged(const VelocityCurveProfile& profile);
    void keyboardKeyCountChanged(int keyCount);

private:
    void selectPreset(VelocityPreset preset, bool emitSignal = true);
    void selectKeyCount(int keyCount, bool emitSignal = true);

    UiTheme theme_ = UiTheme::ConcertDark;
    VelocityCurveProfile profile_{};
    int keyCount_ = 88;

    VelocityCurveWidget* curveWidget_ = nullptr;
    QLabel* liveVelLbl_ = nullptr;
    std::array<QPushButton*, 5> presetBtns_{};
    std::array<QPushButton*, 6> keySizeBtns_{};

    QProgressBar* softBar_ = nullptr;
    QProgressBar* sostBar_ = nullptr;
    QProgressBar* damperBar_ = nullptr;
    QLabel* damperStateLbl_ = nullptr;
};

} // namespace piano::qtui
