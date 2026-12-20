// MechAssault 2's cascade, delay and downsampler against the words a DSP56300 emulator stored running them from the
// Boot Test #23 dumps.
#include <algorithm>
#include <cmath>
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

constexpr float kLsb = 1.0f / 8388608.0f;
constexpr float kTolerance = 2 * kLsb;

bool Near(float got, uint32_t word) { return std::fabs(got - dsp::Frac(word)) <= kTolerance; }

// every sample within the tolerance of its measured word, the worst miss reported in LSB
void ExpectWords(const float* got, const uint32_t* want, uint32_t n, const char* what) {
    float worst = 0;
    for (uint32_t i = 0; i < n; i++) worst = std::max(worst, std::fabs(got[i] - dsp::Frac(want[i])));
    char line[160];
    std::snprintf(line, sizeof(line), "%s (worst %g LSB)", what, double(worst / kLsb));
    Expect(worst <= kTolerance, line);
}

std::vector<float> Impulse(uint32_t n, uint32_t word) {
    std::vector<float> v(n, 0.0f);
    v[0] = dsp::Frac(word);
    return v;
}
std::vector<float> Constant(uint32_t n, uint32_t word) { return std::vector<float>(n, dsp::Frac(word)); }

constexpr uint32_t kHalf = 0x400000;
constexpr uint32_t kFrame = 32;

// cascade effects 1 and 2: stage one's b0, b1, b2, a1, a2, then stage two's
constexpr uint32_t kCascade1[10] = {0x368D6E, 0x93BFA6, 0x35EF79, 0x6C4059, 0xD38317,
                                    0x4BEC3B, 0xCA61D9, 0x151294, 0x359E26, 0xDF0130};
constexpr uint32_t kCascade2[10] = {0x7FFFFF, 0x9C8194, 0xF3E180, 0x637E6B, 0xC856FC,
                                    0x4D72E7, 0xE89173, 0x260319, 0x176E8C, 0xCC89FE};
constexpr uint32_t kCascade1Impulse[kFrame] = {
    0x209F80, 0xE3AB3D, 0xD6EA98, 0xDB7FEC, 0xEE8CAE, 0xFCA729, 0x01661C, 0x0008C1, 0xFDCBED, 0xFD9238, 0xFF3202,
    0x012158, 0x023AF2, 0x025EF5, 0x021178, 0x01D6E3, 0x01DDD0, 0x020BA5, 0x0233F4, 0x024084, 0x023690, 0x022690,
    0x021C15, 0x0218A6, 0x0217CA, 0x021523, 0x020F70, 0x0207FC, 0x02008E, 0x01FA03, 0x01F433, 0x01EE8B};
constexpr uint32_t kCascade1Step[kFrame] = {
    0x209F80, 0x24EA3F, 0x20BF19, 0x1B0A9A, 0x186934, 0x192602, 0x1B1F5B, 0x1C6563, 0x1A940A, 0x18A24E, 0x184A7C,
    0x198EFD, 0x1BAA9A, 0x1C68D9, 0x1C0E9D, 0x1B7F6D, 0x1B35FD, 0x1B4249, 0x1B7272, 0x1B9475, 0x1B981E, 0x1B89A7,
    0x1B7BA6, 0x1B775F, 0x1B7B02, 0x1B8042, 0x1B82C9, 0x1B8231, 0x1B8065, 0x1B7F32, 0x1B7F1D, 0x1B7FAB};
constexpr uint32_t kCascade2Impulse[kFrame] = {
    0x21475E, 0x2364FF, 0x19BE65, 0xD1F399, 0xD39046, 0xED36AE, 0xF54EF7, 0xE3A5C6, 0x193AEE, 0x26E978, 0x2180D5,
    0x148592, 0x141E35, 0x146C69, 0xDF4EDE, 0xD7D4BD, 0xE4094C, 0xEE8461, 0xE88A53, 0x207B79, 0x25A20C, 0x1B3426,
    0x133E67, 0x18B725, 0xF93923, 0xDAB3C7, 0xDD55DD, 0xE9C14A, 0xEC2F55, 0xF82AC5, 0x1F112B, 0x23B13E};

// the output buffer starts at prefill; frames: the input in calls of at most this many samples
std::vector<float> Cascade(const uint32_t words[10], const std::vector<float>& in, float prefill, bool add,
                           uint32_t frames = kFrame) {
    float c[10];
    for (int k = 0; k < 10; k++) c[k] = dsp::Frac(words[k]);
    dsp::Cascade fx;
    std::vector<float> out(in.size(), prefill);
    for (uint32_t at = 0; at < in.size(); at += frames) {
        uint32_t n = std::min(frames, uint32_t(in.size()) - at);
        fx.Run(c, dsp::Frac(dsp::Cascade::kFirstGain), in.data() + at, out.data() + at, n, add);
    }
    return out;
}

void TestCascadeImpulse() {
    // without the add flag the buffer's old contents are not read
    auto out = Cascade(kCascade1, Impulse(kFrame, kHalf), 0.25f, false);
    ExpectWords(out.data(), kCascade1Impulse, kFrame, "cascade effect 1 impulse matches the measured words");
    out = Cascade(kCascade2, Impulse(kFrame, kHalf), 0, false);
    ExpectWords(out.data(), kCascade2Impulse, kFrame, "cascade effect 2 impulse matches the measured words");
}

void TestCascadeStep() {
    auto out = Cascade(kCascade1, Constant(kFrame, kHalf), 0, false);
    ExpectWords(out.data(), kCascade1Step, kFrame, "cascade effect 1 constant 0x400000 matches the measured words");
    out = Cascade(kCascade1, Constant(2, 0x040000), 0, false);
    const uint32_t small[2] = {0x0DE752, 0x0BA8F3};
    ExpectWords(out.data(), small, 2, "cascade effect 1 constant 0x040000 starts 0DE752 0BA8F3");
}

void TestCascadeAdd() {
    auto out = Cascade(kCascade1, Impulse(kFrame, kHalf), dsp::Frac(0x111111), true);
    Expect(Near(out[0], 0x31B091), "cascade add mode: first output 0x31B091 over a 0x111111 buffer");
    uint32_t want[kFrame];
    for (uint32_t i = 0; i < kFrame; i++) want[i] = (kCascade1Impulse[i] + 0x111111) & 0xFFFFFF;
    ExpectWords(out.data(), want, kFrame, "cascade add mode adds the buffer from before the effect wrote it");
}

void TestCascadeFrames() {
    // the host runs short frames at the end of a buffer; the history carries over
    auto out = Cascade(kCascade1, Impulse(kFrame, kHalf), 0, false, 7);
    ExpectWords(out.data(), kCascade1Impulse, kFrame, "cascade history carries across frames of 7 samples");
}

// runs in frames of 32; the output buffer starts at prefill
std::vector<float> Delay(uint32_t length, uint32_t delay, uint32_t gain, const std::vector<float>& in,
                         float prefill = 0, bool add = false) {
    dsp::Delay fx;
    std::vector<float> out(in.size(), prefill);
    for (uint32_t at = 0; at < in.size(); at += kFrame) {
        uint32_t n = std::min(kFrame, uint32_t(in.size()) - at);
        fx.Run(length, delay, dsp::Frac(gain), in.data() + at, out.data() + at, n, add);
    }
    return out;
}

// every sample but the listed ones is silent
bool SilentExcept(const std::vector<float>& out, std::initializer_list<uint32_t> keep) {
    for (uint32_t i = 0; i < out.size(); i++) {
        if (std::find(keep.begin(), keep.end(), i) == keep.end() && out[i] != 0.0f) return false;
    }
    return true;
}

void TestDelayEcho() {
    auto out = Delay(0x190, 0xBD, 0x1C3593, Impulse(0x190 + kFrame, kHalf));
    Expect(Near(out[0], kHalf), "delay effect 3 passes the impulse through at sample 0");
    Expect(Near(out[189], 0x0E1AC9), "delay effect 3 echo 0x0E1AC9 at sample 189");
    Expect(SilentExcept(out, {0, 189}), "delay effect 3 is silent elsewhere");
    // effect 4's line length is not in the measurements; any line longer than the delay
    out = Delay(0x190, 0x54, 0x5B10C9, Impulse(0x190 + kFrame, kHalf));
    Expect(Near(out[0], kHalf) && Near(out[84], 0x2D8864), "delay effect 4 echo 0x2D8864 at sample 84");
    Expect(SilentExcept(out, {0, 84}), "delay effect 4 is silent elsewhere");
}

void TestDelayWrap() {
    // an impulse after the line has wrapped twice still echoes 189 samples later
    std::vector<float> in(1600, 0.0f);
    in[0] = in[1000] = dsp::Frac(kHalf);
    auto out = Delay(0x190, 0xBD, 0x1C3593, in);
    Expect(Near(out[1000], kHalf) && Near(out[1189], 0x0E1AC9), "delay echo after two wraps of the line");
    Expect(SilentExcept(out, {0, 189, 1000, 1189}), "delay line holds no stale samples after wrapping");
    // a 5 sample line, a ramp: each output is the input plus half the input `delay` back
    in.assign(64, 0.0f);
    for (uint32_t i = 0; i < in.size(); i++) in[i] = dsp::Frac((i + 1) * 0x010000);
    for (uint32_t delay : {3u, 5u}) {
        out = Delay(5, delay, kHalf, in);
        bool ok = true;
        for (uint32_t i = 0; i < in.size(); i++) {
            uint32_t want = (i + 1) * 0x010000 + (i >= delay ? (i + 1 - delay) * 0x8000 : 0);
            ok = ok && Near(out[i], want);
        }
        Expect(ok, delay == 5 ? "delay of the whole 5 sample line reads its oldest sample"
                              : "delay 3 on a 5 sample line over 64 samples");
    }
}

void TestDelayAdd() {
    auto out = Delay(0x190, 0xBD, 0x1C3593, Impulse(0x190, kHalf), dsp::Frac(0x111111), true);
    Expect(Near(out[0], 0x511111) && Near(out[189], 0x1F2BDA) && Near(out[1], 0x111111),
           "delay add mode adds the buffer");
}

void TestDownsample() {
    constexpr uint32_t kGain = 0x3E8FA0;
    constexpr uint32_t kPeriod = 6;
    const float untouched = dsp::Frac(0x123456);
    dsp::Downsample fx;
    std::vector<float> in = Constant(kFrame, 0x100000), out(kFrame, untouched);
    uint32_t n = fx.Run(kPeriod, dsp::Frac(kGain), in.data(), out.data(), kFrame);
    Expect(n == 6, "downsample writes 6 samples in the first frame");
    bool level = true, rest = true;
    for (uint32_t i = 0; i < kFrame; i++) {
        if (i < n) level = level && Near(out[i], 0x466194);
        else rest = rest && out[i] == untouched;
    }
    Expect(level, "downsample of 0x100000 writes 0x466194");
    Expect(rest, "downsample leaves the output past its samples alone");

    // the counter runs on: 16 samples in every 96
    uint32_t counts[3];
    for (uint32_t& c : counts) c = fx.Run(kPeriod, dsp::Frac(kGain), in.data(), out.data(), kFrame);
    Expect(counts[0] == 5 && counts[1] == 5 && counts[2] == 6, "downsample counter carries across frames");

    dsp::Downsample loud;
    in = Constant(kFrame, kHalf);
    n = loud.Run(kPeriod, dsp::Frac(kGain), in.data(), out.data(), kFrame);
    bool saturated = n == 6;
    for (uint32_t i = 0; i < n; i++) saturated = saturated && Near(out[i], 0x7FFFFF);
    Expect(saturated, "downsample of 0x400000 saturates to 0x7FFFFF");

    dsp::Downsample impulse;
    in = Impulse(kFrame, kHalf);
    n = impulse.Run(kPeriod, dsp::Frac(kGain), in.data(), out.data(), kFrame);
    bool first = n == 6 && Near(out[0], 0x7FFFFF);
    for (uint32_t i = 1; i < n; i++) first = first && out[i] == 0.0f;
    Expect(first, "downsample of an impulse writes 0x7FFFFF first, then silence");
}

}  // namespace

int main() {
    TestCascadeImpulse();
    TestCascadeStep();
    TestCascadeAdd();
    TestCascadeFrames();
    TestDelayEcho();
    TestDelayWrap();
    TestDelayAdd();
    TestDownsample();
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
