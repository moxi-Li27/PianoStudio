#include "practice_bookmarks.h"
#include "song_utils.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace piano {

namespace {

std::string escapeField(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else out.push_back(c);
    }
    return out;
}

std::string unescapeField(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            if (n == 't') out.push_back('\t');
            else if (n == 'n') out.push_back('\n');
            else out.push_back(n);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> cols;
    size_t start = 0;
    while (true) {
        size_t pos = line.find('\t', start);
        if (pos == std::string::npos) {
            cols.push_back(line.substr(start));
            break;
        }
        cols.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return cols;
}

} // namespace

bool PracticeBookmarkStore::loadFromFile(const std::wstring& filePath) {
    clips_.clear();
    notes_.clear();
    nextClipSeq_ = 1;
    if (filePath.empty()) return false;

    std::ifstream ifs{ std::filesystem::path(filePath) };
    if (!ifs.is_open()) return false;

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto cols = splitTabs(line);
        if (cols.empty()) continue;

        if (cols[0] == "CLIP" && cols.size() >= 7) {
            PracticeClip c{};
            std::string songId = unescapeField(cols[1]);
            c.id = unescapeField(cols[2]);
            try {
                c.startMeasure = std::max(0, std::stoi(cols[3]));
                c.endMeasure = std::max(c.startMeasure, std::stoi(cols[4]));
                c.targetSpeedPct = std::clamp(std::stoi(cols[5]), 25, 125);
            } catch (...) {
                continue;
            }
            c.name = utf8ToWide(unescapeField(cols[6]));
            clips_[songId].push_back(c);
            nextClipSeq_++;
        } else if (cols[0] == "NOTE" && cols.size() >= 4) {
            std::string songId = unescapeField(cols[1]);
            int mIdx = 0;
            try {
                mIdx = std::max(0, std::stoi(cols[2]));
            } catch (...) {
                continue;
            }
            std::wstring txt = utf8ToWide(unescapeField(cols[3]));
            if (!txt.empty()) {
                notes_[songId][mIdx] = txt;
            }
        }
    }
    return true;
}

bool PracticeBookmarkStore::saveToFile(const std::wstring& filePath) const {
    if (filePath.empty()) return false;
    std::ofstream ofs{ std::filesystem::path(filePath), std::ios::trunc };
    if (!ofs.is_open()) return false;

    ofs << "# PianoStudio Practice Clips & Measure Notes (UTF-8 TSV)\n";
    for (const auto& [songId, list] : clips_) {
        for (const auto& c : list) {
            ofs << "CLIP\t"
                << escapeField(songId) << "\t"
                << escapeField(c.id) << "\t"
                << c.startMeasure << "\t"
                << c.endMeasure << "\t"
                << c.targetSpeedPct << "\t"
                << escapeField(wideToUtf8(c.name)) << "\n";
        }
    }
    for (const auto& [songId, mMap] : notes_) {
        for (const auto& [mIdx, txt] : mMap) {
            if (txt.empty()) continue;
            ofs << "NOTE\t"
                << escapeField(songId) << "\t"
                << mIdx << "\t"
                << escapeField(wideToUtf8(txt)) << "\n";
        }
    }
    return true;
}

std::vector<PracticeClip> PracticeBookmarkStore::clipsForSong(const std::string& songId) const {
    auto it = clips_.find(songId);
    return (it != clips_.end()) ? it->second : std::vector<PracticeClip>{};
}

std::string PracticeBookmarkStore::addClip(const std::string& songId, const std::wstring& name,
                                           int startMeasure, int endMeasure, int targetSpeedPct) {
    if (startMeasure > endMeasure) std::swap(startMeasure, endMeasure);
    startMeasure = std::max(0, startMeasure);
    endMeasure = std::max(startMeasure, endMeasure);

    PracticeClip c{};
    c.id = "clip_" + std::to_string(nextClipSeq_++);
    c.name = name.empty()
        ? (L"片段 第 " + std::to_wstring(startMeasure + 1) + L"–" + std::to_wstring(endMeasure + 1) + L" 小节")
        : name;
    c.startMeasure = startMeasure;
    c.endMeasure = endMeasure;
    c.targetSpeedPct = std::clamp(targetSpeedPct, 25, 125);
    clips_[songId].push_back(c);
    return c.id;
}

bool PracticeBookmarkStore::removeClip(const std::string& songId, const std::string& clipId) {
    auto it = clips_.find(songId);
    if (it == clips_.end()) return false;
    auto& vec = it->second;
    auto oldSize = vec.size();
    vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const PracticeClip& c) {
        return c.id == clipId;
    }), vec.end());
    return vec.size() != oldSize;
}

std::vector<MeasureNote> PracticeBookmarkStore::notesForSong(const std::string& songId) const {
    std::vector<MeasureNote> out;
    auto it = notes_.find(songId);
    if (it == notes_.end()) return out;
    for (const auto& [mIdx, txt] : it->second) {
        if (!txt.empty()) out.push_back({ mIdx, txt });
    }
    return out;
}

std::wstring PracticeBookmarkStore::measureNote(const std::string& songId, int measureIdx) const {
    auto it = notes_.find(songId);
    if (it == notes_.end()) return {};
    auto mit = it->second.find(measureIdx);
    return (mit != it->second.end()) ? mit->second : std::wstring{};
}

void PracticeBookmarkStore::setMeasureNote(const std::string& songId, int measureIdx, const std::wstring& text) {
    if (measureIdx < 0) return;
    if (text.empty()) {
        removeMeasureNote(songId, measureIdx);
        return;
    }
    notes_[songId][measureIdx] = text;
}

void PracticeBookmarkStore::removeMeasureNote(const std::string& songId, int measureIdx) {
    auto it = notes_.find(songId);
    if (it == notes_.end()) return;
    it->second.erase(measureIdx);
}

} // namespace piano
