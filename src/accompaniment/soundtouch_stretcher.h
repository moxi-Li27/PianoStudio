#pragma once

#include "accompaniment/time_stretcher.h"

namespace piano {

// Piano & polyphonic music tuned time-stretcher dynamically linked against SoundTouch.dll (LGPLv2.1).
class SoundTouchStretcher : public ITimeStretcher {
public:
    SoundTouchStretcher();
    ~SoundTouchStretcher() override;

    SoundTouchStretcher(const SoundTouchStretcher&) = delete;
    SoundTouchStretcher& operator=(const SoundTouchStretcher&) = delete;

    bool configure(int sampleRate, int channels) override;
    void setTempo(double tempoRatio) override;
    void setPitchSemitones(double semitones) override;
    void putSamples(const float* interleaved, size_t numFrames) override;
    size_t receiveSamples(float* outInterleaved, size_t maxFrames) override;
    size_t availableFrames() const override;
    void flush() override;
    void clear() override;

    static const char* libraryVersionString();

private:
    void applyPianoMusicTuning();

    void* handle_ = nullptr; // SoundTouchDLL HANDLE
    int sampleRate_ = 48000;
    int channels_ = 2;
    double tempoRatio_ = 1.0;
    double pitchSemitones_ = 0.0;
};

} // namespace piano
