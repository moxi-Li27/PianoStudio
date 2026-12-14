#include "music_theory.h"

#include <algorithm>
#include <set>

namespace piano {

namespace {

constexpr bool kBlackKey[12] = {
    false, true, false, true, false, false, true, false, true, false, true, false
};

constexpr int kDiatonicSharp[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
constexpr int kDiatonicFlat[12]  = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };

const wchar_t* kPcSharp[12] = {
    L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
};

const wchar_t* kPcFlat[12] = {
    L"C", L"Db", L"D", L"Eb", L"E", L"F", L"Gb", L"G", L"Ab", L"A", L"Bb", L"B"
};

const wchar_t* kSolfege[12] = {
    L"Do", L"Do#", L"Re", L"Re#", L"Mi", L"Fa", L"Fa#", L"Sol", L"Sol#", L"La", L"La#", L"Si"
};

struct ChordTemplate {
    const wchar_t* suffix;
    const wchar_t* cnSuffix;
    uint16_t mask; // bit i = semitone i above root (bit 0 always set)
    int priority;  // lower = preferred
};

constexpr uint16_t makeMask(std::initializer_list<int> intervals) {
    uint16_t m = 0;
    for (int iv : intervals) m |= static_cast<uint16_t>(1u << (iv % 12));
    return m;
}

const ChordTemplate kChordTemplates[] = {
    { L"",      L"大三和弦",     makeMask({0, 4, 7}),        1 },
    { L"m",     L"小三和弦",     makeMask({0, 3, 7}),        1 },
    { L"dim",   L"减三和弦",     makeMask({0, 3, 6}),        2 },
    { L"aug",   L"增三和弦",     makeMask({0, 4, 8}),        2 },
    { L"sus4",  L"挂四和弦",     makeMask({0, 5, 7}),        3 },
    { L"sus2",  L"挂二和弦",     makeMask({0, 2, 7}),        3 },
    { L"maj7",  L"大七和弦",     makeMask({0, 4, 7, 11}),    1 },
    { L"7",     L"属七和弦",     makeMask({0, 4, 7, 10}),    1 },
    { L"m7",    L"小七和弦",     makeMask({0, 3, 7, 10}),    1 },
    { L"mMaj7", L"小大七和弦",   makeMask({0, 3, 7, 11}),    2 },
    { L"dim7",  L"减七和弦",     makeMask({0, 3, 6, 9}),     2 },
    { L"m7b5",  L"半减七和弦",   makeMask({0, 3, 6, 10}),    2 },
    { L"6",     L"大六和弦",     makeMask({0, 4, 7, 9}),     3 },
    { L"m6",    L"小六和弦",     makeMask({0, 3, 7, 9}),     3 },
    { L"add9",  L"加九和弦",     makeMask({0, 2, 4, 7}),     2 },
    { L"madd9", L"小加九和弦",   makeMask({0, 2, 3, 7}),     2 },
    { L"7sus4", L"属七挂四和弦", makeMask({0, 5, 7, 10}),    3 },
    { L"9",     L"属九和弦",     makeMask({0, 2, 4, 7, 10}), 2 },
    { L"maj9",  L"大九和弦",     makeMask({0, 2, 4, 7, 11}), 2 },
    { L"m9",    L"小九和弦",     makeMask({0, 2, 3, 7, 10}), 2 },
    { L"5",     L"强力和弦(五度)", makeMask({0, 7}),         5 },
};

} // namespace

bool MusicTheory::isBlackKey(int midiNote) {
    int pc = ((midiNote % 12) + 12) % 12;
    return kBlackKey[pc];
}

int MusicTheory::getDiatonicStep(int midiNote, bool preferFlats) {
    int octave = (midiNote / 12) - 1;
    int pc = ((midiNote % 12) + 12) % 12;
    int step = preferFlats ? kDiatonicFlat[pc] : kDiatonicSharp[pc];
    return octave * 7 + step;
}

int MusicTheory::getAccidental(int midiNote, bool preferFlats) {
    int pc = ((midiNote % 12) + 12) % 12;
    if (!kBlackKey[pc]) return 0;
    return preferFlats ? -1 : 1;
}

std::wstring MusicTheory::pitchClassName(int pc, bool preferFlats) {
    pc = ((pc % 12) + 12) % 12;
    return preferFlats ? kPcFlat[pc] : kPcSharp[pc];
}

std::wstring MusicTheory::solfegeName(int pc) {
    pc = ((pc % 12) + 12) % 12;
    return kSolfege[pc];
}

NoteInfo MusicTheory::getNoteInfo(int midiNote, bool preferFlats) {
    NoteInfo info{};
    info.midiNote = midiNote;
    info.pitchClass = ((midiNote % 12) + 12) % 12;
    info.octave = (midiNote / 12) - 1;
    info.isBlackKey = kBlackKey[info.pitchClass];
    info.isSharp = info.isBlackKey && !preferFlats;
    info.diatonicStep = getDiatonicStep(midiNote, preferFlats);

    std::wstring octStr = std::to_wstring(info.octave);
    info.nameSharp = std::wstring(kPcSharp[info.pitchClass]) + octStr;
    info.nameFlat  = std::wstring(kPcFlat[info.pitchClass]) + octStr;
    info.solfege   = kSolfege[info.pitchClass];
    return info;
}

ChordResult MusicTheory::detectChord(const std::vector<int>& activeMidiNotes, bool preferFlats) {
    ChordResult res{};
    if (activeMidiNotes.empty()) return res;

    std::vector<int> sorted = activeMidiNotes;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

    int bassPc = ((sorted.front() % 12) + 12) % 12;

    std::vector<int> uniquePcs;
    uint16_t absMask = 0;
    for (int n : sorted) {
        int pc = ((n % 12) + 12) % 12;
        if (!(absMask & (1u << pc))) {
            absMask |= static_cast<uint16_t>(1u << pc);
            uniquePcs.push_back(pc);
        }
    }

    // Build note list string
    for (size_t i = 0; i < uniquePcs.size(); ++i) {
        if (i > 0) res.noteList += L" · ";
        res.noteList += pitchClassName(uniquePcs[i], preferFlats);
    }

    if (uniquePcs.size() == 1) {
        NoteInfo ni = getNoteInfo(sorted.front(), preferFlats);
        res.valid = true;
        res.rootPc = bassPc;
        res.symbol = preferFlats ? ni.nameFlat : ni.nameSharp;
        res.chineseName = L"单音 · " + ni.solfege;
        return res;
    }

    int bestScore = 999999;
    int bestRoot = -1;
    const ChordTemplate* bestTpl = nullptr;

    for (int root : uniquePcs) {
        uint16_t relMask = 0;
        for (int pc : uniquePcs) {
            int iv = (pc - root + 12) % 12;
            relMask |= static_cast<uint16_t>(1u << iv);
        }
        for (const auto& tpl : kChordTemplates) {
            if (tpl.mask == relMask) {
                int score = tpl.priority * 10 + (root == bassPc ? 0 : 15);
                if (score < bestScore) {
                    bestScore = score;
                    bestRoot = root;
                    bestTpl = &tpl;
                }
            }
        }
    }

    if (bestTpl) {
        res.valid = true;
        res.rootPc = bestRoot;
        std::wstring rootStr = pitchClassName(bestRoot, preferFlats);
        res.symbol = rootStr + bestTpl->suffix;
        res.chineseName = rootStr + L" " + bestTpl->cnSuffix;
        if (bestRoot != bassPc) {
            std::wstring bassStr = pitchClassName(bassPc, preferFlats);
            res.symbol += L"/" + bassStr;
            res.chineseName += L" (转位低音 " + bassStr + L")";
        }
        return res;
    }

    // Fallback: interval description for 2 distinct pitch classes
    if (uniquePcs.size() == 2) {
        int iv = (uniquePcs[1] - uniquePcs[0] + 12) % 12;
        static const wchar_t* kIntervals[12] = {
            L"同度", L"小二度", L"大二度", L"小三度", L"大三度", L"纯四度",
            L"增四/减五度", L"纯五度", L"小六度", L"大六度", L"小七度", L"大七度"
        };
        res.valid = true;
        res.rootPc = bassPc;
        res.symbol = pitchClassName(uniquePcs[0], preferFlats) + L" + " + pitchClassName(uniquePcs[1], preferFlats);
        res.chineseName = std::wstring(L"双音音程 · ") + kIntervals[iv];
        return res;
    }

    // Unrecognized complex cluster
    res.valid = true;
    res.rootPc = bassPc;
    res.symbol = res.noteList;
    res.chineseName = L"复合音组";
    return res;
}

const std::vector<ScalePreset>& MusicTheory::getScalePresets() {
    static std::vector<ScalePreset> presets = []() {
        std::vector<ScalePreset> list;

        auto addScale = [&](const wchar_t* name, const wchar_t* shortName, int root, bool minor, bool flats) {
            ScalePreset sp{};
            sp.name = name;
            sp.shortName = shortName;
            sp.rootPc = root;
            sp.isMinor = minor;
            sp.preferFlats = flats;
            sp.pitchClasses.fill(false);
            if (root >= 0) {
                static const int kMajorSteps[7] = {0, 2, 4, 5, 7, 9, 11};
                static const int kMinorSteps[7] = {0, 2, 3, 5, 7, 8, 10};
                const int* steps = minor ? kMinorSteps : kMajorSteps;
                for (int i = 0; i < 7; ++i) {
                    sp.pitchClasses[(root + steps[i]) % 12] = true;
                }
            }
            list.push_back(sp);
        };

        addScale(L"关闭音阶辅助", L"无音阶", -1, false, false);
        addScale(L"C 大调 (全白键)", L"C大调", 0, false, false);
        addScale(L"G 大调 (1升 F#)", L"G大调", 7, false, false);
        addScale(L"D 大调 (2升 F#C#)", L"D大调", 2, false, false);
        addScale(L"A 大调 (3升)", L"A大调", 9, false, false);
        addScale(L"E 大调 (4升)", L"E大调", 4, false, false);
        addScale(L"F 大调 (1降 Bb)", L"F大调", 5, false, true);
        addScale(L"Bb 大调 (2降 BbEb)", L"Bb大调", 10, false, true);
        addScale(L"Eb 大调 (3降)", L"Eb大调", 3, false, true);
        addScale(L"A 自然小调 (全白键)", L"A小调", 9, true, false);
        addScale(L"E 自然小调 (1升)", L"E小调", 4, true, false);
        addScale(L"D 自然小调 (1降)", L"D小调", 2, true, true);
        addScale(L"C 自然小调 (3降)", L"C小调", 0, true, true);
        return list;
    }();
    return presets;
}

bool MusicTheory::isNoteInScale(int midiNote, int scaleIndex) {
    const auto& presets = getScalePresets();
    if (scaleIndex <= 0 || scaleIndex >= static_cast<int>(presets.size())) return false;
    int pc = ((midiNote % 12) + 12) % 12;
    return presets[scaleIndex].pitchClasses[pc];
}

int MusicTheory::transposedKeyFifths(int origFifths, int semitones) {
    int clampedOrig = std::clamp(origFifths, -7, 7);
    if (semitones == 0) return clampedOrig;
    int origRootPc = ((clampedOrig * 7) % 12 + 12) % 12;
    int newRootPc = ((origRootPc + semitones) % 12 + 12) % 12;
    // Canonical Circle-of-Fifths mapping minimizing accidentals ([-6..+6])
    static constexpr int kPcToFifths[12] = {
        0,  // C
       -5,  // Db
        2,  // D
       -3,  // Eb
        4,  // E
       -1,  // F
        6,  // F# (or Gb if flat-oriented)
        1,  // G
       -4,  // Ab
        3,  // A
       -2,  // Bb
        5   // B
    };
    if (newRootPc == 6 && clampedOrig < 0) return -6; // Gb major when coming from flat key
    return kPcToFifths[newRootPc];
}

std::wstring MusicTheory::keySignatureName(int fifths) {
    int f = std::clamp(fifths, -7, 7);
    switch (f) {
        case -7: return L"Cb 大调 (7降)";
        case -6: return L"Gb 大调 (6降)";
        case -5: return L"Db 大调 (5降)";
        case -4: return L"Ab 大调 (4降)";
        case -3: return L"Eb 大调 (3降)";
        case -2: return L"Bb 大调 (2降)";
        case -1: return L"F 大调 (1降)";
        case  0: return L"C 大调";
        case  1: return L"G 大调 (1升)";
        case  2: return L"D 大调 (2升)";
        case  3: return L"A 大调 (3升)";
        case  4: return L"E 大调 (4升)";
        case  5: return L"B 大调 (5升)";
        case  6: return L"F# 大调 (6升)";
        case  7: return L"C# 大调 (7升)";
        default: return L"C 大调";
    }
}

} // namespace piano
