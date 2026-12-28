#pragma once
#include <cstdint>
#include <cstring>

#include "kernel/kernel.h"

namespace d3d {

constexpr uint32_t kMaterialDwords = 17;
constexpr uint32_t kMaterialBytes = kMaterialDwords * 4;

inline void StoreDeviceMaterial(uint32_t device, uint32_t offset, uint32_t src) {
    std::memcpy(kernel::HostPtr(device + offset), kernel::HostPtr(src), kMaterialBytes);
}

inline void LoadDeviceMaterial(uint32_t device, uint32_t offset, uint32_t dst) {
    std::memcpy(kernel::HostPtr(dst), kernel::HostPtr(device + offset), kMaterialBytes);
}

}  // namespace d3d
