#include "accompaniment/accompaniment_player.h"
#include "accompaniment/soundtouch_stretcher.h"
#include "song_utils.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

namespace piano {

namespace {

std::string escapeTabField(const std::string& s) {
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

std::string unescapeTabField(const std::string& s) {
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

std::vector<std::string> splitTabCols(const std::string& line) {
    std::vector<std::string> cols;
    size_t pos = 0;
    while (true) {
        size_t t = line.find('\t', pos);
        if (t == std::string::npos) {
            cols.push_back(line.substr(pos));
            break;
        }
        cols.push_back(line.substr(pos, t - pos));
        pos = t + 1;
    }
    return cols;
}

} // namespace

// ============================================================================
// AccompanimentLinkStore
// ============================================================================
bool AccompanimentLinkStore::loadFromFile(const std::wstring& filePath) {
    links_.clear();
    if (filePath.empty()) return false;
    std::ifstream ifs{ std::filesystem::path(filePath) };
    if (!ifs.is_open()) return false;

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto cols = splitTabCols(line);
        if (cols.size() < 4) continue;
        std::string songId = unescapeTabField(cols[0]);
        AccompanimentLink lk{};
        try {
            lk.offsetMs = std::clamp(std::stoi(cols[1]), -60000, 60000);
            lk.volumePct = std::clamp(std::stoi(cols[2]), 0, 150);
        } catch (...) {
            continue;
        }
        lk.audioFilePath = utf8ToWide(unescapeTabField(cols[3]));
        if (!lk.audioFilePath.empty()) {
            links_[songId] = std::move(lk);
        }
    }
    return true;
}

bool AccompanimentLinkStore::saveToFile(const std::wstring& filePath) const {
    if (filePath.empty()) return false;
    std::ofstream ofs{ std::filesystem::path(filePath), std::ios::trunc };
    if (!ofs.is_open()) return false;
    ofs << "# PianoStudio Accompaniment Links (songId offsetMs volumePct audioFilePath)\n";
    for (const auto& [songId, lk] : links_) {
        if (lk.audioFilePath.empty()) continue;
        ofs << escapeTabField(songId) << "\t"
            << lk.offsetMs << "\t"
            << lk.volumePct << "\t"
            << escapeTabField(wideToUtf8(lk.audioFilePath)) << "\n";
    }
    return true;
}

bool AccompanimentLinkStore::hasLink(const std::string& songId) const {
    return links_.count(songId) > 0;
}

AccompanimentLink AccompanimentLinkStore::linkForSong(const std::string& songId) const {
    auto it = links_.find(songId);
    return (it != links_.end()) ? it->second : AccompanimentLink{};
}

void AccompanimentLinkStore::setLink(const std::string& songId, const AccompanimentLink& link) {
    if (link.audioFilePath.empty()) {
        removeLink(songId);
        return;
    }
    links_[songId] = link;
}

void AccompanimentLinkStore::removeLink(const std::string& songId) {
    links_.erase(songId);
}

// ============================================================================
// AccompanimentPlayer
// ============================================================================
AccompanimentPlayer::AccompanimentPlayer(std::unique_ptr<ITimeStretcher> customStretcher)
    : stretcher_(customStretcher ? std::move(customStretcher) : std::make_unique<SoundTouchStretcher>()),
      ringBuf_(static_cast<size_t>(kRingFrames) * 2, 0.0f) {
    stretcher_->configure(48000, 2);
    workerThread_ = std::thread(&AccompanimentPlayer::workerMain, this);
}

AccompanimentPlayer::~AccompanimentPlayer() {
    stopRequested_.store(true, std::memory_order_release);
    wakeCv_.notify_all();
    if (workerThread_.joinable()) workerThread_.join();
}

bool AccompanimentPlayer::loadTrack(const std::wstring& filePath, int outputSampleRate, std::wstring& outError) {
    int sr = std::clamp(outputSampleRate > 0 ? outputSampleRate : outputSampleRate_.load(std::memory_order_relaxed),
                        22050, 192000);
    DecodedAudioTrack decoded{};
    if (!AudioDecoder::loadFile(filePath, sr, decoded, outError)) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lk(trackMutex_);
        track_ = std::move(decoded);
        outputSampleRate_.store(sr, std::memory_order_relaxed);
        hasTrack_.store(true, std::memory_order_release);
    }

    seekTargetTrackSec_.store(std::max(0.0, offsetMs_.load(std::memory_order_relaxed) / 1000.0), std::memory_order_relaxed);
    seekRequested_.store(true, std::memory_order_release);
    wakeCv_.notify_all();
    return true;
}

void AccompanimentPlayer::unloadTrack() {
    playing_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(trackMutex_);
        track_ = DecodedAudioTrack{};
        hasTrack_.store(false, std::memory_order_release);
    }
    seekTargetTrackSec_.store(0.0, std::memory_order_relaxed);
    seekRequested_.store(true, std::memory_order_release);
    wakeCv_.notify_all();
}

std::wstring AccompanimentPlayer::trackPath() const {
    std::lock_guard<std::mutex> lk(trackMutex_);
    return track_.filePath;
}

std::wstring AccompanimentPlayer::trackDisplayName() const {
    std::lock_guard<std::mutex> lk(trackMutex_);
    return track_.displayName;
}

double AccompanimentPlayer::trackDurationSec() const {
    std::lock_guard<std::mutex> lk(trackMutex_);
    return track_.durationSec();
}

int AccompanimentPlayer::sourceSampleRate() const {
    std::lock_guard<std::mutex> lk(trackMutex_);
    return track_.sourceSampleRate;
}

void AccompanimentPlayer::setOutputSampleRate(int sampleRate) {
    int sr = std::clamp(sampleRate, 22050, 192000);
    int prev = outputSampleRate_.exchange(sr, std::memory_order_acq_rel);
    if (prev != sr && hasTrack_.load(std::memory_order_acquire)) {
        resampleRequested_.store(true, std::memory_order_release);
        wakeCv_.notify_all();
    }
}

void AccompanimentPlayer::setPlaying(bool playing) {
    bool was = playing_.exchange(playing, std::memory_order_acq_rel);
    if (playing && !was) {
        wakeCv_.notify_all();
    }
}

void AccompanimentPlayer::setOffsetMs(int offsetMs) {
    int clamped = std::clamp(offsetMs, -60000, 60000);
    int prev = offsetMs_.exchange(clamped, std::memory_order_relaxed);
    if (prev != clamped) {
        // Re-sync gently on next transport tick
        double cur = estimatedTrackSec_.load(std::memory_order_relaxed);
        seekTargetTrackSec_.store(cur + (clamped - prev) / 1000.0, std::memory_order_relaxed);
        seekRequested_.store(true, std::memory_order_release);
        wakeCv_.notify_all();
    }
}

void AccompanimentPlayer::setVolume(float volume01To15) {
    volume_.store(std::clamp(volume01To15, 0.0f, 1.5f), std::memory_order_relaxed);
}

void AccompanimentPlayer::seekToSongSec(double songTimeSec) {
    double trackSec = songTimeSec + (static_cast<double>(offsetMs_.load(std::memory_order_relaxed)) / 1000.0);
    seekTargetTrackSec_.store(trackSec, std::memory_order_relaxed);
    seekRequested_.store(true, std::memory_order_release);
    wakeCv_.notify_all();
}

void AccompanimentPlayer::syncTransport(double songTimeSec, bool playing, double tempoRatio, int transposeSemitones) {
    tempoRatio_.store(std::clamp(tempoRatio, 0.25, 2.0), std::memory_order_relaxed);
    transposeSemitones_.store(std::clamp(transposeSemitones, -12, 12), std::memory_order_relaxed);

    double desiredTrackSec = songTimeSec + (static_cast<double>(offsetMs_.load(std::memory_order_relaxed)) / 1000.0);
    double curEst = estimatedTrackSec_.load(std::memory_order_relaxed);

    // If transport jumped (manual seek / A-B loop wrap / start) or drifted > 45ms, re-sync on worker thread
    bool wasPlaying = playing_.load(std::memory_order_acquire);
    if (hasTrack_.load(std::memory_order_acquire)) {
        double driftSec = std::fabs(desiredTrackSec - curEst);
        if ((!wasPlaying && playing) || driftSec > 0.045) {
            seekTargetTrackSec_.store(desiredTrackSec, std::memory_order_relaxed);
            seekRequested_.store(true, std::memory_order_release);
            wakeCv_.notify_all();
        }
    }

    playing_.store(playing, std::memory_order_release);
    if (playing) wakeCv_.notify_all();
}

uint32_t AccompanimentPlayer::bufferedFrames() const {
    uint32_t w = ringWritePos_.load(std::memory_order_acquire);
    uint32_t r = ringReadPos_.load(std::memory_order_acquire);
    return w - r;
}

void AccompanimentPlayer::resetRingBufferFromWorker() {
    // Advance clear generation so audio thread drops stale queued samples lock-free
    uint32_t r = ringReadPos_.load(std::memory_order_acquire);
    ringWritePos_.store(r, std::memory_order_release);
    ringClearGeneration_.fetch_add(1, std::memory_order_release);
}

void AccompanimentPlayer::workerMain() {
    constexpr size_t kInputChunkFrames = 512;
    std::vector<float> outChunk(kInputChunkFrames * 4 * 2, 0.0f);

    double srcCursorFrame = 0.0;
    double lastTempo = 1.0;
    int lastTranspose = 0;
    int configuredSr = 48000;

    while (!stopRequested_.load(std::memory_order_acquire)) {
        // Handle output sample rate change (re-resample track cleanly outside audio thread)
        if (resampleRequested_.exchange(false, std::memory_order_acq_rel)) {
            int newSr = outputSampleRate_.load(std::memory_order_relaxed);
            std::lock_guard<std::mutex> lk(trackMutex_);
            if (!track_.empty() && track_.sampleRate != newSr) {
                double curSec = srcCursorFrame / std::max(1, track_.sampleRate);
                track_.stereoPcm = AudioResampler::resampleStereo(track_.stereoPcm, track_.sampleRate, newSr);
                track_.sampleRate = newSr;
                srcCursorFrame = curSec * newSr;
            }
            if (stretcher_) {
                stretcher_->configure(newSr, 2);
                stretcher_->clear();
                configuredSr = newSr;
            }
            resetRingBufferFromWorker();
        }

        if (seekRequested_.exchange(false, std::memory_order_acq_rel)) {
            double targetSec = seekTargetTrackSec_.load(std::memory_order_relaxed);
            int sr = outputSampleRate_.load(std::memory_order_relaxed);
            srcCursorFrame = targetSec * static_cast<double>(sr);
            estimatedTrackSec_.store(targetSec, std::memory_order_relaxed);
            if (stretcher_) {
                if (configuredSr != sr) {
                    stretcher_->configure(sr, 2);
                    configuredSr = sr;
                }
                stretcher_->clear();
            }
            resetRingBufferFromWorker();
        }

        if (!hasTrack_.load(std::memory_order_acquire) || !playing_.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lk(wakeMutex_);
            wakeCv_.wait_for(lk, std::chrono::milliseconds(15));
            continue;
        }

        // Check ring buffer space (keep ~12000 frames ~250ms buffered ahead for rock-solid playback)
        uint32_t w = ringWritePos_.load(std::memory_order_relaxed);
        uint32_t r = ringReadPos_.load(std::memory_order_acquire);
        uint32_t used = w - r;
        if (used >= 12288) {
            std::unique_lock<std::mutex> lk(wakeMutex_);
            wakeCv_.wait_for(lk, std::chrono::milliseconds(5));
            continue;
        }

        int sr = outputSampleRate_.load(std::memory_order_relaxed);
        double tempo = tempoRatio_.load(std::memory_order_relaxed);
        int tr = transposeSemitones_.load(std::memory_order_relaxed);

        if (stretcher_) {
            if (configuredSr != sr) {
                stretcher_->configure(sr, 2);
                configuredSr = sr;
            }
            if (std::fabs(tempo - lastTempo) > 1e-4) {
                stretcher_->setTempo(tempo);
                lastTempo = tempo;
            }
            if (tr != lastTranspose) {
                stretcher_->setPitchSemitones(static_cast<double>(tr));
                lastTranspose = tr;
            }
        }

        // Feed next PCM slice into stretcher (or emit silence if before beat 0 / past track end)
        size_t produced = 0;
        {
            std::lock_guard<std::mutex> lk(trackMutex_);
            if (track_.empty() || !stretcher_) continue;

            const size_t totalFrames = track_.totalFrames();
            if (srcCursorFrame < 0.0) {
                // Pre-roll silence (when offsetMs < 0 or count-in lead-in)
                size_t silFrames = std::min<size_t>(
                    kInputChunkFrames,
                    static_cast<size_t>(std::ceil(-srcCursorFrame)));
                std::fill_n(outChunk.begin(), silFrames * 2, 0.0f);
                // Scale silence duration by tempo so arrival at trackSec=0 matches song clock!
                size_t outSil = std::max<size_t>(1, static_cast<size_t>(std::llround(silFrames / std::max(0.25, tempo))));
                outSil = std::min<size_t>(outSil, outChunk.size() / 2);
                std::fill_n(outChunk.begin(), outSil * 2, 0.0f);
                produced = outSil;
                srcCursorFrame += static_cast<double>(silFrames);
            } else if (static_cast<size_t>(srcCursorFrame) < totalFrames) {
                size_t startF = static_cast<size_t>(srcCursorFrame);
                size_t availIn = totalFrames - startF;
                size_t feed = std::min<size_t>(kInputChunkFrames, availIn);
                stretcher_->putSamples(track_.stereoPcm.data() + startF * 2, feed);
                srcCursorFrame += static_cast<double>(feed);
                if (static_cast<size_t>(srcCursorFrame) >= totalFrames) {
                    stretcher_->flush();
                }
                produced = stretcher_->receiveSamples(outChunk.data(), outChunk.size() / 2);
            } else {
                produced = stretcher_->receiveSamples(outChunk.data(), outChunk.size() / 2);
                if (produced == 0) {
                    // End of accompaniment track reached
                    std::unique_lock<std::mutex> wlk(wakeMutex_);
                    wakeCv_.wait_for(wlk, std::chrono::milliseconds(15));
                    continue;
                }
            }
        }

        if (produced > 0) {
            uint32_t curW = ringWritePos_.load(std::memory_order_relaxed);
            uint32_t curR = ringReadPos_.load(std::memory_order_acquire);
            uint32_t freeSpace = (kRingFrames - 1) - (curW - curR);
            uint32_t toWrite = std::min<uint32_t>(freeSpace, static_cast<uint32_t>(produced));
            for (uint32_t i = 0; i < toWrite; ++i) {
                uint32_t slot = (curW + i) & (kRingFrames - 1);
                ringBuf_[slot * 2]     = outChunk[i * 2];
                ringBuf_[slot * 2 + 1] = outChunk[i * 2 + 1];
            }
            ringWritePos_.store(curW + toWrite, std::memory_order_release);
        }
    }
}

void AccompanimentPlayer::mixIntoAudioBlock(float* interleavedStereo, int numFrames) {
    if (!interleavedStereo || numFrames <= 0) return;

    // Check if worker performed a seek/clear
    uint32_t gen = ringClearGeneration_.load(std::memory_order_acquire);
    if (gen != audioObservedClearGen_) {
        audioObservedClearGen_ = gen;
        audioFadeGain_ = 0.0f;
    }

    const bool active = hasTrack_.load(std::memory_order_acquire) &&
                        playing_.load(std::memory_order_acquire);
    const float vol = volume_.load(std::memory_order_relaxed);

    if (!active || vol <= 0.001f) {
        audioFadeGain_ = 0.0f;
        return;
    }

    uint32_t w = ringWritePos_.load(std::memory_order_acquire);
    uint32_t r = ringReadPos_.load(std::memory_order_relaxed);
    uint32_t avail = w - r;
    uint32_t toRead = std::min<uint32_t>(avail, static_cast<uint32_t>(numFrames));

    constexpr float kFadeStep = 1.0f / 64.0f;
    for (uint32_t i = 0; i < toRead; ++i) {
        audioFadeGain_ = std::min(1.0f, audioFadeGain_ + kFadeStep);
        uint32_t slot = (r + i) & (kRingFrames - 1);
        float g = vol * audioFadeGain_;
        float l = interleavedStereo[i * 2]     + ringBuf_[slot * 2] * g;
        float rS = interleavedStereo[i * 2 + 1] + ringBuf_[slot * 2 + 1] * g;
        interleavedStereo[i * 2]     = std::clamp(l, -1.0f, 1.0f);
        interleavedStereo[i * 2 + 1] = std::clamp(rS, -1.0f, 1.0f);
    }

    if (toRead > 0) {
        ringReadPos_.store(r + toRead, std::memory_order_release);
        int sr = std::max(8000, outputSampleRate_.load(std::memory_order_relaxed));
        double tempo = tempoRatio_.load(std::memory_order_relaxed);
        double deltaTrackSec = (static_cast<double>(toRead) / static_cast<double>(sr)) * tempo;
        double est = estimatedTrackSec_.load(std::memory_order_relaxed) + deltaTrackSec;
        estimatedTrackSec_.store(est, std::memory_order_relaxed);
    } else {
        audioFadeGain_ = 0.0f;
    }
}

} // namespace piano
