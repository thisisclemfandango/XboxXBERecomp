// Immediate-mode XYZRHW: FVF 0x104 / 0x144 packing, shader bind, and screen-space attributes.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "gpu/vertex.h"
#include "xdk/immediate.h"

namespace kernel {
uint8_t* g_base = nullptr;
}

namespace gpu {
uint64_t Hash(const void*, size_t, uint64_t h) { return h; }
}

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

uint32_t Bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

void Write(float* attr, uint32_t method, float value, float*& slot, bool& last) {
    Expect(d3d::WriteImmediateAttribute(attr, method, Bits(value), slot, last), "vertex data method accepted");
}

// mask of FVF 0x104: position and texcoord 0. 0x144 adds diffuse.
constexpr uint32_t kMask104 = (1u << 0) | (1u << 9);
constexpr uint32_t kMask144 = (1u << 0) | (1u << 3) | (1u << 9);

void TestFvfStrides() {
    gpu::VertexShader fvf104, fvf144;
    gpu::FvfInputs(0x104, fvf104);
    gpu::FvfInputs(0x144, fvf144);
    Expect(fvf104.stream_stride[0] == 24, "FVF 0x104 vertex buffer stride is 24");
    Expect(fvf104.inputs[0].type == 0x42, "FVF 0x104 position is FLOAT4 XYZRHW");
    Expect(fvf104.inputs[9].type == 0x22, "FVF 0x104 texcoord 0 is FLOAT2");
    Expect(fvf144.stream_stride[0] == 28, "FVF 0x144 vertex buffer stride is 28");
    Expect(fvf144.inputs[3].type == 0x40, "FVF 0x144 diffuse is D3DCOLOR");
    Expect(gpu::Pretransformed(gpu::State{.vs_handle = 0x104}), "FVF 0x104 vertex buffer is pretransformed");
    Expect(gpu::Pretransformed(gpu::State{.vs_handle = 0x144}), "FVF 0x144 vertex buffer is pretransformed");
    Expect(!gpu::Pretransformed(gpu::State{.vs_handle = 0x102}), "FVF 0x102 XYZ is not pretransformed");
}

void TestImmediateLayout() {
    gpu::VertexShader vs104, vs144;
    d3d::MakeImmediateLayout(vs104, kMask104);
    d3d::MakeImmediateLayout(vs144, kMask144);
    Expect(d3d::ImmediateStride(kMask104) == 32, "immediate 0x104 packs two FLOAT4 slots");
    Expect(vs104.stream_stride[0] == 32, "immediate 0x104 layout stride is 32");
    Expect(vs104.inputs[0].type == 0x42 && vs104.inputs[0].offset == 0, "immediate 0x104 position at offset 0");
    Expect(vs104.inputs[9].type == 0x42 && vs104.inputs[9].offset == 16, "immediate 0x104 texcoord at offset 16");
    Expect(d3d::ImmediateStride(kMask144) == 48, "immediate 0x144 packs three FLOAT4 slots");
    Expect(vs144.stream_stride[0] == 48, "immediate 0x144 layout stride is 48");
    Expect(vs144.inputs[3].offset == 16, "immediate 0x144 diffuse follows position");
    Expect(vs144.inputs[9].offset == 32, "immediate 0x144 texcoord follows diffuse");
}

void BindImmediate(gpu::State& s, uint32_t fvf, uint32_t mask) {
    auto vs = std::make_shared<gpu::VertexShader>();
    d3d::MakeImmediateLayout(*vs, mask);
    s.vs = vs;
    s.vs_handle = fvf | 1;
}

void TestImmediatePretransformedHandle() {
    gpu::State vb104;
    vb104.vs_handle = 0x104;
    Expect(gpu::Pretransformed(vb104), "draw 0093 FVF 0x104 vertex buffer stays pretransformed");

    gpu::State im104, im144, im102;
    BindImmediate(im104, 0x104, kMask104);
    BindImmediate(im144, 0x144, kMask144);
    BindImmediate(im102, 0x102, kMask104);
    Expect(gpu::Pretransformed(im104), "immediate FVF 0x104 stays pretransformed after the declaration bind");
    Expect(gpu::Pretransformed(im144), "immediate FVF 0x144 stays pretransformed after the declaration bind");
    Expect(!gpu::Pretransformed(im102), "immediate FVF 0x102 stays untransformed after the declaration bind");
}

void CommitIfPosition(float* attr, float* slot, bool last, uint32_t& mask, std::vector<float>& verts) {
    mask |= 1u << (slot - attr) / 4;
    if (slot == attr && last) verts.insert(verts.end(), attr, attr + 64);
}

void TestScreenSpaceAttributes() {
    float attr[64];
    for (float& v : attr) v = 0;
    attr[3] = 1;
    uint32_t mask = 0;
    std::vector<float> verts;
    float* slot = nullptr;
    bool last = false;

    // Immediate vertices commit on the last position component, so texcoords are written first.
    Write(attr, 0x1A90, 0.0f, slot, last);  // texcoord 0 u, slot 9
    CommitIfPosition(attr, slot, last, mask, verts);
    Write(attr, 0x1A94, 0.0f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);
    Write(attr, 0x1518, -0.5f, slot, last);
    Write(attr, 0x151C, -0.5f, slot, last);
    Write(attr, 0x1520, 0.0f, slot, last);
    Write(attr, 0x1524, 1.0f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);

    Write(attr, 0x1A90, 1.0f, slot, last);
    Write(attr, 0x1A94, 1.0f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);
    Write(attr, 0x1518, 639.5f, slot, last);
    Write(attr, 0x151C, 479.5f, slot, last);
    Write(attr, 0x1520, 0.5f, slot, last);
    Write(attr, 0x1524, 2.0f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);

    Expect(verts.size() == 128, "two immediate 0x104 vertices collected");
    Expect(mask == kMask104, "0x104 writes position and texcoord 0");

    std::vector<float> packed;
    d3d::PackImmediateVertices(verts.data(), 2, mask, packed);
    Expect(packed.size() == 16, "two 0x104 vertices pack to 16 floats");
    Expect(packed[0] == -0.5f && packed[1] == -0.5f && packed[2] == 0.0f && packed[3] == 1.0f,
           "first 0x104 position keeps x y z rhw");
    Expect(packed[4] == 0.0f && packed[5] == 0.0f, "first 0x104 texcoord packed after position");
    Expect(packed[8] == 639.5f && packed[9] == 479.5f && packed[10] == 0.5f && packed[11] == 2.0f,
           "second 0x104 position keeps screen x y and rhw");
    Expect(packed[12] == 1.0f && packed[13] == 1.0f, "second 0x104 texcoord packed after position");

    // 2D and 3D position variants fill z = 0 / rhw = 1 without dropping XYZRHW components
    for (float& v : attr) v = 0;
    verts.clear();
    mask = 0;
    Write(attr, 0x1880, 10.0f, slot, last);
    Write(attr, 0x1884, 20.0f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);
    Expect(verts.size() == 64, "2D position commits a vertex");
    Expect(verts[0] == 10.0f && verts[1] == 20.0f && verts[2] == 0.0f && verts[3] == 1.0f,
           "2D XYZRHW position is x y 0 1");

    verts.clear();
    mask = 0;
    Write(attr, 0x1500, 11.0f, slot, last);
    Write(attr, 0x1504, 22.0f, slot, last);
    Write(attr, 0x1508, 0.25f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);
    Expect(verts[0] == 11.0f && verts[1] == 22.0f && verts[2] == 0.25f && verts[3] == 1.0f,
           "3D XYZRHW position keeps z and sets rhw to 1");

    // 0x144: diffuse between position and texcoord, colour bytes unpacked
    for (float& v : attr) v = 0;
    verts.clear();
    mask = 0;
    float* colour_slot = nullptr;
    bool colour_last = false;
    Expect(d3d::WriteImmediateAttribute(attr, 0x1940 + 3 * 4, 0xFF336699, colour_slot, colour_last),
           "diffuse byte method accepted");
    CommitIfPosition(attr, colour_slot, colour_last, mask, verts);
    Write(attr, 0x1A90, 0.25f, slot, last);
    Write(attr, 0x1A94, 0.75f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);
    Write(attr, 0x1518, 4.0f, slot, last);
    Write(attr, 0x151C, 5.0f, slot, last);
    Write(attr, 0x1520, 0.0f, slot, last);
    Write(attr, 0x1524, 1.0f, slot, last);
    CommitIfPosition(attr, slot, last, mask, verts);
    Expect(mask == kMask144, "0x144 writes position, diffuse, and texcoord 0");
    packed.clear();
    d3d::PackImmediateVertices(verts.data(), 1, mask, packed);
    Expect(packed.size() == 12, "one 0x144 vertex packs to 12 floats");
    Expect(packed[0] == 4.0f && packed[1] == 5.0f && packed[3] == 1.0f, "0x144 position keeps XYZRHW");
    Expect(packed[4] == 0x99 / 255.0f && packed[5] == 0x66 / 255.0f && packed[6] == 0x33 / 255.0f && packed[7] == 1.0f,
           "0x144 diffuse unpacks BGRA bytes");
    Expect(packed[8] == 0.25f && packed[9] == 0.75f, "0x144 texcoord packed after diffuse");
}

}  // namespace

int main() {
    TestFvfStrides();
    TestImmediateLayout();
    TestImmediatePretransformedHandle();
    TestScreenSpaceAttributes();
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
