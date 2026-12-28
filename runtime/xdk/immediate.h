#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

#include "gpu/state.h"

// Begin/End immediate vertices: 16 float4 slots, packed to the slots the primitive wrote
namespace d3d {

constexpr uint32_t kImmediateSlots = 16;
constexpr uint32_t kImmediateFloats = 64;
constexpr uint32_t kImmediateSlotBytes = 16;
constexpr uint32_t kFvfPositionMask = 0xE;
constexpr uint32_t kFvfXyzrhw = 0x4;
constexpr uint32_t kImmediateFloat4 = 0x42;

inline bool FvfPretransformed(uint32_t handle) {
    return !(handle & 1) && (handle & kFvfPositionMask) == kFvfXyzrhw;
}

inline uint32_t ImmediateStride(uint32_t mask) {
    uint32_t n = 0;
    for (uint32_t s = 0; s < kImmediateSlots; s++) n += mask >> s & 1;
    return n * kImmediateSlotBytes;
}

inline void MakeImmediateLayout(gpu::VertexShader& vs, uint32_t mask) {
    vs.inputs.fill({});
    vs.stream_stride.fill(0);
    for (uint32_t s = 0; s < kImmediateSlots; s++) {
        if (!(mask >> s & 1)) continue;
        vs.inputs[s] = {0, vs.stream_stride[0], kImmediateFloat4};
        vs.stream_stride[0] += kImmediateSlotBytes;
    }
}

inline void PackImmediateVertices(const float* src, uint32_t count, uint32_t mask, std::vector<float>& packed) {
    packed.clear();
    packed.reserve(size_t(count) * ImmediateStride(mask) / 4);
    for (uint32_t v = 0; v < count; v++) {
        const float* vert = src + v * kImmediateFloats;
        for (uint32_t s = 0; s < kImmediateSlots; s++) {
            if (!(mask >> s & 1)) continue;
            packed.insert(packed.end(), vert + s * 4, vert + s * 4 + 4);
        }
    }
}

// NV2A vertex-data methods. slot points at the written float4, last is that slot's last component.
inline bool WriteImmediateAttribute(float* attr, uint32_t method, uint32_t value, float*& slot, bool& last) {
    float f;
    std::memcpy(&f, &value, 4);
    last = true;
    slot = attr;
    if (method >= 0x1880 && method < 0x1900) {  // 2 floats, z = 0 and w = 1
        slot += (method - 0x1880) / 8 * 4;
        last = (method - 0x1880) / 4 & 1;
        slot[last] = f;
        slot[2] = 0;
        slot[3] = 1;
        return true;
    }
    if (method >= 0x1900 && method < 0x1940) {  // 2 shorts as they are, z = 0 and w = 1
        slot += (method - 0x1900) / 4 * 4;
        slot[0] = float(int16_t(value));
        slot[1] = float(int16_t(value >> 16));
        slot[2] = 0;
        slot[3] = 1;
        return true;
    }
    if (method >= 0x1940 && method < 0x1980) {  // 4 bytes
        slot += (method - 0x1940) / 4 * 4;
        for (int c = 0; c < 4; c++) slot[c] = (value >> c * 8 & 0xFF) / 255.0f;
        return true;
    }
    if (method >= 0x1A00 && method < 0x1B00) {  // 4 floats
        slot += (method - 0x1A00) / 16 * 4;
        last = ((method - 0x1A00) / 4 & 3) == 3;
        slot[(method - 0x1A00) / 4 & 3] = f;
        return true;
    }
    if (method >= 0x1500 && method < 0x150C) {  // position, 3 floats and w = 1
        last = method == 0x1508;
        slot[(method - 0x1500) / 4] = f;
        slot[3] = 1;
        return true;
    }
    if (method >= 0x1518 && method < 0x1528) {  // position, 4 floats
        last = method == 0x1524;
        slot[(method - 0x1518) / 4] = f;
        return true;
    }
    return false;
}

}  // namespace d3d
