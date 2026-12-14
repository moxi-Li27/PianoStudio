#include "accompaniment/soundtouch_stretcher.h"

#include "SoundTouchDLL.h"

#include <algorithm>

namespace piano {

namespace {
// Official SoundTouch setting IDs from SoundTouch.h
constexpr int kStUseAaFilter      = 0;
constexpr int kStAaFilterLength   = 1;
constexpr int kStUseQuickSeek     = 2;
constexpr int kStSequenceMs       = 3;
constexpr int kStSeekWindowMs     = 4;
constexpr int kStOverlapMs        = 5;
} // namespace

SoundTouchStretcher::SoundTouchStretcher() {
    handle_ = soundtouch_createInstance();
    applyPianoMusicTuning();
}

SoundTouchStretcher::~SoundTouchStretcher() {
    if (handle_) {
        soundtouch_destroyInstance(handle_);
        handle_ = nullptr;
    }
}

void SoundTouchStretcher::applyPianoMusicTuning() {
    if (!handle_) return;
    // Polyphonic piano & accompaniment tuning:
    //  - Sharp 64-tap anti-aliasing filter reduces slow-speed harmonic aliasing
    //  - Disable quick-seek so full correlation search minimizes metallic flutter
    //  - 50ms sequence / 18ms seek window / 12ms overlap preserves piano hammer attacks
    //    without transient smearing across 60%-120% practice tempos.
    soundtouch_setSetting(handle_, kStUseAaFilter, 1);
    soundtouch_setSetting(handle_, kStAaFilterLength, 64);
    soundtouch_setSetting(handle_, kStUseQuickSeek, 0);
    soundtouch_setSetting(handle_, kStSequenceMs, 50);
    soundtouch_setSetting(handle_, kStSeekWindowMs, 18);
    soundtouch_setSetting(handle_, kStOverlapMs, 12);
}

bool SoundTouchStretcher::configure(int sampleRate, int channels) {
    if (!handle_) return false;
    sampleRate_ = std::clamp(sampleRate, 8000, 192000);
    channels_ = std::clamp(channels, 1, 2);
    soundtouch_setSampleRate(handle_, static_cast<unsigned int>(sampleRate_));
    soundtouch_setChannels(handle_, static_cast<unsigned int>(channels_));
    soundtouch_setTempo(handle_, static_cast<float>(tempoRatio_));
    soundtouch_setPitchSemiTones(handle_, static_cast<float>(pitchSemitones_));
    applyPianoMusicTuning();
    return true;
}

void SoundTouchStretcher::setTempo(double tempoRatio) {
    tempoRatio_ = std::clamp(tempoRatio, 0.25, 2.0);
    if (handle_) {
        soundtouch_setTempo(handle_, static_cast<float>(tempoRatio_));
    }
}

void SoundTouchStretcher::setPitchSemitones(double semitones) {
    pitchSemitones_ = std::clamp(semitones, -12.0, 12.0);
    if (handle_) {
        soundtouch_setPitchSemiTones(handle_, static_cast<float>(pitchSemitones_));
    }
}

void SoundTouchStretcher::putSamples(const float* interleaved, size_t numFrames) {
    if (!handle_ || !interleaved || numFrames == 0) return;
    soundtouch_putSamples(handle_, interleaved, static_cast<unsigned int>(numFrames));
}

size_t SoundTouchStretcher::receiveSamples(float* outInterleaved, size_t maxFrames) {
    if (!handle_ || !outInterleaved || maxFrames == 0) return 0;
    return static_cast<size_t>(
        soundtouch_receiveSamples(handle_, outInterleaved, static_cast<unsigned int>(maxFrames)));
}

size_t SoundTouchStretcher::availableFrames() const {
    if (!handle_) return 0;
    return static_cast<size_t>(soundtouch_numSamples(handle_));
}

void SoundTouchStretcher::flush() {
    if (handle_) soundtouch_flush(handle_);
}

void SoundTouchStretcher::clear() {
    if (handle_) soundtouch_clear(handle_);
}

const char* SoundTouchStretcher::libraryVersionString() {
    return soundtouch_getVersionString();
}

} // namespace piano
