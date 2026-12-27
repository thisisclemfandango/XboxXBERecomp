#include <cmath>
#include <cstdio>

#include "gpu/blend_factor.h"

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

bool Near(float a, float b) { return std::fabs(a - b) < 1e-6f; }

bool Same(const float* f, float r, float g, float b, float a) {
    return Near(f[0], r) && Near(f[1], g) && Near(f[2], b) && Near(f[3], a);
}

}  // namespace

int main() {
    float f[4];

    // MechAssault 2 particle glow: CONSTANTALPHA / ONE, blend colour FF000000.
    BlendFactor(kBlendConstantAlpha, 1, true, 0xFF000000, f);
    Expect(Same(f, 1, 1, 1, 1), "constant alpha FF000000 expands to opaque white");

    BlendFactor(1, kBlendInvConstantAlpha, true, 0x80000000, f);
    Expect(Same(f, 128 / 255.0f, 128 / 255.0f, 128 / 255.0f, 128 / 255.0f),
           "inverse constant alpha expands the alpha channel");

    // Bloom composite: CONSTANTCOLOR / CONSTANTCOLOR, blend colour 00FFFFFF.
    BlendFactor(kBlendConstantColor, kBlendConstantColor, true, 0x00FFFFFF, f);
    Expect(Same(f, 1, 1, 1, 0), "constant colour keeps RGB and alpha");

    BlendFactor(kBlendConstantColor, kBlendConstantAlpha, true, 0xFF000000, f);
    Expect(Same(f, 0, 0, 0, 1), "mixed constant colour and alpha keeps the raw colour");

    BlendFactor(0x302, 1, true, 0xFF000000, f);
    Expect(Same(f, 0, 0, 0, 1), "source alpha blend keeps the raw colour");

    BlendFactor(kBlendConstantAlpha, 1, false, 0xFF000000, f);
    Expect(Same(f, 0, 0, 0, 1), "disabled blend keeps the raw colour");

    Expect(ConstantAlphaFactor(kBlendConstantAlpha) && ConstantAlphaFactor(kBlendInvConstantAlpha),
           "constant alpha factors");
    Expect(ConstantColorFactor(kBlendConstantColor) && ConstantColorFactor(kBlendInvConstantColor),
           "constant colour factors");
    Expect(!ConstantAlphaFactor(kBlendConstantColor) && !ConstantColorFactor(0x302), "other factors stay distinct");

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
