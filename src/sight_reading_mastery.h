#pragma once

#include <string>
#include <vector>

namespace piano {

struct SightMasteryTier {
    int tierIndex = 0;          // 0..11 along Circle of Fifths
    int keyFifths = 0;          // 0, +1, -1, +2, -2, +3, -3, +4, -4, +5, -5, -6
    std::wstring keyLabel;      // e.g. L"C 大调"
    std::wstring rhythmLabel;   // e.g. L"四分音符入门"
    int rhythmComplexity = 0;   // 0..4 progressive rhythm tiers
    int baseBpm = 60;
    int requiredStreak = 3;     // consecutive passing rounds to unlock next tier
    int minAccuracyPct = 85;    // passing accuracy threshold
    int maxAvgResponseMs = 2400;// passing response speed threshold
};

struct SightTierProgress {
    int attempts = 0;
    int bestAccuracyPct = 0;
    int consecutivePasses = 0;
    int speedBonusBpm = 0;      // stepped BPM increase after mastery passes
    bool mastered = false;
};

struct SightMasteryOutcome {
    bool passedRound = false;
    bool unlockedNextTier = false;
    bool speedIncreased = false;
    int newActiveTier = 0;
    int newUnlockedTier = 0;
    int newTargetBpm = 60;
    std::wstring message;
};

// Progressive Circle-of-Fifths Sight-Reading Mastery Engine (Qt-free)
class SightReadingMasteryEngine {
public:
    SightReadingMasteryEngine();

    const std::vector<SightMasteryTier>& tiers() const { return tiers_; }
    int tierCount() const { return static_cast<int>(tiers_.size()); }
    int unlockedTier() const { return unlockedTier_; }
    int activeTierIndex() const { return activeTier_; }
    const SightMasteryTier& activeTier() const;
    const SightTierProgress& progressForTier(int tierIdx) const;

    bool setActiveTier(int tierIdx);
    int currentTargetBpm() const;

    // Generate valid diatonic MIDI notes inside [minMidi, maxMidi] belonging to the active tier's key
    std::vector<int> activeTierScaleMidiNotes(int minMidi, int maxMidi) const;

    // Record a completed assessment round (e.g., 10 sight-reading prompts)
    SightMasteryOutcome recordRoundResult(int correctCount, int totalCount, double avgResponseMs);

    bool loadFromFile(const std::wstring& filePath);
    bool saveToFile(const std::wstring& filePath) const;

private:
    std::vector<SightMasteryTier> tiers_;
    std::vector<SightTierProgress> progress_;
    int unlockedTier_ = 0;
    int activeTier_ = 0;
};

} // namespace piano
