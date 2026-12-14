#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace piano {

struct DecodedAudioTrack {
    std::wstring filePath;
    std::wstring displayName;
    int sampleRate = 48000;        // aligned target output sample rate
    int sourceSampleRate = 44100;  // original file sample rate
    int sourceChannels = 2;        // original file channel count
    std::vector<float> stereoPcm;  // interleaved stereo float32 (2 * totalFrames)

    size_t totalFrames() const { return stereoPcm.size() / 2; }
    double durationSec() const {
        return (sampleRate > 0) ? (static_cast<double>(totalFrames()) / static_cast<double>(sampleRate)) : 0.0;
    }
    bool empty() const { return stereoPcm.empty(); }
};

class AudioResampler {
public:
    // High-quality Catmull-Rom cubic Hermite stereo resampler (e.g., 44100 Hz -> 48000 / 96000 Hz)
    static std::vector<float> resampleStereo(const std::vector<float>& inStereo,
                                             int inSampleRate,
                                             int outSampleRate);
};

class AudioDecoder {
public:
    // Decode WAV / FLAC / MP3 / Ogg file into stereo Float32 PCM aligned to targetSampleRate
    static bool loadFile(const std::wstring& filePath,
                         int targetSampleRate,
                         DecodedAudioTrack& outTrack,
                         std::wstring& outError);
};

} // namespace piano
