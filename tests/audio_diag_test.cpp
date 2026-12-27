#include <cstdio>

#include "core/audio_diag.h"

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
    Expect(!audio_diag::LongMs(99), "a wait under 100 ms is not logged");
    Expect(audio_diag::LongMs(100), "a wait of 100 ms is logged");
    Expect(audio_diag::LongMs(2112), "a multi-second wait is logged");
    Expect(!audio_diag::LongStallUs(99999), "a processor stall under 100 ms is not logged");
    Expect(audio_diag::LongStallUs(100000), "a processor stall of 100 ms is logged");
    return g_fails ? 1 : 0;
}
