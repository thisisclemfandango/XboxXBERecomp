#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/frame_surfaces.h"

namespace kernel {
uint8_t* g_base = nullptr;
}

using namespace kernel;

namespace {

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
    std::fflush(stdout);
}

constexpr uint32_t kDevice = 0x002221D0;
constexpr uint32_t kDeviceSize = 0x2B90;
constexpr uint32_t kFrameSurface = 0x2150;
constexpr uint32_t kDisplayWidth = 0x21B4;
constexpr uint32_t kDisplayHeight = 0x21B8;
constexpr uint32_t kFmtLinA8R8G8B8 = 0x12;

uint32_t FormatByte(uint32_t hdr) { return R32(hdr + 12) >> 8 & 0xFF; }

uint32_t SurfaceWidth(uint32_t hdr) { return (R32(hdr + 16) & 0xFFF) + 1; }

uint32_t SurfaceHeight(uint32_t hdr) { return (R32(hdr + 16) >> 12 & 0xFFF) + 1; }

bool LayoutHas(const char* path, const char* key) {
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (line.find(key) != std::string::npos && line.find('=') != std::string::npos) return true;
    }
    return false;
}

void CheckEmbedded(uint32_t w, uint32_t h, const char* tag) {
    uint32_t back = d3d::EmbeddedSurface(kDevice, kFrameSurface, 0);
    uint32_t front = d3d::EmbeddedSurface(kDevice, kFrameSurface, 1);
    uint32_t third = d3d::EmbeddedSurface(kDevice, kFrameSurface, 2);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "%s back format 0x12", tag);
    Expect(FormatByte(back) == kFmtLinA8R8G8B8, msg);
    std::snprintf(msg, sizeof(msg), "%s front format 0x12", tag);
    Expect(FormatByte(front) == kFmtLinA8R8G8B8, msg);
    std::snprintf(msg, sizeof(msg), "%s third format 0x12", tag);
    Expect(FormatByte(third) == kFmtLinA8R8G8B8, msg);
    std::snprintf(msg, sizeof(msg), "%s GetDisplayMode format byte", tag);
    Expect(*static_cast<uint8_t*>(HostPtr(kDevice + 0x2175)) == kFmtLinA8R8G8B8, msg);
    std::snprintf(msg, sizeof(msg), "%s display width", tag);
    Expect(R32(kDevice + kDisplayWidth) == w, msg);
    std::snprintf(msg, sizeof(msg), "%s display height", tag);
    Expect(R32(kDevice + kDisplayHeight) == h, msg);
    std::snprintf(msg, sizeof(msg), "%s back size", tag);
    Expect(SurfaceWidth(back) == w && SurfaceHeight(back) == h, msg);
    std::snprintf(msg, sizeof(msg), "%s front data", tag);
    Expect(R32(front + 4) != 0, msg);
    std::snprintf(msg, sizeof(msg), "%s back data", tag);
    Expect(R32(back + 4) != 0, msg);
}

}  // namespace

int main(int argc, char** argv) {
    using namespace kernel;
    if (!mem::Init()) {
        std::printf("FAIL mem::Init\n");
        return 1;
    }
    g_base = mem::Base();
    if (!mem::Commit(kDevice, kDeviceSize)) {
        std::printf("FAIL commit device\n");
        return 1;
    }

    const char* sdk = argc > 1 ? argv[1] : ".";
    std::string layout3911 = std::string(sdk) + "/xdk/3911/layout.toml";
    std::string layout4039 = std::string(sdk) + "/xdk/4039/layout.toml";
    Expect(LayoutHas(layout3911.c_str(), "CDevice_FrameSurface"), "3911 layout names the embedded surfaces");
    Expect(LayoutHas(layout3911.c_str(), "CDevice_DisplayWidth"), "3911 layout names display width");
    Expect(LayoutHas(layout3911.c_str(), "CDevice_DisplayHeight"), "3911 layout names display height");
    Expect(LayoutHas(layout4039.c_str(), "CDevice_BackBuffer"), "4039 layout keeps back buffer pointers");
    Expect(!LayoutHas(layout4039.c_str(), "CDevice_FrameSurface"), "4039 layout has no embedded surfaces");

    uint32_t data[2] = {mem::AllocContiguous(640 * 480 * 4, 0, 0xFFFFFFFF, 0x1000),
                        mem::AllocContiguous(640 * 480 * 4, 0, 0xFFFFFFFF, 0x1000)};
    uint32_t buffers[3]{};
    std::memset(HostPtr(kDevice), 0, kDeviceSize);
    d3d::PlaceFrameSurfaces(kDevice, kFrameSurface, kDisplayWidth, kDisplayHeight, 640, 480, kFmtLinA8R8G8B8, data, 2,
                            buffers);
    CheckEmbedded(640, 480, "CreateDevice");
    Expect(buffers[0] == d3d::EmbeddedSurface(kDevice, kFrameSurface, 1), "CreateDevice front header is slot 1");
    Expect(buffers[1] == d3d::EmbeddedSurface(kDevice, kFrameSurface, 0), "CreateDevice back header is slot 0");

    if (buffers[0] && buffers[1]) {
        uint32_t front_data = R32(buffers[0] + 4);
        uint32_t back_data = R32(buffers[1] + 4);
        d3d::RotateSurfaceMemory(buffers, 2);
        Expect(R32(buffers[0] + 4) == back_data, "Present front data takes the previous back");
        Expect(R32(buffers[1] + 4) == front_data, "Present back data takes the previous front");
        Expect(FormatByte(buffers[0]) == kFmtLinA8R8G8B8, "Present keeps the front format");
        Expect(FormatByte(d3d::EmbeddedSurface(kDevice, kFrameSurface, 1)) == kFmtLinA8R8G8B8,
               "Present keeps the embedded front format");
        Expect(R32(d3d::EmbeddedSurface(kDevice, kFrameSurface, 1) + 4) == R32(buffers[0] + 4),
               "Present embedded front data matches the runtime front");
    } else {
        Expect(false, "Present rotates populated frame surfaces");
    }

    uint32_t reset_data[2] = {mem::AllocContiguous(320 * 240 * 4, 0, 0xFFFFFFFF, 0x1000),
                              mem::AllocContiguous(320 * 240 * 4, 0, 0xFFFFFFFF, 0x1000)};
    d3d::PlaceFrameSurfaces(kDevice, kFrameSurface, kDisplayWidth, kDisplayHeight, 320, 240, kFmtLinA8R8G8B8, reset_data,
                            2, buffers);
    CheckEmbedded(320, 240, "Reset");

    std::memset(HostPtr(kDevice), 0, kDeviceSize);
    d3d::PlaceFrameSurfaces(kDevice, kFrameSurface, kDisplayWidth, kDisplayHeight, 640, 480, kFmtLinA8R8G8B8, data, 2,
                            buffers);
    CheckEmbedded(640, 480, "CreateDevice after memset");

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
