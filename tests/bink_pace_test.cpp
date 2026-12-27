#include <cstdio>

#include "xdk/bink_pace.h"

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
    using bink::GateDoFrameOnWait;

    // Normal playback asks for the next frame once per present. The wait gate stays on.
    Expect(GateDoFrameOnWait(160, 751, 161, false), "next frame still waits for BinkWait");

    // Intro skip asks 00393740 to reach frame 751. That catch-up must decode without BinkWait.
    Expect(!GateDoFrameOnWait(160, 751, 751, false), "skip to the last frame does not wait");

    // The same catch-up calls DoFrame again before the next present, including the last step.
    Expect(!GateDoFrameOnWait(750, 751, 751, true), "later catch-up call in the same present does not wait");

    // A register that is not a frame target must not turn the wait gate off.
    Expect(GateDoFrameOnWait(160, 751, 0xD007FD3C, false), "non-frame target keeps the wait gate");

    if (g_fails) {
        std::printf("%d failed\n", g_fails);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
