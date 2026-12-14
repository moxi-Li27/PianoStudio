#pragma once

#include "midi_input.h"
#include "practice_engine.h"
#include "practice_settings_popover.h"
#include "sheet_music_widget.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QWidget>
#include <array>
#include <vector>

class QLabel;
class QStackedWidget;

namespace piano::qtui {

class WaterfallCpuCanvas;
class WaterfallGpuCanvas;

enum class PracticeViewMode {
    WaterfallOnly  = 0, // 瀑布流模式
    FullSheetScore = 1  // 整曲五线谱跟弹（纸谱全览）
};

class WaterfallPage : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallPage(SongLibrary& library, QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setActivePage(bool active);
    void setShowSolfege(bool solfege);
    void setAnimationsEnabled(bool enabled);
    void setGpuAccelerationEnabled(bool enabled);
    bool isGpuAccelerationEnabled() const { return gpuAccelEnabled_; }

    // Song & Transport API (driven by minimalist top bar & drawers)
    void loadSongByIndex(int index);
    void loadCustomSong(const SongData& song, bool preferSheetView = false);
    bool importExternalScoreFile(const QString& filePath);
    void setPracticeSummaryText(const QString& summary);
    void onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal = false);
    void pauseAndRelease();

    void togglePlayPause();
    void restartSong();
    void togglePlayShortcut();
    void restartShortcut();
    void toggleViewShortcut();
    void scrollSheetPages(int deltaPages);
    void nudgeMeasures(int deltaMeasures);

    // Practice settings & view controls
    void setViewMode(PracticeViewMode mode);
    void setHandMode(PracticeHandMode mode);
    void setWaitMode(bool enabled);
    void setCountInEnabled(bool enabled);
    void setAutoSpeedTrain(bool enabled);
    void setAdaptiveTempoEnabled(bool enabled);
    void setShowBarLabels(bool enabled);
    void setSpeedPercent(int pct);
    void stepSpeedPercent(int deltaPct);
    void setLoopPointA();
    void setLoopPointB();
    void clearLoop();
    void adjustSheetZoom(float delta);
    void setTwoPageSpread(bool enabled);
    void setPedalPageTurn(bool enabled);

    // Read-only state queries for top bar & popover sync
    int currentSongIndex() const { return currentSongIndex_; }
    bool isPlaying() const { return engine_.isPlaying(); }
    int speedPercent() const { return engine_.speedPercent(); }
    int effectiveBpm() const { return engine_.effectiveBpm(); }
    bool adaptiveTempoEnabled() const { return engine_.adaptiveTempoEnabled(); }
    PracticeHandMode handMode() const { return engine_.handMode(); }
    PracticeViewMode viewMode() const { return viewMode_; }
    PracticeSettingsSnapshot practiceSettingsSnapshot() const;

signals:
    void hintNotesChanged(const std::vector<int>& hintMidiNotes);
    void autoNoteOn(int midiNote, int velocity);
    void autoNoteOff(int midiNote);
    void countInClickRequested(bool accented);
    void statusNotice(const QString& msg, bool isWarning = false);
    void noteMistakeRecorded(int midiNote);
    void practiceStatsRequested();
    void practiceStateChanged();

private:
    void buildUi();
    void startCountInIfEnabled();
    void seekToBeat(double beat);
    void loopSingleMeasure(int measureIdx);
    void emitReleasedNotes(const std::vector<int>& notes);
    void updateInfoStrip();
    double defaultStartBeatForView() const;
    void syncActiveWaterfallCanvas();

    SongLibrary& library_;
    PracticeEngine engine_;
    UiTheme theme_ = UiTheme::ObsidianDark;
    bool isActivePage_ = false;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    bool gpuAccelEnabled_ = true;

    int currentSongIndex_ = 0;
    std::vector<int> wrongLiveNotes_;
    float wrongNoteClearTimer_ = 0.0f;

    PracticeViewMode viewMode_ = PracticeViewMode::WaterfallOnly;
    bool pedalPageTurn_ = false;
    bool prevSustainDown_ = false;
    float pedalTurnCooldown_ = 0.0f;
    QString practiceSummaryText_;
    bool showBarLabels_ = true;

    QString timingText_;
    int timingState_ = 0;
    float timingClearTimer_ = 0.0f;

    std::array<bool, 128> prevPressed_{};
    std::vector<int> lastWaitingHints_;

    // Minimal 26px read-only info strip (zero button clutter!)
    QLabel* songTitleLbl_ = nullptr;
    QLabel* lessonTipLbl_ = nullptr;
    QLabel* progressLbl_ = nullptr;

    SheetMusicWidget* sheetWidget_ = nullptr;
    QStackedWidget* waterfallStack_ = nullptr;
    WaterfallGpuCanvas* gpuCanvas_ = nullptr;
    WaterfallCpuCanvas* cpuCanvas_ = nullptr;
};

} // namespace piano::qtui
