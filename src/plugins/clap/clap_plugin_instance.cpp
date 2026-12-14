#include "plugins/clap/clap_plugin_instance.h"
#include "song_utils.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

namespace piano {

namespace {

// Static host extension vtables (immutable, zero lifetime issues)
clap_host_latency_t makeHostLatencyExt(void (*changed)(const clap_host_t*)) {
    clap_host_latency_t ext{};
    ext.changed = changed;
    return ext;
}

struct CombinedInputEvents {
    const clap_event_midi_t* midi = nullptr;
    uint32_t midiCount = 0;
    const clap_event_param_value_t* params = nullptr;
    uint32_t paramCount = 0;

    static uint32_t CLAP_ABI size(const clap_input_events_t* list) {
        const auto* self = static_cast<const CombinedInputEvents*>(list->ctx);
        return self->midiCount + self->paramCount;
    }

    static const clap_event_header_t* CLAP_ABI get(const clap_input_events_t* list, uint32_t index) {
        const auto* self = static_cast<const CombinedInputEvents*>(list->ctx);
        if (index < self->midiCount) {
            return &self->midi[index].header;
        }
        uint32_t pi = index - self->midiCount;
        if (pi < self->paramCount) {
            return &self->params[pi].header;
        }
        return nullptr;
    }
};

bool CLAP_ABI nullOutputEventsTryPush(const clap_output_events_t*, const clap_event_header_t*) {
    return true;
}

struct VectorOStream {
    std::vector<uint8_t>* buf = nullptr;
    static int64_t CLAP_ABI write(const clap_ostream_t* stream, const void* buffer, uint64_t size) {
        auto* self = static_cast<VectorOStream*>(stream->ctx);
        if (!self || !self->buf) return -1;
        if (size == 0) return 0;
        const auto* p = static_cast<const uint8_t*>(buffer);
        self->buf->insert(self->buf->end(), p, p + size);
        return static_cast<int64_t>(size);
    }
};

struct VectorIStream {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    static int64_t CLAP_ABI read(const clap_istream_t* stream, void* buffer, uint64_t reqSize) {
        auto* self = static_cast<VectorIStream*>(stream->ctx);
        if (!self || !self->data) return -1;
        size_t avail = (self->pos < self->size) ? (self->size - self->pos) : 0;
        size_t toRead = static_cast<size_t>(std::min<uint64_t>(avail, reqSize));
        if (toRead > 0) {
            std::memcpy(buffer, self->data + self->pos, toRead);
            self->pos += toRead;
        }
        return static_cast<int64_t>(toRead);
    }
};

} // namespace

// ============================================================================
// Static Host Callbacks
// ============================================================================
const void* CLAP_ABI ClapPluginInstance::hostGetExtension(const clap_host_t* /*host*/, const char* extensionId) {
    if (!extensionId) return nullptr;

    static const clap_host_latency_t kHostLatency = makeHostLatencyExt(&ClapPluginInstance::hostLatencyChanged);
    static const clap_host_params_t kHostParams = {
        &ClapPluginInstance::hostParamsRescan,
        &ClapPluginInstance::hostParamsClear,
        &ClapPluginInstance::hostParamsRequestFlush
    };
    static const clap_host_state_t kHostState = {
        &ClapPluginInstance::hostStateMarkDirty
    };
    static const clap_host_gui_t kHostGui = {
        &ClapPluginInstance::hostGuiResizeHintsChanged,
        &ClapPluginInstance::hostGuiRequestResize,
        &ClapPluginInstance::hostGuiRequestShow,
        &ClapPluginInstance::hostGuiRequestHide,
        &ClapPluginInstance::hostGuiClosed
    };
    static const clap_host_thread_check_t kHostThreadCheck = {
        &ClapPluginInstance::hostIsMainThread,
        &ClapPluginInstance::hostIsAudioThread
    };
    static const clap_host_log_t kHostLog = {
        &ClapPluginInstance::hostLog
    };

    if (std::strcmp(extensionId, CLAP_EXT_LATENCY) == 0)      return &kHostLatency;
    if (std::strcmp(extensionId, CLAP_EXT_PARAMS) == 0)       return &kHostParams;
    if (std::strcmp(extensionId, CLAP_EXT_STATE) == 0)        return &kHostState;
    if (std::strcmp(extensionId, CLAP_EXT_GUI) == 0)          return &kHostGui;
    if (std::strcmp(extensionId, CLAP_EXT_THREAD_CHECK) == 0) return &kHostThreadCheck;
    if (std::strcmp(extensionId, CLAP_EXT_LOG) == 0)          return &kHostLog;
    return nullptr;
}

void CLAP_ABI ClapPluginInstance::hostRequestRestart(const clap_host_t* host) {
    if (auto* self = static_cast<ClapPluginInstance*>(host->host_data)) {
        self->restartRequested_.store(true, std::memory_order_release);
    }
}

void CLAP_ABI ClapPluginInstance::hostRequestProcess(const clap_host_t* /*host*/) {
    // PianoStudio audio engine runs continuously while open
}

void CLAP_ABI ClapPluginInstance::hostRequestCallback(const clap_host_t* host) {
    if (auto* self = static_cast<ClapPluginInstance*>(host->host_data)) {
        self->callbackRequested_.store(true, std::memory_order_release);
    }
}

void CLAP_ABI ClapPluginInstance::hostLatencyChanged(const clap_host_t* host) {
    if (auto* self = static_cast<ClapPluginInstance*>(host->host_data)) {
        self->latencyChanged_.store(true, std::memory_order_release);
    }
}

void CLAP_ABI ClapPluginInstance::hostParamsRescan(const clap_host_t* /*host*/, clap_param_rescan_flags /*flags*/) {}
void CLAP_ABI ClapPluginInstance::hostParamsClear(const clap_host_t* /*host*/, clap_id /*paramId*/, clap_param_clear_flags /*flags*/) {}

void CLAP_ABI ClapPluginInstance::hostParamsRequestFlush(const clap_host_t* host) {
    if (auto* self = static_cast<ClapPluginInstance*>(host->host_data)) {
        self->flushRequested_.store(true, std::memory_order_release);
    }
}

void CLAP_ABI ClapPluginInstance::hostStateMarkDirty(const clap_host_t* /*host*/) {}
void CLAP_ABI ClapPluginInstance::hostGuiResizeHintsChanged(const clap_host_t* /*host*/) {}

bool CLAP_ABI ClapPluginInstance::hostGuiRequestResize(const clap_host_t* host, uint32_t width, uint32_t height) {
    auto* self = static_cast<ClapPluginInstance*>(host->host_data);
    if (!self || width == 0 || height == 0) return false;
    self->pendingGuiW_.store(width, std::memory_order_relaxed);
    self->pendingGuiH_.store(height, std::memory_order_relaxed);
    self->guiResizeRequested_.store(true, std::memory_order_release);
    // If already on main thread and callback is bound, resize immediately so synchronous CLAP GUIs don't flicker
    if (GetCurrentThreadId() == self->mainThreadId_ && self->guiResizeCb_) {
        self->guiResizeRequested_.store(false, std::memory_order_relaxed);
        self->guiResizeCb_(width, height);
    }
    return true;
}

bool CLAP_ABI ClapPluginInstance::hostGuiRequestShow(const clap_host_t* /*host*/) { return true; }
bool CLAP_ABI ClapPluginInstance::hostGuiRequestHide(const clap_host_t* /*host*/) { return true; }

void CLAP_ABI ClapPluginInstance::hostGuiClosed(const clap_host_t* host, bool wasDestroyed) {
    if (auto* self = static_cast<ClapPluginInstance*>(host->host_data)) {
        if (wasDestroyed) self->guiCreated_ = false;
    }
}

bool CLAP_ABI ClapPluginInstance::hostIsMainThread(const clap_host_t* host) {
    auto* self = static_cast<ClapPluginInstance*>(host->host_data);
    return self && (GetCurrentThreadId() == self->mainThreadId_);
}

bool CLAP_ABI ClapPluginInstance::hostIsAudioThread(const clap_host_t* host) {
    auto* self = static_cast<ClapPluginInstance*>(host->host_data);
    uint32_t aud = self ? self->audioThreadId_.load(std::memory_order_relaxed) : 0;
    return aud != 0 && (GetCurrentThreadId() == aud);
}

void CLAP_ABI ClapPluginInstance::hostLog(const clap_host_t* /*host*/, clap_log_severity /*severity*/, const char* /*msg*/) {}

// ============================================================================
// Creation & Destruction (Main Thread Only)
// ============================================================================
std::unique_ptr<ClapPluginInstance> ClapPluginInstance::create(const PluginDescriptor& desc, std::wstring& outError) {
    std::unique_ptr<ClapPluginInstance> inst(new ClapPluginInstance());
    inst->desc_ = desc;
    inst->mainThreadId_ = GetCurrentThreadId();

    HMODULE hMod = LoadLibraryExW(desc.binaryPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!hMod) hMod = LoadLibraryW(desc.binaryPath.c_str());
    if (!hMod) {
        outError = L"无法加载 CLAP 插件动态库";
        return nullptr;
    }
    inst->moduleHandle_ = static_cast<void*>(hMod);

    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*>(GetProcAddress(hMod, "clap_entry"));
    if (!entry || !entry->init || !entry->get_factory || !clap_version_is_compatible(entry->clap_version)) {
        outError = L"CLAP 插件入口无效或版本不兼容";
        return nullptr;
    }

    std::string utf8Path = wideToUtf8(desc.binaryPath);
    if (!entry->init(utf8Path.c_str())) {
        outError = L"CLAP 插件 init() 初始化失败";
        return nullptr;
    }
    inst->entry_ = entry;

    const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    if (!factory || !factory->create_plugin) {
        outError = L"CLAP 插件未提供标准插件工厂";
        return nullptr;
    }

    inst->host_.clap_version = CLAP_VERSION_INIT;
    inst->host_.host_data = inst.get();
    inst->host_.name = "PianoStudio";
    inst->host_.vendor = "PianoStudio";
    inst->host_.url = "https://github.com/moxi-Li27/PianoStudio";
    inst->host_.version = "1.1.1";
    inst->host_.get_extension = &ClapPluginInstance::hostGetExtension;
    inst->host_.request_restart = &ClapPluginInstance::hostRequestRestart;
    inst->host_.request_process = &ClapPluginInstance::hostRequestProcess;
    inst->host_.request_callback = &ClapPluginInstance::hostRequestCallback;

    const clap_plugin_t* plug = factory->create_plugin(factory, &inst->host_, desc.id.c_str());
    if (!plug || !plug->init || !plug->activate || !plug->process) {
        outError = L"无法创建 CLAP 插件实例";
        return nullptr;
    }
    if (!plug->init(plug)) {
        if (plug->destroy) plug->destroy(plug);
        outError = L"CLAP 插件实例 init() 失败";
        return nullptr;
    }
    inst->plugin_ = plug;

    if (plug->get_extension) {
        inst->extLatency_ = static_cast<const clap_plugin_latency_t*>(plug->get_extension(plug, CLAP_EXT_LATENCY));
        inst->extParams_  = static_cast<const clap_plugin_params_t*>(plug->get_extension(plug, CLAP_EXT_PARAMS));
        inst->extState_   = static_cast<const clap_plugin_state_t*>(plug->get_extension(plug, CLAP_EXT_STATE));
        inst->extGui_     = static_cast<const clap_plugin_gui_t*>(plug->get_extension(plug, CLAP_EXT_GUI));
    }

    inst->refreshLatency();
    return inst;
}

ClapPluginInstance::~ClapPluginInstance() {
    closeGui();
    deactivate();
    if (plugin_ && plugin_->destroy) {
        plugin_->destroy(plugin_);
        plugin_ = nullptr;
    }
    if (entry_ && entry_->deinit) {
        entry_->deinit();
        entry_ = nullptr;
    }
    if (moduleHandle_) {
        FreeLibrary(static_cast<HMODULE>(moduleHandle_));
        moduleHandle_ = nullptr;
    }
}

std::wstring ClapPluginInstance::lastError() const {
    std::lock_guard<std::mutex> lk(errMutex_);
    return lastError_;
}

void ClapPluginInstance::refreshLatency() {
    if (plugin_ && extLatency_ && extLatency_->get) {
        latencySamples_.store(extLatency_->get(plugin_), std::memory_order_relaxed);
    } else {
        latencySamples_.store(0, std::memory_order_relaxed);
    }
}

double ClapPluginInstance::latencyMs() const {
    int sr = std::max(8000, sampleRate_.load(std::memory_order_relaxed));
    return (static_cast<double>(latencySamples_.load(std::memory_order_relaxed)) * 1000.0) / static_cast<double>(sr);
}

bool ClapPluginInstance::activate(int sampleRate, int minFrames, int maxFrames) {
    if (!plugin_) return false;
    deactivate();

    int sr = std::clamp(sampleRate, 22050, 192000);
    minFrames_ = std::max(1, minFrames);
    maxFrames_ = std::max(minFrames_, std::max(512, maxFrames));
    sampleRate_.store(sr, std::memory_order_relaxed);

    // Pre-allocate stereo float32 planes strictly outside audio thread
    outL_.assign(static_cast<size_t>(maxFrames_), 0.0f);
    outR_.assign(static_cast<size_t>(maxFrames_), 0.0f);

    if (!plugin_->activate(plugin_, static_cast<double>(sr),
                           static_cast<uint32_t>(minFrames_),
                           static_cast<uint32_t>(maxFrames_))) {
        std::lock_guard<std::mutex> lk(errMutex_);
        lastError_ = L"CLAP 插件 activate() 失败";
        faulted_.store(true, std::memory_order_release);
        return false;
    }

    refreshLatency();
    faulted_.store(false, std::memory_order_release);
    steadyTime_ = 0;
    active_.store(true, std::memory_order_release);
    return startAudioProcessing();
}

bool ClapPluginInstance::startAudioProcessing() {
    if (!plugin_ || !active_.load(std::memory_order_acquire)) return false;
    if (processing_.load(std::memory_order_acquire)) return true;
    if (plugin_->start_processing && !plugin_->start_processing(plugin_)) {
        std::lock_guard<std::mutex> lk(errMutex_);
        lastError_ = L"CLAP 插件 start_processing() 失败";
        faulted_.store(true, std::memory_order_release);
        return false;
    }
    processing_.store(true, std::memory_order_release);
    return true;
}

void ClapPluginInstance::stopAudioProcessing() {
    if (processing_.exchange(false, std::memory_order_acq_rel)) {
        if (plugin_ && plugin_->stop_processing) {
            plugin_->stop_processing(plugin_);
        }
    }
}

void ClapPluginInstance::deactivate() {
    processingSuspended_.store(true, std::memory_order_release);
    while (inRender_.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
    stopAudioProcessing();
    if (active_.exchange(false, std::memory_order_acq_rel)) {
        if (plugin_ && plugin_->deactivate) {
            plugin_->deactivate(plugin_);
        }
    }
    processingSuspended_.store(false, std::memory_order_release);
}

void ClapPluginInstance::setSampleRate(int sampleRate) {
    if (sampleRate <= 0) return;
    if (sampleRate_.load(std::memory_order_relaxed) == sampleRate && active_.load(std::memory_order_acquire)) return;
    // Sample rate changes from audio engine trigger a main-thread restart safely
    sampleRate_.store(sampleRate, std::memory_order_relaxed);
    if (GetCurrentThreadId() == mainThreadId_) {
        if (active_.load(std::memory_order_acquire)) {
            activate(sampleRate, minFrames_, maxFrames_);
        }
    } else {
        restartRequested_.store(true, std::memory_order_release);
    }
}

// ============================================================================
// Lock-Free Real-Time MIDI & Parameter Queues
// ============================================================================
void ClapPluginInstance::pushMidi(uint8_t status, uint8_t d1, uint8_t d2) {
    std::lock_guard<std::mutex> lk(midiPushMutex_);
    int head = midiHead_.load(std::memory_order_relaxed);
    int next = (head + 1) % kMidiQueueCap;
    if (next == midiTail_.load(std::memory_order_acquire)) return; // queue full, never block
    midiQueue_[head] = { { status, d1, d2 } };
    midiHead_.store(next, std::memory_order_release);
}

void ClapPluginInstance::pushParam(uint32_t paramId, double value) {
    std::lock_guard<std::mutex> lk(paramPushMutex_);
    int head = paramHead_.load(std::memory_order_relaxed);
    int next = (head + 1) % kParamQueueCap;
    if (next == paramTail_.load(std::memory_order_acquire)) return;
    paramQueue_[head] = { paramId, value };
    paramHead_.store(next, std::memory_order_release);
}

void ClapPluginInstance::noteOn(uint8_t note, uint8_t velocity) {
    int tr = std::clamp(static_cast<int>(note) + transpose_.load(std::memory_order_relaxed), 0, 127);
    if (velocity == 0) {
        noteOff(note);
        return;
    }
    heldNotes_.fetch_add(1, std::memory_order_relaxed);
    pushMidi(0x90, static_cast<uint8_t>(tr), velocity);
}

void ClapPluginInstance::noteOff(uint8_t note) {
    int tr = std::clamp(static_cast<int>(note) + transpose_.load(std::memory_order_relaxed), 0, 127);
    int cur = heldNotes_.load(std::memory_order_relaxed);
    if (cur > 0) heldNotes_.fetch_sub(1, std::memory_order_relaxed);
    pushMidi(0x80, static_cast<uint8_t>(tr), 0);
}

void ClapPluginInstance::controlChange(uint8_t cc, uint8_t value) {
    // Native pass-through of CC64 (continuous half-pedal), CC66 (sostenuto), CC67 (soft), etc.
    pushMidi(0xB0, cc & 0x7Fu, value & 0x7Fu);
}

void ClapPluginInstance::programChange(uint8_t program) {
    pushMidi(0xC0, program & 0x7Fu, 0);
}

void ClapPluginInstance::allNotesOff() {
    heldNotes_.store(0, std::memory_order_relaxed);
    pushMidi(0xB0, 64, 0);   // Release sustain
    pushMidi(0xB0, 66, 0);   // Release sostenuto
    pushMidi(0xB0, 123, 0);  // All Notes Off
    pushMidi(0xB0, 120, 0);  // All Sound Off
}

// ============================================================================
// Real-Time Audio Render (STRICTLY ZERO-LOCK, ZERO-ALLOC, ZERO-FREE)
// ============================================================================
void ClapPluginInstance::render(float* interleavedStereo, int numFrames) {
    if (!interleavedStereo || numFrames <= 0) return;

    audioThreadId_.store(GetCurrentThreadId(), std::memory_order_relaxed);

    if (!active_.load(std::memory_order_acquire) ||
        !processing_.load(std::memory_order_acquire) ||
        processingSuspended_.load(std::memory_order_acquire) ||
        faulted_.load(std::memory_order_acquire) ||
        !plugin_) {
        std::memset(interleavedStereo, 0, static_cast<size_t>(numFrames) * 2 * sizeof(float));
        return;
    }

    inRender_.store(true, std::memory_order_seq_cst);
    if (processingSuspended_.load(std::memory_order_acquire) || !active_.load(std::memory_order_acquire)) {
        inRender_.store(false, std::memory_order_release);
        std::memset(interleavedStereo, 0, static_cast<size_t>(numFrames) * 2 * sizeof(float));
        return;
    }

    const float vol = std::clamp(masterVolume_.load(std::memory_order_relaxed), 0.0f, 1.5f);
    int offset = 0;

    while (offset < numFrames) {
        int chunk = std::min(numFrames - offset, maxFrames_);

        // Drain lock-free MIDI queue into pre-allocated clap_event_midi_t array
        uint32_t midiCount = 0;
        {
            int tail = midiTail_.load(std::memory_order_relaxed);
            int head = midiHead_.load(std::memory_order_acquire);
            while (tail != head && midiCount < static_cast<uint32_t>(kMidiQueueCap)) {
                const auto& qm = midiQueue_[tail];
                auto& ev = rtMidiEvents_[midiCount++];
                ev.header.size = sizeof(clap_event_midi_t);
                ev.header.time = 0;
                ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                ev.header.type = CLAP_EVENT_MIDI;
                ev.header.flags = 0;
                ev.port_index = 0;
                ev.data[0] = qm.data[0];
                ev.data[1] = qm.data[1];
                ev.data[2] = qm.data[2];
                tail = (tail + 1) % kMidiQueueCap;
            }
            midiTail_.store(tail, std::memory_order_release);
        }

        // Drain lock-free parameter queue into pre-allocated clap_event_param_value_t array
        uint32_t paramCount = 0;
        {
            int tail = paramTail_.load(std::memory_order_relaxed);
            int head = paramHead_.load(std::memory_order_acquire);
            while (tail != head && paramCount < static_cast<uint32_t>(kParamQueueCap)) {
                const auto& qp = paramQueue_[tail];
                auto& ev = rtParamEvents_[paramCount++];
                ev.header.size = sizeof(clap_event_param_value_t);
                ev.header.time = 0;
                ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                ev.header.type = CLAP_EVENT_PARAM_VALUE;
                ev.header.flags = 0;
                ev.param_id = qp.paramId;
                ev.cookie = nullptr;
                ev.note_id = -1;
                ev.port_index = -1;
                ev.channel = -1;
                ev.key = -1;
                ev.value = qp.value;
                tail = (tail + 1) % kParamQueueCap;
            }
            paramTail_.store(tail, std::memory_order_release);
        }

        std::memset(outL_.data(), 0, static_cast<size_t>(chunk) * sizeof(float));
        std::memset(outR_.data(), 0, static_cast<size_t>(chunk) * sizeof(float));

        float* outPlanes[2] = { outL_.data(), outR_.data() };
        clap_audio_buffer_t outBuf{};
        outBuf.data32 = outPlanes;
        outBuf.data64 = nullptr;
        outBuf.channel_count = 2;
        outBuf.latency = latencySamples_.load(std::memory_order_relaxed);
        outBuf.constant_mask = 0;

        CombinedInputEvents inCtx{ rtMidiEvents_.data(), midiCount, rtParamEvents_.data(), paramCount };
        clap_input_events_t inEvents{};
        inEvents.ctx = &inCtx;
        inEvents.size = &CombinedInputEvents::size;
        inEvents.get = &CombinedInputEvents::get;

        clap_output_events_t outEvents{};
        outEvents.ctx = nullptr;
        outEvents.try_push = &nullOutputEventsTryPush;

        clap_process_t proc{};
        proc.steady_time = steadyTime_;
        proc.frames_count = static_cast<uint32_t>(chunk);
        proc.transport = nullptr;
        proc.audio_inputs = nullptr;
        proc.audio_inputs_count = 0;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEvents;
        proc.out_events = &outEvents;

        clap_process_status st = plugin_->process(plugin_, &proc);
        steadyTime_ += chunk;

        if (st == CLAP_PROCESS_ERROR) {
            faulted_.store(true, std::memory_order_release);
            std::memset(interleavedStereo + offset * 2, 0, static_cast<size_t>(numFrames - offset) * 2 * sizeof(float));
            break;
        }

        for (int i = 0; i < chunk; ++i) {
            float l = outL_[i] * vol;
            float r = outR_[i] * vol;
            if (!std::isfinite(l)) l = 0.0f;
            if (!std::isfinite(r)) r = 0.0f;
            interleavedStereo[(offset + i) * 2]     = std::clamp(l, -1.0f, 1.0f);
            interleavedStereo[(offset + i) * 2 + 1] = std::clamp(r, -1.0f, 1.0f);
        }
        offset += chunk;
    }

    inRender_.store(false, std::memory_order_release);
}

// ============================================================================
// Main-Thread Callback Dispatch, Parameters, State & Win32 High-DPI GUI
// ============================================================================
void ClapPluginInstance::processMainThreadCallbacks() {
    if (!plugin_) return;

    if (callbackRequested_.exchange(false, std::memory_order_acq_rel)) {
        mainThreadCallbackCount_.fetch_add(1, std::memory_order_relaxed);
        if (plugin_->on_main_thread) {
            plugin_->on_main_thread(plugin_);
        }
    }

    if (restartRequested_.exchange(false, std::memory_order_acq_rel)) {
        int sr = sampleRate_.load(std::memory_order_relaxed);
        activate(sr, minFrames_, maxFrames_);
    }

    if (latencyChanged_.exchange(false, std::memory_order_acq_rel)) {
        refreshLatency();
    }

    if (flushRequested_.exchange(false, std::memory_order_acq_rel)) {
        if (!processing_.load(std::memory_order_acquire) && extParams_ && extParams_->flush) {
            CombinedInputEvents inCtx{ nullptr, 0, nullptr, 0 };
            clap_input_events_t inEvents{ &inCtx, &CombinedInputEvents::size, &CombinedInputEvents::get };
            clap_output_events_t outEvents{ nullptr, &nullOutputEventsTryPush };
            extParams_->flush(plugin_, &inEvents, &outEvents);
        }
    }

    if (guiResizeRequested_.exchange(false, std::memory_order_acq_rel)) {
        uint32_t w = pendingGuiW_.load(std::memory_order_relaxed);
        uint32_t h = pendingGuiH_.load(std::memory_order_relaxed);
        if (guiResizeCb_ && w > 0 && h > 0) {
            guiResizeCb_(w, h);
        }
    }
}

std::vector<PluginParameterInfo> ClapPluginInstance::enumerateParameters() const {
    std::vector<PluginParameterInfo> out;
    if (!plugin_ || !extParams_ || !extParams_->count || !extParams_->get_info) return out;

    uint32_t n = extParams_->count(plugin_);
    out.reserve(std::min<uint32_t>(n, 512));
    for (uint32_t i = 0; i < n; ++i) {
        clap_param_info_t info{};
        if (!extParams_->get_info(plugin_, i, &info)) continue;
        if (info.flags & CLAP_PARAM_IS_HIDDEN) continue;
        PluginParameterInfo p{};
        p.id = info.id;
        p.name = utf8ToWide(info.name);
        p.moduleName = utf8ToWide(info.module);
        p.minValue = info.min_value;
        p.maxValue = info.max_value;
        p.defaultValue = info.default_value;
        p.stepped = (info.flags & CLAP_PARAM_IS_STEPPED) != 0;
        p.readOnly = (info.flags & CLAP_PARAM_IS_READONLY) != 0;
        p.automatable = (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0;
        out.push_back(std::move(p));
    }
    return out;
}

bool ClapPluginInstance::getParameterValue(uint32_t paramId, double& outValue) const {
    if (!plugin_ || !extParams_ || !extParams_->get_value) return false;
    return extParams_->get_value(plugin_, paramId, &outValue);
}

bool ClapPluginInstance::setParameterValue(uint32_t paramId, double value) {
    if (!plugin_ || !extParams_) return false;
    if (processing_.load(std::memory_order_acquire)) {
        pushParam(paramId, value);
        return true;
    }
    if (extParams_->flush) {
        clap_event_param_value_t ev{};
        ev.header.size = sizeof(clap_event_param_value_t);
        ev.header.time = 0;
        ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        ev.header.type = CLAP_EVENT_PARAM_VALUE;
        ev.param_id = paramId;
        ev.note_id = -1;
        ev.port_index = -1;
        ev.channel = -1;
        ev.key = -1;
        ev.value = value;
        CombinedInputEvents inCtx{ nullptr, 0, &ev, 1 };
        clap_input_events_t inEvents{ &inCtx, &CombinedInputEvents::size, &CombinedInputEvents::get };
        clap_output_events_t outEvents{ nullptr, &nullOutputEventsTryPush };
        extParams_->flush(plugin_, &inEvents, &outEvents);
        return true;
    }
    return false;
}

bool ClapPluginInstance::saveState(std::vector<uint8_t>& outBytes) const {
    if (!plugin_ || !extState_ || !extState_->save) return false;
    outBytes.clear();
    VectorOStream ctx{ &outBytes };
    clap_ostream_t os{ &ctx, &VectorOStream::write };
    return extState_->save(plugin_, &os);
}

bool ClapPluginInstance::loadState(const std::vector<uint8_t>& bytes) {
    if (!plugin_ || !extState_ || !extState_->load || bytes.empty()) return false;
    VectorIStream ctx{ bytes.data(), bytes.size(), 0 };
    clap_istream_t is{ &ctx, &VectorIStream::read };
    bool ok = extState_->load(plugin_, &is);
    if (ok) refreshLatency();
    return ok;
}

bool ClapPluginInstance::hasGui() const {
    if (!plugin_ || !extGui_ || !extGui_->is_api_supported) return false;
    return extGui_->is_api_supported(plugin_, CLAP_WINDOW_API_WIN32, false) ||
           extGui_->is_api_supported(plugin_, CLAP_WINDOW_API_WIN32, true);
}

bool ClapPluginInstance::openGui(void* parentHwnd, double dpiScale, PluginGuiSize& outSize) {
    if (!plugin_ || !extGui_ || !extGui_->is_api_supported || !extGui_->create) return false;
    closeGui();

    bool canEmbed = extGui_->is_api_supported(plugin_, CLAP_WINDOW_API_WIN32, false);
    bool canFloat = extGui_->is_api_supported(plugin_, CLAP_WINDOW_API_WIN32, true);
    if (!canEmbed && !canFloat) return false;

    guiFloating_ = !canEmbed;
    if (!extGui_->create(plugin_, CLAP_WINDOW_API_WIN32, guiFloating_)) {
        return false;
    }
    guiCreated_ = true;

    if (guiFloating_) {
        clap_window_t transientWin{};
        transientWin.api = CLAP_WINDOW_API_WIN32;
        transientWin.win32 = parentHwnd;
        if (extGui_->set_transient && parentHwnd) extGui_->set_transient(plugin_, &transientWin);
        if (extGui_->suggest_title) {
            std::string titleUtf8 = wideToUtf8(desc_.name);
            extGui_->suggest_title(plugin_, titleUtf8.c_str());
        }
        outSize.isFloating = true;
        outSize.resizable = false;
        outSize.physicalWidth = 0;
        outSize.physicalHeight = 0;
        if (extGui_->show) extGui_->show(plugin_);
        return true;
    }

    // Embedded Win32 GUI: apply High-DPI scale BEFORE querying physical size (CLAP spec!)
    if (extGui_->set_scale && dpiScale > 0.1) {
        extGui_->set_scale(plugin_, dpiScale);
    }

    outSize.isFloating = false;
    outSize.resizable = (extGui_->can_resize && extGui_->can_resize(plugin_));

    uint32_t w = 800, h = 520;
    if (extGui_->get_size) {
        extGui_->get_size(plugin_, &w, &h);
    }
    outSize.physicalWidth = std::max<uint32_t>(200, w);
    outSize.physicalHeight = std::max<uint32_t>(160, h);

    clap_window_t win{};
    win.api = CLAP_WINDOW_API_WIN32;
    win.win32 = parentHwnd;
    if (extGui_->set_parent && !extGui_->set_parent(plugin_, &win)) {
        closeGui();
        return false;
    }
    if (extGui_->show) extGui_->show(plugin_);
    return true;
}

bool ClapPluginInstance::setGuiScale(double dpiScale) {
    if (!plugin_ || !extGui_ || !guiCreated_ || guiFloating_ || !extGui_->set_scale) return false;
    return extGui_->set_scale(plugin_, std::clamp(dpiScale, 0.5, 4.0));
}

bool ClapPluginInstance::adjustGuiSize(uint32_t& ioPhysicalW, uint32_t& ioPhysicalH) {
    if (!plugin_ || !extGui_ || !guiCreated_ || guiFloating_ || !extGui_->adjust_size) return false;
    return extGui_->adjust_size(plugin_, &ioPhysicalW, &ioPhysicalH);
}

bool ClapPluginInstance::resizeGui(uint32_t physicalW, uint32_t physicalH) {
    if (!plugin_ || !extGui_ || !guiCreated_ || guiFloating_ || !extGui_->set_size) return false;
    return extGui_->set_size(plugin_, physicalW, physicalH);
}

void ClapPluginInstance::closeGui() {
    if (!plugin_ || !extGui_ || !guiCreated_) return;
    if (extGui_->hide) extGui_->hide(plugin_);
    if (extGui_->destroy) extGui_->destroy(plugin_);
    guiCreated_ = false;
    guiFloating_ = false;
}

void ClapPluginInstance::setGuiResizeCallback(std::function<void(uint32_t physW, uint32_t physH)> cb) {
    guiResizeCb_ = std::move(cb);
}

} // namespace piano
