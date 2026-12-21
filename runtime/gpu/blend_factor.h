#pragma once
#include <cstdint>

namespace gpu {

// D3DBLEND values the console stores, which are the GL blend-factor enums.
constexpr uint32_t kBlendConstantColor = 0x8001;
constexpr uint32_t kBlendInvConstantColor = 0x8002;
constexpr uint32_t kBlendConstantAlpha = 0x8003;
constexpr uint32_t kBlendInvConstantAlpha = 0x8004;

bool ConstantColorFactor(uint32_t blend);
bool ConstantAlphaFactor(uint32_t blend);

// Direct3D 11 and 12 have one blend factor, applied as constant colour. GL constant alpha uses
// (A, A, A, A). Expand the factor when the draw uses constant alpha and not constant colour.
void BlendFactor(uint32_t src, uint32_t dst, bool blend, uint32_t argb, float* rgba);

}  // namespace gpu
