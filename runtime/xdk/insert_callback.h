#pragma once
#include <cstdint>

struct X86Context;

namespace d3d {

constexpr uint32_t kPushNop = 0x0100;
constexpr uint32_t kPushZStencilClear = 0x1D8C;
constexpr uint32_t kPushColorClear = 0x1D90;

// D3DDevice_InsertCallback writes the routine to NV097 method 0x1D8C and the
// context to 0x1D90, then NV097_NO_OPERATION with the InsertCallback software
// method. Later XDKs use types 6 and 7. D3D8 3911/3925 uses 0x314 and 0x318.
struct InsertCallbackPush {
    uint32_t routine = 0;
    uint32_t context = 0;

    void Reset();
    void OnMethod(uint32_t method, uint32_t value);
};

bool IsInsertCallbackMethod(uint32_t nop_param);
void RunInsertCallback(X86Context& ctx, uint32_t routine, uint32_t context);

}  // namespace d3d
