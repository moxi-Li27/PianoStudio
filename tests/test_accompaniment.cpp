#include "accompaniment/accompaniment_player.h"
#include "accompaniment/audio_decoder.h"
#include "accompaniment/soundtouch_stretcher.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

// Write a minimal standard PCM16 WAV file (mono or stereo) for real decoder tests
void writeTestWav(const std::filesystem::path& path, int sampleRate, int channels, double freqHz, double durationSec) {
    uint32_t numFrames = static_cast<uint32_t>(std::llround(sampleRate * durationSec));
    uint32_t dataBytes = numFrames * static_cast<uint32_t>(channels) * sizeof(int16_t);
    uint32_t riffSize = 36 + dataBytes;
    uint16_t audioFmt = 1;
    uint16_t ch16 = static_cast<uint16_t>(channels);
    uint32_t sr32 = static_cast<uint32_t>(sampleRate);
    uint32_t byteRate = sr32 * ch16 * 2;
    uint16_t blockAlign = static_cast<uint16_t>(ch16 * 2);
    uint16_t bitsPerSample = 16;

    std::ofstream ofs{ path, std::ios::binary | std::ios::trunc };
    ofs.write("RIFF", 4);
    ofs.write(reinterpret_cast<const char*>(&riffSize), 4);
    ofs.write("WAVEfmt ", 8);
    uint32_t fmtSize = 16;
    ofs.write(reinterpret_cast<const char*>(&fmtSize), 4);
    ofs.write(reinterpret_cast<const char*>(&audioFmt), 2);
    ofs.write(reinterpret_cast<const char*>(&ch16), 2);
    ofs.write(reinterpret_cast<const char*>(&sr32), 4);
    ofs.write(reinterpret_cast<const char*>(&byteRate), 4);
    ofs.write(reinterpret_cast<const char*>(&blockAlign), 2);
    ofs.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
    ofs.write("data", 4);
    ofs.write(reinterpret_cast<const char*>(&dataBytes), 4);

    for (uint32_t i = 0; i < numFrames; ++i) {
        double s = 0.55 * std::sin(kTwoPi * freqHz * static_cast<double>(i) / static_cast<double>(sampleRate));
        int16_t q = static_cast<int16_t>(std::clamp(std::llround(s * 32767.0), -32767LL, 32767LL));
        for (int c = 0; c < channels; ++c) {
            ofs.write(reinterpret_cast<const char*>(&q), sizeof(int16_t));
        }
    }
}

// Estimate fundamental frequency of a sine wave via zero-crossing period measurement
double estimateZeroCrossingFreqHz(const std::vector<float>& stereo, int sampleRate, size_t skipFrames) {
    size_t totalFrames = stereo.size() / 2;
    if (totalFrames <= skipFrames + 128) return 0.0;
    size_t firstCross = 0;
    size_t lastCross = 0;
    int crossings = 0;
    for (size_t i = skipFrames + 1; i < totalFrames - skipFrames; ++i) {
        float prev = stereo[(i - 1) * 2];
        float cur = stereo[i * 2];
        if (prev <= 0.0f && cur > 0.0f) {
            if (crossings == 0) firstCross = i;
            lastCross = i;
            crossings++;
        }
    }
    if (crossings < 10 || lastCross <= firstCross) return 0.0;
    double cycles = static_cast<double>(crossings - 1);
    double sec = static_cast<double>(lastCross - firstCross) / static_cast<double>(sampleRate);
    return cycles / sec;
}

} // namespace

TEST(AccompanimentTest, SoundTouchDllStretchesAcross60To120PctPreservingPitch) {
    ASSERT_NE(piano::SoundTouchStretcher::libraryVersionString(), nullptr);

    constexpr int kSr = 48000;
    constexpr double kFreq = 440.0;
    constexpr size_t kInFrames = kSr * 2; // 2.0 seconds
    std::vector<float> input(kInFrames * 2, 0.0f);
    for (size_t i = 0; i < kInFrames; ++i) {
        float s = 0.5f * static_cast<float>(std::sin(kTwoPi * kFreq * static_cast<double>(i) / kSr));
        input[i * 2] = s;
        input[i * 2 + 1] = s;
    }

    auto runTempo = [&](double tempo) {
        piano::SoundTouchStretcher st;
        EXPECT_TRUE(st.configure(kSr, 2));
        st.setTempo(tempo);
        st.setPitchSemitones(0.0);

        std::vector<float> output;
        std::vector<float> chunk(2048 * 2, 0.0f);
        for (size_t pos = 0; pos < kInFrames; pos += 1024) {
            size_t n = std::min<size_t>(1024, kInFrames - pos);
            st.putSamples(input.data() + pos * 2, n);
            while (size_t got = st.receiveSamples(chunk.data(), 2048)) {
                output.insert(output.end(), chunk.begin(), chunk.begin() + got * 2);
            }
        }
        st.flush();
        while (size_t got = st.receiveSamples(chunk.data(), 2048)) {
            output.insert(output.end(), chunk.begin(), chunk.begin() + got * 2);
        }
        for (float v : output) EXPECT_TRUE(std::isfinite(v));
        return output;
    };

    auto slow70 = runTempo(0.70);
    double slowFrames = static_cast<double>(slow70.size() / 2);
    // 2.0s at 70% tempo -> ~2.857s (~137,142 frames)
    EXPECT_NEAR(slowFrames / kInFrames, 1.0 / 0.70, 0.12);
    double slowPitch = estimateZeroCrossingFreqHz(slow70, kSr, 12000);
    EXPECT_NEAR(slowPitch, kFreq, 8.0); // Pitch preserved within +-8 Hz!

    auto fast120 = runTempo(1.20);
    double fastFrames = static_cast<double>(fast120.size() / 2);
    // 2.0s at 120% tempo -> ~1.667s
    EXPECT_NEAR(fastFrames / kInFrames, 1.0 / 1.20, 0.12);
    double fastPitch = estimateZeroCrossingFreqHz(fast120, kSr, 10000);
    EXPECT_NEAR(fastPitch, kFreq, 8.0);
}

TEST(AccompanimentTest, AudioDecoderAndResamplerAlign44100MonoTo48000Stereo) {
    std::filesystem::path tmpWav = std::filesystem::temp_directory_path() / "pianostudio_acc_44100_mono.wav";
    writeTestWav(tmpWav, 44100, 1, 440.0, 1.5);

    piano::DecodedAudioTrack track{};
    std::wstring err;
    ASSERT_TRUE(piano::AudioDecoder::loadFile(tmpWav.wstring(), 48000, track, err)) << "Decode failed";
    std::error_code ec;
    std::filesystem::remove(tmpWav, ec);

    EXPECT_EQ(track.sourceSampleRate, 44100);
    EXPECT_EQ(track.sourceChannels, 1);
    EXPECT_EQ(track.sampleRate, 48000);
    EXPECT_NEAR(track.durationSec(), 1.5, 0.01);
    EXPECT_EQ(track.totalFrames(), static_cast<size_t>(std::llround(1.5 * 48000)));

    // Verify mono was cleanly duplicated to stereo L==R and pitch stays 440 Hz after 44.1k->48k resample!
    for (size_t i = 0; i < 200; ++i) {
        EXPECT_NEAR(track.stereoPcm[i * 2], track.stereoPcm[i * 2 + 1], 1e-5f);
    }
    double freqAfterResample = estimateZeroCrossingFreqHz(track.stereoPcm, 48000, 2000);
    EXPECT_NEAR(freqAfterResample, 440.0, 2.0);
}

TEST(AccompanimentTest, AccompanimentPlayerLockFreeRingBufferSyncSeekAndOffset) {
    std::filesystem::path tmpWav = std::filesystem::temp_directory_path() / "pianostudio_acc_player_test.wav";
    writeTestWav(tmpWav, 44100, 2, 330.0, 3.0);

    piano::AccompanimentPlayer player;
    std::wstring err;
    ASSERT_TRUE(player.loadTrack(tmpWav.wstring(), 48000, err));
    std::error_code ec;
    std::filesystem::remove(tmpWav, ec);

    EXPECT_TRUE(player.hasTrack());
    EXPECT_EQ(player.sourceSampleRate(), 44100);

    // Offset +250ms, start playback at 85% tempo
    player.setOffsetMs(250);
    player.setVolume(0.9f);
    player.syncTransport(0.0, true, 0.85, 0);

    // Give background worker thread a moment to fill lock-free ring buffer
    for (int i = 0; i < 40 && player.bufferedFrames() < 2048; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_GT(player.bufferedFrames(), 512u);

    // Mix into audio callback buffer (strictly lock-free!)
    std::vector<float> audioBlock(512 * 2, 0.0f);
    player.mixIntoAudioBlock(audioBlock.data(), 512);
    double sumSq = 0.0;
    for (float s : audioBlock) {
        EXPECT_TRUE(std::isfinite(s));
        sumSq += static_cast<double>(s) * s;
    }
    EXPECT_GT(std::sqrt(sumSq / audioBlock.size()), 0.05);

    // Seek to 1.0s (with +250ms offset -> 1.25s track time)
    player.seekToSongSec(1.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    EXPECT_NEAR(player.estimatedPlayheadTrackSec(), 1.25, 0.15);

    // Pause cleanly -> audio callback mixes silence (zero contribution)
    player.setPlaying(false);
    std::fill(audioBlock.begin(), audioBlock.end(), 0.0f);
    player.mixIntoAudioBlock(audioBlock.data(), 256);
    double silentSq = 0.0;
    for (float s : audioBlock) silentSq += static_cast<double>(s) * s;
    EXPECT_DOUBLE_EQ(silentSq, 0.0);
}

TEST(AccompanimentTest, AccompanimentLinkStoreRoundTripPersistence) {
    std::filesystem::path tmpFile = std::filesystem::temp_directory_path() / "pianostudio_acc_links_test.txt";
    piano::AccompanimentLinkStore store;
    store.setLink("song_canon", { L"D:\\Music\\卡农原曲伴奏.flac", -120, 75 });
    ASSERT_TRUE(store.saveToFile(tmpFile.wstring()));

    piano::AccompanimentLinkStore reloaded;
    ASSERT_TRUE(reloaded.loadFromFile(tmpFile.wstring()));
    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);

    ASSERT_TRUE(reloaded.hasLink("song_canon"));
    auto lk = reloaded.linkForSong("song_canon");
    EXPECT_EQ(lk.audioFilePath, L"D:\\Music\\卡农原曲伴奏.flac");
    EXPECT_EQ(lk.offsetMs, -120);
    EXPECT_EQ(lk.volumePct, 75);
}
