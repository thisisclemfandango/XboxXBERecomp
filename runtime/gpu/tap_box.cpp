#include "gpu/backend_common.h"

namespace gpu {

namespace {

constexpr float kShrinkBox = 3.0f;  // keeps the console glow chain's width and brightness
constexpr float kBlurBox = 1.0f;    // a blur's taps are a console texel apart, their boxes meet

}  // namespace

// Upscaled, plain taps skip the host texels between them and small lights come out as several copies
float TapBox(const State& s, int stage, const TargetBase& t, const TargetBase& rt, uint32_t guest_w,
             const Assembled&) {
    if (t.gw > rt.gw || t.gh > rt.gh) return kShrinkBox;
    bool same_size = t.gw == rt.gw && t.gh == rt.gh;
    if (!same_size || t.gw >= guest_w) return 0;
    // a blur reads its source through several stages, a copy through one
    for (int i = 0; i < 4; i++) {
        if (i != stage && s.textures[size_t(i)] == s.textures[size_t(stage)]) return kBlurBox;
    }
    return 0;
}

}  // namespace gpu
