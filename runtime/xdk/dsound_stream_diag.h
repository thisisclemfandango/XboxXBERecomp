#pragma once
#include <cstdint>

namespace dsound_stream_diag {

inline bool Take(int& left) {
    if (left <= 0) return false;
    left--;
    return true;
}

inline bool LogEvent(bool diag, int& left) { return diag || Take(left); }

inline bool Starved(bool active, bool ending, bool packets_empty) {
    return active && !ending && packets_empty;
}

inline bool LogUnderrun(uint32_t count) { return count <= 8 || count % 256 == 0; }

}  // namespace dsound_stream_diag
