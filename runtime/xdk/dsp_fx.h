#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// Clean-room reproductions of the MechAssault 2 effects the 5849 image runs. Samples and coefficients
// are signed 24-bit words. The programs store without rounding: a scale-up store keeps Limit(2 * acc),
// an ordinary store keeps the accumulator.
namespace dspfx {

constexpr int32_t kOne = 0x7FFFFF;
constexpr int32_t kMin = -0x800000;
// The cascade's first run writes this gain over state word 7.
constexpr int32_t kCascadeGain = 0x370000;

inline int32_t Sat24(int64_t x) {
    if (x > kOne) return kOne;
    if (x < kMin) return kMin;
    return int32_t(x);
}

inline int32_t Store(int64_t acc) { return Sat24(acc >> 23); }
inline int32_t ScaleUp(int64_t acc) { return Sat24((acc << 1) >> 23); }
inline int32_t AddSat(int32_t a, int32_t b) { return Sat24(int64_t(a) + b); }

// Two biquads in series. Stage 1 and the stage 2 feedback keep the scale-up store. Stage 2 is fed
// Limit(Limit(stage1 * 16) * gain). The output store is unscaled.
struct Cascade {
    int32_t x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    int32_t u1 = 0, u2 = 0, v1 = 0, v2 = 0;

    int32_t Step(const int32_t c[10], int32_t x) {
        int64_t acc = int64_t(c[0]) * x + int64_t(c[1]) * x1 + int64_t(c[2]) * x2 + int64_t(c[3]) * y1 +
                      int64_t(c[4]) * y2;
        int32_t scaled = ScaleUp(acc);
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = scaled;
        int32_t wide = Sat24(int64_t(scaled) << 4);
        int32_t mid = Store(int64_t(wide) * kCascadeGain);
        int64_t acc2 = int64_t(c[5]) * mid + int64_t(c[6]) * u1 + int64_t(c[7]) * u2 + int64_t(c[8]) * v1 +
                       int64_t(c[9]) * v2;
        int32_t y = Store(acc2);
        u2 = u1;
        u1 = mid;
        v2 = v1;
        v1 = ScaleUp(acc2);
        return y;
    }

    void Run(const int32_t* in, int32_t* out, uint32_t n, const int32_t c[10], bool add) {
        for (uint32_t i = 0; i < n; i++) {
            int32_t y = Step(c, in[i]);
            out[i] = add ? AddSat(out[i], y) : y;
        }
    }
};

// Feed-forward echo. The dry sample passes, and the input from `delay` samples back returns at `gain`.
struct Delay {
    std::vector<int32_t> line;
    uint32_t at = 0;

    void Reset(uint32_t length) {
        length = std::max(length, 1u);
        if (line.size() != length) {
            line.assign(length, 0);
            at = 0;
        }
    }

    void Run(const int32_t* in, int32_t* out, uint32_t n, uint32_t delay, int32_t gain, bool add) {
        if (line.empty()) Reset(1);
        uint32_t length = uint32_t(line.size());
        delay %= length;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t back = (at + length - delay) % length;
            int32_t y = AddSat(in[i], Store(int64_t(line[back]) * gain));
            line[at] = in[i];
            at = (at + 1) % length;
            out[i] = add ? AddSat(out[i], y) : y;
        }
    }
};

// Keeps one sample in every `period`. The kept sample is Limit(9 * gain * input). The first sample is
// kept. Returns how many samples were written.
struct Downsample {
    uint32_t count = 0;
    bool started = false;

    uint32_t Run(const int32_t* in, int32_t* out, uint32_t n, uint32_t period, int32_t gain, bool add) {
        period = std::max(period, 1u);
        if (!started) {
            count = period;
            started = true;
        }
        uint32_t wrote = 0;
        for (uint32_t i = 0; i < n; i++) {
            if (count >= period) {
                int32_t y = Sat24(int64_t(Store(int64_t(in[i]) * gain)) * 9);
                out[wrote] = add ? AddSat(out[wrote], y) : y;
                wrote++;
                count = 1;
            } else {
                count++;
            }
        }
        return wrote;
    }
};

}  // namespace dspfx
