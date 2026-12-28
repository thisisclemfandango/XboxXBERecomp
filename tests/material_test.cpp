// Guest D3DDevice_GetMaterial copies 17 dwords from the CDevice material.
// SetMaterial has to leave those bytes on the guest device, at the XDK's offset.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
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
#include "xdk/material.h"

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
constexpr uint32_t kDeviceSize = 0x3000;
constexpr uint32_t kMaterialSrc = 0x00226000;
constexpr uint32_t kMaterialDst = 0x00226100;

const std::map<std::string, uint32_t> kMaterialOff = {
    {"3911", 0xB18}, {"4039", 0xB70}, {"4134", 0x9F0}, {"4361", 0x9F0}, {"4432", 0x9F0},
    {"4531", 0x9F0}, {"4627", 0xAB0}, {"4721", 0xAB0}, {"4831", 0xAB0}, {"4928", 0xAB0},
    {"5028", 0xAB0}, {"5120", 0xAB0}, {"5233", 0xAB0}, {"5344", 0xAE0}, {"5455", 0xAE0},
    {"5558", 0xEF0}, {"5659", 0xF00}, {"5788", 0xF00}, {"5849", 0xF00},
};

bool ParseLayoutKey(const std::string& path, const char* key, uint32_t& out) {
    std::ifstream in(path);
    std::string line;
    const std::string prefix = std::string(key);
    while (std::getline(in, line)) {
        if (line.compare(0, prefix.size(), prefix) != 0) continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        out = uint32_t(std::stoul(line.substr(eq + 1), nullptr, 0));
        return true;
    }
    return false;
}

std::string ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string SetMaterialBody(const std::string& src) {
    const std::string start = "HLE_STDCALL(D3DDevice_SetMaterial, 1)";
    auto i = src.find(start);
    if (i == std::string::npos) {
        const std::string wrap = "HLE_WRAP(D3DDevice_SetMaterial, 1)";
        i = src.find(wrap);
        if (i == std::string::npos) return {};
    }
    auto end = src.find("\nHLE_", i + 1);
    if (end == std::string::npos) end = src.size();
    return src.substr(i, end - i);
}

bool ParseSignatureMaterial(const std::string& path, uint32_t& out) {
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (line.find("D3DDevice_SetMaterial") == std::string::npos) continue;
        auto k = line.find("k = [");
        if (k == std::string::npos) return false;
        out = uint32_t(std::stoul(line.substr(k + 5), nullptr, 0));
        return true;
    }
    return false;
}

void FillMaterial(uint32_t va) {
    auto* p = static_cast<uint8_t*>(HostPtr(va));
    for (uint32_t i = 0; i < d3d::kMaterialBytes; i++) p[i] = uint8_t(0xA0 + i);
}

bool MaterialEq(uint32_t a, uint32_t b) {
    return std::memcmp(HostPtr(a), HostPtr(b), d3d::kMaterialBytes) == 0;
}

bool MaterialZero(uint32_t va) {
    auto* bytes = static_cast<uint8_t*>(HostPtr(va));
    for (uint32_t i = 0; i < d3d::kMaterialBytes; i++)
        if (bytes[i] != 0) return false;
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (!mem::Init()) {
        std::printf("FAIL mem::Init\n");
        return 1;
    }
    g_base = mem::Base();
    if (!mem::Commit(kDevice, kDeviceSize) || !mem::Commit(kMaterialSrc, 0x1000)) {
        std::printf("FAIL commit guest pages\n");
        return 1;
    }

    const char* sdk = argc > 1 ? argv[1] : ".";
    const std::string d3d = std::string(sdk) + "/runtime/xdk/d3d8.cpp";
    const std::string body = SetMaterialBody(ReadFile(d3d));
    Expect(!body.empty(), "d3d8.cpp defines D3DDevice_SetMaterial");
    const bool writes_guest = body.find("StoreDeviceMaterial") != std::string::npos ||
                              body.find("CDevice_Material") != std::string::npos;
    Expect(writes_guest, "SetMaterial writes the guest CDevice material");

    for (const auto& [build, want] : kMaterialOff) {
        const std::string layout = std::string(sdk) + "/xdk/" + build + "/layout.toml";
        uint32_t got = 0;
        char msg[128];
        std::snprintf(msg, sizeof(msg), "%s layout names CDevice_Material", build.c_str());
        const bool named = ParseLayoutKey(layout, "CDevice_Material", got);
        Expect(named, msg);
        if (!named) continue;
        std::snprintf(msg, sizeof(msg), "%s CDevice_Material is 0x%X", build.c_str(), want);
        Expect(got == want, msg);

        const std::string signatures = std::string(sdk) + "/xdk/" + build + "/signatures.toml";
        uint32_t sig = 0;
        if (ParseSignatureMaterial(signatures, sig)) {
            std::snprintf(msg, sizeof(msg), "%s CDevice_Material matches SetMaterial k[0]", build.c_str());
            Expect(got == sig, msg);
        }

        std::memset(HostPtr(kDevice), 0, kDeviceSize);
        std::memset(HostPtr(kMaterialDst), 0x5A, d3d::kMaterialBytes);
        FillMaterial(kMaterialSrc);
        d3d::StoreDeviceMaterial(kDevice, got, kMaterialSrc);
        d3d::LoadDeviceMaterial(kDevice, got, kMaterialDst);
        std::snprintf(msg, sizeof(msg), "%s GetMaterial readback matches SetMaterial", build.c_str());
        Expect(MaterialEq(kMaterialSrc, kMaterialDst), msg);

        std::snprintf(msg, sizeof(msg), "%s GetMaterial is not the zero material after SetMaterial", build.c_str());
        Expect(!MaterialZero(kMaterialDst), msg);
    }

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
