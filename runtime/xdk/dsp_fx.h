#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Effect math the DSP image runs on the host (xdk/dsp_image.cpp), kept off guest memory so tests can run it. Buffers
// hold 24 bit fractions as floats. MechAssault 2's effects store without rounding, so their sums run in double, which
// holds the DSP's 48 bit products exactly: a float sum misses the truncated words by up to 5 LSB.
namespace dsp {

// a 24 bit fraction
inline float Frac(uint32_t word) { return float(int32_t(word << 8)) / 2147483648.0f; }
// the DSP's limiter on a write to memory
inline float Limit(float x) { return std::clamp(x, -1.0f, 1.0f); }
// a move from the accumulator to memory without rounding: limited, the bits below the word dropped
inline float Store(double acc) {
    constexpr double kOne = 8388608.0;
    return float(std::clamp(std::floor(acc * kOne), -kOne, kOne - 1) / kOne);
}

// MechAssault 2's two biquads in series. Coefficients are b0, b1, b2, a1, a2, stored halved like the filter effect's,
// and each stage keeps its feedback at full scale. The first stage's doubled result, times 16 then the gain, feeds the
// second, whose half scale result is the output.
struct Cascade {
    static constexpr uint32_t kFirstGain = 0x370000;  // the gain word the effect's first run writes

    struct Stage {
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        double Run(const float c[5], float x) {
            double acc = double(c[0]) * x + double(c[1]) * x1 + double(c[2]) * x2 + double(c[3]) * y1 +
                         double(c[4]) * y2;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = Store(2 * acc);
            return acc;
        }
    };
    Stage stage[2];

    // c: the first stage's coefficients then the second's; add: flag bit 1, the output is added to
    void Run(const float c[10], float gain, const float* in, float* out, uint32_t n, bool add) {
        for (uint32_t i = 0; i < n; i++) {
            stage[0].Run(c, in[i]);
            float mid = Store(double(Store(16.0 * stage[0].y1)) * gain);
            float y = Store(stage[1].Run(c + 5, mid));
            out[i] = add ? Store(double(out[i]) + y) : y;
        }
    }
};

// MechAssault 2's feed forward delay: each output is its input plus the gain times the input `delay` samples back,
// from a line that starts silent
struct Delay {
    std::vector<float> line;
    uint32_t write = 0;

    // length: the line in samples; a delay of the whole line reads its oldest sample
    void Run(uint32_t length, uint32_t delay, float gain, const float* in, float* out, uint32_t n, bool add) {
        // a line of no samples passes the input through
        if (!length) {
            length = 1;
            gain = 0;
        }
        if (line.size() != length) {
            line.assign(length, 0.0f);
            write = 0;
        }
        for (uint32_t i = 0; i < n; i++) {
            float x = in[i];
            float y = Store(x + double(gain) * line[(write + length - delay % length) % length]);
            line[write] = x;
            write = (write + 1) % length;
            out[i] = add ? Store(double(out[i]) + y) : y;
        }
    }
};

// MechAssault 2's downsampler for the encode processor: every period'th input times 9 times the gain, written in order
// from the start of the output; the rest of the output is left alone. The counter runs on across frames, and its
// first value is past any period.
struct Downsample {
    uint32_t count = ~0u;

    // returns the samples written
    uint32_t Run(uint32_t period, float gain, const float* in, float* out, uint32_t n) {
        uint32_t written = 0;
        for (uint32_t i = 0; i < n; i++) {
            if (count < period) {
                count++;
                continue;
            }
            // the product, then eight more of it added, stored once
            out[written++] = Store(9 * (double(gain) * in[i]));
            count = 1;
        }
        return written;
    }
};

}  // namespace dsp
