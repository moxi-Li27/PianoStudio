#include "plugins/clap/clap_plugin_instance.h"
#include "plugins/clap/clap_scanner.h"
#include "plugins/synth_router.h"

#include <gtest/gtest.h>

#include <windows.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <thread>
#include <vector>

namespace {

std::wstring mockClapBinaryPath() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::filesystem::path dir = std::filesystem::path(exePath).parent_path();
    return (dir / L"mock_clap_plugin.clap").wstring();
}

double computeRms(const std::vector<float>& interleaved) {
    double sumSq = 0.0;
    for (float s : interleaved) {
        EXPECT_TRUE(std::isfinite(s));
        sumSq += static_cast<double>(s) * s;
    }
    return interleaved.empty() ? 0.0 : std::sqrt(sumSq / static_cast<double>(interleaved.size()));
}

} // namespace

TEST(ClapHostTest, ScanLoadRenderMidiCc64LatencyParamsStateAndCallbackDispatch) {
    const std::wstring pluginPath = mockClapBinaryPath();
    ASSERT_TRUE(std::filesystem::exists(std::filesystem::path(pluginPath)))
        << "Expected mock CLAP binary next to test executable";

    // 1. Scan directory & single file
    std::wstring scanErr;
    auto found = piano::ClapScanner::scanFile(pluginPath, &scanErr);
    ASSERT_EQ(found.size(), 1u) << "scanFile failed";
    EXPECT_EQ(found[0].id, "com.pianostudio.mock_piano");
    EXPECT_EQ(found[0].format, piano::PluginFormat::Clap);
    EXPECT_TRUE(found[0].isInstrument);

    auto dirFound = piano::ClapScanner::scanDirectories({ std::filesystem::path(pluginPath).parent_path().wstring() });
    ASSERT_FALSE(dirFound.empty());

    // 2. Load & activate instance
    std::wstring loadErr;
    auto inst = piano::ClapPluginInstance::create(found[0], loadErr);
    ASSERT_NE(inst, nullptr);
    ASSERT_TRUE(inst->activate(48000, 32, 1024));
    EXPECT_TRUE(inst->isActive());
    EXPECT_FALSE(inst->hasFaulted());

    // 3. Latency query (mock reports 128 samples -> ~2.667 ms at 48 kHz)
    EXPECT_EQ(inst->latencySamples(), 128u);
    EXPECT_NEAR(inst->latencyMs(), 128000.0 / 48000.0, 0.01);

    // 4. MIDI Note On + Stereo Float32 Render produces bounded audio
    inst->noteOn(60, 108);
    std::vector<float> buf(512 * 2, 0.0f);
    inst->render(buf.data(), 512);
    double rmsHeld = computeRms(buf);
    EXPECT_GT(rmsHeld, 0.05);

    // 5. Main-thread callback dispatch triggered by plugin's host->request_callback()
    inst->processMainThreadCallbacks();
    EXPECT_GE(inst->mainThreadCallbackCount(), 1u);
    double cbParam = 0.0;
    ASSERT_TRUE(inst->getParameterValue(3, cbParam));
    EXPECT_GE(cbParam, 1.0);

    // 6. Continuous CC64 sustain: hold damper >= 96, release key -> note still rings!
    inst->controlChange(64, 127);
    inst->noteOff(60);
    for (int i = 0; i < 6; ++i) inst->render(buf.data(), 512);
    double rmsSustained = computeRms(buf);
    EXPECT_GT(rmsSustained, 0.04);

    // Release damper (CC64 = 0) -> note decays quickly to silence
    inst->controlChange(64, 0);
    for (int i = 0; i < 16; ++i) inst->render(buf.data(), 512);
    double rmsReleased = computeRms(buf);
    EXPECT_LT(rmsReleased, rmsSustained * 0.15);

    // 7. Parameters & State round-trip
    auto params = inst->enumerateParameters();
    ASSERT_GE(params.size(), 2u);
    ASSERT_TRUE(inst->setParameterValue(1, 0.25));
    inst->render(buf.data(), 128); // apply param event in audio block
    double brightVal = 0.0;
    ASSERT_TRUE(inst->getParameterValue(1, brightVal));
    EXPECT_NEAR(brightVal, 0.25, 0.01);

    std::vector<uint8_t> savedState;
    ASSERT_TRUE(inst->saveState(savedState));
    ASSERT_FALSE(savedState.empty());

    ASSERT_TRUE(inst->setParameterValue(1, 0.90));
    inst->render(buf.data(), 128);
    ASSERT_TRUE(inst->loadState(savedState));
    ASSERT_TRUE(inst->getParameterValue(1, brightVal));
    EXPECT_NEAR(brightVal, 0.25, 0.01);

    // 8. High-DPI Win32 GUI scale negotiation (100% vs 150% DPI physical pixels!)
    ASSERT_TRUE(inst->hasGui());
    piano::PluginGuiSize size100{};
    ASSERT_TRUE(inst->openGui(nullptr, 1.0, size100));
    EXPECT_EQ(size100.physicalWidth, 640u);
    EXPECT_EQ(size100.physicalHeight, 400u);
    EXPECT_TRUE(size100.resizable);
    inst->closeGui();

    piano::PluginGuiSize size150{};
    ASSERT_TRUE(inst->openGui(nullptr, 1.5, size150));
    EXPECT_EQ(size150.physicalWidth, 960u);
    EXPECT_EQ(size150.physicalHeight, 600u);
    inst->closeGui();

    // 9. Clean deactivate & destroy on main thread
    inst->deactivate();
    EXPECT_FALSE(inst->isActive());
    inst.reset();
}

TEST(ClapHostTest, SynthRouterEpochSafeSwapAndUnloadUnderConcurrentAudioRender) {
    const std::wstring pluginPath = mockClapBinaryPath();
    auto found = piano::ClapScanner::scanFile(pluginPath);
    ASSERT_EQ(found.size(), 1u);

    piano::PianoSynthEngine fallback;
    fallback.setSampleRate(48000);
    piano::SynthRouter router(fallback);
    router.setSampleRate(48000);

    std::atomic<bool> stopAudio{false};
    std::atomic<uint64_t> renderedBlocks{0};

    // Real-time audio thread continuously rendering while main thread swaps & unloads CLAP plugin!
    std::thread audioThread([&]() {
        std::vector<float> block(256 * 2, 0.0f);
        while (!stopAudio.load(std::memory_order_relaxed)) {
            router.render(block.data(), 256);
            renderedBlocks.fetch_add(1, std::memory_order_relaxed);
        }
    });

    for (int round = 0; round < 4; ++round) {
        std::wstring err;
        auto plug = piano::ClapPluginInstance::create(found[0], err);
        ASSERT_NE(plug, nullptr);
        ASSERT_TRUE(router.setPlugin(std::move(plug)));
        EXPECT_TRUE(router.hasActivePlugin());
        EXPECT_EQ(router.activePluginLatencySamples(), 128u);

        router.noteOn(64, 100);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        router.processMainThreadCallbacks();
        router.noteOff(64);

        // Safely detach & destroy plugin on main thread while audio thread keeps rendering!
        router.clearPlugin();
        EXPECT_FALSE(router.hasActivePlugin());
        EXPECT_EQ(router.activePluginLatencySamples(), 0u);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }

    stopAudio.store(true, std::memory_order_relaxed);
    audioThread.join();
    EXPECT_GT(renderedBlocks.load(), 10u);
}
