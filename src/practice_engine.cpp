#include "practice_engine.h"

#include <algorithm>
#include <cmath>

namespace piano {

void PracticeEngine::loadSong(const SongData& song, double defaultStartBeat) {
    song_ = song;
    loopA_ = -1.0;
    loopB_ = -1.0;
    playing_ = false;
    restart(defaultStartBeat);
}

std::vector<int> PracticeEngine::releaseAllAutoNotes() {
    std::vector<int> offs(activeAutoNotes_.begin(), activeAutoNotes_.end());
    activeAutoNotes_.clear();
    return offs;
}

double PracticeEngine::barBeats() const {
    double b = static_cast<double>(song_.beatsPerBar) * (4.0 / std::max(1, song_.beatUnit));
    return (b > 0.0) ? b : 4.0;
}

int PracticeEngine::transposedNote(int rawMidi) const {
    return std::clamp(rawMidi + transposeSemitones_, 21, 108);
}

bool PracticeEngine::isHandPracticed(int hand) const {
    if (handMode_ == PracticeHandMode::DemoAuto) return false;
    if (handMode_ == PracticeHandMode::BothHands) return true;
    if (handMode_ == PracticeHandMode::RightOnly) return hand == 0;
    return hand == 1;
}

bool PracticeEngine::isHandAutoPlayed(int hand) const {
    if (handMode_ == PracticeHandMode::DemoAuto) return true;
    if (handMode_ == PracticeHandMode::RightOnly) return hand == 1;
    if (handMode_ == PracticeHandMode::LeftOnly) return hand == 0;
    return false;
}

int PracticeEngine::effectiveBpm() const {
    double mult = (speedPercent_ / 100.0) * (adaptiveTempoEnabled_ ? adaptiveFactor_ : 1.0);
    return std::max(20, static_cast<int>(std::round(song_.defaultBpm * mult)));
}

int PracticeEngine::liveAccuracyPct() const {
    if (hitCount_ + wrongPressCount_ <= 0) return 100;
    return static_cast<int>(std::round(100.0 * hitCount_ / (hitCount_ + wrongPressCount_)));
}

int PracticeEngine::finalAccuracyPct() const {
    if (handMode_ == PracticeHandMode::DemoAuto || totalPracticedNotes_ <= 0) return 0;
    int denom = std::max(1, totalPracticedNotes_ + wrongPressCount_);
    return std::clamp(static_cast<int>(std::round(100.0 * hitCount_ / denom)), 0, 100);
}

int PracticeEngine::finalStarsEarned() const {
    if (handMode_ == PracticeHandMode::DemoAuto || totalPracticedNotes_ <= 0) return 0;
    int acc = finalAccuracyPct();
    return (acc >= 95) ? 3 : (acc >= 80 ? 2 : (acc >= 60 ? 1 : 0));
}

int PracticeEngine::findWorstMeasure(int& outMistakes) const {
    outMistakes = 0;
    int worstIdx = -1;
    for (size_t i = 0; i < measureMistakes_.size(); ++i) {
        if (measureMistakes_[i] > outMistakes) {
            outMistakes = measureMistakes_[i];
            worstIdx = static_cast<int>(i);
        }
    }
    return worstIdx;
}

std::wstring PracticeEngine::repeatStatusBadge(int curMeasureIdx) const {
    for (size_t r = 0; r < song_.repeats.size() && r < repeatTaken_.size(); ++r) {
        const auto& rep = song_.repeats[r];
        int maxM = std::max(rep.endMeasure, rep.volta2Start);
        if (curMeasureIdx >= rep.startMeasure && curMeasureIdx <= maxM) {
            if (!repeatTaken_[r]) {
                return L"↺ 反复段 · 第 1 / 2 遍";
            } else if (rep.volta2Start > rep.endMeasure && curMeasureIdx < rep.volta2Start) {
                return L"↺ 第 2 遍（将跳至 2. 房子）";
            } else {
                return L"↺ 反复段 · 第 2 / 2 遍";
            }
        }
    }
    return {};
}

std::vector<int> PracticeEngine::restart(double defaultStartBeat) {
    auto offs = releaseAllAutoNotes();
    finished_ = false;
    countInBeatsRemaining_ = 0;
    hitCount_ = 0;
    wrongPressCount_ = 0;
    loopPassHits_ = 0;
    loopPassWrongs_ = 0;
    adaptiveFactor_ = 1.0;
    lastAdaptiveHitBeat_ = -1.0;

    double bb = barBeats();
    int totalBars = std::max(1, static_cast<int>(std::ceil(song_.totalBeats / std::max(0.5, bb))));
    measureMistakes_.assign(totalBars, 0);
    timingSamples_.clear();
    repeatTaken_.assign(song_.repeats.size(), false);

    currentBeat_ = (loopA_ >= 0.0) ? loopA_ : defaultStartBeat;
    resetRuntimeStatesFromBeat(currentBeat_);
    totalPracticedNotes_ = computeFullPlaythroughNotes();
    return offs;
}

std::vector<int> PracticeEngine::seekToBeat(double beat) {
    auto offs = releaseAllAutoNotes();
    finished_ = false;
    countInBeatsRemaining_ = 0;
    currentBeat_ = std::clamp(beat, -1.0, std::max(0.0, song_.totalBeats));
    double bb = barBeats();
    for (size_t r = 0; r < song_.repeats.size() && r < repeatTaken_.size(); ++r) {
        if (currentBeat_ <= song_.repeats[r].startMeasure * bb + 0.02) {
            repeatTaken_[r] = false;
        }
    }
    resetRuntimeStatesFromBeat(currentBeat_);
    return offs;
}

bool PracticeEngine::startCountInIfEnabled() {
    if (!countInEnabled_ || handMode_ == PracticeHandMode::DemoAuto) {
        countInBeatsRemaining_ = 0;
        return false;
    }
    countInTotalBeats_ = std::max(1, song_.beatsPerBar);
    countInBeatsRemaining_ = countInTotalBeats_;
    countInTimerSec_ = 0.0;
    return true;
}

std::vector<int> PracticeEngine::pause() {
    playing_ = false;
    countInBeatsRemaining_ = 0;
    return releaseAllAutoNotes();
}

std::vector<int> PracticeEngine::setHandMode(PracticeHandMode mode) {
    auto offs = releaseAllAutoNotes();
    handMode_ = mode;
    resetRuntimeStatesFromBeat(currentBeat_);
    return offs;
}

void PracticeEngine::setAdaptiveTempoEnabled(bool enabled) {
    adaptiveTempoEnabled_ = enabled;
    adaptiveFactor_ = 1.0;
    lastAdaptiveHitBeat_ = -1.0;
    if (enabled) waitMode_ = false;
}

void PracticeEngine::setSpeedPercent(int pct) {
    speedPercent_ = std::clamp(pct, 25, 125);
}

void PracticeEngine::setTransposeSemitones(int semitones) {
    transposeSemitones_ = std::clamp(semitones, -12, 12);
}

void PracticeEngine::setRightHandGain(float gain) {
    rightHandGain_ = std::clamp(gain, 0.0f, 1.5f);
}

void PracticeEngine::setLeftHandGain(float gain) {
    leftHandGain_ = std::clamp(gain, 0.0f, 1.5f);
}

void PracticeEngine::setAccompanimentGain(float gain) {
    accompanimentGain_ = std::clamp(gain, 0.0f, 1.5f);
}

int PracticeEngine::setLoopPointA() {
    double bb = barBeats();
    double snapped = std::max(0.0, std::floor(std::max(0.0, currentBeat_) / bb) * bb);
    loopA_ = snapped;
    if (loopB_ <= loopA_) loopB_ = -1.0;
    return static_cast<int>(std::round(loopA_ / bb)) + 1;
}

std::pair<int, int> PracticeEngine::setLoopPointB() {
    double bb = barBeats();
    double snapped = std::ceil(std::max(bb, currentBeat_ + 0.1) / bb) * bb;
    if (loopA_ < 0.0) loopA_ = 0.0;
    loopB_ = std::min(song_.totalBeats, std::max(loopA_ + bb, snapped));
    resetRuntimeStatesFromBeat(currentBeat_);
    return {
        static_cast<int>(std::round(loopA_ / bb)) + 1,
        static_cast<int>(std::round(loopB_ / bb))
    };
}

void PracticeEngine::setLoopRange(double aBeat, double bBeat) {
    if (aBeat < 0.0 || bBeat <= aBeat) {
        clearLoop();
        return;
    }
    loopA_ = std::max(0.0, aBeat);
    loopB_ = std::min(song_.totalBeats, bBeat);
    resetRuntimeStatesFromBeat(currentBeat_);
}

void PracticeEngine::clearLoop() {
    loopA_ = -1.0;
    loopB_ = -1.0;
}

std::vector<int> PracticeEngine::loopSingleMeasure(int measureIdx, double defaultStartBeat) {
    double bb = barBeats();
    loopA_ = std::max(0.0, measureIdx * bb);
    loopB_ = std::min(song_.totalBeats, (measureIdx + 1) * bb);
    waitMode_ = true;
    return restart(defaultStartBeat);
}

void PracticeEngine::resetRuntimeStatesFromBeat(double beat) {
    noteStates_.assign(song_.notes.size(), RuntimeNoteState{});
    totalPracticedNotes_ = computeFullPlaythroughNotes();
    loopPassExpected_ = 0;
    loopPassHits_ = 0;
    loopPassWrongs_ = 0;
    for (size_t i = 0; i < song_.notes.size(); ++i) {
        const auto& n = song_.notes[i];
        if (isHandPracticed(n.hand)) {
            if (loopA_ >= 0.0 && loopB_ > loopA_ && n.startBeat >= loopA_ - 0.01 && n.startBeat < loopB_ - 0.01) {
                loopPassExpected_++;
            }
        }
        if (n.startBeat < beat - 0.02) {
            noteStates_[i].hit = true;
            noteStates_[i].autoOn = true;
            noteStates_[i].autoOff = true;
        }
    }
}

void PracticeEngine::resetNoteStatesInRange(double startBeat, double endBeat) {
    for (size_t i = 0; i < song_.notes.size(); ++i) {
        const auto& n = song_.notes[i];
        if (n.startBeat >= startBeat - 0.02 && n.startBeat < endBeat - 0.02) {
            noteStates_[i] = RuntimeNoteState{};
        }
    }
}

int PracticeEngine::computeFullPlaythroughNotes() const {
    double bb = barBeats();
    int count = 0;
    for (const auto& n : song_.notes) {
        if (!isHandPracticed(n.hand)) continue;
        count++;
        int mIdx = static_cast<int>(std::floor((n.startBeat + 1e-4) / bb));
        for (const auto& rep : song_.repeats) {
            if (mIdx >= rep.startMeasure && mIdx <= rep.endMeasure) {
                bool inVolta1 = (rep.volta1Start >= 0 && rep.volta2Start > rep.endMeasure && mIdx >= rep.volta1Start);
                if (!inVolta1) count++;
            }
        }
    }
    return count;
}

PracticeTickResult PracticeEngine::tick(const std::vector<int>& newlyPressedMidi, double dtSec) {
    PracticeTickResult res{};
    practiceClockSec_ += dtSec;

    if (!playing_ || finished_ || song_.notes.empty()) {
        return res;
    }

    double bb = barBeats();
    int curMeasureIdx = std::clamp(
        static_cast<int>(std::floor(std::max(0.0, currentBeat_) / bb)),
        0, std::max(0, static_cast<int>(measureMistakes_.size()) - 1));

    auto recordWrongNote = [&](int midi) {
        wrongPressCount_++;
        loopPassWrongs_++;
        if (curMeasureIdx >= 0 && curMeasureIdx < static_cast<int>(measureMistakes_.size())) {
            measureMistakes_[curMeasureIdx]++;
        }
        res.mistakeMidiNotes.push_back(midi);
    };

    double baseEffBpm = std::max(20.0, song_.defaultBpm * (speedPercent_ / 100.0));
    double effBpm = baseEffBpm * (adaptiveTempoEnabled_ ? adaptiveFactor_ : 1.0);
    double beatsPerSec = effBpm / 60.0;
    double beatDurSec = (60.0 / baseEffBpm) * (4.0 / std::max(1, song_.beatUnit));

    // 0. 1-Measure Audible Count-in before playback starts
    if (countInBeatsRemaining_ > 0) {
        countInTimerSec_ += dtSec;
        if (countInTimerSec_ >= beatDurSec) {
            countInTimerSec_ -= beatDurSec;
            countInBeatsRemaining_--;
            if (countInBeatsRemaining_ > 0) {
                res.countInClick = true;
                res.countInClickAccented = false;
            }
        }
        return res;
    }

    // 1. Wait Mode or Free-Flow matching
    if (waitMode_ && handMode_ != PracticeHandMode::DemoAuto) {
        std::vector<int> remainingPressed;
        for (int pressedMidi : newlyPressedMidi) {
            bool preMatched = false;
            for (size_t i = 0; i < song_.notes.size(); ++i) {
                const auto& n = song_.notes[i];
                if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                if (transposedNote(n.midiNote) == pressedMidi &&
                    n.startBeat >= currentBeat_ - 0.12 &&
                    n.startBeat <= currentBeat_ + 0.24) {
                    noteStates_[i].hit = true;
                    hitCount_++;
                    loopPassHits_++;
                    res.hitBursts.push_back({ pressedMidi, n.hand == 1 });
                    {
                        int nBar = std::max(0, static_cast<int>(std::floor((n.startBeat + 1e-4) / bb)));
                        double offsetMs = (currentBeat_ - n.startBeat) * (60000.0 / effBpm);
                        timingSamples_.push_back({ nBar, pressedMidi, offsetMs, true });
                    }

                    if (adaptiveTempoEnabled_) {
                        if (lastAdaptiveHitBeat_ >= 0.0) {
                            double dBeat = n.startBeat - lastAdaptiveHitBeat_;
                            double dtReal = practiceClockSec_ - lastAdaptiveHitTimeSec_;
                            if (dBeat >= 0.25 && dBeat <= 4.0 && dtReal >= 0.10 && dtReal <= 4.0) {
                                double expectedSec = dBeat * (60.0 / baseEffBpm);
                                double ratio = std::clamp(expectedSec / dtReal, 0.65, 1.30);
                                adaptiveFactor_ = adaptiveFactor_ * 0.72 + ratio * 0.28;
                            }
                        }
                        lastAdaptiveHitBeat_ = n.startBeat;
                        lastAdaptiveHitTimeSec_ = practiceClockSec_;
                    }
                    preMatched = true;
                    break;
                }
            }
            if (!preMatched) remainingPressed.push_back(pressedMidi);
        }

        double earliestUnhit = 1e9;
        std::vector<size_t> dueIndices;
        for (size_t i = 0; i < song_.notes.size(); ++i) {
            const auto& n = song_.notes[i];
            if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
            if (n.startBeat <= currentBeat_ + 0.05) {
                earliestUnhit = std::min(earliestUnhit, n.startBeat);
            }
        }

        if (earliestUnhit < 1e8) {
            for (size_t i = 0; i < song_.notes.size(); ++i) {
                const auto& n = song_.notes[i];
                if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                if (n.startBeat <= earliestUnhit + 0.06) dueIndices.push_back(i);
            }

            for (int pressedMidi : remainingPressed) {
                bool matched = false;
                for (size_t idx : dueIndices) {
                    if (!noteStates_[idx].hit && transposedNote(song_.notes[idx].midiNote) == pressedMidi) {
                        noteStates_[idx].hit = true;
                        hitCount_++;
                        loopPassHits_++;
                        res.hitBursts.push_back({ pressedMidi, song_.notes[idx].hand == 1 });
                        int nBar = std::max(0, static_cast<int>(std::floor((song_.notes[idx].startBeat + 1e-4) / bb)));
                        double offsetMs = (currentBeat_ - song_.notes[idx].startBeat) * (60000.0 / effBpm);
                        timingSamples_.push_back({ nBar, pressedMidi, offsetMs, true });
                        matched = true;
                        break;
                    }
                }
                if (!matched) recordWrongNote(pressedMidi);
            }

            for (size_t idx : dueIndices) {
                if (!noteStates_[idx].hit) {
                    res.isWaitingNow = true;
                    res.waitingHints.push_back(transposedNote(song_.notes[idx].midiNote));
                }
            }
            if (res.isWaitingNow) {
                currentBeat_ = std::min(currentBeat_, earliestUnhit);
            }
        } else {
            for (int pressedMidi : remainingPressed) {
                recordWrongNote(pressedMidi);
            }
        }
    } else if (!newlyPressedMidi.empty() && handMode_ != PracticeHandMode::DemoAuto) {
        for (int pressedMidi : newlyPressedMidi) {
            bool matched = false;
            for (size_t i = 0; i < song_.notes.size(); ++i) {
                const auto& n = song_.notes[i];
                if (!isHandPracticed(n.hand) || noteStates_[i].hit) continue;
                double diffBeat = currentBeat_ - n.startBeat;
                if (transposedNote(n.midiNote) == pressedMidi && std::fabs(diffBeat) <= 0.45) {
                    noteStates_[i].hit = true;
                    hitCount_++;
                    loopPassHits_++;
                    res.hitBursts.push_back({ pressedMidi, n.hand == 1 });
                    {
                        int nBar = std::max(0, static_cast<int>(std::floor((n.startBeat + 1e-4) / bb)));
                        double offsetMs = (currentBeat_ - n.startBeat) * (60000.0 / effBpm);
                        timingSamples_.push_back({ nBar, pressedMidi, offsetMs, true });
                    }

                    if (adaptiveTempoEnabled_) {
                        if (lastAdaptiveHitBeat_ >= 0.0) {
                            double dBeat = n.startBeat - lastAdaptiveHitBeat_;
                            double dtReal = practiceClockSec_ - lastAdaptiveHitTimeSec_;
                            if (dBeat >= 0.25 && dBeat <= 4.0 && dtReal >= 0.10 && dtReal <= 4.0) {
                                double expectedSec = dBeat * (60.0 / baseEffBpm);
                                double ratio = std::clamp(expectedSec / dtReal, 0.65, 1.30);
                                adaptiveFactor_ = adaptiveFactor_ * 0.72 + ratio * 0.28;
                            }
                        }
                        lastAdaptiveHitBeat_ = n.startBeat;
                        lastAdaptiveHitTimeSec_ = practiceClockSec_;
                    }

                    int diffMs = static_cast<int>(std::round(diffBeat * (60000.0 / effBpm)));
                    {
                        int nBar = std::max(0, static_cast<int>(std::floor((n.startBeat + 1e-4) / bb)));
                        timingSamples_.push_back({ nBar, pressedMidi, static_cast<double>(diffMs), true });
                    }
                    res.timingUpdated = true;
                    if (std::abs(diffMs) <= 45) {
                        res.timingText = L"节奏精准 ✓";
                        res.timingState = 0;
                    } else if (diffMs < 0) {
                        res.timingText = L"← 偏快 " + std::to_wstring(-diffMs) + L"ms";
                        res.timingState = -1;
                    } else {
                        res.timingText = L"偏慢 +" + std::to_wstring(diffMs) + L"ms →";
                        res.timingState = 1;
                    }
                    matched = true;
                    break;
                }
            }
            if (!matched) recordWrongNote(pressedMidi);
        }
    }

    // 2. Advance beat
    if (!res.isWaitingNow) {
        currentBeat_ += beatsPerSec * dtSec;
    }

    // 2.5 Check A-B Loop Wrap & Authentic Repeat Barlines (:|| & Volta 1./2.) BEFORE
    // Auto-Accompaniment triggers notes on the boundary beat!
    if (loopA_ >= 0.0 && loopB_ > loopA_ && currentBeat_ >= loopB_) {
        if (autoSpeedTrain_ && handMode_ != PracticeHandMode::DemoAuto &&
            loopPassExpected_ > 0 && speedPercent_ < 100) {
            int passDenom = std::max(1, loopPassExpected_ + loopPassWrongs_);
            int passAcc = static_cast<int>(std::round(100.0 * loopPassHits_ / passDenom));
            if (passAcc >= 90) {
                speedPercent_ = std::min(100, speedPercent_ + 5);
                res.speedChangedThisTick = true;
                res.noticeMessage = L"🔥 本遍循环命中 " + std::to_wstring(passAcc) +
                                    L"%，自动提速至 " + std::to_wstring(speedPercent_) + L"%！";
            }
        }
        auto offs = releaseAllAutoNotes();
        res.autoNoteOffs.insert(res.autoNoteOffs.end(), offs.begin(), offs.end());
        currentBeat_ = loopA_;
        resetRuntimeStatesFromBeat(currentBeat_);
    } else {
        for (size_t r = 0; r < song_.repeats.size() && r < repeatTaken_.size(); ++r) {
            const auto& rep = song_.repeats[r];
            double repStartBeat = rep.startMeasure * bb;
            double repEndBeat   = (rep.endMeasure + 1) * bb;

            // Pass 2: skip Volta 1. straight into Volta 2.!
            if (repeatTaken_[r] && rep.volta1Start >= 0 && rep.volta2Start > rep.endMeasure) {
                double v1Beat = rep.volta1Start * bb;
                double v2Beat = rep.volta2Start * bb;
                if (currentBeat_ >= v1Beat - 0.01 && currentBeat_ < v2Beat - 0.01) {
                    auto offs = releaseAllAutoNotes();
                    res.autoNoteOffs.insert(res.autoNoteOffs.end(), offs.begin(), offs.end());
                    // Mark skipped Volta 1. notes as already passed so auto-accompaniment won't fire them
                    for (size_t i = 0; i < song_.notes.size(); ++i) {
                        if (song_.notes[i].startBeat >= v1Beat - 0.02 && song_.notes[i].startBeat < v2Beat - 0.02) {
                            noteStates_[i].hit = true;
                            noteStates_[i].autoOn = true;
                            noteStates_[i].autoOff = true;
                        }
                    }
                    currentBeat_ = v2Beat;
                    resetNoteStatesInRange(v2Beat, song_.totalBeats + 1.0);
                    res.noticeMessage = L"⏭ 第 2 遍自动跳过「1. 房子」，进入「2. 房子」";
                    break;
                }
            }

            // Pass 1: reached backward repeat :|| -> jump cleanly back to ||:
            if (!repeatTaken_[r] && currentBeat_ >= repEndBeat - 0.01) {
                repeatTaken_[r] = true;
                auto offs = releaseAllAutoNotes();
                res.autoNoteOffs.insert(res.autoNoteOffs.end(), offs.begin(), offs.end());
                currentBeat_ = repStartBeat;
                resetNoteStatesInRange(repStartBeat, repEndBeat);
                res.noticeMessage = L"↺ 遇到反复记号 :||，自动回到第 " +
                                    std::to_wstring(rep.startMeasure + 1) + L" 小节弹第 2 遍";
                break;
            }
        }
    }

    // 3. Auto-Accompaniment / Demo playback
    for (size_t i = 0; i < song_.notes.size(); ++i) {
        const auto& n = song_.notes[i];
        if (!isHandAutoPlayed(n.hand)) continue;
        auto& st = noteStates_[i];
        int playedMidi = transposedNote(n.midiNote);
        if (!st.autoOn && currentBeat_ >= n.startBeat) {
            st.autoOn = true;
            float handGain = (n.hand == 0) ? rightHandGain_ : leftHandGain_;
            float effGain = handGain * accompanimentGain_;
            if (effGain > 0.01f) {
                int scaledVel = std::clamp(static_cast<int>(std::round(n.velocity * effGain)), 1, 127);
                activeAutoNotes_.insert(playedMidi);
                res.autoNoteOns.push_back({ playedMidi, scaledVel });
            }
        }
        if (st.autoOn && !st.autoOff && currentBeat_ >= n.startBeat + n.durationBeat) {
            st.autoOff = true;
            activeAutoNotes_.erase(playedMidi);
            res.autoNoteOffs.push_back(playedMidi);
        }
    }

    // 4. Lesson Completion
    if (!(loopA_ >= 0.0 && loopB_ > loopA_) && currentBeat_ >= song_.totalBeats + 0.5) {
        playing_ = false;
        finished_ = true;
        countInBeatsRemaining_ = 0;
        auto offs = releaseAllAutoNotes();
        res.autoNoteOffs.insert(res.autoNoteOffs.end(), offs.begin(), offs.end());
        res.completedThisTick = true;
        if (handMode_ != PracticeHandMode::DemoAuto && totalPracticedNotes_ > 0) {
            res.recordCompletionEligible = true;
            res.completedAccuracyPct = finalAccuracyPct();
        }
    }

    return res;
}

} // namespace piano
