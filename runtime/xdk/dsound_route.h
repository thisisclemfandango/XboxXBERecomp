#pragma once
#include <cstdint>

// SetOutputBuffer sends a voice's dry sound to another buffer. On the console that buffer takes the
// place of the voice's speaker and crosstalk bins. The subwoofer and the effect sends stay on the voice.
namespace dsound_route {

constexpr uint32_t kMixin = 0x2000;  // DSBCAPS_MIXIN
constexpr uint32_t kSub = 3;

inline bool SourceKeepsBin(uint32_t bin) { return bin == kSub || bin >= 10; }

}  // namespace dsound_route
