#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "app/app.h"
#include "app/panel.h"
#include "audio/audio.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"

namespace {

int g_fails = 0;
std::filesystem::path g_exe_dir;
HWND g_hwnd = nullptr;
bool g_saw_close = false;
bool g_saw_destroy = false;
bool g_saw_quit = false;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

LRESULT CALLBACK TestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) {
        g_saw_close = true;
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        g_saw_destroy = true;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool OpenHiddenWindow() {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"settings_defaults_test";
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"settings_defaults_test", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr,
                             wc.hInstance, nullptr);
    return g_hwnd != nullptr;
}

void DrainPosted() {
    MSG msg{};
    while (PeekMessageW(&msg, g_hwnd, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) g_saw_quit = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    MSG quit{};
    if (PeekMessageW(&quit, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)) g_saw_quit = true;
}

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void TestFreshDefaults() {
    app::Settings fresh;
    Expect(fresh.aniso == 16, "fresh Settings aniso is 16");
    Expect(fresh.msaa == 4, "fresh Settings msaa is 4");
    Expect(app::Get().aniso == 16, "live Settings aniso starts at 16");
    Expect(app::Get().msaa == 4, "live Settings msaa starts at 4");
    app::Load();
    Expect(app::Get().aniso == 16, "missing settings.toml keeps aniso 16");
    Expect(app::Get().msaa == 4, "missing settings.toml keeps msaa 4");
}

void TestExistingZeros() {
    std::ofstream out(g_exe_dir / "settings.toml");
    out << "anisotropic_filtering = 0\nmsaa = 0\n";
    out.close();
    app::Load();
    Expect(app::Get().aniso == 0, "existing anisotropic_filtering = 0 stays 0");
    Expect(app::Get().msaa == 0, "existing msaa = 0 stays 0");
}

void TestPhysicalF10() {
    Expect(!app::panel::IsOpen(), "overlay starts closed");
    intptr_t result = -1;
    bool handled = app::panel::Message(nullptr, WM_SYSKEYDOWN, VK_F10, 0, &result);
    Expect(handled && result == 0, "physical F10 WM_SYSKEYDOWN is consumed");
    Expect(app::panel::IsOpen(), "physical F10 WM_SYSKEYDOWN toggles the overlay once");

    result = -1;
    handled = app::panel::Message(nullptr, WM_SYSKEYDOWN, VK_F10, LPARAM(1) << 30, &result);
    Expect(!handled, "held F10 repeat is not a new press");
    Expect(app::panel::IsOpen(), "held F10 repeat does not toggle again");

    result = -1;
    handled = app::panel::Message(nullptr, WM_SYSKEYUP, VK_F10, LPARAM(1) << 30, &result);
    Expect(handled && result == 0, "WM_SYSKEYUP F10 is consumed");
    Expect(app::panel::IsOpen(), "WM_SYSKEYUP F10 does not re-toggle");
}

void TestExitToWindows() {
    Expect(g_hwnd != nullptr, "hidden HWND is ready for Exit to Windows");
    app::Get().join_ip = "exit-flush";
    std::filesystem::remove(g_exe_dir / "settings.toml");
    app::ExitToWindows();
    std::string saved = ReadFile(g_exe_dir / "settings.toml");
    Expect(!saved.empty(), "Exit to Windows flushes settings.toml");
    Expect(saved.find("exit-flush") != std::string::npos, "flushed settings.toml has the live Settings");

    MSG posted{};
    bool peeked_close = PeekMessageW(&posted, g_hwnd, WM_CLOSE, WM_CLOSE, PM_NOREMOVE) != 0;
    Expect(peeked_close && posted.message == WM_CLOSE, "Exit to Windows posts WM_CLOSE");
    DrainPosted();
    Expect(g_saw_close, "WM_CLOSE takes the clean close path");
    Expect(g_saw_destroy, "WM_CLOSE becomes WM_DESTROY");
    Expect(g_saw_quit, "WM_DESTROY posts quit");
    g_hwnd = nullptr;
}

}  // namespace

const app::GameInfo app::kGame = {
    .title = L"settings_defaults_test",
    .short_title = L"settings_defaults_test",
    .name = L"settings_defaults_test",
    .log = "settings_defaults_test",
    .settings = "settings.toml",
    .splash = L"",
    .missing = L"",
};

namespace app {

std::filesystem::path ExeDir() { return g_exe_dir; }
int Instance() { return 0; }
void* Window() { return g_hwnd; }
void ApplyDisplay() {}
float PanelTextPixels(float) { return 13.0f; }

}  // namespace app

namespace logx {

void Write(Level, const char*, ...) {}

}  // namespace logx

namespace audio {

void SetOutputMode(uint32_t) {}

}  // namespace audio

namespace gpu {

bool D3D12Supported() { return false; }
bool VulkanSupported() { return false; }
app::Renderer Renderer(app::Renderer setting) { return setting; }
bool HdrOn() { return false; }

}  // namespace gpu

namespace input {

bool PadConnected(int) { return false; }
uint16_t HeldOnAnyController() { return 0; }
Pad HeldPhysical() { return {}; }
uint16_t PolledButtons() { return 0; }
void Rumble(int, uint16_t, uint16_t) {}

}  // namespace input

int main() {
    g_exe_dir = std::filesystem::temp_directory_path() / "xbe_settings_defaults_test";
    std::error_code ec;
    std::filesystem::remove_all(g_exe_dir, ec);
    std::filesystem::create_directories(g_exe_dir, ec);
    Expect(!ec && std::filesystem::is_directory(g_exe_dir), "temp ExeDir is ready");
    Expect(OpenHiddenWindow(), "hidden HWND opens");

    TestFreshDefaults();
    TestExistingZeros();
    TestPhysicalF10();
    TestExitToWindows();

    std::filesystem::remove_all(g_exe_dir, ec);
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
