#include "gpu/backend_common.h"

#include <cstring>

namespace gpu {

namespace {

constexpr float kShrinkBox = 3.0f;  // keeps the console glow chain's width and brightness
constexpr float kBlurBox = 1.0f;    // a blur's taps are a console texel apart, their boxes meet

bool ReadUv(const Assembled& a, int reg, uint32_t v, float uv[2]) {
    const VertexElement& e = a.elements[size_t(reg)];
    if (e.buffer >= a.buffer_count) return false;
    const VertexBuffer& vb = a.buffers[e.buffer];
    if (!vb.src || !vb.stride) return false;
    uint64_t at = uint64_t(v) * vb.stride + e.offset;
    if (at + 8 > vb.bytes) return false;
    switch (e.format) {
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R32G32B32_FLOAT:
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
            std::memcpy(uv, vb.src + at, 8);
            return true;
        default:
            return false;
    }
}

bool StageUvSpan(const State& s, int stage, const Assembled& a, float& du, float& dv) {
    if ((s.vs_handle & 1) && s.vs && !s.vs->program.empty()) return false;
    if (!a.pretransformed) {
        uint32_t tci = s.tss[size_t(stage)][kTssTexCoordIndex];
        uint32_t ttf = s.tss[size_t(stage)][kTssTextureTransformFlags];
        if ((tci >> 16) & 7) return false;
        if (ttf & 7) return false;
    }
    uint32_t set = s.tss[size_t(stage)][kTssTexCoordIndex] & 3;
    int reg = 9 + int(set);
    if (!(a.regs >> reg & 1) || !a.vertex_count) return false;
    float uv[2];
    if (!ReadUv(a, reg, 0, uv)) return false;
    float umin = uv[0], umax = uv[0], vmin = uv[1], vmax = uv[1];
    for (uint32_t v = 1; v < a.vertex_count; v++) {
        if (!ReadUv(a, reg, v, uv)) return false;
        umin = std::min(umin, uv[0]);
        umax = std::max(umax, uv[0]);
        vmin = std::min(vmin, uv[1]);
        vmax = std::max(vmax, uv[1]);
    }
    du = umax - umin;
    dv = vmax - vmin;
    return true;
}

}  // namespace

float TapBox(const State& s, int stage, const TargetBase& t, const TargetBase& rt, uint32_t guest_w,
             const Assembled& a, bool linear) {
    float du = 0, dv = 0;
    bool shrink;
    if (StageUvSpan(s, stage, a, du, dv)) {
        float sampled_w = linear ? du : du * float(t.gw);
        float sampled_h = linear ? dv : dv * float(t.gh);
        shrink = sampled_w > float(rt.gw) + kTapsSlack || sampled_h > float(rt.gh) + kTapsSlack;
    } else {
        shrink = t.gw > rt.gw || t.gh > rt.gh;
    }
    if (shrink) return kShrinkBox;
    bool same_size = t.gw == rt.gw && t.gh == rt.gh;
    if (!same_size || t.gw >= guest_w) return 0;
    for (int i = 0; i < 4; i++) {
        if (i != stage && s.textures[size_t(i)] == s.textures[size_t(stage)]) return kBlurBox;
    }
    return 0;
}

}  // namespace gpu
