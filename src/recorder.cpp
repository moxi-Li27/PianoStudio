#include "recorder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace piano {

namespace {

void writeU16BE(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void writeU32BE(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void writeVLQ(std::vector<uint8_t>& buf, uint32_t value) {
    uint8_t tmp[5];
    int n = 0;
    tmp[n++] = static_cast<uint8_t>(value & 0x7F);
    value >>= 7;
    while (value > 0 && n < 5) {
        tmp[n++] = static_cast<uint8_t>((value & 0x7F) | 0x80);
        value >>= 7;
    }
    for (int i = n - 1; i >= 0; --i) {
        buf.push_back(tmp[i]);
    }
}

} // namespace

void MidiRecorder::startRecording() {
    stopPlayback();
    std::lock_guard<std::mutex> lock(mutex_);
    events_.clear();
    recordStartQpc_ = MidiInputManager::nowSeconds();
    recordedDuration_ = 0.0;
    recording_.store(true, std::memory_order_release);
}

void MidiRecorder::stopRecording() {
    if (!recording_.exchange(false, std::memory_order_acq_rel)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    double now = MidiInputManager::nowSeconds();
    recordedDuration_ = std::max(0.0, now - recordStartQpc_);
    if (!events_.empty()) {
        recordedDuration_ = std::max(recordedDuration_, events_.back().timeSec + 0.25);
    }
}

void MidiRecorder::clear() {
    stopRecording();
    stopPlayback();
    std::lock_guard<std::mutex> lock(mutex_);
    events_.clear();
    recordedDuration_ = 0.0;
    playPosSec_.store(0.0, std::memory_order_relaxed);
}

void MidiRecorder::onIncomingMidi(const MidiMessage& msg) {
    if (!recording_.load(std::memory_order_acquire)) return;
    uint8_t type = msg.status & 0xF0;
    if (type != 0x80 && type != 0x90 && type != 0xB0) return;

    std::lock_guard<std::mutex> lock(mutex_);
    if (!recording_.load(std::memory_order_relaxed)) return;
    double rel = std::max(0.0, msg.timestampSec - recordStartQpc_);
    events_.push_back(RecordedMidiEvent{ rel, msg.status, msg.data1, msg.data2 });
    recordedDuration_ = rel;
}

bool MidiRecorder::startPlayback() {
    stopRecording();
    std::lock_guard<std::mutex> lock(mutex_);
    if (events_.empty()) return false;
    playCursor_ = 0;
    playPosSec_.store(0.0, std::memory_order_relaxed);
    needPlaybackReleaseAll_ = false;
    playing_.store(true, std::memory_order_release);
    return true;
}

void MidiRecorder::stopPlayback() {
    if (playing_.exchange(false, std::memory_order_acq_rel)) {
        std::lock_guard<std::mutex> lock(mutex_);
        needPlaybackReleaseAll_ = true;
    }
}

void MidiRecorder::advancePlayback(int numFrames, int sampleRate, const PlaybackCallback& cb) {
    if (!cb || sampleRate <= 0) return;

    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;

    if (needPlaybackReleaseAll_) {
        needPlaybackReleaseAll_ = false;
        cb(0xB0, 64, 0);
        cb(0xB0, 123, 0);
        return;
    }

    if (!playing_.load(std::memory_order_acquire)) return;

    double dt = static_cast<double>(numFrames) / static_cast<double>(sampleRate);
    double pos = playPosSec_.load(std::memory_order_relaxed) + dt;
    playPosSec_.store(pos, std::memory_order_relaxed);

    while (playCursor_ < events_.size() && events_[playCursor_].timeSec <= pos) {
        const auto& ev = events_[playCursor_++];
        cb(ev.status, ev.data1, ev.data2);
    }

    if (playCursor_ >= events_.size() && pos >= recordedDuration_ + 0.35) {
        playing_.store(false, std::memory_order_release);
        cb(0xB0, 64, 0);
        cb(0xB0, 123, 0);
    }
}

bool MidiRecorder::hasRecording() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !events_.empty();
}

int MidiRecorder::eventCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(events_.size());
}

double MidiRecorder::durationSec() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return recordedDuration_;
}

double MidiRecorder::recordingElapsedSec() const {
    if (!recording_.load(std::memory_order_acquire)) return durationSec();
    std::lock_guard<std::mutex> lock(mutex_);
    return std::max(0.0, MidiInputManager::nowSeconds() - recordStartQpc_);
}

void MidiRecorder::loadEvents(std::vector<RecordedMidiEvent> events) {
    stopRecording();
    stopPlayback();
    std::lock_guard<std::mutex> lock(mutex_);
    events_ = std::move(events);
    recordedDuration_ = events_.empty() ? 0.0 : (events_.back().timeSec + 0.35);
    playPosSec_.store(0.0, std::memory_order_relaxed);
    playCursor_ = 0;
}

std::vector<RecordedMidiEvent> MidiRecorder::getEventsCopy() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return events_;
}

bool MidiRecorder::saveToMidiFile(const std::wstring& filePath, std::wstring& outError) const {
    std::vector<RecordedMidiEvent> copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (events_.empty()) {
            outError = L"当前没有可保存的录音内容";
            return false;
        }
        copy = events_;
    }

    // Standard MIDI File Type 0: 480 ticks/quarter @ 120 BPM => 960 ticks/sec
    constexpr uint16_t kPpq = 480;
    constexpr double kTicksPerSec = 960.0;

    std::vector<uint8_t> track;
    // Set Tempo meta event: 500,000 us/quarter (120 BPM)
    writeVLQ(track, 0);
    track.push_back(0xFF);
    track.push_back(0x51);
    track.push_back(0x03);
    track.push_back(0x07);
    track.push_back(0xA1);
    track.push_back(0x20);

    // Program Change: Acoustic Grand Piano (0)
    writeVLQ(track, 0);
    track.push_back(0xC0);
    track.push_back(0x00);

    uint32_t lastTick = 0;
    for (const auto& ev : copy) {
        uint32_t tick = static_cast<uint32_t>(std::llround(ev.timeSec * kTicksPerSec));
        uint32_t delta = (tick >= lastTick) ? (tick - lastTick) : 0;
        lastTick = std::max(lastTick, tick);

        writeVLQ(track, delta);
        track.push_back(ev.status);
        track.push_back(ev.data1 & 0x7F);
        track.push_back(ev.data2 & 0x7F);
    }

    // End of Track
    writeVLQ(track, 480);
    track.push_back(0xFF);
    track.push_back(0x2F);
    track.push_back(0x00);

    std::vector<uint8_t> fileBuf;
    // MThd
    fileBuf.insert(fileBuf.end(), { 'M', 'T', 'h', 'd' });
    writeU32BE(fileBuf, 6);
    writeU16BE(fileBuf, 0);    // format 0
    writeU16BE(fileBuf, 1);    // 1 track
    writeU16BE(fileBuf, kPpq); // 480 PPQ

    // MTrk
    fileBuf.insert(fileBuf.end(), { 'M', 'T', 'r', 'k' });
    writeU32BE(fileBuf, static_cast<uint32_t>(track.size()));
    fileBuf.insert(fileBuf.end(), track.begin(), track.end());

    FILE* fp = _wfopen(filePath.c_str(), L"wb");
    if (!fp) {
        outError = L"无法创建 MIDI 文件，请检查路径权限";
        return false;
    }
    size_t written = fwrite(fileBuf.data(), 1, fileBuf.size(), fp);
    fclose(fp);
    if (written != fileBuf.size()) {
        outError = L"写入 MIDI 文件失败";
        return false;
    }
    return true;
}

} // namespace piano
