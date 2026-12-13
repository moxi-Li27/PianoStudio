#pragma once

#include "midi_input.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace piano {

struct RecordedMidiEvent {
    double timeSec = 0.0;
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
};

class MidiRecorder {
public:
    using PlaybackCallback = std::function<void(uint8_t status, uint8_t d1, uint8_t d2)>;

    MidiRecorder() = default;

    void startRecording();
    void stopRecording();
    void clear();

    void onIncomingMidi(const MidiMessage& msg);

    bool startPlayback();
    void stopPlayback();

    // Called from audio thread pre-render hook for sample-accurate replay
    void advancePlayback(int numFrames, int sampleRate, const PlaybackCallback& cb);

    bool saveToMidiFile(const std::wstring& filePath, std::wstring& outError) const;
    void loadEvents(std::vector<RecordedMidiEvent> events);
    std::vector<RecordedMidiEvent> getEventsCopy() const;

    bool isRecording() const { return recording_.load(std::memory_order_acquire); }
    bool isPlaying() const { return playing_.load(std::memory_order_acquire); }
    bool hasRecording() const;
    int eventCount() const;
    double durationSec() const;
    double recordingElapsedSec() const;
    double playbackPositionSec() const { return playPosSec_.load(std::memory_order_relaxed); }

private:
    mutable std::mutex mutex_;
    std::vector<RecordedMidiEvent> events_;
    double recordStartQpc_ = 0.0;
    double recordedDuration_ = 0.0;

    std::atomic<bool> recording_{false};
    std::atomic<bool> playing_{false};
    std::atomic<double> playPosSec_{0.0};
    size_t playCursor_ = 0;
    bool needPlaybackReleaseAll_ = false;
};

} // namespace piano
