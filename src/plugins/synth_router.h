#pragma once

#include "plugins/instrument_plugin.h"
#include "synth_engine.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace piano {

// Epoch-guarded zero-lock real-time router between the built-in/SF2 PianoSynthEngine
// and an optional hosted IInstrumentPlugin (CLAP now, VST3 in future).
//
// Thread-safety contract:
//  - render() runs on the real-time audio thread with ZERO locks, ZERO heap allocs, ZERO frees.
//  - setPlugin() / clearPlugin() run ONLY on the main thread, wait until renderEpoch_
//    leaves the audio callback (even or advanced), then safely deactivate & destroy the old plugin.
//  - If the hosted plugin faults, render() transparently falls back to fallbackSynth_.
class SynthRouter : public ISynthEngine {
public:
    explicit SynthRouter(PianoSynthEngine& fallbackSynth);
    ~SynthRouter() override;

    // Install or swap active instrument plugin (main thread only; blocks sub-ms for audio quiescence)
    bool setPlugin(std::unique_ptr<IInstrumentPlugin> plugin);
    void clearPlugin();

    bool hasActivePlugin() const;
    IInstrumentPlugin* activePlugin() const; // Main-thread only!
    uint32_t activePluginLatencySamples() const;
    double activePluginLatencyMs() const;

    // Must be called periodically from main UI thread (e.g. 60Hz) to drain CLAP host requests
    void processMainThreadCallbacks();

    // ISynthEngine implementation (forwards MIDI with Velocity Curve LUT & Transpose!)
    void setSampleRate(int sampleRate) override;
    void noteOn(uint8_t note, uint8_t velocity) override;
    void noteOff(uint8_t note) override;
    void controlChange(uint8_t cc, uint8_t value) override;
    void allNotesOff() override;

    void render(float* interleavedStereo, int numFrames) override;

    void setMasterVolume(float volume) override;
    float masterVolume() const override { return fallback_.masterVolume(); }
    void setReverbAmount(float amount) override;
    void setTranspose(int semitones) override;
    void setVelocityCurve(VelocityCurve curve) override;

    std::wstring activeSoundName() const override;
    int activeVoiceCount() const override;

    PianoSynthEngine& fallbackSynth() { return fallback_; }
    const PianoSynthEngine& fallbackSynth() const { return fallback_; }

private:
    void waitForAudioQuiescence() const;

    PianoSynthEngine& fallback_;

    mutable std::mutex pluginOwnerMutex_; // Main-thread ownership guard only (NEVER locked on audio thread!)
    std::unique_ptr<IInstrumentPlugin> ownedPlugin_;
    std::atomic<IInstrumentPlugin*> rtPlugin_{nullptr};
    std::atomic<uint64_t> renderEpoch_{0}; // odd = inside audio render(), even = quiescent
    std::atomic<int> sampleRate_{44100};
    std::atomic<bool> pluginFaultNotified_{false};
};

} // namespace piano
