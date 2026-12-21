#include "gpu/blend_factor.h"

namespace gpu {

bool ConstantColorFactor(uint32_t blend) {
    return blend == kBlendConstantColor || blend == kBlendInvConstantColor;
}

bool ConstantAlphaFactor(uint32_t blend) {
    return blend == kBlendConstantAlpha || blend == kBlendInvConstantAlpha;
}

void BlendFactor(uint32_t src, uint32_t dst, bool blend, uint32_t argb, float* rgba) {
    rgba[0] = float((argb >> 16) & 255) / 255.0f;
    rgba[1] = float((argb >> 8) & 255) / 255.0f;
    rgba[2] = float(argb & 255) / 255.0f;
    rgba[3] = float(argb >> 24) / 255.0f;
    if (!blend) return;
    bool alpha = ConstantAlphaFactor(src) || ConstantAlphaFactor(dst);
    bool color = ConstantColorFactor(src) || ConstantColorFactor(dst);
    if (alpha && !color) rgba[0] = rgba[1] = rgba[2] = rgba[3];
}

}  // namespace gpu
