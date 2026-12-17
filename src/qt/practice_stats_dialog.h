#pragma once

#include "song_library.h"
#include "theme_tokens.h"

#include <QDialog>
#include <QString>
#include <array>
#include <utility>
#include <vector>

namespace piano::qtui {

class DailyBarChartWidget;
class HeatmapKeyboardWidget;

struct PracticeStatsSnapshot {
    double todaySec = 0.0;
    int streakDays = 1;
    int totalNotes = 0;
    std::vector<std::pair<QString, double>> last7Days; // (label "MM/DD", minutes)
    std::array<int, 128> noteErrors{};
};

class PracticeStatsDialog : public QDialog {
    Q_OBJECT
public:
    PracticeStatsDialog(const PracticeStatsSnapshot& snap,
                        const SongLibrary& library,
                        UiTheme theme,
                        QWidget* parent = nullptr);
    void setTheme(UiTheme theme);

signals:
    void resetMistakesRequested();

private:
    UiTheme theme_;
    DailyBarChartWidget* chartWidget_ = nullptr;
    HeatmapKeyboardWidget* heatWidget_ = nullptr;
};

} // namespace piano::qtui
