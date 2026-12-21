#include "gpu/capture_diag.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace gpu {

namespace {

// DXGI_FORMAT values HostFormat writes into Assembled::elements; no Windows headers here
constexpr uint8_t kFmtR32G32B32A32Float = 2;
constexpr uint8_t kFmtR32G32B32Float = 6;
constexpr uint8_t kFmtR16G16B16A16Snorm = 13;
constexpr uint8_t kFmtR16G16B16A16Sint = 14;
constexpr uint8_t kFmtR32G32Float = 16;
constexpr uint8_t kFmtR8G8B8A8Unorm = 28;
constexpr uint8_t kFmtR16G16Snorm = 37;
constexpr uint8_t kFmtR16G16Sint = 38;
constexpr uint8_t kFmtR32Float = 41;
constexpr uint8_t kFmtR32Uint = 42;
constexpr uint8_t kFmtR8G8Unorm = 49;
constexpr uint8_t kFmtR16Snorm = 58;
constexpr uint8_t kFmtR16Sint = 59;
constexpr uint8_t kFmtR8Unorm = 61;
constexpr uint8_t kFmtB8G8R8A8Unorm = 87;

constexpr int kCaptureVerts = 4;
constexpr int kCMinus38 = 58;  // hardware order: s.vsc[58] is c-38
constexpr int kCMinus37 = 59;

uint32_t FormatBytes(uint8_t format) {
    switch (format) {
        case kFmtR32G32B32A32Float: return 16;
        case kFmtR32G32B32Float: return 12;
        case kFmtR16G16B16A16Snorm:
        case kFmtR16G16B16A16Sint: return 8;
        case kFmtR32G32Float: return 8;
        case kFmtR8G8B8A8Unorm:
        case kFmtB8G8R8A8Unorm: return 4;
        case kFmtR16G16Snorm:
        case kFmtR16G16Sint: return 4;
        case kFmtR32Float:
        case kFmtR32Uint: return 4;
        case kFmtR8G8Unorm: return 2;
        case kFmtR16Snorm:
        case kFmtR16Sint: return 2;
        case kFmtR8Unorm: return 1;
        default: return 0;
    }
}

float Snorm16(int16_t s) { return std::max(s / 32767.0f, -1.0f); }

int PopRegs(uint16_t regs) {
    int n = 0;
    for (int r = 0; r < 16; r++) n += (regs >> r) & 1;
    return n;
}

void UnpackNp3(uint32_t v, float* o) {
    int32_t x = int32_t(v << 21) >> 21;
    int32_t y = int32_t(v << 10) >> 21;
    int32_t z = int32_t(v) >> 22;
    o[0] = std::max(x / 1023.0f, -1.0f);
    o[1] = std::max(y / 1023.0f, -1.0f);
    o[2] = std::max(z / 511.0f, -1.0f);
    o[3] = 1;
}

void ApplyDecode(uint32_t decode, float* o, uint32_t packed) {
    switch (decode) {
        case kDecodeW1:
            o[3] = 1;
            break;
        case kDecodeInt:
            o[0] = float(int32_t(o[0]));
            o[1] = float(int32_t(o[1]));
            o[2] = float(int32_t(o[2]));
            o[3] = float(int32_t(o[3]));
            break;
        case kDecodeIntW1:
            o[0] = float(int32_t(o[0]));
            o[1] = float(int32_t(o[1]));
            o[2] = float(int32_t(o[2]));
            o[3] = 1;
            break;
        case kDecodePacked:
            UnpackNp3(packed, o);
            break;
        case kDecodeFloat2H:
            o[3] = o[2];
            o[2] = 0;
            break;
        default:
            break;
    }
}

// DXGI read into float4, missing components stay {0,0,0,1}
bool ReadDxgi(uint8_t format, const uint8_t* p, float* o, uint32_t& packed) {
    o[0] = 0;
    o[1] = 0;
    o[2] = 0;
    o[3] = 1;
    packed = 0;
    switch (format) {
        case kFmtR32G32B32A32Float:
            std::memcpy(o, p, 16);
            return true;
        case kFmtR32G32B32Float:
            std::memcpy(o, p, 12);
            return true;
        case kFmtR32G32Float:
            std::memcpy(o, p, 8);
            return true;
        case kFmtR32Float:
            std::memcpy(o, p, 4);
            return true;
        case kFmtR32Uint: {
            uint32_t v;
            std::memcpy(&v, p, 4);
            packed = v;
            o[0] = float(v);
            return true;
        }
        case kFmtR16G16B16A16Snorm: {
            int16_t s[4];
            std::memcpy(s, p, 8);
            for (int i = 0; i < 4; i++) o[i] = Snorm16(s[i]);
            return true;
        }
        case kFmtR16G16Snorm: {
            int16_t s[2];
            std::memcpy(s, p, 4);
            o[0] = Snorm16(s[0]);
            o[1] = Snorm16(s[1]);
            return true;
        }
        case kFmtR16Snorm: {
            int16_t s;
            std::memcpy(&s, p, 2);
            o[0] = Snorm16(s);
            return true;
        }
        case kFmtR16G16B16A16Sint: {
            int16_t s[4];
            std::memcpy(s, p, 8);
            for (int i = 0; i < 4; i++) o[i] = float(s[i]);
            return true;
        }
        case kFmtR16G16Sint: {
            int16_t s[2];
            std::memcpy(s, p, 4);
            o[0] = float(s[0]);
            o[1] = float(s[1]);
            return true;
        }
        case kFmtR16Sint: {
            int16_t s;
            std::memcpy(&s, p, 2);
            o[0] = float(s);
            return true;
        }
        case kFmtR8G8B8A8Unorm:
            o[0] = p[0] / 255.0f;
            o[1] = p[1] / 255.0f;
            o[2] = p[2] / 255.0f;
            o[3] = p[3] / 255.0f;
            return true;
        case kFmtB8G8R8A8Unorm:  // bytes B G R A, same as Convert case 0
            o[0] = p[2] / 255.0f;
            o[1] = p[1] / 255.0f;
            o[2] = p[0] / 255.0f;
            o[3] = p[3] / 255.0f;
            return true;
        case kFmtR8G8Unorm:
            o[0] = p[0] / 255.0f;
            o[1] = p[1] / 255.0f;
            return true;
        case kFmtR8Unorm:
            o[0] = p[0] / 255.0f;
            return true;
        default:
            return false;
    }
}

bool DrawIndex(const Assembled& a, uint32_t i, int32_t& index) {
    if (a.index_src) {
        if (i >= a.index_count) return false;
        const auto* bytes = static_cast<const uint8_t*>(a.index_src);
        if (a.index16) {
            uint16_t v;
            std::memcpy(&v, bytes + i * 2, 2);
            index = int32_t(v) + a.base_vertex;
        } else {
            uint32_t v;
            std::memcpy(&v, bytes + i * 4, 4);
            index = int32_t(v);
        }
        return index >= 0;
    }
    if (i >= a.draw_count) return false;
    index = int32_t(i);
    return true;
}

bool ReadConverted(const Assembled& a, int32_t index, float out[16][4]) {
    int n = PopRegs(a.regs);
    if (n <= 0 || index < 0) return false;
    uint32_t v = uint32_t(index);
    if (a.vertex_count && v >= a.vertex_count) return false;
    if (a.vertices.size() < (size_t(v) + 1) * size_t(n) * 4) return false;
    int k = 0;
    for (int r = 0; r < 16; r++) {
        if (!((a.regs >> r) & 1)) continue;
        float c[4];
        std::memcpy(c, &a.vertices[(size_t(v) * size_t(n) + size_t(k)) * 4], 16);
        uint32_t packed = 0;
        ApplyDecode(uint32_t(a.decode >> (r * 4)) & 15, c, packed);
        std::memcpy(out[r], c, 16);
        k++;
    }
    return true;
}

bool ReadNative(const Assembled& a, int32_t index, float out[16][4]) {
    if (index < 0) return false;
    uint32_t v = uint32_t(index);
    if (a.vertex_count && v >= a.vertex_count) return false;
    for (int r = 0; r < 16; r++) {
        if (!((a.regs >> r) & 1)) continue;
        const VertexElement& e = a.elements[size_t(r)];
        if (e.buffer >= a.buffer_count) return false;
        const VertexBuffer& buf = a.buffers[e.buffer];
        uint32_t bytes = FormatBytes(e.format);
        if (!buf.src || !buf.stride || !bytes) return false;
        uint64_t off = uint64_t(v) * buf.stride + e.offset;
        if (off + bytes > buf.bytes) return false;
        float c[4];
        uint32_t packed = 0;
        if (!ReadDxgi(e.format, buf.src + off, c, packed)) return false;
        ApplyDecode(uint32_t(a.decode >> (r * 4)) & 15, c, packed);
        std::memcpy(out[r], c, 16);
    }
    return true;
}

}  // namespace

uint32_t DecodeCaptureVertices(const Assembled& a, float out[4][16][4]) {
    std::memset(out, 0, sizeof(float) * 4 * 16 * 4);
    uint32_t drawn = a.index_src ? a.index_count : a.draw_count;
    uint32_t want = std::min<uint32_t>(kCaptureVerts, drawn);
    uint32_t got = 0;
    bool converted = !a.vertices.empty();
    for (uint32_t i = 0; i < want; i++) {
        int32_t index = 0;
        if (!DrawIndex(a, i, index)) continue;
        float tmp[16][4]{};
        bool ok = converted ? ReadConverted(a, index, tmp) : ReadNative(a, index, tmp);
        if (!ok) continue;
        std::memcpy(out[got], tmp, sizeof(tmp));
        got++;
    }
    return got;
}

void WriteCaptureDrawFields(FILE* f, const State& s, uint64_t vkey) {
    uint32_t blendc = s.simple[kMBlendColor >> 2];
    uint32_t atest = s.simple[kMAlphaTestEnable >> 2] != 0;
    uint32_t afunc = s.simple[kMAlphaFunc >> 2];
    uint32_t aref = s.simple[kMAlphaRef >> 2];
    uint32_t cull = s.rs[kRsCullMode];
    uint32_t sten = s.rs[kRsStencilEnable] != 0;
    uint32_t sfunc = s.simple[kMStencilFunc >> 2];
    uint32_t sref = s.simple[kMStencilRef >> 2];
    uint32_t adu = s.tss[0][kTssAddressU];
    uint32_t adv = s.tss[0][kTssAddressV];
    uint32_t cnt = s.simple[kMCountEnable >> 2];
    std::fprintf(f, " vsh %016llX blendc %08X atest %u %X %X cullraw %X sten %u %X %X addr %u %u cnt %u",
                 (unsigned long long)vkey, blendc, atest, afunc, aref, cull, sten, sfunc, sref, adu, adv, cnt);
}

CaptureDiff DiffCapturePixels(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, uint32_t w,
                              uint32_t h) {
    CaptureDiff d;
    d.pixels = w * h;
    if (before.size() < size_t(d.pixels) * 4 || after.size() < size_t(d.pixels) * 4) return d;
    double sum = 0;
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            size_t i = (size_t(y) * w + x) * 4;
            int dr = std::abs(int(after[i + 2]) - int(before[i + 2]));
            int dg = std::abs(int(after[i + 1]) - int(before[i + 1]));
            int db = std::abs(int(after[i]) - int(before[i]));
            int da = std::abs(int(after[i + 3]) - int(before[i + 3]));
            if (!(dr | dg | db | da)) continue;
            if (!d.changed) d.x0 = d.x1 = int(x), d.y0 = d.y1 = int(y);
            d.x0 = std::min(d.x0, int(x));
            d.y0 = std::min(d.y0, int(y));
            d.x1 = std::max(d.x1, int(x));
            d.y1 = std::max(d.y1, int(y));
            sum += (dr + dg + db) / 3.0;
            d.changed++;
        }
    }
    if (d.changed) d.mean_abs = sum / d.changed;
    return d;
}

void WriteCaptureDiff(FILE* f, uint32_t draw, const CaptureDiff& d) {
    if (!d.changed) {
        std::fprintf(f, "     pix %04u changed 0/%u\n", draw, d.pixels);
        return;
    }
    std::fprintf(f, "     pix %04u changed %u/%u bbox (%d,%d)-(%d,%d) mean %.3f\n", draw, d.changed, d.pixels, d.x0,
                 d.y0, d.x1, d.y1, d.mean_abs);
}

void WriteCaptureDrawInputs(FILE* f, const State& s, const Assembled& a) {
    float verts[4][16][4];
    uint32_t n = DecodeCaptureVertices(a, verts);
    std::fprintf(f, "\n     verts");
    for (uint32_t v = 0; v < n; v++) {
        std::fprintf(f, " [");
        bool first = true;
        for (int r = 0; r < 16; r++) {
            if (!((a.regs >> r) & 1)) continue;
            std::fprintf(f, "%sr%d %g %g %g %g", first ? "" : " ", r, verts[v][r][0], verts[v][r][1], verts[v][r][2],
                         verts[v][r][3]);
            first = false;
        }
        std::fprintf(f, "]");
    }
    const auto& c38 = s.vsc[kCMinus38];
    const auto& c37 = s.vsc[kCMinus37];
    std::fprintf(f, "\n     c-38 %g %g %g %g", c38[0], c38[1], c38[2], c38[3]);
    std::fprintf(f, "\n     c-37 %g %g %g %g", c37[0], c37[1], c37[2], c37[3]);
}

}  // namespace gpu
