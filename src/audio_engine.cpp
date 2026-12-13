#include "audio_engine.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace piano {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

// Dynamically call AvSetMmThreadCharacteristicsW from avrt.dll for pro-audio thread priority
using AvSetMmThreadCharFn = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
using AvRevertMmThreadCharFn = BOOL(WINAPI*)(HANDLE);

struct ScopedProAudioPriority {
    HMODULE avrt = nullptr;
    HANDLE handle = nullptr;
    AvRevertMmThreadCharFn revertFn = nullptr;

    ScopedProAudioPriority() {
        avrt = LoadLibraryW(L"avrt.dll");
        if (avrt) {
            auto setFn = reinterpret_cast<AvSetMmThreadCharFn>(reinterpret_cast<void*>(GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW")));
            revertFn = reinterpret_cast<AvRevertMmThreadCharFn>(reinterpret_cast<void*>(GetProcAddress(avrt, "AvRevertMmThreadCharacteristics")));
            if (setFn) {
                DWORD taskIdx = 0;
                handle = setFn(L"Pro Audio", &taskIdx);
            }
        }
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }
    ~ScopedProAudioPriority() {
        if (handle && revertFn) revertFn(handle);
        if (avrt) FreeLibrary(avrt);
    }
};

// ============================================================================
// Minimal 64-bit Steinberg IASIO COM interface for direct ASIO4ALL v2 support
// ============================================================================
using ASIOBool = long;
using ASIOError = long;
using ASIOSampleRate = double;
using ASIOSampleType = long;

constexpr ASIOError kASE_OK = 0;
constexpr ASIOError kASE_SUCCESS = 0x3f4847a0;
constexpr ASIOBool kASIOFalse = 0;
constexpr ASIOBool kASIOTrue = 1;

constexpr ASIOSampleType kASIOSTInt16LSB   = 16;
constexpr ASIOSampleType kASIOSTInt24LSB   = 17;
constexpr ASIOSampleType kASIOSTInt32LSB   = 18;
constexpr ASIOSampleType kASIOSTFloat32LSB = 19;
constexpr ASIOSampleType kASIOSTFloat64LSB = 20;

#pragma pack(push, 4)
struct ASIOSamples { unsigned long hi; unsigned long lo; };
struct ASIOTimeStamp { unsigned long hi; unsigned long lo; };

struct ASIOClockSource {
    long index;
    long associatedChannel;
    long associatedGroup;
    ASIOBool isCurrentSource;
    char name[32];
};

struct ASIOChannelInfo {
    long channel;
    ASIOBool isInput;
    ASIOBool isActive;
    long channelGroup;
    ASIOSampleType type;
    char name[32];
};

struct ASIOBufferInfo {
    ASIOBool isInput;
    long channelNum;
    void* buffers[2];
};

struct ASIOTimeInfo {
    double speed;
    ASIOTimeStamp systemTime;
    ASIOSamples samplePosition;
    ASIOSampleRate sampleRate;
    unsigned long flags;
    char reserved[12];
};

struct ASIOTimeCode {
    double speed;
    ASIOSamples timeCodeSamples;
    unsigned long flags;
    char future[64];
};

struct ASIOTime {
    long reserved[4];
    ASIOTimeInfo timeInfo;
    ASIOTimeCode timeCode;
};

struct ASIOCallbacks {
    void (*bufferSwitch)(long doubleBufferIndex, ASIOBool directProcess);
    void (*sampleRateDidChange)(ASIOSampleRate sRate);
    long (*asioMessage)(long selector, long value, void* message, double* opt);
    ASIOTime* (*bufferSwitchTimeInfo)(ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess);
};
#pragma pack(pop)

// Explicit C-style COM vtable for 64-bit Steinberg IASIO (100% immune to GCC -O2 devirtualization!)
struct IASIOObj;
struct IASIOVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IASIOObj* self, REFIID riid, void** ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IASIOObj* self);
    ULONG   (STDMETHODCALLTYPE *Release)(IASIOObj* self);
    ASIOBool  (*init)(IASIOObj* self, void* sysHandle);
    void      (*getDriverName)(IASIOObj* self, char* name);
    long      (*getDriverVersion)(IASIOObj* self);
    void      (*getErrorMessage)(IASIOObj* self, char* string);
    ASIOError (*start)(IASIOObj* self);
    ASIOError (*stop)(IASIOObj* self);
    ASIOError (*getChannels)(IASIOObj* self, long* numInputChannels, long* numOutputChannels);
    ASIOError (*getLatencies)(IASIOObj* self, long* inputLatency, long* outputLatency);
    ASIOError (*getBufferSize)(IASIOObj* self, long* minSize, long* maxSize, long* preferredSize, long* granularity);
    ASIOError (*canSampleRate)(IASIOObj* self, ASIOSampleRate sampleRate);
    ASIOError (*getSampleRate)(IASIOObj* self, ASIOSampleRate* sampleRate);
    ASIOError (*setSampleRate)(IASIOObj* self, ASIOSampleRate sampleRate);
    ASIOError (*getClockSources)(IASIOObj* self, ASIOClockSource* clocks, long* numSources);
    ASIOError (*setClockSource)(IASIOObj* self, long reference);
    ASIOError (*getSamplePosition)(IASIOObj* self, ASIOSamples* sPos, ASIOTimeStamp* tStamp);
    ASIOError (*getChannelInfo)(IASIOObj* self, ASIOChannelInfo* info);
    ASIOError (*createBuffers)(IASIOObj* self, ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks);
    ASIOError (*disposeBuffers)(IASIOObj* self);
    ASIOError (*controlPanel)(IASIOObj* self);
    ASIOError (*future)(IASIOObj* self, long selector, void* opt);
    ASIOError (*outputReady)(IASIOObj* self);
};
struct IASIOObj {
    IASIOVtbl* lpVtbl;
};

// Active ASIO context (ASIO callbacks have no user-data pointer)
struct AsioRuntimeCtx {
    AudioEngine* engine = nullptr;
    IASIOObj* driver = nullptr;
    ASIOBufferInfo bufInfos[2]{};
    ASIOSampleType sampleTypeL = kASIOSTInt32LSB;
    ASIOSampleType sampleTypeR = kASIOSTInt32LSB;
    long bufferSize = 256;
    std::vector<float> renderBuf;
};

AsioRuntimeCtx* gAsioCtx = nullptr;

void writeAsioSample(void* buf, ASIOSampleType type, int index, float val) {
    val = std::clamp(val, -1.0f, 1.0f);
    switch (type) {
        case kASIOSTInt16LSB: {
            auto* p = static_cast<int16_t*>(buf);
            p[index] = static_cast<int16_t>(val * 32767.0f);
            break;
        }
        case kASIOSTInt24LSB: {
            auto* p = static_cast<uint8_t*>(buf) + index * 3;
            int32_t s = static_cast<int32_t>(val * 8388607.0f);
            p[0] = static_cast<uint8_t>(s & 0xFF);
            p[1] = static_cast<uint8_t>((s >> 8) & 0xFF);
            p[2] = static_cast<uint8_t>((s >> 16) & 0xFF);
            break;
        }
        case kASIOSTInt32LSB: {
            auto* p = static_cast<int32_t*>(buf);
            p[index] = static_cast<int32_t>(val * 2147483647.0);
            break;
        }
        case kASIOSTFloat32LSB: {
            auto* p = static_cast<float*>(buf);
            p[index] = val;
            break;
        }
        case kASIOSTFloat64LSB: {
            auto* p = static_cast<double*>(buf);
            p[index] = static_cast<double>(val);
            break;
        }
        default:
            break;
    }
}

void asioBufferSwitch(long doubleBufferIndex, ASIOBool /*directProcess*/) {
    auto* ctx = gAsioCtx;
    if (!ctx || !ctx->engine || !ctx->driver) return;
    int n = static_cast<int>(ctx->bufferSize);
    if (static_cast<int>(ctx->renderBuf.size()) < n * 2) return;

    ctx->engine->renderAudioBlock(ctx->renderBuf.data(), n);

    void* dstL = ctx->bufInfos[0].buffers[doubleBufferIndex];
    void* dstR = ctx->bufInfos[1].buffers[doubleBufferIndex];
    for (int i = 0; i < n; ++i) {
        writeAsioSample(dstL, ctx->sampleTypeL, i, ctx->renderBuf[i * 2]);
        writeAsioSample(dstR, ctx->sampleTypeR, i, ctx->renderBuf[i * 2 + 1]);
    }
    ctx->driver->lpVtbl->outputReady(ctx->driver);
}

ASIOTime* asioBufferSwitchTimeInfo(ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess) {
    asioBufferSwitch(doubleBufferIndex, directProcess);
    return params;
}

void asioSampleRateDidChange(ASIOSampleRate /*sRate*/) {}

long asioMessageCallback(long selector, long value, void* /*message*/, double* /*opt*/) {
    // 1=kAsioSelectorSupported, 2=kAsioEngineVersion, 5=kAsioSupportsTimeInfo
    if (selector == 1) {
        return (value == 2 || value == 5 || value == 7) ? 1 : 0;
    }
    if (selector == 2) return 2; // ASIO 2.0
    if (selector == 5) return 1;
    if (selector == 7) return 1; // kAsioSupportsOutputReady
    return 0;
}

const GUID kSubFormatPcm = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
const GUID kSubFormatIeeeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

bool isFloatFormat(const WAVEFORMATEX* wf) {
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        auto* ex = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
        return IsEqualGUID(ex->SubFormat, kSubFormatIeeeFloat) != 0;
    }
    return false;
}

void convertStereoFloatToWasapi(const float* src, uint8_t* dst, int frames, const WAVEFORMATEX* wf) {
    int ch = wf->nChannels;
    if (isFloatFormat(wf) && wf->wBitsPerSample == 32) {
        auto* out = reinterpret_cast<float*>(dst);
        for (int i = 0; i < frames; ++i) {
            float l = std::clamp(src[i * 2], -1.0f, 1.0f);
            float r = std::clamp(src[i * 2 + 1], -1.0f, 1.0f);
            for (int c = 0; c < ch; ++c) {
                out[i * ch + c] = (c == 0) ? l : (c == 1 ? r : 0.0f);
            }
        }
    } else if (wf->wBitsPerSample == 16) {
        auto* out = reinterpret_cast<int16_t*>(dst);
        for (int i = 0; i < frames; ++i) {
            int16_t l = static_cast<int16_t>(std::clamp(src[i * 2], -1.0f, 1.0f) * 32767.0f);
            int16_t r = static_cast<int16_t>(std::clamp(src[i * 2 + 1], -1.0f, 1.0f) * 32767.0f);
            for (int c = 0; c < ch; ++c) {
                out[i * ch + c] = (c == 0) ? l : (c == 1 ? r : 0);
            }
        }
    } else if (wf->wBitsPerSample == 32) {
        auto* out = reinterpret_cast<int32_t*>(dst);
        for (int i = 0; i < frames; ++i) {
            int32_t l = static_cast<int32_t>(std::clamp(src[i * 2], -1.0f, 1.0f) * 2147483647.0);
            int32_t r = static_cast<int32_t>(std::clamp(src[i * 2 + 1], -1.0f, 1.0f) * 2147483647.0);
            for (int c = 0; c < ch; ++c) {
                out[i * ch + c] = (c == 0) ? l : (c == 1 ? r : 0);
            }
        }
    } else if (wf->wBitsPerSample == 24) {
        for (int i = 0; i < frames; ++i) {
            int32_t l = static_cast<int32_t>(std::clamp(src[i * 2], -1.0f, 1.0f) * 8388607.0f);
            int32_t r = static_cast<int32_t>(std::clamp(src[i * 2 + 1], -1.0f, 1.0f) * 8388607.0f);
            for (int c = 0; c < ch; ++c) {
                int32_t s = (c == 0) ? l : (c == 1 ? r : 0);
                uint8_t* p = dst + (i * ch + c) * 3;
                p[0] = static_cast<uint8_t>(s & 0xFF);
                p[1] = static_cast<uint8_t>((s >> 8) & 0xFF);
                p[2] = static_cast<uint8_t>((s >> 16) & 0xFF);
            }
        }
    }
}

} // namespace

// ============================================================================
// AudioEngine
// ============================================================================
AudioEngine::AudioEngine(ISynthEngine* synth)
    : synth_(synth), capRing_(static_cast<size_t>(kCapRingFrames) * 2, 0.0f) {}

AudioEngine::~AudioEngine() {
    stopRolandCapture();
    stop();
}

std::vector<AudioDeviceInfo> AudioEngine::enumerateDevices(AudioDriverMode mode) const {
    std::vector<AudioDeviceInfo> list;

    if (mode == AudioDriverMode::Asio) {
        HKEY hAsio = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ, &hAsio) == ERROR_SUCCESS) {
            DWORD idx = 0;
            wchar_t subName[256];
            DWORD subLen = 256;
            while (RegEnumKeyExW(hAsio, idx++, subName, &subLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                HKEY hSub = nullptr;
                if (RegOpenKeyExW(hAsio, subName, 0, KEY_READ, &hSub) == ERROR_SUCCESS) {
                    wchar_t clsidBuf[128]{};
                    DWORD clsidSize = sizeof(clsidBuf);
                    wchar_t descBuf[256]{};
                    DWORD descSize = sizeof(descBuf);
                    if (RegQueryValueExW(hSub, L"CLSID", nullptr, nullptr,
                                         reinterpret_cast<LPBYTE>(clsidBuf), &clsidSize) == ERROR_SUCCESS) {
                        std::wstring desc = subName;
                        if (RegQueryValueExW(hSub, L"Description", nullptr, nullptr,
                                             reinterpret_cast<LPBYTE>(descBuf), &descSize) == ERROR_SUCCESS && descBuf[0]) {
                            desc = descBuf;
                        }
                        list.push_back(AudioDeviceInfo{ clsidBuf, desc, AudioDriverMode::Asio });
                    }
                    RegCloseKey(hSub);
                }
                subLen = 256;
            }
            RegCloseKey(hAsio);
        }
        return list;
    }

    // WASAPI render endpoints
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (SUCCEEDED(hr) && enumerator) {
        IMMDeviceCollection* col = nullptr;
        if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) && col) {
            UINT count = 0;
            col->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                IMMDevice* dev = nullptr;
                if (SUCCEEDED(col->Item(i, &dev)) && dev) {
                    LPWSTR idStr = nullptr;
                    dev->GetId(&idStr);
                    std::wstring name = L"音频设备";
                    IPropertyStore* props = nullptr;
                    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
                        PROPVARIANT varName;
                        PropVariantInit(&varName);
                        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName)) && varName.vt == VT_LPWSTR && varName.pwszVal) {
                            name = varName.pwszVal;
                        }
                        PropVariantClear(&varName);
                        props->Release();
                    }
                    if (idStr) {
                        list.push_back(AudioDeviceInfo{ idStr, name, mode });
                        CoTaskMemFree(idStr);
                    }
                    dev->Release();
                }
            }
            col->Release();
        }
        enumerator->Release();
    }
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return list;
}

std::vector<AudioDeviceInfo> AudioEngine::enumerateCaptureDevices() const {
    std::vector<AudioDeviceInfo> list;
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* enumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) && enumerator) {
        IMMDeviceCollection* col = nullptr;
        if (SUCCEEDED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &col)) && col) {
            UINT count = 0;
            col->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                IMMDevice* dev = nullptr;
                if (SUCCEEDED(col->Item(i, &dev)) && dev) {
                    LPWSTR rawId = nullptr;
                    std::wstring idStr, nameStr;
                    if (SUCCEEDED(dev->GetId(&rawId)) && rawId) {
                        idStr = rawId;
                        CoTaskMemFree(rawId);
                    }
                    IPropertyStore* props = nullptr;
                    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
                        PROPVARIANT pv;
                        PropVariantInit(&pv);
                        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                            nameStr = pv.pwszVal;
                        }
                        PropVariantClear(&pv);
                        props->Release();
                    }
                    if (!idStr.empty()) {
                        list.push_back(AudioDeviceInfo{ idStr, nameStr.empty() ? idStr : nameStr, AudioDriverMode::WasapiShared });
                    }
                    dev->Release();
                }
            }
            col->Release();
        }
        enumerator->Release();
    }
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return list;
}

bool AudioEngine::start(AudioDriverMode mode, const std::wstring& deviceId) {
    stop();

    stopRequested_.store(false, std::memory_order_release);
    asioControlPanelRequested_.store(false, std::memory_order_release);
    currentMode_.store(mode, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        currentDeviceId_ = deviceId;
        statusText_ = L"正在初始化音频引擎...";
    }

    if (mode == AudioDriverMode::Asio) {
        std::wstring clsid = deviceId;
        if (clsid.empty()) {
            auto devs = enumerateDevices(AudioDriverMode::Asio);
            if (devs.empty()) {
                std::lock_guard<std::mutex> lock(infoMutex_);
                statusText_ = L"未检测到 ASIO 驱动";
                return false;
            }
            clsid = devs.front().id;
            std::lock_guard<std::mutex> lock(infoMutex_);
            currentDeviceId_ = clsid;
            currentDeviceName_ = devs.front().name;
        }
        audioThread_ = std::thread(&AudioEngine::asioThreadMain, this, clsid);
    } else {
        audioThread_ = std::thread(&AudioEngine::wasapiThreadMain, this, mode, deviceId);
    }

    // Brief wait for thread to report initial startup
    for (int i = 0; i < 40; ++i) {
        if (running_.load(std::memory_order_acquire)) return true;
        if (stopRequested_.load(std::memory_order_acquire)) return false;
        Sleep(15);
    }
    return running_.load(std::memory_order_acquire);
}

void AudioEngine::stop() {
    stopRequested_.store(true, std::memory_order_release);
    if (audioThread_.joinable()) {
        audioThread_.join();
    }
    running_.store(false, std::memory_order_release);
}

std::wstring AudioEngine::currentDeviceId() const {
    std::lock_guard<std::mutex> lock(infoMutex_);
    return currentDeviceId_;
}

std::wstring AudioEngine::currentDeviceName() const {
    std::lock_guard<std::mutex> lock(infoMutex_);
    return currentDeviceName_;
}

std::wstring AudioEngine::statusText() const {
    std::lock_guard<std::mutex> lock(infoMutex_);
    return statusText_;
}

void AudioEngine::requestAsioControlPanel() {
    asioControlPanelRequested_.store(true, std::memory_order_release);
}

bool AudioEngine::setSoundSourceMode(SoundSourceMode mode) {
    if (mode == SoundSourceMode::PianoUsbAudio) {
        if (startRolandCapture()) {
            soundSourceMode_.store(SoundSourceMode::PianoUsbAudio, std::memory_order_release);
            if (synth_) synth_->allNotesOff();
            return true;
        }
        soundSourceMode_.store(SoundSourceMode::PcSynth, std::memory_order_release);
        return false;
    } else if (mode == SoundSourceMode::PianoDirectMonitor) {
        soundSourceMode_.store(SoundSourceMode::PianoDirectMonitor, std::memory_order_release);
        stopRolandCapture();
        if (synth_) synth_->allNotesOff();
        return true;
    } else {
        soundSourceMode_.store(SoundSourceMode::PcSynth, std::memory_order_release);
        stopRolandCapture();
        return true;
    }
}

void AudioEngine::setCaptureDeviceId(const std::wstring& deviceId) {
    {
        std::lock_guard<std::mutex> lock(captureInfoMutex_);
        preferredCaptureDeviceId_ = deviceId;
    }
    if (soundSourceMode_.load(std::memory_order_acquire) == SoundSourceMode::PianoUsbAudio) {
        startRolandCapture();
    }
}

std::wstring AudioEngine::captureDeviceId() const {
    std::lock_guard<std::mutex> lock(captureInfoMutex_);
    return preferredCaptureDeviceId_;
}

std::wstring AudioEngine::rolandCaptureDeviceName() const {
    std::lock_guard<std::mutex> lock(captureInfoMutex_);
    return captureDeviceName_;
}

std::wstring AudioEngine::rolandCaptureStatus() const {
    std::lock_guard<std::mutex> lock(captureInfoMutex_);
    return captureStatus_;
}

bool AudioEngine::startRolandCapture() {
    stopRolandCapture();
    captureStopRequested_.store(false, std::memory_order_release);
    capWritePos_.store(0, std::memory_order_release);
    capReadPos_.store(0, std::memory_order_release);
    rolandInputPeak_.store(0.0f, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(captureInfoMutex_);
        captureStatus_ = L"正在连接电钢 USB 音频...";
    }

    captureThread_ = std::thread(&AudioEngine::rolandCaptureThreadMain, this);
    for (int i = 0; i < 40; ++i) {
        if (captureRunning_.load(std::memory_order_acquire)) return true;
        if (captureStopRequested_.load(std::memory_order_acquire)) return false;
        Sleep(15);
    }
    return captureRunning_.load(std::memory_order_acquire);
}

void AudioEngine::stopRolandCapture() {
    captureStopRequested_.store(true, std::memory_order_release);
    if (captureThread_.joinable()) {
        captureThread_.join();
    }
    captureRunning_.store(false, std::memory_order_release);
    rolandInputPeak_.store(0.0f, std::memory_order_relaxed);
}

void AudioEngine::rolandCaptureThreadMain() {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ScopedProAudioPriority proAudio;

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDeviceCollection* col = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* capClient = nullptr;
    IAudioCaptureClient* captureSvc = nullptr;
    WAVEFORMATEX* capFmt = nullptr;
    HANDLE ev = nullptr;

    auto setCapErr = [&](const std::wstring& msg) {
        std::lock_guard<std::mutex> lock(captureInfoMutex_);
        captureStatus_ = msg;
        captureStopRequested_.store(true, std::memory_order_release);
    };

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        setCapErr(L"无法枚举音频输入设备");
        goto cleanup;
    }

    hr = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &col);
    if (FAILED(hr) || !col) {
        setCapErr(L"未找到活动录音/线路输入设备");
        goto cleanup;
    }

    {
        std::wstring wantedId;
        {
            std::lock_guard<std::mutex> lock(captureInfoMutex_);
            wantedId = preferredCaptureDeviceId_;
        }

        UINT count = 0;
        col->GetCount(&count);
        std::wstring chosenName, chosenId;
        static const wchar_t* kCapKeywords[] = {
            L"roland", L"yamaha", L"kawai", L"casio", L"korg", L"nord",
            L"digital piano", L"piano", L"fp-", L"线路", L"line in", L"line ("
        };

        // 1. Try user-selected capture device ID first
        if (!wantedId.empty()) {
            if (SUCCEEDED(enumerator->GetDevice(wantedId.c_str(), &device)) && device) {
                chosenId = wantedId;
                IPropertyStore* props = nullptr;
                if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
                    PROPVARIANT pv;
                    PropVariantInit(&pv);
                    if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                        chosenName = pv.pwszVal;
                    }
                    PropVariantClear(&pv);
                    props->Release();
                }
            }
        }

        // 2. Otherwise auto-match digital piano / Line-In capture endpoint
        if (!device) {
            for (UINT i = 0; i < count; ++i) {
                IMMDevice* d = nullptr;
                if (SUCCEEDED(col->Item(i, &d)) && d) {
                    std::wstring fname, fid;
                    LPWSTR rawId = nullptr;
                    if (SUCCEEDED(d->GetId(&rawId)) && rawId) { fid = rawId; CoTaskMemFree(rawId); }
                    IPropertyStore* props = nullptr;
                    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &props)) && props) {
                        PROPVARIANT pv;
                        PropVariantInit(&pv);
                        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                            fname = pv.pwszVal;
                        }
                        PropVariantClear(&pv);
                        props->Release();
                    }
                    std::wstring low = fname;
                    for (wchar_t& c : low) c = static_cast<wchar_t>(towlower(c));
                    bool matched = false;
                    for (const wchar_t* kw : kCapKeywords) {
                        if (low.find(kw) != std::wstring::npos) { matched = true; break; }
                    }
                    if (matched) {
                        device = d;
                        chosenName = fname;
                        chosenId = fid;
                        break;
                    }
                    d->Release();
                }
            }
        }

        if (!device) {
            setCapErr(L"未自动检测到电钢 USB 音频/线路输入（可在音频设置中手动选择，或改用电脑 SF2 / 耳机直插钢琴模式）");
            goto cleanup;
        }
        std::lock_guard<std::mutex> lock(captureInfoMutex_);
        captureDeviceName_ = chosenName;
        captureDeviceId_ = chosenId;
    }

    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&capClient));
    if (FAILED(hr) || !capClient) {
        setCapErr(L"无法激活电钢 USB 音频输入");
        goto cleanup;
    }

    hr = capClient->GetMixFormat(&capFmt);
    if (FAILED(hr) || !capFmt) {
        setCapErr(L"无法读取电钢音频格式");
        goto cleanup;
    }

    ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!ev) {
        setCapErr(L"创建采集事件失败");
        goto cleanup;
    }

    {
        bool initedLowLat = false;
        IAudioClient3* c3 = nullptr;
        if (SUCCEEDED(capClient->QueryInterface(__uuidof(IAudioClient3), reinterpret_cast<void**>(&c3))) && c3) {
            UINT32 defP = 0, fundP = 0, minP = 0, maxP = 0;
            if (SUCCEEDED(c3->GetSharedModeEnginePeriod(capFmt, &defP, &fundP, &minP, &maxP)) && minP > 0) {
                if (SUCCEEDED(c3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, minP, capFmt, nullptr))) {
                    initedLowLat = true;
                }
            }
            c3->Release();
        }
        if (!initedLowLat) {
            REFERENCE_TIME defP = 0, minP = 0;
            capClient->GetDevicePeriod(&defP, &minP);
            hr = capClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                       minP > 0 ? minP : defP, 0, capFmt, nullptr);
            if (FAILED(hr)) {
                setCapErr(L"电钢 USB 音频采集初始化失败");
                goto cleanup;
            }
        }
    }

    if (FAILED(capClient->SetEventHandle(ev))) {
        setCapErr(L"绑定电钢采集事件失败");
        goto cleanup;
    }

    if (FAILED(capClient->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&captureSvc))) || !captureSvc) {
        setCapErr(L"获取音频采集服务失败");
        goto cleanup;
    }

    if (FAILED(capClient->Start())) {
        setCapErr(L"启动电钢 USB 音频采集失败");
        goto cleanup;
    }

    {
        std::lock_guard<std::mutex> lock(captureInfoMutex_);
        captureStatus_ = L"电钢 USB 原声直通运行中";
    }
    captureRunning_.store(true, std::memory_order_release);

    {
        const int capSr = static_cast<int>(capFmt->nSamplesPerSec);
        const int ch = std::max<int>(1, capFmt->nChannels);
        const bool isFlt = isFloatFormat(capFmt) && capFmt->wBitsPerSample == 32;
        const int bits = capFmt->wBitsPerSample;

        double resampPhase = 0.0;
        float prevL = 0.0f, prevR = 0.0f;

        while (!captureStopRequested_.load(std::memory_order_acquire)) {
            DWORD wr = WaitForSingleObject(ev, 30);
            if (captureStopRequested_.load(std::memory_order_acquire)) break;
            if (wr != WAIT_OBJECT_0) continue;

            UINT32 packetFrames = 0;
            while (SUCCEEDED(captureSvc->GetNextPacketSize(&packetFrames)) && packetFrames > 0) {
                BYTE* data = nullptr;
                UINT32 framesAvail = 0;
                DWORD flags = 0;
                if (FAILED(captureSvc->GetBuffer(&data, &framesAvail, &flags, nullptr, nullptr))) break;

                int outSr = sampleRate_.load(std::memory_order_relaxed);
                if (outSr <= 0) outSr = capSr;
                double ratio = static_cast<double>(capSr) / static_cast<double>(outSr);

                bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data;
                float blockPeak = 0.0f;

                uint32_t wPos = capWritePos_.load(std::memory_order_relaxed);
                auto readFrame = [&](UINT32 idx, float& l, float& r) {
                    if (silent) { l = 0.0f; r = 0.0f; return; }
                    if (isFlt) {
                        const float* fp = reinterpret_cast<const float*>(data) + idx * ch;
                        l = fp[0];
                        r = (ch >= 2) ? fp[1] : l;
                    } else if (bits == 16) {
                        const int16_t* sp = reinterpret_cast<const int16_t*>(data) + idx * ch;
                        l = sp[0] * (1.0f / 32768.0f);
                        r = (ch >= 2) ? (sp[1] * (1.0f / 32768.0f)) : l;
                    } else if (bits == 32) {
                        const int32_t* ip = reinterpret_cast<const int32_t*>(data) + idx * ch;
                        l = static_cast<float>(ip[0] * (1.0 / 2147483648.0));
                        r = (ch >= 2) ? static_cast<float>(ip[1] * (1.0 / 2147483648.0)) : l;
                    } else {
                        l = 0.0f; r = 0.0f;
                    }
                };

                if (std::fabs(ratio - 1.0) < 0.0005) {
                    for (UINT32 i = 0; i < framesAvail; ++i) {
                        float l = 0.0f, r = 0.0f;
                        readFrame(i, l, r);
                        blockPeak = std::max(blockPeak, std::max(std::fabs(l), std::fabs(r)));
                        uint32_t slot = wPos & (kCapRingFrames - 1);
                        capRing_[slot * 2]     = l;
                        capRing_[slot * 2 + 1] = r;
                        wPos++;
                    }
                } else {
                    // Linear resample when Roland USB SR (e.g. 44.1k) != Headset SR (e.g. 48k)
                    while (resampPhase < static_cast<double>(framesAvail)) {
                        int i0 = static_cast<int>(std::floor(resampPhase));
                        float frac = static_cast<float>(resampPhase - static_cast<double>(i0));
                        float l0 = prevL, r0 = prevR, l1 = 0.0f, r1 = 0.0f;
                        if (i0 >= 0 && static_cast<UINT32>(i0) < framesAvail) readFrame(static_cast<UINT32>(i0), l0, r0);
                        UINT32 i1 = std::min<UINT32>(static_cast<UINT32>(std::max(0, i0 + 1)), framesAvail - 1);
                        readFrame(i1, l1, r1);
                        float l = l0 + (l1 - l0) * frac;
                        float r = r0 + (r1 - r0) * frac;
                        blockPeak = std::max(blockPeak, std::max(std::fabs(l), std::fabs(r)));
                        uint32_t slot = wPos & (kCapRingFrames - 1);
                        capRing_[slot * 2]     = l;
                        capRing_[slot * 2 + 1] = r;
                        wPos++;
                        resampPhase += ratio;
                    }
                    if (framesAvail > 0) {
                        readFrame(framesAvail - 1, prevL, prevR);
                        resampPhase -= static_cast<double>(framesAvail);
                    }
                }

                capWritePos_.store(wPos, std::memory_order_release);
                rolandInputPeak_.store(blockPeak, std::memory_order_relaxed);
                captureSvc->ReleaseBuffer(framesAvail);
            }
        }
        capClient->Stop();
    }

cleanup:
    captureRunning_.store(false, std::memory_order_release);
    if (ev) CloseHandle(ev);
    if (capFmt) CoTaskMemFree(capFmt);
    if (captureSvc) captureSvc->Release();
    if (capClient) capClient->Release();
    if (device) device->Release();
    if (col) col->Release();
    if (enumerator) enumerator->Release();
    if (SUCCEEDED(hrCom)) CoUninitialize();
}

void AudioEngine::setMetronomeEnabled(bool enabled) {
    metroEnabled_.store(enabled, std::memory_order_release);
}

void AudioEngine::setMetronomeBpm(int bpm) {
    metroBpm_.store(std::clamp(bpm, 20, 300), std::memory_order_relaxed);
}

void AudioEngine::setMetronomeTimeSig(int beatsPerBar, int beatUnit) {
    metroBeatsPerBar_.store(std::clamp(beatsPerBar, 1, 16), std::memory_order_relaxed);
    int unit = (beatUnit == 1 || beatUnit == 2 || beatUnit == 4 || beatUnit == 8) ? beatUnit : 4;
    metroBeatUnit_.store(unit, std::memory_order_relaxed);
}

void AudioEngine::setMetronomeBeatsPerBar(int beats) {
    metroBeatsPerBar_.store(std::clamp(beats, 1, 16), std::memory_order_relaxed);
}

void AudioEngine::setMetronomeVolumeDb(float db) {
    if (db <= -99.0f) {
        metroVolumeDb_.store(-100.0f, std::memory_order_relaxed);
    } else {
        metroVolumeDb_.store(std::clamp(db, -35.0f, 20.0f), std::memory_order_relaxed);
    }
}

void AudioEngine::setMetronomeSound(MetronomeSound sound) {
    metroSound_.store(static_cast<int>(sound), std::memory_order_relaxed);
}

void AudioEngine::setMetronomeAccent(bool accent) {
    metroAccent_.store(accent, std::memory_order_relaxed);
}

void AudioEngine::triggerCountInClick(bool accented) {
    metroOneShotClick_.store(accented ? 2 : 1, std::memory_order_release);
}

MetronomeState AudioEngine::getMetronomeState() const {
    MetronomeState st{};
    st.enabled = metroEnabled_.load(std::memory_order_relaxed);
    st.bpm = metroBpm_.load(std::memory_order_relaxed);
    st.beatsPerBar = metroBeatsPerBar_.load(std::memory_order_relaxed);
    st.beatUnit = metroBeatUnit_.load(std::memory_order_relaxed);
    st.currentBeat = metroCurrentBeat_.load(std::memory_order_relaxed);
    st.beatPhase = metroBeatPhase_.load(std::memory_order_relaxed);
    st.beatFlash = metroBeatFlash_.load(std::memory_order_relaxed);
    st.volumeDb = metroVolumeDb_.load(std::memory_order_relaxed);
    st.accentFirst = metroAccent_.load(std::memory_order_relaxed);
    st.sound = static_cast<MetronomeSound>(metroSound_.load(std::memory_order_relaxed));
    st.totalBeats = metroTotalBeats_.load(std::memory_order_relaxed);
    return st;
}

void AudioEngine::setPreRenderHook(PreRenderHook hook) {
    std::lock_guard<std::mutex> lock(hookMutex_);
    preRenderHook_ = std::move(hook);
}

void AudioEngine::mixMetronome(float* interleavedStereo, int numFrames, int sr) {
    bool enabled = metroEnabled_.load(std::memory_order_relaxed);
    int oneShot = metroOneShotClick_.exchange(0, std::memory_order_acquire);
    bool hasTail = (metroEnv1_ > 0.00025f || metroSnapEnv_ > 0.00025f || metroBellEnv_ > 0.00025f);
    if (!enabled && oneShot == 0 && !hasTail) {
        metroWasEnabled_ = false;
        metroBeatFlash_.store(0.0f, std::memory_order_relaxed);
        metroBeatPhase_.store(0.0f, std::memory_order_relaxed);
        return;
    }

    int bpm = metroBpm_.load(std::memory_order_relaxed);
    int bpb = std::max(1, metroBeatsPerBar_.load(std::memory_order_relaxed));
    float volDb = metroVolumeDb_.load(std::memory_order_relaxed);
    bool silent = (volDb <= -99.0f);
    float volGain = silent ? 0.0f : std::pow(10.0f, volDb / 20.0f);
    bool accentOn = metroAccent_.load(std::memory_order_relaxed);
    auto sound = static_cast<MetronomeSound>(metroSound_.load(std::memory_order_relaxed));
    double samplesPerBeat = (60.0 / static_cast<double>(bpm)) * static_cast<double>(sr);

    auto triggerBeatClick = [&](bool isAccent) {
        if (silent) {
            metroEnv1_ = metroEnv2_ = metroEnv3_ = metroSnapEnv_ = metroBellEnv_ = 0.0f;
            return;
        }
        metroPhase1_ = metroPhase2_ = metroPhase3_ = 0.0f;
        metroBellPhase1_ = metroBellPhase2_ = 0.0f;
        metroHpPrev_ = metroHpPrev2_ = metroWoodLp_ = 0.0f;
        metroBellEnv_ = 0.0f;

        if (sound == MetronomeSound::Realistic) {
            // Realistic physical mahogany pyramid metronome:
            // Alternating left/right "tick-tock" wooden cavity modes + mechanical latch snap + subtle brass bell on beat 1
            bool isTock = ((metroBeatCount_ & 1ULL) != 0);
            float tilt = isTock ? 0.92f : 1.0f;
            metroFreq1_ = (isAccent ? 920.0f : 820.0f) * tilt;
            metroFreq2_ = (isAccent ? 1860.0f : 1640.0f) * tilt;
            metroFreq3_ = (isAccent ? 3180.0f : 2840.0f) * tilt;
            metroEnv1_   = isAccent ? 0.86f : 0.72f;
            metroEnv2_   = isAccent ? 0.48f : 0.38f;
            metroEnv3_   = isAccent ? 0.22f : 0.16f;
            metroSnapEnv_= isAccent ? 0.92f : 0.78f;
            metroDecay1_ = std::exp(-5.6f / (0.015f * static_cast<float>(sr)));
            metroDecay2_ = std::exp(-6.0f / (0.0085f * static_cast<float>(sr)));
            metroDecay3_ = std::exp(-6.4f / (0.0042f * static_cast<float>(sr)));
            metroSnapDecay_ = std::exp(-6.8f / (0.0018f * static_cast<float>(sr)));
            if (isAccent) {
                // Warm real brass bell ping layered softly on beat 1
                metroBellEnv_ = 0.30f;
                metroBellDecay_ = std::exp(-5.5f / (0.085f * static_cast<float>(sr)));
            }
            metroMixGain_ = 0.64f;
        } else if (sound == MetronomeSound::Drumsticks) {
            // Pianoteq-style crisp hickory/maple drumsticks click
            metroFreq1_ = isAccent ? 2280.0f : 1680.0f;
            metroFreq2_ = isAccent ? 3820.0f : 2840.0f;
            metroFreq3_ = isAccent ? 5980.0f : 4450.0f;
            metroEnv1_   = isAccent ? 0.78f : 0.62f;
            metroEnv2_   = isAccent ? 0.52f : 0.40f;
            metroEnv3_   = isAccent ? 0.30f : 0.22f;
            metroSnapEnv_= isAccent ? 1.15f : 0.88f;
            metroDecay1_ = std::exp(-6.2f / ((isAccent ? 0.0068f : 0.0056f) * static_cast<float>(sr)));
            metroDecay2_ = std::exp(-6.5f / ((isAccent ? 0.0044f : 0.0036f) * static_cast<float>(sr)));
            metroDecay3_ = std::exp(-6.8f / (0.0026f * static_cast<float>(sr)));
            metroSnapDecay_ = std::exp(-7.0f / (0.0012f * static_cast<float>(sr)));
            metroMixGain_ = 0.62f;
        } else if (sound == MetronomeSound::Mechanical) {
            // Sharp escapement tick + crisp high ping on accent
            metroFreq1_ = isAccent ? 2450.0f : 1340.0f;
            metroFreq2_ = isAccent ? 4900.0f : 2680.0f;
            metroFreq3_ = isAccent ? 7100.0f : 3950.0f;
            metroEnv1_   = isAccent ? 0.70f : 0.68f;
            metroEnv2_   = isAccent ? 0.55f : 0.34f;
            metroEnv3_   = isAccent ? 0.25f : 0.14f;
            metroSnapEnv_= isAccent ? 0.95f : 0.85f;
            metroDecay1_ = std::exp(-5.8f / ((isAccent ? 0.022f : 0.0085f) * static_cast<float>(sr)));
            metroDecay2_ = std::exp(-6.0f / ((isAccent ? 0.015f : 0.0050f) * static_cast<float>(sr)));
            metroDecay3_ = std::exp(-6.5f / (0.0035f * static_cast<float>(sr)));
            metroSnapDecay_ = std::exp(-6.8f / (0.0014f * static_cast<float>(sr)));
            metroMixGain_ = 0.58f;
        } else if (sound == MetronomeSound::Woodblock) {
            // Hollow orchestral woodblock
            metroFreq1_ = isAccent ? 1040.0f : 760.0f;
            metroFreq2_ = isAccent ? 2090.0f : 1530.0f;
            metroFreq3_ = isAccent ? 3420.0f : 2580.0f;
            metroEnv1_   = isAccent ? 0.92f : 0.78f;
            metroEnv2_   = isAccent ? 0.34f : 0.26f;
            metroEnv3_   = isAccent ? 0.14f : 0.10f;
            metroSnapEnv_= isAccent ? 0.55f : 0.42f;
            metroDecay1_ = std::exp(-5.6f / ((isAccent ? 0.017f : 0.014f) * static_cast<float>(sr)));
            metroDecay2_ = std::exp(-6.0f / (0.009f * static_cast<float>(sr)));
            metroDecay3_ = std::exp(-6.4f / (0.004f * static_cast<float>(sr)));
            metroSnapDecay_ = std::exp(-6.5f / (0.0018f * static_cast<float>(sr)));
            metroMixGain_ = 0.60f;
        } else {
            // Clean electronic quartz click
            metroFreq1_ = isAccent ? 1760.0f : 1174.66f;
            metroFreq2_ = isAccent ? 3520.0f : 2349.32f;
            metroFreq3_ = 0.0f;
            metroEnv1_   = isAccent ? 0.85f : 0.68f;
            metroEnv2_   = isAccent ? 0.16f : 0.12f;
            metroEnv3_   = 0.0f;
            metroSnapEnv_= 0.15f;
            metroDecay1_ = std::exp(-5.5f / (0.014f * static_cast<float>(sr)));
            metroDecay2_ = std::exp(-6.0f / (0.008f * static_cast<float>(sr)));
            metroDecay3_ = 0.9f;
            metroSnapDecay_ = std::exp(-7.0f / (0.0008f * static_cast<float>(sr)));
            metroMixGain_ = 0.55f;
        }
    };

    if (oneShot != 0) {
        metroBeatCount_++;
        triggerBeatClick(oneShot == 2);
    }

    if (enabled && !metroWasEnabled_) {
        metroWasEnabled_ = true;
        metroSampleCounter_ = 0.0;
        metroBeatIdx_ = 0;
        metroBeatCount_ = 0;
        triggerBeatClick(accentOn);
        metroCurrentBeat_.store(0, std::memory_order_relaxed);
        metroTotalBeats_.store(0, std::memory_order_relaxed);
        metroBeatFlash_.store(1.0f, std::memory_order_relaxed);
    } else if (!enabled) {
        metroWasEnabled_ = false;
    }

    float flashDecay = std::exp(-4.0f / (0.16f * static_cast<float>(sr)));
    float flash = metroBeatFlash_.load(std::memory_order_relaxed);

    for (int f = 0; f < numFrames; ++f) {
        if (enabled) {
            metroSampleCounter_ += 1.0;
            if (metroSampleCounter_ >= samplesPerBeat) {
                metroSampleCounter_ -= samplesPerBeat;
                metroBeatIdx_ = (metroBeatIdx_ + 1) % bpb;
                metroBeatCount_++;
                triggerBeatClick(accentOn && metroBeatIdx_ == 0);
                metroCurrentBeat_.store(metroBeatIdx_, std::memory_order_relaxed);
                metroTotalBeats_.store(metroBeatCount_, std::memory_order_relaxed);
                flash = 1.0f;
            }
        }

        if (metroEnv1_ > 0.00025f || metroSnapEnv_ > 0.00025f || metroBellEnv_ > 0.00025f) {
            metroRng_ ^= metroRng_ << 13;
            metroRng_ ^= metroRng_ >> 17;
            metroRng_ ^= metroRng_ << 5;
            float white = (static_cast<float>(metroRng_ & 0xFFFFu) / 32768.0f) - 1.0f;
            float hp1 = white - metroHpPrev_;
            float hp2 = hp1 - metroHpPrev2_;
            metroHpPrev_ = white;
            metroHpPrev2_ = hp1;

            float snap = 0.0f;
            if (sound == MetronomeSound::Realistic) {
                // Warm band-limited wood impact knock (lowpassed slightly for organic wooden realism)
                metroWoodLp_ = metroWoodLp_ * 0.58f + hp1 * 0.42f;
                snap = metroWoodLp_ * 0.44f * metroSnapEnv_;
            } else {
                snap = hp2 * 0.24f * metroSnapEnv_;
            }

            float body = std::sin(metroPhase1_) * metroEnv1_
                       + std::sin(metroPhase2_) * metroEnv2_
                       + std::sin(metroPhase3_) * metroEnv3_;

            if (metroBellEnv_ > 0.00025f) {
                body += (std::sin(metroBellPhase1_) * 0.72f + std::sin(metroBellPhase2_) * 0.28f) * metroBellEnv_;
                metroBellPhase1_ += kTwoPi * 2637.0f / static_cast<float>(sr);
                metroBellPhase2_ += kTwoPi * 5340.0f / static_cast<float>(sr);
                if (metroBellPhase1_ >= kTwoPi) metroBellPhase1_ -= kTwoPi;
                if (metroBellPhase2_ >= kTwoPi) metroBellPhase2_ -= kTwoPi;
                metroBellEnv_ *= metroBellDecay_;
            }

            metroPhase1_ += kTwoPi * metroFreq1_ / static_cast<float>(sr);
            metroPhase2_ += kTwoPi * metroFreq2_ / static_cast<float>(sr);
            metroPhase3_ += kTwoPi * metroFreq3_ / static_cast<float>(sr);
            if (metroPhase1_ >= kTwoPi) metroPhase1_ -= kTwoPi;
            if (metroPhase2_ >= kTwoPi) metroPhase2_ -= kTwoPi;
            if (metroPhase3_ >= kTwoPi) metroPhase3_ -= kTwoPi;

            metroEnv1_ *= metroDecay1_;
            metroEnv2_ *= metroDecay2_;
            metroEnv3_ *= metroDecay3_;
            metroSnapEnv_ *= metroSnapDecay_;

            float click = (body + snap) * volGain * metroMixGain_;
            interleavedStereo[f * 2]     = std::clamp(interleavedStereo[f * 2] + click, -1.0f, 1.0f);
            interleavedStereo[f * 2 + 1] = std::clamp(interleavedStereo[f * 2 + 1] + click, -1.0f, 1.0f);
        }
        flash *= flashDecay;
    }

    metroBeatFlash_.store(flash, std::memory_order_relaxed);
    metroBeatPhase_.store(static_cast<float>(std::clamp(metroSampleCounter_ / samplesPerBeat, 0.0, 1.0)),
                          std::memory_order_relaxed);
}

void AudioEngine::renderAudioBlock(float* interleavedStereo, int numFrames) {
    int sr = sampleRate_.load(std::memory_order_relaxed);

    // Invoke optional playback scheduler hook (non-blocking try_lock)
    {
        std::unique_lock<std::mutex> lk(hookMutex_, std::try_to_lock);
        if (lk.owns_lock() && preRenderHook_) {
            preRenderHook_(numFrames, sr);
        }
    }

    auto srcMode = soundSourceMode_.load(std::memory_order_acquire);
    if (srcMode == SoundSourceMode::PianoUsbAudio && captureRunning_.load(std::memory_order_acquire)) {
        uint32_t wPos = capWritePos_.load(std::memory_order_acquire);
        uint32_t rPos = capReadPos_.load(std::memory_order_relaxed);
        uint32_t avail = wPos - rPos;

        // Keep latency ultra-low (~6ms target) and prevent clock drift accumulation
        uint32_t targetFill = static_cast<uint32_t>(std::max(numFrames * 2, 256));
        if (avail > targetFill + 512) {
            rPos = wPos - targetFill;
            avail = targetFill;
        }

        float gain = synth_ ? static_cast<PianoSynthEngine*>(synth_)->masterVolume() : 1.0f;
        uint32_t toRead = std::min<uint32_t>(avail, static_cast<uint32_t>(numFrames));
        for (uint32_t i = 0; i < toRead; ++i) {
            uint32_t slot = (rPos + i) & (kCapRingFrames - 1);
            interleavedStereo[i * 2]     = std::tanh(capRing_[slot * 2] * gain);
            interleavedStereo[i * 2 + 1] = std::tanh(capRing_[slot * 2 + 1] * gain);
        }
        for (uint32_t i = toRead; i < static_cast<uint32_t>(numFrames); ++i) {
            interleavedStereo[i * 2]     = 0.0f;
            interleavedStereo[i * 2 + 1] = 0.0f;
        }
        capReadPos_.store(rPos + toRead, std::memory_order_release);
    } else if (srcMode == SoundSourceMode::PianoDirectMonitor) {
        // Direct-to-piano headphones: keep PC synth silent for live keys (metronome still mixes cleanly below!)
        std::memset(interleavedStereo, 0, static_cast<size_t>(numFrames) * 2 * sizeof(float));
    } else if (synth_) {
        synth_->render(interleavedStereo, numFrames);
    } else {
        std::memset(interleavedStereo, 0, static_cast<size_t>(numFrames) * 2 * sizeof(float));
    }

    mixMetronome(interleavedStereo, numFrames, sr);
}

// ============================================================================
// WASAPI Shared (Low-Latency IAudioClient3) & Exclusive Thread
// ============================================================================
void AudioEngine::wasapiThreadMain(AudioDriverMode mode, std::wstring deviceId) {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ScopedProAudioPriority proAudio;

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* audioClient = nullptr;
    IAudioRenderClient* renderClient = nullptr;
    WAVEFORMATEX* mixFmt = nullptr;
    WAVEFORMATEX* activeFmt = nullptr;
    WAVEFORMATEXTENSIBLE customFmt{};
    HANDLE eventHandle = nullptr;

    auto setErr = [&](const std::wstring& msg) {
        std::lock_guard<std::mutex> lock(infoMutex_);
        statusText_ = msg;
        stopRequested_.store(true, std::memory_order_release);
    };

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        setErr(L"WASAPI 初始化失败 (无法创建枚举器)");
        goto cleanup;
    }

    if (!deviceId.empty()) {
        hr = enumerator->GetDevice(deviceId.c_str(), &device);
    }
    if (FAILED(hr) || !device) {
        hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    }
    if (FAILED(hr) || !device) {
        setErr(L"未找到可用的音频输出设备（耳机）");
        goto cleanup;
    }

    // Read device friendly name & ID
    {
        LPWSTR actualId = nullptr;
        device->GetId(&actualId);
        std::wstring friendly = L"默认音频设备";
        IPropertyStore* props = nullptr;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                friendly = pv.pwszVal;
            }
            PropVariantClear(&pv);
            props->Release();
        }
        std::lock_guard<std::mutex> lock(infoMutex_);
        if (actualId) {
            currentDeviceId_ = actualId;
            CoTaskMemFree(actualId);
        }
        currentDeviceName_ = friendly;
    }

    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&audioClient));
    if (FAILED(hr) || !audioClient) {
        setErr(L"无法激活音频设备");
        goto cleanup;
    }

    hr = audioClient->GetMixFormat(&mixFmt);
    if (FAILED(hr) || !mixFmt) {
        setErr(L"无法获取音频格式");
        goto cleanup;
    }
    activeFmt = mixFmt;

    eventHandle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!eventHandle) {
        setErr(L"创建音频事件失败");
        goto cleanup;
    }

    if (mode == AudioDriverMode::WasapiExclusive) {
        // Try standard exclusive formats systematically (mix format -> 32/24/16-bit PCM @ device rate -> 48k/44.1k 16-bit)
        hr = audioClient->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, activeFmt, nullptr);
        if (hr != S_OK) {
            const DWORD rates[3] = { mixFmt->nSamplesPerSec, 48000, 44100 };
            const int bitOptions[3] = { 32, 24, 16 };
            bool found = false;
            for (DWORD srTry : rates) {
                for (int bits : bitOptions) {
                    std::memset(&customFmt, 0, sizeof(customFmt));
                    customFmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
                    customFmt.Format.nChannels = 2;
                    customFmt.Format.nSamplesPerSec = srTry;
                    customFmt.Format.wBitsPerSample = static_cast<WORD>(bits);
                    customFmt.Format.nBlockAlign = static_cast<WORD>(2 * (bits / 8));
                    customFmt.Format.nAvgBytesPerSec = srTry * customFmt.Format.nBlockAlign;
                    customFmt.Format.cbSize = 22;
                    customFmt.Samples.wValidBitsPerSample = static_cast<WORD>(bits);
                    customFmt.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
                    customFmt.SubFormat = kSubFormatPcm;
                    if (audioClient->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                                       reinterpret_cast<WAVEFORMATEX*>(&customFmt), nullptr) == S_OK) {
                        activeFmt = reinterpret_cast<WAVEFORMATEX*>(&customFmt);
                        found = true;
                        break;
                    }
                }
                if (found) break;
            }
            if (!found) {
                customFmt.Format.wFormatTag = WAVE_FORMAT_PCM;
                customFmt.Format.nChannels = 2;
                customFmt.Format.nSamplesPerSec = 48000;
                customFmt.Format.wBitsPerSample = 16;
                customFmt.Format.nBlockAlign = 4;
                customFmt.Format.nAvgBytesPerSec = 48000 * 4;
                customFmt.Format.cbSize = 0;
                activeFmt = reinterpret_cast<WAVEFORMATEX*>(&customFmt);
            }
        }

        REFERENCE_TIME defPeriod = 0, minPeriod = 0;
        audioClient->GetDevicePeriod(&defPeriod, &minPeriod);
        REFERENCE_TIME targetPeriod = (minPeriod > 0) ? minPeriod : defPeriod;

        hr = audioClient->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                     AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                     targetPeriod, targetPeriod, activeFmt, nullptr);
        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
            UINT32 alignedFrames = 0;
            audioClient->GetBufferSize(&alignedFrames);
            audioClient->Release();
            audioClient = nullptr;
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&audioClient));
            if (SUCCEEDED(hr) && audioClient) {
                targetPeriod = static_cast<REFERENCE_TIME>((10000000.0 * alignedFrames / activeFmt->nSamplesPerSec) + 0.5);
                hr = audioClient->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                             AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                             targetPeriod, targetPeriod, activeFmt, nullptr);
            }
        }
        if (FAILED(hr)) {
            setErr(L"WASAPI 独占模式初始化失败（设备可能被占用或不支持独占，请切换共享模式）");
            goto cleanup;
        }
    } else {
        // WASAPI Shared: prefer IAudioClient3 low-latency engine period!
        bool initializedLowLatency = false;
        IAudioClient3* client3 = nullptr;
        if (SUCCEEDED(audioClient->QueryInterface(__uuidof(IAudioClient3), reinterpret_cast<void**>(&client3))) && client3) {
            UINT32 defP = 0, fundP = 0, minP = 0, maxP = 0;
            if (SUCCEEDED(client3->GetSharedModeEnginePeriod(activeFmt, &defP, &fundP, &minP, &maxP)) && minP > 0) {
                if (SUCCEEDED(client3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, minP, activeFmt, nullptr))) {
                    initializedLowLatency = true;
                }
            }
            client3->Release();
        }
        if (!initializedLowLatency) {
            REFERENCE_TIME defPeriod = 0, minPeriod = 0;
            audioClient->GetDevicePeriod(&defPeriod, &minPeriod);
            hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                         AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                         defPeriod, 0, activeFmt, nullptr);
            if (FAILED(hr)) {
                setErr(L"WASAPI 共享模式初始化失败");
                goto cleanup;
            }
        }
    }

    hr = audioClient->SetEventHandle(eventHandle);
    if (FAILED(hr)) {
        setErr(L"WASAPI 事件绑定失败");
        goto cleanup;
    }

    hr = audioClient->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&renderClient));
    if (FAILED(hr) || !renderClient) {
        setErr(L"无法获取音频渲染客户端");
        goto cleanup;
    }

    {
        UINT32 bufFrames = 0;
        audioClient->GetBufferSize(&bufFrames);
        int sr = static_cast<int>(activeFmt->nSamplesPerSec);
        sampleRate_.store(sr, std::memory_order_release);
        bufferFrames_.store(static_cast<int>(bufFrames), std::memory_order_release);
        if (synth_) synth_->setSampleRate(sr);

        double latMs = (static_cast<double>(bufFrames) * 1000.0) / static_cast<double>(sr);
        latencyMs_.store(latMs, std::memory_order_relaxed);

        // Pre-fill silence before starting
        BYTE* dataPtr = nullptr;
        if (SUCCEEDED(renderClient->GetBuffer(bufFrames, &dataPtr)) && dataPtr) {
            std::memset(dataPtr, 0, static_cast<size_t>(bufFrames) * activeFmt->nBlockAlign);
            renderClient->ReleaseBuffer(bufFrames, 0);
        }

        hr = audioClient->Start();
        if (FAILED(hr)) {
            setErr(L"启动音频流失败");
            goto cleanup;
        }

        {
            std::lock_guard<std::mutex> lock(infoMutex_);
            statusText_ = (mode == AudioDriverMode::WasapiExclusive)
                ? L"WASAPI 独占运行中"
                : L"WASAPI 低延迟共享运行中";
        }
        running_.store(true, std::memory_order_release);

        std::vector<float> renderBuf(static_cast<size_t>(bufFrames) * 2, 0.0f);

        while (!stopRequested_.load(std::memory_order_acquire)) {
            DWORD waitRes = WaitForSingleObject(eventHandle, 50);
            if (stopRequested_.load(std::memory_order_acquire)) break;
            if (waitRes != WAIT_OBJECT_0) continue;

            UINT32 framesToWrite = bufFrames;
            if (mode == AudioDriverMode::WasapiShared) {
                UINT32 padding = 0;
                if (FAILED(audioClient->GetCurrentPadding(&padding))) break;
                framesToWrite = (bufFrames > padding) ? (bufFrames - padding) : 0;
            }
            if (framesToWrite == 0) continue;

            if (renderBuf.size() < static_cast<size_t>(framesToWrite) * 2) {
                renderBuf.resize(static_cast<size_t>(framesToWrite) * 2);
            }

            BYTE* outPtr = nullptr;
            hr = renderClient->GetBuffer(framesToWrite, &outPtr);
            if (FAILED(hr) || !outPtr) continue;

            renderAudioBlock(renderBuf.data(), static_cast<int>(framesToWrite));
            convertStereoFloatToWasapi(renderBuf.data(), outPtr, static_cast<int>(framesToWrite), activeFmt);
            renderClient->ReleaseBuffer(framesToWrite, 0);
        }

        audioClient->Stop();
    }

cleanup:
    running_.store(false, std::memory_order_release);
    if (eventHandle) CloseHandle(eventHandle);
    if (mixFmt) CoTaskMemFree(mixFmt);
    if (renderClient) renderClient->Release();
    if (audioClient) audioClient->Release();
    if (device) device->Release();
    if (enumerator) enumerator->Release();
    if (SUCCEEDED(hrCom)) CoUninitialize();
}

// ============================================================================
// Direct ASIO (ASIO4ALL v2) COM Thread
// ============================================================================
void AudioEngine::asioThreadMain(std::wstring clsidStr) {
    // ASIO drivers require Single-Threaded Apartment (STA) COM!
    HRESULT hrCom = CoInitialize(nullptr);
    ScopedProAudioPriority proAudio;

    IASIOObj* driver = nullptr;
    AsioRuntimeCtx ctx{};
    bool buffersCreated = false;
    bool started = false;

    auto setErr = [&](const std::wstring& msg) {
        std::lock_guard<std::mutex> lock(infoMutex_);
        statusText_ = msg;
        stopRequested_.store(true, std::memory_order_release);
    };

    CLSID clsid{};
    if (FAILED(CLSIDFromString(clsidStr.c_str(), &clsid))) {
        setErr(L"ASIO CLSID 格式无效");
        goto cleanup;
    }

    if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, clsid, reinterpret_cast<void**>(&driver))) || !driver || !driver->lpVtbl) {
        setErr(L"无法加载 ASIO 驱动 (可能非 64 位或未注册)");
        goto cleanup;
    }

    if (driver->lpVtbl->init(driver, GetDesktopWindow()) != kASIOTrue) {
        setErr(L"ASIO 驱动初始化失败 (请检查是否被其他程序占用)");
        goto cleanup;
    }

    {
        char drvName[64]{};
        driver->lpVtbl->getDriverName(driver, drvName);
        if (drvName[0]) {
            int wlen = MultiByteToWideChar(CP_ACP, 0, drvName, -1, nullptr, 0);
            std::wstring wname(std::max(0, wlen - 1), L'\0');
            if (wlen > 1) MultiByteToWideChar(CP_ACP, 0, drvName, -1, wname.data(), wlen);
            std::lock_guard<std::mutex> lock(infoMutex_);
            currentDeviceName_ = wname;
        }

        long inCh = 0, outCh = 0;
        if (driver->lpVtbl->getChannels(driver, &inCh, &outCh) != kASE_OK || outCh < 2) {
            setErr(L"ASIO 未找到可用立体声输出通道（可在 ASIO4ALL 面板中勾选耳机）");
            goto cleanup;
        }

        ASIOSampleRate sr = 44100.0;
        if (driver->lpVtbl->getSampleRate(driver, &sr) != kASE_OK || sr < 22050.0) {
            if (driver->lpVtbl->canSampleRate(driver, 44100.0) == kASE_OK) {
                driver->lpVtbl->setSampleRate(driver, 44100.0);
                sr = 44100.0;
            } else {
                sr = 48000.0;
                driver->lpVtbl->setSampleRate(driver, 48000.0);
            }
        }
        int srInt = static_cast<int>(sr);
        sampleRate_.store(srInt, std::memory_order_release);
        if (synth_) synth_->setSampleRate(srInt);

        long minSz = 64, maxSz = 1024, prefSz = 128, gran = 0;
        if (driver->lpVtbl->getBufferSize(driver, &minSz, &maxSz, &prefSz, &gran) != kASE_OK) {
            prefSz = 128;
        }
        if (prefSz < 32 || prefSz > 4096) prefSz = 128;
        bufferFrames_.store(static_cast<int>(prefSz), std::memory_order_release);

        ASIOChannelInfo infoL{}, infoR{};
        infoL.channel = 0; infoL.isInput = kASIOFalse;
        infoR.channel = 1; infoR.isInput = kASIOFalse;
        driver->lpVtbl->getChannelInfo(driver, &infoL);
        driver->lpVtbl->getChannelInfo(driver, &infoR);

        ctx.engine = this;
        ctx.driver = driver;
        ctx.bufferSize = prefSz;
        ctx.sampleTypeL = infoL.type;
        ctx.sampleTypeR = infoR.type;
        ctx.renderBuf.assign(static_cast<size_t>(prefSz) * 2, 0.0f);

        ctx.bufInfos[0].isInput = kASIOFalse; ctx.bufInfos[0].channelNum = 0;
        ctx.bufInfos[1].isInput = kASIOFalse; ctx.bufInfos[1].channelNum = 1;

        ASIOCallbacks cbs{};
        cbs.bufferSwitch = &asioBufferSwitch;
        cbs.sampleRateDidChange = &asioSampleRateDidChange;
        cbs.asioMessage = &asioMessageCallback;
        cbs.bufferSwitchTimeInfo = &asioBufferSwitchTimeInfo;

        gAsioCtx = &ctx;
        if (driver->lpVtbl->createBuffers(driver, ctx.bufInfos, 2, prefSz, &cbs) != kASE_OK) {
            gAsioCtx = nullptr;
            setErr(L"ASIO 创建缓冲失败 (请检查 ASIO4ALL 输出设备)");
            goto cleanup;
        }
        buffersCreated = true;

        long inLat = 0, outLat = 0;
        driver->lpVtbl->getLatencies(driver, &inLat, &outLat);
        double latSamples = (outLat > 0) ? static_cast<double>(outLat) : static_cast<double>(prefSz);
        latencyMs_.store((latSamples * 1000.0) / sr, std::memory_order_relaxed);

        if (driver->lpVtbl->start(driver) != kASE_OK) {
            setErr(L"ASIO 启动音频流失败");
            goto cleanup;
        }
        started = true;
        {
            std::lock_guard<std::mutex> lock(infoMutex_);
            statusText_ = L"ASIO 运行中";
        }
        running_.store(true, std::memory_order_release);

        while (!stopRequested_.load(std::memory_order_acquire)) {
            if (asioControlPanelRequested_.exchange(false, std::memory_order_acq_rel)) {
                driver->lpVtbl->controlPanel(driver);
            }
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Sleep(15);
        }
    }

cleanup:
    running_.store(false, std::memory_order_release);
    if (started && driver) driver->lpVtbl->stop(driver);
    if (buffersCreated && driver) driver->lpVtbl->disposeBuffers(driver);
    gAsioCtx = nullptr;
    if (driver) driver->lpVtbl->Release(driver);
    if (SUCCEEDED(hrCom)) CoUninitialize();
}

} // namespace piano
