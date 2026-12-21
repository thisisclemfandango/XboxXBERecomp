#pragma once
#include <cstdint>

namespace audio_diag {

inline constexpr int64_t kLongMs = 100;

inline bool LongMs(int64_t elapsed_ms) { return elapsed_ms >= kLongMs; }

inline bool LongStallUs(uint32_t microseconds) { return microseconds >= uint32_t(kLongMs) * 1000u; }

}  // namespace audio_diag
