#pragma once
#include <cstdint>

#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace d3d {

constexpr uint32_t kSurfaceHeaderBytes = 24;
constexpr uint32_t kUnknownLayout = 0xFFFFFFFFu;
constexpr uint32_t kEmbeddedSurfaceSlots = 3;

inline uint32_t EmbeddedSlot(uint32_t buffer_index) {
    if (buffer_index == 0) return 1;
    if (buffer_index == 1) return 0;
    return buffer_index;
}

inline uint32_t EmbeddedSurface(uint32_t device, uint32_t base, uint32_t slot) {
    return device + base + slot * kSurfaceHeaderBytes;
}

inline void WriteColorSurface(uint32_t hdr, uint32_t data_va, uint32_t fmt, uint32_t w, uint32_t h) {
    uint32_t pitch = (w * 4 + 63) & ~63u;
    kernel::W32(hdr + 0, 0x000D0001);
    kernel::W32(hdr + 4, mem::PhysicalFromVirtual(data_va));
    kernel::W32(hdr + 8, 0);
    kernel::W32(hdr + 12, 0x00010021 | (fmt << 8));
    kernel::W32(hdr + 16, (w - 1) | ((h - 1) << 12) | ((pitch / 64 - 1) << 24));
    kernel::W32(hdr + 20, 0);
}

inline void PlaceFrameSurfaces(uint32_t device, uint32_t frame_surface, uint32_t display_w, uint32_t display_h,
                               uint32_t w, uint32_t h, uint32_t fmt, const uint32_t* data_va, uint32_t count,
                               uint32_t* buffers) {
    if (frame_surface == kUnknownLayout || !count) return;
    bool used[kEmbeddedSurfaceSlots]{};
    for (uint32_t i = 0; i < count; i++) {
        uint32_t slot = EmbeddedSlot(i);
        uint32_t hdr = EmbeddedSurface(device, frame_surface, slot);
        WriteColorSurface(hdr, data_va[i], fmt, w, h);
        buffers[i] = hdr;
        if (slot < kEmbeddedSurfaceSlots) used[slot] = true;
    }
    uint32_t fill = data_va[count > 1 ? 1 : 0];
    for (uint32_t slot = 0; slot < kEmbeddedSurfaceSlots; slot++) {
        if (!used[slot]) WriteColorSurface(EmbeddedSurface(device, frame_surface, slot), fill, fmt, w, h);
    }
    if (display_w != kUnknownLayout) kernel::W32(device + display_w, w);
    if (display_h != kUnknownLayout) kernel::W32(device + display_h, h);
}

inline void RotateSurfaceMemory(uint32_t* buffers, uint32_t count) {
    if (count < 2) return;
    uint32_t last = buffers[count - 1], data = kernel::R32(last + 4), lk = kernel::R32(last + 8);
    for (uint32_t i = count - 1; i > 0; i--) {
        kernel::W32(buffers[i] + 4, kernel::R32(buffers[i - 1] + 4));
        kernel::W32(buffers[i] + 8, kernel::R32(buffers[i - 1] + 8));
    }
    kernel::W32(buffers[0] + 4, data);
    kernel::W32(buffers[0] + 8, lk);
}

}  // namespace d3d
