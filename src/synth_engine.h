#pragma once

#include "hardware_expression.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace piano {

enum class VelocityCurve {
    Light = 0,   // Easier to play loud
    Normal = 1,  // Standard linear-balanced
    Heavy = 2    // Requires firmer touch
};

enum class BuiltinTimbre {
    WarmGrand     = 0, // 内置 · 温暖三角钢琴
    ElectricPiano = 1, // 内置 · 复古电钢琴 (Rhodes)
    ConcertOrgan  = 2  // 内置 · 音乐厅管风琴
};

// Abstract synth interface so future open plugin backends can plug in cleanly
class ISynthEngine {
public:
    virtual ~ISynthEngine() = default;

    virtual void setSampleRate(int sampleRate) = 0;
    virtual void noteOn(uint8_t note, uint8_t velocity) = 0;
    virtual void noteOff(uint8_t note) = 0;
    virtual void controlChange(uint8_t cc, uint8_t value) = 0;
    virtual void allNotesOff() = 0;

    // Called from real-time audio thread (must be lock-free / zero-allocation)
    virtual void render(float* interleavedStereo, int numFrames) = 0;

    virtual void setMasterVolume(float volume) = 0;      // 0.0 .. 1.5
    virtual float masterVolume() const { return 1.0f; }
    virtual void setReverbAmount(float amount) = 0;      // 0.0 .. 1.0
    virtual void setTranspose(int semitones) = 0;        // -12 .. +12
    virtual void setVelocityCurve(VelocityCurve curve) = 0;

    virtual std::wstring activeSoundName() const = 0;
    virtual int activeVoiceCount() const = 0;
};

struct Sf2Zone {
    int keyLo = 0;
    int keyHi = 127;
    int velLo = 0;
    int velHi = 127;
    uint32_t sampleStart = 0;
    uint32_t sampleEnd = 0;
    uint32_t loopStart = 0;
    uint32_t loopEnd = 0;
    uint32_t sampleRate = 44100;
    int rootKey = 60;
    int coarseTune = 0;
    int fineTuneCents = 0;
    int sampleMode = 0; // 0=no loop, 1=continuous loop, 3=loop while held
    float attackSec = 0.002f;
    float decaySec = 3.0f;
    float sustainLevel = 0.0f; // 0..1
    float releaseSec = 0.35f;
    float attenuationGain = 1.0f;
    float pan = 0.0f;          // -1..+1
};

struct Sf2Bank {
    std::wstring name;
    std::wstring filePath;
    std::vector<int16_t> pcmSamples;
    std::vector<Sf2Zone> zones;
};

class PianoSynthEngine : public ISynthEngine {
public:
    PianoSynthEngine();
    ~PianoSynthEngine() override;

    // Load a SoundFont 2 (.sf2) file (takes Acoustic Grand Piano preset 0:0 or first available)
    bool loadSoundFont(const std::wstring& filePath, std::wstring& outError);
    void unloadSoundFont();
    bool hasSoundFont() const;
    std::wstring loadedSoundFontPath() const;
    void reclaimRetiredBanks();
    size_t retiredBankCount() const;

    void setBuiltinTimbre(BuiltinTimbre timbre) { builtinTimbre_.store(static_cast<int>(timbre), std::memory_order_relaxed); }
    BuiltinTimbre builtinTimbre() const { return static_cast<BuiltinTimbre>(builtinTimbre_.load(std::memory_order_relaxed)); }

    void setSampleRate(int sampleRate) override;
    void noteOn(uint8_t note, uint8_t velocity) override;
    void noteOff(uint8_t note) override;
    void controlChange(uint8_t cc, uint8_t value) override;
    void allNotesOff() override;

    void render(float* interleavedStereo, int numFrames) override;

    void setMasterVolume(float volume) override { masterVolume_.store(volume, std::memory_order_relaxed); }
    void setReverbAmount(float amount) override { reverbAmount_.store(amount, std::memory_order_relaxed); }
    void setTranspose(int semitones) override { transpose_.store(semitones, std::memory_order_relaxed); }
    void setVelocityCurve(VelocityCurve curve) override;
    void setVelocityCurveProfile(const VelocityCurveProfile& profile);
    VelocityCurveProfile velocityCurveProfile() const;

    float masterVolume() const override { return masterVolume_.load(std::memory_order_relaxed); }
    uint8_t mapVelocityLockFree(uint8_t rawVelocity) const;
    float reverbAmount() const { return reverbAmount_.load(std::memory_order_relaxed); }
    int transpose() const { return transpose_.load(std::memory_order_relaxed); }
    VelocityCurve velocityCurve() const { return static_cast<VelocityCurve>(velocityCurve_.load(std::memory_order_relaxed)); }
    PedalState pedalState() const;

    std::wstring activeSoundName() const override;
    int activeVoiceCount() const override { return activeVoices_.load(std::memory_order_relaxed); }

private:
    struct SynthCmd {
        uint8_t type; // 1=NoteOn, 2=NoteOff, 3=CC, 4=AllOff
        uint8_t d1;
        uint8_t d2;
    };

    static constexpr int kCmdQueueSize = 512;
    static constexpr int kMaxVoices = 96;
    static constexpr int kMaxPartials = 7;

    struct Voice {
        bool active = false;
        bool held = false;
        bool sustained = false;
        bool sostenuto = false;
        bool useSf2 = false;
        uint8_t midiNote = 60;
        uint8_t rawNote = 60; // before transpose
        float gainL = 0.0f;
        float gainR = 0.0f;
        float dryReleaseSec = 0.28f;
        uint64_t age = 0;

        // Envelope
        enum class EnvStage { Attack, Decay, Sustain, Release, QuickKill } stage = EnvStage::Attack;
        float env = 0.0f;
        float attackRate = 0.01f;
        float decayCoeff = 0.9999f;
        float sustainLevel = 0.0f;
        float releaseCoeff = 0.999f;

        // SF2 playback state
        const Sf2Zone* zone = nullptr;
        double samplePos = 0.0;
        double sampleStep = 1.0;
        float lpState = 0.0f;
        float lpCoeff = 1.0f; // velocity-controlled warmth lowpass filter

        // Built-in acoustic piano model state
        float partialPhase[kMaxPartials]{};
        float partialInc[kMaxPartials]{};
        float partialAmp[kMaxPartials]{};
        float partialDecay[kMaxPartials]{};
        float unisonPhase = 0.0f;
        float unisonInc = 0.0f;
        float hammerEnv = 0.0f;
        float hammerLp = 0.0f;
        uint32_t rngState = 0x12345678u;
        int numPartials = 0;
    };

    // Lightweight stereo Schroeder reverb (zero allocation)
    struct StereoReverb {
        static constexpr int kNumCombs = 4;
        static constexpr int kNumAllpass = 2;
        static constexpr int kMaxBuf = 4096;

        struct Comb {
            float buf[kMaxBuf]{};
            int size = 1000;
            int idx = 0;
            float filterStore = 0.0f;
            float feedback = 0.80f;
            float damp = 0.25f;
        };
        struct Allpass {
            float buf[1024]{};
            int size = 300;
            int idx = 0;
        };

        Comb combL[kNumCombs];
        Comb combR[kNumCombs];
        Allpass apL[kNumAllpass];
        Allpass apR[kNumAllpass];

        void init(int sampleRate);
        void reset();
        void process(float inL, float inR, float& outL, float& outR);
    };

    void pushCmd(uint8_t type, uint8_t d1, uint8_t d2);
    void processPendingCommands(const Sf2Bank* bank);
    void triggerNoteOn(uint8_t rawNote, uint8_t velocity, const Sf2Bank* bank);
    void triggerNoteOff(uint8_t rawNote);
    void triggerDamperPedal(uint8_t ccVal);
    void triggerSostenutoPedal(uint8_t ccVal);
    void triggerSoftPedal(uint8_t ccVal);
    int allocateVoice();
    float applyVelocityCurve(uint8_t velocity) const;
    void swapActiveBank(std::unique_ptr<Sf2Bank> nextBank);
    void reclaimRetiredBanksLocked();

    std::atomic<int> sampleRate_{44100};
    std::atomic<float> masterVolume_{0.85f};
    std::atomic<float> reverbAmount_{0.22f};
    std::atomic<int> transpose_{0};
    std::atomic<int> velocityCurve_{static_cast<int>(VelocityCurve::Normal)};
    std::atomic<int> builtinTimbre_{static_cast<int>(BuiltinTimbre::WarmGrand)};
    std::atomic<int> activeVoices_{0};

    // Lock-free 128-byte velocity curve LUT (written by UI, read O(1) on audio thread)
    mutable std::mutex curveProfileMutex_;
    VelocityCurveProfile curveProfile_{ VelocityCurveProfile::fromPreset(VelocityPreset::Normal) };
    std::array<std::atomic<uint8_t>, 128> velocityLut_{};
    std::atomic<uint8_t> damperCcSnapshot_{0};
    std::atomic<uint8_t> sostenutoCcSnapshot_{0};
    std::atomic<uint8_t> softCcSnapshot_{0};

    // Lock-free command ring buffer (MIDI thread + UI thread -> audio thread)
    std::mutex pushMutex_;
    std::array<SynthCmd, kCmdQueueSize> cmdQueue_{};
    std::atomic<int> cmdHead_{0};
    std::atomic<int> cmdTail_{0};

    // Lock-free epoch-based SF2 bank publication & non-audio-thread retirement queue:
    // Audio thread ONLY reads activeBankPtr_ (zero mutex, zero refcount, zero delete!).
    struct RetiredBank {
        std::unique_ptr<Sf2Bank> bank;
        uint64_t retiredEpoch = 0;
    };
    mutable std::mutex bankMutex_; // Non-audio threads ONLY
    std::unique_ptr<Sf2Bank> activeBankOwner_;
    std::vector<RetiredBank> retiredBanks_;
    std::atomic<const Sf2Bank*> activeBankPtr_{nullptr};
    std::atomic<uint64_t> renderEpoch_{0}; // odd = inside render(), even = quiescent
    const Sf2Bank* lastRenderedBank_ = nullptr; // audio-thread-only

    // Audio-thread-only state
    std::array<Voice, kMaxVoices> voices_{};
    PedalState pedals_{};
    uint64_t voiceCounter_ = 0;
    StereoReverb reverb_;
    int reverbSampleRate_ = 0;
};

} // namespace piano
