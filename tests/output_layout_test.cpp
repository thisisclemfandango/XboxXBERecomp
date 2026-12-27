#include <cstdio>

#include "audio/output_layout.h"

namespace {

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

}  // namespace

int main() {
    constexpr DWORD kStereo = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    constexpr DWORD k51 = audio::kFrontSpeakers | audio::kBackSpeakers;
    constexpr DWORD k71 = audio::kFrontSpeakers | audio::kBackSpeakers | audio::kSideSpeakers;
    constexpr DWORD k71Side = audio::kFrontSpeakers | audio::kSideSpeakers;

    Expect(!audio::HasSurround(kStereo), "stereo mask is not surround");
    Expect(audio::HasSurround(k51), "5.1 back speakers are surround");
    Expect(audio::HasSurround(k71), "7.1 back and side speakers are surround");
    Expect(audio::HasSurround(k71Side), "7.1 side speakers without a back pair are surround");
    Expect(!audio::HasSurround(SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT),
           "a missing centre and sub is not surround");

    Expect(audio::WantSurround(audio::kOutputAuto, k51), "automatic mode follows a 5.1 mask");
    Expect(!audio::WantSurround(audio::kOutputAuto, kStereo), "automatic mode follows a stereo mask");
    Expect(audio::WantSurround(audio::kOutputSurround, kStereo), "surround mode stays 5.1 on a stereo device");
    Expect(!audio::WantSurround(audio::kOutputStereo, k51), "stereo mode stays stereo on a 5.1 device");
    Expect(!audio::WantSurround(audio::kOutputMono, k51), "mono mode is not surround");

    Expect(audio::FallbackMask(2) == kStereo, "two outputs fall back to stereo");
    Expect(audio::FallbackMask(6) == k51, "six outputs fall back to 5.1");
    Expect(audio::FallbackMask(8) == k71, "eight outputs fall back to 7.1");
    Expect(audio::FallbackMask(1) == 0, "an unknown output count has no fallback mask");
    return g_fails ? 1 : 0;
}
