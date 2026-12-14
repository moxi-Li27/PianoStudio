#pragma once

#include <cstddef>

namespace piano {

// Pure backend-agnostic time-stretching & pitch-shifting interface (Qt-free).
// Decouples AccompanimentPlayer from any concrete library (SoundTouch.dll in Phase 3B).
class ITimeStretcher {
public:
    virtual ~ITimeStretcher() = default;

    virtual bool configure(int sampleRate, int channels) = 0;

    // Tempo ratio in [0.25 .. 2.0] (1.0 = original speed, pitch preserved)
    virtual void setTempo(double tempoRatio) = 0;

    // Optional pitch shift in semitones [-12.0 .. +12.0] (syncs with live transpose!)
    virtual void setPitchSemitones(double semitones) = 0;

    // Feed interleaved float32 frames into the stretcher
    virtual void putSamples(const float* interleaved, size_t numFrames) = 0;

    // Retrieve stretched interleaved float32 frames
    virtual size_t receiveSamples(float* outInterleaved, size_t maxFrames) = 0;

    // Number of stretched frames ready to receive
    virtual size_t availableFrames() const = 0;

    // Flush trailing frames at end of stream
    virtual void flush() = 0;

    // Reset internal buffers immediately (used on seek / A-B loop wrap)
    virtual void clear() = 0;
};

} // namespace piano
