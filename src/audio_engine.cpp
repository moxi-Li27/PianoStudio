#include "audio_engine.h"
#include "accompaniment/accompaniment_player.h"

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

        float gain = synth_ ? synth_->masterVolume() : 1.0f;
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

    // Mix lock-free background accompaniment track (zero locks, zero allocs, never delays local piano!)
    if (AccompanimentPlayer* acc = accompaniment_.load(std::memory_order_acquire)) {
        acc->mixIntoAudioBlock(interleavedStereo, numFrames);
    }

    mixMetronome(interleavedStereo, numFrames, sr);
}

} // namespace piano
