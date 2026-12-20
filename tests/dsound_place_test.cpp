// DS3DVOICEDATA placement: XACT writes front, back, centre, and direct levels.
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "xdk/dsound_place.h"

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

bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

uint32_t Mb(int32_t hundredths) { return uint32_t(hundredths); }
uint32_t Deg(float degrees) { return std::bit_cast<uint32_t>(degrees); }

// Boot Test #22 menu voices: flags=4C, [3]=0, [4]=-10000, [5]=0, [6]=-10000, az=-98.3
void FillBoot22(uint32_t data[14]) {
    for (int i = 0; i < 14; i++) data[i] = 0;
    data[0] = 0x4C;
    data[3] = Mb(0);
    data[4] = Mb(-10000);
    data[5] = Mb(0);
    data[6] = Mb(-10000);
    data[10] = Deg(-98.3f);
    data[11] = Deg(-2.7f);
}

void TestBoot22MenuVoice() {
    uint32_t data[14];
    FillBoot22(data);
    auto at = dsound_place::FromVoiceData(data, true);
    Expect(at.on, "boot22 voice data turns placement on");
    Expect(Near(at.front, 1.0f), "boot22 front stays at 0 mB");
    Expect(Near(at.back, 0.0f), "boot22 [4]=-10000 keeps the back pair silent");
    Expect(Near(at.centre, 0.0f), "boot22 centre stays muted");
    Expect(Near(at.azimuth, -98.3f), "boot22 azimuth is the written degrees");
}

void TestBackLevelOnSurround() {
    uint32_t data[14] = {};
    data[4] = Mb(0);
    data[5] = Mb(0);
    auto at = dsound_place::FromVoiceData(data, true);
    Expect(Near(at.back, 1.0f), "surround uses [4] as the back pair level");
}

void TestBackSilentOnStereo() {
    uint32_t data[14] = {};
    data[4] = Mb(0);
    auto at = dsound_place::FromVoiceData(data, false);
    Expect(Near(at.back, 0.0f), "stereo leaves the back pair silent");
}

void TestSharedFrontAndDirect() {
    uint32_t data[14] = {};
    data[3] = Mb(-600);
    data[5] = Mb(0);
    data[6] = Mb(0);
    data[7] = Mb(-600);
    auto at = dsound_place::FromVoiceData(data, true);
    float want = dsound_place::Db(-600) * dsound_place::Db(-600);
    Expect(Near(at.front, want), "front multiplies [3] and [7]");
    Expect(Near(at.centre, want), "centre multiplies [3] and [7]");
    data[4] = Mb(0);
    at = dsound_place::FromVoiceData(data, true);
    Expect(Near(at.back, dsound_place::Db(-600)), "back multiplies [7] and [4]");
}

}  // namespace

int main() {
    TestBoot22MenuVoice();
    TestBackLevelOnSurround();
    TestBackSilentOnStereo();
    TestSharedFrontAndDirect();
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
