#include "audio_engine.h"
#include "audio_wasapi_utils.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace piano {

using detail::ScopedProAudioPriority;
using detail::kSubFormatPcm;
using detail::kSubFormatIeeeFloat;
using detail::isFloatFormat;
using detail::convertStereoFloatToWasapi;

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

} // namespace piano
