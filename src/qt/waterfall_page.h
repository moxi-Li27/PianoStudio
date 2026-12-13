#pragma once

#include "midi_input.h"
#include "sheet_music_widget.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QWidget>
#include <array>
#include <set>
#include <vector>

class QLabel;
class QPushButton;
class QSlider;
class ElaToggleSwitch;

namespace piano::qtui {

class WaterfallCanvasWidget;

enum class PracticeHandMode {
    BothHands = 0, // 双手练习
    RightOnly = 1, // 只练右手（左手自动伴奏）
    LeftOnly  = 2, // 只练左手（右手自动伴奏）
    DemoAuto  = 3  // 全曲自动示范
};

enum class PracticeViewMode {
    WaterfallOnly  = 0, // 瀑布流模式
    FullSheetScore = 1  // 整曲五线谱跟弹（纸谱全览）
};

struct RuntimeNoteState {
    bool hit = false;
    bool autoOn = false;
    bool autoOff = false;
};

class WaterfallPage : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallPage(SongLibrary& library, QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setActivePage(bool active);
    void setShowSolfege(bool solfege);
    void setAnimationsEnabled(bool enabled);

    void loadSongByIndex(int index);
    void loadCustomSong(const SongData& song, bool preferSheetView = false);
    bool importExternalScoreFile(const QString& filePath);
    void setPracticeSummaryText(const QString& summary);
    void onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal = false);
    void pauseAndRelease();
    void scrollSheetPages(int deltaPages);
    void togglePlayShortcut();
    void restartShortcut();
    void toggleViewShortcut();
    void nudgeMeasures(int deltaMeasures);

signals:
    void hintNotesChanged(const std::vector<int>& hintMidiNotes);
    void autoNoteOn(int midiNote, int velocity);
    void autoNoteOff(int midiNote);
    void countInClickRequested(bool accented);
    void statusNotice(const QString& msg, bool isWarning = false);
    void noteMistakeRecorded(int midiNote);
    void practiceStatsRequested();

private:
    void buildUi();
    void openCourseDrawer();
    void openImportScoreDialog();
    void togglePlayPause();
    void restartSong();
    void startCountInIfEnabled();
    void seekToBeat(double beat);
    void setViewMode(PracticeViewMode mode);
    void setHandMode(PracticeHandMode mode);
    void setLoopPointA();
    void setLoopPointB();
    void clearLoop();
    void loopSingleMeasure(int measureIdx);
    void resetRuntimeStatesFromBeat(double beat);
    void resetNoteStatesInRange(double startBeat, double endBeat);
    int computeFullPlaythroughNotes() const;
    void releaseAllAutoNotes();
    void updateControlLabels();
    void completeLesson();
    int findWorstMeasure(int& outMistakes) const;
    bool isHandPracticed(int hand) const;
    bool isHandAutoPlayed(int hand) const;

    SongLibrary& library_;
    UiTheme theme_ = UiTheme::ObsidianDark;
    bool isActivePage_ = false;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;

    int currentSongIndex_ = 0;
    SongData currentSong_;
    std::vector<RuntimeNoteState> noteStates_;
    std::vector<bool> repeatTaken_;
    std::vector<int> measureMistakes_;
    std::vector<int> wrongLiveNotes_;
    float wrongNoteClearTimer_ = 0.0f;

    // Transport & practice state
    PracticeViewMode viewMode_ = PracticeViewMode::WaterfallOnly;
    PracticeHandMode handMode_ = PracticeHandMode::BothHands;
    bool playing_ = false;
    bool waitMode_ = true;
    bool countInEnabled_ = true;
    bool autoSpeedTrain_ = false;
    bool adaptiveTempoEnabled_ = false;
    bool pedalPageTurn_ = false;
    bool prevSustainDown_ = false;
    float pedalTurnCooldown_ = 0.0f;
    double adaptiveFactor_ = 1.0;
    double lastAdaptiveHitBeat_ = -1.0;
    double lastAdaptiveHitTimeSec_ = 0.0;
    double practiceClockSec_ = 0.0;
    QString practiceSummaryText_;
    bool showBarLabels_ = true;
    bool lessonFinished_ = false;
    int speedPercent_ = 100; // 25..125
    double currentBeat_ = -1.5;
    double loopA_ = -1.0;
    double loopB_ = -1.0;

    // Count-in state (1 full measure audible countdown)
    int countInBeatsRemaining_ = 0;
    int countInTotalBeats_ = 4;
    double countInTimerSec_ = 0.0;

    // Timing offset indicator (Free-flow mode)
    QString timingText_;
    int timingState_ = 0;
    float timingClearTimer_ = 0.0f;

    // Accuracy & A-B speed trainer stats
    int hitCount_ = 0;
    int totalPracticedNotes_ = 0;
    int wrongPressCount_ = 0;
    int loopPassHits_ = 0;
    int loopPassWrongs_ = 0;
    int loopPassExpected_ = 0;

    std::array<bool, 128> prevPressed_{};
    std::set<int> activeAutoNotes_;
    std::vector<int> lastWaitingHints_;

    // UI widgets
    QPushButton* bookDrawerBtn_ = nullptr;
    QLabel* songTitleLbl_ = nullptr;
    QLabel* songMetaLbl_ = nullptr;
    QLabel* lessonTipLbl_ = nullptr;
    std::array<QPushButton*, 2> viewBtns_{};
    QPushButton* zoomOutBtn_ = nullptr;
    QPushButton* zoomInBtn_ = nullptr;
    QPushButton* twoPageBtn_ = nullptr;
    QPushButton* pedalTurnBtn_ = nullptr;
    QPushButton* playBtn_ = nullptr;
    std::array<QPushButton*, 4> handBtns_{};
    QPushButton* waitBtn_ = nullptr;
    QPushButton* countInBtn_ = nullptr;
    QPushButton* speedTrainBtn_ = nullptr;
    QPushButton* adaptiveBtn_ = nullptr;
    QPushButton* labelBtn_ = nullptr;
    QSlider* speedSlider_ = nullptr;
    QLabel* speedValLbl_ = nullptr;
    QPushButton* loopABtn_ = nullptr;
    QPushButton* loopBBtn_ = nullptr;
    QPushButton* loopClearBtn_ = nullptr;
    QLabel* progressLbl_ = nullptr;

    SheetMusicWidget* sheetWidget_ = nullptr;
    WaterfallCanvasWidget* canvas_ = nullptr;
};

} // namespace piano::qtui
