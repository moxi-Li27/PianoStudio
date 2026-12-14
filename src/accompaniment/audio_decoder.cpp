#include "accompaniment/audio_decoder.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

#include "stb_vorbis.c"

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>

namespace piano {

namespace {

std::vector<float> toInterleavedStereo(const float* src, size_t frames, int channels) {
    std::vector<float> out(frames * 2, 0.0f);
    if (!src || frames == 0 || channels <= 0) return out;
    if (channels == 1) {
        for (size_t i = 0; i < frames; ++i) {
            float s = src[i];
            out[i * 2] = s;
            out[i * 2 + 1] = s;
        }
    } else {
        for (size_t i = 0; i < frames; ++i) {
            out[i * 2]     = src[i * static_cast<size_t>(channels)];
            out[i * 2 + 1] = src[i * static_cast<size_t>(channels) + 1];
        }
    }
    return out;
}

float hermite4(float ym1, float y0, float y1, float y2, float t) {
    float c0 = y0;
    float c1 = 0.5f * (y1 - ym1);
    float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

} // namespace

std::vector<float> AudioResampler::resampleStereo(const std::vector<float>& inStereo,
                                                  int inSampleRate,
                                                  int outSampleRate) {
    if (inStereo.size() < 2 || inSampleRate <= 0 || outSampleRate <= 0) return {};
    if (inSampleRate == outSampleRate) return inStereo;

    const size_t inFrames = inStereo.size() / 2;
    const double ratio = static_cast<double>(outSampleRate) / static_cast<double>(inSampleRate);
    const size_t outFrames = std::max<size_t>(1, static_cast<size_t>(std::llround(static_cast<double>(inFrames) * ratio)));
    const double step = static_cast<double>(inSampleRate) / static_cast<double>(outSampleRate);

    std::vector<float> out(outFrames * 2, 0.0f);
    auto sampleAt = [&](int64_t idx, int ch) -> float {
        int64_t clamped = std::clamp<int64_t>(idx, 0, static_cast<int64_t>(inFrames) - 1);
        return inStereo[static_cast<size_t>(clamped) * 2 + static_cast<size_t>(ch)];
    };

    for (size_t i = 0; i < outFrames; ++i) {
        double pos = static_cast<double>(i) * step;
        int64_t idx = static_cast<int64_t>(std::floor(pos));
        float frac = static_cast<float>(pos - static_cast<double>(idx));

        for (int ch = 0; ch < 2; ++ch) {
            float v = hermite4(sampleAt(idx - 1, ch),
                               sampleAt(idx, ch),
                               sampleAt(idx + 1, ch),
                               sampleAt(idx + 2, ch),
                               frac);
            out[i * 2 + static_cast<size_t>(ch)] = std::clamp(v, -1.0f, 1.0f);
        }
    }
    return out;
}

bool AudioDecoder::loadFile(const std::wstring& filePath,
                            int targetSampleRate,
                            DecodedAudioTrack& outTrack,
                            std::wstring& outError) {
    std::filesystem::path fp(filePath);
    std::ifstream ifs{ fp, std::ios::binary };
    if (!ifs.is_open()) {
        outError = L"无法打开伴奏音频文件";
        return false;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (raw.size() < 16) {
        outError = L"伴奏音频文件内容为空或已损坏";
        return false;
    }

    std::wstring ext = fp.extension().wstring();
    for (auto& ch : ext) ch = towlower(ch);

    std::vector<float> decodedStereo;
    int srcRate = 0;
    int srcCh = 0;

    if (ext == L".wav" || ext == L".wave") {
        unsigned int ch = 0, sr = 0;
        drwav_uint64 frames = 0;
        float* pcm = drwav_open_memory_and_read_pcm_frames_f32(raw.data(), raw.size(), &ch, &sr, &frames, nullptr);
        if (!pcm || frames == 0 || sr == 0 || ch == 0) {
            if (pcm) drwav_free(pcm, nullptr);
            outError = L"WAV 伴奏文件解码失败";
            return false;
        }
        srcRate = static_cast<int>(sr);
        srcCh = static_cast<int>(ch);
        decodedStereo = toInterleavedStereo(pcm, static_cast<size_t>(frames), srcCh);
        drwav_free(pcm, nullptr);
    } else if (ext == L".flac") {
        unsigned int ch = 0, sr = 0;
        drflac_uint64 frames = 0;
        float* pcm = drflac_open_memory_and_read_pcm_frames_f32(raw.data(), raw.size(), &ch, &sr, &frames, nullptr);
        if (!pcm || frames == 0 || sr == 0 || ch == 0) {
            if (pcm) drflac_free(pcm, nullptr);
            outError = L"FLAC 无损伴奏解码失败";
            return false;
        }
        srcRate = static_cast<int>(sr);
        srcCh = static_cast<int>(ch);
        decodedStereo = toInterleavedStereo(pcm, static_cast<size_t>(frames), srcCh);
        drflac_free(pcm, nullptr);
    } else if (ext == L".mp3") {
        drmp3_config cfg{};
        drmp3_uint64 frames = 0;
        float* pcm = drmp3_open_memory_and_read_pcm_frames_f32(raw.data(), raw.size(), &cfg, &frames, nullptr);
        if (!pcm || frames == 0 || cfg.sampleRate == 0 || cfg.channels == 0) {
            if (pcm) drmp3_free(pcm, nullptr);
            outError = L"MP3 伴奏文件解码失败";
            return false;
        }
        srcRate = static_cast<int>(cfg.sampleRate);
        srcCh = static_cast<int>(cfg.channels);
        decodedStereo = toInterleavedStereo(pcm, static_cast<size_t>(frames), srcCh);
        drmp3_free(pcm, nullptr);
    } else if (ext == L".ogg" || ext == L".oga") {
        int ch = 0, sr = 0;
        short* pcm16 = nullptr;
        int frames = stb_vorbis_decode_memory(raw.data(), static_cast<int>(raw.size()), &ch, &sr, &pcm16);
        if (frames <= 0 || !pcm16 || sr <= 0 || ch <= 0) {
            if (pcm16) free(pcm16);
            outError = L"Ogg Vorbis 伴奏文件解码失败";
            return false;
        }
        srcRate = sr;
        srcCh = ch;
        decodedStereo.resize(static_cast<size_t>(frames) * 2);
        constexpr float kInv32768 = 1.0f / 32768.0f;
        for (int i = 0; i < frames; ++i) {
            if (ch == 1) {
                float s = static_cast<float>(pcm16[i]) * kInv32768;
                decodedStereo[static_cast<size_t>(i) * 2]     = s;
                decodedStereo[static_cast<size_t>(i) * 2 + 1] = s;
            } else {
                decodedStereo[static_cast<size_t>(i) * 2]     = static_cast<float>(pcm16[i * ch]) * kInv32768;
                decodedStereo[static_cast<size_t>(i) * 2 + 1] = static_cast<float>(pcm16[i * ch + 1]) * kInv32768;
            }
        }
        free(pcm16);
    } else {
        outError = L"不支持的伴奏格式（支持 WAV / FLAC / MP3 / Ogg）";
        return false;
    }

    int outRate = (targetSampleRate > 0) ? targetSampleRate : srcRate;
    if (srcRate != outRate) {
        decodedStereo = AudioResampler::resampleStereo(decodedStereo, srcRate, outRate);
    }

    outTrack = DecodedAudioTrack{};
    outTrack.filePath = filePath;
    outTrack.displayName = fp.filename().wstring();
    outTrack.sampleRate = outRate;
    outTrack.sourceSampleRate = srcRate;
    outTrack.sourceChannels = srcCh;
    outTrack.stereoPcm = std::move(decodedStereo);
    return !outTrack.empty();
}

} // namespace piano
