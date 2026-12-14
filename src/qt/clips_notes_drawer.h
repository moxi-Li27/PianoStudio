#pragma once

#include "practice_analytics.h"
#include "practice_bookmarks.h"
#include "theme_tokens.h"

#include <QWidget>
#include <string>
#include <vector>

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QVBoxLayout;

namespace piano::qtui {

// OverlayDrawer panel for Clips (A-B bookmarks), Measure Notes,
// and Weak-Measure Heatmap + One-Click Auto-Ramp Loop generator.
class ClipsNotesDrawer : public QWidget {
    Q_OBJECT
public:
    explicit ClipsNotesDrawer(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void refreshData(const std::string& songId,
                     const QString& songTitle,
                     int totalBars,
                     int currentMeasureIdx,
                     int loopStartBar,
                     int loopEndBar,
                     int currentSpeedPct,
                     const std::vector<MeasureHeatmapCell>& heatmap,
                     const std::vector<PracticeClip>& clips,
                     const std::vector<MeasureNote>& notes,
                     const QString& accompanimentName = QString(),
                     int accompanimentOffsetMs = 0);

signals:
    void applyWeakLoopRequested(int startMeasure, int endMeasure, int startSpeedPct);
    void analyzeRecordingHeatmapRequested();
    void addClipRequested(const QString& name, int startMeasure, int endMeasure, int targetSpeedPct);
    void activateClipRequested(int startMeasure, int endMeasure, int targetSpeedPct);
    void removeClipRequested(const std::string& clipId);
    void saveMeasureNoteRequested(int measureIdx, const QString& text);
    void jumpToMeasureRequested(int measureIdx);
    void importAccompanimentRequested();
    void clearAccompanimentRequested();

private:
    UiTheme theme_ = UiTheme::ObsidianDark;
    std::string songId_;
    int totalBars_ = 1;
    int currentMeasureIdx_ = 0;
    WeakLoopRecommendation lastWeakRec_{};

    QLabel* songTitleLbl_ = nullptr;
    QLabel* weakSummaryLbl_ = nullptr;
    QPushButton* applyWeakLoopBtn_ = nullptr;

    QLineEdit* clipNameEdit_ = nullptr;
    QSpinBox* clipStartSpin_ = nullptr;
    QSpinBox* clipEndSpin_ = nullptr;
    QSpinBox* clipSpeedSpin_ = nullptr;
    QVBoxLayout* clipsListLay_ = nullptr;

    QSpinBox* noteMeasureSpin_ = nullptr;
    QLineEdit* noteTextEdit_ = nullptr;
    QVBoxLayout* notesListLay_ = nullptr;

    QLabel* accInfoLbl_ = nullptr;
    QPushButton* accClearBtn_ = nullptr;
};

} // namespace piano::qtui
