// A voice sent to an output buffer keeps the subwoofer and the sends, and loses the speakers.
#include <cstdio>

#include "xdk/dsound_route.h"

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
    // Playtest 4, gameplay at 88.790: mask 00000408 is bin 3 and bin 10.
    Expect(dsound_route::SourceKeepsBin(3), "routed voice keeps the subwoofer");
    Expect(dsound_route::SourceKeepsBin(10), "routed voice keeps the I3DL2 send");
    Expect(dsound_route::SourceKeepsBin(11), "routed voice keeps an effect send");
    Expect(!dsound_route::SourceKeepsBin(0), "routed voice drops front left");
    Expect(!dsound_route::SourceKeepsBin(1), "routed voice drops front right");
    Expect(!dsound_route::SourceKeepsBin(2), "routed voice drops centre");
    Expect(!dsound_route::SourceKeepsBin(4), "routed voice drops back left");
    Expect(!dsound_route::SourceKeepsBin(5), "routed voice drops back right");
    Expect(!dsound_route::SourceKeepsBin(6), "routed voice drops crosstalk");
    Expect(dsound_route::kMixin == 0x2000, "mix-in buffers use DSBCAPS_MIXIN");
    return g_fails ? 1 : 0;
}
