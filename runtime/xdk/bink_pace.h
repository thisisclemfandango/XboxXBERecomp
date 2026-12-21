#pragma once
#include <cstdint>

namespace bink {

// BINK.Frames is at +8 and BINK.FrameNum is at +0xC. A catch-up caller leaves the target frame in edi.
inline bool GateDoFrameOnWait(uint32_t frame, uint32_t frames, uint32_t target, bool again_this_present) {
    if (again_this_present) return false;
    if (frames && target <= frames && target > frame + 1) return false;
    return true;
}

}  // namespace bink

void BinkNotePresent();
