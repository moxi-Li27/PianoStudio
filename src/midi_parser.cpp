#include "song_library.h"
#include "song_utils.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace piano {

namespace {
uint16_t readBE16(const uint8_t* p) {
    return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

uint32_t readBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

bool readVLQ(const uint8_t* data, size_t size, size_t& pos, uint32_t& outVal) {
    outVal = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= size) return false;
        uint8_t b = data[pos++];
        outVal = (outVal << 7) | (b & 0x7Fu);
        if ((b & 0x80u) == 0) return true;
    }
    return true;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

} // namespace

bool SongLibrary::loadExternalMidi(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const {
    std::ifstream ifs(std::filesystem::path(filePath), std::ios::binary);
    if (!ifs.is_open()) {
        outError = L"无法打开 MIDI 文件";
        return false;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (data.size() < 14 || std::memcmp(data.data(), "MThd", 4) != 0) {
        outError = L"不是有效的标准 MIDI 文件 (缺少 MThd 头)";
        return false;
    }

    uint32_t hdrLen = readBE32(data.data() + 4);
    uint16_t numTracks = readBE16(data.data() + 10);
    uint16_t division = readBE16(data.data() + 12);
    if (division == 0 || (division & 0x8000u)) {
        outError = L"暂不支持 SMPTE 时间格式的 MIDI 文件";
        return false;
    }
    double ticksPerBeat = static_cast<double>(division);

    size_t pos = 8 + hdrLen;
    int detectedBpm = 96;
    int detectedBpb = 4;
    int detectedUnit = 4;
    int detectedFifths = 0;

    struct RawNote {
        int trackIdx;
        int midi;
        int vel;
        double startBeat;
        double durBeat;
    };
    std::vector<RawNote> allNotes;
    std::vector<std::string> trackNames(numTracks);
    std::vector<std::pair<double, std::string>> rawLyrics;
    std::vector<std::pair<double, std::string>> rawMarkers;

    for (uint16_t trk = 0; trk < numTracks && pos + 8 <= data.size(); ++trk) {
        if (std::memcmp(data.data() + pos, "MTrk", 4) != 0) break;
        uint32_t trkLen = readBE32(data.data() + pos + 4);
        size_t trkStart = pos + 8;
        size_t trkEnd = std::min(data.size(), trkStart + trkLen);
        pos = trkEnd;

        size_t p = trkStart;
        uint64_t absTicks = 0;
        uint8_t runningStatus = 0;

        struct ActiveKey { bool on = false; uint64_t tick = 0; int vel = 80; };
        ActiveKey active[16][128]{};

        while (p < trkEnd) {
            uint32_t delta = 0;
            if (!readVLQ(data.data(), trkEnd, p, delta)) break;
            absTicks += delta;
            if (p >= trkEnd) break;

            uint8_t status = data[p];
            if (status < 0x80) {
                status = runningStatus;
            } else {
                p++;
                if (status < 0xF0) runningStatus = status;
            }

            if (status == 0xFF) {
                // Meta event
                if (p >= trkEnd) break;
                uint8_t metaType = data[p++];
                uint32_t mLen = 0;
                if (!readVLQ(data.data(), trkEnd, p, mLen)) break;
                if (p + mLen > trkEnd) break;

                if (metaType == 0x51 && mLen == 3) {
                    uint32_t usPerBeat = (static_cast<uint32_t>(data[p]) << 16) |
                                         (static_cast<uint32_t>(data[p + 1]) << 8) |
                                         static_cast<uint32_t>(data[p + 2]);
                    if (usPerBeat > 0) {
                        detectedBpm = std::clamp(static_cast<int>(std::round(60000000.0 / usPerBeat)), 30, 240);
                    }
                } else if (metaType == 0x58 && mLen >= 2) {
                    detectedBpb = std::clamp<int>(data[p], 1, 12);
                    detectedUnit = 1 << std::clamp<int>(data[p + 1], 0, 4);
                } else if (metaType == 0x59 && mLen == 2) {
                    detectedFifths = std::clamp<int>(static_cast<int8_t>(data[p]), -7, 7);
                } else if (metaType == 0x03 && mLen > 0) {
                    trackNames[trk] = std::string(reinterpret_cast<const char*>(data.data() + p), mLen);
                } else if (metaType == 0x05 && mLen > 0) {
                    std::string txt(reinterpret_cast<const char*>(data.data() + p), mLen);
                    while (!txt.empty() && (txt.back() == '\r' || txt.back() == '\n' || txt.back() == ' ')) txt.pop_back();
                    if (!txt.empty()) rawLyrics.push_back({ absTicks / ticksPerBeat, txt });
                } else if (metaType == 0x06 && mLen > 0) {
                    std::string txt(reinterpret_cast<const char*>(data.data() + p), mLen);
                    while (!txt.empty() && (txt.back() == '\r' || txt.back() == '\n' || txt.back() == ' ')) txt.pop_back();
                    if (!txt.empty()) rawMarkers.push_back({ absTicks / ticksPerBeat, txt });
                }
                p += mLen;
            } else if (status == 0xF0 || status == 0xF7) {
                uint32_t sLen = 0;
                if (!readVLQ(data.data(), trkEnd, p, sLen)) break;
                p = std::min(trkEnd, p + sLen);
            } else {
                uint8_t type = status & 0xF0;
                uint8_t ch = status & 0x0F;
                if (type == 0xC0 || type == 0xD0) {
                    if (p + 1 > trkEnd) break;
                    p += 1;
                } else if (type >= 0x80 && type <= 0xE0) {
                    if (p + 2 > trkEnd) break;
                    uint8_t d1 = data[p++];
                    uint8_t d2 = data[p++];
                    if (ch == 9) continue; // skip GM percussion channel

                    if (type == 0x90 && d2 > 0) {
                        if (active[ch][d1].on) {
                            double st = active[ch][d1].tick / ticksPerBeat;
                            double dur = std::max(0.1, (absTicks - active[ch][d1].tick) / ticksPerBeat);
                            allNotes.push_back({ trk, d1, active[ch][d1].vel, st, dur });
                        }
                        active[ch][d1] = { true, absTicks, d2 };
                    } else if (type == 0x80 || (type == 0x90 && d2 == 0)) {
                        if (active[ch][d1].on) {
                            double st = active[ch][d1].tick / ticksPerBeat;
                            double dur = std::max(0.1, (absTicks - active[ch][d1].tick) / ticksPerBeat);
                            allNotes.push_back({ trk, d1, active[ch][d1].vel, st, dur });
                            active[ch][d1].on = false;
                        }
                    }
                }
            }
        }
    }

    if (allNotes.empty()) {
        outError = L"该 MIDI 文件中未找到可演奏的钢琴音符";
        return false;
    }

    // Shift earliest note to beat 0 so there is no long dead silence at start
    double minStart = allNotes[0].startBeat;
    for (const auto& n : allNotes) minStart = std::min(minStart, n.startBeat);
    double shiftBeat = std::floor(minStart);

    // Determine hand mapping per track
    std::map<int, std::pair<double, int>> trackPitchSum;
    for (const auto& n : allNotes) {
        trackPitchSum[n.trackIdx].first += n.midi;
        trackPitchSum[n.trackIdx].second += 1;
    }

    std::map<int, int> trackHand; // -1 = split by C4, 0 = Right, 1 = Left
    if (trackPitchSum.size() == 2) {
        auto it1 = trackPitchSum.begin();
        auto it2 = std::next(it1);
        double avg1 = it1->second.first / it1->second.second;
        double avg2 = it2->second.first / it2->second.second;
        if (avg1 >= avg2) {
            trackHand[it1->first] = 0;
            trackHand[it2->first] = 1;
        } else {
            trackHand[it1->first] = 1;
            trackHand[it2->first] = 0;
        }
    } else {
        for (const auto& [trk, sum] : trackPitchSum) {
            std::string low = toLowerAscii(trackNames[trk]);
            if (low.find("left") != std::string::npos || low.find("bass") != std::string::npos) {
                trackHand[trk] = 1;
            } else if (low.find("right") != std::string::npos || low.find("treble") != std::string::npos) {
                trackHand[trk] = 0;
            } else {
                trackHand[trk] = -1; // split around middle C
            }
        }
    }

    std::filesystem::path fp(filePath);
    outSong = SongData{};
    outSong.id = "ext_" + std::to_string(std::hash<std::wstring>{}(fp.wstring()));
    outSong.title = fp.stem().wstring();
    outSong.bookTitle = L"我的教材 / 导入曲目";
    outSong.lessonTip = L"外部导入 MIDI 曲目 · 已自动识别左右手分轨，可使用等待模式、单手拆分伴奏与变速跟弹。";
    outSong.bookIndex = 3;
    outSong.defaultBpm = detectedBpm;
    outSong.beatsPerBar = detectedBpb;
    outSong.beatUnit = detectedUnit;
    outSong.keyFifths = detectedFifths;
    outSong.isExternalMidi = true;
    outSong.filePath = filePath;

    // Compact active track indices to 0..K-1 and preserve readable track names
    std::map<int, int> compactTrackIdx;
    int nextTrackId = 0;
    for (const auto& [trk, sum] : trackPitchSum) {
        compactTrackIdx[trk] = nextTrackId++;
        std::wstring tName = trackNames[trk].empty()
            ? (L"音轨 " + std::to_wstring(nextTrackId))
            : utf8ToWide(trackNames[trk]);
        outSong.trackNames.push_back(tName);
    }

    double maxEnd = 4.0;
    for (const auto& rn : allNotes) {
        if (rn.midi < 21 || rn.midi > 108) continue;
        SongNote sn{};
        sn.midiNote = rn.midi;
        sn.velocity = std::clamp(rn.vel, 30, 127);
        sn.startBeat = std::max(0.0, rn.startBeat - shiftBeat);
        sn.durationBeat = std::clamp(rn.durBeat, 0.1, 16.0);
        int th = trackHand[rn.trackIdx];
        sn.hand = (th >= 0) ? th : ((rn.midi < 60) ? 1 : 0);
        sn.finger = 0;
        sn.trackIndex = compactTrackIdx[rn.trackIdx];
        outSong.notes.push_back(sn);
        maxEnd = std::max(maxEnd, sn.startBeat + sn.durationBeat);
    }
    double barBeatsNominal = static_cast<double>(detectedBpb) * (4.0 / std::max(1, detectedUnit));
    for (const auto& [b, txt] : rawLyrics) {
        outSong.lyrics.push_back({ std::max(0.0, b - shiftBeat), utf8ToWide(txt) });
    }
    for (const auto& [b, txt] : rawMarkers) {
        int mIdx = std::max(0, static_cast<int>(std::floor(std::max(0.0, b - shiftBeat) / std::max(0.5, barBeatsNominal))));
        outSong.sections.push_back({ mIdx, utf8ToWide(txt) });
    }
    outSong.totalBeats = maxEnd;
    finalizeSong(outSong);
    return !outSong.notes.empty();
}

} // namespace piano
