#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "gpu/backend_common.h"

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

struct QuadVertex {
    float x, y, z, rhw;
    float u, v, s, t;
};

gpu::Assembled MakeQuad(std::vector<QuadVertex>& verts, float x0, float y0, float x1, float y1, float u0, float v0,
                        float u1, float v1) {
    verts = {
        {x0, y0, 0, 1, u0, v0, 0, 1},
        {x1, y0, 0, 1, u1, v0, 0, 1},
        {x1, y1, 0, 1, u1, v1, 0, 1},
        {x0, y1, 0, 1, u0, v1, 0, 1},
    };
    gpu::Assembled a;
    a.vertex_count = 4;
    a.pretransformed = true;
    a.regs = uint16_t((1u << 0) | (1u << 9));
    a.buffer_count = 1;
    a.buffers[0] = {reinterpret_cast<const uint8_t*>(verts.data()), uint32_t(verts.size() * sizeof(QuadVertex)),
                    uint32_t(sizeof(QuadVertex))};
    a.elements[0] = {DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0};
    a.elements[9] = {DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16};
    return a;
}

gpu::TargetBase Target(uint32_t w, uint32_t h) {
    gpu::TargetBase t;
    t.gw = w;
    t.gh = h;
    t.w = w;
    t.h = h;
    return t;
}

}  // namespace

int main() {
    gpu::State s;
    s.textures[0] = 0x1000;
    constexpr uint32_t kGuestW = 640;

    std::vector<QuadVertex> copy_verts;
    gpu::Assembled copy = MakeQuad(copy_verts, -0.5f, -0.5f, 639.5f, 479.5f, 0.0f, 0.0f, 0.625f, 0.9375f);
    gpu::TargetBase pot = Target(1024, 512);
    gpu::TargetBase back = Target(640, 480);
    float one_to_one = gpu::TapBox(s, 0, pot, back, kGuestW, copy, false);
    Expect(one_to_one == 0, "1:1 1024x512 UV 0..0.625,0..0.9375 onto 640x480 skips the shrink box");

    gpu::State decl = s;
    decl.vs_handle |= 1;
    decl.vs = std::make_shared<gpu::VertexShader>();
    decl.vs->pretransformed = true;
    float decl_copy = gpu::TapBox(decl, 0, pot, back, kGuestW, copy, false);
    Expect(decl_copy == 0,
           "declaration-only Begin/End 1:1 1024x512 UV 0..0.625,0..0.9375 onto 640x480 skips the shrink box");

    gpu::State prog = s;
    prog.vs_handle |= 1;
    prog.vs = std::make_shared<gpu::VertexShader>();
    prog.vs->program = {0, 0, 0, 1};
    float prog_copy = gpu::TapBox(prog, 0, pot, back, kGuestW, copy, false);
    Expect(prog_copy > 0, "programmable vertex shader falls back to allocation compare");

    std::vector<QuadVertex> full_verts;
    gpu::Assembled full = MakeQuad(full_verts, -0.5f, -0.5f, 319.5f, 239.5f, 0.0f, 0.0f, 1.0f, 1.0f);
    gpu::TargetBase src640 = Target(640, 480);
    gpu::TargetBase dst320 = Target(320, 240);
    float shrink = gpu::TapBox(s, 0, src640, dst320, kGuestW, full, false);
    Expect(shrink > 0, "full 640x480 shrunk to 320x240 keeps the shrink box");

    std::vector<QuadVertex> sub_verts;
    gpu::Assembled sub = MakeQuad(sub_verts, -0.5f, -0.5f, 319.5f, 239.5f, 0.0f, 0.0f, 0.625f, 0.9375f);
    float sub_shrink = gpu::TapBox(s, 0, pot, dst320, kGuestW, sub, false);
    Expect(sub_shrink == shrink, "1024x512 sub-rect shrunk to 320x240 keeps the shrink box");

    gpu::TargetBase glow = Target(320, 240);
    gpu::State blur = s;
    blur.textures[1] = blur.textures[0];
    std::vector<QuadVertex> blur_verts;
    gpu::Assembled blur_quad = MakeQuad(blur_verts, -0.5f, -0.5f, 319.5f, 239.5f, 0.0f, 0.0f, 1.0f, 1.0f);
    float blur_box = gpu::TapBox(blur, 0, glow, glow, kGuestW, blur_quad, false);
    Expect(blur_box > 0 && blur_box != shrink, "same-size multi-stage blur pass stays a blur box");

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
