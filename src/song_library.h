#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace piano {

struct SongNote {
    int midiNote = 60;       // 21..108
    int velocity = 86;       // 1..127
    double startBeat = 0.0;  // in quarter-note beats (0-based)
    double durationBeat = 1.0;
    int hand = 0;            // 0 = Right (Treble), 1 = Left (Bass)
    int finger = 0;          // 0 = none, 1..5 suggested fingering
    int trackIndex = 0;      // 0-based source track / staff index for manual hand reassignment
};

struct RepeatSection {
    int startMeasure = 0;   // 0-based inclusive measure with ||: (0 = from beginning)
    int endMeasure = 0;     // 0-based inclusive measure with :||
    int volta1Start = -1;   // optional 1st ending start measure (-1 = no volta)
    int volta2Start = -1;   // optional 2nd ending start measure (-1 = no volta)
};

struct DynamicMark {
    double beat = 0.0;      // 0-based quarter-note beat
    std::wstring text;      // e.g. L"pp", L"p", L"mp", L"mf", L"f", L"ff"
};

struct SongLyric {
    double beat = 0.0;
    std::wstring text;
};

struct SongSection {
    int measureIdx = 0;
    std::wstring label;
};

enum class TrackHandAssignment {
    Auto = 0,      // 保持原谱默认分配
    RightHand = 1, // 强制归入右手
    LeftHand = 2,  // 强制归入左手
    Mute = 3       // 静音/排除该音轨
};

struct SongData {
    std::string id;
    std::wstring title;
    std::wstring bookTitle;
    std::wstring lessonTip;
    int bookIndex = 0;       // 0=第一册, 1=第二册, 2=第三册, 3=自定义教材
    int defaultBpm = 90;
    int beatsPerBar = 4;
    int beatUnit = 4;
    int keyFifths = 0;       // -7..+7 (0=C, +1=G, -1=F, etc.)
    double totalBeats = 16.0;
    bool isExternalMidi = false;
    std::wstring filePath;
    std::vector<SongNote> notes;
    std::vector<RepeatSection> repeats;
    std::vector<DynamicMark> dynamics;
    std::vector<SongLyric> lyrics;
    std::vector<SongSection> sections;
    std::vector<std::wstring> trackNames;
};

// Pure non-mutating track-to-hand reassignment (with optional global Left/Right swap)
SongData applyTrackHandReassignment(const SongData& source,
                                    const std::vector<TrackHandAssignment>& rules,
                                    bool swapHands = false);

struct LessonProgress {
    int stars = 0;           // 0..3
    int bestAccuracy = 0;    // 0..100
    int completions = 0;
};

class SongLibrary {
public:
    SongLibrary();

    // Load built-in 3-book curriculum + scan songsDir for .mid files
    void reload(const std::wstring& songsDir, const std::wstring& progressFile);

    const std::vector<SongData>& songs() const { return songs_; }
    const SongData* findById(const std::string& id) const;

    // Import/parse a single external score (.mid, .midi, .musicxml, .xml, .mxl)
    bool loadExternalScore(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const;
    bool loadExternalMidi(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const;
    bool loadExternalMusicXml(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const;
    int addOrUpdateExternalSong(const SongData& song);

    // Progress tracking
    LessonProgress getProgress(const std::string& songId) const;
    void recordCompletion(const std::string& songId, int accuracyPct);

    std::wstring songsDirectory() const { return songsDir_; }

private:
    void buildCurriculum();
    void scanSongsFolder(const std::wstring& rootDir);
    void loadProgressFile();
    void saveProgressFile() const;

    std::vector<SongData> songs_;
    std::map<std::string, LessonProgress> progress_;
    std::wstring songsDir_;
    std::wstring progressFile_;
};

} // namespace piano
