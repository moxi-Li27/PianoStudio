#include "audio_engine.h"
#include "audio_wasapi_utils.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace piano {

using detail::ScopedProAudioPriority;

namespace {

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

} // namespace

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
