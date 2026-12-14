#pragma once

#include "plugins/instrument_plugin.h"

#include <clap/clap.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace piano {

// Hosts a single CLAP instrument plugin instance with:
//  - Zero-lock, zero-allocation Stereo Float32 audio rendering
//  - Native CLAP_EVENT_MIDI forwarding (Note On/Off, CC64 half-pedal, CC66/67, Program Change)
//  - Lock-free main-thread dispatch for request_callback / request_restart / request_resize
//  - CLAP_EXT_LATENCY, CLAP_EXT_PARAMS, CLAP_EXT_STATE, CLAP_EXT_GUI (Win32 HWND + High DPI)
class ClapPluginInstance : public IInstrumentPlugin {
public:
    static std::unique_ptr<ClapPluginInstance> create(const PluginDescriptor& desc, std::wstring& outError);
    ~ClapPluginInstance() override;

    ClapPluginInstance(const ClapPluginInstance&) = delete;
    ClapPluginInstance& operator=(const ClapPluginInstance&) = delete;

    // IInstrumentPlugin
    PluginFormat format() const override { return PluginFormat::Clap; }
    const PluginDescriptor& descriptor() const override { return desc_; }

    bool activate(int sampleRate, int minFrames, int maxFrames) override;
    void deactivate() override;
    bool isActive() const override { return active_.load(std::memory_order_acquire); }
    bool hasFaulted() const override { return faulted_.load(std::memory_order_acquire); }
    std::wstring lastError() const override;

    void programChange(uint8_t program) override;
    void processMainThreadCallbacks() override;

    uint32_t latencySamples() const override { return latencySamples_.load(std::memory_order_relaxed); }
    double latencyMs() const override;

    std::vector<PluginParameterInfo> enumerateParameters() const override;
    bool getParameterValue(uint32_t paramId, double& outValue) const override;
    bool setParameterValue(uint32_t paramId, double value) override;
    bool saveState(std::vector<uint8_t>& outBytes) const override;
    bool loadState(const std::vector<uint8_t>& bytes) override;

    bool hasGui() const override;
    bool openGui(void* parentHwnd, double dpiScale, PluginGuiSize& outSize) override;
    bool setGuiScale(double dpiScale) override;
    bool adjustGuiSize(uint32_t& ioPhysicalW, uint32_t& ioPhysicalH) override;
    bool resizeGui(uint32_t physicalW, uint32_t physicalH) override;
    void closeGui() override;
    void setGuiResizeCallback(std::function<void(uint32_t physW, uint32_t physH)> cb) override;

    // ISynthEngine
    void setSampleRate(int sampleRate) override;
    void noteOn(uint8_t note, uint8_t velocity) override;
    void noteOff(uint8_t note) override;
    void controlChange(uint8_t cc, uint8_t value) override;
    void allNotesOff() override;

    void render(float* interleavedStereo, int numFrames) override;

    void setMasterVolume(float volume) override { masterVolume_.store(volume, std::memory_order_relaxed); }
    void setReverbAmount(float /*amount*/) override {}
    void setTranspose(int semitones) override { transpose_.store(semitones, std::memory_order_relaxed); }
    void setVelocityCurve(VelocityCurve /*curve*/) override {}

    std::wstring activeSoundName() const override { return desc_.name; }
    int activeVoiceCount() const override { return heldNotes_.load(std::memory_order_relaxed); }

    // Diagnostic counters for unit testing & verification
    uint64_t mainThreadCallbackCount() const { return mainThreadCallbackCount_.load(std::memory_order_relaxed); }

private:
    ClapPluginInstance() = default;

    struct QueuedMidi {
        uint8_t data[3]{};
    };
    struct QueuedParam {
        uint32_t paramId = 0;
        double value = 0.0;
    };

    static constexpr int kMidiQueueCap = 512;
    static constexpr int kParamQueueCap = 128;

    void pushMidi(uint8_t status, uint8_t d1, uint8_t d2);
    void pushParam(uint32_t paramId, double value);
    void refreshLatency();
    bool startAudioProcessing();
    void stopAudioProcessing();

    // Static CLAP host callbacks
    static const void* CLAP_ABI hostGetExtension(const clap_host_t* host, const char* extensionId);
    static void CLAP_ABI hostRequestRestart(const clap_host_t* host);
    static void CLAP_ABI hostRequestProcess(const clap_host_t* host);
    static void CLAP_ABI hostRequestCallback(const clap_host_t* host);

    static void CLAP_ABI hostLatencyChanged(const clap_host_t* host);
    static void CLAP_ABI hostParamsRescan(const clap_host_t* host, clap_param_rescan_flags flags);
    static void CLAP_ABI hostParamsClear(const clap_host_t* host, clap_id paramId, clap_param_clear_flags flags);
    static void CLAP_ABI hostParamsRequestFlush(const clap_host_t* host);
    static void CLAP_ABI hostStateMarkDirty(const clap_host_t* host);
    static void CLAP_ABI hostGuiResizeHintsChanged(const clap_host_t* host);
    static bool CLAP_ABI hostGuiRequestResize(const clap_host_t* host, uint32_t width, uint32_t height);
    static bool CLAP_ABI hostGuiRequestShow(const clap_host_t* host);
    static bool CLAP_ABI hostGuiRequestHide(const clap_host_t* host);
    static void CLAP_ABI hostGuiClosed(const clap_host_t* host, bool wasDestroyed);
    static bool CLAP_ABI hostIsMainThread(const clap_host_t* host);
    static bool CLAP_ABI hostIsAudioThread(const clap_host_t* host);
    static void CLAP_ABI hostLog(const clap_host_t* host, clap_log_severity severity, const char* msg);

    PluginDescriptor desc_{};
    void* moduleHandle_ = nullptr; // HMODULE
    const clap_plugin_entry_t* entry_ = nullptr;
    const clap_plugin_t* plugin_ = nullptr;
    clap_host_t host_{};

    // Cached plugin extensions
    const clap_plugin_latency_t* extLatency_ = nullptr;
    const clap_plugin_params_t* extParams_ = nullptr;
    const clap_plugin_state_t* extState_ = nullptr;
    const clap_plugin_gui_t* extGui_ = nullptr;

    // Lifecycle & thread tracking
    uint32_t mainThreadId_ = 0;
    std::atomic<uint32_t> audioThreadId_{0};
    std::atomic<bool> active_{false};
    std::atomic<bool> processing_{false};
    std::atomic<bool> processingSuspended_{false};
    std::atomic<bool> inRender_{false};
    std::atomic<bool> faulted_{false};
    std::atomic<int> sampleRate_{48000};
    int minFrames_ = 32;
    int maxFrames_ = 2048;
    std::atomic<uint32_t> latencySamples_{0};
    std::atomic<float> masterVolume_{0.90f};
    std::atomic<int> transpose_{0};
    std::atomic<int> heldNotes_{0};
    int64_t steadyTime_ = 0;

    // Host -> Main thread lock-free request flags
    std::atomic<bool> callbackRequested_{false};
    std::atomic<bool> restartRequested_{false};
    std::atomic<bool> latencyChanged_{false};
    std::atomic<bool> flushRequested_{false};
    std::atomic<bool> guiResizeRequested_{false};
    std::atomic<uint32_t> pendingGuiW_{0};
    std::atomic<uint32_t> pendingGuiH_{0};
    std::atomic<uint64_t> mainThreadCallbackCount_{0};

    // Pre-allocated audio scratch planes & event arrays (ZERO alloc in render!)
    std::vector<float> outL_;
    std::vector<float> outR_;
    std::array<clap_event_midi_t, kMidiQueueCap> rtMidiEvents_{};
    std::array<clap_event_param_value_t, kParamQueueCap> rtParamEvents_{};

    // Producer-side mutex (MIDI/UI threads ONLY — audio thread NEVER locks!)
    std::mutex midiPushMutex_;
    std::array<QueuedMidi, kMidiQueueCap> midiQueue_{};
    std::atomic<int> midiHead_{0};
    std::atomic<int> midiTail_{0};

    std::mutex paramPushMutex_;
    std::array<QueuedParam, kParamQueueCap> paramQueue_{};
    std::atomic<int> paramHead_{0};
    std::atomic<int> paramTail_{0};

    // GUI state (main thread only)
    bool guiCreated_ = false;
    bool guiFloating_ = false;
    std::function<void(uint32_t, uint32_t)> guiResizeCb_;

    mutable std::mutex errMutex_;
    std::wstring lastError_;
};

} // namespace piano
