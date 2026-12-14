// Minimal real CLAP 1.2.2 instrument DLL for automated host testing on MSVC & MSYS2 CI.
// Exports standard C ABI `clap_entry` with MIDI Note On/Off, continuous CC64 half-pedal,
// CLAP_EXT_LATENCY, CLAP_EXT_PARAMS, CLAP_EXT_STATE, CLAP_EXT_GUI (High-DPI), and
// host->request_callback() main-thread dispatch.

#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr uint32_t kReportedLatencySamples = 128;

struct MockVoice {
    bool active = false;
    bool held = false;
    bool sustained = false;
    uint8_t note = 60;
    float velGain = 0.0f;
    float env = 0.0f;
    double phase = 0.0;
    double phaseInc = 0.0;
};

struct MockPluginData {
    clap_plugin_t plugin{};
    const clap_host_t* host = nullptr;
    double sampleRate = 48000.0;
    bool activated = false;
    bool processing = false;

    std::array<MockVoice, 16> voices{};
    uint8_t damperCc = 0;

    // Parameters: id=1 (Brightness 0..1), id=2 (Release 0.05..2.0), id=3 (ReadOnly MainThreadCallbacks)
    std::atomic<double> paramBrightness{0.75};
    std::atomic<double> paramRelease{0.35};
    std::atomic<uint32_t> mainThreadCalls{0};
    bool callbackTriggeredOnce = false;

    // GUI state (High-DPI Win32 physical pixels)
    double guiScale = 1.0;
    uint32_t guiPhysW = 640;
    uint32_t guiPhysH = 400;
    bool guiCreated = false;
};

MockPluginData* fromPlug(const clap_plugin_t* p) {
    return static_cast<MockPluginData*>(p->plugin_data);
}

// ---- Latency Extension ----
uint32_t CLAP_ABI mockLatencyGet(const clap_plugin_t*) {
    return kReportedLatencySamples;
}
const clap_plugin_latency_t kExtLatency = { &mockLatencyGet };

// ---- Params Extension ----
uint32_t CLAP_ABI mockParamsCount(const clap_plugin_t*) { return 3; }

bool CLAP_ABI mockParamsGetInfo(const clap_plugin_t*, uint32_t index, clap_param_info_t* info) {
    if (!info) return false;
    std::memset(info, 0, sizeof(*info));
    if (index == 0) {
        info->id = 1;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        std::strcpy(info->name, "Brightness");
        std::strcpy(info->module, "Tone");
        info->min_value = 0.0;
        info->max_value = 1.0;
        info->default_value = 0.75;
        return true;
    }
    if (index == 1) {
        info->id = 2;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        std::strcpy(info->name, "Release");
        std::strcpy(info->module, "Env");
        info->min_value = 0.05;
        info->max_value = 2.0;
        info->default_value = 0.35;
        return true;
    }
    if (index == 2) {
        info->id = 3;
        info->flags = CLAP_PARAM_IS_READONLY | CLAP_PARAM_IS_STEPPED;
        std::strcpy(info->name, "MainThreadCallbacks");
        std::strcpy(info->module, "Diag");
        info->min_value = 0.0;
        info->max_value = 100000.0;
        info->default_value = 0.0;
        return true;
    }
    return false;
}

bool CLAP_ABI mockParamsGetValue(const clap_plugin_t* plug, clap_id paramId, double* outVal) {
    auto* d = fromPlug(plug);
    if (!d || !outVal) return false;
    if (paramId == 1) { *outVal = d->paramBrightness.load(std::memory_order_relaxed); return true; }
    if (paramId == 2) { *outVal = d->paramRelease.load(std::memory_order_relaxed); return true; }
    if (paramId == 3) { *outVal = static_cast<double>(d->mainThreadCalls.load(std::memory_order_relaxed)); return true; }
    return false;
}

bool CLAP_ABI mockParamsValueToText(const clap_plugin_t*, clap_id, double value, char* buf, uint32_t size) {
    if (!buf || size == 0) return false;
    std::snprintf(buf, size, "%.2f", value);
    return true;
}

bool CLAP_ABI mockParamsTextToValue(const clap_plugin_t*, clap_id, const char* text, double* outVal) {
    if (!text || !outVal) return false;
    *outVal = std::atof(text);
    return true;
}

void applyParamEvent(MockPluginData* d, const clap_event_param_value_t* ev) {
    if (ev->param_id == 1) d->paramBrightness.store(std::clamp(ev->value, 0.0, 1.0), std::memory_order_relaxed);
    else if (ev->param_id == 2) d->paramRelease.store(std::clamp(ev->value, 0.05, 2.0), std::memory_order_relaxed);
}

void CLAP_ABI mockParamsFlush(const clap_plugin_t* plug, const clap_input_events_t* in, const clap_output_events_t*) {
    auto* d = fromPlug(plug);
    if (!d || !in || !in->size || !in->get) return;
    uint32_t n = in->size(in);
    for (uint32_t i = 0; i < n; ++i) {
        const auto* h = in->get(in, i);
        if (h && h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE) {
            applyParamEvent(d, reinterpret_cast<const clap_event_param_value_t*>(h));
        }
    }
}

const clap_plugin_params_t kExtParams = {
    &mockParamsCount,
    &mockParamsGetInfo,
    &mockParamsGetValue,
    &mockParamsValueToText,
    &mockParamsTextToValue,
    &mockParamsFlush
};

// ---- State Extension ----
bool CLAP_ABI mockStateSave(const clap_plugin_t* plug, const clap_ostream_t* stream) {
    auto* d = fromPlug(plug);
    if (!d || !stream || !stream->write) return false;
    double vals[2] = {
        d->paramBrightness.load(std::memory_order_relaxed),
        d->paramRelease.load(std::memory_order_relaxed)
    };
    return stream->write(stream, vals, sizeof(vals)) == static_cast<int64_t>(sizeof(vals));
}

bool CLAP_ABI mockStateLoad(const clap_plugin_t* plug, const clap_istream_t* stream) {
    auto* d = fromPlug(plug);
    if (!d || !stream || !stream->read) return false;
    double vals[2]{};
    if (stream->read(stream, vals, sizeof(vals)) != static_cast<int64_t>(sizeof(vals))) return false;
    d->paramBrightness.store(std::clamp(vals[0], 0.0, 1.0), std::memory_order_relaxed);
    d->paramRelease.store(std::clamp(vals[1], 0.05, 2.0), std::memory_order_relaxed);
    return true;
}

const clap_plugin_state_t kExtState = { &mockStateSave, &mockStateLoad };

// ---- GUI Extension (High-DPI Win32 physical pixels) ----
bool CLAP_ABI mockGuiIsApiSupported(const clap_plugin_t*, const char* api, bool isFloating) {
    return !isFloating && api && std::strcmp(api, CLAP_WINDOW_API_WIN32) == 0;
}

bool CLAP_ABI mockGuiGetPreferredApi(const clap_plugin_t*, const char** api, bool* isFloating) {
    if (api) *api = CLAP_WINDOW_API_WIN32;
    if (isFloating) *isFloating = false;
    return true;
}

bool CLAP_ABI mockGuiCreate(const clap_plugin_t* plug, const char* api, bool isFloating) {
    auto* d = fromPlug(plug);
    if (!d || !mockGuiIsApiSupported(plug, api, isFloating)) return false;
    d->guiCreated = true;
    d->guiScale = 1.0;
    d->guiPhysW = 640;
    d->guiPhysH = 400;
    return true;
}

void CLAP_ABI mockGuiDestroy(const clap_plugin_t* plug) {
    if (auto* d = fromPlug(plug)) d->guiCreated = false;
}

bool CLAP_ABI mockGuiSetScale(const clap_plugin_t* plug, double scale) {
    auto* d = fromPlug(plug);
    if (!d || scale <= 0.1) return false;
    d->guiScale = scale;
    d->guiPhysW = static_cast<uint32_t>(std::lround(640.0 * scale));
    d->guiPhysH = static_cast<uint32_t>(std::lround(400.0 * scale));
    return true;
}

bool CLAP_ABI mockGuiGetSize(const clap_plugin_t* plug, uint32_t* w, uint32_t* h) {
    auto* d = fromPlug(plug);
    if (!d || !w || !h) return false;
    *w = d->guiPhysW;
    *h = d->guiPhysH;
    return true;
}

bool CLAP_ABI mockGuiCanResize(const clap_plugin_t*) { return true; }

bool CLAP_ABI mockGuiGetResizeHints(const clap_plugin_t*, clap_gui_resize_hints_t* hints) {
    if (!hints) return false;
    hints->can_resize_horizontally = true;
    hints->can_resize_vertically = true;
    hints->preserve_aspect_ratio = false;
    hints->aspect_ratio_width = 16;
    hints->aspect_ratio_height = 10;
    return true;
}

bool CLAP_ABI mockGuiAdjustSize(const clap_plugin_t*, uint32_t* w, uint32_t* h) {
    if (!w || !h) return false;
    *w = std::clamp<uint32_t>(*w, 320, 3840);
    *h = std::clamp<uint32_t>(*h, 200, 2160);
    return true;
}

bool CLAP_ABI mockGuiSetSize(const clap_plugin_t* plug, uint32_t w, uint32_t h) {
    auto* d = fromPlug(plug);
    if (!d) return false;
    d->guiPhysW = w;
    d->guiPhysH = h;
    return true;
}

bool CLAP_ABI mockGuiSetParent(const clap_plugin_t*, const clap_window_t* win) {
    return win && win->api && std::strcmp(win->api, CLAP_WINDOW_API_WIN32) == 0;
}
bool CLAP_ABI mockGuiSetTransient(const clap_plugin_t*, const clap_window_t*) { return true; }
void CLAP_ABI mockGuiSuggestTitle(const clap_plugin_t*, const char*) {}
bool CLAP_ABI mockGuiShow(const clap_plugin_t*) { return true; }
bool CLAP_ABI mockGuiHide(const clap_plugin_t*) { return true; }

const clap_plugin_gui_t kExtGui = {
    &mockGuiIsApiSupported,
    &mockGuiGetPreferredApi,
    &mockGuiCreate,
    &mockGuiDestroy,
    &mockGuiSetScale,
    &mockGuiGetSize,
    &mockGuiCanResize,
    &mockGuiGetResizeHints,
    &mockGuiAdjustSize,
    &mockGuiSetSize,
    &mockGuiSetParent,
    &mockGuiSetTransient,
    &mockGuiSuggestTitle,
    &mockGuiShow,
    &mockGuiHide
};

// ---- Core Plugin Callbacks ----
bool CLAP_ABI mockInit(const clap_plugin_t*) { return true; }
void CLAP_ABI mockDestroy(const clap_plugin_t* plug) { delete fromPlug(plug); }

bool CLAP_ABI mockActivate(const clap_plugin_t* plug, double sampleRate, uint32_t, uint32_t) {
    auto* d = fromPlug(plug);
    if (!d) return false;
    d->sampleRate = (sampleRate > 1000.0) ? sampleRate : 48000.0;
    d->activated = true;
    for (auto& v : d->voices) v = MockVoice{};
    d->damperCc = 0;
    return true;
}

void CLAP_ABI mockDeactivate(const clap_plugin_t* plug) {
    if (auto* d = fromPlug(plug)) {
        d->activated = false;
        d->processing = false;
    }
}

bool CLAP_ABI mockStartProcessing(const clap_plugin_t* plug) {
    if (auto* d = fromPlug(plug)) { d->processing = true; return true; }
    return false;
}

void CLAP_ABI mockStopProcessing(const clap_plugin_t* plug) {
    if (auto* d = fromPlug(plug)) d->processing = false;
}

void CLAP_ABI mockReset(const clap_plugin_t* plug) {
    if (auto* d = fromPlug(plug)) {
        for (auto& v : d->voices) v = MockVoice{};
        d->damperCc = 0;
    }
}

clap_process_status CLAP_ABI mockProcess(const clap_plugin_t* plug, const clap_process_t* proc) {
    auto* d = fromPlug(plug);
    if (!d || !proc || !proc->audio_outputs || proc->audio_outputs_count == 0) return CLAP_PROCESS_ERROR;

    if (proc->in_events && proc->in_events->size && proc->in_events->get) {
        uint32_t n = proc->in_events->size(proc->in_events);
        for (uint32_t i = 0; i < n; ++i) {
            const auto* h = proc->in_events->get(proc->in_events, i);
            if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID) continue;
            if (h->type == CLAP_EVENT_PARAM_VALUE) {
                applyParamEvent(d, reinterpret_cast<const clap_event_param_value_t*>(h));
            } else if (h->type == CLAP_EVENT_MIDI) {
                const auto* me = reinterpret_cast<const clap_event_midi_t*>(h);
                uint8_t type = me->data[0] & 0xF0u;
                uint8_t d1 = me->data[1];
                uint8_t d2 = me->data[2];
                if (type == 0x90 && d2 > 0) {
                    // Allocate voice
                    MockVoice* slot = &d->voices[0];
                    for (auto& v : d->voices) {
                        if (!v.active || v.note == d1) { slot = &v; break; }
                    }
                    double freq = 440.0 * std::pow(2.0, (static_cast<int>(d1) - 69) / 12.0);
                    slot->active = true;
                    slot->held = true;
                    slot->sustained = false;
                    slot->note = d1;
                    slot->velGain = 0.35f * (static_cast<float>(d2) / 127.0f);
                    slot->env = 1.0f;
                    slot->phase = 0.0;
                    slot->phaseInc = kTwoPi * freq / d->sampleRate;

                    if (!d->callbackTriggeredOnce && d->host && d->host->request_callback) {
                        d->callbackTriggeredOnce = true;
                        d->host->request_callback(d->host);
                    }
                } else if (type == 0x80 || (type == 0x90 && d2 == 0)) {
                    for (auto& v : d->voices) {
                        if (v.active && v.note == d1) {
                            v.held = false;
                            if (d->damperCc >= 16) {
                                v.sustained = true;
                            }
                        }
                    }
                } else if (type == 0xB0) {
                    if (d1 == 64) {
                        d->damperCc = d2;
                        if (d2 < 16) {
                            for (auto& v : d->voices) {
                                if (v.active && !v.held) v.sustained = false;
                            }
                        }
                    } else if (d1 == 120 || d1 == 123) {
                        for (auto& v : d->voices) { v.active = false; v.held = false; v.sustained = false; }
                    }
                }
            }
        }
    }

    float* outL = proc->audio_outputs[0].data32[0];
    float* outR = proc->audio_outputs[0].data32[1];
    const float brightness = static_cast<float>(d->paramBrightness.load(std::memory_order_relaxed));
    const float dryDecay = std::exp(-1.0f / static_cast<float>(0.025 * d->sampleRate));
    const float halfDecay = std::exp(-1.0f / static_cast<float>(0.35 * d->sampleRate));
    const float fullDecay = std::exp(-1.0f / static_cast<float>(4.0 * d->sampleRate));

    for (uint32_t f = 0; f < proc->frames_count; ++f) {
        float sum = 0.0f;
        for (auto& v : d->voices) {
            if (!v.active) continue;
            float s = static_cast<float>(std::sin(v.phase)) * (1.0f - 0.25f * brightness)
                    + static_cast<float>(std::sin(v.phase * 2.0)) * (0.25f * brightness);
            sum += s * v.velGain * v.env;
            v.phase += v.phaseInc;
            if (v.phase >= kTwoPi) v.phase -= kTwoPi;

            if (!v.held) {
                float dec = dryDecay;
                if (v.sustained) {
                    dec = (d->damperCc >= 96) ? fullDecay : halfDecay;
                }
                v.env *= dec;
                if (v.env < 0.0005f) {
                    v.active = false;
                    v.sustained = false;
                }
            }
        }
        outL[f] = sum;
        outR[f] = sum;
    }

    return CLAP_PROCESS_CONTINUE;
}

const void* CLAP_ABI mockGetExtension(const clap_plugin_t*, const char* id) {
    if (!id) return nullptr;
    if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &kExtLatency;
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0)  return &kExtParams;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)   return &kExtState;
    if (std::strcmp(id, CLAP_EXT_GUI) == 0)     return &kExtGui;
    return nullptr;
}

void CLAP_ABI mockOnMainThread(const clap_plugin_t* plug) {
    if (auto* d = fromPlug(plug)) {
        d->mainThreadCalls.fetch_add(1, std::memory_order_relaxed);
    }
}

// ---- Factory & Descriptor ----
const char* const kFeatures[] = {
    CLAP_PLUGIN_FEATURE_INSTRUMENT,
    CLAP_PLUGIN_FEATURE_SYNTHESIZER,
    nullptr
};

const clap_plugin_descriptor_t kDesc = {
    CLAP_VERSION_INIT,
    "com.pianostudio.mock_piano",
    "PianoStudio Mock CLAP Piano",
    "PianoStudio Tests",
    "https://github.com/moxi-Li27/PianoStudio",
    "",
    "",
    "1.0.0",
    "Minimal real CLAP instrument DLL for dual-CI verification",
    kFeatures
};

uint32_t CLAP_ABI factoryCount(const clap_plugin_factory_t*) { return 1; }

const clap_plugin_descriptor_t* CLAP_ABI factoryDesc(const clap_plugin_factory_t*, uint32_t idx) {
    return (idx == 0) ? &kDesc : nullptr;
}

const clap_plugin_t* CLAP_ABI factoryCreate(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    if (!id || std::strcmp(id, kDesc.id) != 0) return nullptr;
    auto* d = new MockPluginData();
    d->host = host;
    d->plugin.desc = &kDesc;
    d->plugin.plugin_data = d;
    d->plugin.init = &mockInit;
    d->plugin.destroy = &mockDestroy;
    d->plugin.activate = &mockActivate;
    d->plugin.deactivate = &mockDeactivate;
    d->plugin.start_processing = &mockStartProcessing;
    d->plugin.stop_processing = &mockStopProcessing;
    d->plugin.reset = &mockReset;
    d->plugin.process = &mockProcess;
    d->plugin.get_extension = &mockGetExtension;
    d->plugin.on_main_thread = &mockOnMainThread;
    return &d->plugin;
}

const clap_plugin_factory_t kFactory = {
    &factoryCount,
    &factoryDesc,
    &factoryCreate
};

bool CLAP_ABI entryInit(const char*) { return true; }
void CLAP_ABI entryDeinit() {}
const void* CLAP_ABI entryGetFactory(const char* factoryId) {
    if (factoryId && std::strcmp(factoryId, CLAP_PLUGIN_FACTORY_ID) == 0) return &kFactory;
    return nullptr;
}

} // namespace

extern "C" {
CLAP_EXPORT extern const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT,
    &entryInit,
    &entryDeinit,
    &entryGetFactory
};
}
