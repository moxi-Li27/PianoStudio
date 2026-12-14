#include "song_library.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace piano {

SongLibrary::SongLibrary() = default;

void SongLibrary::reload(const std::wstring& songsDir, const std::wstring& progressFile) {
    songsDir_ = songsDir;
    progressFile_ = progressFile;
    songs_.clear();
    loadProgressFile();
    buildCurriculum();
    if (!songsDir_.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(songsDir_, ec);
        scanSongsFolder(songsDir_);
    }
}

const SongData* SongLibrary::findById(const std::string& id) const {
    for (const auto& s : songs_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

int SongLibrary::addOrUpdateExternalSong(const SongData& song) {
    for (size_t i = 0; i < songs_.size(); ++i) {
        if (songs_[i].id == song.id) {
            songs_[i] = song;
            return static_cast<int>(i);
        }
    }
    songs_.push_back(song);
    return static_cast<int>(songs_.size() - 1);
}

LessonProgress SongLibrary::getProgress(const std::string& songId) const {
    auto it = progress_.find(songId);
    return (it != progress_.end()) ? it->second : LessonProgress{};
}

void SongLibrary::recordCompletion(const std::string& songId, int accuracyPct) {
    accuracyPct = std::clamp(accuracyPct, 0, 100);
    if (accuracyPct < 60) return; // Require >= 60% real accuracy to pass & earn stars
    auto& p = progress_[songId];
    p.completions++;
    p.bestAccuracy = std::max(p.bestAccuracy, accuracyPct);
    int stars = (accuracyPct >= 95) ? 3 : (accuracyPct >= 80 ? 2 : 1);
    p.stars = std::max(p.stars, stars);
    saveProgressFile();
}

void SongLibrary::loadProgressFile() {
    progress_.clear();
    if (progressFile_.empty()) return;
    std::ifstream ifs{ std::filesystem::path(progressFile_) };
    if (!ifs.is_open()) return;
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string id;
        int stars = 0, acc = 0, comp = 0;
        if (iss >> id >> stars >> acc >> comp) {
            progress_[id] = { std::clamp(stars, 0, 3), std::clamp(acc, 0, 100), std::max(0, comp) };
        }
    }
}

void SongLibrary::saveProgressFile() const {
    if (progressFile_.empty()) return;
    std::ofstream ofs(std::filesystem::path(progressFile_), std::ios::trunc);
    if (!ofs.is_open()) return;
    ofs << "# PianoStudio Lesson Progress (id stars bestAccuracy completions)\n";
    for (const auto& [id, p] : progress_) {
        ofs << id << " " << p.stars << " " << p.bestAccuracy << " " << p.completions << "\n";
    }
}

void SongLibrary::scanSongsFolder(const std::wstring& rootDir) {
    std::error_code ec;
    std::filesystem::path root(rootDir);
    if (!std::filesystem::exists(root, ec)) return;

    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); ++it) {
        if (!it->is_regular_file(ec)) continue;
        auto ext = it->path().extension().wstring();
        std::wstring lowExt = ext;
        for (auto& ch : lowExt) ch = towlower(ch);
        if (lowExt != L".mid" && lowExt != L".midi" &&
            lowExt != L".musicxml" && lowExt != L".xml" && lowExt != L".mxl") continue;

        SongData s{};
        std::wstring err;
        if (loadExternalScore(it->path().wstring(), s, err)) {
            auto relParent = it->path().parent_path().lexically_relative(root);
            if (!relParent.empty() && relParent != L".") {
                s.bookTitle = L"我的教材 · " + relParent.wstring();
            } else {
                s.bookTitle = L"我的教材 (songs/)";
            }
            songs_.push_back(std::move(s));
        }
    }
}

bool SongLibrary::loadExternalScore(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const {
    std::filesystem::path fp(filePath);
    std::wstring lowExt = fp.extension().wstring();
    for (auto& ch : lowExt) ch = towlower(ch);
    if (lowExt == L".musicxml" || lowExt == L".xml" || lowExt == L".mxl") {
        return loadExternalMusicXml(filePath, outSong, outError);
    }
    return loadExternalMidi(filePath, outSong, outError);
}

SongData applyTrackHandReassignment(const SongData& source,
                                    const std::vector<TrackHandAssignment>& rules,
                                    bool swapHands) {
    SongData out = source;
    out.notes.clear();
    out.notes.reserve(source.notes.size());

    for (const auto& orig : source.notes) {
        TrackHandAssignment rule = TrackHandAssignment::Auto;
        if (orig.trackIndex >= 0 && orig.trackIndex < static_cast<int>(rules.size())) {
            rule = rules[orig.trackIndex];
        }
        if (rule == TrackHandAssignment::Mute) continue;

        SongNote n = orig;
        if (rule == TrackHandAssignment::RightHand) {
            n.hand = 0;
        } else if (rule == TrackHandAssignment::LeftHand) {
            n.hand = 1;
        }
        if (swapHands) {
            n.hand = (n.hand == 0) ? 1 : 0;
        }
        out.notes.push_back(n);
    }
    return out;
}

} // namespace piano
