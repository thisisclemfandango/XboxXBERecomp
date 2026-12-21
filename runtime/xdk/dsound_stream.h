#pragma once
#include <cstdint>

namespace dsound_stream {

// Bit 0 is room for another packet. Bit 0x10000 is the playing bit XACT IsPlaying tests.
inline uint32_t Status(uint32_t queued, uint32_t max_packets, bool active, bool paused) {
    uint32_t status = queued < max_packets ? 1u : 0u;
    if (active && !paused) status |= 0x10000u;
    return status;
}

}  // namespace dsound_stream
