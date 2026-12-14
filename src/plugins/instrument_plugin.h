#pragma once

#include "synth_engine.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace piano {

// Format-agnostic plugin abstraction; CLAP is implemented in Phase 3A,
// with Vst3 enum & adapter boundary reserved for future phases.
enum class PluginFormat {
    Clap = 0,
    Vst3 = 1
};

struct PluginDescriptor {
    PluginFormat format = PluginFormat::Clap;
    std::string id;
    std::wstring name;
    std::wstring vendor;
    std::wstring version;
    std::wstring binaryPath;
    uint32_t indexInBundle = 0;
    bool isInstrument = true;
};

struct PluginParameterInfo {
    uint32_t id = 0;
    std::wstring name;
    std::wstring moduleName;
    double minValue = 0.0;
    double maxValue = 1.0;
    double defaultValue = 0.0;
    bool stepped = false;
    bool readOnly = false;
    bool automatable = true;
};

struct PluginGuiSize {
    uint32_t physicalWidth = 0;
    uint32_t physicalHeight = 0;
    bool resizable = false;
    bool isFloating = false;
};

// Base interface for hosted real-time instrument plugins (CLAP now, VST3 later).
class IInstrumentPlugin : public ISynthEngine {
public:
    ~IInstrumentPlugin() override = default;

    virtual PluginFormat format() const = 0;
    virtual const PluginDescriptor& descriptor() const = 0;

    // Lifecycle (main thread only)
    virtual bool activate(int sampleRate, int minFrames, int maxFrames) = 0;
    virtual void deactivate() = 0;
    virtual bool isActive() const = 0;
    virtual bool hasFaulted() const = 0;
    virtual std::wstring lastError() const = 0;

    // Optional MIDI program change (main/MIDI thread -> lock-free audio queue)
    virtual void programChange(uint8_t program) = 0;

    // Main-thread periodic dispatch (drains request_callback / request_restart / request_resize)
    virtual void processMainThreadCallbacks() = 0;

    // Reported processing latency (e.g., CLAP_EXT_LATENCY)
    virtual uint32_t latencySamples() const = 0;
    virtual double latencyMs() const = 0;

    // Parameters & opaque state persistence
    virtual std::vector<PluginParameterInfo> enumerateParameters() const = 0;
    virtual bool getParameterValue(uint32_t paramId, double& outValue) const = 0;
    virtual bool setParameterValue(uint32_t paramId, double value) = 0;
    virtual bool saveState(std::vector<uint8_t>& outBytes) const = 0;
    virtual bool loadState(const std::vector<uint8_t>& bytes) = 0;

    // Native GUI hosting (Win32 HWND uses physical pixels; dpiScale = 1.0, 1.25, 1.5, ...)
    virtual bool hasGui() const = 0;
    virtual bool openGui(void* parentHwnd, double dpiScale, PluginGuiSize& outSize) = 0;
    virtual bool setGuiScale(double dpiScale) = 0;
    virtual bool adjustGuiSize(uint32_t& ioPhysicalW, uint32_t& ioPhysicalH) = 0;
    virtual bool resizeGui(uint32_t physicalW, uint32_t physicalH) = 0;
    virtual void closeGui() = 0;
    virtual void setGuiResizeCallback(std::function<void(uint32_t physW, uint32_t physH)> cb) = 0;
};

} // namespace piano
