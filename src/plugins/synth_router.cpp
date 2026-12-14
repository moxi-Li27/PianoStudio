#include "plugins/synth_router.h"

#include <algorithm>
#include <thread>

namespace piano {

SynthRouter::SynthRouter(PianoSynthEngine& fallbackSynth)
    : fallback_(fallbackSynth) {}

SynthRouter::~SynthRouter() {
    clearPlugin();
}

void SynthRouter::waitForAudioQuiescence() const {
    // Wait until renderEpoch_ is either even (audio thread not inside render())
    // or has advanced past the odd epoch we observed.
    // Runs ONLY on the main thread during plugin load/unload (sub-millisecond).
    uint64_t snap = renderEpoch_.load(std::memory_order_acquire);
    if ((snap & 1u) == 0) return;
    while (renderEpoch_.load(std::memory_order_acquire) == snap) {
        std::this_thread::yield();
    }
}

bool SynthRouter::setPlugin(std::unique_ptr<IInstrumentPlugin> plugin) {
    std::lock_guard<std::mutex> lk(pluginOwnerMutex_);

    if (plugin) {
        int sr = sampleRate_.load(std::memory_order_relaxed);
        plugin->setMasterVolume(fallback_.masterVolume());
        plugin->setTranspose(fallback_.transpose());
        if (!plugin->isActive() && !plugin->activate(sr, 32, 2048)) {
            return false;
        }
    }

    // Silence fallback notes cleanly before switching to plugin
    fallback_.allNotesOff();

    // Publish new pointer atomically for audio thread
    IInstrumentPlugin* rawNext = plugin.get();
    rtPlugin_.store(rawNext, std::memory_order_release);
    pluginFaultNotified_.store(false, std::memory_order_relaxed);

    // Wait for audio thread to finish any in-flight render() referencing old plugin
    waitForAudioQuiescence();

    // Safe to deactivate & destroy previous plugin exclusively on main thread!
    std::unique_ptr<IInstrumentPlugin> old = std::move(ownedPlugin_);
    ownedPlugin_ = std::move(plugin);
    if (old) {
        old->closeGui();
        old->deactivate();
        old.reset();
    }
    return true;
}

void SynthRouter::clearPlugin() {
    std::lock_guard<std::mutex> lk(pluginOwnerMutex_);
    rtPlugin_.store(nullptr, std::memory_order_release);
    waitForAudioQuiescence();
    if (ownedPlugin_) {
        ownedPlugin_->closeGui();
        ownedPlugin_->deactivate();
        ownedPlugin_.reset();
    }
}

bool SynthRouter::hasActivePlugin() const {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    return p != nullptr && p->isActive() && !p->hasFaulted();
}

IInstrumentPlugin* SynthRouter::activePlugin() const {
    std::lock_guard<std::mutex> lk(pluginOwnerMutex_);
    return ownedPlugin_.get();
}

uint32_t SynthRouter::activePluginLatencySamples() const {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    return (p && !p->hasFaulted()) ? p->latencySamples() : 0;
}

double SynthRouter::activePluginLatencyMs() const {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    return (p && !p->hasFaulted()) ? p->latencyMs() : 0.0;
}

void SynthRouter::processMainThreadCallbacks() {
    std::lock_guard<std::mutex> lk(pluginOwnerMutex_);
    if (ownedPlugin_) {
        ownedPlugin_->processMainThreadCallbacks();
        if (ownedPlugin_->hasFaulted() && !pluginFaultNotified_.exchange(true)) {
            // Safely detach faulted plugin from real-time thread -> fallback takes over immediately
            rtPlugin_.store(nullptr, std::memory_order_release);
        }
    }
}

void SynthRouter::setSampleRate(int sampleRate) {
    sampleRate_.store(sampleRate, std::memory_order_relaxed);
    fallback_.setSampleRate(sampleRate);
    if (IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire)) {
        p->setSampleRate(sampleRate);
    }
}

void SynthRouter::noteOn(uint8_t note, uint8_t velocity) {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    if (p && !p->hasFaulted()) {
        // Apply Phase 2B lock-free 128-byte velocity curve LUT before sending to external plugin!
        uint8_t mappedVel = (velocity == 0) ? 0 : fallback_.mapVelocityLockFree(velocity);
        p->noteOn(note, mappedVel);
    } else {
        fallback_.noteOn(note, velocity);
    }
}

void SynthRouter::noteOff(uint8_t note) {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    if (p && !p->hasFaulted()) {
        p->noteOff(note);
    } else {
        fallback_.noteOff(note);
    }
}

void SynthRouter::controlChange(uint8_t cc, uint8_t value) {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    if (p && !p->hasFaulted()) {
        p->controlChange(cc, value);
    }
    // Also mirror CC to fallback so pedal state stays synced if user switches back
    fallback_.controlChange(cc, value);
}

void SynthRouter::allNotesOff() {
    if (IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire)) {
        p->allNotesOff();
    }
    fallback_.allNotesOff();
}

void SynthRouter::render(float* interleavedStereo, int numFrames) {
    // Enter real-time epoch (odd = active inside render)
    renderEpoch_.fetch_add(1, std::memory_order_acq_rel);

    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    if (p && p->isActive() && !p->hasFaulted()) {
        p->render(interleavedStereo, numFrames);
        // Immediate seamless fallback if plugin faulted on this block
        if (p->hasFaulted()) {
            fallback_.render(interleavedStereo, numFrames);
        }
    } else {
        fallback_.render(interleavedStereo, numFrames);
    }

    // Leave real-time epoch (even = quiescent)
    renderEpoch_.fetch_add(1, std::memory_order_release);
}

void SynthRouter::setMasterVolume(float volume) {
    fallback_.setMasterVolume(volume);
    if (IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire)) {
        p->setMasterVolume(volume);
    }
}

void SynthRouter::setReverbAmount(float amount) {
    fallback_.setReverbAmount(amount);
}

void SynthRouter::setTranspose(int semitones) {
    fallback_.setTranspose(semitones);
    if (IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire)) {
        p->setTranspose(semitones);
    }
}

void SynthRouter::setVelocityCurve(VelocityCurve curve) {
    fallback_.setVelocityCurve(curve);
}

std::wstring SynthRouter::activeSoundName() const {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    if (p && !p->hasFaulted()) {
        return L"插件 · " + p->activeSoundName();
    }
    return fallback_.activeSoundName();
}

int SynthRouter::activeVoiceCount() const {
    IInstrumentPlugin* p = rtPlugin_.load(std::memory_order_acquire);
    if (p && !p->hasFaulted()) return p->activeVoiceCount();
    return fallback_.activeVoiceCount();
}

} // namespace piano
