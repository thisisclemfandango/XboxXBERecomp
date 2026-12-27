// The MechAssault 2 cascade, delay, and downsample, against samples measured from those programs.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "xdk/dsp_fx.h"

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

void ExpectWords(const int32_t* got, const int32_t* want, uint32_t n, const char* what) {
    bool ok = true;
    for (uint32_t i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            std::printf("  %s[%u] got %06X want %06X\n", what, i, got[i] & 0xFFFFFF, want[i] & 0xFFFFFF);
            ok = false;
            break;
        }
    }
    Expect(ok, what);
}

const int32_t kEffect1[10] = {0x368D6E, int32_t(0xFF93BFA6), 0x35EF79, 0x6C4059, int32_t(0xFFD38317),
                              0x4BEC3B, int32_t(0xFFCA61D9), 0x151294, 0x359E26, int32_t(0xFFDF0130)};
const int32_t kEffect2[10] = {0x7FFFFF, int32_t(0xFF9C8194), int32_t(0xFFF3E180), 0x637E6B, int32_t(0xFFC856FC),
                              0x4D72E7, int32_t(0xFFE89173), 0x260319, 0x176E8C, int32_t(0xFFCC89FE)};

void Sign(int32_t* w, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        if (w[i] & 0x800000) w[i] |= int32_t(0xFF000000);
    }
}

}  // namespace

int main() {
    int32_t impulse[32] = {};
    impulse[0] = 0x400000;
    int32_t half[32];
    for (int32_t& x : half) x = 0x400000;

    const int32_t e1_impulse[] = {0x209F80, 0xE3AB3D, 0xD6EA98, 0xDB7FEC, 0xEE8CAE, 0xFCA729, 0x01661C, 0x0008C1,
                                  0xFDCBED, 0xFD9238, 0xFF3202, 0x012158, 0x023AF2, 0x025EF5, 0x021178, 0x01D6E3,
                                  0x01DDD0, 0x020BA5, 0x0233F4, 0x024084, 0x023690, 0x022690, 0x021C15, 0x0218A6,
                                  0x0217CA, 0x021523, 0x020F70, 0x0207FC, 0x02008E, 0x01FA03, 0x01F433, 0x01EE8B};
    const int32_t e1_half[] = {0x209F80, 0x24EA3F, 0x20BF19, 0x1B0A9A, 0x186934, 0x192602, 0x1B1F5B, 0x1C6563,
                               0x1A940A, 0x18A24E, 0x184A7C, 0x198EFD, 0x1BAA9A, 0x1C68D9, 0x1C0E9D, 0x1B7F6D,
                               0x1B35FD, 0x1B4249, 0x1B7272, 0x1B9475, 0x1B981E, 0x1B89A7, 0x1B7BA6, 0x1B775F,
                               0x1B7B02, 0x1B8042, 0x1B82C9, 0x1B8231, 0x1B8065, 0x1B7F32, 0x1B7F1D, 0x1B7FAB};
    const int32_t e2_impulse[] = {0x21475E, 0x2364FF, 0x19BE65, 0xD1F399, 0xD39046, 0xED36AE, 0xF54EF7, 0xE3A5C6,
                                  0x193AEE, 0x26E978, 0x2180D5, 0x148592, 0x141E35, 0x146C69, 0xDF4EDE, 0xD7D4BD,
                                  0xE4094C, 0xEE8461, 0xE88A53, 0x207B79, 0x25A20C, 0x1B3426, 0x133E67, 0x18B725,
                                  0xF93923, 0xDAB3C7, 0xDD55DD, 0xE9C14A, 0xEC2F55, 0xF82AC5, 0x1F112B, 0x23B13E};

    int32_t want1[32], want1h[32], want2[32];
    for (int i = 0; i < 32; i++) {
        want1[i] = e1_impulse[i];
        want1h[i] = e1_half[i];
        want2[i] = e2_impulse[i];
    }
    Sign(want1, 32);
    Sign(want1h, 32);
    Sign(want2, 32);

    int32_t out[32] = {};
    dspfx::Cascade cascade;
    cascade.Run(impulse, out, 32, kEffect1, false);
    ExpectWords(out, want1, 32, "effect 1 impulse");

    cascade = {};
    cascade.Run(half, out, 32, kEffect1, false);
    ExpectWords(out, want1h, 32, "effect 1 constant half");

    cascade = {};
    for (int32_t& x : out) x = 0x111111;
    cascade.Run(impulse, out, 32, kEffect1, true);
    Expect(out[0] == 0x31B091, "effect 1 adds onto the output");

    cascade = {};
    cascade.Run(impulse, out, 32, kEffect2, false);
    ExpectWords(out, want2, 32, "effect 2 impulse");

    dspfx::Delay delay;
    delay.Reset(0x190);
    std::vector<int32_t> dry(32 * 7, 0), wet(32 * 7, 0);
    dry[0] = 0x400000;
    for (int f = 0; f < 7; f++) delay.Run(dry.data() + f * 32, wet.data() + f * 32, 32, 0xBD, 0x1C3593, false);
    Expect(wet[0] == 0x400000, "effect 3 passes the dry sample");
    Expect(wet[189] == 0x0E1AC9, "effect 3 echo at sample 189");

    delay.Reset(0x190);
    std::vector<int32_t> held(32 * 3, 0x400000), held_out(32 * 3, 0);
    for (int f = 0; f < 3; f++) delay.Run(held.data() + f * 32, held_out.data() + f * 32, 32, 0x54, 0x5B10C9, false);
    Expect(held_out[0] == 0x400000, "effect 4 passes the dry sample");
    Expect(held_out[84] == 0x6D8864, "effect 4 echo at sample 84");

    delay.Reset(0x190);
    int32_t seeded[32], seed_out[32];
    for (int i = 0; i < 32; i++) {
        seeded[i] = 0x400000;
        seed_out[i] = 0x111111;
    }
    delay.Run(seeded, seed_out, 32, 0xBD, 0x1C3593, true);
    Expect(seed_out[0] == 0x511111, "effect 3 adds onto the output");

    dspfx::Downsample down;
    int32_t quiet[32], kept[32] = {};
    for (int32_t& x : quiet) x = 0x100000;
    uint32_t n = down.Run(quiet, kept, 32, 6, 0x3E8FA0, false);
    Expect(n == 6, "effect 9 keeps six samples of the first frame");
    bool same = true;
    for (uint32_t i = 0; i < n; i++) same = same && kept[i] == 0x466194;
    Expect(same, "effect 9 kept sample is 9 * gain * input");
    n = down.Run(quiet, kept, 32, 6, 0x3E8FA0, false);
    Expect(n == 5, "effect 9 keeps five samples of the next frame");

    down = {};
    int32_t spike[32] = {};
    spike[0] = 0x400000;
    n = down.Run(spike, kept, 32, 6, 0x3E8FA0, false);
    Expect(n == 6 && kept[0] == 0x7FFFFF, "effect 9 saturates a half-scale impulse");

    return g_fails ? 1 : 0;
}
