#include <cstdio>

#include "gpu/backend_common.h"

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

}  // namespace

int main() {
    Expect(gpu::DepthFitsColor(640, 480, 1, 640, 480, 1), "matching colour and depth sizes bind");
    Expect(gpu::DepthFitsColor(640, 480, 1, 1280, 960, 1), "a larger depth target still binds");
    Expect(!gpu::DepthFitsColor(640, 480, 1, 320, 240, 1), "a smaller depth target does not bind");
    Expect(!gpu::DepthFitsColor(640, 480, 1, 640, 480, 2), "mismatched sample counts do not bind");
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
