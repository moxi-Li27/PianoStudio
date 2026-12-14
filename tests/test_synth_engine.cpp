#include <gtest/gtest.h>
#include "synth_engine.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

using namespace piano;

namespace {

// Builds a minimal, valid SoundFont 2 (.sf2) file in temp dir for CI-independent tests
std::filesystem::path writeMinimalValidSf2(const std::filesystem::path& path) {
    auto appendTag = [](std::vector<uint8_t>& v, const char tag[4]) {
        v.insert(v.end(), tag, tag + 4);
    };
    auto appendU32 = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(static_cast<uint8_t>(x & 0xFF));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
        v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
        v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
    };
    auto appendU16 = [](std::vector<uint8_t>& v, uint16_t x) {
        v.push_back(static_cast<uint8_t>(x & 0xFF));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    };
    auto appendChunk = [&](std::vector<uint8_t>& dst, const char id[4], const std::vector<uint8_t>& body) {
        appendTag(dst, id);
        appendU32(dst, static_cast<uint32_t>(body.size()));
        dst.insert(dst.end(), body.begin(), body.end());
        if (body.size() & 1) dst.push_back(0);
    };

    // 1. smpl chunk: 2048 samples of 440Hz sine wave
    std::vector<uint8_t> smpl;
    constexpr int kSamples = 2048;
    smpl.reserve(kSamples * 2);
    for (int i = 0; i < kSamples; ++i) {
        int16_t s = static_cast<int16_t>(16000.0 * std::sin(2.0 * 3.1415926535 * 440.0 * i / 44100.0));
        appendU16(smpl, static_cast<uint16_t>(s));
    }

    std::vector<uint8_t> sdtaBody;
    appendTag(sdtaBody, "sdta");
    appendChunk(sdtaBody, "smpl", smpl);

    // 2. pdta sub-chunks: phdr, pbag, pgen, inst, ibag, igen, shdr
    auto makePresetHdr = [&](std::vector<uint8_t>& v, const char* name, uint16_t preset, uint16_t bank, uint16_t bagNdx) {
        char n[20]{};
        std::strncpy(n, name, 19);
        v.insert(v.end(), n, n + 20);
        appendU16(v, preset); appendU16(v, bank); appendU16(v, bagNdx);
        appendU32(v, 0); appendU32(v, 0); appendU32(v, 0);
    };
    std::vector<uint8_t> phdr;
    makePresetHdr(phdr, "TestGrand", 0, 0, 0);
    makePresetHdr(phdr, "EOP", 255, 255, 1);

    std::vector<uint8_t> pbag;
    appendU16(pbag, 0); appendU16(pbag, 0);
    appendU16(pbag, 1); appendU16(pbag, 0);

    std::vector<uint8_t> pgen;
    appendU16(pgen, 41); appendU16(pgen, 0); // instrument=0
    appendU16(pgen, 0);  appendU16(pgen, 0); // sentinel

    auto makeInstHdr = [&](std::vector<uint8_t>& v, const char* name, uint16_t bagNdx) {
        char n[20]{};
        std::strncpy(n, name, 19);
        v.insert(v.end(), n, n + 20);
        appendU16(v, bagNdx);
    };
    std::vector<uint8_t> inst;
    makeInstHdr(inst, "TestInst", 0);
    makeInstHdr(inst, "EOI", 1);

    std::vector<uint8_t> ibag;
    appendU16(ibag, 0); appendU16(ibag, 0);
    appendU16(ibag, 2); appendU16(ibag, 0);

    std::vector<uint8_t> igen;
    appendU16(igen, 54); appendU16(igen, 1); // sampleModes=1 (loop)
    appendU16(igen, 53); appendU16(igen, 0); // sampleID=0
    appendU16(igen, 0);  appendU16(igen, 0); // sentinel

    auto makeShdr = [&](std::vector<uint8_t>& v, const char* name, uint32_t end, uint32_t lEnd) {
        char n[20]{};
        std::strncpy(n, name, 19);
        v.insert(v.end(), n, n + 20);
        appendU32(v, 0); appendU32(v, end);
        appendU32(v, 0); appendU32(v, lEnd);
        appendU32(v, 44100);
        v.push_back(69); // originalPitch = A4
        v.push_back(0);  // pitchCorrection
        appendU16(v, 0); // sampleLink
        appendU16(v, 1); // monoSample
    };
    std::vector<uint8_t> shdr;
    makeShdr(shdr, "Sine440", kSamples, kSamples - 4);
    makeShdr(shdr, "EOS", 0, 0);

    std::vector<uint8_t> pdtaBody;
    appendTag(pdtaBody, "pdta");
    appendChunk(pdtaBody, "phdr", phdr);
    appendChunk(pdtaBody, "pbag", pbag);
    appendChunk(pdtaBody, "pgen", pgen);
    appendChunk(pdtaBody, "inst", inst);
    appendChunk(pdtaBody, "ibag", ibag);
    appendChunk(pdtaBody, "igen", igen);
    appendChunk(pdtaBody, "shdr", shdr);

    std::vector<uint8_t> riffBody;
    appendTag(riffBody, "sfbk");
    appendChunk(riffBody, "LIST", sdtaBody);
    appendChunk(riffBody, "LIST", pdtaBody);

    std::vector<uint8_t> file;
    appendChunk(file, "RIFF", riffBody);

    std::filesystem::create_directories(path.parent_path());
    std::ofstream ofs(path, std::ios::binary);
    ofs.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    return path;
}

} // namespace

TEST(SynthEngineTest, BuiltinTimbresProduceFiniteBoundedAudio) {
    PianoSynthEngine synth;
    synth.setSampleRate(48000);
    synth.setReverbAmount(0.25f);

    for (int t = 0; t <= 2; ++t) {
        synth.setBuiltinTimbre(static_cast<BuiltinTimbre>(t));
        synth.noteOn(60, 100);
        synth.noteOn(64, 96);
        synth.noteOn(67, 92);

        std::vector<float> buf(512 * 2, 0.0f);
        float maxAbs = 0.0f;
        for (int blk = 0; blk < 8; ++blk) {
            synth.render(buf.data(), 512);
            for (float s : buf) {
                ASSERT_TRUE(std::isfinite(s));
                EXPECT_LE(std::fabs(s), 1.001f);
                maxAbs = std::max(maxAbs, std::fabs(s));
            }
        }
        EXPECT_GT(maxAbs, 0.01f);
        synth.allNotesOff();
    }
}

TEST(SynthEngineTest, LockFreeSf2SwapAndConcurrentRenderNoCrashOrLeak) {
    auto sf2Path = writeMinimalValidSf2(std::filesystem::temp_directory_path() / "pianostudio_tests_sf2" / "test_grand.sf2");

    PianoSynthEngine synth;
    synth.setSampleRate(48000);

    std::wstring err;
    ASSERT_TRUE(synth.loadSoundFont(sf2Path.wstring(), err));
    EXPECT_TRUE(synth.hasSoundFont());

    std::atomic<bool> stop{false};
    std::atomic<bool> sawNan{false};
    std::atomic<int> renderedBlocks{0};

    // Simulate real-time audio callback thread
    std::thread audioThread([&]() {
        std::vector<float> buf(144 * 2, 0.0f);
        while (!stop.load(std::memory_order_acquire)) {
            synth.render(buf.data(), 144);
            for (float s : buf) {
                if (!std::isfinite(s)) sawNan.store(true, std::memory_order_relaxed);
            }
            renderedBlocks.fetch_add(1, std::memory_order_relaxed);
        }
    });

    // Ensure audio render thread is actively running before hammering bank swaps
    while (renderedBlocks.load(std::memory_order_relaxed) < 10) {
        std::this_thread::yield();
    }

    // Concurrently hammer notes & hot-swap SF2 bank 25 times from UI thread
    for (int i = 0; i < 25; ++i) {
        synth.noteOn(static_cast<uint8_t>(48 + (i % 24)), 98);
        if (i % 2 == 0) {
            ASSERT_TRUE(synth.loadSoundFont(sf2Path.wstring(), err));
        } else {
            synth.unloadSoundFont();
        }
        int targetBlk = renderedBlocks.load(std::memory_order_relaxed) + 5;
        while (renderedBlocks.load(std::memory_order_relaxed) < targetBlk) {
            std::this_thread::yield();
        }
        synth.reclaimRetiredBanks();
    }

    stop.store(true, std::memory_order_release);
    audioThread.join();

    EXPECT_FALSE(sawNan.load());
    EXPECT_GT(renderedBlocks.load(), 0);

    // Once audio thread is quiescent, all retired banks must reclaim cleanly to 0
    synth.reclaimRetiredBanks();
    EXPECT_EQ(synth.retiredBankCount(), 0u);
}

TEST(SynthEngineTest, InvalidSf2FailsSafely) {
    auto badPath = std::filesystem::temp_directory_path() / "pianostudio_tests_sf2" / "bad.sf2";
    std::filesystem::create_directories(badPath.parent_path());
    {
        std::ofstream ofs(badPath, std::ios::binary);
        ofs << "NOT_A_RIFF_SF2";
    }
    PianoSynthEngine synth;
    std::wstring err;
    EXPECT_FALSE(synth.loadSoundFont(badPath.wstring(), err));
    EXPECT_FALSE(err.empty());
    EXPECT_FALSE(synth.hasSoundFont());
}
