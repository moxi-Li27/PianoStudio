#pragma once

#include "song_library.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace piano {

inline std::wstring utf8ToWide(const std::string& utf8) {
    std::wstring out;
    out.reserve(utf8.size());
    size_t i = 0;
    while (i < utf8.size()) {
        uint8_t c = static_cast<uint8_t>(utf8[i]);
        uint32_t cp = 0;
        if (c < 0x80) {
            cp = c;
            i += 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < utf8.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<uint8_t>(utf8[i + 1]) & 0x3F);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < utf8.size()) {
            cp = ((c & 0x0F) << 12) |
                 ((static_cast<uint8_t>(utf8[i + 1]) & 0x3F) << 6) |
                 (static_cast<uint8_t>(utf8[i + 2]) & 0x3F);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < utf8.size()) {
            cp = ((c & 0x07) << 18) |
                 ((static_cast<uint8_t>(utf8[i + 1]) & 0x3F) << 12) |
                 ((static_cast<uint8_t>(utf8[i + 2]) & 0x3F) << 6) |
                 (static_cast<uint8_t>(utf8[i + 3]) & 0x3F);
            i += 4;
        } else {
            cp = c;
            i += 1;
        }
        if constexpr (sizeof(wchar_t) == 2) {
            if (cp <= 0xFFFF) {
                out.push_back(static_cast<wchar_t>(cp));
            } else {
                cp -= 0x10000;
                out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
                out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
            }
        } else {
            out.push_back(static_cast<wchar_t>(cp));
        }
    }
    return out;
}

inline std::string wideToUtf8(const std::wstring& w) {
    std::string out;
    out.reserve(w.size() * 2);
    size_t i = 0;
    while (i < w.size()) {
        uint32_t cp = static_cast<uint32_t>(w[i++]);
        if constexpr (sizeof(wchar_t) == 2) {
            if (cp >= 0xD800 && cp <= 0xDBFF && i < w.size()) {
                uint32_t low = static_cast<uint32_t>(w[i]);
                if (low >= 0xDC00 && low <= 0xDFFF) {
                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    i++;
                }
            }
        }
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

struct SeqItem {
    int midi;        // <= 0 for rest
    double dur;      // in beats (quarter note = 1.0)
    int finger = 0;  // 1..5
    int vel = 86;
};

inline void appendVoice(SongData& song, int hand, double startBeat, const std::vector<SeqItem>& items) {
    double t = startBeat;
    for (const auto& it : items) {
        if (it.midi >= 21 && it.midi <= 108) {
            SongNote n{};
            n.midiNote = it.midi;
            n.velocity = it.vel;
            n.startBeat = t;
            n.durationBeat = std::max(0.12, it.dur * 0.92);
            n.hand = hand;
            n.finger = it.finger;
            n.trackIndex = hand;
            song.notes.push_back(n);
        }
        t += it.dur;
    }
    song.totalBeats = std::max(song.totalBeats, t);
}

inline void addChord(SongData& song, int hand, double startBeat, double dur,
                     std::initializer_list<int> notes, int vel = 76) {
    for (int m : notes) {
        if (m < 21 || m > 108) continue;
        SongNote n{};
        n.midiNote = m;
        n.velocity = vel;
        n.startBeat = startBeat;
        n.durationBeat = std::max(0.15, dur * 0.92);
        n.hand = hand;
        n.finger = 0;
        n.trackIndex = hand;
        song.notes.push_back(n);
    }
    song.totalBeats = std::max(song.totalBeats, startBeat + dur);
}

inline void finalizeSong(SongData& s) {
    std::sort(s.notes.begin(), s.notes.end(), [](const SongNote& a, const SongNote& b) {
        if (std::fabs(a.startBeat - b.startBeat) > 1e-4) return a.startBeat < b.startBeat;
        return a.midiNote < b.midiNote;
    });
    if (s.trackNames.empty()) {
        int maxTrack = 0;
        for (const auto& n : s.notes) maxTrack = std::max(maxTrack, n.trackIndex);
        if (maxTrack <= 1) {
            s.trackNames = { L"音轨 1（右手/高音）", L"音轨 2（左手/低音）" };
        } else {
            for (int t = 0; t <= maxTrack; ++t) {
                s.trackNames.push_back(L"音轨 " + std::to_wstring(t + 1));
            }
        }
    }
    double barBeats = static_cast<double>(s.beatsPerBar) * (4.0 / std::max(1, s.beatUnit));
    if (barBeats > 0.0) {
        s.totalBeats = std::ceil(s.totalBeats / barBeats) * barBeats;
    }
}

} // namespace piano
