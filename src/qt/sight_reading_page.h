#pragma once

#include "midi_input.h"
#include "music_theory.h"
#include "theme_tokens.h"
#include "theory_guide_page.h"

#include <QWidget>
#include <array>
#include <map>
#include <random>
#include <vector>

class QLabel;
class QPushButton;
class ElaToggleSwitch;

namespace piano::qtui {

class DrillStaffWidget;

enum class DrillMode {
    SightReading = 0, // 看谱认音
    EarTraining  = 1, // 听音摸键（练耳）
    RhythmTap    = 2  // 节奏打拍
};

struct SightReadingQuestion {
    std::vector<int> targetNotes; // sorted MIDI notes
    bool preferFlats = false;
    bool forceBassClef = false;
    QString chordLabel;
};

struct RhythmEvent {
    double startBeat = 0.0; // 0.0 .. 4.0
    double durBeat = 1.0;
    bool isRest = false;
    int hitState = 0;       // 0=pending, 1=perfect, 2=ok(early/late), -1=missed
    int offsetMs = 0;
};

struct NotePerfStat {
    int attempts = 0;
    int misses = 0;
    double totalReactionMs = 0.0;
};

class SightReadingPage : public QWidget {
    Q_OBJECT
public:
    explicit SightReadingPage(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setActivePage(bool active);
    void onKeyStatesUpdated(const std::array<KeyVisualState, 128>& keys, float dt);

signals:
    void hintNotesChanged(const std::vector<int>& hintMidiNotes);
    void audioDemoRequested(const std::vector<DemoNoteEvent>& events);
    void rhythmClickRequested(bool accented);
    void noteMistakeRecorded(int midiNote);

private:
    void buildUi();
    void switchDrillMode(DrillMode mode);
    void selectLevel(int levelIndex);
    void nextQuestion();
    void playCurrentEarPrompt(bool withRefC4);
    void startRhythmAttempt();
    void generateRhythmPattern();
    void evaluateSinglePress(int pressedNote);
    void evaluateChordState(const std::array<KeyVisualState, 128>& keys);
    void recordSuccess();
    void recordMistake(int wrongNote);
    void resetStats();
    void refreshStatsUi();
    void clearHintIfNeeded();

    UiTheme theme_ = UiTheme::ObsidianDark;
    bool isActivePage_ = false;
    DrillMode drillMode_ = DrillMode::SightReading;
    int levelIndex_ = 0;

    // Sight-reading & Ear-training state
    SightReadingQuestion currentQ_;
    std::vector<int> lastQuestionNotes_;
    std::vector<int> wrongPressedNotes_;
    bool waitingAdvance_ = false;
    float advanceTimerSec_ = 0.0f;
    float questionElapsedSec_ = 0.0f;
    bool currentQuestionHadMistake_ = false;
    bool hintShownForQuestion_ = false;
    bool autoHintEnabled_ = true;
    bool showAnswerHintLabel_ = false;
    bool earPlayRefC4_ = true;

    // Rhythm Tap state
    std::vector<RhythmEvent> rhythmPattern_;
    bool rhythmRunning_ = false;
    int rhythmBpm_ = 84;
    int rhythmCountInLeft_ = 0;
    double rhythmCountInTimer_ = 0.0;
    double rhythmCurBeat_ = 0.0;
    int rhythmLastClickBeat_ = -1;
    int rhythmExtraTaps_ = 0;

    std::array<bool, 128> prevPressed_{};
    std::mt19937 rng_;

    // Stats
    int totalCompleted_ = 0;
    int totalFirstTryCorrect_ = 0;
    int currentCombo_ = 0;
    int bestCombo_ = 0;
    double totalSuccessReactionMs_ = 0.0;
    std::map<int, NotePerfStat> noteStats_;

    // UI widgets
    std::array<QPushButton*, 3> modeBtns_{};
    std::array<QPushButton*, 5> levelBtns_{};
    QPushButton* earRefBtn_ = nullptr;
    QPushButton* earReplayBtn_ = nullptr;
    QPushButton* rhythmStartBtn_ = nullptr;
    DrillStaffWidget* drillStaff_ = nullptr;
    QLabel* levelDescLbl_ = nullptr;
    QLabel* comboValLbl_ = nullptr;
    QLabel* accuracyValLbl_ = nullptr;
    QLabel* reactionValLbl_ = nullptr;
    QLabel* countValLbl_ = nullptr;
    QLabel* weakNotesLbl_ = nullptr;
    ElaToggleSwitch* autoHintSwitch_ = nullptr;
    ElaToggleSwitch* showLabelSwitch_ = nullptr;
};

} // namespace piano::qtui
