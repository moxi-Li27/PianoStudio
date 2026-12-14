#pragma once

#include <windows.h>
#include <audioclient.h>
#include <ksmedia.h>

#include <algorithm>
#include <cstdint>

namespace piano::detail {

using AvSetMmThreadCharFn = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
using AvRevertMmThreadCharFn = BOOL(WINAPI*)(HANDLE);

struct ScopedProAudioPriority {
    HMODULE avrt = nullptr;
    HANDLE handle = nullptr;
    AvRevertMmThreadCharFn revertFn = nullptr;

    ScopedProAudioPriority() {
        avrt = LoadLibraryW(L"avrt.dll");
        if (avrt) {
            auto setFn = reinterpret_cast<AvSetMmThreadCharFn>(
                reinterpret_cast<void*>(GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW")));
            revertFn = reinterpret_cast<AvRevertMmThreadCharFn>(
                reinterpret_cast<void*>(GetProcAddress(avrt, "AvRevertMmThreadCharacteristics")));
            if (setFn) {
                DWORD taskIdx = 0;
                handle = setFn(L"Pro Audio", &taskIdx);
            }
        }
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }

    ~ScopedProAudioPriority() {
        if (handle && revertFn) revertFn(handle);
        if (avrt) FreeLibrary(avrt);
    }
};

inline constexpr GUID kSubFormatPcm = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
inline constexpr GUID kSubFormatIeeeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

inline bool isFloatFormat(const WAVEFORMATEX* wf) {
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        auto* ex = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
        return IsEqualGUID(ex->SubFormat, kSubFormatIeeeFloat) != 0;
    }
    return false;
}

inline void convertStereoFloatToWasapi(const float* src, uint8_t* dst, int frames, const WAVEFORMATEX* wf) {
    int ch = wf->nChannels;
    if (isFloatFormat(wf) && wf->wBitsPerSample == 32) {
        auto* out = reinterpret_cast<float*>(dst);
        for (int i = 0; i < frames; ++i) {
            float l = std::clamp(src[i * 2], -1.0f, 1.0f);
            float r = std::clamp(src[i * 2 + 1], -1.0f, 1.0f);
            for (int c = 0; c < ch; ++c) {
                out[i * ch + c] = (c == 0) ? l : (c == 1 ? r : 0.0f);
            }
        }
    } else if (wf->wBitsPerSample == 16) {
        auto* out = reinterpret_cast<int16_t*>(dst);
        for (int i = 0; i < frames; ++i) {
            int16_t l = static_cast<int16_t>(std::clamp(src[i * 2], -1.0f, 1.0f) * 32767.0f);
            int16_t r = static_cast<int16_t>(std::clamp(src[i * 2 + 1], -1.0f, 1.0f) * 32767.0f);
            for (int c = 0; c < ch; ++c) {
                out[i * ch + c] = (c == 0) ? l : (c == 1 ? r : 0);
            }
        }
    } else if (wf->wBitsPerSample == 32) {
        auto* out = reinterpret_cast<int32_t*>(dst);
        for (int i = 0; i < frames; ++i) {
            int32_t l = static_cast<int32_t>(std::clamp(src[i * 2], -1.0f, 1.0f) * 2147483647.0);
            int32_t r = static_cast<int32_t>(std::clamp(src[i * 2 + 1], -1.0f, 1.0f) * 2147483647.0);
            for (int c = 0; c < ch; ++c) {
                out[i * ch + c] = (c == 0) ? l : (c == 1 ? r : 0);
            }
        }
    } else if (wf->wBitsPerSample == 24) {
        for (int i = 0; i < frames; ++i) {
            int32_t l = static_cast<int32_t>(std::clamp(src[i * 2], -1.0f, 1.0f) * 8388607.0f);
            int32_t r = static_cast<int32_t>(std::clamp(src[i * 2 + 1], -1.0f, 1.0f) * 8388607.0f);
            for (int c = 0; c < ch; ++c) {
                int32_t s = (c == 0) ? l : (c == 1 ? r : 0);
                uint8_t* p = dst + (i * ch + c) * 3;
                p[0] = static_cast<uint8_t>(s & 0xFF);
                p[1] = static_cast<uint8_t>((s >> 8) & 0xFF);
                p[2] = static_cast<uint8_t>((s >> 16) & 0xFF);
            }
        }
    }
}

} // namespace piano::detail
