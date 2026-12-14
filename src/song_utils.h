#pragma once

#include "song_library.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace piano {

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
        song.notes.push_back(n);
    }
    song.totalBeats = std::max(song.totalBeats, startBeat + dur);
}

inline void finalizeSong(SongData& s) {
    std::sort(s.notes.begin(), s.notes.end(), [](const SongNote& a, const SongNote& b) {
        if (std::fabs(a.startBeat - b.startBeat) > 1e-4) return a.startBeat < b.startBeat;
        return a.midiNote < b.midiNote;
    });
    double barBeats = static_cast<double>(s.beatsPerBar) * (4.0 / std::max(1, s.beatUnit));
    if (barBeats > 0.0) {
        s.totalBeats = std::ceil(s.totalBeats / barBeats) * barBeats;
    }
}

} // namespace piano
