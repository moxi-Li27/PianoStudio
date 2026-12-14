#include "sight_reading_mastery.h"
#include "music_theory.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace piano {

SightReadingMasteryEngine::SightReadingMasteryEngine() {
    // 12 Circle-of-Fifths tiers paired with escalating rhythm complexity & target BPM
    struct RawTier {
        int fifths;
        const wchar_t* rhythm;
        int rhythmLvl;
        int baseBpm;
        int maxRespMs;
    };
    static constexpr RawTier kTiers[12] = {
        {  0, L"四分音符 · 中央区",       0,  60, 2600 }, // L1: C
        {  1, L"四分与二分 · 1升号",      1,  64, 2400 }, // L2: G
        { -1, L"四分与二分 · 1降号",      1,  66, 2350 }, // L3: F
        {  2, L"八分音符连奏 · 2升号",    2,  70, 2200 }, // L4: D
        { -2, L"八分音符连奏 · 2降号",    2,  72, 2150 }, // L5: Bb
        {  3, L"附点节奏 · 3升号",        3,  76, 2000 }, // L6: A
        { -3, L"附点节奏 · 3降号",        3,  78, 1950 }, // L7: Eb
        {  4, L"切分与跨度 · 4升号",      3,  82, 1850 }, // L8: E
        { -4, L"切分与跨度 · 4降号",      3,  84, 1800 }, // L9: Ab
        {  5, L"三连音与复节奏 · 5升号",  4,  88, 1700 }, // L10: B
        { -5, L"三连音与复节奏 · 5降号",  4,  90, 1650 }, // L11: Db
        { -6, L"音乐会全调视奏 · 6降号",  4,  96, 1550 }  // L12: Gb
    };

    tiers_.reserve(12);
    for (int i = 0; i < 12; ++i) {
        SightMasteryTier t{};
        t.tierIndex = i;
        t.keyFifths = kTiers[i].fifths;
        t.keyLabel = MusicTheory::keySignatureName(kTiers[i].fifths);
        t.rhythmLabel = kTiers[i].rhythm;
        t.rhythmComplexity = kTiers[i].rhythmLvl;
        t.baseBpm = kTiers[i].baseBpm;
        t.requiredStreak = 3;
        t.minAccuracyPct = 85;
        t.maxAvgResponseMs = kTiers[i].maxRespMs;
        tiers_.push_back(t);
    }
    progress_.assign(tiers_.size(), SightTierProgress{});
    unlockedTier_ = 0;
    activeTier_ = 0;
}

const SightMasteryTier& SightReadingMasteryEngine::activeTier() const {
    return tiers_[std::clamp(activeTier_, 0, tierCount() - 1)];
}

const SightTierProgress& SightReadingMasteryEngine::progressForTier(int tierIdx) const {
    return progress_[std::clamp(tierIdx, 0, tierCount() - 1)];
}

bool SightReadingMasteryEngine::setActiveTier(int tierIdx) {
    if (tierIdx < 0 || tierIdx > unlockedTier_ || tierIdx >= tierCount()) return false;
    activeTier_ = tierIdx;
    return true;
}

int SightReadingMasteryEngine::currentTargetBpm() const {
    const auto& t = activeTier();
    const auto& p = progressForTier(activeTier_);
    return std::min(144, t.baseBpm + p.speedBonusBpm);
}

std::vector<int> SightReadingMasteryEngine::activeTierScaleMidiNotes(int minMidi, int maxMidi) const {
    int fifths = activeTier().keyFifths;
    int rootPc = ((fifths * 7) % 12 + 12) % 12;
    static constexpr int kMajorIntervals[7] = { 0, 2, 4, 5, 7, 9, 11 };
    bool inKey[12]{};
    for (int iv : kMajorIntervals) inKey[(rootPc + iv) % 12] = true;

    std::vector<int> out;
    for (int m = std::max(21, minMidi); m <= std::min(108, maxMidi); ++m) {
        if (inKey[m % 12]) out.push_back(m);
    }
    return out;
}

SightMasteryOutcome SightReadingMasteryEngine::recordRoundResult(int correctCount, int totalCount, double avgResponseMs) {
    SightMasteryOutcome out{};
    const auto& tier = activeTier();
    auto& prog = progress_[activeTier_];

    totalCount = std::max(1, totalCount);
    correctCount = std::clamp(correctCount, 0, totalCount);
    int accPct = static_cast<int>(std::round(100.0 * correctCount / totalCount));

    prog.attempts++;
    prog.bestAccuracyPct = std::max(prog.bestAccuracyPct, accPct);

    bool accOk = (accPct >= tier.minAccuracyPct);
    bool speedOk = (avgResponseMs <= 0.0 || avgResponseMs <= static_cast<double>(tier.maxAvgResponseMs));

    if (accOk && speedOk) {
        out.passedRound = true;
        prog.consecutivePasses++;
        // Step up target BPM by +6 BPM on each passing round (up to +24 BPM)
        if (prog.speedBonusBpm < 24) {
            prog.speedBonusBpm = std::min(24, prog.speedBonusBpm + 6);
            out.speedIncreased = true;
        }

        if (prog.consecutivePasses >= tier.requiredStreak) {
            prog.mastered = true;
            if (activeTier_ == unlockedTier_ && unlockedTier_ + 1 < tierCount()) {
                unlockedTier_++;
                activeTier_ = unlockedTier_;
                out.unlockedNextTier = true;
                out.message = L"🎉 连续 " + std::to_wstring(tier.requiredStreak) +
                              L" 轮达标！解锁 Lv." + std::to_wstring(activeTier_ + 1) +
                              L" " + activeTier().keyLabel + L"（" + activeTier().rhythmLabel + L"）";
            } else {
                out.message = L"★ 本级已掌握！目标速度提升至 " + std::to_wstring(currentTargetBpm()) + L" BPM";
            }
        } else {
            out.message = L"✓ 本轮达标 (" + std::to_wstring(accPct) + L"%) · 连续达标 " +
                          std::to_wstring(prog.consecutivePasses) + L"/" + std::to_wstring(tier.requiredStreak) +
                          L"，提速至 " + std::to_wstring(currentTargetBpm()) + L" BPM";
        }
    } else {
        out.passedRound = false;
        prog.consecutivePasses = 0;
        if (!accOk) {
            out.message = L"本轮正确率 " + std::to_wstring(accPct) + L"%（需 ≥" +
                          std::to_wstring(tier.minAccuracyPct) + L"%），稳住后再冲级";
        } else {
            out.message = L"正确率达标但反应稍慢，继续巩固当前调号速度";
        }
    }

    out.newActiveTier = activeTier_;
    out.newUnlockedTier = unlockedTier_;
    out.newTargetBpm = currentTargetBpm();
    return out;
}

bool SightReadingMasteryEngine::loadFromFile(const std::wstring& filePath) {
    if (filePath.empty()) return false;
    std::ifstream ifs{ std::filesystem::path(filePath) };
    if (!ifs.is_open()) return false;

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string tag;
        if (!(iss >> tag)) continue;
        if (tag == "STATE") {
            int unl = 0, act = 0;
            if (iss >> unl >> act) {
                unlockedTier_ = std::clamp(unl, 0, tierCount() - 1);
                activeTier_ = std::clamp(act, 0, unlockedTier_);
            }
        } else if (tag == "TIER") {
            int idx = 0, att = 0, best = 0, streak = 0, bonus = 0, mast = 0;
            if (iss >> idx >> att >> best >> streak >> bonus >> mast) {
                if (idx >= 0 && idx < tierCount()) {
                    progress_[idx].attempts = std::max(0, att);
                    progress_[idx].bestAccuracyPct = std::clamp(best, 0, 100);
                    progress_[idx].consecutivePasses = std::max(0, streak);
                    progress_[idx].speedBonusBpm = std::clamp(bonus, 0, 36);
                    progress_[idx].mastered = (mast != 0);
                }
            }
        }
    }
    return true;
}

bool SightReadingMasteryEngine::saveToFile(const std::wstring& filePath) const {
    if (filePath.empty()) return false;
    std::ofstream ofs{ std::filesystem::path(filePath), std::ios::trunc };
    if (!ofs.is_open()) return false;

    ofs << "# PianoStudio Circle-of-Fifths Sight-Reading Mastery\n";
    ofs << "STATE " << unlockedTier_ << " " << activeTier_ << "\n";
    for (int i = 0; i < tierCount(); ++i) {
        const auto& p = progress_[i];
        ofs << "TIER " << i << " " << p.attempts << " " << p.bestAccuracyPct << " "
            << p.consecutivePasses << " " << p.speedBonusBpm << " " << (p.mastered ? 1 : 0) << "\n";
    }
    return true;
}

} // namespace piano
