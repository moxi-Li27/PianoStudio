#include "midi_input.h"

#include <algorithm>
#include <cwctype>

namespace piano {

namespace {

double getQpcFrequency() {
    static double invFreq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return (f.QuadPart > 0) ? (1.0 / static_cast<double>(f.QuadPart)) : 0.0;
    }();
    return invFreq;
}

std::wstring toLowerStr(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& c : out) c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

} // namespace

double MidiInputManager::nowSeconds() {
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * getQpcFrequency();
}

MidiInputManager::MidiInputManager() = default;

MidiInputManager::~MidiInputManager() {
    closeDevice();
    closeOutput();
}

std::vector<MidiDeviceInfo> MidiInputManager::enumerateDevices() const {
    std::vector<MidiDeviceInfo> list;
    UINT count = midiInGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        MIDIINCAPSW caps{};
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            list.push_back(MidiDeviceInfo{ i, std::wstring(caps.szPname) });
        }
    }
    return list;
}

bool MidiInputManager::openPreferredDevice() {
    auto devices = enumerateDevices();
    if (devices.empty()) {
        std::lock_guard<std::mutex> lock(infoMutex_);
        currentName_.clear();
        lastError_ = L"未检测到 MIDI 键盘，请检查 USB 连接";
        return false;
    }

    // Prefer major digital piano & MIDI keyboard brands first
    static const wchar_t* kBrandKeywords[] = {
        L"roland", L"yamaha", L"kawai", L"casio", L"korg", L"nord", L"clavia",
        L"kurzweil", L"studiologic", L"arturia", L"akai", L"m-audio", L"novation",
        L"nektar", L"komplete", L"piano", L"fp-", L"p-125", L"p-225", L"px-", L"digital"
    };
    for (const auto& d : devices) {
        std::wstring low = toLowerStr(d.name);
        for (const wchar_t* kw : kBrandKeywords) {
            if (low.find(kw) != std::wstring::npos) {
                if (openDevice(d.id)) return true;
                break;
            }
        }
    }
    return openDevice(devices.front().id);
}

bool MidiInputManager::openDevice(UINT deviceId) {
    closeDevice();

    MIDIINCAPSW caps{};
    if (midiInGetDevCapsW(deviceId, &caps, sizeof(caps)) != MMSYSERR_NOERROR) {
        std::lock_guard<std::mutex> lock(infoMutex_);
        lastError_ = L"无效的 MIDI 设备编号";
        return false;
    }

    HMIDIIN hIn = nullptr;
    MMRESULT res = midiInOpen(
        &hIn,
        deviceId,
        reinterpret_cast<DWORD_PTR>(&MidiInputManager::midiInProc),
        reinterpret_cast<DWORD_PTR>(this),
        CALLBACK_FUNCTION
    );

    if (res != MMSYSERR_NOERROR || !hIn) {
        std::lock_guard<std::mutex> lock(infoMutex_);
        lastError_ = (res == MMSYSERR_ALLOCATED)
            ? L"MIDI 端口被其他软件独占"
            : (L"打开 MIDI 设备失败 (错误码 " + std::to_wstring(res) + L")");
        return false;
    }

    res = midiInStart(hIn);
    if (res != MMSYSERR_NOERROR) {
        midiInClose(hIn);
        std::lock_guard<std::mutex> lock(infoMutex_);
        lastError_ = L"启动 MIDI 监听失败";
        return false;
    }

    handle_ = hIn;
    currentDeviceId_.store(static_cast<int>(deviceId), std::memory_order_release);
    connected_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        currentName_ = caps.szPname;
        lastError_.clear();
    }
    return true;
}

void MidiInputManager::closeDevice() {
    connected_.store(false, std::memory_order_release);
    currentDeviceId_.store(-1, std::memory_order_release);
    if (handle_) {
        midiInStop(handle_);
        midiInReset(handle_);
        midiInClose(handle_);
        handle_ = nullptr;
    }
    releaseAllNotes();
}

MidiHotplugEvent MidiInputManager::pollHotplug() {
    auto devices = enumerateDevices();
    if (connected_.load(std::memory_order_acquire)) {
        std::wstring activeName;
        {
            std::lock_guard<std::mutex> lock(infoMutex_);
            activeName = currentName_;
            lastSeenDevCount_ = devices.size();
        }
        bool stillPresent = false;
        for (const auto& d : devices) {
            if (d.name == activeName) {
                stillPresent = true;
                break;
            }
        }
        if (!stillPresent) {
            closeDevice();
            closeOutput();
            {
                std::lock_guard<std::mutex> lock(infoMutex_);
                currentName_.clear();
                lastError_ = L"MIDI 键盘已断开连接";
            }
            return MidiHotplugEvent::Disconnected;
        }
        return MidiHotplugEvent::None;
    }

    // Disconnected: attempt automatic reconnect when devices exist
    if (devices.empty()) {
        std::lock_guard<std::mutex> lock(infoMutex_);
        lastSeenDevCount_ = 0;
        return MidiHotplugEvent::None;
    }

    // Reconnect immediately when device list changed (or first time seen)
    bool countChanged = false;
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        countChanged = (devices.size() != lastSeenDevCount_);
        lastSeenDevCount_ = devices.size();
    }
    if (countChanged || !devices.empty()) {
        if (openPreferredDevice()) {
            openPreferredOutput();
            return MidiHotplugEvent::Connected;
        }
    }
    return MidiHotplugEvent::None;
}

std::wstring MidiInputManager::currentDeviceName() const {
    std::lock_guard<std::mutex> lock(infoMutex_);
    return currentName_;
}

std::wstring MidiInputManager::lastError() const {
    std::lock_guard<std::mutex> lock(infoMutex_);
    return lastError_;
}

void MidiInputManager::setRealtimeCallback(EventCallback cb) {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    realtimeCallback_ = std::move(cb);
}

void CALLBACK MidiInputManager::midiInProc(HMIDIIN /*hMidiIn*/, UINT wMsg, DWORD_PTR dwInstance,
                                           DWORD_PTR dwParam1, DWORD_PTR /*dwParam2*/) {
    if (wMsg != MIM_DATA) return;
    auto* self = reinterpret_cast<MidiInputManager*>(dwInstance);
    if (self) {
        self->handleShortMessage(static_cast<DWORD>(dwParam1), false);
    }
}

void MidiInputManager::handleShortMessage(DWORD dwParam1, bool fromPlayback) {
    uint8_t status = static_cast<uint8_t>(dwParam1 & 0xFF);
    uint8_t d1     = static_cast<uint8_t>((dwParam1 >> 8) & 0xFF);
    uint8_t d2     = static_cast<uint8_t>((dwParam1 >> 16) & 0xFF);

    // Ignore Active Sensing (0xFE) & Timing Clock (0xF8)
    if (status >= 0xF8) return;

    double nowSec = nowSeconds();
    updateVisualState(status, d1, d2, nowSec, fromPlayback);

    MidiMessage msg{ status, d1, d2, nowSec };
    EventCallback cb;
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        cb = realtimeCallback_;
    }
    if (cb) {
        cb(msg);
    }
}

void MidiInputManager::injectNote(uint8_t note, uint8_t velocity, bool fromPlayback) {
    if (note >= 128) return;
    uint8_t status = (velocity > 0) ? 0x90 : 0x80;
    DWORD packed = static_cast<DWORD>(status) |
                   (static_cast<DWORD>(note) << 8) |
                   (static_cast<DWORD>(velocity) << 16);
    handleShortMessage(packed, fromPlayback);
}

void MidiInputManager::injectControlChange(uint8_t cc, uint8_t value, bool fromPlayback) {
    DWORD packed = static_cast<DWORD>(0xB0) |
                   (static_cast<DWORD>(cc & 0x7F) << 8) |
                   (static_cast<DWORD>(value & 0x7F) << 16);
    handleShortMessage(packed, fromPlayback);
}

void MidiInputManager::releaseAllNotes() {
    std::lock_guard<std::mutex> lock(stateMutex_);
    for (auto& k : keys_) {
        k.pressed = false;
        k.sustained = false;
        k.velocity = 0;
        k.fromPlayback = false;
    }
    sustainPedal_ = false;
    pedals_ = PedalState{};
    leftVelSmooth_ = 0.0f;
    rightVelSmooth_ = 0.0f;
}

void MidiInputManager::updateVisualState(uint8_t status, uint8_t d1, uint8_t d2, double nowSec, bool fromPlayback) {
    uint8_t type = status & 0xF0;
    std::lock_guard<std::mutex> lock(stateMutex_);

    if (type == 0x90 && d2 > 0) {
        if (d1 < 128) {
            auto& k = keys_[d1];
            k.pressed = true;
            k.sustained = false;
            k.velocity = d2;
            k.pressTimeSec = nowSec;
            k.fromPlayback = fromPlayback;

            float normVel = static_cast<float>(d2) / 127.0f;
            if (d1 < 60) {
                leftVelSmooth_ = leftVelSmooth_ * 0.45f + normVel * 0.55f;
            } else {
                rightVelSmooth_ = rightVelSmooth_ * 0.45f + normVel * 0.55f;
            }
        }
    } else if (type == 0x80 || (type == 0x90 && d2 == 0)) {
        if (d1 < 128) {
            auto& k = keys_[d1];
            k.pressed = false;
            if (sustainPedal_) {
                k.sustained = true;
            } else {
                k.sustained = false;
                k.velocity = 0;
                k.fromPlayback = false;
            }
        }
    } else if (type == 0xB0 && d1 == 64) {
        pedals_.damperCc = d2;
        bool down = (pedals_.damperLevel01() > 0.05f);
        sustainPedal_ = down;
        if (!down) {
            for (auto& k : keys_) {
                if (!k.pressed && k.sustained) {
                    k.sustained = false;
                    k.velocity = 0;
                    k.fromPlayback = false;
                }
            }
        }
    } else if (type == 0xB0 && d1 == 66) {
        pedals_.sostenutoCc = d2;
    } else if (type == 0xB0 && d1 == 67) {
        pedals_.softCc = d2;
    } else if (type == 0xB0 && (d1 == 120 || d1 == 123)) {
        for (auto& k : keys_) {
            k.pressed = false;
            k.sustained = false;
            k.velocity = 0;
            k.fromPlayback = false;
        }
    }
}

void MidiInputManager::getKeyStates(std::array<KeyVisualState, 128>& outStates, bool& outSustainPedal,
                                    float& outLeftVelAvg, float& outRightVelAvg) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    outStates = keys_;
    outSustainPedal = sustainPedal_;
    outLeftVelAvg = leftVelSmooth_;
    outRightVelAvg = rightVelSmooth_;
}

PedalState MidiInputManager::getPedalState() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return pedals_;
}

bool MidiInputManager::openPreferredOutput() {
    closeOutput();
    UINT count = midiOutGetNumDevs();
    int chosen = -1;
    int firstNonMs = -1;
    static const wchar_t* kOutKeywords[] = {
        L"roland", L"yamaha", L"kawai", L"casio", L"korg", L"nord",
        L"kurzweil", L"studiologic", L"piano", L"fp-", L"digital"
    };
    for (UINT i = 0; i < count; ++i) {
        MIDIOUTCAPSW caps{};
        if (midiOutGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            std::wstring low = toLowerStr(caps.szPname);
            // Never pick slow built-in Windows GS Wavetable Synth as a hardware piano MIDI Out
            if (low.find(L"microsoft gs") != std::wstring::npos ||
                low.find(L"wavetable") != std::wstring::npos) {
                continue;
            }
            if (firstNonMs < 0) firstNonMs = static_cast<int>(i);
            for (const wchar_t* kw : kOutKeywords) {
                if (low.find(kw) != std::wstring::npos) {
                    chosen = static_cast<int>(i);
                    break;
                }
            }
            if (chosen >= 0) break;
        }
    }
    if (chosen < 0) chosen = firstNonMs;
    if (chosen < 0) return false;

    std::lock_guard<std::mutex> lock(outMutex_);
    HMIDIOUT hOut = nullptr;
    if (midiOutOpen(&hOut, static_cast<UINT>(chosen), 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR && hOut) {
        outHandle_ = hOut;
        outConnected_.store(true, std::memory_order_release);
        return true;
    }
    return false;
}

void MidiInputManager::closeOutput() {
    outConnected_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(outMutex_);
    if (outHandle_) {
        midiOutReset(outHandle_);
        midiOutClose(outHandle_);
        outHandle_ = nullptr;
    }
}

void MidiInputManager::sendShortMidiOut(uint8_t status, uint8_t d1, uint8_t d2) {
    if (!outConnected_.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(outMutex_);
    if (!outHandle_) return;
    DWORD msg = static_cast<DWORD>(status) |
                (static_cast<DWORD>(d1 & 0x7F) << 8) |
                (static_cast<DWORD>(d2 & 0x7F) << 16);
    midiOutShortMsg(outHandle_, msg);
}

} // namespace piano
