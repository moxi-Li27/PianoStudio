#pragma once

#include "hardware_expression.h"

#include <windows.h>
#include <mmsystem.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace piano {

struct MidiMessage {
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
    double timestampSec = 0.0; // QPC seconds
};

struct MidiDeviceInfo {
    UINT id = 0;
    std::wstring name;
};

struct KeyVisualState {
    bool pressed = false;        // physically held
    bool sustained = false;      // held by damper pedal
    uint8_t velocity = 0;        // 0..127
    double pressTimeSec = 0.0;
    bool fromPlayback = false;   // true if triggered by recorder playback
};

enum class MidiHotplugEvent {
    None = 0,
    Connected,
    Disconnected
};

class MidiInputManager {
public:
    using EventCallback = std::function<void(const MidiMessage&)>;

    MidiInputManager();
    ~MidiInputManager();

    std::vector<MidiDeviceInfo> enumerateDevices() const;
    bool openDevice(UINT deviceId);
    bool openPreferredDevice(); // prefers digital piano / MIDI keyboard brands
    void closeDevice();
    MidiHotplugEvent pollHotplug();

    bool isConnected() const { return connected_.load(std::memory_order_acquire); }
    int currentDeviceId() const { return currentDeviceId_.load(std::memory_order_acquire); }
    std::wstring currentDeviceName() const;
    std::wstring lastError() const;

    // Set callback invoked immediately on MIDI thread (keep ultra-fast, e.g. push to synth lock-free queue)
    void setRealtimeCallback(EventCallback cb);

    // Inject virtual note (e.g. mouse click on 88-key UI or recorder playback)
    void injectNote(uint8_t note, uint8_t velocity, bool fromPlayback = false);
    void injectControlChange(uint8_t cc, uint8_t value, bool fromPlayback = false);
    void releaseAllNotes();

    // Thread-safe snapshot for UI rendering
    void getKeyStates(std::array<KeyVisualState, 128>& outStates, bool& outSustainPedal,
                      float& outLeftVelAvg, float& outRightVelAvg) const;
    PedalState getPedalState() const;

    // Optional MIDI Output to connected hardware piano (for playback & accompaniment)
    bool openPreferredOutput();
    void closeOutput();
    bool isOutputConnected() const { return outConnected_.load(std::memory_order_acquire); }
    void sendShortMidiOut(uint8_t status, uint8_t d1, uint8_t d2);

    static double nowSeconds();

private:
    static void CALLBACK midiInProc(HMIDIIN hMidiIn, UINT wMsg, DWORD_PTR dwInstance,
                                    DWORD_PTR dwParam1, DWORD_PTR dwParam2);
    void handleShortMessage(DWORD dwParam1, bool fromPlayback);
    void updateVisualState(uint8_t status, uint8_t d1, uint8_t d2, double nowSec, bool fromPlayback);

    HMIDIIN handle_ = nullptr;
    HMIDIOUT outHandle_ = nullptr;
    std::atomic<bool> connected_{false};
    std::atomic<bool> outConnected_{false};
    std::atomic<int> currentDeviceId_{-1};
    std::mutex outMutex_;

    mutable std::mutex infoMutex_;
    std::wstring currentName_;
    std::wstring lastError_;
    size_t lastSeenDevCount_ = 0;

    mutable std::mutex callbackMutex_;
    EventCallback realtimeCallback_;

    mutable std::mutex stateMutex_;
    std::array<KeyVisualState, 128> keys_{};
    bool sustainPedal_ = false;
    PedalState pedals_{};
    float leftVelSmooth_ = 0.0f;
    float rightVelSmooth_ = 0.0f;
};

} // namespace piano
