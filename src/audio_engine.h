#pragma once

#include "synth_engine.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace piano {

class AccompanimentPlayer;

enum class AudioDriverMode {
    WasapiShared = 0,    // Low-latency shared (doesn't mute other apps / tutorials!)
    WasapiExclusive = 1, // Direct exclusive hardware buffer (~3-5ms)
    Asio = 2             // Installed ASIO drivers (e.g., ASIO4ALL v2)
};

struct AudioDeviceInfo {
    std::wstring id;     // WASAPI endpoint ID or ASIO CLSID string
    std::wstring name;   // Human-readable name
    AudioDriverMode mode = AudioDriverMode::WasapiShared;
};

enum class SoundSourceMode {
    PianoUsbAudio      = 0, // 电钢 USB 原声直通（采集电钢 USB 音频 / 线路输入 -> 电脑耳机）
    PcSynth            = 1, // 电脑本地音源（.sf2 采样 / 内置温暖音色）
    PianoDirectMonitor = 2  // 耳机直插钢琴（静默伴学：电脑不重复合成按键声，避免回声）
};

enum class MetronomeSound {
    Realistic  = 0, // 真实原木 (拟真木质机械滴答 + 柔和铜铃)
    Drumsticks = 1, // 鼓棒 (Drumsticks)
    Mechanical = 2, // 机械 (Mechanical)
    Woodblock  = 3, // 木鱼 (Woodblock)
    Electronic = 4  // 电子 (Electronic)
};

struct MetronomeState {
    bool enabled = false;
    int bpm = 90;
    int beatsPerBar = 4;
    int beatUnit = 4;
    int currentBeat = 0;
    float beatPhase = 0.0f;
    float beatFlash = 0.0f;
    float volumeDb = -5.0f;  // -100.0f = Silent, -35..+20 dB (Pianoteq default: -5 dB)
    bool accentFirst = true;
    MetronomeSound sound = MetronomeSound::Realistic;
    uint64_t totalBeats = 0;
};

class AudioEngine {
public:
    explicit AudioEngine(ISynthEngine* synth);
    ~AudioEngine();

    std::vector<AudioDeviceInfo> enumerateDevices(AudioDriverMode mode) const;
    std::vector<AudioDeviceInfo> enumerateCaptureDevices() const;

    bool start(AudioDriverMode mode, const std::wstring& deviceId = L"");
    void stop();

    bool isRunning() const { return running_.load(std::memory_order_acquire); }
    AudioDriverMode currentMode() const { return currentMode_.load(std::memory_order_acquire); }
    std::wstring currentDeviceId() const;
    std::wstring currentDeviceName() const;
    std::wstring statusText() const;
    double latencyMs() const { return latencyMs_.load(std::memory_order_relaxed); }
    int sampleRate() const { return sampleRate_.load(std::memory_order_relaxed); }
    int bufferFrames() const { return bufferFrames_.load(std::memory_order_relaxed); }

    // Open ASIO4ALL (or active ASIO driver) native control panel
    void requestAsioControlPanel();

    // Sound Source mode: Piano USB Audio Line-In vs PC .sf2 Synth vs Direct-to-Piano Headphones
    bool setSoundSourceMode(SoundSourceMode mode);
    SoundSourceMode soundSourceMode() const { return soundSourceMode_.load(std::memory_order_acquire); }
    void setCaptureDeviceId(const std::wstring& deviceId);
    std::wstring captureDeviceId() const;
    bool isRolandCaptureRunning() const { return captureRunning_.load(std::memory_order_acquire); }
    std::wstring rolandCaptureDeviceName() const;
    std::wstring rolandCaptureStatus() const;
    float rolandInputPeak() const { return rolandInputPeak_.load(std::memory_order_relaxed); }

    // Real-time audio metronome (mixed cleanly with piano sound!)
    void setMetronomeEnabled(bool enabled);
    void setMetronomeBpm(int bpm);
    void setMetronomeTimeSig(int beatsPerBar, int beatUnit);
    void setMetronomeBeatsPerBar(int beats);
    void setMetronomeVolumeDb(float db); // <= -99.0f means Silent
    void setMetronomeSound(MetronomeSound sound);
    void setMetronomeAccent(bool accent);
    void triggerCountInClick(bool accented);
    MetronomeState getMetronomeState() const;

    // Optional hook called from audio thread (e.g., recorder playback scheduler)
    using PreRenderHook = std::function<void(int numFrames, int sampleRate)>;
    void setPreRenderHook(PreRenderHook hook);

    // Optional lock-free accompaniment mixer (mixed after piano synth, before metronome)
    void setAccompanimentPlayer(AccompanimentPlayer* player) {
        accompaniment_.store(player, std::memory_order_release);
    }

    // Internal callback entry used by ASIO static callbacks
    void renderAudioBlock(float* interleavedStereo, int numFrames);

private:
    void wasapiThreadMain(AudioDriverMode mode, std::wstring deviceId);
    void asioThreadMain(std::wstring clsidStr);
    bool startRolandCapture();
    void stopRolandCapture();
    void rolandCaptureThreadMain();
    void mixMetronome(float* interleavedStereo, int numFrames, int sr);

    ISynthEngine* synth_ = nullptr;
    std::atomic<AccompanimentPlayer*> accompaniment_{nullptr};

    std::atomic<bool> running_{false};
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> asioControlPanelRequested_{false};
    std::atomic<AudioDriverMode> currentMode_{AudioDriverMode::WasapiShared};
    std::atomic<SoundSourceMode> soundSourceMode_{SoundSourceMode::PcSynth};
    std::atomic<double> latencyMs_{0.0};
    std::atomic<int> sampleRate_{44100};
    std::atomic<int> bufferFrames_{256};

    // Roland USB Audio Capture (WASAPI eCapture -> lock-free stereo ring buffer)
    static constexpr uint32_t kCapRingFrames = 16384; // power of 2
    std::vector<float> capRing_; // interleaved stereo
    std::atomic<uint32_t> capWritePos_{0};
    std::atomic<uint32_t> capReadPos_{0};
    std::atomic<bool> captureRunning_{false};
    std::atomic<bool> captureStopRequested_{false};
    std::atomic<float> rolandInputPeak_{0.0f};
    std::thread captureThread_;
    mutable std::mutex captureInfoMutex_;
    std::wstring preferredCaptureDeviceId_;
    std::wstring captureDeviceId_;
    std::wstring captureDeviceName_;
    std::wstring captureStatus_ = L"未启用";

    mutable std::mutex infoMutex_;
    std::wstring currentDeviceId_;
    std::wstring currentDeviceName_;
    std::wstring statusText_ = L"未启动";

    std::thread audioThread_;

    // Metronome parameters (atomic for audio thread)
    std::atomic<bool> metroEnabled_{false};
    std::atomic<int> metroBpm_{90};
    std::atomic<int> metroBeatsPerBar_{4};
    std::atomic<int> metroBeatUnit_{4};
    std::atomic<float> metroVolumeDb_{-5.0f};
    std::atomic<bool> metroAccent_{true};
    std::atomic<int> metroSound_{static_cast<int>(MetronomeSound::Realistic)};
    std::atomic<int> metroCurrentBeat_{0};
    std::atomic<float> metroBeatPhase_{0.0f};
    std::atomic<float> metroBeatFlash_{0.0f};
    std::atomic<uint64_t> metroTotalBeats_{0};
    std::atomic<int> metroOneShotClick_{0}; // 1=normal, 2=accented (for count-in)

    // Audio-thread Pianoteq-style 4-timbre metronome synthesis state
    double metroSampleCounter_ = 0.0;
    int metroBeatIdx_ = 0;
    uint64_t metroBeatCount_ = 0;
    float metroEnv1_ = 0.0f, metroDecay1_ = 0.995f;
    float metroEnv2_ = 0.0f, metroDecay2_ = 0.992f;
    float metroEnv3_ = 0.0f, metroDecay3_ = 0.988f;
    float metroSnapEnv_ = 0.0f, metroSnapDecay_ = 0.92f;
    float metroPhase1_ = 0.0f, metroPhase2_ = 0.0f, metroPhase3_ = 0.0f;
    float metroFreq1_ = 2120.0f, metroFreq2_ = 3560.0f, metroFreq3_ = 5550.0f;
    float metroHpPrev_ = 0.0f;
    float metroHpPrev2_ = 0.0f;
    float metroWoodLp_ = 0.0f;
    float metroBellEnv_ = 0.0f, metroBellDecay_ = 0.998f;
    float metroBellPhase1_ = 0.0f, metroBellPhase2_ = 0.0f;
    float metroMixGain_ = 0.65f;
    uint32_t metroRng_ = 0x51A7F319u;
    bool metroWasEnabled_ = false;

    std::mutex hookMutex_;
    PreRenderHook preRenderHook_;
};

} // namespace piano
