#include <cstdio>

#include "xdk/dsound_stream.h"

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
    const uint32_t playing = dsound_stream::Status(3, 5, true, false);
    Expect((playing & 0x10000u) != 0, "an active stream reports the playing bit XACT tests");
    Expect((playing & 1u) != 0, "an active stream with room still accepts a packet");
    Expect(playing == 0x10001u, "playing status is accept plus the playing bit");

    const uint32_t full = dsound_stream::Status(5, 5, true, false);
    Expect(full == 0x10000u, "a full playing stream keeps the playing bit and clears accept");

    const uint32_t idle = dsound_stream::Status(0, 5, false, false);
    Expect(idle == 1u, "a quiet stream accepts a packet and is not playing");

    const uint32_t paused = dsound_stream::Status(2, 5, true, true);
    Expect((paused & 0x10000u) == 0, "a paused stream is not playing");
    Expect((paused & 1u) != 0, "a paused stream with room still accepts a packet");
    return g_fails ? 1 : 0;
}
