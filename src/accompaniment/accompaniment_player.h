#pragma once

#include "accompaniment/audio_decoder.h"
#include "accompaniment/time_stretcher.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace piano {

struct AccompanimentLink {
    std::wstring audioFilePath;
    int offsetMs = 0;      // positive = accompaniment starts earlier (skips intro silence), negative = delayed
    int volumePct = 80;    // 0..150
};

// Persists songId -> accompaniment track path / alignment offset / volume
class AccompanimentLinkStore {
public:
    bool loadFromFile(const std::wstring& filePath);
    bool saveToFile(const std::wstring& filePath) const;

    bool hasLink(const std::string& songId) const;
    AccompanimentLink linkForSong(const std::string& songId) const;
    void setLink(const std::string& songId, const AccompanimentLink& link);
    void removeLink(const std::string& songId);

private:
    std::map<std::string, AccompanimentLink> links_;
};

// Background-threaded time-stretched accompaniment player feeding a lock-free
// SPSC stereo ring buffer consumed by AudioEngine::renderAudioBlock() with ZERO locks/allocs.
class AccompanimentPlayer {
public:
    explicit AccompanimentPlayer(std::unique_ptr<ITimeStretcher> customStretcher = nullptr);
    ~AccompanimentPlayer();

    AccompanimentPlayer(const AccompanimentPlayer&) = delete;
    AccompanimentPlayer& operator=(const AccompanimentPlayer&) = delete;

    // Load WAV / FLAC / MP3 / Ogg track aligned to current outputSampleRate
    bool loadTrack(const std::wstring& filePath, int outputSampleRate, std::wstring& outError);
    void unloadTrack();
    bool hasTrack() const { return hasTrack_.load(std::memory_order_acquire); }

    std::wstring trackPath() const;
    std::wstring trackDisplayName() const;
    double trackDurationSec() const;
    int sourceSampleRate() const;

    // Output sample rate alignment (if AudioEngine switches 44.1k <-> 48k <-> 96k)
    void setOutputSampleRate(int sampleRate);

    // Transport & mixing controls (safe from UI thread)
    void syncTransport(double songTimeSec, bool playing, double tempoRatio, int transposeSemitones);
    void seekToSongSec(double songTimeSec);
    void setPlaying(bool playing);
    void setOffsetMs(int offsetMs);
    int offsetMs() const { return offsetMs_.load(std::memory_order_relaxed); }
    void setVolume(float volume01To15);
    float volume() const { return volume_.load(std::memory_order_relaxed); }

    // Real-time audio thread entry: strictly ZERO-LOCK, ZERO-ALLOC, ZERO-FREE!
    // Mixes stretched stereo accompaniment into interleavedStereo.
    void mixIntoAudioBlock(float* interleavedStereo, int numFrames);

    // Diagnostics for unit tests
    uint32_t bufferedFrames() const;
    double estimatedPlayheadTrackSec() const { return estimatedTrackSec_.load(std::memory_order_relaxed); }

private:
    void workerMain();
    void resetRingBufferFromWorker();

    static constexpr uint32_t kRingFrames = 32768; // power of 2 (~680ms at 48kHz)

    std::unique_ptr<ITimeStretcher> stretcher_;
    std::vector<float> ringBuf_; // interleaved stereo (kRingFrames * 2)
    std::atomic<uint32_t> ringWritePos_{0};
    std::atomic<uint32_t> ringReadPos_{0};
    std::atomic<uint32_t> ringClearGeneration_{0};
    uint32_t audioObservedClearGen_ = 0;

    mutable std::mutex trackMutex_; // Protects track_ between UI load() and worker thread ONLY (NEVER audio thread!)
    DecodedAudioTrack track_{};
    std::atomic<bool> hasTrack_{false};
    std::atomic<int> outputSampleRate_{48000};

    // Transport parameters (atomic)
    std::atomic<bool> playing_{false};
    std::atomic<double> tempoRatio_{1.0};
    std::atomic<int> transposeSemitones_{0};
    std::atomic<int> offsetMs_{0};
    std::atomic<float> volume_{0.80f};
    std::atomic<double> estimatedTrackSec_{0.0};

    // Worker seek/reload signaling
    std::mutex wakeMutex_;
    std::condition_variable wakeCv_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> seekRequested_{false};
    std::atomic<double> seekTargetTrackSec_{0.0};
    std::atomic<bool> resampleRequested_{false};

    // Audio-thread-only smooth fade state (prevents clicks on pause/underrun)
    float audioFadeGain_ = 0.0f;

    std::thread workerThread_;
};

} // namespace piano
