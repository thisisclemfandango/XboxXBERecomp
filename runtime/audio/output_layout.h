#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmreg.h>

#include "audio/audio.h"

namespace audio {

constexpr DWORD kFrontSpeakers = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY;
constexpr DWORD kBackSpeakers = SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
constexpr DWORD kSideSpeakers = SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT;

inline bool HasSurround(DWORD mask) {
    bool back = (mask & kBackSpeakers) == kBackSpeakers;
    bool side = (mask & kSideSpeakers) == kSideSpeakers;
    return (mask & kFrontSpeakers) == kFrontSpeakers && (back || side);
}

inline bool WantSurround(uint32_t mode, DWORD mask) {
    if (mode == kOutputAuto) return HasSurround(mask);
    return mode == kOutputSurround;
}

inline DWORD FallbackMask(uint32_t outputs) {
    if (outputs == 2) return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    if (outputs == 6) return kFrontSpeakers | kBackSpeakers;
    if (outputs == 8) return kFrontSpeakers | kBackSpeakers | kSideSpeakers;
    return 0;
}

}
