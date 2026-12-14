#pragma once

#include <map>
#include <string>
#include <vector>

namespace piano {

struct PracticeClip {
    std::string id;
    std::wstring name;
    int startMeasure = 0;   // 0-based inclusive
    int endMeasure = 0;     // 0-based inclusive
    int targetSpeedPct = 100;
};

struct MeasureNote {
    int measureIdx = 0;     // 0-based
    std::wstring text;
};

// Pure C++20 per-song Clips (A-B bookmarks) & Measure Notes persistence store
class PracticeBookmarkStore {
public:
    bool loadFromFile(const std::wstring& filePath);
    bool saveToFile(const std::wstring& filePath) const;

    // Clips CRUD
    std::vector<PracticeClip> clipsForSong(const std::string& songId) const;
    std::string addClip(const std::string& songId, const std::wstring& name,
                        int startMeasure, int endMeasure, int targetSpeedPct = 100);
    bool removeClip(const std::string& songId, const std::string& clipId);

    // Measure Notes CRUD (1 note per measure, empty text deletes)
    std::vector<MeasureNote> notesForSong(const std::string& songId) const;
    std::wstring measureNote(const std::string& songId, int measureIdx) const;
    void setMeasureNote(const std::string& songId, int measureIdx, const std::wstring& text);
    void removeMeasureNote(const std::string& songId, int measureIdx);

private:
    std::map<std::string, std::vector<PracticeClip>> clips_;
    std::map<std::string, std::map<int, std::wstring>> notes_;
    int nextClipSeq_ = 1;
};

} // namespace piano
