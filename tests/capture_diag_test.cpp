// F3 capture decode and draw-field formatting.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "gpu/capture_diag.h"

using namespace gpu;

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

bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

std::string ReadAll(FILE* f) {
    std::fflush(f);
    std::rewind(f);
    std::string s;
    char buf[256];
    while (size_t n = std::fread(buf, 1, sizeof(buf), f)) s.append(buf, n);
    return s;
}

void FillNativeFloat3(Assembled& a, std::vector<uint8_t>& bytes, uint32_t count, uint32_t decode) {
    a = {};
    a.regs = 1;  // v0
    a.vertex_count = count;
    a.draw_count = count;
    a.decode = uint64_t(decode);
    a.elements[0] = {6, 0, 0};  // R32G32B32_FLOAT
    bytes.resize(size_t(count) * 12);
    for (uint32_t i = 0; i < count; i++) {
        float p[3] = {float(i) + 0.25f, float(i) + 1.5f, float(i) + 2.75f};
        std::memcpy(bytes.data() + i * 12, p, 12);
    }
    a.buffers[0] = {bytes.data(), uint32_t(bytes.size()), 12};
    a.buffer_count = 1;
}

void TestNativeUnindexedFloat3() {
    Assembled a;
    std::vector<uint8_t> bytes;
    FillNativeFloat3(a, bytes, 6, kDecodeW1);
    float out[4][16][4];
    uint32_t n = DecodeCaptureVertices(a, out);
    Expect(n == 4, "native unindexed yields four capture vertices");
    bool ok = n == 4;
    for (uint32_t i = 0; i < n && ok; i++) {
        ok = Near(out[i][0][0], float(i) + 0.25f) && Near(out[i][0][1], float(i) + 1.5f) &&
             Near(out[i][0][2], float(i) + 2.75f) && Near(out[i][0][3], 1.0f);
    }
    Expect(ok, "native unindexed R32G32B32_FLOAT positions decode with w=1");
}

void TestNativeIndexed16BaseVertex() {
    constexpr uint32_t kFirst = 4;
    constexpr uint32_t kCount = 8;
    std::vector<uint8_t> bytes(size_t(kCount) * 12);
    for (uint32_t i = 0; i < kCount; i++) {
        float p[3] = {float(10 + i), float(20 + i), float(30 + i)};
        std::memcpy(bytes.data() + i * 12, p, 12);
    }
    uint16_t indices[4] = {6, 4, 7, 5};
    Assembled a{};
    a.regs = 1;
    a.vertex_count = kCount - kFirst;
    a.decode = 0;
    a.elements[0] = {6, 0, 0};
    a.buffers[0] = {bytes.data() + kFirst * 12, (kCount - kFirst) * 12, 12};
    a.buffer_count = 1;
    a.index_src = indices;
    a.index16 = true;
    a.index_count = 4;
    a.base_vertex = -int32_t(kFirst);

    float out[4][16][4];
    uint32_t n = DecodeCaptureVertices(a, out);
    Expect(n == 4, "native indexed 16-bit yields four capture vertices");
    // draw order 6,4,7,5 with base_vertex -4 reads sliced slots 2,0,3,1, not 0..3
    const uint32_t want[4] = {6, 4, 7, 5};
    bool ok = n == 4;
    for (uint32_t i = 0; i < n && ok; i++) {
        uint32_t src = want[i];
        ok = Near(out[i][0][0], float(10 + src)) && Near(out[i][0][1], float(20 + src)) &&
             Near(out[i][0][2], float(30 + src)) && Near(out[i][0][3], 1.0f);
    }
    Expect(ok, "native indexed 16-bit base_vertex reads indexed vertices, not slots 0..3");
}

void TestConvertedPackedFollowsIndices() {
    Assembled a{};
    a.regs = 0b1001;  // v0 and v3
    a.vertex_count = 4;
    // packed as v0 then v3, four vertices
    a.vertices.resize(4 * 2 * 4);
    for (uint32_t v = 0; v < 4; v++) {
        float* p0 = &a.vertices[(v * 2 + 0) * 4];
        float* p3 = &a.vertices[(v * 2 + 1) * 4];
        p0[0] = float(v);
        p0[1] = float(v) + 0.5f;
        p0[2] = float(v) + 1.0f;
        p0[3] = 1;
        p3[0] = 0.1f * float(v);
        p3[1] = 0.2f * float(v);
        p3[2] = 0.3f * float(v);
        p3[3] = 0.4f * float(v);
    }
    a.indices = {2, 0, 3, 1};
    a.index_src = a.indices.data();
    a.index16 = false;
    a.index_count = 4;
    a.base_vertex = 0;

    float out[4][16][4];
    uint32_t n = DecodeCaptureVertices(a, out);
    Expect(n == 4, "converted packed draw yields four capture vertices");
    const uint32_t want[4] = {2, 0, 3, 1};
    bool ok = n == 4;
    for (uint32_t i = 0; i < n && ok; i++) {
        uint32_t v = want[i];
        ok = Near(out[i][0][0], float(v)) && Near(out[i][0][1], float(v) + 0.5f) &&
             Near(out[i][3][0], 0.1f * float(v)) && Near(out[i][3][3], 0.4f * float(v));
    }
    Expect(ok, "converted packed float4 vertices follow indices");
}

void TestBgraUnorm() {
    uint8_t px[4] = {10, 20, 30, 40};  // B G R A
    Assembled a{};
    a.regs = 1u << 3;
    a.vertex_count = 1;
    a.draw_count = 1;
    a.elements[3] = {87, 0, 0};  // B8G8R8A8_UNORM
    a.buffers[0] = {px, 4, 4};
    a.buffer_count = 1;

    float out[4][16][4];
    uint32_t n = DecodeCaptureVertices(a, out);
    Expect(n == 1, "BGRA unorm yields one capture vertex");
    bool ok = n == 1 && Near(out[0][3][0], 30 / 255.0f) && Near(out[0][3][1], 20 / 255.0f) &&
              Near(out[0][3][2], 10 / 255.0f) && Near(out[0][3][3], 40 / 255.0f);
    Expect(ok, "B8G8R8A8_UNORM bytes BGRA become RGBA floats");
}

void TestWriteCaptureFieldsAndInputs() {
    Assembled a;
    std::vector<uint8_t> bytes;
    FillNativeFloat3(a, bytes, 4, kDecodeNone);
    State s{};
    s.simple[kMBlendColor >> 2] = 0xA1B2C3D4;
    s.simple[kMAlphaTestEnable >> 2] = 1;
    s.simple[kMAlphaFunc >> 2] = 0x204;
    s.simple[kMAlphaRef >> 2] = 0x80;
    s.rs[kRsCullMode] = 0x900;
    s.rs[kRsStencilEnable] = 1;
    s.simple[kMStencilFunc >> 2] = 0x203;
    s.simple[kMStencilRef >> 2] = 0x12;
    s.tss[0][kTssAddressU] = 1;
    s.tss[0][kTssAddressV] = 3;
    s.simple[kMCountEnable >> 2] = 1;
    s.vsc[58] = {0, 0, 0, 0};
    s.vsc[59] = {1.5f, 2.5f, 3.5f, 4.5f};

    FILE* f = std::tmpfile();
    Expect(f != nullptr, "tmpfile for capture formatting");
    if (!f) return;
    WriteCaptureDrawFields(f, s, 0x0123456789ABCDEFull);
    WriteCaptureDrawInputs(f, s, a);
    std::string text = ReadAll(f);
    std::fclose(f);

    Expect(text.find("vsh 0123456789ABCDEF") != std::string::npos, "fields emit vsh");
    Expect(text.find("blendc A1B2C3D4") != std::string::npos, "fields emit blendc");
    Expect(text.find("atest 1 204 80") != std::string::npos, "fields emit atest");
    Expect(text.find("\n     verts") != std::string::npos, "inputs emit verts");
    int verts = 0;
    for (size_t p = 0; (p = text.find("[r0 ", p)) != std::string::npos; p += 4) verts++;
    Expect(verts == 4, "inputs emit four verts");
    Expect(text.find("\n     c-38 0 0 0 0") != std::string::npos, "inputs emit c-38 zeros");
    Expect(text.find("\n     c-37 1.5 2.5 3.5 4.5") != std::string::npos, "inputs emit c-37");
    Expect(text.find("cullraw 900") != std::string::npos, "fields emit raw cull mode");
    Expect(text.find("sten 1 203 12") != std::string::npos, "fields emit stencil enable, func, and ref");
    Expect(text.find("addr 1 3") != std::string::npos, "fields emit stage 0 address modes");
    Expect(text.find("cnt 1") != std::string::npos, "fields emit visibility count enable");
}

void TestCaptureDiff() {
    std::vector<uint8_t> before(2 * 2 * 4, 0);
    std::vector<uint8_t> after = before;
    after[(1 * 2 + 1) * 4 + 2] = 40;
    CaptureDiff d = DiffCapturePixels(before, after, 2, 2);
    Expect(d.changed == 1 && d.pixels == 4, "diff counts the changed pixel");
    Expect(d.x0 == 1 && d.y0 == 1 && d.x1 == 1 && d.y1 == 1, "diff bbox is the changed pixel");
    Expect(d.mean_abs > 13.0 && d.mean_abs < 14.0, "diff mean is the changed pixel's RGB delta");

    FILE* f = std::tmpfile();
    Expect(f != nullptr, "tmpfile for capture diff");
    if (!f) return;
    WriteCaptureDiff(f, 95, d);
    std::string text = ReadAll(f);
    std::fclose(f);
    Expect(text.find("pix 0095 changed 1/4 bbox (1,1)-(1,1)") != std::string::npos, "diff line names the draw and bbox");

    CaptureDiff same = DiffCapturePixels(before, before, 2, 2);
    Expect(same.changed == 0, "identical frames change no pixels");
}

}  // namespace

int main() {
    TestNativeUnindexedFloat3();
    TestNativeIndexed16BaseVertex();
    TestConvertedPackedFollowsIndices();
    TestBgraUnorm();
    TestWriteCaptureFieldsAndInputs();
    TestCaptureDiff();
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
