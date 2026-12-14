#pragma once

#include "music_theory.h"
#include "song_library.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace piano {

enum class PracticeHandMode {
    BothHands = 0, // 双手练习
    RightOnly = 1, // 只练右手（左手自动伴奏）
    LeftOnly  = 2, // 只练左手（右手自动伴奏）
    DemoAuto  = 3  // 全曲自动示范
};

struct RuntimeNoteState {
    bool hit = false;
    bool autoOn = false;
    bool autoOff = false;
};

struct NoteTimingSample {
    int measureIdx = 0;
    int midiNote = 60;
    double timingOffsetMs = 0.0; // negative = early (抢拍), positive = late (拖拍)
    bool hit = true;
};

struct PracticeTickResult {
    std::vector<std::pair<int, int>> autoNoteOns; // { midiNote, velocity }
    std::vector<int> autoNoteOffs;
    std::vector<std::pair<int, bool>> hitBursts;  // { midiNote, isLeftHand }
    std::vector<int> mistakeMidiNotes;
    std::vector<int> waitingHints;

    bool isWaitingNow = false;
    bool countInClick = false;
    bool countInClickAccented = false;

    bool completedThisTick = false;
    bool recordCompletionEligible = false;
    int completedAccuracyPct = 0;

    bool speedChangedThisTick = false;

    bool timingUpdated = false;
    std::wstring timingText;
    int timingState = 0; // -1 early, 0 exact, +1 late

    std::wstring noticeMessage;
    bool noticeIsWarning = false;
};

// Pure C++20 Qt-free practice state machine (Play/Pause/Wait/Free-Flow/
// Hand-Split/A-B Loop/Progressive Speed/Adaptive Tempo/Repeats & Volta/Transpose).
class PracticeEngine {
public:
    PracticeEngine() = default;

    void loadSong(const SongData& song, double defaultStartBeat = -1.0);
    std::vector<int> restart(double defaultStartBeat = -1.0);
    std::vector<int> seekToBeat(double beat);

    // Transport control (returns count-in click requested or released auto-notes)
    bool startCountInIfEnabled();
    std::vector<int> pause();
    void setPlaying(bool playing) { playing_ = playing; }

    // Mode & settings
    std::vector<int> setHandMode(PracticeHandMode mode);
    void setWaitMode(bool enabled) { waitMode_ = enabled; }
    void setCountInEnabled(bool enabled) { countInEnabled_ = enabled; }
    void setAutoSpeedTrain(bool enabled) { autoSpeedTrain_ = enabled; }
    void setAdaptiveTempoEnabled(bool enabled);
    void setSpeedPercent(int pct);
    void setTransposeSemitones(int semitones);
    void setRightHandGain(float gain);
    void setLeftHandGain(float gain);
    void setAccompanimentGain(float gain);

    // A-B Loop
    int setLoopPointA(); // returns 1-based measure index
    std::pair<int, int> setLoopPointB(); // returns {startBar, endBar} (1-based)
    void setLoopRange(double aBeat, double bBeat);
    void clearLoop();
    std::vector<int> loopSingleMeasure(int measureIdx, double defaultStartBeat = -1.0);

    // Advance one simulation step
    PracticeTickResult tick(const std::vector<int>& newlyPressedMidi, double dtSec);

    // Helpers
    int transposedNote(int rawMidi) const;
    int effectiveKeyFifths() const { return MusicTheory::transposedKeyFifths(song_.keyFifths, transposeSemitones_); }
    double barBeats() const;
    bool isHandPracticed(int hand) const;
    bool isHandAutoPlayed(int hand) const;
    int effectiveBpm() const;
    int liveAccuracyPct() const;
    int finalAccuracyPct() const;
    int finalStarsEarned() const;
    int findWorstMeasure(int& outMistakes) const;
    std::wstring repeatStatusBadge(int curMeasureIdx) const;

    // Read-only state accessors
    const SongData& song() const { return song_; }
    const std::vector<RuntimeNoteState>& noteStates() const { return noteStates_; }
    const std::vector<bool>& repeatTaken() const { return repeatTaken_; }
    const std::vector<int>& measureMistakes() const { return measureMistakes_; }
    const std::vector<NoteTimingSample>& timingSamples() const { return timingSamples_; }
    float rightHandGain() const { return rightHandGain_; }
    float leftHandGain() const { return leftHandGain_; }
    float accompanimentGain() const { return accompanimentGain_; }
    PracticeHandMode handMode() const { return handMode_; }
    bool isPlaying() const { return playing_; }
    bool isFinished() const { return finished_; }
    bool waitMode() const { return waitMode_; }
    bool countInEnabled() const { return countInEnabled_; }
    bool autoSpeedTrain() const { return autoSpeedTrain_; }
    bool adaptiveTempoEnabled() const { return adaptiveTempoEnabled_; }
    int speedPercent() const { return speedPercent_; }
    int transposeSemitones() const { return transposeSemitones_; }
    double adaptiveFactor() const { return adaptiveFactor_; }
    double currentBeat() const { return currentBeat_; }
    double loopA() const { return loopA_; }
    double loopB() const { return loopB_; }
    int countInBeatsRemaining() const { return countInBeatsRemaining_; }
    int hitCount() const { return hitCount_; }
    int wrongPressCount() const { return wrongPressCount_; }
    int totalPracticedNotes() const { return totalPracticedNotes_; }

private:
    void resetRuntimeStatesFromBeat(double beat);
    void resetNoteStatesInRange(double startBeat, double endBeat);
    int computeFullPlaythroughNotes() const;
    std::vector<int> releaseAllAutoNotes();

    SongData song_{};
    std::vector<RuntimeNoteState> noteStates_;
    std::vector<bool> repeatTaken_;
    std::vector<int> measureMistakes_;
    std::vector<NoteTimingSample> timingSamples_;

    float rightHandGain_ = 1.0f;
    float leftHandGain_ = 1.0f;
    float accompanimentGain_ = 1.0f;

    PracticeHandMode handMode_ = PracticeHandMode::BothHands;
    bool playing_ = false;
    bool waitMode_ = true;
    bool countInEnabled_ = true;
    bool autoSpeedTrain_ = false;
    bool adaptiveTempoEnabled_ = false;
    bool finished_ = false;

    int speedPercent_ = 100;
    int transposeSemitones_ = 0;
    double adaptiveFactor_ = 1.0;
    double lastAdaptiveHitBeat_ = -1.0;
    double lastAdaptiveHitTimeSec_ = 0.0;
    double practiceClockSec_ = 0.0;

    double currentBeat_ = -1.5;
    double loopA_ = -1.0;
    double loopB_ = -1.0;

    int countInBeatsRemaining_ = 0;
    int countInTotalBeats_ = 4;
    double countInTimerSec_ = 0.0;

    int hitCount_ = 0;
    int totalPracticedNotes_ = 0;
    int wrongPressCount_ = 0;
    int loopPassHits_ = 0;
    int loopPassWrongs_ = 0;
    int loopPassExpected_ = 0;

    std::set<int> activeAutoNotes_;
};

} // namespace piano
